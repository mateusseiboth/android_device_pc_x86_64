/*
 * SPDX-FileCopyrightText: 2026 Mateus Seiboth
 * SPDX-License-Identifier: Apache-2.0
 *
 * pc-bootlog: the boot animation program of LineageOS for PCs, with two modes. Drawn on the CPU into a
 * SurfaceFlinger layer (libgui), so it starts with SurfaceFlinger, without ART.
 *
 * - Animation (the default): plays the boot animation zip (CapivaOS's, bootanimation/ of this repo) the way
 *   the stock bootanimation does, with a thin progress bar and the current stage under it, driven by the
 *   boot_progress_* events of the live log. persist.sys.pc.bootprogress=0 leaves the bar and the stage out.
 *   Settings > System > Boot log > Use LineageOS boot animation (persist.sys.pc.bootanim=lineage) plays
 *   LineageOS's zip instead; pc-bootlog.rc binds it over CapivaOS's for the stock animation too.
 * - Log: the live log (logcat -b all) as a terminal: colors by priority, time since boot, the current
 *   stage, the same progress bar and the logo in the corner. Settings > System > Boot log
 *   (persist.sys.pc.bootlog=1) turns it on; the kernel command line wins for that boot:
 *   androidboot.pc.bootlog=1 shows the log, androidboot.pc.bootlog=0 the animation.
 *
 * Runs as the "bootanim" service (pc-bootlog.rc). The drawing runs in a child process; when it
 * cannot draw or dies before the boot asked the animation to leave, this process becomes the stock
 * /system/bin/bootanimation (same pid, so SurfaceFlinger and WindowManager see no difference).
 * Leaves on service.bootanim.exit 0 -> 1 or boot_progress_enable_screen; never holds the boot.
 * The logs of the boot are saved either way (pc_bootlog in init.pc.rc, not this program).
 *
 * Usage: pc-bootlog                    (from init)
 *        pc-bootlog --test             (the log for 15 s over the running system, for adb shell)
 *        pc-bootlog --test-animation   (the animation for 15 s over the running system)
 *
 * Ported from the projector version: https://github.com/mateusseiboth/hy300-rk3566/tree/main/android/bootlog
 */
#define LOG_TAG "pc-bootlog"

#include <android-base/properties.h>
#include <android/native_window.h>
#include <binder/ProcessState.h>
#include <gui/Surface.h>
#include <gui/SurfaceComposerClient.h>
#include <gui/SurfaceControl.h>
#include <log/log.h>
#include <png.h>
#include <spawn.h>
#include <sys/wait.h>
#include <system/window.h>
#include <ui/DisplayMode.h>
#include <ui/LayerStack.h>
#include <ui/PixelFormat.h>
#include <ui/StaticDisplayInfo.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "bootanim_model.h"
#include "bootanim_player.h"
#include "bootanim_zip.h"
#include "bootlog_model.h"
#include "bootlog_render.h"

extern char** environ;

namespace pc::bootlog {
namespace {

using android::sp;
using android::SurfaceComposerClient;
using namespace std::chrono_literals;

constexpr char kAssets[] = "/system_ext/etc/pc-bootlog/";
constexpr const char* kFontFiles[] = {"font-12x22.png", "font-17x32.png"};
constexpr char kLogoFile[] = "logo.png";
constexpr char kStockAnimation[] = "/system/bin/bootanimation";
constexpr char kLogcat[] = "/system/bin/logcat";
constexpr char kExitProp[] = "service.bootanim.exit";
// androidboot.pc.bootlog: 1 or 0 for this boot, over the user's choice.
constexpr char kBootProp[] = "ro.boot.pc.bootlog";
// Settings > System > Boot log: off unless set to 1.
constexpr char kUserProp[] = "persist.sys.pc.bootlog";
// The progress bar and the stage under the animation: on unless set to 0.
constexpr char kProgressProp[] = "persist.sys.pc.bootprogress";
// Set by init when the system powers off or restarts; the stock animation knows the shutdown files.
constexpr char kPowerCtlProp[] = "sys.powerctl";
// The stock animation's places, in its order (frameworks/base BootAnimation.cpp findBootAnimationFile).
constexpr char kApexAnimation[] = "/apex/com.android.bootanimation/etc/bootanimation.zip";
constexpr char kProductAnimationDir[] = "/product/media/";
constexpr char kProductAnimationProp[] = "ro.product.bootanim.file";
constexpr char kProductAnimationFile[] = "bootanimation.zip";
constexpr char kProductDarkAnimationFile[] = "bootanimation-dark.zip";
constexpr char kThemeProp[] = "ro.boot.theme";
// Settings > System > Boot log > Use LineageOS boot animation: "lineage" plays LineageOS's zip (vendor/lineage) in
// place of the one ro.product.bootanim.file names (CapivaOS's); anything else keeps CapivaOS's.
constexpr char kAnimationChoiceProp[] = "persist.sys.pc.bootanim";
constexpr char kLineageAnimation[] = "lineage";
constexpr char kOemAnimation[] = "/oem/media/bootanimation.zip";
constexpr char kSystemAnimation[] = "/system/media/bootanimation.zip";
// Frames decoded ahead: a few, so the loop of a long animation never sits in memory.
constexpr size_t kQueuedFrames = 4;
// Strip size when the font cannot be read (the 12x22 strip's cell).
constexpr int kFallbackCellWidth = 12;
constexpr int kFallbackCellHeight = 22;
constexpr auto kFramePeriod = 66ms;
constexpr auto kTestTime = 15s;
// Only a guard against a renderer that stopped making progress: the stock animation takes over.
constexpr auto kBootTime = 10min;
constexpr int32_t kTopLayer = 0x40000000;

// Exit codes of the renderer: anything but kDrawn means the stock animation takes over.
enum RendererCode : int {
    kDrawn = 0,
    kNoComposer = 3,
    kNoDisplay = 4,
    kNoFont = 5,
    kNoSurface = 6,
    kLockFailed = 7,
    kTimedOut = 8,
    kNoAnimation = 9,
};

enum class Mode : size_t { kLog, kAnimation };

int fail(RendererCode code, const char* what) {
    ALOGE("%s (code %d)", what, code);
    return code;
}

bool isExitRequested() {
    return android::base::GetProperty(kExitProp, "0") == "1";
}

int64_t uptimeMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
            .count();
}

struct Decoded {
    int width = 0, height = 0;
    std::vector<uint8_t> bytes;
};

Decoded readPng(const std::string& path, png_uint_32 format) {
    png_image image;
    memset(&image, 0, sizeof(image));
    image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&image, path.c_str())) return {};
    image.format = format;
    Decoded out{static_cast<int>(image.width), static_cast<int>(image.height),
                std::vector<uint8_t>(PNG_IMAGE_SIZE(image))};
    if (!png_image_finish_read(&image, nullptr, out.bytes.data(), 0, nullptr)) return {};
    return out;
}

std::vector<GrayImage> readFontStrips() {
    std::vector<GrayImage> strips;
    for (const char* file : kFontFiles) {
        Decoded png = readPng(std::string(kAssets) + file, PNG_FORMAT_GRAY);
        if (png.bytes.empty()) continue;
        strips.push_back(GrayImage{png.width, png.height, std::move(png.bytes)});
    }
    return strips;
}

Image readLogo(int size) {
    Decoded png = readPng(std::string(kAssets) + kLogoFile, PNG_FORMAT_RGBA);
    return scaleToFit(Image{png.width, png.height, std::move(png.bytes)}, size);
}

struct Display {
    sp<android::IBinder> token;
    int width, height;
    float density;
};

std::optional<Display> findDisplay() {
    const auto ids = SurfaceComposerClient::getPhysicalDisplayIds();
    if (ids.empty()) return std::nullopt;
    const sp<android::IBinder> token = SurfaceComposerClient::getPhysicalDisplayToken(ids.front());
    android::ui::DisplayMode mode;
    if (token == nullptr || SurfaceComposerClient::getActiveDisplayMode(token, &mode) != android::NO_ERROR)
        return std::nullopt;
    android::ui::StaticDisplayInfo info;
    const bool hasInfo = SurfaceComposerClient::getStaticDisplayInfo(ids.front().value, &info) == android::NO_ERROR;
    return Display{token, mode.resolution.getWidth(), mode.resolution.getHeight(), hasInfo ? info.density : 0.f};
}

std::optional<Font> pickFont(const Display& display) {
    std::vector<GrayImage> strips = readFontStrips();
    if (strips.empty()) return std::nullopt;
    std::vector<int> cellHeights;
    for (const GrayImage& strip : strips) cellHeights.push_back(strip.height / 2);
    const FontChoice choice = chooseFont(display.width, display.height, display.density, cellHeights);
    return Font::fromStrip(std::move(strips[choice.index]), choice.scale);
}

// logcat -b all -v brief, stdout and stderr into one pipe; no shell in between.
FILE* spawnLogcat() {
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) != 0) return nullptr;
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, fds[1], STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, fds[1], STDERR_FILENO);
    const char* argv[] = {"logcat", "-b", "all", "-v", "brief", nullptr};
    pid_t pid;
    const int rc = posix_spawn(&pid, kLogcat, &actions, nullptr, const_cast<char**>(argv), environ);
    posix_spawn_file_actions_destroy(&actions);
    close(fds[1]);
    if (rc == 0) return fdopen(fds[0], "r");
    close(fds[0]);
    return nullptr;
}

class Screen {
  public:
    static std::optional<Screen> create(const sp<SurfaceComposerClient>& client, const Display& display) {
        const sp<android::SurfaceControl> control =
                client->createSurface(android::String8("pc-bootlog"), display.width, display.height,
                                      android::PIXEL_FORMAT_RGBX_8888, android::ISurfaceComposerClient::eOpaque);
        if (!android::SurfaceControl::isValid(control)) return std::nullopt;
        SurfaceComposerClient::Transaction t;
        t.setDisplayLayerStack(display.token, android::ui::DEFAULT_LAYER_STACK);
        t.setLayerStack(control, android::ui::DEFAULT_LAYER_STACK).setLayer(control, kTopLayer).show(control).apply();
        const sp<android::Surface> surface = control->getSurface();
        native_window_api_connect(surface.get(), NATIVE_WINDOW_API_CPU);
        return Screen(control, surface);
    }

    template <typename Draw>
    bool drawFrame(Draw&& draw) {
        ANativeWindow_Buffer buffer;
        if (surface_->lock(&buffer, nullptr) != android::NO_ERROR) return false;
        Canvas canvas(static_cast<uint32_t*>(buffer.bits), buffer.width, buffer.height, buffer.stride);
        draw(canvas);
        surface_->unlockAndPost();
        return true;
    }

    // Only "dirty" is asked to change: the rest of the buffer is copied from the last frame. The buffer
    // may ask for more (a new buffer asks for everything), so draw gets the area it must paint.
    template <typename Draw>
    bool drawFrame(const Rect& dirty, Draw&& draw) {
        ARect bounds{dirty.left, dirty.top, dirty.right, dirty.bottom};
        ANativeWindow_Buffer buffer;
        if (surface_->lock(&buffer, &bounds) != android::NO_ERROR) return false;
        Canvas canvas(static_cast<uint32_t*>(buffer.bits), buffer.width, buffer.height, buffer.stride);
        draw(canvas, Rect{bounds.left, bounds.top, bounds.right, bounds.bottom});
        surface_->unlockAndPost();
        return true;
    }

    void hide() { SurfaceComposerClient::Transaction().hide(control_).apply(); }

  private:
    Screen(sp<android::SurfaceControl> control, sp<android::Surface> surface)
        : control_(std::move(control)), surface_(std::move(surface)) {}

    sp<android::SurfaceControl> control_;
    sp<android::Surface> surface_;
};

class Renderer {
  public:
    Renderer(Screen screen, Font font, Layout layout, Image logo, Language language)
        : screen_(std::move(screen)), font_(std::move(font)), layout_(layout), logo_(std::move(logo)), language_(language) {}

    int run(bool test) {
        // The reader thread owns its own reference: the process leaves with _exit, without
        // waiting for it (the projector version crashed when it used a model on main's stack).
        if (FILE* log = spawnLogcat()) startLogReader(model_, log);
        ExitWatch watch(isExitRequested());
        const auto deadline = std::chrono::steady_clock::now() + (test ? kTestTime : kBootTime);
        while (test || !watch.shouldExit(isExitRequested(), model_->screenEnabled())) {
            if (std::chrono::steady_clock::now() > deadline) return finish(test ? kDrawn : kTimedOut);
            if (!screen_.drawFrame([this](Canvas& canvas) { drawOnce(canvas); })) return fail(kLockFailed, "cannot lock the surface");
            std::this_thread::sleep_for(kFramePeriod);
        }
        return finish(kDrawn);
    }

  private:
    void drawOnce(Canvas& canvas) {
        shownProgress_ = stepProgress(shownProgress_, model_->progress());
        const FrameText text{std::string(title(language_)),
                             formatClock(uptimeMs(), stageName(model_->stage(), language_))};
        pc::bootlog::drawFrame(canvas, layout_, font_, model_->lastLines(layout_.logRows), text, logo_, shownProgress_);
    }

    int finish(RendererCode code) {
        screen_.hide();
        return code;
    }

    Screen screen_;
    Font font_;
    Layout layout_;
    Image logo_;
    Language language_;
    std::shared_ptr<BootModel> model_ = std::make_shared<BootModel>();
    int shownProgress_ = 0;
};

class AnimationRenderer {
  public:
    AnimationRenderer(Screen screen, Rect area, std::shared_ptr<AnimationSource> source, std::optional<Font> font,
                      ProgressStrip strip, bool showProgress, Language language)
        : screen_(std::move(screen)),
          source_(std::move(source)),
          font_(std::move(font)),
          painter_(queue_, area, source_->firstBackground(), strip),
          showProgress_(showProgress),
          language_(language) {}

    int run(bool test) {
        if (showProgress_) startLogFeed();
        const auto start = std::chrono::steady_clock::now();
        const FrameClock clock(start, source_->desc().fps);
        startFrameDecoder(source_, queue_, clock);
        ExitWatch watch(isExitRequested());
        const auto deadline = start + (test ? kTestTime : kBootTime);
        while (test || !watch.shouldExit(isExitRequested(), model_->screenEnabled())) {
            const auto now = std::chrono::steady_clock::now();
            if (now > deadline) return finish(test ? kDrawn : kTimedOut, clock.stepAt(now));
            const int64_t sinceStartMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - start).count();
            if (!drawStep(clock.stepAt(now), sinceStartMs)) return fail(kLockFailed, "cannot lock the surface");
            std::this_thread::sleep_until(clock.timeOf(clock.step() + 1));
        }
        return finish(kDrawn, clock.step());
    }

  private:
    void startLogFeed() {
        if (FILE* log = spawnLogcat()) startLogReader(model_, log);
    }

    bool drawStep(int64_t step, int64_t sinceStartMs) {
        const uint8_t opacity = showProgress_ ? stripOpacity(sinceStartMs) : 0;
        const std::optional<Rect> dirty = painter_.takeStep(step, opacity);
        if (!dirty) return true;
        shownProgress_ = stepProgress(shownProgress_, model_->progress());
        const std::string_view stage = stageName(model_->stage(), language_);
        const StripContent strip{font_ ? &*font_ : nullptr, shownProgress_, opacity,
                                 FrameText{std::string(title(language_)), formatClock(uptimeMs(), stage)}};
        return screen_.drawFrame(*dirty, [&](Canvas& canvas, const Rect& area) { painter_.paint(canvas, area, strip); });
    }

    int finish(RendererCode code, int64_t steps) {
        ALOGI("animation: %d frames shown in %lld steps", painter_.shownFrames(), static_cast<long long>(steps));
        queue_->close();
        screen_.hide();
        return code;
    }

    Screen screen_;
    std::shared_ptr<AnimationSource> source_;
    std::optional<Font> font_;
    std::shared_ptr<FrameQueue> queue_ = std::make_shared<FrameQueue>(kQueuedFrames);
    AnimationPainter painter_;
    bool showProgress_;
    Language language_;
    std::shared_ptr<BootModel> model_ = std::make_shared<BootModel>();
    int shownProgress_ = 0;
};

Language systemLanguage() {
    return pickLanguage(android::base::GetProperty("persist.sys.locale", ""),
                        android::base::GetProperty("ro.product.locale", ""));
}

int runLog(const sp<SurfaceComposerClient>& client, const Display& display, bool test) {
    std::optional<Font> font = pickFont(display);
    if (!font) return fail(kNoFont, "no font");
    std::optional<Screen> screen = Screen::create(client, display);
    if (!screen) return fail(kNoSurface, "cannot create the surface");
    const Layout layout = makeLayout(display.width, display.height, font->cellWidth(), font->cellHeight());
    Image logo = readLogo(layout.logo.width());
    ALOGI("drawing the log on %dx%d (density %.2f), %dx%d cells", display.width, display.height, display.density,
          font->cellWidth(), font->cellHeight());
    return Renderer(std::move(*screen), std::move(*font), layout, std::move(logo), systemLanguage()).run(test);
}

// The stock animation's name in /product/media without ro.product.bootanim.file: LineageOS's own zip.
std::string stockProductAnimationFile() {
    return android::base::GetIntProperty(kThemeProp, 0) == 1 ? kProductDarkAnimationFile : kProductAnimationFile;
}

std::string productAnimationFile() {
    const std::string stock = stockProductAnimationFile();
    if (android::base::GetProperty(kAnimationChoiceProp, "") == kLineageAnimation) return stock;
    return android::base::GetProperty(kProductAnimationProp, stock);
}

std::string findAnimationFile() {
    const std::string product = std::string(kProductAnimationDir) + productAnimationFile();
    const std::string files[] = {kApexAnimation, product, kOemAnimation, kSystemAnimation};
    const auto* found = std::find_if(std::begin(files), std::end(files),
                                     [](const std::string& file) { return access(file.c_str(), R_OK) == 0; });
    return found == std::end(files) ? std::string() : *found;
}

bool isProgressWanted() {
    return android::base::GetProperty(kProgressProp, "1") != "0";
}

int runAnimation(const sp<SurfaceComposerClient>& client, const Display& display, bool test) {
    const std::string file = findAnimationFile();
    std::shared_ptr<AnimationSource> source =
            file.empty() ? nullptr : AnimationSource::open(openZipArchive(file), display.width, display.height);
    if (!source) return fail(kNoAnimation, "cannot read the boot animation");
    std::optional<Screen> screen = Screen::create(client, display);
    if (!screen) return fail(kNoSurface, "cannot create the surface");
    // Without the font the bar still shows, without the stage name.
    std::optional<Font> font = pickFont(display);
    const int cellWidth = font ? font->cellWidth() : kFallbackCellWidth;
    const int cellHeight = font ? font->cellHeight() : kFallbackCellHeight;
    const ProgressStrip strip =
            makeProgressStrip(source->placement(), display.width, display.height, cellWidth, cellHeight);
    const bool showProgress = isProgressWanted();
    ALOGI("playing %s (%dx%d, %d fps) on %dx%d, progress %s", file.c_str(), source->desc().width,
          source->desc().height, source->desc().fps, display.width, display.height, showProgress ? "on" : "off");
    const Rect area{0, 0, display.width, display.height};
    return AnimationRenderer(std::move(*screen), area, std::move(source), std::move(font), strip, showProgress,
                             systemLanguage())
            .run(test);
}

// Indexed by Mode.
constexpr int (*kModes[])(const sp<SurfaceComposerClient>&, const Display&, bool) = {runLog, runAnimation};

int runRenderer(Mode mode, bool test) {
    android::ProcessState::self()->startThreadPool();
    const sp<SurfaceComposerClient> client = sp<SurfaceComposerClient>::make();
    if (client->initCheck() != android::NO_ERROR) return fail(kNoComposer, "no SurfaceFlinger");
    const std::optional<Display> display = findDisplay();
    if (!display) return fail(kNoDisplay, "no display");
    return kModes[static_cast<size_t>(mode)](client, *display, test);
}

// Becomes the stock boot animation, keeping the pid init and WindowManager watch.
int runStockAnimation() {
    ALOGI("running the stock boot animation");
    execl(kStockAnimation, "bootanimation", nullptr);
    ALOGE("cannot run %s: %s", kStockAnimation, strerror(errno));
    return 1;
}

int done() {
    return 0;
}

RendererEnd waitForRenderer(pid_t child) {
    int status = 0;
    while (waitpid(child, &status, 0) < 0 && errno == EINTR) continue;
    ALOGI("renderer ended, status 0x%x", status);
    return rendererEndFromStatus(WIFEXITED(status), WEXITSTATUS(status), WIFSIGNALED(status));
}

// Indexed by NextStep.
constexpr int (*kNextSteps[])() = {done, runStockAnimation};

bool isLogWanted() {
    const std::string boot = android::base::GetProperty(kBootProp, "");
    if (!boot.empty()) return boot == "1";
    return android::base::GetProperty(kUserProp, "0") == "1";
}

Mode wantedMode() {
    return isLogWanted() ? Mode::kLog : Mode::kAnimation;
}

bool isShuttingDown() {
    return !android::base::GetProperty(kPowerCtlProp, "").empty();
}

int supervise() {
    const Mode mode = wantedMode();
    if (mode == Mode::kAnimation && isShuttingDown()) return runStockAnimation();
    // Fork before anything touches binder: the child owns the SurfaceFlinger connection.
    const pid_t child = fork();
    if (child == 0) _exit(runRenderer(mode, false));
    if (child < 0) return runStockAnimation();
    const NextStep next = decideAfterRenderer(waitForRenderer(child), isExitRequested());
    return kNextSteps[static_cast<size_t>(next)]();
}

}  // namespace
}  // namespace pc::bootlog

namespace pc::bootlog {
namespace {

int testLog() {
    return runRenderer(Mode::kLog, true);
}

int testAnimation() {
    return runRenderer(Mode::kAnimation, true);
}

struct Command {
    std::string_view argument;
    int (*run)();
};

constexpr Command kCommands[] = {{"--test", testLog}, {"--test-animation", testAnimation}};

int runCommand(std::string_view argument) {
    const auto* found = std::find_if(std::begin(kCommands), std::end(kCommands),
                                     [&](const Command& command) { return command.argument == argument; });
    return found == std::end(kCommands) ? supervise() : found->run();
}

}  // namespace
}  // namespace pc::bootlog

int main(int argc, char** argv) {
    const int code = pc::bootlog::runCommand(argc > 1 ? argv[1] : "");
    // _exit: no global destructors while the log reader thread still sits in fgets.
    fflush(stdout);
    _exit(code);
}
