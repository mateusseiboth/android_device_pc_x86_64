# LineageOS 24.0 for x86_64 PCs

Use this device tree to build LineageOS 24.0 (Android 17) for x86_64 PCs.
The [local manifest](local_manifest.xml) pulls in the kernel, desktop and default apps
for the `lineage_pc_x86_64` product.

You can boot the live ISO from USB or install the system in a folder on an existing partition.
GRUB boots the installed system, as in Android-x86 and BlissOS.

## Contents

| Task | Sections |
| --- | --- |
| Build an ISO | [Sources](#sources), [Prerequisites](#build-prerequisites), [Signing keys](#secure-boot-keys-for-your-build), [Mesa tools](#mesa-host-tools), [Kernel](#building-the-kernel), [Build commands](#build-the-iso) |
| Customize a build | [Product configuration](#product-configuration), [Apps and projects](#apps-and-projects), [Desktop](#desktop), [Directory layout](#tree) |
| Test a build | [QEMU/KVM](#trying-it-in-a-vm), [Test a kernel](#trying-a-kernel-without-building-android), [Tested devices](#tested-devices), [Hardware support](#hardware-support) |
| Install or update | [Download](#download), [Boot from USB](#boot-from-usb), [Secure Boot](#secure-boot), [First-run setup](#first-run-setup), [Updates](#updates-and-patches) |
| Diagnose a problem | [Boot log](#boot-log), [Logs and panics](#logs-and-panics), [Debugging a real PC](#debugging-a-real-pc), [Software graphics](#software-graphics) |

## Download

- ISO: one combined image, `lineage-pc-combined-<stamp>.iso`, with microG built in. The newest one is always at
  [download.capivapp.com.br/ISO/lineageos-pc-latest.iso](https://download.capivapp.com.br/ISO/lineageos-pc-latest.iso)
  (checksum in `lineageos-pc-latest.iso.sha256` beside it); the dated ISOs are on the
  [Google Drive mirror](https://drive.google.com/drive/folders/1AagGNpQH3B95SoMwQtx95HVGm5BQeh1N?usp=drive_link) and
  [SourceForge](https://sourceforge.net/projects/capivaos/files/android-17/).
- Google apps (Google Play services, the Play Store and Google's apps) are an add-on, not another ISO: **Include Google
  apps** in the installer, the Google apps page of the first-run setup, or later System updates > Add-ons (see
  [Google services](#google-services)).
- Installed systems update themselves from the **System updates** app; updates, patches and add-ons come from
  `download.capivapp.com.br`.

### Boot from USB

Check the [CPU requirements](#processor-and-timers) and [tested devices](#tested-devices).
[Write the ISO to a USB stick](#writing-the-stick) or [use Ventoy](#multiboot-sticks-ventoy).
If Secure Boot is on, follow the [key enrollment instructions](#secure-boot).

| GRUB entry | When to use it |
| --- | --- |
| **LineageOS** | Start here to try the live system or run the installer, including on desktops with NVIDIA graphics. |
| **LineageOS (persistent: keep data on the USB stick)** | Save apps, settings and files between boots on a [persistent USB stick](#persistent-live-usb). |
| **LineageOS (safe graphics)** | Try [software rendering](#software-graphics) if the screen goes black during startup. |
| **LineageOS (NVIDIA)** | On a laptop with two GPUs, try this if the NVIDIA GPU prevents startup. It disables NVIDIA modesetting (`nouveau.modeset=0`) so the laptop can use integrated graphics. |
| **LineageOS (MacBook: Intel GPU, experimental)** | On a MacBook with Intel and Radeon graphics, switch the internal display to Intel and turn off the Radeon GPU. This can leave the screen black on a MacBookPro11,5 ([#189](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/189)). |
| **LineageOS (without KernelSU)** | Skip [KernelSU](#root-access) for this boot if a module prevents startup. |
| **LineageOS (debug: serial console, kernel log)** | Read kernel messages over the first serial port (`ttyS0`) at 115200 baud. |
| **LineageOS (debug: adb over network)** | Start [ADB over the network](#debugging-a-real-pc) on TCP port 5555 to capture logs from another computer during boot. |

## Status

| Part | State |
|---|---|
| Product, board, lunch | builds (`system.img`, live ISO) |
| Kernel | upstream 7.2 with Fedora's config + Android requirements, built with AOSP clang |
| Graphics | Mesa (radeonsi, iris, crocus, r600, nouveau, virgl, svga, llvmpipe, softpipe, zink; RADV, ANV, NVK, venus), minigbm on Mesa's GBM, drm_hwcomposer; virgl checked in QEMU/KVM (`virtio-vga-gl`); VMware and VirtualBox need their SVGA with 3D acceleration on (VirtualBox: VMSVGA) |
| Boot | `pc-init` initrd (folder install, live ISO); the live ISO boots to the desktop in QEMU/KVM; UEFI Secure Boot through shim + MOK checked in QEMU (shim, GRUB, signed kernel) |
| HALs | AOSP software HALs, AIDL audio over ALSA, Wi-Fi (nl80211), Bluetooth with the profiles of a PC, USB cameras, IIO sensors (accelerometer, gyroscope, magnetometer, rotation vector, light), our Power HAL. They start in QEMU; real hardware is tested one PC at a time, see [Tested devices](#tested-devices) |
| Installer | `PcInstaller` app + `pc-installd` root service ([packages/apps/PcInstaller](https://github.com/mateusseiboth/android_packages_apps_PcInstaller)), UEFI and BIOS, install, update (also from a USB drive on an installed system) and removal; GRUB's BIOS boot sector checked in QEMU, Android not yet booted |
| Desktop UI | [vendor/pc/ui](https://github.com/mateusseiboth/android_vendor_pc_ui) + `pc` branches of frameworks/base and Launcher3; runs in QEMU/KVM (screenshots below). Desktop windows by default with three-button navigation; tablet mode and the touch-first tablet UI are options the person turns on |
| Linux terminal | **Terminal** runs Linux containers (Debian, Ubuntu, Fedora, Arch...) through the root service `pc-containerd`, with an Android shell; Linux apps open as windows through PcWayland |
| ARM apps | arm64 through libndk_translation (Berberis), 32-bit ARM through Intel Houdini 14, both from a local-only vendor folder |
| Google services | microG in every image; Google Play services, the Play Store and Google's apps as the `google-apps` add-on (installer, first-run setup or System updates), made from a Googlebook image's files, which are not in the public tree |
| Browser | Chromium "Android Desktop" (Google's snapshot builds, fetched by the builder, signed with our key); Jelly when the fetch or the key is missing |
| Screen reader and voice | BackTalk (`fyi.quin.backtalk`) and eSpeak NG (`com.reecedunn.espeak`), fetched by the builder; with the Google apps add-on, TalkBack and Google's voice in their place |
| Remote desktop | CapivaRDP ([rdp-client-android](https://github.com/mateusseiboth/rdp-client-android), `br.com.capivapp.rdpclient`), the owner's signed APK from the local `vendor/capivapp` (never pushed), in the official images; builds without it lack the app |
| Surface | linux-surface kernel patches, touch screen and pen (iptsd), sensors, Type Cover keyboard, Pro 7 microphones |
| Updates | **System updates** applies one-file updates and patches to an installed system ([docs/UPDATES.md](docs/UPDATES.md)) |
| Boot log | `pc-bootlog`: the live log as a terminal instead of the boot animation; runs in QEMU/KVM. Logs of the last boots and kernel panics are kept in the install folder |
| Power | our Power HAL (`power/`): profiles, boosts and ADPF hint sessions, device power saving on battery, charge limit, turbo, idle states, power limits (PL1/PL2), fan speed (curves, modes); touchpads and wired network cards do not wake the PC; lid and power button behaviors; on laptops, a screen timeout on battery and another when plugged in (Settings.Secure `pc_screen_off_timeout_battery` and `pc_screen_off_timeout_charger`, applied by the power manager; unset follows the single screen timeout) |

## Sources

Start in an empty directory for the Android source tree. These commands sync LineageOS 24.0
and the PC projects listed in [`local_manifest.xml`](local_manifest.xml). After the sync, this
repository is at `device/pc/pc_x86_64`. Run the build commands from the Android source root.

```sh
repo init -u https://github.com/LineageOS/android.git -b lineage-24.0 --git-lfs
mkdir -p .repo/local_manifests
curl -o .repo/local_manifests/pc.xml https://raw.githubusercontent.com/mateusseiboth/android_device_pc_x86_64/lineage-24.0/local_manifest.xml
repo sync
device/pc/pc_x86_64/patches/apply.sh
```

Run `device/pc/pc_x86_64/patches/apply.sh` after every `repo sync`. It skips patches already
applied and uses `git am` to preserve authorship.

### Patches and forks

For projects without a fork, this tree carries fixes in `patches/<project path>/*.patch`.
They include a Bluetooth stack fix that
lets old controllers without Low Energy (Bluetooth 2.1/3.0, such as the Atheros AR3011) turn on with
Classic only, instead of crashing the Bluetooth process in a loop, linkerconfig
letting the system namespace load from `/system/${LIB}/arm`, where Houdini keeps its helper for 32-bit ARM
apps (see [ARM apps](#arm-apps)), and ANGLE ignoring a texture unit at or above
`GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS` in a context without error checking (`EGL_CONTEXT_OPENGL_NO_ERROR_KHR`)
instead of writing past its per-unit arrays, which crashed Genshin Impact on high environment quality (#561).
Fixes that used to be patches here are now commits in our forks (see the Forks table): Mesa's BLORP fix for Sandy
Bridge and older Intel graphics from Mesa 26.1.2 (garbled text and images on Mesa 26.1,
[mesa#15435](https://gitlab.freedesktop.org/mesa/mesa/-/issues/15435)) and svga's RGBA and RGBX window buffers for
VMware (`external/mesa3d`), the default Bluetooth HAL, which spun on short rfkill reads at full CPU and flooded logcat
(Realtek RTL8852BU), and the audio HAL opening the built-in microphone's PCM on SOF cards (Surface Pro 7)
(`hardware/interfaces`), and inputflinger counting a Surface Type Cover as an alphabetic keyboard (`frameworks/native`).
MediaProvider's FUSE daemon (`patches/packages/providers/MediaProvider`) sees what the Linux containers change in
the storage: they write `/data/media/<userId>` through their own mount, past FUSE, and with lookups and
attributes kept forever and a writeback cache, Files and every other app kept a file's old size, date and contents
after a Linux app edited it (#486). Lookups and attributes now last one second, a changed size or date drops the
file's cached pages (`AUTO_INVAL_DATA`) and the writeback cache is off, as on ARC; the cost is a lookup or getattr
per path and second in use. Apps may stat the volume root, `/storage/emulated` (`MediaProvider/0003`): kept forever,
its attributes came from a system process's first stat, and with one second an app's stat got `ENOENT`, which made
ExternalStorageProvider hide every file of the internal storage, so its root showed nothing in every file picker
and in the Linux apps' open and save dialogs (#486). Listing it stays refused.
The file picker (`patches/packages/apps/DocumentsUI`) opens as a window of its own when the app that asks for a file
is in a desktop window, instead of filling that app's window (#546). An activity started for a result has to stay in
the caller's task, so an invisible proxy stays there: it starts the picker in a new task centered on the caller's
window, hands the result back, brings the picker to the front when the caller's window gets the focus and closes it
with the caller's window. Outside a desktop window the picker opens in the caller's task, as before.
Apps read and write `/sdcard` files straight on `/data/media` (FUSE passthrough, `persist.sys.fuse.passthrough.enable`
in `device.mk`), not through the daemon one request at a time. MediaProvider speaks the upstream API (backing
ids), but turns it on only where `/sys/fs/fuse/features/fuse_passthrough` reads `supported`, a mark of Android's
kernel changes; `kernel/patches/0093` makes them in our upstream kernel: the file, backing files for a server that
is an app (allowed on a connection mounted in the initial user namespace, that is by vold; Linux containers still
need `CAP_SYS_ADMIN`), and one file open in passthrough mode and through the page cache at once (a photo with its
location removed for an app without `ACCESS_MEDIA_LOCATION` goes through the daemon, while an app with it has it
open in passthrough mode). The daemon's side (`MediaProvider/0002`) keeps to upstream's rules: no
`FOPEN_KEEP_CACHE` with passthrough, no writeback cache, and a backing file that goes with the last open of the
file instead of staying for as long as the kernel keeps the file's node: a file a Linux app replaced (an editor
saving over it) is not read in its old version, and one it deleted frees its space. Redacted and transcoded
files still go through the daemon. `setprop persist.sys.fuse.passthrough.enable false` and a reboot compare both.
The Bluetooth stack also serves every HID service of a Low Energy keyboard or touchpad (before, only the first
was read, so the Brydge 12.3 Pro+ touchpad was ignored and its keyboard stopped after the first touch): the
report maps are joined into one descriptor with unique Report IDs, as found in
[#166](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/166) (the reporter's analysis and the
brydge-fix project by TrafalgarDWolfwood, which has no license, so only its findings were used, no code). It ships
in the Bluetooth module, so it needs a full update, not a test patch.

Forks for the Files network shares: [jsch](https://github.com/mwiede/jsch) (SFTP, tag `jsch-2.28.9`) and
[commons-net](https://github.com/apache/commons-net) (FTP and FTPS, tag `rel/commons-net-3.9.0`), each with an
`Android.bp` on branch `lineage-pc` (`external/jsch`, `external/apache-commons-net`). The kernel builds CIFS and NFS in
(`kernel/config.d/netshares.config`) so the share mounts never wait for a module, and `BoardConfig.mk` adds the
SELinux files of `pc-sharesd` (`packages/apps/PcFiles/daemon/sepolicy/private`).

Forks: [minigbm](https://github.com/mateusseiboth/android_external_minigbm) keeps GloDroid's sources
(from android-generic) with Android 17's build files plus AIDL/stable-C `gbm_mesa` variants;
[aospext](https://github.com/mateusseiboth/android_glodroid_aospext) builds radeonsi without LLVM, links
llvmpipe to the LLVM 16 of AOSP's SwiftShader (`libLLVM16_swiftshader`) and only pulls libva when VA is enabled.
[intel-vaapi-driver](https://github.com/mateusseiboth/android_external_intel-vaapi-driver) is the i965 VA-API driver
of irql-notlessorequal's maintained fork (2.4.6, as Arch ships it; Intel's own 2.4.1 is archived), with an
`Android.bp` and without its hybrid VP9 codec, shipped as `i965_drv_video` next to `iHD_drv_video`
(intel-media-driver, Broadwell and newer): Sandy Bridge, Ivy Bridge, Haswell and Bay Trail get hardware video decode
and encode from it. libva tries iHD first and falls back to i965. Since 2.4.6 i965 lists `DRM_PRIME_2` as well, so
the decoders (cros-codecs) and the H.264 encoder (`codec2/encoder`) import dmabufs that way on it too; the encoder
still falls back to `DRM_PRIME` for a driver that does not list `DRM_PRIME_2`.

### Product configuration

| File | What it controls |
| --- | --- |
| [`lineage_pc_x86_64.mk`](lineage_pc_x86_64.mk) | Product name and the order in which the build inherits the login screen, device and desktop configuration. Keep `pc_login.mk` first. |
| [`device.mk`](device.mk) | PC apps and services in `PRODUCT_PACKAGES`, firmware and files copied into the image. |
| [`BoardConfig.mk`](BoardConfig.mk) | Mesa drivers, video codecs and kernel module selection. |
| [`local_manifest.xml`](local_manifest.xml) | The repository, checkout path and revision for each PC project. |

For example, the Files app lives in `packages/apps/PcFiles` in the synced tree.
`device.mk` includes it in the image by adding `PcFiles` to `PRODUCT_PACKAGES`.
See [System apps](#system-apps) for links to the individual repositories.

## Apps and projects

Everything below is ours and open source (the repositories are listed in `local_manifest.xml`, except the
two that live outside the Android tree).

### System apps

| Project | What it is |
| --- | --- |
| [PcInstaller](https://github.com/mateusseiboth/android_packages_apps_PcInstaller) | Installs the system from the live USB stick, and once installed it is **System updates**: updates and patches, from a file or online. |
| [PcFiles](https://github.com/mateusseiboth/android_packages_apps_PcFiles) | **Files**, the file manager (it replaces the stock Files app; partitions mounted by Disks show there too). Network shares (Windows/SMB, NFS, SFTP, FTP, WebDAV) are mounted as folders under `~/mnt` for every app and the Terminal, by its root service `pc-sharesd` (SMB and NFS in the kernel, the rest served by Files over FUSE). |
| [PcTerminal](https://github.com/mateusseiboth/android_packages_apps_PcTerminal) | **Terminal** and Linux containers (Debian, Ubuntu, Fedora, Arch...), with its root service pc-containerd; also an Android shell (`adb shell`-like, root with Rooted debugging on), Android's external drives under `/media` in the containers, and a USB devices and drives page that shares a whole USB device with a container or gives it a USB drive as a whole disk. |
| [PcWayland](https://github.com/mateusseiboth/android_packages_apps_PcWayland) | Runs Linux apps as windows of their own (Wayland and X11 with GPU acceleration, sound). |
| [PcPrint](https://github.com/mateusseiboth/android_packages_apps_PcPrint) | **Printers and scanners**: prints to network and USB printers without drivers, scans with eSCL scanners. |
| [PcDisks](https://github.com/mateusseiboth/android_packages_apps_PcDisks) | **Disks**: partitions, mounting, formatting, resizing (NTFS with `ntfsresize`, built by `patches/external/ntfs-3g`), labels and disk health. |
| [PcNetwork](https://github.com/mateusseiboth/android_packages_apps_PcNetwork) | **Network manager**: per app, block Wi-Fi, mobile data, Ethernet, VPN, everything or the background, limit download and upload, and watch which domains each app connects to (blocking one for an app or for all). Reached from Settings > Network & internet and each app's info page. |
| [CapivaConnect](https://github.com/mateusseiboth/android_packages_apps_CapivaConnect) | **CapivaConnect**, the link with your phone (the CapivaConnect phone app, KDE Connect protocol): the phone panel in the status bar with battery, signal, what plays, recent photos, notifications with reply and calls, plus files, links and clipboard both ways. Off until switched on in Settings > Connected devices, where a QR code leads to the phone app. |
| [PcRemote](https://github.com/mateusseiboth/android_packages_apps_PcRemote) | **Remote desktop**: lets another computer connect to this one by RDP, switched on in Settings. |
| [PcAdBlock](https://github.com/mateusseiboth/android_packages_apps_PcAdBlock) | **Ad blocking** for every app, from block lists you add by URL (Settings > Network & internet). |
| [PcRoot](https://github.com/mateusseiboth/android_packages_apps_PcRoot) | **Root access**, off by default: `su`, the root service and a root manager (Settings > System > Root access). Hidden while KernelSU runs, see [Root access](#root-access). |
| [PcKeyMapper](https://github.com/mateusseiboth/android_packages_apps_PcKeyMapper) | **Key Mapper**: turns keys and the mouse into touches on the screen, per game. `Ctrl+Shift+K` places the controls over the game: taps, a joystick on WASD or the arrows, and aiming with the mouse. |
| [PcGames](https://github.com/mateusseiboth/android_packages_apps_PcGames) | **Games**: one full-screen place for the Android and Linux games, made for the controller, and the instant replay, which keeps the last minutes of the screen and the sound and saves them to Movies/Replays (off until switched on in the hub). |
| [PcClipboard](https://github.com/mateusseiboth/android_packages_apps_PcClipboard) | Clipboard history: texts, images and links copied recently, one click away in the status bar. |
| [PcTaskManager](https://github.com/mateusseiboth/android_packages_apps_PcTaskManager) | **Task manager**: what is running, how much CPU and memory it uses, a way to end an app, and the wakelocks that keep the PC awake. |
| [PcDiagnostics](https://github.com/mateusseiboth/android_packages_apps_PcDiagnostics) | **Diagnostics**: live CPU, memory, storage, GPU (Intel and AMD), CPU idle states, battery (power and temperature) and network readings, and testers for the keyboard, touchpad, speakers, microphone, camera and more. In the Google apps edition it also has a Google certification page with the device ID (GSF) to register for the Play Store. |
| [PcTextEditor](https://github.com/mateusseiboth/android_packages_apps_PcTextEditor) | **Text editor** for plain text files. |
| [PcViewer](https://github.com/mateusseiboth/android_packages_apps_PcViewer) | **Viewer**, the default app for images, SVG, PDFs, text, audio and video. |
| [PcClocks](https://github.com/mateusseiboth/android_packages_apps_PcClocks) | Lock screen clock styles for the style picker. |
| [PcLogin](https://github.com/mateusseiboth/android_packages_apps_PcLogin) | The login screen: the people who use the PC, each with their own PIN, pattern or password if they set one. There is no swipe lock screen: without one of those a user goes straight in, and Settings doesn't offer "Swipe". |

### Outside the Android tree

| Project | What it is |
| --- | --- |
| [rdp-client-android](https://github.com/mateusseiboth/rdp-client-android) | A Remote Desktop (RDP) client for any Android, also published on its own. |
| [lineage-pc-updates](https://github.com/mateusseiboth/lineage-pc-updates) | The update list the System updates app reads, with the changelog. |

### Forks

Each fork credits the original LineageOS, AOSP or third-party project.

| Project | What it is |
| --- | --- |
| [frameworks/base](https://github.com/mateusseiboth/android_frameworks_base) | The desktop: status bar with media chip (equalizer and title, a click opens the media player), clipboard button, notification cards, windows, task bar, Single bar, lid and power button behavior (SystemUI, WM Shell and the window manager). |
| [Launcher3](https://github.com/mateusseiboth/android_packages_apps_Launcher3) | The desktop (icons, files and apps dropped on it, Linux apps), app list and task bar, icon packs and per-app icon and name editing. |
| [vendor/pc/ui](https://github.com/mateusseiboth/android_vendor_pc_ui) | The desktop's overlays and feature flags. |
| [Settings](https://github.com/mateusseiboth/android_packages_apps_Settings) | Settings for a computer: monitors, battery only when there is one, remote desktop, Power (profile, turbo, idle states, power limits, fan curve, power button), screen timeout on battery and when plugged in on a laptop, Single bar, Root access, KernelSU, ad blocking and the network manager's pages, and Adaptive brightness only on a PC with a light sensor. |
| [SetupWizard](https://github.com/mateusseiboth/android_packages_apps_SetupWizard) | The first-boot setup (PC setup pages, see "First-run setup"); not shown on the live ISO. |
| [frameworks/native](https://github.com/mateusseiboth/android_frameworks_native) | SurfaceFlinger with two screens: the built-in one paces the frames. |
| [Connectivity](https://github.com/mateusseiboth/android_packages_modules_Connectivity) | Local network access for the Linux containers. |
| [drm_hwcomposer](https://github.com/mateusseiboth/android_external_drm_hwcomposer) | Screen output on any GPU (opens every DRM card, smooth on two monitors, modesets only when needed). |
| [minigbm](https://github.com/mateusseiboth/android_external_minigbm) | Graphics buffers for every GPU through Mesa (gbm_mesa), with Android 17's AIDL allocator and aligned NV12 and YV12 strides for cameras and decoders. |
| [aospext](https://github.com/mateusseiboth/android_glodroid_aospext) | Builds Mesa inside the Android build. |
| [adb](https://github.com/mateusseiboth/android_packages_modules_adb) | adb root for the signed-in user. |
| [logging](https://github.com/mateusseiboth/android_system_logging) | System apps read the logs without a consent dialog. |
| [FreeRDP](https://github.com/mateusseiboth/FreeRDP) | FreeRDP, the RDP library behind the remote desktop and the RDP client. |
| [iptsd](https://github.com/mateusseiboth/iptsd) | The touch screen and pen of Surface devices (linux-surface's daemon, built for Android). |
| [linux-surface](https://github.com/mateusseiboth/linux-surface) | The Surface kernel patches `build_kernel.sh` takes (see "Surface devices"). |
| [Mesa](https://github.com/mateusseiboth/android_external_mesa3d) | AOSP's Mesa with our fixes (nouveau, VMs, hasvk, the panel's render node, BLORP on old Intel graphics, svga window buffers). |
| [hardware/interfaces](https://github.com/mateusseiboth/android_hardware_interfaces) | The audio HAL on a PC's sound cards (the PCM each device names, headset jack, HDMI and DisplayPort from the display's ELD, built-in microphone processing), the external camera HAL for webcams, and Bluetooth and health HAL fixes. |
| [frameworks/av](https://github.com/mateusseiboth/android_frameworks_av) | Bit-perfect audio policy for USB DACs. |
| [Wifi](https://github.com/mateusseiboth/android_packages_modules_Wifi) | Wi-Fi power save, PNO, UWB and Wi-Fi after the hotspot. |
| [cros-codecs](https://github.com/mateusseiboth/android_system_cros-codecs) and [cros-libva](https://github.com/mateusseiboth/android_external_rust_cros-libva) | Hardware video decoding over VA-API, with i965's DRM_PRIME import and decoder fixes. |
| [intel-vaapi-driver](https://github.com/mateusseiboth/android_external_intel-vaapi-driver) | The i965 VA-API driver for Intel graphics older than Broadwell (see "Sources"). |
| [Recorder](https://github.com/mateusseiboth/android_packages_apps_Recorder) | Reports a microphone it cannot open instead of crashing (a desktop PC may have none). |
| [KernelSU](https://github.com/mateusseiboth/KernelSU) | KernelSU's module for our kernel (see "Root access"). |
| [broadcom-wl](https://github.com/mateusseiboth/broadcom-wl-linux-mainline) | Broadcom's wl for the BCM4352, BCM4360 and the chips b43 has no firmware for. |

## Build

The ISO build writes `out/lineage-pc.iso`. You can [boot it in QEMU/KVM](#trying-it-in-a-vm)
before writing it to a USB stick.

### Build prerequisites

The build uses the AOSP prebuilts and the following host tools.

- `grub2-mkimage` (Fedora's GRUB 2.12 with `--sbat`), `sbsign` and `sbverify` (sbsigntools), and `openssl`
- `xorriso`, `mtools` and `dosfstools` for the ISO and EFI partition
- `curl`, `rpm2cpio` and `cpio` for fetching and unpacking files

On a host with 32 GB of RAM, use a large zstd zram device and set `GOGC=50 GOMEMLIMIT=20GiB`
for Soong analysis. Keep the `PRODUCT_SOURCE_ROOT_DIRS` exclusions in `device.mk` to skip
other platforms' source trees.

Generate your [Secure Boot keys](#secure-boot-keys-for-your-build) once and use the same pair
for the kernel and ISO. See [Mesa host tools](#mesa-host-tools) for the Meson options and Rust
dependencies.

For X11 support, run `packages/apps/PcWayland/x11/build_bundle.sh` before `m systemimage`.
See the [full build sequence](#building-everything-in-one-command) for the order of the
firmware, browser, accessibility and X11 steps.

### Build the ISO

Run the commands from the Android source root after [syncing the sources](#sources).
The `meson setup ...` line is a placeholder for the [Mesa host build](#mesa-host-tools).

```sh
# once: your Secure Boot key pair (see "Secure Boot keys for your build") and Fedora's shim
device/pc/pc_x86_64/secureboot/make_keys.sh           # -> $PC_SECUREBOOT_KEYS (default ../keys)
device/pc/pc_x86_64/secureboot/fetch_shim.sh          # -> out/secureboot/shim
# once: host tools for Mesa's Intel drivers (needs llvm22-devel clang22-devel libclc22-devel
# libclc22-spirv spirv-llvm-translator22-devel on Fedora 45)
meson setup ... external/mesa3d  # see "Mesa host tools" below
# once: Rust for NVK (see "Mesa host tools")
rustup target add x86_64-linux-android i686-linux-android && cargo install bindgen-cli cbindgen
device/pc/pc_x86_64/kernel/stage_firmware.sh          # /lib/firmware -> vendor/pc/firmware
device/pc/pc_x86_64/kernel/build_kernel.sh            # -> out/kernel-pc (modules signed with your key; builds Broadcom's wl, the FaceTime HD driver, the Surface IR camera driver and KernelSU's module too)
device/pc/pc_x86_64/kernel/fetch_microcode.sh         # -> out/microcode, the early CPU microcode build_iso.py puts in the initrd
source build/envsetup.sh && lunch lineage_pc_x86_64-cp2a-userdebug && m systemimage
python3 device/pc/pc_x86_64/iso/build_iso.py out/lineage-pc.iso   # signs GRUB and the kernel with your key
```

### Building everything in one command

The maintainers run the whole chain with one script, `build-all.sh`. It lives in a private build kit (it also
checks files that are not public: Google's binaries and the signing keys), so it is not in this repository. What it
does is these public steps, in this order, from the top of the tree:

```sh
repo sync -c --no-tags                                            # then, if you have a kernel/pc clone of your own: mv kernel/pc kernel/pc.old first
device/pc/pc_x86_64/patches/apply.sh                              # patches for projects we do not fork
device/pc/pc_x86_64/kernel/stage_firmware.sh                      # firmware for vendor/pc/firmware
device/pc/pc_x86_64/kernel/build_kernel.sh                        # kernel, signed modules, wl, facetimehd, vd55g0, kernelsu
device/pc/pc_x86_64/kernel/fetch_microcode.sh                     # early CPU microcode for the initrd
device/pc/pc_x86_64/browser/fetch_chromium.sh                     # default browser (needs your PC_CHROMIUM_CERT)
device/pc/pc_x86_64/a11y/fetch_a11y.sh                            # BackTalk and eSpeak NG
device/pc/pc_x86_64/secureboot/fetch_shim.sh                      # shim and MokManager
packages/apps/PcWayland/x11/build_bundle.sh                       # out/pc-x11, built in a Fedora container (podman); run before m
source build/envsetup.sh && lunch lineage_pc_x86_64-cp2a-userdebug && m systemimage
python3 device/pc/pc_x86_64/iso/build_iso.py --system out/target/product/pc_x86_64/system.img out/lineage-pc.iso
python3 device/pc/pc_x86_64/iso/make_update.py update out/lineage-pc-update.tar --system out/target/product/pc_x86_64/system.img \
    --flavor microg --bootloader --version "$(date +%Y%m%d-%H%M)"   # the OTA, signed with your Secure Boot key
```

Run `build_bundle.sh` before the system build: `device.mk` reads `out/pc-x11` while Soong analyses the tree, and a
missing bundle does not fail the build, the image just comes out without X11 apps. The same holds for the kernel
modules, the firmware, Chromium and the a11y apps. Check each one inside the image before you use it.

### Building the kernel

- **Source:** `kernel/pc` is plain linux-stable at the tag our kernel uses, with no commits of ours. `local_manifest.xml`
  pulls it (`kernelorg` remote, project `linux`, `refs/tags/v7.2.15`, `clone-depth="1"`), so `repo sync kernel/pc`
  gives the same tree the release builds use.
- **Our changes:** `kernel/patches/*.patch`, the linux-surface sets from `external/linux-surface/patches/7.2` and
  `kernel/patches-on-surface/*.patch`. `build_kernel.sh` applies them to `kernel/pc` at build time and puts the touched
  files back to upstream first, so the source stays at the tag and a rebuild starts clean.
- **Config:** `kernel/fedora-7.2.config`, AOSP's `android-base.config`, `kernel/pc.config` and `kernel/config.d/*.config`,
  merged in that order.
- **Security modules:** `CONFIG_LSM="landlock,selinux"` (#229), in the order of GKI's list. Landlock is what
  Chromium's sandbox asks for; lockdown, yama, integrity, bpf and ipe are built but not started.
- **Key:** modules are signed with your Secure Boot key. Make it once with `secureboot/make_keys.sh`, which writes to
  `$PC_SECUREBOOT_KEYS` (default `../keys`). The build stops without it.
- **Command:** `device/pc/pc_x86_64/kernel/build_kernel.sh` from the top of the tree (`config` only writes the
  `.config`). Outputs go to `out/kernel-pc`: `arch/x86/boot/bzImage` and `modules-install/lib/modules/<release>`,
  including Broadcom's wl, the FaceTime HD driver, the Surface IR camera driver and KernelSU's module.

### Trying a kernel without building Android

The kernel builds without the Android tree, on any Linux machine (an ARM one too, cross-compiling); then
`iso/remaster_iso.py` puts it and its modules into an ISO, without root. The ISO's `system.img` has to be ext4, as
`build_iso.py` writes it: the official ISOs carry it as EROFS (half the download), which `remaster_iso.py` cannot edit
(it changes the image with debugfs), so remaster an ISO built from the same tree:

```sh
# the tree build_kernel.sh expects: kernel/pc (the kernel source as a git repository),
# kernel/configs/b/android-6.12/android-base.config, external/linux-surface/patches/7.2, this repository
# in device/pc/pc_x86_64. On aarch64, also ARCH=x86_64 KERNEL_CLANG=/usr/bin (Debian's clang 18 does).
PC_SECUREBOOT_KEYS=~/keys device/pc/pc_x86_64/kernel/build_kernel.sh all
sbsign --key ~/keys/pc-secureboot.key --cert ~/keys/pc-secureboot.crt \
    --output bzImage.signed out/kernel-pc/arch/x86/boot/bzImage
device/pc/pc_x86_64/iso/remaster_iso.py lineage-pc.iso lineage-pc-test.iso \
    --kernel bzImage.signed --key ~/keys/pc-secureboot.der \
    --modules out/kernel-pc/modules-install/lib/modules/<release>
```

It replaces the kernel, and the modules in `system.img` with their indexes (`modules.dep`, `.alias`,
`.softdep`, `.load`, written as the Android build writes them: run on the official kernel's own modules,
it gives back the official files byte for byte). Everything else stays: boot records, volume name, date
and UUID, GRUB and its menu. A change on the Android side still needs the Android build.

With Secure Boot on, GRUB is still the official one: `--key` puts your key beside it as
`ENROLL_THIS_KEY_TOO_kernel.der`, and `SECURE_BOOT.txt` says to enroll both in MokManager. Without
`--key`, the kernel must be signed with the key that signed the ISO's GRUB. A system installed from this
ISO still takes the official updates, which put the official kernel back.

### Mesa host tools

Mesa 26's Intel drivers precompile OpenCL shaders with `mesa_clc` and `vtn_bindgen2`. Build them on the
host from `external/mesa3d` (LLVM 22, `-Dmesa-clc=enabled -Dinstall-mesa-clc=true`, every driver off)
and copy both binaries to `prebuilts/mesa-build-deps/`, which aospext puts on the PATH. NVK uses them too.

NVK (NVIDIA's Vulkan driver, `nouveau` in `BOARD_MESA3D_VULKAN_DRIVERS`) has its compiler (NAK) and image layout
library (NIL) in Rust. aospext runs `rustc --target x86_64-linux-android` (and `i686-linux-android` for the 32-bit
build) from `~/.cargo/bin` (`RUST_BIN_DIR` changes it), so the build host needs rustup's Rust 1.82 or newer with
both targets, `bindgen` 0.71.1 or newer (it finds the prebuilt clang's libclang through its `llvm-config`) and
`cbindgen` 0.25 or newer, both in `~/.cargo/bin`. Meson downloads the crates NAK uses (`syn`, `proc-macro2`,
`quote`, `unicode-ident`, `paste`, `rustc-hash`) from crates.io on the first configure; for a build without network,
run `meson subprojects download syn-2-rs proc-macro2-1-rs quote-1-rs unicode-ident-1-rs paste-1-rs rustc-hash-2-rs`
in `external/mesa3d` once (git ignores them). The Rust standard library inside NVK unwinds with `libunwind`, which
aospext links in statically.

### Waydroid images

`lineage_waydroid_x86_64-userdebug` builds the system and vendor images for Waydroid, the Android container that runs
on a Linux desktop, with this tree's desktop apps, Mesa and VA-API stack (contributed by jimed-rand, #598). It has no
kernel, no firmware and no installer, and the PC builds don't change. Add `local_manifest_waydroid.xml` to
`.repo/local_manifests/` next to the usual one for Waydroid's HALs and init helpers, run `repo sync`, then
`patches/apply.sh --waydroid` (it also applies `patches/waydroid/`), then `lunch lineage_waydroid_x86_64-userdebug` and
`m systemimage vendorimage`. The board files are in `waydroid_x86_64/`. microG comes in with `WITH_MICROG=true`.
This target isn't built or published by the project, so it may need fixes on a new tree.

## Secure Boot

UEFI boots with Secure Boot on through [shim](https://github.com/rhboot/shim) and a Machine Owner Key (MOK):

```
firmware (Microsoft's keys) -> shimx64.efi (Fedora's, signed by Microsoft)
    -> grubx64.efi (signed with your key, SBAT inside) -> kernel (signed with your key, verified by shim for GRUB)
    -> kernel modules (signed with your key at modules_install; the kernel embeds the certificate)
```

The first start with Secure Boot on: shim cannot verify GRUB yet and opens MokManager. Press Enter on the
error, then any key within 10 seconds, choose "Enroll key from disk", the `LINEAGE_PC` volume and
`ENROLL_THIS_KEY_IN_MOKMANAGER.der`, then "Continue", "Yes" and "Reboot". From then on that computer boots
every build signed with the same key. The ISO carries the same steps in pt-BR and English as
`SECURE_BOOT.txt` (root of the stick's EFI partition and `lineage/`), and its GRUB menu shows them in
"Secure Boot: help (ajuda)". The installer puts shim, MokManager, the signed GRUB and the `.der` in
`EFI/LineageOS` and points the UEFI boot entry at shim; when the key is not enrolled it offers to queue the
enrollment (as `mokutil --import` does), so the next start only asks to confirm it with a password.

The signed GRUB has every command the menu uses built in (`INSTALL_GRUB_MODULES` in `iso/build_iso.py`), `loadenv`
included: "Remember the last choice" in the startup menu calls `load_env`/`save_env` on a 1024-byte `grubenv` next
to `grub.cfg`. Without that module GRUB printed an error at every start (Secure Boot loads no module from disk).
Updates never replaced the GRUB on the ESP, so installs from before it kept one without `loadenv`: an update made
with `make_update.py --bootloader` carries shim, MokManager and the freshly signed GRUB, and pc-installd refreshes the
ESP from it (docs/UPDATES.md, "The loaders on the ESP"). Installers up to 20261208-0310 refuse such a package.
The signed GRUB also carries the menu's fonts (`fonts/pc-16|24|32|40.pf2`, from Roboto, `external/roboto-fonts`, a proportional face that renders cleaner in 1-bit pf2 than the thin mono one) and a
gfxmenu theme with the capybara (`theme/`, `iso/grub_theme.py`) in a memdisk built into the image, since Secure Boot
refuses fonts read from the disk; pc-installd picks the size from the panel. gfxmenu lists entries in one column
(no horizontal layout without patching GRUB), so the theme is a vertical list with icons and the mascot beside it.
`iso/test_grub_menu.py` boots that GRUB (unsigned, Secure Boot off) in QEMU+OVMF to look at the menu.
pc-installd keeps `grubenv` only where GRUB can write it in place (ext4 and the ESP's vfat); on f2fs, btrfs, ntfs,
exfat and the like the menu has no `save_env` and the startup menu page says remembering is unavailable.

### Secure Boot keys for your build

Every build is signed with the builder's own key pair; nothing in the tree holds one.

1. Generate it once: `device/pc/pc_x86_64/secureboot/make_keys.sh`. It writes to `$PC_SECUREBOOT_KEYS`
   (default: `keys/` beside the source tree, e.g. `~/android/keys` for a tree in `~/android/lineage`) and
   refuses a directory inside a git work tree. `PC_SECUREBOOT_NAME` sets the name MokManager shows.
2. Keep the private key out of git and never publish it: `pc-secureboot.key` and `pc-secureboot.pem` (key +
   certificate). Back them up: a new pair means every computer has to enroll again.
3. Build the kernel and the ISO with the same `PC_SECUREBOOT_KEYS`: `build_kernel.sh` signs the modules with
   `pc-secureboot.pem`, `build_iso.py` signs GRUB and the kernel with `pc-secureboot.key`/`.crt` and copies
   `pc-secureboot.der` to the ISO as `ENROLL_THIS_KEY_IN_MOKMANAGER.der`.
4. Users enroll your `.der` in MokManager (above), once per computer.

A build without keys is refused before anything is built, with the missing files and what to run.
`PC_SHIM_DIR` points the ISO build at another `shimx64.efi` + `mmx64.efi` pair (default
`out/secureboot/shim`, filled by `fetch_shim.sh`, which pins the files' SHA-256).

### What Secure Boot changes in the kernel

- Upstream 7.2 has no `CONFIG_LOCK_DOWN_IN_EFI_SECURE_BOOT` (a Fedora patch; the line in Fedora's config
  has no effect), so the lockdown LSM stays at `none`: kexec, `/dev/mem`, debugfs, BPF and the rest behave as
  without Secure Boot. Checked in QEMU: `/sys/kernel/security/lockdown` reads `[none]`.
- IMA's architecture policy (`CONFIG_IMA_ARCH_POLICY`, Fedora's) sees Secure Boot and turns on module and
  kexec signature enforcement: `/sys/module/module/parameters/sig_enforce` reads `Y`. That is why every
  module is signed (`CONFIG_MODULE_SIG_ALL`); `MODULE_SIG_FORCE` stays off, so without Secure Boot unsigned
  modules still load. Android needs no kexec.
- `BoardConfig.mk` sets `BOARD_DO_NOT_STRIP_VENDOR_MODULES`: the build's own strip would drop the signature.
- shim mirrors the MOK list to the kernel, which loads it into its platform and machine keyrings.

### Checking it

`secureboot/sb_boot_test.py out/lineage-pc.iso` boots the ISO in QEMU with OVMF's Secure Boot firmware and
Microsoft's keys (1 GiB, no display): the first start refuses GRUB and the test enrolls the key in MokManager
the way a user does; then the stick and the DVD boot the kernel ("Secure boot enabled" in its log), and
SeaBIOS boots it from the DVD and the stick. Also checked by hand in QEMU: GRUB refuses an unsigned kernel
("bad shim signature"), and a key queued by pc-installd's MokNew/MokAuth code is enrolled by MokManager after
its password and then shows up in `MokListRT`.

## Updates and patches

An installed system updates from the **System updates** app: a whole update (kernel, initrd and system) or a
small patch for one build, as one signed file, from a file or online. `iso/make_update.py` builds them;
`pc-init` applies a staged update (showing an update screen) and lays patches over the system. The update
keeps the previous system behind the GRUB entry "previous system". The format is in
[docs/UPDATES.md](docs/UPDATES.md). Contributors can test their own patches on their hardware with **Developer mode**
in System updates: off by default, it accepts patches signed with their own key (`make_update.py keygen` and
`patch --sign-key`; docs/UPDATES.md, "Developer mode").

### Testing your own patches (developer keys)

Developers can build a patch with their own change and install it on their own computer, without the project's
keys. System updates has a **Developer mode** for that. It is off by default, and only the person at the computer
turns it on.

1. Make a key pair once. The private key stays on your computer (0600, in a 0700 folder); the command prints the
   fingerprint the app shows.

   ```sh
   python3 device/pc/pc_x86_64/iso/make_update.py keygen ~/.pc-dev-key
   ```

2. Build a patch for the exact build installed on the test computer (`--base` is that build's system image) and
   sign it with your key. List each changed file with `--file`.

   ```sh
   python3 device/pc/pc_x86_64/iso/make_update.py patch out/my-fix.tar --name my-fix --description "My fix" \
       --base system.img --file system/vendor/bin/hw/android.hardware.health-service.pc \
       --sign-key ~/.pc-dev-key/developer.key
   ```

3. On the test computer, open System updates > Developer mode, read the warning, turn it on and pick
   `developer.pub.pem`. Check that the fingerprint matches the one `keygen` printed.
4. Open `my-fix.tar` in System updates > Patches > Apply a patch and restart. The patch shows as a developer patch.

What a developer key can and cannot do:

- It signs patches only. A whole update or a patch that replaces the startup menu's loaders (`--bootloader`) needs
  the project's key, and `make_update.py` refuses `--bootloader` with `--sign-key`.
- Official patches and updates keep working while Developer mode is on.
- Turning Developer mode off removes the key and every patch signed with it; a restart brings the system back as it
  was.
- With Secure Boot on, a patch that replaces the kernel only starts if its kernel is signed with a key enrolled in
  MokManager. A patch of other files needs no Secure Boot key.

The format, the checks pc-installd runs and the app protocol are in [docs/UPDATES.md](docs/UPDATES.md),
"Developer mode".

## Layout of an install

```
<partition>/lineage/
    kernel            bzImage
    initrd.img        CPU microcode cpio, then pc-init (gzip'd cpio)
    system.img        or system/ (the image's files extracted)
    system.old.img    previous system after an update (or system.old/)
    data.img          or userdata/ (created on first boot); encrypted only if asked at install (see Data encryption)
    install-<id>.id   written by the installer; GRUB and pc-init find the folder by it
    misc.img          the bootloader message (1 MB, made by pc-init): how Erase all data reaches pc-init
                      (see Factory reset)
    addons/           add-on images laid over the system (see Google services)
    patches/          patch images for one build, written by System updates
    metadata/pc-logs/ logs of the last three boots: boot-1 is the latest (kernel.txt, logcat.txt,
                      media.txt with the video decoders' lines);
                      after a kernel panic, the crashed boot's pstore/ holds its last kernel messages
                      (efi_pstore is on; the next boot copies it and frees the firmware's variables);
                      acpi/ holds the firmware's DSDT, SSDTs and NHLT
```

On UEFI the installer puts shim, MokManager and GRUB in `EFI/LineageOS/` on the ESP (`shimx64.efi`,
`mmx64.efi`, the signed `grubx64.efi` and the `.der` from the ISO), adds a UEFI boot entry for shim, and
fills `EFI/BOOT/` (shim as `BOOTX64.EFI`, GRUB and MokManager beside it) only when it is empty or ours. On BIOS it writes `grub-pc/boot.img` to
the disk's first sector and `grub-pc/core.img` before the first partition (a GPT BIOS boot partition, the GPT
gap or the MBR gap), and keeps GRUB's modules and menu in `pc-grub/` on the install's partition. Every menu
lists every install on the computer plus the other systems it finds (Windows, other Linux).

Kernel command line: `pc.src=<folder>` (default `lineage`), `pc.live=1` (data in RAM),
`pc.persist=1` with `pc.live=1` (data in `LineageOS/userdata.img` on the stick, see below), `pc.addons=0` with
`pc.live=1` (leave out the add-on zips of `lineage-pc-addons/`, see "Google apps in the live session"),
`pc.previous=1` (boot the previous system), `pc.apex_reset=1` (remove the decompressed APEXes once), `pc.ksu=0`
(start without KernelSU, which is otherwise loaded before Android starts unless Settings > System > KernelSU is off;
`pc.ksu=1` loads it even then, see "Root access"), `pc.id=<id>` (only a folder holding `install-<id>.id`; the
live ISO uses `pc.id=live`, so a USB stick and an installed system never boot each other; a live boot also
requires the folder's `kernel` to be the running one, read from the bzImage's version text, so an older live ISO kept on an
internal disk is skipped and the stick that was booted is used, #290 #410), plus `androidboot.hardware=pc` and
`firmware_class.path=/vendor/firmware`, `printk.devkmsg=on` (init and apexd lines are not rate limited). The system image or folder must live on a Linux file system
(ext4, f2fs, btrfs) when extracted; on NTFS/exFAT/FAT32 use `system.img` and `data.img`. There `/metadata` is
`metadata.img` too (64 MB ext4, #410): those file systems keep no owners or SELinux labels, and Android's init needs both
there. The installer makes it, and pc-init makes it on the first boot of an install without one (from
`persist/metadata.pcx` in the initrd; when that fails, `/metadata` is RAM for that boot). `metadata/pc-logs` and
`metadata/pc-firmware` stay in the folder, bound into it, and `metadata/pc-encrypt` is copied in.

pc-init looks for the folder on every disk 60 times, a second apart. When no disk holds it, the last lines
before "install folder not found on any disk" list what the kernel found: each disk (`disk sda: internal disk
<model>, <size>`, a stick shows as `USB stick`), each USB device that is not a hub (`USB device 2-1.2:
<vendor>:<product> <name>`, with `, storage, driver usb-storage` or `, storage, no driver` for a mass storage
device) and the number of USB buses. So a photo of that screen tells a stick the kernel never saw from one it
saw only as a USB device (#574).

A USB stick that answers "medium not present" after the firmware booted from it (the kernel attaches it as a
removable disk with no size, `[sdb] Media removed, stopped polling`, and every mount gets ENOMEDIUM) is woken
during the scan: after 5 seconds pc-init sends it START STOP UNIT with start and load, after 15 it turns the
stick's USB port off for 2 seconds and on again through the port's `disable` attribute, as pulling the stick out
and plugging it back would. Each step runs once and only on removable SCSI disks with no size. The lines
`disk sdb, no medium, test unit ready: status 0x02, host 0x00, sense 2/3a/00` say what such a disk answered,
and the halt screen repeats them (#574).

### Persistent live USB

The GRUB entry **LineageOS (persistent: keep data on the USB stick)** keeps apps, settings and files on the
stick instead of RAM. The first boot asks the size in GB on the screen (Enter, or 60 seconds without an
answer, takes the default: 8 GB or what fits) and creates `LineageOS/userdata.img` on the partition that
holds the ISO: Ventoy's exFAT, or the stick Rufus made in ISO mode (FAT32 holds at most 4 GB). The next
boots mount it again without asking. `LineageOS/misc.img` beside it holds the bootloader message, so Erase all data
works on the stick too (see Factory reset). `pc-init` writes a small empty ext4 from the initrd (`build_iso.py`
keeps only its non-zero blocks), grows the file and then the file system online. A stick written as a disk
image (iso9660, DD mode) has no writable partition: that boot keeps the data in RAM and says so.

## Factory reset

**Settings > System > Reset options > Erase all data** works although there is no recovery and no misc partition
(#531). On a phone the button makes system_server ask uncrypt to write the bootloader message (BCB, the first 2 KB of
the misc partition: `boot-recovery` with `--wipe_data`), then restarts into recovery, which formats `/data` and
`/metadata`. Here uncrypt found no `/misc` in the fstab, system_server stopped at "rebootRecoveryWithCommand failed to
setup BCB", and nothing happened.

- **The message.** `misc.img` (1 MB) in the install folder is the misc partition. pc-init makes it on any boot that
  finds none, attaches it to a loop device that stays after Android starts, and makes `/dev/block/pc-misc` for it
  (`rootdir/fstab.pc` has the `/misc` line, `sepolicy/vendor/file_contexts` labels the node `misc_block_device`). So
  uncrypt, init and vold write the message as on any Android device: they all find misc through the fstab's `/misc`
  line. The name is our own, not `by-name/misc`, which ueventd gives a GPT partition called `misc` on a boot device
  (a phone's disk, an Android-x86 install): the message never lands on another system's partition, and pc-init
  replaces whatever has the name before Android starts. A persistent live stick keeps it in
  `LineageOS/misc.img`, next to `userdata.img`; the live ISO in RAM, where the restart alone starts a new session.
- **The wipe.** On the next boot pc-init reads the message before anything mounts the data. With `--wipe_data` (or
  `--wipe_ab`) it does what recovery would: `data.img` (or the persistent stick's `userdata.img`) is formatted in
  place with the empty ext4 of `persist/userdata.pcx` (verity and encrypt, like the installer's), after freeing all
  its old blocks, and grows back to the file's size once mounted (pc-init grows `data.img` on every boot, as it does
  the stick's `userdata.img`, so a resize that failed is tried again on the next one); a `userdata/` folder is
  emptied; `metadata.img` is made again from `persist/metadata.pcx`, and a `metadata/` folder loses everything except
  `pc-logs`, `pc-firmware` and `pc-encrypt`. The system, `system.old`, the add-ons, the patches, the boot logs, the
  install id and the startup menu stay. Encrypted data needs no keys to go: the new data is encrypted again on its
  first start when the install asked for it (`pc-encrypt`, see Data encryption). `--shutdown_after` powers the PC off
  at the end, as recovery would.
- **The old blocks.** On ext4, btrfs and f2fs pc-init punches holes over the whole file, as recovery discards a
  partition. FAT, exFAT and NTFS punch no holes, so there the file is cut to nothing and grown back to its size, as the
  installer makes a new `data.img`: exFAT and NTFS read the new room as zeros without writing it (fast), FAT writes the
  zeros itself (as slow as making the file; the screen says to wait). Nothing of the old data can then be read through
  the file. The freed clusters keep their old bytes on the disk until something reuses them, as with any deleted file,
  so unencrypted data on those disks is not erased against disk recovery tools. The size to keep is noted in the
  message first (`--pc_data_size=`), so a power cut between the cut and the growth leaves no smaller `data.img`.
- **Then** the message is cleared and the system starts as new, into the first-run setup. Before erasing anything
  pc-init writes the request back to `misc.img` in its own words, and erases nothing when that write fails, so a
  `misc.img` that takes no writes can never repeat the wipe. The request goes once the new data is mounted and before
  Android starts on it: a power cut during the wipe makes the next boot start it again, and data Android has used is
  never erased by the same request. When only `/metadata` could not be erased (no room for the new `metadata.img`, a
  file that will not go on exFAT or NTFS), the message keeps that step alone, `--pc_metadata_tries=N`, and the next
  boots erase `/metadata` again, three tries in all, without touching the new data. When the data itself could not be
  erased and the old data still mounts, `/metadata` is kept, the request goes and Android starts as before.
- **Other messages** are logged and cleared, and nothing is erased: `adb reboot recovery`, `adb reboot bootloader`,
  a quiescent reboot, and `--prompt_and_wipe_data` (RescueParty's last step, or a failed encryption setup), for which
  recovery would first ask the person.

- **A request waits for the next boot, however late.** When the PC goes off after the button wrote the message but
  before it restarted (a power cut, a forced power off), the wipe runs on the next boot, even days later.
- **The label.** pc-init makes the node before SELinux is loaded, so it starts without a label; init's recursive
  restorecon of `/dev/block` (`SelinuxRestoreContext`, second stage, before ueventd and any service) gives it
  `misc_block_device` from `sepolicy/vendor/file_contexts`, the type uncrypt and init may write. On a running system
  `ls -Z /dev/block/pc-misc` shows it.

Every step is in the kernel log of that boot (`metadata/pc-logs/boot-1/kernel.txt`, the `pc-init:` lines with
"bootloader message" and "factory reset"). The installer removes `misc.img` when it writes new data, so a request
left by the system it replaces never reaches the new data, and on uninstall.

## Dual boot with Windows: the hardware clock

Windows keeps the PC's hardware clock (the RTC) in local time; Android, like Linux, keeps it in UTC. On a PC that
also starts Windows the clock is then off by the time zone after switching systems (#252). **Settings > System >
Date & time > Hardware clock in local time** (off by default) makes Android keep the RTC in local time too, like
`timedatectl set-local-rtc 1` on Linux. It is the property `persist.sys.pc.rtc_local` (`1`/`0`); until the switch
is touched, `androidboot.pc.rtc_local=1` on the kernel command line (the startup menu's kernel options) turns it
on, so it can be set before the first start. The first-run setup's "Time zone and clock" page has the same switch.

Both directions live in system_server (`SystemClockTime`, `services/core/jni/com_android_server_SystemClockTime.cpp`
in frameworks/base pc), which already owns `/dev/rtc0`, the right to set the clock and the time zone:

- Boot, in this order: the kernel (`CONFIG_RTC_HCTOSYS`) sets the clock from the RTC as UTC; init.rc's `sysclktz 0`
  keeps the kernel's time zone at UTC (no kernel "warp"); `post-fs-data` loads the persistent properties (the
  setting and `persist.sys.timezone`) and apexd mounts the time zone data; then system_server starts, and
  AlarmManagerService's start (`SystemClockTime.initializeIfRequired`) reads the RTC again as local time in that
  zone (DST decided by the zone for that date) and moves the clock by the offset. Only while the clock still
  matches the RTC read as UTC, so a system_server restart or a clock already set from the network is left alone.
  Daemons that start before system_server see the uncorrected time for those seconds.
- Writing: every time Android sets the clock (network time, the person) the RTC gets local time, and at every
  shutdown and restart from the power menu (`ShutdownThread`) the RTC is written once more in the current mode.
  That carries a change of the switch, of the time zone and of DST to the next start, in Android or in Windows.
  The kernel's own 11-minute RTC update (`CONFIG_RTC_SYSTOHC`) only runs for NTP through `adjtimex`, which
  Android does not use.

Limits: after a power cut, a forced power-off or `adb reboot` right after changing the switch or the time zone,
the next start reads the RTC in the old mode; and a DST change while the PC was off moves the clock by an hour.
Network time corrects both as soon as the PC is online (Windows has the same DST limit).

## Data encryption

Data encryption is **off by default**. A person who wants it turns on **Encrypt data** in the installer when
installing, and the new data is encrypted with Android's file-based encryption (FBE): each person's files, and their
names, are encrypted with a key that only exists in the clear while that person is signed in with their PIN, pattern
or password, as on a phone. Settings > Security shows "Encrypted".

- **The opt-in.** The installer's switch (off unless touched, only for new data) makes `pc-installd` write an empty
  file, `pc-encrypt`, in the install folder's `metadata/`, which pc-init mounts as `/metadata`.
  `rootdir/pc-crypto.sh` (init.pc.rc, `on fs`) reads it. An install without the file stays unencrypted, as before.
  The switch is offered for the data image (`data.img`) and for a `userdata/` folder on an ext4 partition: for the
  folder the installer first turns on the partition's ext4 `encrypt` feature (`tune2fs -O encrypt`, partition
  unmounted). On any other file system it removes the marker. A new install, or one whose data was removed, is the only
  way to get encryption: an update or an install that keeps its data never changes it.
- **What decides, by what `/data` holds and the marker:**

  | `/data` | no marker | marker `/metadata/pc-encrypt` |
  |---|---|---|
  | new (no `/data/misc` yet) | not encrypted | encrypted, if the file system can hold it |
  | already encrypted (`/data/unencrypted`) | stays encrypted | stays encrypted |
  | used without encryption | stays as it is | stays as it is |

- **Which data can be encrypted**: `data.img` made by the installer (ext4 with the `encrypt` feature,
  `-O verity,encrypt`; the feature alone encrypts nothing) and the persistent live USB's `userdata.img` (also made
  with the feature, but it has no marker, so it stays unencrypted). A `userdata/` folder is encrypted only when the
  file system it sits on has the ext4 `encrypt` feature (or f2fs's), which the installer gives an ext4 partition when
  asked; tmpfs (the live ISO without persistence), NTFS,
  exFAT and btrfs cannot hold encrypted files and stay as they are.
- **Existing data cannot be converted.** FBE cannot be turned on over files that exist: vold sets an encryption
  policy on `/data/data`, `/data/misc` and the other directories, and the kernel refuses a policy on a directory that
  is not empty, which would reboot the PC at every start. So the choice exists only when the data is new (a new
  install, or one whose data was removed); adding the marker to an install with data changes nothing. To encrypt an
  existing install, back up and install again without keeping the data. The marker's answer becomes
  `ro.crypto.state` and `ro.crypto.type`. pc-init can now erase the data (see Factory reset), but an "Encrypt" button
  that writes the marker and erases the data from a running system is not done.
- **How**: `rootdir/fstab.pc` has a `/data` line with `fileencryption=aes-256-xts:aes-256-cts:v2` that vold reads
  (nothing mounts from it; pc-init mounts `/data`). The kernel already has `FS_ENCRYPTION`, inline crypto and the
  AES-NI/XTS code. There is no metadata encryption (it needs `dm-default-key`, which only Android's common kernels
  have): file contents and names are encrypted, sizes, timestamps and the directory layout are not. `/metadata` (the
  install folder's `metadata/`, with the boot logs), the system image and the boot files are not encrypted either.
  A CPU without AES instructions runs AES in software (slow); Adiantum is not selected.
- **Updates and "previous system".** vold keeps the keys in `/data/unencrypted` and `/data/misc/vold`, wrapped by
  KeyMint. An update with a newer security patch upgrades them to its patch level; AOSP's KeyMint then refuses them
  to an older system, which would leave "previous system" unable to open the data. Our patch
  `patches/system/keymaster` lets the software KeyMint use keys of a newer patch level as they are (it has no
  rollback protection to keep). The check runs in the older system, so the previous system must itself be a build
  with this patch.
- **First start message.** pc-init cannot read file names in encrypted data, so it takes `/data/system_de/0`
  (made by vold on the first start, in a folder that is never encrypted) as "started before" when
  `/data/unencrypted` exists.
- **What the protection is worth without a TEE.** Android ties each person's key to their credential through
  the synthetic password: the credential is stretched with scrypt and combined with a KeyMint key and a Gatekeeper
  handle. A phone has the keys and the guess counter in a secure processor; a PC here has none. KeyMint is AOSP's
  software implementation (`android.hardware.security.keymint-service`, "Insecure KeyMint HAL"), whose root key is
  a constant (all zeros), and Gatekeeper and its failure counter are software on the same disk. Someone who holds
  the disk can therefore guess credentials offline at the speed of scrypt, with no limit on attempts. A long
  password or passphrase protects the files; a 4 to 6 digit PIN or a pattern does not. A person without any
  credential, and the system user's device-encrypted storage (the login screen, apps' device-protected data), have
  keys that open without a secret: they are not protected against a stolen disk. The machine must also be off or
  signed out when it is taken: a signed-in person's key is in memory.
- **TPM**: the kernel has the TPM 2.0 driver and trusted keys. The right fix is to seal KeyMint's root key (and a
  Weaver-like slot with the TPM's lockout counter) in the TPM, bound to the Secure Boot state, as BitLocker and
  systemd-cryptenroll do; that makes the disk useless without this motherboard and rate-limits PIN guesses. Not
  done: it needs a TPM client in the Rust KeyMint TA and hardware to test on. MacBooks have no TPM (T2 Macs have a
  Secure Enclave Linux cannot use).

## Linux terminal

**Terminal** ([PcTerminal](https://github.com/mateusseiboth/android_packages_apps_PcTerminal)) runs Linux
containers, in the spirit of distrobox: it installs a distribution from images.linuxcontainers.org and opens
a shell in it. The root service `pc-containerd` runs each container in its own namespaces and cgroup. Linux
apps of the containers open as windows of their own through PcWayland (Wayland, and X11 through the
X11 bundle at `/system_ext/pc-x11`, built from `packages/apps/PcWayland/x11` into `out/pc-x11`).
The details are in the app's README.

- A container's home is the person's Android storage, and the drives Android sees (USB sticks, SD cards)
  show under `/media`, also while plugged in.
- **USB devices and drives** (Terminal's USB button): a whole USB device can be shared with a running container
  (it shows at the same `/dev/bus/usb/BBB/DDD`, so libusb tools such as flashrom work), and a USB drive Android
  mounted can be given to a container as a whole disk (`/dev/sdX` and its partitions, for `fdisk`, `dd`,
  `mkfs`): Android ejects it first and mounts it again when it comes back, is unplugged or the container stops.
  Inside a container, file systems mount only through FUSE drivers (ntfs-3g), not with a plain `mount`.
- **Window buttons**: new containers set GTK's title bar layout to minimize, maximize and close (GNOME's default
  shows only close); a layout the person set stays.
- The Terminal also opens an **Android shell** as `adb shell` gives it; with **Rooted debugging** on in
  Developer options it opens as root, as `adb shell` after `adb root`.
- The kernel carries what containers need: namespaces and cgroups, id-mapped mounts on vfat, exFAT, ext4 and
  ntfs3, System V IPC (Steam, Wine, X11 shared memory), TUN and the bridge, binfmt_misc.
- `device.mk` installs `PcTerminal`, `pc-containerd` and `PcWayland`, and the build adds their SELinux
  policy (`BoardConfig.mk`). The Connectivity fork keeps the containers' local network access.
- The image downloads come from the app, over the network, on the first install of a distribution.

The Android Virtualization Framework is still in the build (`device.mk` inherits
`packages/modules/Virtualization/build/apex/product_packages.mk`; remote attestation is off, and a PC has no
pKVM, so only non-protected VMs). `terminal/pc-hypervisor.sh` runs at `post-fs`: when the kernel registered
the kvm device (VT-x/AMD-V on in the firmware) it sets `vendor.pc.kvm`, and `init.pc.rc` then sets
`ro.boot.hypervisor.vm.supported` (and the memory balloon property). `terminal/pc-terminal-default-permissions.xml`
grants the AVF terminal its permissions. Containers do not depend on it.

SELinux is permissive. For enforcing, the services' policy lives in system_ext private policy
(`SYSTEM_EXT_PRIVATE_SEPOLICY_DIRS`), as crosvm and virtmgr need.

**System tray**: the tray icons of Linux apps (StatusNotifierItem: Steam, Qt, GTK and Electron apps) show left of the
status icons, in the top bar or at the taskbar's end in the single bar layout. A click activates the app or opens its
menu, a right click (or a long press) opens the menu, the middle button and the wheel go to the app, and passive icons
and those past the fifth are behind an arrow. `pc-tray` in each container's session feeds PcWayland, which SystemUI
binds in the person's user (PcWayland's README, "System tray").
Old X11 apps that only know the XEmbed tray show there too, through `pc-tray-x11`; their menu is the app's own X11
window, so it does not open next to the icon.

## Wallpapers

Styles & wallpapers lists an **Unsplash** category with 24 built-in wallpapers (`PcWallpapers`, from `vendor/pc/ui`).
Each one shows its title and "Photo by <name> on Unsplash", and the preview links to the photo's Unsplash page. The
photographers are Luca Micheli, Martin Martz and Plufow Le Studio; the photos are free to use under the
[Unsplash License](https://unsplash.com/license). Thanks to davewuk, who selected them in issue #264. The credits of
every image are in `vendor/pc/ui/wallpapers/CREDITS`. The default wallpaper is unchanged.

## Editing an app's icon and name

The menu of an app (long press or right click) has **Edit** on the desktop, All Apps, the taskbar, its app list and
search results. It opens a dialog with the app's icon and name. Tap the icon to pick another: the app's own icon, an
icon of any installed icon pack (a searchable grid, the pack's own match for the app first), or an image from the
gallery or the files (copied into the launcher's private storage and scaled to the icon size). **Reset** gives back the
original icon and name.

The choice is kept per app and user in the launcher's own preferences (`icon_overrides`, the images in its `files`
folder) and applied by `IconCache` over what it loaded, so it wins over the global icon pack (Settings, Desktop) and
shows everywhere the app does; saving or resetting refreshes the icons without a restart. If the chosen icon pack is
uninstalled, the app goes back to the global pack's icon or its own.

## First-run setup

The first start of an installed system runs a setup in the style of GNOME's initial setup, for a PC screen
(keyboard and mouse first, touch too), light or dark with the system. It is `pc.PcSetupActivity` in
[SetupWizard](https://github.com/mateusseiboth/android_packages_apps_SetupWizard), a Compose window with a hero
panel, step marks and Back, Skip and Next (Alt+Left and Alt+Right work anywhere). Pages in order (`PcPage`):

1. **Welcome**: the language (searchable).
2. **Accessibility**: Ctrl+Alt+Z runs the accessibility shortcut (`KeyGestureController`), once a feature is set for
   it, and a button opens the accessibility settings. It comes right after the language, so someone who needs it finds
   it before anything else.
3. **Keyboard**: the layout of the physical keyboard (Japanese OADG109A included) with a field to try it.
4. **Network**: Wi-Fi networks and the password; a cable counts as connected; Skip when offline; saved networks join
   with no password.
5. **Google apps**: installs the `google-apps` add-on through System updates (download, apply, restart), or says it
   can be added later in System updates > Add-ons. Only shown when the Google apps are not in and not waiting for the
   restart.
6. **Time zone and clock**: time zone search, the 24-hour switch and **Hardware clock in local time** for a dual boot
   with Windows (the property `persist.sys.pc.rtc_local` of "Dual boot with Windows: the hardware clock", the same
   switch as in Settings).
7. **Your name**: the user's name, the one the login screen shows. With Google apps it also shows the Google
   account, with the button that opens the add-account flow of Google Play services.
8. **Restore apps and data**: from a backup (the page says so when no backup app is installed).
9. **Screen lock**: none, a PIN or a password.
10. **Taskbar**: single bar, two bars or classic with live previews; writes `pc_single_bar` and `pc_classic_bar` as
   Settings > System > Taskbar does, when the page is left.
11. **Appearance**: light, dark or automatic (UiModeManager) and an accent color (the preset Wallpaper & style stores
   in `theme_customization_overlay_packages`), applied at once.
12. **Privacy**: location (with Google Location Accuracy when Google apps are in, microG's online location service
   on microG) and diagnostics, the same consents the classic pages wrote.
13. **Ready**: summary and Start.

The LineageOS pages that still make sense on a PC (device specific pages and biometrics) sit between the two pieces,
after Your name; SIM, recovery update, navigation, theme and the old Location and Features pages are not in the PC
script (`raw/pc_wizard_script.xml`). The setup leaves three-button navigation as it is (LineageOS's setup turned
gestures on as it started); gestures are used only when the person picks them in Settings.

- **People added later** (on the login screen or in Settings > Users) get the PC setup too, with only the pages that
  belong to the person: Welcome, Accessibility, Keyboard, Your name, Restore, Screen lock, Taskbar, Appearance, Privacy
  and Ready (`raw/pc_wizard_script_user.xml`). The network, the Google apps, the time zone and the hardware clock
  belong to the whole PC, and the first person already chose them.
- **With Google apps** (the add-on put in by the installer, or an install of the former Google apps edition): Google's
  own setup runs first (welcome, network, account), unchanged. Its script (`raw/wizard_script.xml`) then hands over to
  the PC setup (`pc_phase=gms`: Accessibility, Keyboard, Time zone, Your name, Taskbar, Appearance, Privacy and Ready,
  without the pages Google already showed), whose Ready page sets `device_provisioned` and `user_setup_complete` (what the old Finish
  page did) and goes on to Google's exit step.
- **Live session** (`pc.live=1` on the kernel command line): the setup never shows. At every start SetupWizard sets the
  provisioning flags, turns off its own and Google's setup screens and goes to the launcher; language is the build's
  default and the time zone stays as it is. A Google account can be added later in Settings.
- **Settings carried from the live session**: if the installer wrote `/data/misc/pc-setup/carry.conf` into the
  installed system (UTF-8 `key=value` lines: `time_zone`, `locales`, `keyboard_layouts`, `night_mode` 0 auto, 1 no, 2 yes,
  `time_24h` 0 or 1, `source=live`), SetupWizard applies it when it starts, shows "Kept from your live session" on
  the matching pages and deletes the file; bad lines are ignored. The folder belongs to uid system (`0770`) and has the
  label `pc_setup_data_file` (`sepolicy/private/pc_setup.te`). Wi-Fi networks come with the copied saved networks
  and show as saved on the Network page.

## First start message

A first start (new user data, the live ISO, or the first boot after an update) takes a while before
SurfaceFlinger runs and the boot log starts: the system unpacks the compressed APEXes (`apexd`, awaited at
`post-fs-data` in `init.rc`) and compiles ART. `pc-init` covers that gap from the initrd, before Android's init, with
the system's own **`pc-prepare`** (`bootlog/pc_prepare.cpp`): the capybara with a ring turning around it, "Preparing
the system", the stage, a bar and the last lines of the kernel's log, where Android's init and apexd write too. In
English, Portuguese or Spanish (the update's language after an update, English otherwise).

- It is a static program, and draws straight on the graphics cards (DRM dumb buffers), on every connected output.
  The card changes under it: the driver (a module) unplugs the firmware's screen (simpledrm), and `pc-prepare` opens
  the new card and goes on.
- The compositor needs to be the card's master. `pc-prepare` is master only while a call needs it, stops for good
  when init starts the compositor (it reads that in the kernel's log) and only writes to its buffers from then on,
  until the boot animation starts. drm_hwcomposer also tries again for a moment if the card is busy.
- The picture (`bootlog/prepare_scene.*`) has no Android or DRM in it. Its images and texts come from
  `bootlog/prepare/make_assets.py`; run it after changing a text.
- `pc.prepare=1` on the kernel's command line (edit the GRUB entry with `e`) shows it on any boot, to look at it.
- Without the program in the system, or when it cannot draw, `pc-init` writes the same message as text on
  `/dev/tty0`, after putting the console back in text mode: the update screen leaves it in graphics mode, where it
  draws nothing (this is why the screen was black after an update).

After the first start, the system's compressed APEXes sit decompressed in `/data/apex/decompressed`. When
the system build changes (a staged update, the installer, a new `system.img`), `pc-init` notes the build in
`/data/.pc-apex-build` and removes those files before Android starts, so apexd decompresses the new ones;
without it a PC stopped at "Starting Android" on every boot after an update.

A power cut can damage those files while the build stays the same, and the system then loops before the
screen (init kills the services, `sys.init.updatable_crashing=1`, again and again). `pc-init` counts the boots
of an installed system in `/data/.pc-boot-attempts`; an init action on `sys.boot_completed=1` (`init.pc.rc`)
removes the file once a boot really finished. When two boots in a row never finished, the next one logs
`two starts did not finish: decompressed APEXes removed`, removes `/data/apex/decompressed` (updated APEXes
in `/data/apex/active` stay) and starts. A slow first start is not affected, as it finishes and clears the
count. The same cleanup can be forced once: in GRUB press `e` on the Lineage entry, add `pc.apex_reset=1` at
the end of the `linux` line and press Ctrl+X. The live ISO never counts or cleans.

Not covered: the seconds before it (GRUB loading the kernel and initrd, finding the install folder and
mounting the system). The update screen has its own picture.

## Boot log

The boot animation is a terminal showing the live log (`logcat -b all`: kernel, main, system, events),
colored by priority, with the time since boot, the current stage, a progress bar driven by the
`boot_progress_*` events and the logo in the corner. It is the native version of the boot log of the
[HY300 projector build](https://github.com/mateusseiboth/hy300-rk3566/tree/main/android/bootlog), with the same
log model, stages and look: C++ drawing on the CPU into a SurfaceFlinger layer, so the log shows as soon
as SurfaceFlinger is up, with no Java VM competing with zygote.

- `bootlog/pc-bootlog.rc` overrides frameworks/base's `bootanim` service with `/system_ext/bin/pc-bootlog`.
  SurfaceFlinger starts that service with `ctl.start` after setting `service.bootanim.exit=0`, and
  WindowManager sets the property to 1 and waits for the service to stop before turning the screen on;
  nothing else changes. The override lives on system_ext because init refuses a vendor file overriding a
  system service.
- It runs as user `graphics` with the `log` group (logd hands every buffer to that group; no root) in the
  `bootanim` domain: `sepolicy/private` (system_ext private policy) labels the binary `bootanim_exec`,
  lets the domain read the log (`read_logd`) and run the stock animation.
- The drawing runs in a child process. When it cannot draw (no display, no font, no surface) or dies
  before the boot asked the animation to leave, the service process runs the stock
  `/system/bin/bootanimation` in its place, keeping the pid WindowManager watches.
- It leaves when `service.bootanim.exit` goes from 0 to 1 or when `boot_progress_enable_screen` shows up
  in the log; it never holds the boot. A 10-minute guard hands over to the stock animation.
- Text: DroidSansMono glyph strips with ASCII and Latin-1 (`bootlog/font/`, made on the host by
  `font/make_font.py`), 12x22 or 17x32 at an integer scale, picked for about 48 rows on the short side
  of the screen, or larger on a dense display. 1080p shows a 158x45 terminal. The log and the stage
  names are decoded as UTF-8, so Portuguese keeps its accents; characters outside Latin-1 show as `?`.
  Stage names in Brazilian Portuguese or English, from `persist.sys.locale` (`ro.product.locale`
  before the user picks one).
- Logo: `bootlog/logo.png`, scaled once at boot to a fifth of the short side; the terminal's purple and
  orange come from it.
- Settings > System > **Boot log** (`persist.sys.pc.bootlog`) turns it off: the stock animation runs instead. So does
  `androidboot.pc.bootlog=0` on the kernel command line. The logs are saved either way.
- `adb shell /system_ext/bin/pc-bootlog --test` draws for 15 s over the running system.

The model and the drawing (`bootlog_model.*`, `bootlog_render.*`) have no Android dependencies:
`bootlog/test_bootlog.py` builds their gtest suite with the host compiler, using the tree's
`external/googletest` (outside the tree, set `ANDROID_BUILD_TOP`); in the build it is `pc-bootlog-test`.

## Logs and panics

The logs of the last three boots are in `metadata/pc-logs/boot-N/` of the install folder (`pc-init` writes
the kernel log from the start, `logcat -b all` follows from `post-fs-data`), readable from the PC's other
system, so a boot that never reaches the screen is still logged. `media.txt` keeps the video decoders' lines (the
Codec2 service, `pc_vadec`, MediaCodec, mpv) apart, so an app that crashes in a loop and fills `logcat.txt` does not push
them out. They belong to the `system` group, so
**Diagnostics > Logs > Save logs** puts them in its zip (`boots/`), after the next good start. A kernel panic shows
the "pc" screen (`kernel/patches/0007`: the reason in plain words, the function it happened in, the process, the
computer, the last kernel messages in colors and a capybara in ASCII when there is room) and is kept: `efi_pstore` is on, and the next boot copies `/sys/fs/pstore` to the
crashed boot's `pstore/` and deletes it. A driver that hangs in a device suspend or resume callback is logged with its
stack after 60 s and panics, kept in pstore, after 120 s (`CONFIG_DPM_WATCHDOG_WARNING_TIMEOUT` and `_TIMEOUT`, the
kernel's maximum): the nvme driver gives up on a command an SSD ignores in suspend after its own 60 s admin timeout and
the sleep goes on, which a 60 s panic cut short (Samsung PM9B1, #351). A module that ueventd has been loading for
10 s without an answer holds the coldboot until apexd-bootstrap gives up and the PC restarts (amdgpu on a Lenovo
E41-25, #435), and this kernel has no hung task detector: `pc-init`, which copies the kernel log, then writes once per
boot the kernel stack of every ueventd thread (where each `finit_module` waits), SysRq `w` (the tasks blocked in D
state) and SysRq `l` (what each CPU runs) into `kernel.txt`. On the live ISO the logs go to a folder on the stick's partition.
`pc-bootlog.sh` also copies the firmware's ACPI tables that describe the devices (the DSDT and every SSDT, dynamic ones
as `dynamic_ssdtN.dat`, and the NHLT, `nhlt.dat`, which says on which PDM controller an Intel DSP's digital microphones are,
#597) to `metadata/pc-logs/acpi/` at each start, named as `acpidump -b` names them (`dsdt.dat`,
`ssdt1.dat`), so `iasl -d` decompiles them; Diagnostics puts them in its zip unchanged (`acpi/`). Only root can read
`/sys/firmware/acpi/tables`, and other tables are left out (MSDM holds a Windows key). A sleep that hangs is traced
with the sleep trace (see "Sleep trace").

i915 keeps what it captured at the last GPU hang in `/sys/class/drm/cardN/error` (the engine, and the process
and pid behind the `GPU HANG` line of the kernel log). The kernel makes that file readable by root only, so `ueventd.rc`
gives it to the group `system` (0440), and Diagnostics puts it in its zip as `gpu-error-cardN.txt` when it holds a
capture (#387).

A live ISO written as is (a raw copy, from a phone for example) is read-only, so it cannot hold its own
logs. When `pc-init` cannot remount the stick read-write, it looks for **another removable disk** (USB stick or
SD card, any disk other than the one holding the ISO) with a FAT32 or exFAT partition, waits up to 5 seconds for
USB to show up, mounts the first one it finds and keeps the same `lineage-pc-logs` folder there: `boot-1` to
`boot-3` with `kernel.txt`, the logcat files and `boot_id`, flushed every second for the first minute and every 10 seconds after it (a hard disk waits behind each flush), so a boot loop or a hard
power-off keeps them. It also writes a `README.txt` in the folder. With no such disk after 2 seconds, the console asks where to save the logs. The menu lists every partition
the logs can go to, internal disks included (FAT32, exFAT, ext4, NTFS), each as the kind of disk (USB stick,
SD card, internal disk and its model), size, file system and partition label. The first entry, **Do not save the
logs**, is the default: arrow keys and Enter, or a number key, pick an entry, and with no key for 15 seconds
(shown on screen, restarted by each key) the boot goes on without saving. Every key and the timeout beep on the
PC speaker. The chosen partition gets the `lineage-pc-logs` folder at its root and nothing else is touched; it is
mounted as it is, with no check and no format (an ext4 partition with an unfinished journal is not listed).
The kernel has VFAT and exFAT built in (`kernel/pc.config`).

To get the logs of a live system that does not boot:

1. Format a second USB stick as FAT32 or exFAT, on a phone, a computer or any device.
2. Plug in both sticks and boot the live system.
3. Let it run for a minute, then power off.
4. Plug the second stick into a phone or a computer and send the `lineage-pc-logs` folder.

## Early CPU microcode

The CPU's own microcode is loaded by the kernel at the first stage of boot (#422: an Atom x5-Z8500 ran revision 0x358
with 0x368 available and the kernel said "x86/CPU: Running old microcode"). `CONFIG_MICROCODE=y` and
`CONFIG_BLK_DEV_INITRD=y` are set in `kernel/fedora-7.2.config` (Intel and AMD are both under `CONFIG_MICROCODE`
in 7.2; late loading is off).

`kernel/fetch_microcode.sh` downloads pinned releases (Intel `microcode-20261110` from
Intel-Linux-Processor-Microcode-Data-Files, AMD `amd-ucode` of linux-firmware `20261124`, sha256 checked) into
`out/microcode/` (`PC_MICROCODE_DIR`); nothing of it is committed. `build_initrd()` in `iso/build_iso.py` writes an
uncompressed cpio with `kernel/x86/microcode/GenuineIntel.bin` and `AuthenticAMD.bin` and puts it in front of the
gzip'd cpio, so `initrd.img` stays one file: the ISO, the installer, the updates and the patches carry it and no GRUB
entry changed. The initrd is not covered by Secure Boot, which only signs the kernel and GRUB. The microcode itself is
checked by the CPU. Intel's license (`out/microcode/LICENSE.intel-ucode`) allows redistributing the binaries.

On a machine: `dmesg | grep microcode` shows `microcode: Current revision: 0x... -> 0x...` (or "updated early to") and
no `Running old microcode` taint line; `cat /sys/devices/system/cpu/cpu0/microcode/version` shows the new revision.
`dis_ucode_ldr` on the command line turns it off.

## Debugging a real PC

Most PCs have no serial port, so the GRUB entry **LineageOS (debug: adb over network)** turns adb on over
TCP 5555 from boot (`androidboot.pc.adb=1`, handled in `rootdir/init.pc.rc`), without opening Settings.
Every installed system has its own adb entry, "LineageOS (<place>), debug: adb over network", in its "more options" submenu of the startup menu; otherwise press `e` on an entry and add `androidboot.pc.adb=1` to the `linux` line.
Then, from another computer on the same network:

```
adb connect <PC address>:5555
adb logcat
```

The first connection shows the usual prompt on the PC's screen to allow the computer's key.

## Surface devices

Microsoft Surface PCs need drivers and quirks that upstream Linux does not have yet. `kernel/build_kernel.sh`
applies them from [linux-surface](https://github.com/linux-surface/linux-surface), through our fork
[mateusseiboth/linux-surface](https://github.com/mateusseiboth/linux-surface) (`external/linux-surface`),
using its patch sets for the kernel's version (`patches/7.2`): the IPTS and ITHC touch screens and pens
(the raw data goes to iptsd), Marvell Wi-Fi and Bluetooth quirks, the Surface Aggregator's RTC and
devices, buttons, Type Cover, shutdown and GPE quirks, Surface 3 and Surface Laptop 4 AMD fixes, and
ath10k's board file options. They only act on Surface hardware, and `kernel/pc.config` builds the drivers
they add as modules. Two sets are left out: `secureboot` (its NX revert changes nothing with
`CONFIG_EFI_DXE_MEM_ATTRIBUTES`, and Android does not hibernate) and `cameras` (it changes ACPI device
enumeration on every PC). Four of its patches are taken one by one for the IPU3 cameras of the Surface Go: the
TPS68470 I2C daisy chain, the DW9719 probe delay and two OV8865 fixes (#426).

The volume buttons of the Intel HID 5-button array (Surface Go and Pro, other tablets) repeat while held:
`kernel/patches/0009` reports the release the firmware sends instead of a whole key stroke on the press,
once the array has sent a release, and lets the keys go before a suspend (#63).

The power button of that array is reported the same way (`kernel/patches/0059`): the key stays down until the
release the firmware sends (0xcf), so a long press opens what Settings sets for it (the power menu, the
assistant) instead of sleeping the PC like a short one. Before, KEY_POWER went down and up within microseconds
however long the button was held. The first press after a start is still a whole stroke, as for the volume buttons.

Surface keyboard covers (Type Cover) are classified as alphabetic keyboards in our frameworks/native fork
(inputflinger); the kernel's Intel VMD is built in (`CONFIG_VMD`), so the initrd finds an NVMe
disk behind Intel RST on Surface, Dell and HP laptops. The Go 2 and Go 4 accelerometer and light sensor
should work through the sensors HAL below (not yet confirmed on those devices).

Marvell Wi-Fi (`mwifiex`: every Surface Pro 3 to 7, Surface Book, Surface Laptop 1 and 2) names its
interface `wlan0` here, not `mlan0` (`kernel/patches/`): Android's Wi-Fi only uses `wlan0`.
When its firmware does not activate host sleep during a suspend (the Surface Pro 3 does not while the
station is disconnected, which is always the case at that point: Android sets no WoWLAN trigger, so cfg80211
disconnects first), the driver cancels the host sleep configuration and, as no WoWLAN trigger is set, suspends
without it (`kernel/patches-on-surface/0008`, #539). Before, the suspend was aborted with -14 again and again, and the
configuration left in the firmware dropped broadcast frames (DHCP) after the wake until Wi-Fi was turned off and on.

The Surface Pro 3's buttons (`MSHW0028`, `surface_pro3_button`) report nothing while the system sleeps: a power press
woke it, or aborted a suspend still in progress (`Abort: Last active Wakeup Source: MSHW0028:00`), but Android saw no
key and slept again 200 ms later, so the screen took several presses to come on (#570). The driver now reports such
a press on resume as `KEY_WAKEUP` (`kernel/patches-on-surface/0009`); volume and Home presses still only wake it.

The Surface Laptop for Business 7th Edition with Intel (`MSHW0551`, #576) showed no battery: its ACPI tables have no
control method battery or AC adapter, the battery is behind the Surface Aggregator Module, and linux-surface's ACPI entry
for `MSHW0551` reused the device group of the Snapdragon Surface Laptop 7, which takes its battery from the Qualcomm
battery manager. `kernel/patches-on-surface/0010` gives the ACPI entry its own group with the SAM battery and AC adapter
(`surface_battery`, `surface_charger`); the devicetree models keep theirs.

The same laptop's front camera, an OmniVision OV02C10 (`OVTI02C1`) behind the IPU7, runs from a fixed 12 MHz clock, and
`ov02c10` only knew 19.2 MHz (`external clock 12000000 is not supported`, #629). `kernel/patches/0025` (floopflop's
SL_Intel_Linux change, credited in the patch) sets both PLL multipliers to 640 instead of 400 at 12 MHz, which gives the
same link frequency and frame rate. Its IR camera (`SMO55F0`, ST VD55G0) is the one of the Surface Pro 9 (`build_vd55g0.sh`).

The Surface Pro 7's built-in microphones are DMICs behind the DSP, and its NHLT table is empty, so the kernel
would leave the audio controller to legacy HDA (no microphone). A kernel patch (`kernel/patches/`) picks SOF
for it by DMI and sets two DMICs. `rootdir/pc-audio.sh` then finds the card's `DMIC` capture PCM and sets
`vendor.audio.mic.alsa` (`CARD_0_DEV_6`); the audio HAL in our `hardware/interfaces` fork opens that PCM
for the built-in microphone (any SOF card gets it), instead of the headset's on device 0. `pc-mixer` turns on
the DSP microphones' `Dmic0 Capture Switch`, which starts off on SOF cards (the level stays as the topology sets it).

SoundWire laptops (SOF with Realtek RT711, RT1316 and RT714, such as the Dell Latitude 7320 Detachable, #162) get
their sound card last: the machine driver loads seconds after the controller, once the codecs are in, and the card
used to appear after `pc-audio.sh` had given up, so no level was ever set. The script now waits (40 s at most)
for a bound SOF controller that has no card yet. That check asked `ls` for the card right under the controller and
under its machine driver at once, and `ls` fails when one of them is missing: the card is always under the machine
driver, so every SOF PC waited the whole 40 s before its levels and PCMs were set, and on a laptop whose NVIDIA HDMI
audio was card 0 meanwhile (an ASUS Vivobook K6502HC, #552) nothing played for the first 45 s. Each path ls prints
now counts as the card. The card has the headset jack ("Jack Out") on PCM 0 and the
speakers ("Speaker") on another PCM, while the audio HAL opens device 0: `pc-audio.sh` sets
`vendor.audio.speaker.alsa` (`CARD_0_DEV_2`) and the audio HAL (`hardware/interfaces` fork) opens that PCM for the speaker output.
`pc-mixer` also turns on the card's `Speaker Switch`, `Headphone Switch`, the amplifier's `DAC Switch` and the
headset microphone's capture switches, which start off (on Linux the sof-soundwire UCM profile does it).
Android has no wired headphone output on this card, so the jack plays nothing while the speaker output is routed.
The 20261206-2300 logs (#162) showed the speakers still silent with no `vendor.audio.speaker.alsa` set: SOF names its
PCMs `Speaker (*)` (the suffix of a dynamic PCM) in `/proc/asound/pcm`, and `pc-audio.sh` looked for `Speaker` only, so the
HAL kept opening the jack's PCM 0 (the DMIC lookup had the same exact match and now accepts the suffix too). `pc-mixer` also
selects the RT1316 amplifier's `RX Channel Select` as the UCM profile does: `L,R` for a single amplifier (the mono topology),
`L,L` and `R,R` for a pair.

The Surface Laptop for Business 7th Edition with Intel (Lunar Lake, #562) had no sound card at all. Its BIOS declares the
RT1320 amplifier twice on SoundWire link 0, once per class id the part may report (`0x000030025d132000` and
`...132001`), and only one of them attaches. SOF built the default machine from ACPI with both, their two `SmartMic`
endpoints made two DAI links named `SDW0-Capture-SmartMic`, and the card failed with `-EEXIST`. `kernel/patches/0094`
leaves out such an alias (same link, version, manufacturer, part and unique id, another class) when it has not
attached and the other one has, waiting up to 2 s for the other to attach.
With the card up the speakers were still silent and the microphones recorded nothing (20261225-1604 logs, #562 and
#628). The RT1320 is an SDCA amplifier: its outputs are the switches `OT23 L` and `OT23 R` (no `DAC Switch`), and
the laptop's built-in microphones are its microphone function, behind `FU Capture Switch`. All three start off,
so the amplifier's DAPM path never powered and the microphone stayed muted. `pc-mixer` turns them on, as the
sof-soundwire UCM profile does, and picks `RX Channel Select` for any SoundWire amplifier named `<codec>-<n>`
(RT1308, RT1316, RT1318, RT1320): the surviving amplifier here is `rt1320-2`, still a single one, so it gets `L,R`.
The microphone function records on PCM 4, `Microphone`, and `pc-audio.sh` now hands that PCM to the HAL
(`vendor.audio.mic.alsa`), which used to open capture device 0, a PCM this card does not have.

Chromebooks with a SOF card and an I2S headset codec (Gemini Lake, Comet Lake and Jasper Lake boards with a DA7219 or
an RT5682, such as the Lenovo Chromebook 500e Gen 2, #555) have the speakers on PCM 0 ("Speakers") and the headset jack on
a PCM of its own ("Headset", device 1, playback and capture). The jack was detected and Android routed to the wired
headset, but the HAL opened device 0, so the sound stayed on the speakers and a headset microphone opened a capture
device 0 that does not exist. `pc-audio.sh` sets `vendor.audio.headset.alsa` and `vendor.audio.headset_mic.alsa`
(`CARD_0_DEV_1`; a SoundWire card's "Jack In" capture PCM too) and the HAL in the `hardware/interfaces` fork opens them
for the wired headset, the headphones and the headset microphone. A DA7219 also comes out of its reset with the DAC
muted and off the output mixers and the microphone path muted: `pc-mixer` sets the HiFi verb of its UCM profile
(digital levels at 0 dB, DAC to the output filters, microphone, input mixer and ADC on, both recording channels from
the ADC), without the jack pins, which the machine driver's jack drives. A CS42L42 (`sof-cs42l42`, a Dell Chromebook
3110, #568) comes out of its reset with its headphone `Mixer Volume` at the mute step, so the headphones stayed silent
with the jack detected: `pc-mixer` sets it to 0 dB and applies its UCM profile's DAC high-pass filter and headset
microphone level (`ADC Volume` +12 dB with `ADC Boost Switch`).

Intel AVS Chromebooks (Sky Lake to Apollo Lake) have a card per codec: the speaker amplifiers (`Built-in Speakers`:
MAX98357A, SSM4567) and the headset codec (`Headset`: DA7219, NAU8825) are separate cards, and `pc-audio.sh` makes the
first of them card 0. With a NAU8825 as card 0 and SSM4567 amplifiers as card 3 (#578) the speakers stayed silent,
and with the speakers as card 0 (#59) the headset had no PCM. A speaker or headset PCM that card 0 lacks is now taken
from the other AVS card (`vendor.audio.speaker.alsa`, `vendor.audio.headset.alsa`, `vendor.audio.headset_mic.alsa` as
`CARD_<n>_DEV_<m>`), and `pc-mixer` sets that card's levels too. The SSM4567 amplifiers get their UCM profile's
settings: boost, DAC filter and low-power mode on, speaker pins on, the amplifier at +10.875 dB and the topology's
`DSP Volume` at about -8 dB.

AMD Stoney Ridge Chromebooks (the ACP with a DA7219 or an RT5682 and a MAX98357A, such as the Acer Chromebook Spin 311,
#604) had only the HDMI card. The ACP's I2S controllers are platform devices named `designware-i2s`, and their module
answers to `platform:designware_i2s`: Linux's modprobe takes `-` and `_` in an alias as the same character, ueventd
compares them as written, so the I2S never got its driver and the machine driver waited for it forever. `pc-drivers.sh`
now loads the module of any unbound platform, I2C or SPI device whose name matches an alias once `-` and `_` are
swapped. The card (`acpd7219m98357`) then becomes card 0, and `pc-audio.sh` publishes its PCMs as the card's UCM
profile has them: the speakers on `HiFi Playback` (device 2; device 1 on a Picasso `acp3xalc5682m98357`), the headset
microphone on `Capture da7219-hifi-1` (or `rt5682-aif1`), and the built-in microphones on `DMIC1 Capture` (device 4).

Bay Trail and Cherry Trail boards (the Atom's SST DSP, such as the Chuwi Hi12 with an ES8316, #328) have a mixer inside the DSP
and the kernel leaves its routes off, so the HAL's PCM 0 failed with "no backend DAIs enabled" and nothing played. `pc-mixer`
now turns on the DSP's media, `pcm0` and `codec_out0` routes and sets the levels of the ES8316, or of the NAU88L24 (`chtnau8824`, a Mobile Demand Flex10A, #294: speaker mixer, `Ext Spk Switch`, microphone), or of the RT5640 (`bytcr-rt5640`,
an ASUS T100TA, #350: DAC, speaker and headphone mixers, IN1 microphone), as the bytcr, bytcht-es8316, chtnau8824 and rt5640 UCM
profiles do. It runs only on a card that has the DSP's `media0_in Gain 0 Switch`.

The Lenovo Chromebook 500e Gen 3 (Google Boten, Jasper Lake, SOF with RT5682 and RT1015, #197) has no NHLT table either,
and its capture PCMs are `DMIC (*)` (device 5, 48 kHz) and `DMIC16kHz (*)` (device 6, 16 kHz only). With
`vendor.audio.mic.alsa` set by hand the HAL still failed with `cannot set hw params: Invalid argument`: the topology's
DMIC PCMs take two channels at least (and only some formats), and the HAL opened the PCM with exactly what the recording
stream asks for, a single channel. The audio HAL (`hardware/interfaces` fork) reads the PCM's parameters (`pcm_params_get`) before opening
a built-in capture PCM and uses the closest format and channel count it takes, then converts to the stream's in the capture
thread (S16/S24/S32/float, extra microphones dropped, mono as the mean of the first two). The sample rate is never changed:
the 48 kHz `DMIC (*)` is the one `pc-audio.sh` publishes (the 16 kHz one does not match the lookup). No kernel option is
needed: the Jasper Lake machine driver does not use the DMIC count of the NHLT table to pick its topology.

The Bmax Y11 Plus (Jasper Lake, SOF with an ES8336, #458) had no sound card on most boots: `pc-audio.sh` waited its 40 s
for the SOF controller's card and gave up. SOF probes the HD Audio bus while its PCI driver binds and asks for the HDMI
codec's driver through `rootdir/pc-modprobe.sh`, which cannot run before apexd-bootstrap has activated the runtime APEX.
On a fast boot SOF got there first, dropped the i915 HDMI codec ("codec #2 probe error, ret: -2", "no hda codecs found!"),
ueventd loaded `snd_hda_codec_intelhdmi` 0.6 s too late, and the `sof_es8336` machine driver waited for the HDMI codec
(`ehdaudio0D2`) forever. `kernel/modules.options` now makes ueventd load `snd_hda_codec_intelhdmi` before every SOF PCI
front-end with an HD Audio bus (`softdep pre:` lines, skl to nvl), so the codec binds as soon as SOF registers it.
The kernel patch `0070` also gives `sof_es8336` the dummy codec for its HDMI links when SOF found no HDMI codec, as
`sof_pcm512x` already does, so the card still comes up (speaker, headphones, microphone, no HDMI audio) if the codec is
ever missing.

On the same board the speakers went silent whenever a stream stopped and a new one started within a few seconds: a track
or video change, a pause and play, a window over the player, the switch back from the headphone jack. `sof_es8336` turns
the speaker amplifier off when playback stops and back on only when DAPM powers the speaker path up, but DAPM keeps that
path powered for 5 s after the PCM closes, and the audio HAL closes it as soon as the last track goes. A stream reopened
in those 5 s played with the amplifier off. The kernel patch `0081` turns it back on when playback starts while the path
is still powered, after the same 70 ms the driver waits on power up.

AMD Renoir laptops with an ES8336 on the ACP (`acp3x-es83xx`, the Huawei MateBooks with Ryzen, such as the MateBook 14
KLVL-WXX9, #632) had only the HDMI card. The GPU's HDMI controller took card 0, so `pc-audio.sh` bound the ES8336 card again
to make it card 0, and the second bind failed: the machine driver never gave back the speaker and headphone enable GPIOs
it took from the codec ("could not get speakers-enable GPIO", "devm_snd_soc_register_card(acp3x-es83xx) failed: -16"),
nor the jack ("Unbalanced enable for IRQ"). The kernel patch `0046` gives its link an exit that takes the jack back,
puts both GPIOs and drops the ACPI GPIO mapping, so the card comes back as card 0. `pc-audio.sh` now logs a card that
does not come back after it binds it again.

The same race hit legacy HD Audio (`snd_hda_intel`) once that HDMI codec driver loaded early: on a Dell Precision 3560
(Tiger Lake, Realtek ALC3204, #506) i915 bound the controller while apexd-bootstrap was still running (it took 2.3 s on
the first starts after an update), the HDMI codec bound, the Realtek codec's request failed, and the kernel kept the
card with HDMI alone ("hdaudioC0D0: Unable to configure, disabling"). The audio HAL then failed to open PCM 0 ("cannot
open device (0) for card (0)") and nothing played. `pc-audio.sh` already probed a controller again when it had no card;
it now also does when its card lost a codec (the codec file is still in `/proc/asound/cardN`, its `hdaudioCNDM` device
under the controller is gone), so the Realtek codec binds once the module loader works.

AMD laptops (Ryzen with the ACP, such as the Lenovo IdeaPad 5 14ALC05 #303 and the ASUS Vivobook Go 15 #292) have the
speakers on the HD Audio card and the built-in digital microphone on a card of its own (`acp`, `acp6x`, `acp63`) with a
capture PCM only, named `DMIC capture dmic-hifi-0`. The audio HAL opened card 0's analog capture (the jack's), which
records nothing. `pc-audio.sh` now also takes, after the exact `DMIC` names above, the capture PCM of any non-USB card whose
id has `dmic` or `pdm` in it, and publishes it as `vendor.audio.mic.alsa` (`CARD_2_DEV_0`); playback stays on card 0.
No kernel option and no card reordering is needed.
A card found by that name alone is set aside when card 0's HD Audio codec declares a fixed microphone pin
(`[Fixed] Mic` in its codec file): the microphone then stays on card 0 (#650). On ACP 7 the kernel makes the
`acppdmmach` card from the firmware's `_WOV` alone, and Lenovo's firmware returns 1 there even on laptops whose
microphone is on the codec (Lenovo IdeaPad Slim 5 14AGP11, Conexant SN6140, where the ACP card recorded silence). The
ACP laptops above have no fixed microphone pin on their codec and keep the ACP card.

A headset in the 3.5 mm jack (#292) was never seen: a PC has no `/sys/class/switch/h2w`, `WiredAccessoryManager` logged
"This kernel does not have wired headset support" and every recording used the built-in microphone. The kernel does report
the jack as input devices (`SW_HEADPHONE_INSERT`, `SW_MICROPHONE_INSERT`), so `PcDesktopFrameworkOverlay` (vendor/pc/ui) sets
`config_useDevInputEventForAudioJack`. `primary_audio_policy_configuration.xml` has the matching `Wired Headset`,
`Wired Headphones` and `Wired Headset Mic` device ports and routes, and the audio HAL (`hardware/interfaces` fork) lets the primary module
connect them (they are the card's analog PCM, card 0 device 0, as the stream opens it by default). A display's HDMI or
DisplayPort jack is also an input device (line out and video out together): `WiredAccessoryManager` ignores those two switches,
because `HdmiAudioJackObserver` connects displays with the PCM as their address.

A desktop codec with a front and a rear microphone jack and a line in (a Realtek ALC897, #342) records through one
converter, and its `Input Source` enum (`Rear Mic`, `Front Mic`, `Line`) picks the jack. The kernel switches that
source by itself only when every input is a microphone (hda_generic's auto-mic, which a line in turns off), so it stayed
on `Rear Mic` and a microphone in the front jack recorded silence. `pc-audio.sh` now runs `pc-mixer 0 jacks`, which
follows the `<item> Jack` control of each microphone item of an `Input Source` or `Capture Source` enum on the card's
control events: the source becomes the microphone plugged in, the one plugged in last when both are (the front one
when both are in at boot), the other one still in when the one in use is pulled, and the source it found at the start
when none is left. Every source enum of that name gets the item (one per capture converter); the line in is never
picked by itself. A card without such an enum, or whose microphone items have no jack control (laptops with auto-mic,
SOF, USB), is left as it was and the command returns at once. Both microphones stay one Android input (the card's
PCM 0, `Built-In Mic` or `Wired Headset Mic`): the AIDL audio HAL maps a device only to a card and a PCM, with no mixer
setting per device, so offering them as two inputs would need new HAL code. Based on PR #342 by WANID01, which
selected `Front Mic` on every input stream from the HAL.

A front microphone jack can have no presence detection (a Realtek ALC662 rev1: its pin default has
`Misc = NO_PRESENCE`, so the kernel makes no `Front Mic Jack`). `pc-mixer 0 jacks` followed only the rear microphone,
which stayed out, and the source stayed on `Rear Mic`: a microphone in the front jack recorded silence in Android and in
Linux apps. On a card with no internal microphone, a microphone item without a jack control (the front one when there
are several, never `Headset Mic` or `Headphone Mic`) is now the source while no followed jack is in, at the start and
when the one in use is pulled; a microphone plugged into a detected jack still takes over. The log says
`no microphone jack is in: Front Mic, which has no presence detection`. A card with an `Internal Mic` item is left as
before, so laptops keep their internal microphone while nothing is plugged in.

A laptop's headset jack is not a microphone jack of its own (#387: a Dell with an ALC3235, a Realtek ALC293). Its
`Capture Source` has `Headphone Mic`, which is the headphone pin used as an input, and `Headphone Mic Jack` is the
headphone jack's own detection. `pc-mixer` selected `Headphone Mic` whenever headphones went in, which puts the Realtek
driver's headset mode in MIC: the headphone pin turns into an input and the speakers lose their auto-mute, so the sound
came out of the speakers and the headphones together, or, after the codec woke up again, out of neither. `Headphone Mic`
is now never selected. When the headphone jack is in, the source becomes `Headset Mic` (the driver's headset mode, where
the headphone pin stays an output and the speakers are muted), and on a codec without that item the jack is not
followed. The front and rear microphone jacks work as before.

An HD Audio laptop whose internal microphone is a DMIC (a codec pin `[Fixed] Mic` with `Conn = Digital`: a Dell
Latitude 5290 2-in-1's Realtek ALC3253, #517) recorded with static. `pc-mixer` raises every capture level to its top, and
on a DMIC the converter's `Capture Volume` is the only gain of the path: its top is +30 dB on the ALC225 family. On such a
card `Capture Volume` now gets +12 dB, the value `alsactl init` gives it on Linux, read from the control's dB scale
(75 % of the range, alsactl's fallback, when the control has none). A card with an analog microphone keeps the top level.

The Lenovo Chromebook 500e Gen 2 (Phaser360, SOF `sof-glkda7219max`, #514) recorded too quietly to be heard back. The audio
HAL logs each capture channel's peak, offset and sound when a recording ends, and the log showed real sound on the two
channels a recording keeps (equal, no offset, nothing cancelling in the mono mix) at about -43 dBFS RMS. The Gemini Lake
Chromebook topologies (`sof-glk-da7219`, `sof-glk-da7219-kwd`, `sof-glk-cs42l42`) record the DMIC through pipeline 4, and
that pipeline's `PGA4.0 4 Master Capture Volume` is the path's only gain, which the kernel starts at 0 dB. On a card whose
device 99 is the `DMIC` capture PCM, `pc-mixer` sets it to +12 dB, as on an HD Audio DMIC.

Even at +12 dB its speech came in at about -52 dBFS RMS over a -70 dBFS floor, under a steady 111/120 Hz hum at -37 dBFS,
while close speech or a tap on the chassis reached 0 dBFS, so more fixed gain would clip. The audio HAL now processes
every recording from a built-in microphone (the policy's built-in mic, not a headset, USB or Bluetooth one, and not a
desktop's USB webcam standing in for it): a high-pass filter (6th order elliptic, flat from 150 Hz, at least 50 dB down
at 125 Hz and below), a level control that brings speech towards -20 dBFS with 0 to +30 dB of gain, and a peak limiter.
The gain only moves on sound 10 dB over the noise floor, so silence does not pump it up; it rises at 10 dB/s, falls at
20 dB/s, faster on sustained peaks, and the next recording starts where the last one ended. A recording that asks for
raw sound (`UNPROCESSED`, or `VOICE_RECOGNITION`, which the CDD wants without gain control) gets the microphone as it is.
The log (`AHAL_StreamPrimary`) says what is applied when the microphone opens, the gain, speech level and floor every
30 s, and a summary when it closes (hardware/interfaces `primary/BuiltInMicProcessor.cpp`).

The Steam Deck LCD (acp5x card: NAU8821 headset codec, two CS35L41 speaker amplifiers, #434) gets its UCM profile's
settings from `pc-mixer`: each amplifier's DSP plays one channel, and the DSP firmware is preloaded. If the firmware
does not load (no `Left DSP1 ...`/`Right DSP1 ...` coefficient controls within 5 s), both amplifiers go back to
`PCM Source` = `ASP`, mono but not silent, and the log says `speaker DSP did not start`. On the NAU8821 `DMIC Enable`
moves the ADC's input to the internal microphone, so `pc-mixer 0 jacks` follows `Headset Mic Jack` as the profile's
Mic and Headset devices do: with a headset in, `Int Mic Switch` and `DMIC Enable Switch` go off and
`Headset Mic Switch` on; with it out, the other way round. Plain headphones keep the internal microphone.

A desktop has no internal microphone, and a USB webcam's is the only one (#141). The Sonix onn. 4K Webcam (3938:1390)
registered no capture PCM, so `0019` gives it a quirk (mixer errors ignored, and the new `SKIP_VALIDATION` flag, which
accepts its descriptors as the `skip_validation` module parameter would, for this device only), and
`kernel/modules.options` sets `skip_validation=1 ignore_ctl_error=1` on `snd_usb_audio` as a second way in (the manual
reload that worked passed exactly these two; its `quirk_flags=0x39381390:0x400` was not a valid value and was ignored).
The onboard codec of a desktop still shows capture PCMs for its empty jacks, so `pc-audio.sh` looks at the codec's pins:
with no pin that is a soldered-in Mic (`[Fixed]` or `[Both]` in `Pin Default`) and no DMIC, it offers the first USB card
(found by its `usbid`, not by its name) that has a capture PCM as `vendor.audio.mic.alsa`. A USB card that probed
without a capture PCM goes through three steps, one every 2 s, each after writing the device's quirks to the driver's
`quirk_flags` parameter (the `USB_AUDIO_QUIRKS` table at the top of that part of `pc-audio.sh`, `VID:PID:flag|flag`, so
another webcam is one more entry; `skip_validation` and `ignore_ctl_error` are read-only once the module is loaded, and
`quirk_flags` is the one that can still be written): its interface is bound to the driver again, then the USB device is
authorized again (`authorized` 0 then 1), then `snd_usb_audio` is loaded again with `skip_validation=1 ignore_ctl_error=1`
(a module in use stays). The log line of each step shows the module's `skip_validation` value, and the script looks
again for two minutes, so a webcam that probes late is found; all of it runs in the background before the script
settles the card's levels. A laptop with an internal microphone keeps it.

A desktop that records from USB keeps following its cards after those two minutes (#335): `inotifyd` watches
`/dev/snd`, and once the nodes have settled (3 s without a change) the microphone is picked again, so a USB
microphone behind a monitor's KVM hub that comes back as another card is found again, and the property never points
at a card that only plays (a USB DAC has no capture PCM). The microphone in use stays while no better one is there;
a device that plays nothing and is also a keyboard or a mouse (an HID boot keyboard or mouse interface, or an input
device with relative axes: a TV remote's voice search microphone) ranks below a microphone, a webcam or a headset.
With no USB microphone left the property is cleared (card 0's default). A new microphone starts the audio HAL again
(`ctl.restart vendor.audio-hal-aidl`, audioserver follows), because a recording that stays open (a hotword) keeps
the PCM it started on; a new stream reads the property at its start anyway (`hardware/interfaces` fork).

Android's own USB audio path runs in its multi-device mode (`ro.audio.multi_usb_mode=true`, `device.mk`):
`UsbAlsaManager` keeps one USB output and one USB input, each the last one plugged in of its kind, instead of a single
USB device for both. Before, an input-only device plugged in after a USB DAC (a microphone, a remote's voice search)
took the only slot, and the DAC was gone from the outputs (#335). In `frameworks/base` an input-only device that is also
a boot keyboard or mouse (a TV remote's voice search microphone) goes below the other USB input devices and is not
selected while one of them is attached, so it does not take the input from a USB microphone.

A display's sound (HDMI and DisplayPort, #250) is an output of its own. The kernel has an `HDMI/DP,pcm=N Jack` control
for each display output (on the HD Audio card on Intel and SOF, on the GPU's card on AMD and NVIDIA), on while a display
that takes sound is connected, but no switch or extcon, so Android never heard of it. `HdmiAudioJackObserver` in
`frameworks/base` (started by `WiredAccessoryManager`, its jack reads in JNI) watches those controls on every card and
connects `AUDIO_DEVICE_OUT_HDMI` while one is on, with the jack's PCM as its address (`CARD_0_DEV_3`) and the monitor name
from the display's ELD as its name; with several on, the display connected last plays. A change counts once it has held
1.5 s, so a mode change (resolution, refresh rate) does not stop the media playing on the display. The policy's primary
module has an `HDMI Out` device port and a dynamic `hdmi output` mix port, and the audio HAL (`hardware/interfaces` fork) gives it the
display's formats from the ELD control of that PCM: 16-bit LPCM, stereo plus 5.1 and 7.1 when the display takes them, its
sample rates up to 48 kHz. `StreamPrimary` opens the PCM named by the address. Media goes to the display when it is
connected (Android's rule for a wired output); the output picker lists it with the display's name.

The converter that feeds a display stays silent until the PCM's `IEC958 Playback Switch` is on (the PCM opens, the
frames advance, and nothing reaches the display: #283, a Steam Deck's USB-C monitor). `pc-audio.sh` turns that switch
on for every display PCM of every card, at boot and again whenever a codec's driver changes (`pc-mixer CARD digital` on
the cards other than card 0, whose full run does it too).

On an HD Audio card `pc-mixer` writes each level and switch twice, a neighbouring value first and the target after it.
The kernel keeps the codec's amplifier values in a cache and skips the write when the value is already there, so a
codec that lost its gain while the cache kept it (#322: a Huawei MateBook's ALC298 speaker silent, with the control
reading full level) never got the verb. The first write only moves a level by one step.

### Touch screen and pen (iptsd)

On the Surface Pro 4 to 7 and Surface Book 1 to 3 (IPTS) and later models with ITHC, the kernel only
delivers raw touch data (heatmaps and stylus reports) on a hidraw node. linux-surface's
[iptsd](https://github.com/linux-surface/iptsd), built from our fork
[mateusseiboth/iptsd](https://github.com/mateusseiboth/iptsd) (`external/iptsd`, branch `lineage-pc`),
turns it into multitouch and stylus events through uinput: InputReader sees `IPTSD Virtual Touchscreen`
and `IPTSD Virtual Stylus` as touch screens of the built-in display (`INPUT_PROP_DIRECT`, a virtual bus),
so no `.idc` file is needed.

At boot `touch/pc-iptsd.sh` checks whether the PC is a Surface (DMI vendor), then runs
`iptsd-check-device` on every hidraw node and sets `vendor.iptsd.touchscreen` (or
`vendor.iptsd.touchpad`) to the node it finds. It keeps running (every 3 seconds): after a suspend the MEI
bus resets and IPTS comes back under a new hidraw name, so a node that is gone is dropped and the new one
is handed over (iptsd follows IPTS after a resume). The nodes are only checked again when the list of HID
devices under `/sys/bus/hid/devices` has changed, and for ten rounds after that (and once every ten rounds
as long as no node is found). A node it has not seen before keeps the PC awake for 15
seconds (a wake lock with a timeout, once per node): iptsd switches IPTS to its multitouch mode as it starts,
and a suspend attempt in the middle left the touch screen dead until the next resume (#61). `touch/pc-iptsd.rc` (re)starts `iptsd-touchscreen` (or `iptsd-touchpad`) on every change, as the `system` user (the hidraw nodes and `/dev/uinput` are `system`'s), in
the `iptsd` SELinux domain. Other PCs skip it at once. The ithc driver (Surface Pro 8/9 and later) also makes three input devices of its
own (`Intel Touch Host Controller`, `... Touchscreen`, `... Stylus`) that duplicate iptsd's: their wakeup sources
abort every suspend attempt, so `rootdir/excluded-input-devices.xml` keeps InputReader from opening them at all
(ithc brings them back as new devices after each resume, so inhibiting them never held) (#129). The ipts driver (Surface Pro 4 to 7, Surface
Book 1 to 3) has the same duplicates, named `IPTS VID:PID` with `Touchscreen` and `Stylus` suffixes: the list holds every
VID:PID iptsd has a preset for plus the Surface Pro 7's `045E:099F` (#190). The MEI controller also removes its clients
(ipts among them) in its own suspend callback, and the HID device's removal uevents made a listener's wakeup source
active, so every s2idle attempt of a Surface Pro 7 aborted 13 ms after `Stopping IPTS`. A kernel patch
(`kernel/patches-on-surface/0001-*`, applied by `build_kernel.sh` after the linux-surface series, since it changes files
that series adds) stops IPTS and destroys the HID device from a PM notifier at `PM_SUSPEND_PREPARE`, while processes still run;
an aborted suspend starts it again at `PM_POST_SUSPEND`, and a real one probes it afresh on resume. Device presets come from
`/vendor/etc/iptsd/presets` (external/iptsd `etc/presets`, matched by the `[Device]` vendor and product; the Surface Pro 7 `045E:099F` and Pro 9 `045E:0C52`
presets stop the finger dropping out while swiping, #199, #198); the sample config and then a `.conf` file dropped in `/data/vendor/iptsd` load after them and win, so a device can be tuned without a new
build (options in `/vendor/etc/iptsd/iptsd.conf`). iptsd logs to logcat as `iptsd`.

The touchpad of the Surface Go 2's Type Cover (USB `045e:096f`) starts in mouse mode, and hid-multitouch switches it
to touchpad mode as it binds. The cover sometimes misses that request and stays a plain mouse (a faster pointer, no
tap or two-finger scroll, or a pointer that stops) until it is detached and attached again (linux-surface #305, #238).
`touch/pc-typecover.sh` (Surface Go 2 by DMI product name, from boot, in the `pc_typecover` domain) reads the cover's
`Microsoft Surface Type Cover Mouse` input, which sends no motion in touchpad mode: on motion it binds hid-multitouch to
the touchpad again (the request goes out again, the keyboard stays), and if the motion goes on it reconnects the
cover through the USB device's `authorized`, as detaching it does. Two tries per attach; a fix that held 5 minutes
counts as done. It logs to logcat as `pc-typecover`. `kernel/patches-on-surface/0003-*` gives the cover
`USB_QUIRK_DELAY_INIT`, which linux-surface gives the Surface Go 3 cover (`045e:09b5`) for the same failure (#1059).
A Go 2 can also come with the Go 3 cover (`045e:09b5`, its inputs named `Microsoft Surface Keyboard ...`): the
script watches either one. A cover that lost the request can also answer nothing at all, with no motion to wait
for, so the script connects the cover again once at boot and again after every resume from a sleep that went through (the
count in `/sys/power/suspend_stats/success` grows; a cut-short sleep does not count, because connecting the cover again
made its new keyboard send a key that woke the tablet seconds after it slept, #270), and logs `boot:` or `resumed from sleep:` as `pc-typecover`.
`kernel/patches-on-surface/0004-*` leaves out hid-multitouch's own suspend request for these covers. The cover also never
answers some of the requests hid-multitouch queues as it binds, and usbhid waited 10 s for the queue to empty, failed the
suspend (`usbhid 1-7:1.3: suspend error -5`) and the Surface Go 2 woke up by itself 10 to 15 s after going to sleep:
`kernel/patches/0036-*` drops what is left in that queue for `045e:096f` and `045e:09b5` instead of waiting (#238, #270).
`kernel/patches/0037-*` makes the kernel log which wakeup source aborted a sleep (`PM: Wakeup pending, aborting suspend`
and `PM: active wakeup source: ...`), the line `woken by no device` never gave.
`kernel/patches/0051-*` (Android Common Kernel's `wakeup_reason`, on with `kernel/config.d/wakeup-reasons.config`) gives
Android's suspend service `/sys/kernel/wakeup_reasons/`: `last_resume_reason` names what ended the last sleep (`<irq> <name>`
for a wakeup IRQ, `-1 acpi_rtc_alarm` or `-1 acpi_power_button` for an S3 wake through an ACPI fixed event,
`Abort: Pending Wakeup Sources: ...` or `Abort: Device ... failed to suspend` for a sleep cut short) and `last_suspend_time`
how long it slept. batterystats and `dumpsys suspend_control_internal` show them (#323, #326).

**Sleep trace** (#326), for a PC that freezes while it goes to sleep or wakes up. Nothing of such a hang reaches the
logs (userspace is frozen first), there is no panic for pstore, and the device suspend watchdog only fires for a driver
callback that never returns. Turned on with **Diagnostics > Logs > Sleep trace** or
`setprop persist.sys.pc.pm_trace true` (SELinux type `pc_sleep_settings_prop`, set by Diagnostics; off when unset),
`pc-wakeup.sh pm_trace` writes `1` to the kernel's `/sys/power/pm_trace` (`CONFIG_PM_TRACE_RTC`): every device suspend
and resume step then writes a hash of the device and of the source line into the CMOS RTC, the one thing a hard reset
keeps, and the boot's log folder gets `pm-trace.on`. On the next boot the kernel reads the RTC back
(`PM:   Magic number: user:file:device`, then `PM:   hash matches drivers/base/power/main.c:<line>` and
`<bus> <device>: hash matches` for built-in devices), and `pc-wakeup.sh` at `sys.boot_completed` writes
`boot-2/pm-trace.txt` (in the Diagnostics zip) and the same lines to logcat as `pc-pm-trace`: whether that boot's last
logged sleep step was `PM: suspend entry` with no `PM: suspend exit` after it (it stopped in that sleep or wake) or
the sleep finished (then the hash is that wake's last step and names no fault; the kernel's own log of that boot
decides when it is there, logcat's copy otherwise), the kernel's lines from
`boot-1/kernel.txt`, and the drivers in `/sys/power/pm_trace_dev_match` (it also covers modules, loaded after the
kernel's own check). The source line tells whether the device was inside its callback (the line of `TRACE_DEVICE`) or had
finished it (the line of `TRACE_RESUME(error)`/`TRACE_SUSPEND(error)`: the hang came after it). Only while the trace was
on: with it off the RTC holds the time, and a time read as a hash matches some device by chance (`msr msr0`,
`acpi SMBUS:00` on a MacBook Pro 11,1).
What it costs, hence off by default (the switch's hint asks to turn it off once the logs are saved): devices suspend
one at a time (`pm_trace` turns async suspend off), so sleep and wake are slower, which can also hide a race; and the
RTC holds the hash instead of the time. No RTC wake alarm can be set against it, so alarms and reminders do not wake
the PC from sleep: the RTC driver refuses to read the time (`-EIO`) once the first device has written its hash, and
`alarmtimer_suspend()` returned that error, which aborted every sleep while Android had an alarm pending
(`alarmtimer.0.auto: PM: failed to suspend: error -5`, last resume reason
`Abort: Device alarmtimer.0.auto failed to suspend: error -5`, never S3). `kernel/patches/0055-*` sets no wake alarm
in that case and lets the sleep go on, and logs once
`alarmtimer: pm_trace holds the RTC, alarms do not wake the system while it is on`. The kernel also
counts no time spent asleep: `kernel/patches/0053-*` stops `rtc_resume()` from reading the hash as a date, which moved
the clock, and `CLOCK_BOOTTIME`, forward by up to decades whenever the hash read as a later date. After each wake
the kernel logs `Possible incorrect RTC due to pm_trace`, and `pc_pm_trace_clock` (`pc-wakeup.sh clock`, started and
stopped with the property) asks for the network time (`cmd network_time_update_service force_refresh`, every 30 s for
10 minutes until there is a network); with automatic date and time on, the time detector sets the clock and Android
writes it back into the RTC (in local time when the RTC keeps local time). Without a network, or with automatic time
off, the clock stays behind by the time spent asleep, and after a shutdown another system on the PC reads a wrong time
from the RTC until it syncs, as does the next boot (its clock comes from the RTC until the network time arrives).

## Hardware support

- [Graphics drivers](#graphics-drivers), [GPU selection](#gpu-selection-and-video), [displays](#displays-and-wake-ups)
- [Processor](#processor-and-timers), [sensors](#sensors-and-storage), [input devices](#keyboards-and-touchpads)
- [Bluetooth](#bluetooth-and-device-fixes), [Wi-Fi](#wi-fi), [mobile data and GPS](#mobile-data-and-gps)
- [Audio](#audio-and-driver-loading), [cameras](#cameras), [tested devices](#tested-devices), [device notes](#device-notes)

### Graphics drivers

- **Vulkan** (`vulkan/`): `vulkan.pc` loads the Mesa driver of the GPU it finds on the render nodes
  (`vulkan_gpu.h`: the GPU on the laptop's panel first, then `vendor.pc.gpu.render_node`, then the last GPU with a
  connected screen, then the last node; Intel by generation, NVIDIA by chipset,
  virtio-gpu only when the host offers Venus, `driver_map.h`). At boot `pc-drivers.sh` runs `pc-vulkan-probe`, which
  makes the same lookup without loading a Vulkan driver, and keeps the Vulkan features when it finds a GPU. With
  none, `pc-no-vulkan.xml` is laid over them and apps draw with OpenGL ES. The version feature says 1.3: Mesa is built
  without `android-strict` (`BoardConfig.mk`), so RADV, anv and NVK report 1.4 and hasvk 1.2 or 1.3, as on Linux. The probe used to
  create a Vulkan instance, which hung at that point of the boot on anv, NVK and Venus (the driver waited for the
  allocator service), so its timeout took the features away on those GPUs (#378); a timeout now keeps them. Check:
  `dmesg | grep pc-vulkan-probe` shows `exit 0: /dev/dri/renderD128 i915 vulkan.intel.so`, and
  `pm list features | grep vulkan` lists `android.hardware.vulkan.version` and `android.hardware.vulkan.level`.
  Apps made for Vulkan 1.0 (Payback 3) crashed setting up their swapchain: Android's loader asked about the R8G8B8
  format through a function a 1.0 instance does not have (frameworks/native, #378).
- **OpenGL ES version** (`gles/`, #454): `ro.opengles.version`, which apps get as `reqGlEsVersion` and Play uses to
  pick what a PC can install, is the version the GPU's Mesa driver runs. It was 3.2 for every PC, and on an Intel HD
  4000 (crocus) My Talking Tom 2 was offered and asks EGL only for 3.2 and then 3.1 (bgfx); with the driver at 3.0
  both `eglCreateContext` calls failed and the game stayed on its splash screen. crocus now samples stencil on Ivy
  Bridge through its gen7 R8 shadow, the one feature Ivy Bridge lacked for 3.1 (external/mesa3d, #454). In post-fs, after `pc-gpu-power.sh` has chosen the GPU, `pc-opengles.sh` runs `pc-gles-probe`: it
  loads Mesa's EGL on `EGL_PLATFORM_DEVICE_EXT` (no window, no gralloc), takes the GPU Mesa gives apps
  (`vendor.pc.gpu.render_node`, else the first GPU of `drm.gpu.vendor_name`, else the first that loads, else
  llvmpipe), makes an OpenGL ES 2 context and reads `GL_VERSION`, which Mesa sets to the highest version the driver
  can do. `init.pc.rc` copies the answer to `ro.opengles.version`, or 3.2 when there is none (10 s timeout; a GPU
  whose OpenGL runs on Zink, NVIDIA Blackwell, can wait there for the allocator service). No build.prop sets it any
  more: the property is set once. From the source: Intel GMA X4500 and Ironlake 2.0, Sandy Bridge 3.0, Ivy
  Bridge 3.1, Haswell and iris (Broadwell on) 3.2; radeonsi 3.2; r600 3.0 on HD 2000-4000 and 3.1 on Evergreen and Cayman;
  Radeon X300-X1950 (r300, not built) llvmpipe; nouveau 2.0 on GeForce 6/7, 3.0 on G80-GT200, 3.1 on GT21x and
  Fermi, 3.2 from Kepler on; llvmpipe 3.2; virgl, svga and Zink depend on the host or the Vulkan driver. Check:
  `dmesg | grep pc-opengles` shows `exit 0: 196608 /dev/dri/renderD128 OpenGL ES 3.0 Mesa ...`, and `getprop
  ro.opengles.version` gives the same number (196608 is 3.0, 196609 3.1, 196610 3.2, 131072 2.0).
- **NVIDIA** (nouveau, #257): Vulkan runs on NVK from Turing (RTX 20, GTX 16) on. `vulkan_pc.c` asks the render node
  for nouveau's chipset (`NOUVEAU_GETPARAM_CHIPSET_ID`, 0x160 and up); older GeForce cards (Tesla to Volta) keep
  nouveau's OpenGL and no Vulkan, so `pc-drivers.sh` takes the Vulkan features away there as before. Turing and
  newer run NVIDIA's GSP firmware (`nvidia/<chip>/gsp/gsp-570.144.bin`, 535.113.01 as the fallback), which nouveau
  loads by itself; most of those chips reach it through a symlink to another chip's folder (`ga106/gsp ->
  ../ga102/gsp`), and `kernel/stage_firmware.sh` now puts linux-firmware's symlinks in the image as symlinks
  (`pc_firmware_links`). Copied as files, a link to a folder had come out as an empty file, and each link to a file
  was a second copy of it (437 MB). OpenGL stays on nouveau's own driver up to Ada
  (`debug.mesa.nouveau.use.zink=false` in `device.mk`; Mesa's loader would pick Zink on NVK there). Blackwell, which
  nouveau's OpenGL does not run, gets Zink. To try Zink on Turing to Ada: `setprop debug.mesa.nouveau.use.zink
  true`, then `stop; start` (until the next boot). Check: `dmesg | grep -i gsp` shows `RM version: 570.144`, and
  `cmd gpu vkjson` names the card with `NVK` in its `deviceName`. Before Volta the display reads the pitch of a
  linear buffer in units of 256 bytes, and Mesa gave linear scanout buffers the 128 byte alignment of any texture
  (it looked for the bind flags in the wrong field): on a screen whose width is not a multiple of 64 pixels (1680,
  1440, 1366) the display stopped and the screen froze (#340). Our Mesa (`external/mesa3d`) gives them 256 bytes,
  and `kernel/patches/0052` refuses a plane whose linear pitch the display cannot read, so drm_hwcomposer composes
  that layer on the GPU instead. From Volta on, nouveau programmed a plane that did not fit within the screen's mode
  with its full size: the first frame after a switch to a smaller mode, still composed at the old size, stopped the
  display (`core notifier timeout`, `wndw-0: timeout`, every later commit `EBUSY`, no signal on the monitor, #533).
  `kernel/patches/0097` refuses such a plane in the atomic check, so the commit fails instead. GT21x, MCP89 and Fermi
  logged `drm: failed to create ce channel, -22` on every boot, since nouveau asked their FIFO for a privileged copy
  channel only Kepler and later have (#588); `kernel/patches/0098`, pending upstream, asks for it only there.
  Mesa did not offer `EGL_ANDROID_native_fence_sync` on nouveau, which Chrome and WebView create without checking:
  every `eglCreateSync` failed with `0x3004`, the GPU process restarted in a loop and quit, and pages flickered
  (#588, GT218). Our Mesa now exports a nouveau fence as a sync file (`DMA_BUF_IOCTL_EXPORT_SYNC_FILE` on the
  fence's own buffer, which the submission writes) and waits on imported ones on the CPU, on nv50 and nvc0.
  Check: `dumpsys SurfaceFlinger | grep 'Sync configuration'` names `EGL_ANDROID_native_fence_sync`. Texture clears (`glClearTexImage`, used by Skia and Chrome) read a plain surface
  template as nouveau's own surface and set up the render target from stack garbage: the GPU trapped
  (`RT_WIDTH_OVERRUN`, PTE write faults, `DATA_ERROR` on method `0x19d0`), the channel was killed and the app or
  SurfaceFlinger restarted, back to the login screen (#340). Our Mesa carries Mesa's own fixes for it, backported.
  A killed channel no longer crashes Mesa in `pushbuf_dump` (the rejected pushbuf
  zeroed the memory limits); a robust context gets a reset status, any other ends with
  `nouveau: the kernel killed the GPU channel` in logcat, and `nvc0: linear render target ...` names a linear
  render target the 3D engine cannot use. A GK104/GK106/GK107 that hangs with `SCHED_ERROR 0a [CTXSW_TIMEOUT]` and
  nothing else now logs, before the channel is killed, `ctxsw timeout:` lines with the engine status, PGRAPH's last
  method and the class on its subchannel, the FECS/GPCCS context switch state and each PBDMA's method and push
  buffer pointers (`kernel/patches/0056`, diagnostic only, one dump every 10 s at most; `dmesg | grep 'ctxsw
  timeout'`). Such a timeout usually fires in the middle of a context switch, and the recovery reset the engine
  only if it was still on the channel being killed: once the switch had moved it to the next channel the hung
  engine was left as it was, the hang came back every few seconds on other apps until SurfaceFlinger lost its
  channel, and the session restarted (#340). `kernel/patches/0061` resets an engine that timed out whatever
  channel it is on by then, and says so in dmesg (`reset after timeout done`, or `failed` with the error).
  On a GTX 660 the first timeout still comes after about 4 s with the GPU stopped while it switches away from
  SurfaceFlinger's channel, with PGRAPH in a context switch and the outgoing channel not yet saved: the step of
  nouveau's own context switch firmware that never ends is not in that dump. `kernel/patches/0082` adds it:
  `ctxsw timeout: fecs0 trace ... [ ... ]` (and one line per GPC) decodes the firmware's own trace word (`auto`,
  `save`, `load`, `chan`, `mmctx`, `strwait`, `wait`...) with the done bit it waits on, and `ctxsw timeout: fecs
  fuc` the registers each step polls (diagnostic only, same rate limit).
  That trace shows FECS in the idle wait ctx_xfer starts with: it asked PGRAPH to go idle and some unit never
  drains. `kernel/patches/0096` names it: `ctxsw timeout: gr busy [ ... ]` decodes PGRAPH's status bits with the
  busy GPC and ROP masks, `fecs engine status` the FECS engine status and RED_SWITCH pause/power bits, `gr units
  not empty [ ... ]` every hub unit that is not empty with its state (`rastwod=stalled`, `gpc1=quiescent`...),
  and one set of lines per GPC (GPCCS status, idle state, RED_SWITCH, activity fields, each TPC) and per ROP
  (activity, RED_SWITCH, CROP/ZROP status). Diagnostic only, same rate limit.
  nouveau maps a buffer in video memory for the CPU through a copy with rows as wide as the picture
  (6720 bytes for 1680 pixels) while the buffer's rows are 6912 bytes, and the software video encoder read the
  screen recording with the buffer's stride: diagonal streaks (#340). minigbm now hands a lock rows laid out with
  the buffer's pitch whenever Mesa's map has another (`minigbm: The map has a pitch of ... its rows are copied` in
  logcat, once per buffer), and the pixel stride gralloc gives out is that pitch too.
- **ANGLE without Vulkan** (#229): ANGLE, Android's OpenGL ES on Vulkan, needs a GPU with Vulkan 1.1. On a GPU
  without a Vulkan driver (GeForce before Turing, Intel HD 3000 and older) an app that asks for ANGLE (the
  `com.android.graphics.driver.prefer_angle` manifest opt-in, honoured since `ro.vendor.api_level` is 202604, the
  per-app ANGLE setting in Developer options, or `persist.graphics.egl=angle`) got `EGL_NOT_INITIALIZED` and closed
  (Strike Ops on a GeForce GTS 450). `GraphicsEnvironment` in frameworks/base now gives such an app the native Mesa
  driver when the device does not declare `android.hardware.vulkan.version` 1.1, which `pc-drivers.sh` takes away
  at boot when `pc-vulkan-probe` finds no Vulkan GPU. Where Vulkan runs, ANGLE is chosen as before. Check: logcat
  shows `GraphicsEnvironment: No Vulkan 1.1 driver for ANGLE, <package> uses the native GLES driver`, and no
  `Unload system gl driver` for that app.

### Processor and timers

- **Processor**: Android's x86_64 build needs SSSE3, SSE4.1, **SSE4.2** and **POPCNT** (Intel Core 1st
  generation or newer, AMD Bulldozer or Jaguar or newer). A Core 2 starts the kernel and then panics when
  `init` meets an unknown instruction (`Attempted to kill init! exitcode=0x00000004`).
- **TSC on the Samsung Chromebook 3** (#425, DMI `GOOGLE Celes`, Braswell N3060): the kernel marks the TSC of
  every Atom SoC reliable, which turns off the clocksource watchdog. On this board `CLOCK_MONOTONIC` went back a
  few milliseconds at a time (`Binder ... took 18446744073709551615ms` in logcat, once a system_server crash in
  `AttributedOp.finishOrPause`). Kernel patch `0078` leaves its TSC under the watchdog (the ACPI PM timer, HPET is
  off on Braswell): when the two cores' TSCs disagree, the kernel logs `Marking clocksource tsc unstable due to
  inter CPU skew` and moves to `acpi_pm`. On older kernels `tsc=watchdog` in the startup menu's kernel options
  does the same.

### Sensors and storage

- **Sensors** (`sensors/`, `android.hardware.sensors-service.pc`): the kernel's IIO devices, found by their
  channels. An accelerometer (with the mount matrix) makes Auto-rotate work on tablets and convertibles (WindowManager does not fix the
  rotation of a PC that has an accelerometer; one without keeps the rotation the user chose),
  and a light sensor feeds adaptive brightness (`config_automatic_brightness_available` and a lux curve in
  vendor/pc/ui's framework overlay; Settings offers Adaptive brightness only on a PC with a light sensor, #93).
  A gyroscope (`in_anglvel_*`, rad/s), a magnetometer (`in_magn_*`, gauss converted to microtesla, x100) and a
  rotation vector (`in_rot_quaternion_raw`, a normalized quaternion in x, y, z, w order) are listed when the
  device has them, as on the Surface's HID sensor hub; the gyroscope and magnetometer use the same mount matrix
  as the accelerometer. The HAL only checks that the channel files exist while it enumerates (reading a HID
  sensor that is powered off can block for 5 s each) and reads values once a sensor is activated (#128).
  A PC without them lists no sensors.
  The motion sensors of input devices (`EvdevSensors.cpp`) are listed too: every `/dev/input/event*` with
  `INPUT_PROP_ACCELEROMETER` gets an accelerometer (ABS_X/Y/Z, resolution in counts per g) and a gyroscope
  (ABS_RX/RY/RZ, counts per degree/s), scaled to m/s² and rad/s from the driver's resolution. This is how a Steam
  Deck's IMU (hid-steam's `Steam Deck Motion Sensors`, not an IIO device) reaches Auto-rotate and games (#283). The
  axes are the controller's (x right, y top, z out of the face), the frame Android gives a sensor of the screen
  on that face, so they go in as they are; the display's install orientation (the Deck's portrait panel
  is shown with ROTATION_90) is applied by the display, and Android's sensor frame is that of the rotated screen.
  Only a device built into the PC counts (I2C, SPI or host bus, or USB behind a port the kernel reports as
  `removable` = `fixed` or `connect_type` = `hardwired`, or a controller in the HAL's short table: the Steam Deck's
  28de:1205, whose port the firmware does not describe). A game controller on USB (ports say `unknown` on most
  PCs) or Bluetooth is left out, so one that is picked up does not turn the screen. An IIO accelerometer, when
  the PC has one, stays the default: IIO sensors are listed first. The HAL logs the first samples of each sensor (`sensors-pc`): lying flat, face up, the
  accelerometer reads z of about +9.8. hid-steam only reports the IMU with its lizard mode off: on
  the Deck it works while the controller is in gamepad mode (hold the Options button). hid-steam's default
  lizard mode stays, because it is what makes the trackpads move the pointer and the controller work as a
  mouse and keyboard on the desktop.
  When the driver or ACPI gives no mount matrix, or a wrong one, `persist.vendor.pc.sensors.accel_mount_matrix`
  sets it in the sysfs file's format (`x1, y1, z1; x2, y2, z2; x3, y3, z3`, finite numbers), e.g.
  `setprop persist.vendor.pc.sensors.accel_mount_matrix "0, 1, 0; 1, 0, 0; 0, 0, 1"` swaps x and y; the HAL
  reads it when it starts. An invalid value is logged and ignored.
  Boards whose firmware gives none have one in the HAL (`kBoardMounts` in `IioSensors.cpp`, by DMI vendor and
  product, from systemd's `60-sensor.hwdb`): the Lenovo Legion Go (`83E1`, portrait panel shown landscape) gets
  `0, 1, 0; -1, 0, 0; 0, 0, 1` (#477), and the Lenovo IdeaPad Miix 510 (`80U1`, `80XE`, BMA222E) gets
  `0, -1, 0; -1, 0, 0; 0, 0, 1` (#566, the screen turned 90 degrees off in every pose without it). The property
  still wins over it, and it wins over the driver's.
  The IIO devices are taken in number order (`iio:device2` before `iio:device10`), and on a convertible with an
  accelerometer in the lid and one in the base, the display's (`label` `accel-display`, or `location` `lid`)
  comes first, so it is the one that turns the screen; the base's (`accel-base`, `base`) comes last.
  The accelerometer, gyroscope and magnetometer of a HID sensor hub (Intel ISH, AMD SFH, a Surface's hub) are
  read through their IIO buffers (`/dev/iio:deviceN`, `IioBuffer.cpp`): every sysfs read asks the hub for a
  report of its own, so x, y and z read one after the other came from three reports and moved unevenly (#479);
  a buffer scan holds all three from one report. Until the first scan arrives the sysfs files give the values;
  after it, no new scan means the hub has nothing new. The HAL writes the listeners' rate to each one's
  `in_<type>_sampling_frequency`, and a buffered gyroscope goes up to 100 Hz (the others, and anything read
  through sysfs, stay at 20 Hz). `ueventd.rc` gives the HAL (user `system`) the node, `buffer/enable`,
  `scan_elements/*_en`, `sampling_frequency` and the three `in_<type>_sampling_frequency` files. `setprop persist.vendor.pc.sensors.iio_buffer 0` goes back
  to the sysfs reads. AMD SFH 1.1 (PCI `1022:164a`, the Legion Go) gave the accelerometer ten times too
  small (0.93 m/s² at rest), so Android dropped every sample as free fall; kernel patch `0077` divides the
  firmware value by 10 instead of 100, the 0.01 g its report descriptor declares.
  A sample whose magnitude is outside 9.81 ± 4 m/s² (WindowOrientationListener takes it as accelerating and
  proposes no rotation) is logged with its raw values, scale, offset and whether it came from the buffer or
  sysfs, at most once every 10 s per sensor (`logcat -s sensors-pc`).
- **Memory cards and internal eMMC**: `rootdir/fstab.pc` lists `/devices/*/mmc_host/*` for card readers, and an
  internal eMMC sits under the same path, so a sysfs pattern cannot tell them apart (#85: vold partitioned the
  disk the PC runs from). Our `system/vold` patch (`patches/system/vold`) ignores a disk when its
  `/sys/.../device/type` is not `SD` (an eMMC is `MMC`), when it is an `mmcblk*boot0`, `boot1` or `rpmb`, or
  when it is the disk behind `/mnt/src`, `/metadata` or `/data` (the running install, also a USB stick).
  On a stick written with the ISO (dd), the third patch leaves out every partition that starts inside the
  ISO 9660 file system (its end comes from the primary volume descriptor): the ISO's EFI and gap partitions
  never become volumes, where a saved file was lost and the boot loader could be overwritten (#435), while
  partitions added after the ISO mount as usual (#510).
  Real SD readers keep working on every PC.
- **Checking memory cards and USB drives** (#471): a dirty exFAT microSD ran `fsck.exfat` at every start until its
  timeout (80 s on 256 GB) inside vold's mount, under the VolumeManager lock, so the user's start and unlock waited
  for it and the screen stayed black on FallbackHome. The second `system/vold` patch checks a public volume
  (vfat, exfat, ntfs, ext4, f2fs) without the lock, one check at a time; the volume shows as checking meanwhile and
  mounts when the check ends. A check that times out is remembered by filesystem type and UUID in
  `/data/misc/vold/public_fsck_timeouts`: the volume mounts read-only (Android shows it as read-only), and later
  starts mount it read-only without a check until it is repaired on a computer (its dirty flag cleared) or a week
  has passed. NTFS's check now has the same timeout as the others.

### Keyboards and touchpads

- **Built-in keyboard**: `keyboard/Vendor_0001_Product_0001.idc` (the i8042 AT keyboard of laptops) sets
  `keyboard.orientationAware = 0`: InputReader turns the arrow keys of a built-in keyboard with the display rotation,
  which sent them the wrong way on a portrait-native panel such as the Chuwi MiniBook X (#142).
- **Laptop keys of the AT keyboard**: the extra keys of a laptop (brightness, microphone mute, display switch) are codes
  each maker picks, and atkbd reports them as "Unknown key pressed" (an HP ZBook Studio G5's Fn brightness keys did
  nothing). `keyboard/pc-keymap` (run by `rootdir/pc-drivers.sh` at post-fs, before the framework opens the keyboard)
  names them as udev does on Linux: it reads systemd's keyboard hwdb (`keyboard/60-keyboard.hwdb`, systemd v262.1,
  unchanged, LGPL-2.1-or-later, see `keyboard/NOTICE.md`; installed as `/vendor/etc/hwdb/60-keyboard.hwdb`), takes the
  records whose `evdev:input:`, `evdev:atkbd:dmi:...` or `evdev:name:...:dmi:...` match lines fit the keyboard and
  `/sys/class/dmi/id/modalias` (udev's lookups and order; a later line wins), and sets each `KEYBOARD_KEY_<code>=<key>`
  with `EVIOCSKEYCODE` (`!<key>` also goes on atkbd's `force_release`). Android's `Generic.kl` already maps the keys it
  gives: `KEY_BRIGHTNESSDOWN`/`UP` (224/225) to the brightness keys and `KEY_MICMUTE` (248) to `MUTE`, the microphone
  mute. `KEY_SWITCHVIDEOMODE` (227) has no Android key and is dropped. Only the AT keyboard (atkbd) is mapped, once at
  boot; USB and other HID keyboards (hwdb `evdev:input:b0003...` records, HID usage codes) could use the same tool
  later. `logcat -s pc-keymap` lists what was set. To update the hwdb, copy a newer systemd release's file unchanged.
  Machines systemd's hwdb does not list yet go in our own `keyboard/61-pc-keyboard.hwdb` (same format, installed as
  `/vendor/etc/hwdb/61-pc-keyboard.hwdb`), which `pc-keymap` reads after systemd's: for each lookup the later file
  wins, as udev's `hwdb.d` order. It holds the Dell Latitude 7410 Chromebook (#448); a record proven there is worth
  sending to systemd.
- **Webcam orientation**: the external camera HAL reports sensor orientation 0. On a portrait-native panel
  (Chuwi MiniBook X, #142) the image came out turned 90°, so `rootdir/pc-camera.sh` (init.pc.rc, post-fs, DMI match)
  binds `camera/external_camera_config_portrait_panel.xml` (`Orientation degree="90"`) over
  `/vendor/etc/external_camera_config.xml` before the camera HAL starts. Add another model to `is_portrait_panel`.
- **Lowest screen brightness**: with the slider all the way down Android asks for its lowest brightness, which
  is not off, but the panel's raw backlight level came out 0 and many laptop panels (intel_backlight on an HP ZBook)
  turn black there. The saved value kept the screen black after a reboot too. While the display is on, the backlight
  now keeps at least 1% of `max_brightness` or 1 step, whichever is larger (systemd-backlight's floor): in
  drm_hwcomposer (`utils/SysfsBacklightController.cpp`, 1 step on a backlight whose `scale` is `linear`, as amdgpu's,
  where 0 is already the firmware's minimum light) and in the backlight HAL (`lights/Lights.cpp`). Only screen off
  (brightness -1, `bl_power`) turns the backlight off.
- **MacBook keyboard backlight** (#158): applesmc registers the LED `smc::kbd_backlight`, but under the SMC
  platform device, so Android's input reader never attached it to the keyboard and F5/F6 did nothing.
  `touch/idc/apple-kbd-backlight.idc` (installed by `device.mk` for the internal keyboard product ids
  0223 to 0264 of Apple) sets `device.additionalSysfsLedsNode` to that LED, and `rootdir/ueventd.rc`
  makes its `brightness` writable by `system`. The keys then go through Android's own keyboard backlight
  controller (needs the Apple fn keys in media mode, the hid-apple default).
  The IDC file is chosen by vendor and product, so the MacBook's touchpad (`bcm5974`) read it too and became a
  second owner of the LED: the keyboard backlight controller kept one state per device, and the touchpad's
  never saw F5/F6, so it rewrote its own level on every key press and the light only flashed.
  Our `frameworks/native` attaches the extra lights of an IDC file to devices with keys only.
- **Keyboard backlight set by the laptop's own key** (#512): on a Lenovo IdeaPad 5 14ALC05 Fn+Space is handled by the
  EC, which changes `platform::kbd_backlight` (ideapad-laptop, off, low, high) itself. Android's
  `KeyboardBacklightController` owns that LED (it is under the "Ideapad extra buttons" device, and the AT keyboard's
  IDC points at it too) and wrote its own level at the next key press or touchpad touch, so the light went off.
  ideapad-laptop, like asus-wmi, dell-laptop and thinkpad_acpi, reports such a change in the LED's
  `brightness_hw_changed` (`CONFIG_LEDS_BRIGHTNESS_HW_CHANGED`). Our frameworks/native reads it
  (`EventHub::getLightBrightnessHwChanged`, `InputReader::getLightHwChangedBrightness`) and our frameworks/base reads
  it before every write: a new value there is the user's choice, 0 (off) included, kept on user input and restored
  after the 30 s timeout until a backlight key picks a level. A backlight the firmware left lit at boot keeps that
  brightness. A keyboard backlight with fewer than 10 steps and no `keyboard.backlight.brightnessLevels` in its IDC
  gets one level per step (0, 127 and 255 for the IdeaPad's 0 to 2), instead of 10 levels of which several wrote
  the same step. An LED without `brightness_hw_changed` (the Wilco EC's, #448) works as before.
- **Touchpad taps**: tap to click and tap dragging (tap, then touch again and move, to drag a window or select
  text) are both on by default. Android left tap dragging off (`touchpad_tap_dragging` read as 0); our
  `frameworks/base` reads it as 1 in `InputSettings.useTouchpadTapDragging`, which turns on libgestures'
  "Tap Drag Enable". Settings > System > Touchpad, "Tap and drag to move items", turns it off.
- **Touchpad calibration**: `touch/idc/` holds IDC files that `device.mk` installs in `/vendor/usr/idc/`.
  `Vendor_04f3_Product_009a.idc` (Elan I2C touchpad of the Acer Chromebook Spin 11 R751T, #86) and
  `Vendor_04f3_Product_0094.idc` (Dell Chromebook 11 3189, #396, same values) lower libgestures' tap pressure
  threshold, because the pad reports pressure 5 to 18 on a light tap.
  `ALPS_semi_MT.idc` (ALPS DualPoint touchpads of the Dell Latitude E6430, #403) is installed as
  `Vendor_0002_Product_0008_Version_0300/0310/0400/0500.idc`, one per semi-MT ALPS protocol version. It turns on
  libgestures' box filter and stationary wiggle filter, so the pointer stops shaking under a resting finger.
  Apple trackpads (`bcm5974`, #140) reported no position resolution, so libgestures assumed 32 units/mm and
  saw the pad three times too large: two finger scroll and two finger tap never fired.
  `kernel/patches/0018` sets 94 x 92 units/mm (libinput's values for these pads).
  `Vendor_0a5c_Product_4502.idc` (Surface Pro 7+ Type Cover touchpad over Bluetooth, #354) and
  `Vendor_3175_Product_a001.idc` (Brydge 12.3 Pro+, #166) raise libgestures' Palm Pressure: their contacts
  read above the default of 200, so every touch was taken as a palm.
- **Huawei MateBook 2016 HZ-W19**: tested on 20261204-2053. Sound, Wi-Fi on 5 GHz, Bluetooth, sensors, suspend and battery work. The volume rocker works without any option on 20261214-1847 (the `intel_hid` fix was accepted upstream). The GalaxyCore GC5024 camera works, with normal colours, on 20261221-1630 (#483); the FPC fingerprint reader has no driver.
- **Lenovo Legion Go 2 controller** (#236, 17ef:61eb in XInput mode): `xpad` reports it as "Generic X-Box pad",
  with the right stick on `ABS_RX`/`ABS_RY` and the triggers on `ABS_Z`/`ABS_RZ`. Android's `Generic.kl` reads
  `ABS_Z`/`ABS_RZ` as the right stick, so the triggers moved the right stick.
  `gamepad/Vendor_17ef_Product_61eb_Version_0100.kl` (installed in `/vendor/usr/keylayout/`) maps it like the
  Xbox 360 pad; version 0100 limits it to the `xpad` node, so the controller's HID keyboard, mouse and
  touchpad (version 0110) keep `Generic.kl`. The touchpad is a Windows Precision Touchpad, but `hid-lenovo-go`
  claimed every interface and generic hid-input folded its contacts into one `BTN_TOUCH`/`ABS_X`/`ABS_Y` set,
  so it never moved the cursor. `kernel/patches/0030` rejects that interface in `hid-lenovo-go` so
  `hid-multitouch` drives it.
- **QEMU tablets**: `usb-tablet` and `virtio-tablet-pci` report absolute X/Y positions and mouse
  buttons. The USB one has no `BTN_TOUCH`, so Android dropped it; the virtio one also advertises
  wheel keys, so Android made it a keyboard. In both, clicks did nothing.
  `touch/idc/QEMU_Tablet.idc` sets `touch.deviceType = touchScreen` and the new
  `touch.emulateTouch` property; our `frameworks/native` then classifies the device as a
  single-touch screen and uses the primary button as the touch contact, so a click and drag arrive as
  a touch at the absolute coordinates. The file is installed for QEMU's USB tablet names, the virtio
  tablet's name, and the virtio tablet's vendor/product ID (0627:0003). `device.internal = 1` treats
  it as the VM's built-in panel (the primary display; no external display lookup), and
  `touch.orientationAware = 1` keeps touches aligned when the display rotates. Android draws no
  cursor for a touch screen, so QEMU's own pointer is kept visible with the display option
  `show-cursor=on` (`iso/run_vm.sh` sets it for `--tablet` and `--virtio-tablet`).
- **Tablet mode** (#119): on a PC with a touchscreen, a switch in Settings > System and a quick settings tile
  turn it on and off. It is never on by default, and the PC does not go into it by itself: a 2-in-1's tablet mode
  switch (`SW_TABLET_MODE`) turns it on when the screen folds back and off when it unfolds, also when that happened
  while the PC was off, only with Settings > System > **Tablet mode on fold** on (`Settings.Global
  pc_tablet_mode_auto`, off by default, #531). While it is on, the built-in keyboard,
  touchpad and pointing stick are disabled and hidden from apps (games such as Call of Duty Mobile then show
  their touch controls) and the on-screen keyboard shows; USB and Bluetooth keyboards and mice keep working.
  A built-in device that carries the volume, brightness, power or sleep keys (a keyboard, or a touchpad or pointing stick
  sharing its device node with the tablet's buttons) stays on, hidden from apps, and only those keys get through.
  Built-in means what Android calls internal: not on USB or Bluetooth, or an IDC file with `device.internal = 1`
  (the way to mark a laptop keyboard that sits on an internal USB bus). The device that reports the fold or the
  lid is never disabled, and without a touchscreen nothing is.
  Apps also get the touchscreens without keyboard, d-pad and gamepad sources (a HID keyboard collection merged
  into the touchscreen would make games see an external controller).
  The state is `Settings.Global pc_tablet_mode` and
  survives restarts; `PcTabletModeController` in `frameworks/base` does the work and `dumpsys input` lists the
  devices it disabled. Settings > System > **Touch-first tablet UI** (`Settings.Global pc_tablet_mode_switch_ui`,
  off by default; contributed by elminpl, frameworks/base PR #6) also turns the display touch-first while tablet
  mode is on: apps go full screen, the active desk's windows included (#557, #486).
- **Touchpad key** (#260): the laptop's touchpad key (Fn+F6 on an ASUS Vivobook; the kernel's `KEY_TOUCHPAD_TOGGLE`, `KEY_TOUCHPAD_ON` and
  `KEY_TOUCHPAD_OFF`, which `Generic.kl` maps to F21, F22 and F23, or a plain F21 from the keyboard) turns the built-in touchpad off and on.
  Only keys of a built-in device count and they never reach apps. Only the toggle (`KEY_TOUCHPAD_TOGGLE`, F21) is the user's choice and
  survives restarts (`Settings.Global pc_touchpad_off`; `settings put global pc_touchpad_off 0` applies at once). `KEY_TOUCHPAD_ON` and
  `KEY_TOUCHPAD_OFF` (F22, F23) are the embedded controller's state right now: ideapad-laptop sends OFF when a convertible folds and ON when
  it unfolds (#357, Lenovo Flex 5). They apply until the next toggle, setting change, tablet mode change or restart and are never stored.
  Tablet mode keeps the touchpad off by itself and the toggle does nothing then; leaving tablet mode brings back the user's choice. The
  first start after #357 resets a stored "off" once (`pc_touchpad_off_version`), since folding used to store it. The Copilot key
  (Meta+Shift+F23) never touches the touchpad (#345). `PcTouchpadToggleController` in `frameworks/base` does the work; `dumpsys input` shows it.
- **Japanese keyboard** (#263): Settings > System > Keyboard > Physical keyboard > Set up keyboard layouts lists **Japanese** (OADG109A),
  `keyboard_layout_japanese` in `frameworks/base/packages/InputDevices`. The symbols follow the key tops (`"` on 2, `@` on the
  key left of `[`, `:` and `*`, `¥` and `|` on the yen key, `\` and `_` on the ro key). The yen, ro, Henkan, Muhenkan and Katakana/Hiragana keys come
  from `Generic.kl`; Hankaku/Zenkaku reaches Android as the grave key, so the layout gives it no character and a `ZENKAKU_HANKAKU` fallback.

### Bluetooth and device fixes

- **Bluetooth**: the stack starts the profiles a PC needs (A2DP source, AVRCP, HFP, HID host, GATT, OPP, PAN);
  LE Audio is off. Controllers without Low Energy work, and the default HAL no longer spins on short rfkill
  reads.
  On the legacy Intel ROM (Wireless 7260, USB 8087:07dc) the discovery LE scan runs at half the duty cycle:
  at 100% the controller never ran the Classic inquiry, which ended after 12.8 s with no result while LE
  devices showed ([#167](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/167), confirmed there:
  devices show after the update; `patches/packages/modules/Bluetooth/0003`).
  The stack asks for LE Read Buffer Size V2 only when the controller has an ISO feature (CIS, ISO broadcaster
  or synchronized receiver), as Linux does; otherwise it reads V1. An Intel Wireless-AC 9560 (USB 8087:0aaa,
  no ISO) lists V2 among its commands but refuses it, and the Bluetooth process crashed at every start and
  stayed off. A V2 answer that still fails now falls back to V1 instead of aborting
  ([#464](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/464), confirmed on 20261220-1618;
  `patches/packages/modules/Bluetooth/0006`).
  Dongles sold as the CSR8510 (USB 0a12:0001) that are clones list commands they never answer, and after
  one of them they answer nothing, not even a Reset, until they are unplugged. Linux spots them and works
  around those commands, but the HAL uses an HCI user channel, which skips that, so the stack crashed on
  Read Default Erroneous Data Reporting at every start. The stack now spots the clones the same way and
  treats those commands as unsupported (`patches/packages/modules/Bluetooth/0007`). `kernel/patches-on-surface/0007`
  lets the kernel's suspend cycle for these clones (without it their ACL data never arrives) also work
  when the dongle is plugged in while the PC runs
  ([#513](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/513), confirmed with a test patch on
  20261224-0800).
  A Command Complete or Command Status for an opcode other than the command in flight is logged and dropped,
  as Linux does: the Qualcomm QCA6174 of the Surface Go (USB 0cf3:e302) answers LE Set Random Address twice,
  and the second answer, arriving while Write Extended Inquiry Response was in flight, aborted the Bluetooth
  process at every start, so Bluetooth turned itself off and on in a loop
  ([#556](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/556), not confirmed yet;
  `patches/packages/modules/Bluetooth/0009`, next to `0004` for a response with no command in flight).
- **Samsung Galaxy Book 12 (SM-W720)** ([#154](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/154), fix pending confirmation on this PC):
  - Speakers: the ALC298 has two smart amplifiers on the codec's I2C bus that none of the other Samsung fixups
    wake. `kernel/patches/0026` adds a fixup for subsystem 144d:c14f (`model=alc298-samsung-sm-w720` forces it) that
    sends the sequence of the Windows driver (the two amplifiers, the codec's own registers, speaker or headphone
    routing by jack) at every codec init, so a resume sends it again. The volume controls are the generic ones.
  - Brightness: the OLED panel ignores the backlight class and takes its brightness through DisplayPort AUX
    writes. `pc-oled.sh` (`lights/`, started by `init.pc.rc`, this model only: DMI product `Galaxy Book 12`) runs
    `pc-oled-brightness watch` (`external/SamsungGalaxyBook12`, our fork, with `patches/external/SamsungGalaxyBook12`
    adding its Android.bp), which sends every value Android's slider writes to the backlight file to the panel and
    sends it again after a suspend. Below about 40 of 100 the panel flickers (Teetoow's note). It needs the fork in
    the tree; without it `device.mk` skips the tool.
  - Bluetooth: see below, the QCA6174 had no address of its own.
- **Apple Cirrus CS4208 sound (MacBook Air 7,2)** ([#161](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/161),
  confirmed): Apple's EFI writes the codec's subsystem id and pin layout at power-on, and the kernel tells a Mac
  by that id. `pc-audio.sh` binds the controller again to make it card 0; the codec idled in between, was powered
  down and came back with the chip's own values (`Subsystem Id: 0x10134208`, four speaker pins): no fixup, the
  speaker amplifier (GPIO0) off, stereo and the microphone on unwired pins. `pc-audio.sh` now keeps the codecs
  powered (`snd_hda_intel` `power_save` 0) from the probe until the cards are in place, then restores it. As a
  second guard, `kernel/patches/0028` picks the fixup from DMI when the codec matched none: `mba6` on the MacBook
  Air 6,x and 7,x, GPIO0 on any other Mac.
- **QCA6174 Bluetooth address**: a QCA6174 whose NVM holds no address (Galaxy Book 12) answers `00:00:00:00:5A:AD`,
  the same on every such PC, and devices paired to it dropped and could not reconnect.
  `kernel/patches-on-surface/0002` (applied after the Surface series, which also changes `btusb.c`) gives it an
  address hashed from the PC's DMI identity (stable, different from PC to PC, locally administered; random
  without a DMI identity) with the controller's own address command, only when the controller reports that default
  one, at every open.

### Wi-Fi

- **Wi-Fi**: nl80211 without a vendor HAL; the framework adds `wlan0` (Marvell's interface is renamed to it).
  The Wi-Fi hotspot runs on `hostapd` (`BOARD_HOSTAPD_DRIVER`, package `hostapd`) with its AIDL service
  `IHostapd/default`; without it the hotspot cannot start or change its settings.
  With no vendor HAL there is no Wi-Fi plus hotspot concurrency: starting the hotspot tears the station down, and
  our `packages/modules/Wifi` makes the framework tell the client mode manager, so Wi-Fi starts again when the
  hotspot stops.
  Most PC adapters have no hardware PNO (scheduled scan), so a PNO scan with the screen off gets "not supported".
  Our `packages/modules/Wifi` stops the framework from retrying that refusal: it set a wake alarm 2 s ahead
  five times in a row, and the kernel aborts every suspend attempted while a wake alarm is less than 2 s away
  (alarmtimer `-EBUSY`), so a PC whose Wi-Fi dropped while it slept went through five failed suspends, each a full
  device suspend and resume, after every such wake (#351). Other PNO failures (busy, timeout) are still retried.
  P2P is off on `wlan0` (`wifi/wpa_supplicant_overlay.conf`): on adapters without a dedicated P2P device
  (ath9k, mwifiex, most USB adapters) the supplicant would otherwise register `wlan0` as its P2P interface
  and the framework could not add the station.
  `wifi/pc-radios.sh` turns Wi-Fi back on when a laptop's Wi-Fi key lifts the radio's hard block (Android does
  not follow rfkill) and restarts the supplicant. `rootdir/pc-drivers.sh` unblocks radios another system left
  blocked and loads the modules drivers ask for by name (`pc-modprobe.sh`).
  Radio keys: Linux's rfkill-input soft-blocks radios by itself on `KEY_RFKILL` (every radio), `KEY_WLAN` and
  `KEY_BLUETOOTH`, and Android does not follow: after an HP ZBook Studio G5's wireless key (`KEY_RFKILL` from
  `wireless-hotkey`, HPQ6001) Wi-Fi and Bluetooth stayed blocked until a restart. `wifi/pc-radio-keys` (init.pc.rc,
  from post-fs) keeps `/dev/rfkill` open with `RFKILL_IOCTL_NOINPUT`, which stops rfkill-input while it is open (what
  GNOME and KDE do), watches the input devices that report those keys or `SW_RFKILL_ALL`, and runs
  `pc-radios.sh key <rfkill|wlan|bluetooth|switch-off|switch-on>`, which flips Android's own switch (the one Quick
  Settings uses): airplane mode for `KEY_RFKILL` and a radio slider, Wi-Fi for `KEY_WLAN`, Bluetooth for
  `KEY_BLUETOOTH`. Android has no key code for these keys, so they cannot go through a key layout. A second press
  within a second is ignored (some HPs send the key from the keyboard and from HPQ6001). `logcat -s pc-radio-keys`.
  `pc-radios.sh presence` (service `pc-wifi-presence`, from boot) sets `vendor.pc.wifi.present` from
  `/sys/class/ieee80211`: the image declares Wi-Fi for every PC, so SystemUI reads this property to hide the Wi-Fi
  tile and status icon and to show an Ethernet tile on a PC without a Wi-Fi adapter. True at once, false only after 10 s
  without an adapter; a USB adapter plugged later turns it back to true.
  `usbmodeswitch/pc-usb-modeswitch` (daemon, `.rc` in the same folder) switches USB Wi-Fi dongles out of their
  "driver CD" mode (#418): a Realtek RTL8821CU first shows up as a mass-storage disk (`0bda:1a2b`, and `0bda:a192`
  for RTL8852BU/CU) that the kernel ignores on purpose, and needs one SCSI eject (usb_modeswitch's `StandardEject`)
  to become the Wi-Fi adapter. It ejects the dongles already plugged in at boot and every one plugged later (uevents).
  The ids are the table at the top of `pc_usb_modeswitch.c`. `pc-usb-modeswitch /dev/bus/usb/BBB/DDD` ejects one device.
- **Broadcom Wi-Fi**: every family Linux can drive is in the image, each PCI id with exactly one driver. `brcmfmac`
  (PCIe, SDIO, USB; the firmware, NVRAM and CLM files of `brcm/` and `cypress/` come from linux-firmware),
  `brcmsmac` (BCM4313, 43224, 43225), `b43` (BCM4306, 4318 with the open OpenFWWF firmware, and 802.11n cards
  such as the BCM43222, whose firmware the PC downloads, see below) and `b43legacy` (older cards) are in-tree
  modules. Broadcom's `wl` (broadcom-sta) is built out of tree by
  `kernel/build_wl.sh` for the cards nothing else runs: the 802.11ac BCM4352 (`14e4:43b1`, Dell DW1550) and
  BCM4360 (`14e4:43a0`, MacBooks), BCM4331, BCM43142, and the ssb BCM4311, BCM4312, BCM4321 and BCM4322, whose
  b43 firmware cannot be shipped. `wl` also drives the BCM43228 (`14e4:4359`, Dell Latitude E6430) and its
  2.4 GHz version BCM43227 (`14e4:4358`) since #532: brcmsmac does not support them, and `b43` runs their N-PHY
  (revision 16, radio 2057 revision 9) only as 802.11g (b43 has no 802.11n), without the PHY's periodic
  calibration, which left the E6430 at 1 to 12 Mbps with beacon losses at -50 dBm. 802.11n does not allow
  TKIP, so an access point that offers only WPA with TKIP gets 802.11g rates (54 Mbps) with any card (mac80211
  logs `WEP/TKIP use, limiting to legacy`); WPA2 with AES on the router is the fix. `wl` runs in its cfg80211
  mode, names its interface `wlan0`, and lists only its own PCI ids; `kernel/patches/0011-*` takes those ids away from the `bcma` and `ssb` bridges, which
  otherwise bind the card and leave it without a driver (#99). `wl` reports its scan results without the time
  it saw them, and Android drops results with no time as older than the scan: `kernel/patches/0015-*` makes
  cfg80211 stamp them when they arrive (#99). The tarball is downloaded from Broadcom and
  checked against its SHA-512 (it is never stored in git), and patched with `external/broadcom-wl`. Not shipped:
  b43's own firmware (Broadcom's license does not let it be redistributed; the PC downloads it, below), Apple's firmware for the T2 parts
  (BCM4377, 4378, 4387). The NVRAM files named after an x86 board's DMI vendor and product usually have spaces
  (`brcmfmac4356-pcie.Xiaomi Inc-Mipad2.txt`), which Android's build cannot copy: `kernel/stage_firmware.sh` renames
  them with an underscore for each space and `kernel/patches/0063` makes brcmfmac ask for that spelling, so the eight
  x86 NVRAMs of linux-firmware (Xiaomi Mi Pad 2, Asus TF103CE and ME176C, Minix Neo Z83-4, Radxa Rock Pi X, Onda V80
  Plus and Intel's Cherry Trail and Bay Trail reference boards) are in the image (#579: the Mi Pad 2's BCM4356 stopped
  answering, `Retrieving cur_etheraddr failed, -5`). brcmfmac loads its vendor part (`brcmfmac-wcc`, `-cyw`, `-bca`)
  by name when the chip's firmware is up, which fails during the coldboot (`mod=wcc: failed -2`): a soft dependency in
  `kernel/modules.options` loads the three right after brcmfmac, and `rootdir/pc-drivers.sh` still probes again a
  chip that gave up. The Mobile Demand Flex10A (BCM43455 on SDIO, Cherry Trail) has an NVRAM and a Bluetooth patch of its own, named
  after it: `wifi/firmware/brcmfmac43455-sdio.mobiledemand-flex10a.txt` (the Minix Neo Z83-4 NVRAM, 37.4 MHz crystal,
  no fixed MAC) and `bluetooth/firmware/BCM4345C0.mobiledemand-flex10a.hcd` (Cypress license in the same folder,
  installed in `/vendor/etc/licenses/cypress-bt/`). `kernel/patches/0040` (brcmfmac DMI quirk) and `0041` (btbcm
  board name from the DMI) make the two drivers ask for those names, and only on that board: other BCM43455 and
  BCM4345C0 machines keep their own NVRAM (EFI or a file) and patch. Without the NVRAM brcmfmac stops with
  `HT Avail timeout` and there is no `wlan0` (#294). The first Flex10 (BCM43241B4 on SDIO, Bay Trail) has no NVRAM
  either, not even in EFI, and its DMI strings (`To be filled by O.E.M.`, board `Aptio CRB`) give a name with spaces:
  `kernel/patches/0060` points it, by those strings plus BIOS `5.6.5` of `03/28/2014`, at linux-firmware's
  `brcmfmac43241b4-sdio.Advantech-MICA-071.txt` (same chip, 37.4 MHz crystal), so nothing of its own is shipped (#407).
  **Broadcom Bluetooth patches** (`.hcd`): a Broadcom combo chip with no patch in `/vendor/firmware/brcm` works as
  Low Energy only (classic scan finds nothing). linux-firmware has only `BCM-0a5c-6410.hcd`. The MateBook HZ-W19's
  BCM4356A2 (USB `0a5c:6420`, #322) needs `BCM4356A2-0a5c-6420.hcd` (build 0293). Broadcom's WIDCOMM license lets the
  file be used only with Broadcom products and does not allow redistribution, so it is not in the image or in any repo:
  the PC downloads it itself, as it does Apple's camera firmware. `rootdir/pc-bt-firmware.sh` has a table (USB id, name,
  URL, sha256); the entries come from [winterheart/broadcom-bt-firmware](https://github.com/winterheart/broadcom-bt-firmware)
  at commit `f326999656515a0749258dfefb7cc6731e9933d5`: this one is 41531 bytes, sha256
  `1de8298472cc7fa7b794b51fb639d309bbcaf0082c6fa1fea3fa62713098f65a`. The HP 250 G4's BCM43142A0 (USB `0a5c:216d`,
  #516) takes `BCM43142A0-0a5c-216d.hcd` (build 0329, 29618 bytes, sha256
  `9ac1e0fac850eec21cda47977858039ffc774d0cfffc6688093a722efc5a3ec0`). On its ROM code the kernel times out on Read
  Local Supported Features (`Opcode 0x1003 failed: -110`), hci0 never leaves its setup, the HAL keeps waiting for it and
  the Bluetooth switch stays greyed out. When the controller is on the USB bus and the system
  is up (`boot_completed`), the script waits for a network that is not metered, downloads the file (7 tries, 30 s doubling
  up to 10 min), checks the sha256 (a mismatch installs nothing and is logged) and keeps it in
  `/metadata/pc-firmware/btfw`. The kernel only looks in the read-only `/vendor/firmware`, so the image carries an empty
  placeholder `brcm/BCM4356A2-0a5c-6420.hcd` and the file is bound over it (at post-fs on later boots). After the first
  download the controller is re-enumerated once (`authorized` 0 then 1) so btusb loads the patch without a reboot; a
  marker in `/dev` allows one re-enumeration per boot. `persist.vendor.pc.btfw.download=0` turns the download off; log:
  `logcat -s pc-bt-firmware`. Another PID's patch must not stand in for it: the 13d3:3485 one hangs this controller.
  A controller on a UART (`hci_uart_bcm`, tablets) has no id, the kernel asks for the chip's plain name and the patch is
  the board's (crystal, wiring), so its line names the board as brcmfmac does, `dmi:` plus DMI vendor-product with an
  underscore for each space, and the controller is bound again to `hci_uart_bcm` instead of re-enumerated. The Xiaomi Mi
  Pad 2's BCM4356A2 (#579) takes `BCM4356A2.hcd` ("BCM4356 37.4MHz Xiaomi A3-0084", 64031 bytes, sha256
  `a0043d2b08feca9541c72ddff7a14bd4a8811151aa0a1a19df575019cf608ca6`) from
  [xiaomi-latte-dev/docs](https://github.com/xiaomi-latte-dev/docs) at commit
  `c0c672d128e4e0dac497b4af7b40fea64df6ec19`. Its placeholder `brcm/BCM4356A2.hcd` stays empty on every other PC, and
  the kernel refuses an empty file as it does a missing one.
  A new entry means a new line in the table and a new placeholder in `device.mk`.

  **Touchscreen firmware of the Mobile Demand Flex10A (#294).** Its Silead GSL3680 (ACPI `MSSL1680:00`) needs a firmware
  that is not in linux-firmware, and kernel patch `0049` gives it the name `silead/gsl3680-mobiledemand-flex10a.fw`
  (10 fingers, 1984x1280, DMI `MobileDemand` / `Flex10A` / board `02.PMA.EMH88111V03`). The firmware comes from the
  maker's Windows driver package that the reporter published on the issue, so it is not shipped either:
  `rootdir/pc-touch-firmware.sh`, on that DMI only, downloads the package (sha256
  `8db5939f663a16d1b7734f82f2ef7c298faed88b86b2ebcf43bfaead9ea8fc9f`, unmetered network, 7 tries as above), takes
  `SileadTouch.fw` out of it (sha256 `cb0512080633805056f0aeef398935f2ba8b5ada5f28eb499ff9d8865d1adef3`) and converts
  it: every byte XOR `0x88` is C source, and the 5280 `{address,value}` pairs of `GSL_TS_CFG` are written as packed
  little-endian 32-bit pairs (42240 bytes, sha256 `61562824a9533343000d7ff5b389bec9494bc64db3328e04382888267b9419af`),
  the raw format mainline `silead.c` loads (as in onitake/gsl-firmware). It uses `unzip`, `od`, `awk` and `xxd`. The
  result is kept in `/metadata/pc-firmware/silead`, bound over the empty placeholder `silead/gsl3680-mobiledemand-flex10a.fw`
  (at post-fs on later boots), and `silead_ts` is bound to the device again once per boot (marker in `/dev`).
  `persist.vendor.pc.touchfw.download=0` turns the download off; log: `logcat -s pc-touch-firmware`.

  **Dell Latitude 7410 Chromebook Enterprise (drallion, #448).** Its sensors and keyboard backlight come through three
  parts, two of them in the kernel (`kernel/pc.config`, patch `0079`):
  - *ISH firmware.* The Intel Integrated Sensor Hub runs ChromeOS's own firmware. The kernel (`ishtp-fw-loader`) loads the
    file named by the `firmware-name` property of the ISH in the ACPI tables, here `intel/drallion_ish.bin` (the log says
    `Direct firmware load for intel/drallion_ish.bin failed with error -2`); it is not in linux-firmware, whose
    `intel/ish/` holds other, newer platforms and ships as before. `rootdir/pc-ish-firmware.sh` has a table (file, URL,
    sha256 of the package and of the file) and, once the system is up and the network is not metered, downloads the file of
    the board (`/sys/class/dmi/id/board_name`, `Drallion`) when the PC has an ISH (the package the reporter published on
    #448, checked against both sums), keeps it in `/metadata/pc-firmware/ish`, and binds it over the empty placeholder
    `/vendor/firmware/intel/drallion_ish.bin` (`ish/firmware/placeholder/`, `device.mk`; at post-fs on later boots, for
    the board alone, so an ISH still probing then finds the file when its loader asks; each bind is logged). Whether the
    file is already bound is looked up by its real path in `/proc/mounts` (`/vendor` is a link to `/system/vendor`): by
    the `/vendor` path it never looked bound, and every run bound it again over the last one. The
    kernel's "Direct firmware load" line was the test at first: by the time the system was up the audit messages had pushed
    it out of the 256 KiB kernel log, and nothing was downloaded. If the ISH runs no firmware once the file is in place
    (only the loader's ishtp client, `{C804D06A-...}`, is on the bus), it is bound to `intel_ish_ipc` again once per boot
    (marker in `/dev`), which is what the reporter did by hand. Another board needs one line in the table and one
    placeholder. `persist.vendor.pc.ishfw.download=0` turns the download
    off; log: `logcat -s pc-ish-firmware`. The table is read through a pipe, never a here-document: `sh` (mksh) writes a
    here-document to a file in `/data/local`, which an encrypted `/data` cannot take at post-fs (its key comes at
    post-fs-data), so the post-fs run exited with status 1 before it bound anything. The ISH then waited for the
    download run at boot_completed, after the sensors HAL had already reported no sensors. `pc-bt-firmware.sh` and
    `pc-b43-firmware.sh` read their tables the same way.
  - *Sensors.* `cros_ec_ishtp` and the ChromeOS EC's IIO drivers (`cros-ec-accel` with the labels `accel-display` and
    `accel-base`, `cros-ec-gyro`, `cros-ec-mag`, `cros-ec-lid-angle`) make the devices, and the sensors HAL
    (`sensors/IioSensors.cpp`) takes them by their channels as any IIO device (`in_accel_x_raw`, in m/s², rad/s and
    gauss). The EC's devices give one `scale` (and no `offset`) for the whole device, not `in_accel_x_scale` or
    `in_accel_scale`, so a channel's scale and offset are read from the channel, then its type, then the device; with
    only the channel's and the type's files the accelerometer gave raw counts (|a| about 8350 m/s² at rest) and the
    screen never turned. Three things are particular to the EC: its accelerometer reports the force
    that holds the device up, as Android does, where a HID one reports the opposite, so the HAL keeps its sign
    (`DriverTraits`, by the device name `cros-ec-`); a sensor of the EC produces nothing until `sampling_frequency` is set
    and 0 turns it off, so the HAL writes the listeners' rate on activation and 0 when the last one goes (accelerometer,
    gyroscope and magnetometer); and the hub is announced by the ISH client of the EC (`/sys/bus/ishtp/devices/{7B7154D0-...}`)
    or by `cros-ec-accel`, `cros-ec-gyro` and `cros-ec-mag` platform devices, so the HAL waits for the IIO devices as it
    does for HID hubs (SensorService reads the list once, at boot). At post-fs the ISH is only starting to boot its
    firmware, so neither is there yet when the HAL starts: with a non-empty `/vendor/firmware/intel/*_ish.bin` in place the
    HAL waits up to 20 s for the EC's client before it counts the IIO devices. What that wait found goes to
    `vendor.pc.sensors.iio_wait` (`ISH starting: 5 IIO devices, settled after 3400 ms`, in the logs' `getprop.txt`).
    Restarting the HAL later does not help, since SensorService keeps the list it read at boot: on the boot that
    downloads the file the sensors come after that list, and they are in Android from the next start. The display's accelerometer is listed first and turns
    the screen; the EC's standard frame of the lid sensor is Android's, so no mount matrix is needed. The base's
    accelerometer, gyroscope and magnetometer sit in the keyboard, so their axes are the base's, not the screen's.
  - *Keyboard backlight.* It is not on the ISH's EC but on the Wilco EC of the main board (ACPI `GOOG000C`): `CONFIG_WILCO_EC`
    registers the LED `platform::kbd_backlight`. `wilco_ec` links against `cros_ec_lpcs`, which refused to load under
    MrChromebox's firmware (`cros_ec_lpcs: unsupported system.`: BIOS version without `Google_` and vendor `Google`, not
    `GOOGLE`), so patch `0079` lets it load, registering nothing, when the Wilco ACPI device is there.
    `keyboard/Vendor_0001_Product_0001_Version_ab83.idc` (the untranslated i8042 keyboard; it repeats the orientation line of
    `Vendor_0001_Product_0001.idc`, which a version-specific file replaces) points the keyboard at that LED, and
    `rootdir/ueventd.rc` makes its `brightness` writable by `system`, so the backlight keys go through Android's own
    controller. That controller (`KeyboardBacklightController`, frameworks/base) owns the LED from then on: it writes its
    level at every user input and 0 after `config_keyboardBacklightTimeoutMs` (30 s) and with the screen off; the EC
    never changes the level by itself. A new backlight started in ambient mode, where the level is the ambient light's
    value, and with no light sensor that value stayed 0: a key press turned the backlight off, whatever was written to
    the LED. Our frameworks/base follows the ambient value only once a light sensor gave one, and a new backlight starts
    at `config_keyboardBacklightDefaultBrightness` (127, the middle level): it lights with the first key press, goes off
    after 30 s without input, and the backlight keys change it.
  - *Display brightness keys.* The Wilco EC's keyboard sends them as `E0 15` and `E0 11`, which atkbd reports only as
    `MSC_SCAN` `0x95` and `0x91` (getevent), with no key. systemd's keyboard hwdb has no Drallion record, so
    `keyboard/61-pc-keyboard.hwdb` names them by DMI (`svnGOOGLE:pnDrallion*`, `GOOGLE Drallion360/Drallion` under
    MrChromebox's firmware, and `svnGoogle` too): `KEYBOARD_KEY_95=brightnessdown`, `KEYBOARD_KEY_91=brightnessup`.
    `pc-keymap` sets them with `EVIOCSKEYCODE` at boot, and `Generic.kl` turns them into Android's brightness keys.

  **Screen and touch orientation of the Flex10A (#294).** The panel is 800x1280 portrait (DSI), mounted in the landscape
  case with its top on the left, so the firmware's screens are sideways. Kernel patch `0054` adds it to
  `drm_panel_orientation_quirks` (same DMI, exact match) as right side up, the Steam Deck's entry: the connector's
  `panel orientation` property reaches SurfaceFlinger through drm_hwcomposer's `getDisplayPhysicalOrientation`
  (`ROT_90`), Android takes the display as landscape (1280x800, install orientation 90) with no manual rotation, and
  the console turns too. Touch follows it the way it does on the Deck: the input viewport carries the install
  orientation (frameworks/base, #283) and `TouchInputMapper` undoes it for a built-in touch screen
  (frameworks/native, #283), before the display rotation, so the touch screen must report in the panel's own frame.
  The Silead controller's x runs along the panel's long side (the 1984 of the size; with the screen turned by hand,
  a swipe from the left edge to the right moved like a swipe up from the bottom), so `0049` sets
  `touchscreen-swapped-x-y`. No IDC file is needed: `silead_ts` is on I2C, so it is a built-in touch screen,
  orientation-aware by default and tied to the built-in display. The direction of the panel's short axis was not
  reported; if a touch at the top left lands at the bottom left (or top right), `touchscreen-inverted-y` (or
  `-inverted-x`, on the controller's axes, before the swap) goes into `0049`. A rotation chosen by hand before this
  stays saved and now applies on top of the landscape one: set the screen back to its normal rotation once.

  **b43 firmware (#367).** `b43` drives the 802.11n Broadcom cards that stay on the `bcma` and `ssb` bridges, such as
  the BCM43222 (`14e4:4350`, N-PHY; the BCM43228 of the Dell Latitude E6430 that #367 was about is `wl`'s since
  #532, above), but runs them with Broadcom's
  microcode, which cannot be shipped; the image only has OpenFWWF, which covers the 802.11g cores of revisions 5 to
  10. As the FaceTime HD camera and the Bluetooth patches, the PC fetches it itself, the way Debian's and Ubuntu's
  `firmware-b43-installer` do: `rootdir/pc-b43-firmware.sh` downloads
  `broadcom-wl-6.30.163.46.tar.bz2` from the URL Debian uses (b43-fwcutter `1:019-14`,
  `github.com/minios-linux/b43-firmware`, 7.3 MB), checks Debian's SHA-512
  (`0144894fbbb5e8eb...710311ae9`, in full in the script), unpacks `broadcom-wl-6.30.163.46.wl_apsta.o` (sha256
  `61b087871ee28e748f709ee6d39106d8a0b928aa2de2d7cb4b96427433bd0349`) with `bzcat` and `tar`, and cuts the 155
  `.fw` files out of it as b43-fwcutter 019 does, with b43-fwcutter's own table of offsets and lengths for that file
  and `xxd`, `awk` and `printf` (the format is small: an 8-byte header, microcode with its 32-bit words byte-swapped,
  initial values rewritten from 8-byte records to 4 or 6 bytes). No new binary is needed. The result must match the
  real tool byte for byte: the sha256 of the file list's `sha256sum` is pinned
  (`75e79f0d105038f343e35f665cf050443f1ab916bfc0937f119117068560ed50`), and a mismatch installs nothing. The files are
  kept in `/metadata/pc-firmware/b43` and the folder is bound over `/vendor/firmware/b43`. `b43` is kept out of
  ueventd (`kernel/modules.blocklist`), because it asks for its firmware while it probes: the same script, at post-fs,
  binds the folder when it is complete and then loads `b43`, so on later boots the card comes up at boot. The
  download runs once the system is up (`boot_completed`), only when a core on the `bcma` or `ssb` bus matches one of
  b43's own aliases (`modules.alias`), has revision 11 or newer and is not taken by another driver (`brcmsmac` matches
  some of the same cores); it waits for an unmetered network (Ethernet or a phone's USB tethering, since the card
  itself is the Wi-Fi), with 7 tries as above. After the first download `b43` is unloaded and loaded again so the card
  comes up without a reboot. Nothing happens when the firmware is already there. `persist.vendor.pc.b43fw.download=0`
  turns the download off; log: `logcat -s pc-b43-firmware`. `b43legacy` cards (core revisions 2 and 4) need the older
  3.130.20.0 firmware and are not covered.

  **License of `wl`**: Broadcom's Software License Agreement (`lib/LICENSE.txt` in the tarball, shipped as
  `/vendor/etc/licenses/broadcom-wl/LICENSE.txt`) lets anyone distribute the software "complete, unmodified and
  only for use with a Broadcom Product", under that agreement and with a copy of it, and makes the distributor
  defend and indemnify Broadcom against third-party claims. The module is proprietary (`MIXED/Proprietary`
  taints the kernel); the wrapper around it only carries open patches.
- **Wi-Fi power saving**: Settings > Network & internet > Internet > Network preferences has a Wi-Fi power saving
  switch, on by default (`Settings.Global pc_wifi_power_save`, unset or 1 = on, 0 = off). Off keeps the adapter out of
  power save on every path (connect, DHCP, Wi-Fi locks): `ClientModeImpl.setPowerSave` in packages/modules/Wifi sends
  power save off while the key is 0, and the change applies at once. It is for streams, games and calls that lag on
  drivers whose power save adds latency, such as `wl` on a MacBook Air, where a stream inside a browser web app never
  gets the low-latency Wi-Fi lock (#325).

### Audio and driver loading

- **Audio**: `pc-audio.sh` makes the first analog card card 0 and raises its levels (by suffix, when a codec's
  controls carry none of the usual names, and it logs the codec's subsystem id, #139); HD Audio capture uses a
  48 kHz stereo profile with the capture unmuted; SOF cards (Surface Pro 7) get their DMIC microphones, and Intel
  AVS cards (Chromebooks) their speaker card and DMIC (#59). Recordings no longer stutter: the audio HAL stopped
  pacing capture like the emulator and reads the sound card one period at a time (our `hardware/interfaces`, #72). An AVS volume control starts at its maximum: the DMIC topology's `DMIC Volume` started at 0 and the
  microphone recorded silence (`kernel/patches/0013`, #59). The kernel skips HD Audio jack events of a codec without a driver, which panicked a PC
  that restarted right after boot (`kernel/patches/0010`, #80).
- **Playback delay and crackle** (#167): playback went through three buffers of 4096 frames in series (the mixer's,
  the audio HAL's pipe and the sound card's), about a third of a second between a GBA emulator and the speaker,
  and the HAL paced the stream like the emulator, which skipped a whole buffer of sound each time AudioFlinger was
  late (`logcat -s AHAL_StreamPrimary` showed `skipping transfer (4096 frames)` hundreds of times while Eden played).
  Our `hardware/interfaces` makes playback write straight to the sound card from the stream's worker (the
  blocking write paces it; nothing is dropped or skipped) and sets the primary output's buffer to 20 ms (1024 frames at
  48 kHz) instead of 85 ms. Capture keeps its pipe and buffer. There is still no fast (`FAST`/`RAW`) or MMAP output:
  the policy has only the primary output, so AudioFlinger logs `mismatch between requested flags` for Oboe/AAudio
  low-latency streams and serves them from the normal mixer. A second output on the same HDA PCM would need the HAL to
  mix, so it is not offered yet.
- Two loud sounds at once no longer crackle (#585: TalkBack's speech over its earcons or a notification). The primary
  output is offered in float first, so AudioFlinger hands its mix to the HAL with headroom over full scale, and the HAL
  (our `hardware/interfaces`) limits a float stream's peaks to -0.2 dBFS before writing the
  PCM in its own format, instead of the 16-bit format clipping every sample above full scale.
- Clicks right after speech with other sounds playing (#603: games for the blind, TalkBack over a game) are gone. The
  sound card's playback buffer held exactly one 20 ms buffer of AudioFlinger's, and when a track has nothing ready (TTS
  at the end of each sentence) AudioFlinger waits a whole buffer before writing the mix, so the card ran dry and
  restarted. The HAL (our `hardware/interfaces`) opens a built-in playback PCM with two of the
  stream's buffers (2048 frames in 4 periods of 512 at 48 kHz), 20 ms more delay. The HAL logs one `playback:` line
  per stream (`logcat -s AHAL_StreamAlsaMonoPipe`) with its writes, the lowest fill and the underruns.
- **Slow drivers**: `kernel/modules.blocklist` keeps modules whose probe takes seconds out of ueventd, which loads
  one module at a time and makes no device node meanwhile; `rootdir/pc-slow-modules.sh` loads them in the
  background. hp-wmi took 2 s on an HP Pavilion x360, long enough for apexd to give up and Android to reboot in a
  loop (#80).

### Cameras

- **Camera**: USB webcams through the external camera HAL; minigbm aligns NV12 and YV12 strides, and the
  camera HAL's SELinux policy finds the gralloc allocator and mapper. `camera/media_profiles_V1_0.xml` gives
  webcams 100 to 107 a 640x480 recording profile at 30 fps (H.264 and AAC), which a camera app's video mode
  needs; CameraX builds 720p and 1080p from it on a webcam that has those sizes. The webcam HAL also lists
  each frame rate as a fixed range (our `hardware/interfaces`): CameraX apps such as Aperture only
  offer video at a fixed rate, and crashed in video mode without one (#72).
  A laptop's built-in webcam (`removable` = `fixed` on its USB device) reports the front camera, a plug-in one
  the external camera; both keep the HAL's IDs from 100. Aperture took only cameras 0 and 1 as main cameras and
  left the built-in webcam out as an auxiliary camera, so it found no camera while other apps used it (#520):
  `patches/packages/apps/Aperture/0002` makes the camera with the lowest ID of each facing a main camera too.
  The HAL locks the frames it fills with `CPU_WRITE_OFTEN` only (our `hardware/interfaces`): with the
  consumer's `CPU_READ_OFTEN` in the lock, gralloc read every frame in through a GPU copy on AMD and copied it
  back at unlock, 30 times a second (#351).
  A webcam that does not stream 640x480 or 320x240 (only 16:9 sizes, a Dell Chromebook 11 3189's) still lists them:
  the HAL crops and scales them from its smallest larger size. CameraX asked for the profile's 640x480 and the
  configuration failed, so Aperture closed in video mode. The HAL also waits up to 3 s, as cameraservice does, for
  the buffer of each request, and gives back a buffer that comes after it gave up: one kept buffer left the preview
  stream unable to drain, and switching to video closed the camera (#548, both in the `hardware/interfaces` fork).
- **Cameras behind an Intel IPU6** (Surface Pro 9, #130, and Surface Go 4, #558; both Surface Go 4 cameras give a
  picture on 20261225-1604, the Surface Pro 9 has not tried the camera HAL yet): [libcamera](https://libcamera.org/)
  (LGPL-2.1+, upstream v0.8.0 at `external/libcamera-upstream`; AOSP's `external/libcamera` is ChromeOS' older copy
  without the software ISP) is built by aospext with its simple pipeline, software ISP and Android camera HAL
  (`camera.libcamera`), which LineageOS' AIDL provider for camera HAL modules loads (`ro.hardware.camera=libcamera`,
  `ICameraProvider/internal/0`). Our changes are patches in `camera/libcamera/patches`, applied to aospext's copy:
  the IPU6 takes unpacked 10-bit Bayer (`bayer_packing: unpacked` in `camera/libcamera/configuration.yaml`; packed
  overflows the CSI-2 FIFO), stray high bits of unpacked samples are cleared, the HAL reports only the rotation
  libcamera leaves (the front OV5693 flips in the sensor, the rear OV13858 has no flips and reports 180), an `aosp`
  platform allocates and maps buffers through libui's gralloc, every Android stream (preview, YUV, JPEG) is made in
  software from the software ISP's RGB (or a greyscale sensor's R8/R10), and cameras load without a
  `camera_hal.yaml` entry. libcamera logs to logcat (tag `android.hardware.camera.provider-service.lineage`, from
  `camera/libcamera/patches/0007`): warnings and errors from everything, information from the HAL, the camera
  manager, the IPA manager and proxy, and the IPU3 pipeline and IPA; `setenv LIBCAMERA_LOG_LEVELS` or
  `LIBCAMERA_LOG_FILE` on the service still win. `kernel/patches/0031` reports the OV13858 upside down and starts the OV5693 with both
  flips on. Software ISP tuning: `camera/libcamera/ipa/softisp`. `libcamera-cam` (libcamera's `cam`) is in
  `/vendor/bin` for tests from a root shell with `stop vendor.camera.provider`. Building it needs python3 with
  jinja2, ply and yaml, and openssl, on the build machine.
  The simple pipeline fills in a buffer count of 0 (what the HAL asks for) without reporting the configuration as
  adjusted (`camera/libcamera/patches/0015`): the HAL refuses an adjusted configuration, so both IPU6 cameras of a
  Surface Go 4 opened and then failed to configure their streams (#558; both give a picture on 20261225-1604).
  The software ISP's white balance starts each configuration from the camera's last estimate
  (`camera/libcamera/patches/0017`): libipa started it from unity gains, the sensor's raw green, as our tuning files
  have no colour gains curve, and the gains move a fifth of the way per frame, so every open of the camera and every
  reconfiguration (a video call changing resolution) flashed green for about half a second (#558).
  On such a camera all the Android streams come from one RGB libcamera stream, and they share its buffers
  (`camera/libcamera/patches/0018`): a mapped stream used to allocate its own the first time a request left out the
  first stream, which libcamera refuses once the camera runs, so every photo (a still capture with only the JPEG
  stream) crashed the camera provider in `Request::addBuffer` (#558). A request now waits up to a second for a free
  buffer, fails instead of crashing when none comes, and a failed request gives its buffers back.
- **Cameras behind an Intel IPU3** (Surface Go 1 to 3 and other Skylake to Amber Lake PCs; pictures reported
  on the Surface Go 1, #426, the Surface Pro 6, #466, the Huawei MateBook HZ-W19, #483, and the Dell Latitude 5290
  2-in-1, #517): the
  same libcamera build has the `ipu3` pipeline handler (CIO2 receiver and ImgU ISP, with the ImgU firmware
  `intel/ipu3-fw.bin`) and its IPA, which has no tuning for these sensors and takes `ipa/ipu3/uncalibrated.yaml`.
  The ImgU gives NV12 itself, so no software ISP. `camera/libcamera/configuration.yaml` lists `ipu3` in
  `pipelines_match_list`. `kernel/build_kernel.sh` takes four patches of linux-surface's `cameras` set (the rest of
  it stays out): the TPS68470 PMIC passes I2C on to the devices wired behind it (daisy chain), the rear camera's
  focus motor (DW9719) waits for its supply before it is probed (a focus motor that never probes keeps the CIO2
  from registering any camera), and the OV8865 programs its mode when the stream starts, since the focus motor
  keeps it powered. The IPU3 IPA's autofocus follows `AfMode` (`camera/libcamera/patches/0008`): manual is the
  default and what Android's AF off gets, so the lens stays put (at 1 m, or at `LensPosition`); auto scans once per
  `AfTrigger`; continuous keeps scanning as before. The HAL still reports only AF off. `LensPosition` maps linearly
  onto the 1024 VCM steps (0 is infinity, the last step 10 cm) until lenses get a calibration.
  The NV12 buffer the HAL adds for a JPEG stream is allocated with camera write (`camera/libcamera/patches/0010`),
  so gralloc gives it the ImgU's 64 byte line pitch instead of the GPU's 256 (photos at 1920 or 1600 wide had a
  green band at the bottom, #460), and the JPEG encoder reads lines of the stream's stride. The ImgU has two
  YUV outputs (main and viewfinder): when Android asks for more YUV sizes than that, as a camera app's photo mode
  with a preview, a YUV stream and a JPEG stream does, the HAL makes the smallest YUV stream from a larger NV12
  one in software, centre cropped to its aspect ratio and scaled (`0011`, #466).
  The GalaxyCore GC5024 front camera of the Huawei MateBook HZ-W19 and MateBook E (#483, works on the HZ-W19 on
  20261221-1630) comes from
  [neariot's huawei-matebook-e-camera](https://github.com/neariot/huawei-matebook-e-camera) (GPL-2.0): its sensor
  driver (`kernel/patches/0074`, `CONFIG_VIDEO_GC5024` in `pc.config`), ipu-bridge's `GCTI5024` entry (`0075`)
  and the TPS68470 board data of both models (`0076`; the HZ-W19's matches any INT3472 instance). It streams the
  1920x1080 crop at 30 fps (`options gc5024 mode_1080p=1` in `kernel/modules.options`): the full 2592x1944 mode is
  below 30 fps, and libcamera's HAL drops such YUV streams. `camera/libcamera/patches/0009` gives libcamera its
  sensor helper and properties (the IPU3 IPA refuses a sensor without a helper) and lets a sensor without test
  patterns turn them off. It takes `uncalibrated.yaml`. The IPU3 IPA subtracted a black level of 64 on every sensor,
  which tinted the GC5024's picture green (#483, #466): `camera/libcamera/patches/0012` makes it use the sensor
  helper's black level (0 for the GC5024, 16 for the OV5693) and keep 64 for a sensor without one. The Surface Pro 6's
  rear OV8865, which has none, still came out green (#466); `camera/libcamera/patches/0013` logs, at info level and
  every 60 frames, the white balance's counted zones, their means and its gains, and the black level once per stream
  (tags `IPU3Awb` and `IPU3Blc` in the camera provider's log), to tell a white balance that never converges from a
  black level that takes too much. A white sheet in daylight came out neutral, and only dim scenes were green:
  libcamera 0.8's IPU3 white balance counted frames with 10 or fewer bright enough zones as valid, ran the grey
  world on zero means and pulled its gains back to 1.0, the sensor's raw green. `camera/libcamera/patches/0014`
  marks those frames invalid, so the last gains stay, as the IPU3 IPA did before it moved to libipa. A dim room
  still came out green on 20261225-1604: every configuration (each time the camera opens, and the camera app's
  reconfiguration for a photo) started again from unity gains, as the uncalibrated tuning file has no colour
  gains curve, and with no zone bright enough they stayed there. `0016` starts each configuration from the
  camera's last estimate, and when fewer than 11 zones reach 16 of 255 runs the grey world on the zones down to
  4 of 255 (logged as "(dim)") before keeping the gains.
  The Dell Latitude 5175 (#510, not tested yet) has a front OmniVision OV5670 (`INT3479`) and a rear OV8858
  (`INT3477`) behind a TPS68470. Its board data (`kernel/patches/0087`) is the Latitude 5285's, from
  [Thierry Chatard's series](https://lkml.iu.edu/2604.3/02094.html) (v6, tested there with both cameras); `0083`
  (the board data names the clock consumers), `0084` (ipu-bridge's `INT3477`, 360 MHz) and `0085` (the ACPI ID
  of ov8858) are his patches, and `0086` makes ov8858 wait for the endpoint ipu-bridge adds. libcamera already has
  the helpers and properties of both sensors; they take `uncalibrated.yaml`.
  The Dell Latitude 5290 2-in-1 (#517, both cameras work on 20261222-1705) has the same module on its PMIC `INT3472:05`. Its board data
  (`0090`) takes the 5175's values plus the VCM supply of the rear DW9714 lens driver (`vcc` of
  `i2c-INT3477:00-VCM`), as [Vitalii Tytskyi's 5290 kernel](https://github.com/vitovt/dell-5290-camera-kernel)
  (tested there with both cameras) does. `0088` is Thierry's quirk for the 5285's I2C4 (`INT3446`), whose MMIO
  the firmware also gives to another device (`-EBUSY`), and `0089` adds the 5290 to it, as that kernel does.
- **FaceTime HD camera (MacBooks)**: the Broadcom 1570 PCIe camera (`14e4:1570`) of 2012 to 2017 MacBooks has no USB
  or UVC side, so it needs [patjak's `facetimehd`](https://github.com/patjak/facetimehd) (GPL-2.0, our fork [mateusseiboth/facetimehd](https://github.com/mateusseiboth/facetimehd)), built out of tree
  by `kernel/build_facetimehd.sh` (the commit is pinned in the script; it compiles unchanged against 7.2) and
  kept out of ueventd (`kernel/modules.blocklist`). The camera's own processor runs Apple's firmware, which
  Apple's license does not let anyone redistribute, so it is not in the image: **Diagnostics > Camera** has a
  **Download firmware** button for the Mac's owner. It starts (`ctl.start`)
  `pc-facetimehd-fw` (`rootdir/pc-facetimehd-firmware.sh`), which fetches only the pieces it needs from Apple's
  macOS Sierra 10.12.6 update with HTTP range requests (about 18 MB: `AppleCameraInterface` for `firmware.bin`
  5.60.0, which every FaceTime HD Mac supports including the 12-inch MacBook, and `AppleCameraAssistant` for the
  eleven sensor calibration files `NNNN_01XX.dat`), checks each against the SHA-256 sums pinned from
  [facetimehd-firmware](https://github.com/patjak/facetimehd-firmware) and keeps them in
  `/metadata/pc-firmware/facetimehd` of the install folder (so updates keep them). `pc-facetimehd.sh` (post-fs, and
  again after the download) binds that folder over the empty `/vendor/firmware/facetimehd`, where the kernel looks,
  loads the module and binds the camera; the driver picks the calibration file by sensor (the files are optional,
  the camera works without them but with less accurate colors). The driver exposes one `/dev/video` node that
  streams YUYV at the sensor's size (1280x720, or 848x588 on the 12-inch MacBook) and no MJPEG, which the external
  camera HAL did not list: our `hardware/interfaces` adds YUYV (converted with `libyuv::YUY2ToI420`; a
  webcam with both keeps MJPEG) and reports a camera on the PCI bus as the front camera, like a built-in USB
  webcam. It works on a MacBook Air 7,2 after the firmware download (#185, see Tested devices). `pc-facetimehd-firmware.sh` needs `curl` (added to the
  image, HTTPS with Android's CA folder), `sha256sum`, `gzip`, `head` and `tail` from toybox, and `pc-xzcat`
  (`xzcat/`, built on `liblzma` of external/lzma, installed in `/vendor/bin`) because toybox has no `xz` or `xzcat`:
  that missing tool made the first version fail on every Android PC with "Could not download the firmware from Apple"
  (#185), although the script had run fine on a Linux host. Every step and the exact error go to logcat
  (`logcat -s pc-facetimehd-fw`, with curl's exit code and the PC's date). On failure `vendor.pc.facetimehd.state` is
  `failed` and `vendor.pc.facetimehd.reason` says why (`network`, `clock` for certificate errors from a wrong date,
  `apple` for an HTTP error from Apple's server, `damaged` for a bad download or checksum, `storage`, `tools`), and
  Diagnostics shows the matching sentence. The service runs as `root` in init's shell domain while SELinux is
  permissive; it needs its own domain (network, `/metadata`, `/data/local/tmp`, the properties) before enforcing.

### GPU selection and video

- **One GPU draws everything** (#398, `rootdir/pc-gpu-power.sh`): the script also publishes the render node of the GPU that
  drives the panel as `vendor.pc.gpu.render_node` (for example `/dev/dri/renderD129`). Mesa's Vulkan loader (RADV, ANV,
  hasvk, NVK), its EGL and the codec2 service use that node only, so a laptop with an AMD iGPU and an AMD dGPU no longer
  draws Chrome and Unity into buffers minigbm allocated on the other GPU (scrambled tiles). Without a panel (a desktop
  with two render nodes) it publishes the last render node whose GPU has a connected screen (#290). One GPU: nothing
  changes.
- **Discrete GPU off when idle** (#189, `rootdir/pc-gpu-power.sh`, post-fs, before the composer opens the cards):
  - *MacBook with gmux* (apple-gmux, built in: `kernel/config.d/gmux.config`): the firmware leaves the panel mux on the
    discrete Radeon when the system is not macOS, so i915 cannot read the eDP link ("failed to retrieve link
    info, disabling eDP") and the Radeon drives the screen at 50 to 60 C at idle (no ACPI power resource: only gmux
    can cut the power). Kernel patch `0024` can switch the mux and the default VGA device to the Intel GPU in
    gmux's probe, but it is **off by default on every model**: version 20261207-1737 did it on the MacBookPro11,5
    and the screen went black with the system never coming up (#189). The switch happens only with
    `apple_gmux.igd=1` on the kernel command line (GRUB entry "LineageOS (MacBook: Intel GPU, experimental)").
    Then the script waits for both GPUs and the internal panel on the Intel one, and writes `OFF` to
    vga_switcheroo; no panel on the Intel GPU: it writes `DIS` and the Radeon takes the panel back. Without the
    parameter the Radeon stays the active GPU and the script changes nothing here. `vendor.pc.dgpu` says `off` or
    `back` when the switch ran; `pc.dgpu=on` on the kernel command line leaves everything as the firmware has it.
    **With the Radeon off, the ports wired to it (HDMI, Thunderbolt/DisplayPort) show nothing**: write
    `echo ON > /sys/kernel/debug/vgaswitcheroo/switch`, then `echo DIS > ...`, as root in the Terminal, for an
    external screen. Check with `apple_gmux.igd=1`: `cat /sys/kernel/debug/vgaswitcheroo/switch` shows
    `IGD:+:Pwr` and `DIS: :Off`; `dmesg | grep -i gmux` has "switching the panel to the integrated GPU".
    The switched-off GPU's HDMI audio controller used to make `pc-audio.sh` hang (#277): unbinding it never ended
    (the kernel kept its card locked, patch `0039`), so the speakers had no sound and the PC could not power off.
    The kernel now unbinds it, and `pc-audio.sh` leaves a powered-off controller unbound, so the built-in sound card
    is card 0 (`cat /proc/asound/cards`).
  - *Any other AMD discrete GPU* that drives no screen and is not the boot GPU gets `power/control` `auto` (GPU,
    its audio function and the bridge above), so amdgpu or radeon runtime-suspends it while nothing uses it
    (D3cold where the board has `_PR3`). `/sys/bus/pci/devices/<addr>/power/runtime_status` shows `suspended`.
    A GPU that drives a connected output is left alone. NVIDIA keeps its own handling in `pc-drivers.sh`.
  - *Which GPU draws*: gralloc (minigbm's gbm_mesa driver) allocates every buffer on the render node of the GPU that
    drives the laptop's own panel (eDP, LVDS or DSI connected), and the Vulkan dispatcher (`vulkan_pc.c`) follows the
    same rule; with no such panel it is the node `pc-gpu-power.sh` published at boot (`vendor.pc.gpu.render_node`,
    fixed for the whole boot, so a monitor plugged in later moves nothing), else the last GPU with a connected screen,
    else the last render node. A hybrid laptop with Intel on the panel and an AMD card beside it used to draw on the
    AMD GPU into buffers the Intel display engine could not read (white screen with horizontal bands, #192). A desktop
    with its monitor on the Intel iGPU and an RTX card on nouveau, which registers its render node last since it loads
    GSP, drew on NVIDIA and showed nothing (#290). `logcat | grep minigbm` shows `Found GPU ... (<reason> node ...)`,
    the reason being `panel`, `published`, `screen`, `only` or `last`.
  - *A monitor on the other GPU* (the HDMI port of an NVIDIA card on nouveau, the panel on Intel): the panel's GPU
    draws everything and `drm_hwcomposer` shows that display through a copy of each frame. Its client target is
    allocated linear (minigbm, only while connected screens hang on two GPUs), the display's GPU copies it into a
    scanout buffer of its own (EGL on its render node, `libEGL_mesa.so`; the CPU if EGL fails) on a separate thread,
    and the plane flips to the copy. The copy runs about one frame behind; the client target before is released with
    the fences of its dma-buf (taken once its copy is submitted, `DMA_BUF_IOCTL_EXPORT_SYNC_FILE`), which the renderer
    waits for before drawing into it again: no frame is drawn over while it is copied, and the panel is never held
    back. A client target already imported on the display's GPU is kept (five at most, released on a mode or size
    change) instead of imported again for every frame (the lag and flicker on a 240 Hz monitor). The monitor keeps its own refresh rate. Laptops with one GPU, and PCs with no panel, are unchanged.
    `logcat -s drmhwc` shows `Display N is on another GPU than the renderer`, `Client target copy path ...: EGL` and,
    every two seconds, the copy rate and time (about 3.4 ms when idle at 1080p; a mean far above that while the screen moves is what to report).
  - If the Radeon stays on as the display GPU, idle heat comes from its clocks: amdgpu's SI power management
    (`cat /sys/class/drm/card*/device/pp_dpm_sclk pp_dpm_mclk power_dpm_force_performance_level`) most likely keeps the memory
    clock high on a panel as large as 2880x1800 (switching it needs enough blanking time; not measured here, the
    readings are for the reporter), a kernel matter, and switching the panel to the Intel GPU is the fix.
- **Video**: Codec2 through the AIDL HAL (`media.c2.hal.selection=aidl`) and a seccomp addition for Mesa in
  `media.swcodec`. The video engine of the GPU decodes H.264, HEVC, VP8, VP9 and AV1 and encodes H.264
  (`codec2/`, VA-API); apps get it first, except AV1
  (its 10-bit streams are not decoded), and the software codecs stay. The service is the vendor's Codec2 store,
  `android.hardware.media.c2.IComponentStore/default`, the name the framework and native Codec2 clients ask for
  (#525); the software codecs keep `IComponentStore/software`. HEVC Main 10 is decoded too, when the driver has
  `VAProfileHEVCMain10` (`vainfo`): the frames are P010 (`HAL_PIXEL_FORMAT_YCBCR_P010`), a 10-bit stream is told to the
  framework as the output format `color-format` P010, and a driver without Main 10 does not declare the profile. VP9
  profile 2 is not decoded. Every H.264 Baseline stream is decoded as Constrained Baseline, whatever its constraint
  flags say (system/desktop/cros-codecs): the clips WhatsApp sends, `avc1.42001F`, set none and closed the decoder (#565).
  After a seek or a loop the decoders start again at the next key frame (H.264 IDR,
  HEVC IDR, CRA or BLA, VP8, VP9 and AV1 key frames): the HEVC pictures that lean on the frames before a CRA
  (RASL) are dropped, not decoded against missing references (#357).
  AV1 global motion that jumps far from the previous frame's (a fast pan) is read in full: the parser left out the
  start of the range of the last subexponential code (system/desktop/cros-codecs), and the warped blocks broke and
  spread until the next key frame on every GPU, as YouTube's 1080p AV1 did (#472, #550).
  `logcat -s PcDecoder PcOutputBlocks minigbm` shows `10-bit stream: frames are P010`.
  First tested on a Ryzen 5600G; the Intel paths here come from reports on Intel PCs (#125, #547). `setprop
  persist.vendor.pc.hwvideo 0` turns the video engine off (only the software codecs stay), at once and after restarts. On Intel GPUs on the `xe` kernel driver (Lunar Lake and later) the decoders are not offered, so video uses the software decoders: the decoded frames came out as green static (#160). `setprop persist.vendor.pc.hwvideo.xe 1` and a restart lets the decoders use that GPU again, for testing. Output buffers and copies: a SurfaceView's buffers (the screen's, `HW_COMPOSER` in the buffer queue's usage) get the decoder's frames with no copy, in the driver's layout (tiled on Intel, with its modifier). Every other buffer (an app's SurfaceTexture or ImageReader, as Facebook, Instagram and Chromium play through, and ByteBuffers) is linear. Intel's media drivers (iHD, i965) write decoded frames tiled whatever the buffer says (#62), so on Intel such a buffer comes with a tiled one from the HAL to decode into (`DecodeBuffers` in `codec2/service/PcOutputBlocks.cpp`, reused for the stream, about as many as the decoder keeps references), and the bridge copies each frame into the app's buffer with the GPU's video processor (`Copier` in `codec2/bridge/src/lib.rs`, VA-API VPP, before the frame goes out; #125; the decoder's surface of each decode buffer and the video processor's of each app buffer are made once and kept for the stream, #472). AMD's VA driver writes linear buffers as they are: no copy there. `logcat -s pc_vadec` says `linear buffers get their frames through the video processor` when the driver is Intel's, and `PcOutputBlocks` logs both layouts. H.264 and HEVC input may end with zero bytes after its last NAL unit (ExoPlayer's MPEG-TS samples, as HLS live TV apps play, end with the first zero of the next start code): the bridge takes them as read, where the decoder failed every picture with `No NAL found` and the app showed "could not decode the video" (#531). An encoder's input surface (screen recording) comes
  from the framework (`debug.stagefright.c2inputsurface=-1`): there is no OMX to ask for it. On i965 (Braswell and other older Intel GPUs) the screen's RGB frames go to NV12 through the driver's video processing with no background color: with one, i965 cleared the target with the blitter while the conversion was drawing it, and the top of some frames of a screen recording came out black (#547). A multi-touch screen is declared on every PC (with `faketouch`), so the Play Store lists the apps and games that require one; the key mapper plays their touches from the keyboard and mouse.
- **Play Store and the headless system user**: the Play Store stays installed in user 0. The Play Store of the
  person's user starts its installs through a service of user 0's Play Store (`MultiUserCoordinatorService`);
  20261204-1506 took it out of user 0 (#123) and every install stayed pending (#138). `pc-headless-apps.sh`
  (init.pc.rc, at boot) puts it back on installs where it is missing; when the install is on a hard disk it
  waits until someone has signed in, so user 0's package broadcasts do not compete with the login screen (#229).

### Mobile data and GPS

- **Mobile data and GPS** (`modem/`): the LTE/GNSS modem built into many business laptops (Dell DW5829e and
  DW5820e, Lenovo, HP and Foxconn T77W968 and the other Qualcomm X20/X55 modules, Sierra EM7xxx, Quectel EM12).
  One root daemon, `pc-modemd`, owns the modem, because two processes on `/dev/cdc-wdmN` would fight over MBIM
  transactions. It finds the modem in sysfs (a USB device with a `cdc_mbim` or `qmi_wwan` interface, its
  `cdc-wdmN`, `wwanN` and serial ports, or the kernel's `wwan` class), and then:
  - **Data**: our own MBIM client (no libmbim) opens the device, reads its capabilities, checks the SIM (no SIM or
    a PIN-locked one only shows in Settings, quietly), turns the radio on, registers, attaches, connects with the
    access point (`modem/daemon/AccessPoint.cpp`: the APN set in Settings, or an empty one first, so the modem and
    the SIM choose, then the APNs provisioned on the SIM; with the user name, password, authentication and IP type
    set in Settings, each authentication and IP type tried in turn), reads the IP
    configuration and puts the addresses and MTU on `wwan0` (rtnetlink). It reconnects when the network drops.
    `PcModem` (a system app) registers a `NetworkAgent` for `wwan0`, so Android gets a metered cellular network with
    routes, DNS and validation. A NetworkAgent was picked over Ethernet because `EthernetTracker` runs DHCP on the
    interface (the modem has none) and cannot take an address that changes at every connection.
    Only MBIM modems get data; a `qmi_wwan` modem gets GPS only.
  - **GPS**: `android.hardware.gnss-service.pc` (AIDL `android.hardware.gnss` V7, minimal: start and stop, a
    location from RMC and GGA, satellites from GSV and GSA, the NMEA callback; the extensions report unsupported)
    asks the daemon for the engine over `/dev/socket/pc_modemd` and reads NMEA back. The daemon tries these ways to
    start the engine in order until NMEA arrives (`modem/daemon/Gps.cpp`, `kStrategies`), logging each attempt:
    QMI LOC over MBIM (NMEA reports; the sentences come as QMI indications and usually on the NMEA port as well;
    first, because a Qualcomm modem's NMEA port streams empty sentences while its engine is off), a serial port
    that already streams NMEA, AT commands for Quectel (`AT+QGPS=1`), Sierra (`$GPS_START` written to
    the NMEA port), Fibocom, Telit, SIMCom, u-blox, and the `AT$GPS=1` and `AT+GPS=1` variants.
  - **Settings**: Network & internet > Mobile data: the switch (`persist.sys.pc.modem.enabled`), the access point,
    the modem's state and the GPS state. The entry shows only where the daemon found a modem. The access point
    dialog has the fields of Android's APN editor that an MBIM session uses, one property each, all empty for
    automatic: APN (`persist.sys.pc.modem.apn`), user name and password (`apn_user`, `apn_password`),
    authentication (`apn_auth`: `none`, `pap`, `chap`, `pap_chap`; automatic is PAP or CHAP with a user name, none
    without), MCC and MNC (`apn_mcc`, `apn_mnc`: the access point is used only with a SIM whose IMSI starts with
    them), APN type (`apn_type`: used for mobile data when empty or with `default` or `*`, as on Android), protocol
    and roaming protocol (`apn_protocol`, `apn_roaming_protocol`: `ipv4`, `ipv6`, `ipv4v6`; automatic is IPv4v6
    and then IPv4; the roaming one applies while the modem is registered on another network). An access point for
    another carrier or without `default` is left out and the automatic one is used, which the log says. Proxy and
    MMS fields are not there: the daemon carries no MMS. A session that the network accepts but gives no address
    goes on to the next attempt.
  - **Diagnostics**: everything the daemon tries and gets goes to logcat with the tag `pc-modemd` (the GNSS HAL
    uses `pc-gnss`, the app `PcModem`), so the Diagnostics app's log zip shows where it stopped.
    `adb shell pc-modemd --probe` prints the same report (device capabilities, SIM, radio and registration state,
    the IP configuration, each GPS strategy and its result, the first NMEA lines); it runs a GPS test of up to
    100 seconds. `pc-modemd --report` prints the log kept since the daemon started, without the test.
    The kernel side (`cdc_mbim`, `qmi_wwan`, `option`, `qcserial`, `wwan`, `cdc-wdm`) is already built as modules.
  - **Quirks** (`modem/daemon/ModemQuirks.cpp`, chosen by the modem's USB id and driver, before each MBIM open):
    the Surface Go and Go 2 LTE modem (Qualcomm Snapdragon X16, USB `045e:096e` on the Go, `045e:09a5` on the Go 2, `cdc_mbim`) does not take the NTB input
    size cdc_ncm sends while it binds, and answers every MBIM open with a failure. The daemon writes `rx_max` under
    `/sys/class/net/wwan0/cdc_ncm/` (16383, then 16384, so cdc_ncm sends the size again), as linux-surface's wiki
    does at boot before ModemManager starts; the reporter's test of the same writes opened the modem (#238).

### Displays and wake-ups

- **Displays**: `drm_hwcomposer` opens every DRM card; the internal screen paces SurfaceFlinger on two screens.
  Settings > Connected devices > External displays shows the **Mirror built-in display** switch on every tab, the
  built-in one and each external display (`Settings.Secure.mirror_built_in_display`, global). The display manager
  switches extend and mirror while the cable stays in; mirrored output keeps the aspect ratio (letterbox) (#242).
  Extended displays stand **side by side**: each new display goes to the right of the rightmost one, aligned at the
  top, left to right in the order they are connected (Android puts the second one above the first). The pointer and
  dragged windows cross through the right edge (`DisplayTopology.addDisplay` in frameworks/base). An arrangement
  moved in Settings > Connected devices > External displays is saved for that set of monitors and wins the next
  time they are connected.
  Settings > Display > **Use only the external display** (`persist.sys.pc.display.external_only`) turns the built-in
  screen off: when `drm_hwcomposer` starts with a monitor connected it does not attach the built-in panel (it turns
  it off), so the monitor is the primary display, with its own size and touch screen. It applies at the next restart,
  with the monitor connected. With no monitor at that start, or when the last one is unplugged, the built-in panel is
  used, so the PC is never left without a screen (#283). The service waits up to 3 s at start for a monitor that
  shows up late (USB-C, docks) before it gives the primary slot to the panel. It sets `vendor.pc.display.primary_is_monitor`
  (1 when the primary display is a monitor, 0 when it is the PC's own panel): the display type is internal for the
  primary either way, so Settings lists the default display under External displays, and the window manager lets
  it rotate with the accelerometer, only when that property says it is a monitor (a Steam Deck's panel is not listed).
  **Overlay planes** (`ro.vendor.hwc.use_overlay_planes`, #351): off (`0`) in the build until they are tested on AMD
  DCN 2.1 (Renoir) and DCN 3.5 (ROG Flow Z13); 20261215-1116 shipped `panel` and the Z13 hung or reset. With `panel`
  the PC's own panel (eDP, LVDS, DSI) shows layers on the display's overlay planes while it is the only display, so a
  full-screen video or game, the wallpaper and the bars are scanned out as they are and the GPU draws again only the
  layers that change. Windows with shadows or rounded corners, and the layers between them, are still drawn by the
  GPU into one layer (SurfaceFlinger asks for that), and a layout the display refuses in its test commit falls back
  to the GPU in the same validate. A refused
  layout is not tested again for 16 frames, twice as long after each further refusal (up to 2048 frames), and four
  refused layouts in a row hold every overlay layout back the same way. A layout that needs a modeset is refused, never
  shown with one. On amdgpu at most 4 planes go to one screen (the display core's limit), the cursor plane included
  when the display core draws the pointer as an overlay, so the panel uses the primary plane and 2 overlay planes and
  keeps a slot for the pointer. The pointer goes on the cursor plane or is drawn by the GPU, never on an overlay
  plane. To test without a new build, as root: `setprop vendor.hwc.drm.use_overlay_planes panel` (it applies from
  the next frame; `setprop vendor.hwc.drm.use_overlay_planes ""` goes back to the build's value). With a second
  display every screen uses only the primary and cursor planes: amdgpu's overlay planes serve any screen from one
  pool of display pipes, and on AMD Renoir the taskbar of a second monitor on an overlay plane vanished whenever that
  screen stood still. When displays come or go, `drm_hwcomposer` asks every display to compose again, so the panel
  gives its planes back before a new monitor turns on. A commit with layers on planes that fails makes the GPU compose
  the whole next frame at once. A screen of another GPU than the renderer never uses overlay planes. `0` keeps the
  primary and cursor planes everywhere, `1` (drm_hwcomposer's default) uses overlay planes on every display.
  **Cursor plane** (`vendor.hwc.drm.cursor_plane`, #279): the pointer goes on the display's cursor plane, except on
  AMD GPUs whose display engine is DCE 8 under amdgpu (Kaveri, Kabini, Mullins, Bonaire, Hawaii): their cursor plane
  draws the pointer with artifacts, so the GPU draws the pointer with the other layers. `drm_hwcomposer` asks amdgpu
  for the GPU family at start (CI or KV are DCE 8, no other family is) and logs it under `logcat -s drmhwc` ("the
  cursor plane draws the pointer badly on this display engine"). To test, as root:
  `setprop vendor.hwc.drm.cursor_plane 0` never uses the cursor plane, `1` always does where the driver has one, and
  `auto` or `""` (the default) follows the DCE 8 rule. It applies from the next frame.
  **Legacy KMS** (#519): drivers without atomic modesetting, radeon (every AMD GPU before GCN, such as the Radeon HD
  5000 and 6000 series) and amdgpu with `amdgpu.dc=0`, are driven with `drmModeSetCrtc` and `drmModePageFlip`
  (`DrmLegacyCommitSink` in our `drm_hwcomposer`). Before, `drm_hwcomposer` dropped such a GPU and the system ran on
  the 1024x768 headless display with a black screen. Only the primary plane is used: the GPU draws the pointer and
  every layer into one frame, and a commit returns once its page flip is on the screen. radeon (R600 and newer) and
  amdgpu's DCE code scan out the RGBA frame as it is; another legacy driver gets it converted to XRGB8888 by the CPU.
  `logcat -s drmhwc` says "has no atomic modesetting" for such a GPU.
- **Wake-ups**: `rootdir/pc-wakeup.sh` stops touchpads, touch screens, IIO sensors and the sensor hub behind them
  (light and proximity sensors woke a PC from S3 by themselves), USB devices that are not keyboards and wired network
  cards from waking a sleeping PC; a closed laptop wakes only from the power button or lid.
  A firmware that lists S3 but sets the "low power S0" flag made the kernel sleep with `s2idle`, which drained a Lenovo
  ThinkBook 21DM (i5-1235U) by 4% an hour with the lid closed: `pc-wakeup.sh` selects `deep` (S3) in
  `/sys/power/mem_sleep` when the firmware offers it. `androidboot.pc.mem_sleep=s2idle` on the kernel command line keeps
  `s2idle` for a machine whose S3 does not resume ([#121](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/121)).
  `setprop persist.vendor.pc.mem_sleep s2idle` writes `s2idle` to `/sys/power/mem_sleep` at once and at every boot,
  also on a machine whose kernel picks `deep` by itself (#301); any mode the kernel lists works, and the property
  wins over `androidboot.pc.mem_sleep=`. While the PC sleeps with S3, runtime PM leaves PCI bridges, LPSS, SMBus and the PMC awake
  (`DeviceTuning`), and a USB controller that sleeps on battery keeps `power/wakeup` `enabled`. A closed lid keeps a docked laptop awake. With the lid closed and a monitor connected the monitor becomes the default display and the built-in panel turns off (new apps open on the monitor); `rootdir/device_state_configuration.xml` (installed in `/vendor/etc/devicestate/`) declares the DOCKED, LID_CLOSED and LID_OPEN device states for it, with `change_default_display_lid_closed` turned on in `vendor/pc/ui` (#279). A PC whose lid switch never reports stays in LID_OPEN. A wake alarm
  (the lock screen's lock after timeout, a sync) wakes the PC without turning the screen on: the power button's
  `KEY_WAKEUP` after a resume goes out only when something else than the clock woke it (`kernel/patches/0016-*`). The firmware's ACPI companion of a device (`device:44` in `dmesg | grep "woken by"`) counts only when that device may wake the PC (`0038-*`, #286); the log names the device behind it. The charger's and the battery's wakeup events never count (an HP ZBook Studio G5 notifies the charger on every resume), and a suspend aborted before the PC slept (`PM: Wakeup pending, aborting suspend`) sends no `KEY_WAKEUP` unless the power button was pressed (`0067-*`). A Realtek PCIe card reader no longer aborts a suspend with `PM: active wakeup source: mmc0` when it is woken during the suspend itself (`0068-*`, from linux-next, #426). A Switch Pro Controller or Joy-Con paired over Bluetooth no longer holds the suspend for about 13 s per LED (`nintendo ...: timeout waiting for input report`, then `Setting an LED's brightness failed (-110)`), a window in which any wake event aborted it: its reports come through uhid from the Bluetooth stack, which is frozen by then, so `0080-*` sets the controller apart from before the tasks freeze until they run again and its LEDs stay as they are (#479).
  When the lid, the power button or a sleep key sleeps the PC, it goes into deep doze at once, also on the charger
  (`config_pcDeepIdleOnUserSleep` in `vendor/pc/ui`, read by `DeviceIdleController` in our `frameworks/base`), so
  apps' wake alarms wait for the doze maintenance windows (the first after 1 hour, then 2, 4 and at most 6 hours
  apart) instead of resuming the PC from S3 a few seconds after it slept (#323). Only alarm clocks still wake it:
  the alarms allowed while idle, which Android gives to every alarm of the system's own services and of the
  allowlisted apps (DHCP timers, Wi-Fi config writes, Play services' heartbeat, the hourly Settings battery job),
  wait for the next window too, since they resumed the PC every few minutes (`AlarmManagerService`, #593). A sleep
  after the screen timeout keeps the normal doze, and
  turning the screen on leaves deep doze as usual (after unlocking when the lock screen shows).
  Android suspends only once every display is off. A private virtual display an app keeps in the background (the Tencent
  app store's 1x1 `install_display_yyb`) is never blank and never got a state, so it counted as on and the PC stayed
  awake with the lid closed, notification sounds included, until the app let it go: our `frameworks/base`
  `DisplayManagerService` leaves never-blank displays out of that count (#351).
  The Wacom touch screen of the Lenovo IdeaPad Flex 5 14ARE05 (056A:5218) is reset on resume, since it answered
  all ones after S3 and touch stayed dead until the next resume (`kernel/patches/0017-*`, #136).
  An I2C touchpad or touch screen that does not answer the power-on command on resume (its power was cut for
  the sleep and it is still starting, like the SYNA3602 0911:5288 touchpad of the Infinix INBOOK X3 Slim after
  S3) is reset the way it is at boot, retrying a second apart, instead of staying dead until the next boot
  (`i2c-SYNA3602:00` as `last_failed_dev` in `/sys/power/suspend_stats`; `kernel/patches/0092-*`, #524).
  ASUS laptops run the firmware's hotkey INIT again on every resume (`asus-wmi`, `kernel/patches/0095-*`): the
  Vivobook K6502HC keeps the "hotkey driver present" flag that INIT sets in EC RAM, the EC clears it in S3, and its Fn
  keys (volume, brightness, keyboard backlight) stopped after the first sleep until a reboot (#552).
  A touch screen contact that never gets its release (the same screen, #136) no longer kills touch until the
  screen is locked: InputDispatcher (our `frameworks/native`) ends the old touch when the next finger goes down,
  also when it goes down as a second pointer while only gesture monitors (swipe-up) hold the old contact.

### Tested devices

What people reported on real PCs up to 2026-12-27, with releases up to 20261226-1213. The newest report of
each device counts.

See the [device notes](#device-notes) for workarounds and the **Issues** column for reports.

- **Yes** means the feature works, **Partial** means it works in part and **No** means it fails.
- **Retest** means a fix still needs confirmation on that device. The fix may first appear in the next ISO.
- **n/a** means the device lacks the feature. A dot (`·`) means nobody has reported a result.

| Device | Boot | Display | Video | Wi-Fi | BT | Sound | Mic | Camera | Touch / pen | Keyboard / touchpad | Sensors | Suspend | Battery | Secure Boot | Issues |
|---|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|:-:|---|
| Acer Nitro (Radeon Renoir/Cezanne + NVIDIA GA104) | Yes | Yes | Retest | · | · | · | · | · | · | · | · | · | · | · | [#25](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/25) |
| Acer Aspire S5-391 | Yes | Yes | · | Yes | · | · | · | · | · | · | · | · | · | · | [#33](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/33) |
| Acer Chromebook Spin 11 R751T (Celeron N3350, HD 500) | Yes | Yes | Yes | · | Yes | Yes | Yes | · | · | Yes | · | · | Yes | · | [#59](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/59), [#85](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/85), [#86](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/86), [#90](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/90), [#91](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/91), [#304](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/304), [#311](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/311), [PcLogin#1](https://github.com/mateusseiboth/android_packages_apps_PcLogin/issues/1), [PcInstaller#1](https://github.com/mateusseiboth/android_packages_apps_PcInstaller/issues/1) |
| Acer Aspire Lite AL15-41 (Ryzen 5 5625U) | · | · | Yes | · | · | · | · | · | · | · | · | · | · | · | [#266](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/266) |
| Acer Veriton X4110G desktop (AMD A8 PRO-7600B, Radeon R7) | Yes | · | Retest | · | · | · | · | · | · | · | · | · | · | · | [#429](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/429) |
| Acer Aspire Vero AV16-71P (SoundWire speakers) | Yes | · | · | · | Yes | Yes | · | · | · | · | · | · | · | · | [#457](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/457) |
| Acer Aspire 3 A315-59 (Intel 12th gen) | Retest | · | · | · | · | · | · | · | · | · | · | · | · | · | [#498](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/498) |
| Acer Nitro V15-41 (Ryzen 7 7735HS, GeForce RTX 4050) | Yes | · | · | · | · | · | · | · | · | · | · | · | · | · | [#590](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/590) |
| Acer Chromebook Spin 311 R721T (AMD Stoney Ridge, DA7219 + MAX98357A) | Yes | · | · | · | · | Retest | Retest | · | · | · | · | · | · | · | [#604](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/604) |
| Apple MacBook Pro 7,1 (Core 2 Duo P8600) | No | · | · | · | · | · | · | · | · | · | · | · | · | · | · |
| Apple MacBook 5,3 (Core 2 Duo) | No | · | · | · | · | · | · | · | · | · | · | · | · | · | [#158](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/158) |
| Apple MacBook Air 7.2 (i7-5650U, Cirrus CS4208) | Yes | · | · | Yes | · | Yes | Yes | Yes | · | · | · | Yes | Retest | · | [#161](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/161), [#184](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/184), [#185](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/185), [#186](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/186), [#219](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/219), [#275](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/275), [#325](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/325), [#326](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/326), [#327](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/327), [#344](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/344), [#408](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/408), [#491](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/491) |
| Apple MacBook Pro 15" Late 2013 (Intel HD 4000 + NVIDIA, Broadcom BCM43602, `apple_gmux.igd=1`) | Yes | Yes | Yes | Yes | · | Yes | · | · | · | · | · | · | · | · | [#99](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/99), [#100](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/100), [#277](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/277), [#439](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/439) |
| Apple MacBook Pro Late 2013 (4 GB) | · | · | · | · | · | · | · | · | · | · | · | Partial | · | · | [#326](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/326) |
| Apple MacBook Pro 13" 2016 (A1708, Iris 540) | No | · | · | · | · | · | · | · | · | · | · | · | · | · | [#432](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/432) |
| Apple MacBook Pro 11,5 (15" mid 2015, i7-4870HQ, Radeon R9 M370X) | Yes | Yes | Yes | · | · | · | · | · | · | Partial | · | · | · | · | [#158](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/158), [#168](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/168), [#189](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/189) |
| Apple MacBook Pro 13" 2014 and 2015 | Yes | Yes | · | · | · | · | · | · | · | Yes | · | · | · | · | [#140](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/140), [#158](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/158), [#206](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/206), [#207](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/207) |
| ASUS Vivobook Go E1504FA (Ryzen 5 7520U, Radeon 610M, Intel AX210 Wi-Fi) | Yes | Yes | Yes | Yes | Yes | Yes | Yes | · | · | Yes | · | Yes | Yes | · | [#260](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/260), [#292](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/292), [#377](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/377) |
| Asus A412DA (Ryzen 5 3500U, Radeon Vega 8, Intel Wi-Fi) | Yes | Yes | · | Yes | Yes | Yes | · | Yes | · | Yes | · | Partial | Yes | · | [#307](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/307), [#334](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/334), [#339](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/339), [#355](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/355), [#412](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/412), [#420](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/420) |
| Asus X102B (AMD A4-1200, Radeon HD 8180) | No | · | · | · | · | · | · | · | · | · | · | · | · | · | [#32](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/32) |
| ASUS X550CC (i3-3217U, HD 4000 + GT 720M) | Yes | Partial | Yes | Yes | Yes | Partial | · | No | · | Yes | · | Yes | · | · | [#371](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/371), [#372](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/372), [#373](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/373), [#389](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/389), [#454](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/454), [#544](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/544), [#633](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/633) |
| ASUS X454Y (AMD A8-7410, Radeon R5) | Yes | Yes | Yes | Yes | Yes | Partial | Partial | Partial | · | Yes | Yes | Yes | · | · | [#279](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/279) |
| ASUS Transformer T100TA (Bay Trail, 32-bit UEFI) | Yes | · | · | Yes | Yes | Yes | Yes | No | · | Yes | · | · | · | · | [#288](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/288), [#350](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/350) |
| ASUS Transformer T100HAN (Cherry Trail Atom) | Retest | · | · | · | · | · | · | · | · | · | · | · | · | · | [#422](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/422) |
| ASUS ROG Flow Z13 2025 (Ryzen AI Max+ 395) | Yes | Partial | Partial | · | · | · | · | Yes | · | Partial | · | Yes | Yes | · | [#230](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/230), [#351](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/351), [#486](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/486), [#616](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/616), [#624](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/624) |
| ASUS Vivobook 16 X1607CA (Core Ultra 5 225H, Arrow Lake-H) | Yes | Yes | Retest | · | · | · | · | · | · | · | · | · | · | · | [#215](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/215) |
| ASUS E402NA (Celeron Apollo Lake, ELAN1200 touchpad) | Yes | · | · | · | · | · | · | · | · | Yes | · | Yes | · | · | [#301](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/301) |
| ASUS Vivobook Pro 15 K6502HC (i9-11900H, Iris Xe + GeForce RTX 3050) | Yes | · | · | · | · | Retest | · | · | · | No | · | Partial | · | · | [#552](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/552) |
| ASUS VivoMini VC65 desktop (i5-6400T, HD 530) | Yes | · | · | · | · | · | · | · | n/a | Retest | n/a | · | n/a | · | [#453](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/453) |
| ASUS FX505DT (Ryzen, Radeon Vega 8 + GeForce GTX 1650) | Yes | Yes | · | · | · | · | · | · | · | · | · | · | · | · | [#492](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/492) |
| ASUS ROG Ally X | Yes | · | · | · | · | · | · | · | · | · | · | · | · | · | [#644](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/644) |
| Axioo Hype 5 G12 (i5-1235U) | Retest | · | · | · | · | · | · | · | · | · | · | · | · | · | [#496](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/496) |
| Bmax Y11 Plus (Celeron N5100, Jasper Lake, ES8336) | Yes | Yes | Retest | · | Yes | Yes | · | · | · | · | · | · | · | · | [#458](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/458), [#531](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/531) |
| Chuwi UBook Pro (Celeron N4100) | Yes | Yes | · | · | Yes | · | · | · | Yes | Yes | Retest | Retest | Yes | · | [#38](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/38), [#40](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/40), [#42](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/42), [#43](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/43), [#49](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/49), [#119](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/119), [#127](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/127), [#143](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/143), [#152](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/152), [#405](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/405), [#406](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/406), [#421](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/421) |
| Chuwi MiniBook X (Intel N150) | Yes | Yes | · | Yes | Yes | Yes | Yes | Yes | Yes | Yes | Yes | · | · | · | [#142](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/142), [#150](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/150) |
| Chuwi Hi12 (Atom x5-Z8350) | Yes | Yes | Retest | Yes | Yes | Yes | · | · | Yes | · | Partial | Yes | Yes | · | [#328](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/328), [#614](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/614) |
| Dell Inspiron N5110 (i5-2430M, HD 3000 + GT 525M) | Partial | Yes | Partial | Yes | Yes | Yes | · | · | · | Partial | · | Yes | Yes | · | [#1](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/1) |
| Dell Latitude 7490 (i7-8650U, UHD 620) | Yes | Yes | Yes | · | · | Yes | · | · | · | · | · | Partial | · | · | [#3](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/3), [#4](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/4), [#5](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/5), [#286](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/286) |
| Dell Chromebook 11 3189 (Celeron, Elan touchpad, RT5650 audio) | Yes | · | · | · | · | Yes | Yes | No | · | Retest | · | · | · | · | [#394](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/394), [#395](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/395), [#396](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/396), [#397](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/397), [#431](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/431), [#433](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/433), [#547](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/547), [#548](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/548) |
| Dell Latitude 3380 (i5-7200U, UHD 620, Qualcomm QCA9377 Wi-Fi and Bluetooth) | Yes | Yes | Yes | Yes | Yes | Yes | Yes | Yes | n/a | Yes | n/a | Yes | Yes | Yes | [#146](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/146), [#502](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/502) |
| Dell Latitude E5250 (i7-5600U, HD 5500, Ethernet) | Yes | Yes | · | Yes | Yes | Yes | Yes | Yes | · | Yes | · | · | · | · | [#332](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/332), [#338](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/338), [#392](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/392) |
| Dell Latitude E6430 (i5 3rd gen, HD 4000, ALPS DualPoint touchpad, Broadcom BCM43228) | Yes | · | · | Yes | · | · | · | · | · | Yes | · | Partial | · | · | [#367](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/367), [#376](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/376), [#403](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/403), [#436](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/436), [#532](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/532), [#593](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/593) |
| Dell Vostro 3420 (i5-1235U, Iris Xe + MX550, Cirrus CS8409 audio) | Partial | Yes | Yes | Yes | Yes | Yes | Yes | Yes | · | Yes | · | Yes | Yes | Yes | [#27](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/27), [#53](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/53), [#72](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/72) |
| Dell Latitude 7420 (i5-1145G7, Iris Xe, ALC289, DW5829e Snapdragon X20 LTE) | Yes | Yes | · | Yes | · | Retest | Yes | Yes | · | · | · | · | · | · | [#94](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/94), [#97](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/97), [#118](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/118), [#141](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/141), [#161](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/161), [#172](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/172), [#313](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/313), [#331](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/331) |
| Dell Latitude 7440 (DW5829e Snapdragon X20 LTE) | Yes | · | · | · | · | · | · | · | · | · | · | · | · | · | [#94](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/94) |
| Dell XPS 15 9575 2-in-1 (i7-8705G, Radeon RX Vega M GL) | Yes | Yes | · | · | · | · | · | · | · | · | · | · | · | · | [#55](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/55), [#233](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/233) |
| Dell OptiPlex 3080 Micro desktop (i3-10100T, UHD 630, Intel AC 3165 Wi-Fi) | Yes | Yes | · | Yes | · | · | · | · | n/a | Yes | n/a | · | n/a | · | [#375](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/375) |
| Dell Inspiron 14 7440 2-in-1 | · | · | · | · | · | Yes | · | · | · | · | · | · | · | · | [#139](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/139) |
| Dell Latitude 7320 Detachable (Tiger Lake, Iris Xe, SoundWire RT711 + RT1316) | Yes | Yes | Yes | · | Yes | Yes | · | · | · | · | Yes | · | · | · | [#147](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/147), [#162](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/162), [#174](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/174), [#175](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/175), [#255](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/255), [#267](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/267) |
| Dell Chromebook 11 3180 (Kefka, Celeron N3060, 4 GB, RT5650) | Yes | · | · | · | Yes | Partial | Retest | · | · | · | · | · | · | · | [#395](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/395), [#541](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/541), [#543](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/543), [#634](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/634) |
| Dell Latitude 7410 Chromebook Enterprise (drallion360, Intel ISH sensors) | Yes | · | · | · | · | · | · | · | · | Yes | Yes | · | · | · | [#448](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/448) |
| Dell Latitude 5510 | Partial | · | · | · | · | · | · | · | · | · | · | · | · | · | [#46](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/46) |
| Dell Inspiron 15 3000 (Broadcom BCM43142 Wi-Fi and Bluetooth) | Yes | · | · | Yes | · | · | · | · | · | · | · | · | · | · | [#99](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/99) |
| Dell Precision 5550 (NVIDIA GPU) | Yes | Yes | · | · | · | · | · | · | · | · | · | · | · | · | [#116](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/116) |
| Dell Precision 5520 (Xeon E3-1505M v6, NVIDIA GPU) | Yes | · | · | · | · | · | · | · | · | · | · | · | · | · | [#181](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/181) |
| Dell OptiPlex 390 desktop (i5 2nd gen, GeForce GTS 450), legacy BIOS | Partial | Partial | Yes | · | · | · | · | n/a | n/a | Yes | n/a | · | n/a | · | [#229](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/229), [#237](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/237) |
| Dell Latitude 5175 (m5-6Y57, HD 515, Wacom touch and pen, IPU3 cameras) | Yes | Yes | · | Yes | Yes | Retest | · | Retest | Yes | Yes | Yes | · | Yes | · | [#509](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/509), [#510](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/510) |
| Dell Latitude 5290 2-in-1 (IPU3 OV5670 + OV8858) | Yes | · | · | · | · | · | Yes | Yes | · | · | · | · | · | · | [#517](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/517) |
| Dell Precision 3560 (i7-1165G7, Iris Xe + NVIDIA T500) | Yes | Yes | Retest | · | · | Retest | · | · | · | · | · | · | · | · | [#506](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/506), [#518](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/518), [#528](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/528) |
| Dell Chromebook 3110 (Cret, CS42L42 audio) | Yes | · | · | · | · | Yes | Retest | · | · | · | · | · | · | · | [#568](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/568) |
| Dell Latitude E6410 (i5-520M, NVIDIA NVS 3100M on nouveau) | Yes | Partial | · | · | · | Yes | · | · | · | · | · | · | · | · | [#588](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/588) |
| Dell OptiPlex 7010 desktop (i5-3470, Barrot USB Bluetooth dongle) | Yes | · | · | · | Yes | · | · | · | n/a | · | n/a | · | n/a | · | [#459](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/459) |
| Exo Winart WP13 2-in-1 (Celeron N4020) | Yes | · | · | Partial | No | No | No | · | No | Partial | Yes | Partial | · | · | [#291](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/291) |
| Fujitsu Arrows Tap Q739 (i5-8365U, UHD 620, Intel AC9560) | Yes | Yes | Yes | Partial | Yes | · | · | · | Yes | · | Yes | · | · | · | [#78](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/78) |
| Fujitsu Lifebook U9311X (360-degree convertible) | Yes | · | · | · | · | · | · | · | · | · | No | · | · | · | [#414](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/414) |
| HP 250 G4 (Broadcom BCM43142 Wi-Fi and Bluetooth) | Yes | · | · | Yes | Yes | · | · | · | · | · | · | · | · | · | [#516](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/516) |
| HP 255 15.6 G10 (Ryzen 5 7520U, Radeon 610M) | Retest | Yes | · | No | Retest | · | · | · | · | · | · | · | · | · | [#12](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/12) |
| HP 255 G7 (AMD A4-9125, Radeon R3 Stoney Ridge, Realtek RTL8821CE Wi-Fi and Bluetooth) | Yes | Yes | · | Partial | Yes | No | No | Yes | · | Yes | · | · | · | Yes | [#234](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/234) |
| HP 14s (14s-cf3062tu) | Yes | Yes | · | · | · | · | Retest | Retest | · | Partial | · | · | · | · | [PcDiagnostics#1](https://github.com/mateusseiboth/android_packages_apps_PcDiagnostics/issues/1) |
| HP 245 G8 (Ryzen 3 3300U) | Yes | Yes | · | · | · | · | · | · | · | Partial | · | · | Yes | · | [#410](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/410) |
| HP Chromebook x360 11 G2 EE (Celeron N4000, UHD 600) | Yes | Yes | Yes | Yes | Yes | Yes | No | Yes | Yes | Partial | No | Yes | Yes | · | [#84](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/84) |
| HP Pavilion x360 14-dh0 (i3-8125U, UHD 620) | Yes | Retest | · | · | · | · | · | · | · | Yes | Yes | · | · | · | [#80](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/80), [#210](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/210), [#232](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/232), [#261](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/261), [#273](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/273), [#341](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/341), [#438](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/438), [#469](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/469), [#507](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/507) |
| HP Pavilion 15-eg1xxx (i5-1155G7, Iris Xe) | Yes | · | · | · | · | · | · | · | Yes | · | · | · | · | · | [#383](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/383), [#400](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/400), [#401](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/401), [#402](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/402), [#416](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/416), [#417](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/417) |
| HP ProBook 11 G2 (i3-6100U) | Yes | · | · | · | · | · | · | · | · | · | · | · | · | · | [#419](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/419) |
| HP EliteDesk 800 G2 TWR desktop (i5-6500, HD 530, Ethernet) | Yes | Yes | · | · | · | Yes | · | · | n/a | · | n/a | · | n/a | · | [#220](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/220), [#221](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/221), [#231](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/231) |
| HP ProBook 6560b (Sandy Bridge, HD 3000, Ethernet) | Yes | Yes | · | Yes | Yes | Yes | · | Yes | n/a | Yes | · | · | · | · | [#356](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/356) |
| HP ENVY x360 m6 Convertible (i7-7500U, HD 620) | Yes | Yes | · | Yes | · | Yes | · | · | · | Yes | · | Yes | · | · | [#289](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/289), [#323](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/323) |
| HP ProDesk 400 G9 desktop | Yes | Yes | · | · | · | · | · | · | n/a | · | n/a | Partial | n/a | · | [#235](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/235) |
| HP EliteBook x360 1030 G3 (UHD 620) | Yes | Yes | Yes | · | · | · | · | · | · | · | · | · | · | · | [#281](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/281) |
| HP ProBook 650 G1 | Yes | Yes | · | · | · | · | · | · | · | · | · | · | · | · | [#315](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/315) |
| HP Pavilion x360 14-dy0xxx | Yes | Yes | · | · | · | · | · | · | · | · | · | · | · | · | [#465](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/465) |
| HP Z2 Mini (i9-14900K, NVIDIA RTX 2000 Ada) | Yes | Yes | · | · | · | Yes | · | · | n/a | · | n/a | Partial | n/a | · | [#560](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/560) |
| HP ZBook 15 (i7-4700MQ, HD 4600 + Quadro K610M) | Retest | · | · | · | · | · | · | · | · | · | · | · | · | · | [#638](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/638) |
| HP EliteBook 830 G6 | Yes | · | · | · | · | · | · | · | · | · | · | · | · | · | [#619](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/619) |
| HP 15-fc0xxx (Ryzen 5 7520U, Radeon 610M) | Partial | · | Partial | · | · | · | · | · | · | · | · | · | · | · | [#620](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/620) |
| HP Laptop 14-dq | Yes | · | · | · | · | · | · | · | · | · | · | · | · | · | [#635](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/635) |
| HP EliteDesk 705 G5 SFF (Ryzen 5 PRO 3400G, Radeon Vega 11) | Yes | Yes | · | · | · | · | · | · | n/a | · | n/a | · | n/a | · | [#467](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/467) |
| Huawei MateBook 2016 HZ-W19 (m5-6Y54, HD 515, ALC298, Broadcom BCM4356) | Yes | Yes | Yes | Yes | Yes | Yes | Yes | Yes | · | Yes | Yes | Yes | Yes | · | [#322](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/322), [#409](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/409), [#483](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/483), [#525](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/525) |
| Huawei MateBook E 2023 (DRR-WXX, i7-1260U, OLED) | Partial | No | · | · | · | · | · | · | · | · | · | · | · | · | [#379](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/379) |
| Huawei MateBook 14 KLVL-WXX9 (Ryzen 7 4800H, Radeon Vega 7) | Yes | · | · | · | · | Yes | Yes | · | · | · | · | · | · | · | [#632](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/632), [#640](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/640) |
| Infinix INBOOK X3 Slim (i3-1215U, Synaptics SYNA3602 touchpad) | Yes | Yes | Retest | · | · | · | · | · | · | Retest | · | Yes | · | · | [#480](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/480), [#524](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/524), [#536](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/536) |
| Laptops with an Intel Celeron N4020 and an Intel N95 | Yes | Yes | · | · | · | · | · | · | · | · | · | · | · | · | [#95](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/95) |
| Intel N200 laptop (Alder Lake-N) | Yes | Yes | · | Yes | · | · | · | · | n/a | Retest | · | · | · | · | [#453](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/453) |
| Lenovo IdeaPad 3 (Ryzen 7 5700U) | Partial | Yes | Retest | Yes | Yes | · | · | No | · | · | · | · | · | · | [#251](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/251) |
| Lenovo E73z (4th gen Core i5) | No | Yes | · | Yes | Yes | · | · | No | · | · | · | · | · | · | [#9](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/9) |
| Lenovo ThinkPad E15 Gen 4 (Intel) | Yes | Yes | · | No | · | · | · | · | · | · | · | · | · | · | [#2](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/2) |
| Lenovo ThinkPad X220 (i5-2410M, HD 3000, Intel AX200 Wi-Fi and Bluetooth), legacy BIOS only | Yes | Yes | · | Yes | Yes | Yes | · | · | n/a | Yes | · | · | · | n/a | [#299](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/299), [#470](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/470) |
| Lenovo ThinkPad L13 Yoga Gen 1 (i3-10310U, UHD 620) | Yes | Yes | Yes | Yes | Yes | Yes | Yes | Yes | Yes | Yes | Yes | Partial | Yes | · | [#153](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/153) |
| Lenovo IdeaPad 5 14ALC05 (Ryzen, ALC257 + ACP DMIC) | Yes | · | · | · | · | Yes | Yes | · | · | Yes | · | · | · | · | [#303](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/303), [#512](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/512) |
| Lenovo IdeaPad Pro 5 14ACN6 (Ryzen 7 5800U) | Yes | · | · | Yes | · | · | · | · | · | · | · | · | · | · | [#268](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/268) |
| Lenovo IdeaPad Flex 5 14ARE05 (Ryzen 5 4500U, Wacom touch) | Yes | · | · | · | · | Retest | · | · | Retest | · | · | Yes | · | · | [#119](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/119), [#136](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/136) |
| Lenovo IdeaPad Flex 5 (i5 11th gen, Intel graphics + NVIDIA GPU) | Yes | Yes | Yes | · | Yes | · | Yes | · | Yes | Partial | · | Partial | · | · | [#357](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/357), [#648](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/648) |
| Lenovo 81DC (i3-7100U, HD 620 + Radeon 530) | Yes | Yes | · | · | · | · | · | · | · | · | · | · | · | · | [#187](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/187), [#192](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/192) |
| Lenovo Chromebook 500e Gen 3 (Boten) | Yes | · | Yes | · | · | Yes | Yes | · | · | · | · | · | · | · | [#197](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/197), [#259](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/259), [#271](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/271) |
| Lenovo ThinkPad (i7-5500U, Radeon R7 M260) | Yes | Yes | · | · | · | · | · | · | · | · | · | Yes | · | · | [#366](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/366) |
| Lenovo Legion Go 2 (Ryzen Z2 Extreme, Radeon 890M) | Yes | Yes | Partial | Yes | · | Yes | · | · | Yes | Retest | · | · | · | · | [#236](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/236), [#265](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/265), [#337](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/337), [#471](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/471), [#550](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/550), [#643](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/643) |
| Lenovo Legion R7000PA 2021 (Ryzen 7 5800H, Radeon RX 6600M) | Yes | Yes | Yes | Yes | Yes | Yes | Yes | Yes | · | Yes | · | · | · | · | [#398](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/398) |
| Lenovo ThinkPad T470s (i5 6th gen, 8 GB) | Yes | Yes | Yes | · | Yes | Yes | · | · | · | Partial | · | Yes | · | · | [#478](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/478), [#489](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/489), [#500](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/500), [#515](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/515) |
| Lenovo ThinkPad X380 Yoga (20LJS33500, i5-8350U, UHD 620, Wacom pen) | Yes | Yes | Yes | Yes | Yes | Yes | Yes | Yes | Yes | Yes | Retest | Retest | Yes | · | [#479](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/479), [#526](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/526) |
| Lenovo ThinkPad T540p (Core i5) | Yes | Yes | · | · | · | · | · | · | · | · | · | · | · | · | [#495](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/495) |
| Lenovo IdeaPad V15 (i5-1235U) | Yes | · | Partial | · | Yes | · | · | · | · | · | · | · | · | · | [#464](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/464), [#472](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/472), [#473](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/473), [#474](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/474), [#475](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/475) |
| Lenovo E41-25 (81FS, AMD PRO A4-4350B, Radeon R4) | Partial | Yes | · | · | · | · | · | · | · | · | · | · | · | · | [#435](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/435), [#523](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/523), [#618](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/618) |
| Lenovo IdeaPad Flex 5i Chromebook Gen 6 (Lillipup, 13ITL6, eMMC) | No | · | · | · | · | · | · | · | · | · | · | · | · | · | [#482](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/482), [#610](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/610) |
| Lenovo Legion Go (Ryzen Z1 Extreme) | Yes | Yes | · | · | · | · | · | · | · | · | Yes | · | · | · | [#477](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/477) |
| Lenovo 83DV (i5-13450HX) | Retest | · | · | · | · | · | · | · | · | · | · | · | · | · | [#497](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/497) |
| Lenovo IdeaPad 3 (board LNVNB161216) | Yes | · | · | · | · | · | · | · | · | · | · | · | · | · | [#201](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/201) |
| Lenovo V570c | Partial | · | · | · | · | · | · | · | · | · | · | · | Retest | · | [#284](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/284) |
| Lenovo ThinkBook 21DM (i5-1235U, Samsung PM9B1 second SSD) | Yes | · | · | · | · | · | · | · | · | · | · | Yes | · | · | [#121](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/121), [#351](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/351) |
| Lenovo IdeaPad MIIX 510-12ISK (i3-6100U, HD 520, IPU3 cameras) | Yes | Yes | Yes | · | Yes | · | · | No | Partial | · | Partial | Yes | · | · | [#553](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/553), [#566](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/566), [#600](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/600), [#646](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/646), [#651](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/651) |
| Lenovo Legion 5 17ACH6H (Ryzen, Radeon + GeForce RTX 3060) | Yes | Yes | Partial | · | · | · | · | · | · | · | · | · | · | · | [#542](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/542), [#565](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/565), [#567](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/567), [#596](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/596) |
| Lenovo Chromebook 500e Gen 2 (Phaser360, Celeron N4120) | Yes | · | · | · | Yes | Yes | Yes | · | · | · | · | · | · | · | [#513](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/513), [#514](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/514), [#555](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/555) |
| Lenovo LOQ (i5-13420H, GeForce RTX 3050) | Retest | · | · | · | · | · | · | · | · | · | · | · | · | · | [#494](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/494) |
| Lenovo ThinkPad X12 Detachable (i5-1130G7) | Yes | · | · | · | · | · | · | · | · | · | · | · | · | · | [#494](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/494) |
| Lenovo IdeaPad Slim 5 14AGP11 (Ryzen AI 7 445, Conexant SN6140) | Yes | · | · | · | · | · | Retest | · | · | · | · | · | · | · | [#650](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/650) |
| Lenovo G480 | Partial | · | · | · | · | · | · | · | · | · | · | · | · | · | [#574](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/574) |
| Microsoft Surface Pro 5 | Yes | Yes | · | Yes | · | Yes | · | Retest | Yes | Yes | · | · | Yes | · | [#10](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/10), [#61](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/61), [#576](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/576) |
| Microsoft Surface Pro 7 (i7-1065G7, 16 GB) | Yes | Yes | Yes | Yes | Yes | Yes | Yes | No | Yes | Yes | Yes | Yes | Yes | · | [#18](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/18), [#28](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/28), [#29](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/29), [#30](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/30), [#31](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/31), [#36](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/36), [#166](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/166), [#173](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/173), [#190](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/190), [#199](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/199) |
| Microsoft Surface Pro 9 (i7-1265U, Iris Xe, 16 GB) | Yes | Yes | Yes | Yes | Yes | Yes | Yes | Partial | Yes | Yes | Yes | Yes | Yes | Yes | [#19](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/19), [#124](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/124), [#128](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/128), [#129](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/129), [#130](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/130), [#196](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/196), [#198](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/198), [#222](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/222), [#223](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/223), [#228](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/228), [#241](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/241), [#242](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/242), [#243](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/243), [#245](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/245), [#250](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/250) |
| Microsoft Surface Pro 7+ (i5-1135G7) | Yes | · | · | · | Yes | · | · | · | · | Yes | · | · | · | · | [#354](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/354), [#493](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/493), [#494](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/494) |
| Microsoft Surface Pro 6 | Yes | · | · | · | · | Partial | No | Partial | Partial | · | · | Retest | Retest | · | [#391](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/391), [#466](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/466) |
| Microsoft Surface Go 2 (m3-8100Y, BOE 1920x1280 panel) | Yes | Yes | Yes | Retest | Yes | Retest | · | Retest | Yes | Yes | Yes | No | · | · | [#2](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/2), [#18](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/18), [#23](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/23), [#24](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/24), [#54](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/54), [#57](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/57), [#60](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/60), [#62](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/62), [#63](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/63), [#75](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/75), [#93](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/93), [#113](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/113), [#238](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/238), [#270](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/270) |
| Microsoft Surface Go 4 (Intel N200) | Yes | Yes | Partial | Yes | · | · | Retest | Partial | Partial | Yes | Retest | · | · | Yes | [#16](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/16), [#17](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/17), [#18](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/18), [#19](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/19), [#20](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/20), [#21](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/21), [#445](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/445), [#446](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/446), [#558](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/558) |
| Microsoft Surface Laptop Go 2 | Yes | Yes | Yes | Yes | Yes | Yes | · | Yes | Yes | Yes | · | Yes | Yes | · | [#44](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/44), [#48](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/48) |
| Microsoft Surface Go 1 LTE (Pentium Gold 4415Y) | Yes | · | · | · | Retest | · | · | Partial | · | · | Yes | Partial | Partial | · | [#426](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/426), [#460](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/460), [#623](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/623) |
| Microsoft Surface Go (1st gen, Pentium Gold 4415Y) | Yes | Yes | Partial | · | Retest | · | · | · | · | · | · | · | · | · | [#74](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/74), [#125](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/125), [#556](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/556) |
| Microsoft Surface Go 3 | Yes | · | · | · | · | · | · | Yes | · | · | · | · | · | · | [#445](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/445), [#558](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/558) |
| Microsoft Surface Pro 3 (Core i3 or i5-4300U, HD 4400, Marvell 88W8897) | Yes | · | Yes | Yes | · | · | · | · | · | · | · | Yes | · | · | [#119](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/119), [#537](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/537), [#538](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/538), [#539](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/539), [#559](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/559), [#570](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/570) |
| Microsoft Surface Laptop 7 for Business (Intel Lunar Lake, SoundWire RT721, IPU7) | Yes | Retest | Yes | Yes | Yes | Retest | Retest | Retest | Yes | Retest | · | · | Yes | · | [#562](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/562), [#576](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/576), [#628](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/628), [#629](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/629) |
| Microsoft Surface Laptop (1st gen) | Yes | · | · | · | · | · | · | · | · | Yes | · | · | · | · | [#534](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/534), [#641](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/641) |
| Mobile Demand rugged laptop, Flex10A (Atom, 4 GB, 10.1" 1280x800, detachable dock) | Yes | · | · | Yes | Yes | Yes | Yes | · | Retest | Partial | · | · | · | · | [#294](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/294) |
| Mobile Demand Flex10 tablet, first edition (Bay Trail, 32-bit UEFI, BCM43241) | Yes | · | · | Yes | · | · | · | · | · | · | · | · | · | · | [#407](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/407) |
| MSI GF75 Thin 10SC (i5-10300H, UHD 630 + GeForce GTX 1650) | Yes | Yes | Yes | · | · | · | · | · | · | · | · | · | · | · | [#76](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/76), [#77](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/77) |
| MSI Modern 15 F13MG (i3-1315U, USB webcam) | Yes | Yes | Partial | · | · | · | · | Retest | · | · | · | · | · | · | [#472](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/472), [#476](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/476), [#505](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/505), [#520](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/520) |
| Samsung Galaxy Book 12 SM-W720 (i5-7200U, HD 620, OLED) | Yes | Partial | · | Yes | Retest | Retest | · | No | Yes | · | · | · | Retest | · | [#154](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/154) |
| Samsung Chromebook 3 (CELES, Celeron N3060, 4 GB) | Yes | Yes | · | · | Yes | Partial | · | · | · | · | · | Yes | · | · | [#425](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/425), [#563](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/563), [#564](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/564) |
| Samsung Galaxy Book4 NP750XGJ (i5-1335U, Iris Xe) | Retest | Yes | · | · | · | · | · | · | · | · | · | · | · | · | [#353](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/353), [#378](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/378), [#399](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/399), [#411](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/411), [#494](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/494) |
| Samsung ATIV Book 8 NP870Z5E (i7-3635QM, HD 4000 + Radeon HD 8870M) | Partial | Retest | · | · | · | · | · | · | · | · | · | · | · | · | [#209](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/209) |
| Tecno MEGABOOK K16 (Ryzen 5 5625U, Realtek RTL8822CE) | Yes | · | · | · | · | Retest | · | · | · | · | · | No | · | · | [#585](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/585), [#603](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/603) |
| Toshiba Portégé Z20t-C (detachable dock, two batteries) | Yes | · | · | · | · | · | · | · | · | Yes | · | · | Retest | · | [#557](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/557), [#581](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/581), [#582](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/582) |
| Valve Steam Deck (Jupiter) | Yes | Partial | · | · | Retest | Yes | Yes | · | Yes | · | Retest | · | · | · | [#283](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/283), [#300](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/300), [#434](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/434), [#580](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/580) |
| Xiaomi Mi Pad 2 (Atom x5-Z8500, Broadcom BCM4356) | Yes | Yes | · | Yes | Retest | No | · | · | · | · | · | · | · | · | [#73](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/73), [#579](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/579) |
| Desktop, i7-7700K + Radeon RX 5500 XT | Yes | Yes | · | · | · | · | · | · | n/a | · | n/a | · | n/a | · | [#11](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/11), [#282](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/282) |
| Desktop, Gigabyte A520M K V2 (Ryzen 5 5600G, Radeon Vega, ALC897, RTL8111), two monitors | Yes | Yes | Yes | n/a | n/a | Yes | Yes | n/a | n/a | Yes | n/a | Partial | n/a | · | · |
| Desktop, Gigabyte B550M AORUS ELITE (Ryzen 7 5800X, Radeon RX 7600, ALC897, RTL8111) | Yes | Yes | Yes | n/a | n/a | Yes | Yes | n/a | n/a | Yes | n/a | Yes | n/a | Yes | · |
| Desktop, i5-4440 + GeForce GTX 660 (nouveau) | Yes | Partial | · | · | · | · | · | · | · | · | · | · | · | · | [#340](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/340) |
| Desktop, ASRock A620M-HDV/M.2 (Ryzen, GeForce RTX 4060) | Yes | Partial | · | · | · | · | · | · | n/a | · | n/a | · | n/a | · | [#424](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/424) |
| Desktop, i5-10400 (UHD 630) + GeForce RTX 3050, Intel AC 7265 Wi-Fi | Yes | Yes | · | Yes | · | · | · | n/a | n/a | Yes | n/a | · | n/a | · | [#290](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/290), [#561](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/561) |
| Desktop, Gigabyte B460M DS3H (i5-10400, UHD 630 + GeForce RTX 3060) | Partial | Partial | · | · | · | Partial | · | n/a | n/a | · | n/a | · | n/a | · | [#437](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/437) |
| Desktop, i5-14600KF + GeForce RTX 4060 Ti | Yes | Retest | · | n/a | n/a | · | · | · | n/a | · | n/a | · | n/a | · | [#492](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/492), [#533](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/533) |
| Desktop, Ryzen 5 3500X + GeForce RTX 2060 | Yes | Yes | · | · | · | · | · | · | n/a | · | n/a | · | n/a | · | [#627](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/627) |
| Desktop, MSI H81M-P33 (Celeron G1840) | Yes | Yes | · | · | · | · | · | · | n/a | Retest | n/a | · | n/a | · | [#452](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/452) |
| Desktop, AMD A10-7800B (Radeon R7) | Yes | Yes | · | · | · | · | · | · | n/a | · | n/a | · | n/a | · | [#444](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/444) |
| Desktop, Radeon RX 570 | Partial | Retest | · | · | · | · | · | · | n/a | · | n/a | · | n/a | · | [#504](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/504) |
| Desktop, ASUS P8H61-M LX3 (i5-3450, Radeon HD 5670 or GeForce GT 640), legacy BIOS | Yes | Partial | · | · | · | · | · | · | n/a | · | n/a | · | n/a | n/a | [#519](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/519) |
| VMware Workstation 16, 17 and 26H1 (3D acceleration on) | Yes | Yes | · | · | · | Partial | · | · | · | Partial | · | · | · | · | [#7](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/7), [#22](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/22), [#50](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/50), [#51](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/51), [#70](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/70), [#212](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/212), [#442](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/442), [#443](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/443), [#607](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/607) |
| Oracle VirtualBox 7.2 (VMSVGA, 3D acceleration on) | Yes | Yes | · | · | · | · | · | · | · | · | · | · | · | · | [#34](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/34), [#211](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/211) |
| QEMU/KVM (`virtio-vga-gl`, OVMF) | Yes | Yes | Partial | · | · | · | · | · | Retest | · | · | · | · | Yes | [#159](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/159), [#169](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/169) |
| Proxmox VM (Standard VGA or VirtIO-GPU) | Yes | Yes | · | · | · | · | · | · | · | · | · | · | · | · | [#358](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/358) |
| TrueNAS VM | Yes | · | · | n/a | n/a | · | · | n/a | n/a | · | n/a | · | n/a | · | [#358](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/358) |
| Microsoft Hyper-V (Generation 1 and 2) | Yes | Yes | · | · | · | · | · | · | · | Retest | · | · | · | · | [#202](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/202), [#594](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/594) |

#### Device notes

- **KernelSU on Intel 11th gen and newer**: on 20261221-1630 the kernel panicked a few seconds into boot (CET/IBT).
  20261222-0749 turned KernelSU off by default and 20261222-0922 ships the fixed module. The Samsung Galaxy Book4,
  Axioo Hype 5 G12, Lenovo 83DV, Acer Aspire 3 A315-59 and Lenovo LOQ have not confirmed it yet. The ThinkPad X12
  Detachable, Surface Pro 7+, MSI Modern 15 F13MG and Dell Precision 3560 boot with it ([#494](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/494)).
- **YouTube AV1 on Intel** ([#472](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/472)), open: with hardware decoding the picture breaks into blocks for a moment on
  several Intel PCs (Lenovo IdeaPad V15, MSI Modern 15 F13MG, Infinix INBOOK X3 Slim, Dell Precision 3560, Surface
  Go 4), also after the decoder fixes of 20261223-0927. To decode in software, run
  `su -c 'setprop persist.vendor.pc.hwvideo 0'` and restart.
- **Clicks inside app windows** (Intel N200 laptop, ASUS VivoMini VC65, desktop with the MSI H81M-P33): on
  20261219-0922 clicks only worked on the taskbar when the PC started without a lock screen. Fixed in
  20261220-0805, not confirmed ([#452](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/452), [#453](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/453)).
- **Acer Veriton X4110G**: every game went black and closed (ANGLE over Vulkan on Kaveri). The fix is in
  20261219-0922, not confirmed ([#429](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/429)).
- **Acer Aspire Vero AV16-71P**: the speakers were silent once and worked after a restart. Wired and Bluetooth audio
  work ([#457](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/457)).
- **Acer Nitro**: video restarted the screen on 20261128-1319, fixed in 20261128-1800. The Radeon draws.
- **Acer Nitro V15-41**: dual boot with Windows. It starts after deleting the old LineageOS entry with
  `bcdedit /delete {id}`, turning on the F12 boot menu, setting a supervisor password and adding
  `EFI\LineageOS\grubx64.efi` under "Select an UEFI file as trusted for executing" in the firmware setup ([#590](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/590)).
- **Acer Aspire S5-391**: Wi-Fi stayed off before 20261130-0804, which fixed it. USB tethering works.
- **Acer Chromebook Spin 11 R751T**: hardware video, the built-in microphone (its gain started at 0) and Elan
  tap-to-click are confirmed on 20261203. On battery the CPU no longer drops to 398 MHz (confirmed on 20261219-0922).
  The internal eMMC is no longer taken as an SD card ([#85](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/85), [#304](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/304), [#311](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/311)).
- **Acer Chromebook Spin 311 R721T**: only HDMI audio played because the I2S driver did not load. The next update
  loads it and routes speakers, jack and microphones, not confirmed ([#604](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/604)).
- **Apple MacBook Pro 7,1 and MacBook 5,3**: the Core 2 Duo has no SSE4.2, so `init` stops at its first such
  instruction (see Hardware support, Processor). Not supported ([#158](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/158)).
- **Apple MacBook Air 7.2**: speakers and microphone work since the CS4208 fix (20261209-1019). The FaceTime HD
  camera works after the firmware download ([#185](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/185)). Sleep works on 20261217-1600 ([#326](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/326)). A worn battery stopped
  at 71%; from 20261218-1727 the level counts against its current size, not confirmed ([#408](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/408)).
- **Apple MacBook Pro 15" Late 2013** (HD 4000 + NVIDIA): boots from the installed disk with `apple_gmux.igd=1`,
  built in since 20261212-1256. Sound, restart and shutdown work on the Intel GPU ([#277](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/277)). The BCM43602 Wi-Fi works
  ([#100](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/100)). Protected video in Chrome works since 20261224-0800 ([#439](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/439)).
  A second MacBook Pro Late 2013 (4 GB) sleeps with **Sleep trace** on and hangs on a black screen with it off ([#326](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/326)).
- **Apple MacBook Pro 13" 2016**: black screen before the kernel prints anything. Closed without answers to the
  tests ([#432](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/432)).
- **Apple MacBook Pro 11,5**: the Radeon drives the panel by default (the Intel GPU switch is an experimental ISO
  entry). The keyboard backlight level was stuck at 50% and Terminal does not scroll with the touchpad ([#189](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/189)).
- **Apple MacBook Pro 13" 2014 and 2015**: a stick written with balenaEtcher stopped on a black screen. Rewritten
  with Rufus and reinstalled, both work. An update needs about 6 GB free on the partition ([#206](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/206)).
- **ASUS X550CC**: no longer needs `nouveau.modeset=0` ([#454](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/454)). The HD 4000 draws and the GT 720M is not used. The
  pointer stutters while Chrome keeps the HD 4000 busy. The speakers crackle at high volume and the left one is
  louder ([#372](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/372)). The webcam keeps disconnecting, also on Windows and Linux, so it looks like the hardware ([#633](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/633)).
- **ASUS X454Y**: the speakers play nothing but the headphone jack does. The microphone and the webcam pass
  Diagnostics but not the Camera app or Chromium ([#279](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/279)).
- **ASUS Transformer T100TA**: start the ISO through Ventoy in GRUB2 mode and copy a 32-bit GRUB to
  `EFI/BOOT/BOOTIA32.EFI` after installing. The camera is wired to the image processor inside the Bay Trail
  graphics, which the driver cannot reach. A USB webcam works ([#288](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/288), [#350](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/350)).
- **ASUS Transformer T100HAN**: froze at random from the deep CPU sleep states and runs stable with
  `intel_idle.max_cstate=1`. Since 20261219-0922 they are off by default on this model, not confirmed ([#422](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/422)).
- **ASUS ROG Flow Z13 2025**: sleep reaches S0i3 and the battery lasts well. A second monitor works. The touchpad
  gestures are inconsistent, and gesture settings come in the next update. YouTube in Chrome goes blurry when the
  quality changes. One owner found the system slow after the 20261222 updates, logs asked ([#486](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/486), [#624](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/624)).
- **ASUS Vivobook 16 X1607CA**: hardware video showed a green picture. The fix is in 20261208-1001, not confirmed.
  `setprop persist.vendor.pc.hwvideo 0` decodes in software ([#215](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/215)).
- **ASUS Vivobook Pro 15 K6502HC**: the speakers are often silent after boot or wake, fix for the next update.
  The Fn keys stop after every wake, still open ([#552](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/552)).
- **Asus X102B**: amdgpu works, but only about 1.5 GB of RAM is left (512 MB is reserved for the GPU), too little for
  Android 17 ([#32](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/32)).
- **Asus A412DA**: boots with UEFI. Wi-Fi on 5 GHz, Bluetooth with aptX, the keyboard backlight, USB-C, HDMI, the
  headphone jack, the camera, the function keys and the charge limit work. The fingerprint reader does not. Sleep from
  the screen timeout sometimes needs a forced restart.
- **Bmax Y11 Plus**: speakers and headphone jack work since 20261222-1705. A TV app stopped playing with the
  hardware decoder, fix for the next update ([#531](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/531)).
- **Chuwi UBook Pro**: **Show on-screen keyboard** (Settings > System > Keyboard) makes the keyboard show, and the
  volume keys work in tablet mode ([#152](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/152)). The touch screen and its pen work ([#421](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/421)). The accelerometer X and Y are
  swapped: a mount matrix property must be set once by hand ([#43](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/43)). The screen turned on after every alarm wake,
  fix not confirmed ([#127](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/127)). The boot menu needs a keyboard. Settings can restart into another boot entry.
- **Chuwi MiniBook X**: the touchpad (a firmware key turns it off and on), the volume and brightness keys, the camera
  rotation and the arrow keys work. Folding it switches to tablet mode ([#142](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/142), [#150](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/150)).
- **Chuwi Hi12**: VP9 played in software. Hardware video through i965 is in since 20261224-0800, not confirmed.
  Auto-rotate works only after setting the accelerometer mount matrix by hand ([#614](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/614)).
- **Dell Inspiron N5110**: needs `nouveau.modeset=0` (the NVIDIA entry adds it). Wi-Fi, Bluetooth, sleep, speakers
  and USB tethering work. Video plays in software only and the CPU runs hot. The ALPS touchpad is shaky. Chromium
  needs Vulkan and closes on the HD 3000, Firefox works ([#1](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/1)).
- **Dell Latitude 7490**: sleeps with the SD card reader disabled in the firmware setup. With it on, the reader
  wakes the PC. The screen turning on after an alarm wake is fixed in 20261211-1911, not confirmed ([#286](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/286)).
- **Dell Latitude E5250**: Wi-Fi (Intel 7265) was slow, and on 20261215-1639 it works ([#338](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/338), [#392](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/392)).
- **Dell Chromebook 11 3189**: speakers and the jack work on 20261221-0838, and the headset microphone since
  20261224-2034. The camera app closes right after opening, and screen recording shows a glitched band ([#548](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/548)). Elan
  tap tuning is in 20261218-0710, not confirmed ([#396](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/396)).
- **Dell Chromebook 11 3180** (Kefka, RT5650): only the left speaker plays. With a cable already in the jack at boot
  there is no sound until it is plugged again ([#634](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/634)). The internal microphone moved to DMIC2, not confirmed ([#541](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/541)).
  Copying to the eMMC and the SD card fails in Files, a USB stick works ([#543](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/543)).
- **Dell Latitude E6430**: Wi-Fi uses Broadcom's `wl` driver since 20261224-2034. Use WPA2 with AES, since WPA with
  TKIP stops at 54 Mbps ([#532](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/532)). The ALPS filter of 20261218-0710 fixed the shaking pointer ([#403](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/403)). Asleep, only Clock
  alarms wake it since 20261226-1213, but the fan keeps spinning ([#593](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/593)).
- **Dell Latitude 3380**: Bluetooth, sound in games and video work ([#146](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/146)). Google's Camera works with its 16:9
  webcam since 20261222-0922 ([#502](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/502)).
- **Dell Latitude 7420**: the restart loop is fixed. The speakers were silent after boot until `pc-mixer 0` was run.
  The fix in 20261206-2336 is not confirmed ([#172](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/172)). The webcam shows as the front camera. The DW5829e GNSS sees
  satellites but too weak for a fix, the same as on Windows ([#161](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/161)).
- **Dell Latitude 7440**: boots. Nothing else reported ([#94](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/94)).
- **Dell Vostro 3420**: the installed system starts with "SATA Operation: RAID On" (Intel VMD). Some starts hung
  when Android picked the MX550, so the owner keeps `nouveau.modeset=0`. From Ventoy, use the GRUB2 mode. The
  microphone stutter is fixed (20261203-0803) and the camera records. No fingerprint reader support ([#53](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/53), [#72](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/72)).
- **Dell XPS 15 9575**: on 20261215 the reporter wrote that everything works as expected, Vulkan apps included.
  From Ventoy, use the GRUB2 mode ([#233](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/233)).
- **Dell Latitude 7320 Detachable**: speakers, Bluetooth audio, auto-rotation and video work ([#175](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/175), [#255](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/255)).
- **Dell Latitude 5510**: the live ISO boots, the installed system did not. No reply to the questions ([#46](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/46)).
- **Dell OptiPlex 390**: its UEFI does not start the system, legacy BIOS with MBR works. Fermi has no Vulkan, so
  some games stay black. The hard disk in ATA mode makes the first minutes slow ([#229](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/229), [#237](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/237)).
- **Dell Latitude 5175**: the analog sound card did not come up (HDMI only) and the IPU3 cameras need board data.
  Both fixes are in 20261222-1705, not confirmed ([#509](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/509), [#510](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/510)).
- **Dell Precision 3560**: on some starts only HDMI audio was left. A card reprobe is in 20261222-1705, not
  confirmed. Restarting is the workaround. The T500 is detected but the panel is on the Intel GPU ([#528](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/528)).
- **Dell Chromebook 3110**: headphones work since 20261225-1604. The headset microphone level from the same fix is
  not confirmed ([#568](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/568)).
- **Dell Latitude E6410**: nouveau draws without Vulkan. Chrome, Brave and WebView apps flicker, fix for the next
  update. Firefox works ([#588](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/588)).
- **Exo Winart WP13**: Wi-Fi goes off after sleep and does not come back. Bluetooth, sound, microphone and the touch
  screen do not work. The touchpad stops until the keyboard is attached again. No logs ([#291](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/291)).
- **Fujitsu Arrows Tap Q739**: Wi-Fi (Intel AC9560) drops while a video plays and while Bluetooth is in use. Root
  for other apps works ([#78](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/78)).
- **Fujitsu Lifebook U9311X**: auto-rotate never read the accelerometer, and the report was closed without logs.
  The first fold after each start is handled since 20261218-1727, not confirmed. The fingerprint reader has no Linux
  driver ([#414](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/414)).
- **HP 250 G4**: Bluetooth works since its BCM43142A0 firmware is downloaded on the first unmetered Wi-Fi ([#516](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/516)).
- **HP 255 G10**: the starts after the first one hung at "Starting Android". The fix is in 20261130-0804, not
  confirmed. Wi-Fi is a Realtek RTL8852BE. Ethernet works ([#12](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/12)).
- **HP 255 G7**: the reporter wrote that sound and the microphone work, but the log showed the codec did not
  answer at startup ([#234](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/234)).
- **HP 14s**: installed on ext4, on 20261128-1800. The built-in microphone (ALC236) and the webcam were not found. The
  fixes are in 20261130-0804 and 20261130-1450. Ctrl+Space changes the language of the on-screen keyboard only.
- **HP 245 G8**: installed on ext4 it starts. The freeze when the charger is unplugged is fixed (20261219-0922).
  Pinch zoom on the touchpad did not work in Chrome PDFs ([#410](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/410)).
- **HP Chromebook x360 11 G2 EE**: the touchpad registers input only when pressed. The microphone and the sensors
  did not work on 20261201-2051, no logs ([#84](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/84)).
- **HP Pavilion x360 14-dh0**: the boot loop is fixed since 20261203-0803. Auto-rotate and two-finger scroll work.
  With an extended HDMI monitor, windows flickered while dragged. More fixes are in 20261224-2034, not confirmed
  ([#341](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/341), [#438](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/438), [#507](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/507)).
- **HP Pavilion 15-eg1xxx**: Settings > System > Touchscreen turns the built-in touchscreen off ([#400](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/400)). The YouTube
  web app installed from Chrome hides the cursor. A normal tab works ([#401](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/401)).
- **HP ProBook 11 G2**: the close button of a notification banner opened the app. Fixed in 20261218-1727, not
  confirmed ([#419](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/419)).
- **HP ProDesk 400 G9**: after sleeping from inactivity the screen misbehaved after the next wake. No logs ([#235](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/235)).
- **HP Z2 Mini**: deep sleep freezes it. Sleep works after `setprop persist.vendor.pc.mem_sleep s2idle` ([#560](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/560)).
- **HP ZBook 15**: after setup every boot looped (the slow `hp_accel` input device). `module_blacklist=hp_accel`
  works around it, and the fix comes in the next update ([#638](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/638)).
- **HP 15-fc0xxx**: the normal entry stopped and the adb debugging entry started. YouTube glitched. No answer after
  20261225-1604 ([#620](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/620)).
- **Huawei MateBook 2016**: the GC5024 camera works since 20261221-0838. The fingerprint reader has no driver.
  The Folio keyboard's USB link drops now and then ([#483](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/483), [#525](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/525)).
- **Huawei MateBook E 2023**: the system boots, but the internal OLED panel stays dark. Closed without the debug log
  ([#379](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/379)).
- **Huawei MateBook 14 KLVL-WXX9**: speakers and microphone work since 20261226-1213. No fingerprint support ([#640](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/640)).
- **Infinix INBOOK X3 Slim**: the touchpad died after every suspend. A reset and retry is in 20261223-0927, no reply
  ([#536](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/536)).
- **Laptops with a Celeron N4020 and an N95**: idle CPU use is 0 to 3% on 20261203-1052 ([#95](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/95)).
- **Lenovo IdeaPad 3 (Ryzen 7 5700U)**: brightness works too. The integrated webcam is seen by the kernel, but no app
  finds a camera. Video restarted the screen before 20261128-1800, and that fix is not confirmed. After the 20261209 update the installed system went back to the boot menu, while the live USB
  works ([#251](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/251)).
- **Lenovo E73z**: on 20261209 the latest update stopped during start, while older ones worked. The camera shows as
  missing. No logs ([#9](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/9)).
- **ThinkPad E15 Gen 4**: the report does not say which ISO it was.
- **Lenovo ThinkPad X220**: legacy BIOS only. The HD 3000 (crocus), the AX200 Wi-Fi and Bluetooth, sound, the
  TrackPoint and the Fn keys work. From Ventoy, use Rufus in DD mode instead ([#299](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/299)). Chrome 159 from the Play Store
  needs Vulkan and closes. The bundled Chrome and Firefox work ([#470](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/470)).
- **Lenovo ThinkPad L13 Yoga Gen 1**: everything works, except that with the charger plugged in it wakes up right
  after sleeping ([#153](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/153)).
- **Lenovo IdeaPad 5 14ALC05**: speakers and the built-in microphone work ([#303](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/303)). The keyboard backlight keeps its
  Fn+Space level ([#512](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/512)).
- **Lenovo IdeaPad Pro 5 14ACN6**: the hotspot works and Wi-Fi comes back after it ([#268](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/268)).
- **Lenovo IdeaPad Flex 5 14ARE05**: the touchscreen stopped now and then until the next sleep. The fix is in
  20261207-1737, not confirmed. Game sound through MMAP has a fix in 20261204-1506, not confirmed ([#136](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/136)).
- **Lenovo IdeaPad Flex 5 (i5 11th gen)**: the default entry froze when the NVIDIA driver met a GPU without outputs.
  The fix is in 20261217-0910, and the owner uses it as the main system. Deep sleep hung, and sleep works after
  `setprop persist.vendor.pc.mem_sleep s2idle`. Two Fn keys are not recognized and two others open the wrong apps
  ([#357](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/357), [#648](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/648)).
- **Lenovo 81DC**: boots to the desktop on the latest build ([#192](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/192)). **Lenovo Chromebook 500e Gen 3**: the built-in
  microphone and HEVC video work ([#197](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/197), [#271](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/271)).
- **Lenovo ThinkPad (i7-5500U, R7 M260)**: Vulkan apps and Chrome work since 20261215-1116, and it wakes from sleep
  ([#366](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/366)).
- **Lenovo Legion Go 2**: touch, sound, Wi-Fi and heavy games work, and the controller vibrates. The built-in
  trackpad fix of 20261209-2232 is not confirmed ([#236](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/236)). YouTube AV1 in Chrome goes blurry with the hardware
  decoder, so keep `persist.vendor.pc.hwvideo` at 0 for now ([#643](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/643)).
- **Lenovo Legion Go**: auto-rotate works since 20261221-0838 ([#477](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/477)).
- **Lenovo Legion R7000PA 2021**: display, video, Wi-Fi, Bluetooth, sound, microphone, camera, touchpad and keyboard
  work on 20261218-0710 ([#398](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/398)).
- **Lenovo ThinkPad T470s**: F8 to F12 do not do their icon actions yet. Keep **Sleep trace** off for faster wakes
  ([#515](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/515)).
- **Lenovo ThinkPad X380 Yoga**: the gyroscope reads smoothly and a paired Switch Pro Controller no longer cancels
  sleep since 20261222-1705, not confirmed. The fingerprint reader and the IR camera are not supported ([#526](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/526)).
- **Lenovo E41-25**: the slow AMD driver load and the "ESP FAILED" install are fixed and confirmed on 20261225-1604
  ([#435](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/435)). A second owner stopped at "cannot mount system.img" with the same ISO, no logs ([#618](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/618)).
- **Lenovo IdeaPad Flex 5i Chromebook Gen 6**: hangs at "pc-init: looking for install folder lineage". No logs
  ([#610](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/610)).
- **Lenovo V570c**: it shut down during boot because the battery read 0%, and installed with the battery removed.
  No low battery shutdown while charging since 20261211-1911, not confirmed ([#284](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/284)).
- **Lenovo ThinkBook 21DM**: sleeps in S3. The freeze when the second SSD did not answer is fixed ([#121](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/121), [#351](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/351)).
- **Lenovo IdeaPad MIIX 510-12ISK**: the cameras are not detected yet. Auto-rotate works but stops after S3 sleep
  until a restart. With the Touch-first tablet UI, part of the lock screen ignores touch ([#646](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/646), [#651](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/651)).
- **Lenovo Legion 5 17ACH6H**: in dedicated GPU mode there is no hardware video decoding. In hybrid mode some
  H.264 clips failed (fix in 20261225-1604, not confirmed) and 4K VP9 stutters maximized ([#565](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/565), [#567](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/567)).
- **Lenovo IdeaPad Slim 5 14AGP11**: the microphone recorded silence from the wrong card, fix for the next update.
  Until then, `module_blacklist=snd_acp_legacy_mach` in System updates > Startup menu > Kernel options ([#650](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/650)).
- **Lenovo G480**: the live system did not find the USB stick until it was plugged again. The stick reset and the
  install fixes (Resize button) are in 20261226-1213, not confirmed ([#574](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/574)).
- **Mobile Demand rugged laptop**: Wi-Fi, Bluetooth, sound and microphone work. The detachable keyboard still drops
  now and then. The touch screen is treated as landscape since 20261215-1639, not confirmed ([#294](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/294)).
- **Mobile Demand Flex10 (first edition)**: Wi-Fi works with the BCM43241 settings file of 20261217-1600 ([#407](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/407)).
- **Microsoft Surface Pro 5**: Wi-Fi works since 20261130-0804, and touch keeps working after a suspend. The
  battery percentage shows ([#576](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/576)). The IPU3 camera support came in 20261219-0922, not tested on this model.
- **Microsoft Surface Pro 6**: the battery, charger and lid work since 20261217-1600 ([#391](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/391)). Sound crackles and
  voice typing stops after a second. The cameras work but look green in dim light (fix in 20261226-1213). Touch
  freezes often. The fixes for sleep and for the fast drain on battery are not confirmed ([#466](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/466)).
- **Microsoft Surface Pro 7**: touch keeps working after a suspend, the built-in microphones record with SOF, and
  the Type Cover counts as a keyboard. Sleep, ISH sensors with auto-rotation and the battery work ([#173](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/173), [#190](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/190)). One
  unit has Marvell Wi-Fi, another an Intel AX201. The camera does not work: the IPU4 (`8086:8a19`) has no driver.
- **Microsoft Surface Pro 9**: tested from 20261203 to 20261207 ([#198](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/198)), installed next to Windows 11, Secure Boot
  on. Display at 60 and 120 Hz, a USB-C dock monitor, Wi-Fi 6 (AX211), Bluetooth, sound and microphones (ALC274),
  YouTube, the Signature Keyboard and touchpad, sensors with auto-rotate ([#128](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/128)), s2idle with the ithc inputs
  excluded ([#129](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/129)) and the pen work. The cameras need a camera HAL for the IPU6 ([#19](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/19), [#130](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/130)). HDMI and DisplayPort
  audio can be picked since 20261209-2232, not confirmed ([#250](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/250)).
- **Surface Pro 9 cameras**: `kernel/patches/0020` to `0022` add the sensor ids (front OV5693 as `OVTI5693`, rear
  OV13858 as `OVTID858`), the GPIO type 0x08 power rail of its INT3472 and the OV13858's own power-up, after the
  linux-surface change ([#130](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/130)). The rear OV13858 streams cleanly. The front OV5693 streamed with a "Frame sync
  error" on every frame while its clock lane was gated. `0008` now gates the clock lane and keeps the bus in LP-11
  between packets (`0x4800` = `0x24`), not tested yet.
- **Surface Pro 9 IR camera** ([#228](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/228)): the Windows Hello camera is an ST VD55G0 (ACPI `SMO55F0`, I2C `0x60`, one
  CSI-2 lane on port 3, powered by `INT3472:01`), 640x600 mono with near infrared. `kernel/patches/0029` adds it to
  ipu-bridge (one lane, 402 MHz) and `kernel/build_vd55g0.sh` builds `vd55g0.ko` from our fork
  [mateusseiboth/vd55g0-linux-driver](https://github.com/mateusseiboth/vd55g0-linux-driver) (branch
  `surface-pro-9`, XCraftTM's patch plus a probe that waits for ipu-bridge's endpoint). It streams with its IR
  emitter since 20261209-1019, confirmed with Secure Boot on. It is a V4L2 device only and could serve a face unlock
  later.
- **Microsoft Surface Pro 7+**: the Bluetooth Type Cover touchpad works ([#354](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/354)). KernelSU boots since the IBT fix
  ([#494](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/494)).
- **Microsoft Surface Go 2**: hardware video works, the pen (with hover) and the touchpad work, and adaptive
  brightness follows the room's light ([#62](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/62), [#93](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/93)). Wi-Fi and sound were confirmed only with the reporter's own fixes.
  On 20261211-1911 the tablet woke up right after sleeping, and a second try hung on the firmware logo ([#270](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/270)). The
  IPU3 cameras did not work on 20261209, and the IPU3 support of 20261219-0922 is not tested here. The LTE modem
  connects since 20261209-2232 ([#238](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/238)).
- **Microsoft Surface Go 4**: install on the internal UFS storage works since 20261220-1618 ([#446](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/446)). Both cameras
  give a picture since 20261225-1604, softer than on Windows, and the front one flashes green in video calls ([#558](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/558)).
  The microphone and sensor fixes are not confirmed. The taskbar was missing with the default boot entry
  ([#21](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/21), closed without more information).
- **Microsoft Surface Go 1 LTE**: auto-rotate works and LTE data works on 20261220-1618. Both cameras take photos,
  and the preview flickers while focusing. Bluetooth turned off and on in a loop, fixed in 20261225-1604, not
  confirmed. Twice it got stuck entering sleep and drained the battery, so use
  `su -c "setprop persist.vendor.pc.mem_sleep s2idle"` ([#460](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/460), [#623](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/623)).
- **Microsoft Surface Go (1st gen)**: YouTube plays with hardware video. Facebook and Instagram video uses hardware
  again since 20261224-2034, not confirmed ([#125](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/125)). Bluetooth turned off and on in a loop, fixed in 20261225-1604,
  not confirmed ([#556](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/556)).
- **Microsoft Surface Pro 3**: hardware video works since 20261224-0800, and Wi-Fi comes back after sleep since
  20261224-2034 ([#570](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/570)). Only the power button wakes the screen.
- **Microsoft Surface Laptop 7 for Business**: Wi-Fi, touch, video and the battery work on 20261225-1604. Fixes for
  the speakers, the SmartMic, the OV02C10 camera, the clickpad press and the saved brightness are in 20261226-1213,
  not confirmed ([#628](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/628), [#629](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/629)).
- **Microsoft Surface Laptop Go 2**: multi-touch, the hotkeys, the lid, sound and the camera work, and the battery
  lasts well. In Call of Duty Mobile the touch screen counts as an external controller.
- **MSI GF75 Thin 10SC**: random lockups and stuck YouTube are fixed by the Intel video fixes of 20261202-1346 ([#77](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/77)).
- **MSI Modern 15 F13MG**: the USB webcam works in Chromium. The Camera app finds it since 20261223-0927, not
  confirmed ([#476](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/476)).
- **Samsung Galaxy Book 12**: on 20261205-0826 the display, Wi-Fi, touch and pen worked. Speakers, Bluetooth,
  brightness, charging and cameras did not. Fixes for the first four are in 20261208, not confirmed ([#154](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/154)).
- **Samsung Chromebook 3**: MrChromebox UEFI Full ROM. The UI freezes and the sleep that never woke are fixed on
  20261223-0927. The speakers and Bluetooth audio work, the headphone jack is not detected ([#425](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/425), [#564](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/564)).
- **Samsung ATIV Book 8**: the picture broke after "preparing" when drawing on the AMD GPU. The fix is in
  20261208-1904, not confirmed ([#209](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/209)).
- **Tecno MEGABOOK K16**: clicks when sounds overlap, fix for the next update. A USB sound card plays clean. It
  wakes by itself after sleep because the fingerprint reader fails to resume ([#585](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/585), [#603](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/603)).
- **Toshiba Portégé Z20t-C**: the dock keyboard and touchpad work. Only the first of its two batteries was
  reported. Both are added up in the next update, not confirmed ([#557](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/557)).
- **Valve Steam Deck**: the stereo speakers, the headphones and the microphone work. Bluetooth after sleep and the
  accelerometer and gyroscope (in gamepad mode, hold Options) are not confirmed ([#283](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/283), [#434](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/434)). With "External
  display only" and a USB-C touch monitor the screen goes black in a loop on 20261224-2034 ([#580](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/580)).
- **Xiaomi Mi Pad 2** (Atom x5-Z8500, Cherry Trail, DSI panel only): the default entry froze while i915 loaded,
  only safe graphics booted. i915 powered every PHY during init, and powering PHY0, which has no port on this board,
  hangs the P-Unit. On Cherry Trail and Braswell, `kernel/patches/0099` leaves out of the init a PHY that the
  firmware left off and that no port of the VBT uses. Fixed in 20261225-1604, confirmed. Wi-Fi works with a test
  patch on 20261226-1213. The Bluetooth firmware download is not confirmed. There is no sound yet ([#579](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/579)).
- **Desktop with the RX 5500 XT**: typing in windows left them blank until an update fixed it ([#282](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/282)).
- **Desktop with the A520M K V2**: our own test PC. The picture lagged on the HDMI monitor with two monitors
  connected. It sleeps (deep) and wakes up again by itself. YouTube, Steam (Flatpak) and the remote desktop server
  work.
- **Desktop with the B550M AORUS ELITE**: our own PC, one monitor on DisplayPort. Sound works on the ALC897 and over
  HDMI/DP, and so do Ethernet and a USB keyboard and mouse.
- **Desktop with a GTX 660**: the pointer, the 1680x1050 hang and screen recording are fixed. The session still
  restarts now and then because the Kepler GPU never goes idle on a context switch, fix in progress ([#340](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/340)).
- **Desktop with the ASRock A620M**: the desktop comes up since 20261219-0922. Chrome's GPU process kept crashing,
  fix in 20261220-1618, not confirmed. Use the normal boot entry, not the NVIDIA one ([#424](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/424)).
- **Desktop with the i5-10400 and RTX 3050**: Wi-Fi works installed and live. Drawing on the RTX 3050 while the
  monitor is on the Intel output froze the screen, fixed in 20261220-1157 ([#290](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/290)).
- **Desktop with the B460M DS3H**: with both HDMI cables the normal entry loses the signal, the NVIDIA entry starts.
  HDMI audio works only on the Intel output. No logs ([#437](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/437)).
- **Desktop with the i5-14600KF**: with Intel Speed Shift off in the BIOS it restarted in a loop, fixed in
  20261223-0927. Picking 1080p lost the signal at every start, fix in 20261224-2034, not confirmed ([#533](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/533)).
- **Desktop with the RX 570**: an install on an external SSD gave a black screen after GRUB, no logs. The pointer
  split in half, fix in 20261223-0927, not confirmed ([#504](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/504)).
- **Desktop with the P8H61-M LX3**: HDMI on the Radeon HD 5670 works since 20261223-0927. The GeForce GT 640 shows a
  pixelated picture, no logs ([#519](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/519)).
- **VMware**: works since 20261130-0804 with 3D acceleration on. Keep `vmmouse.present = "FALSE"` in the `.vmx`.
  The hdaudio sound is much better since 20261208-0310 ([#212](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/212)). On one VM the system sounds are very quiet after boot
  ([#607](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/607)). If Ethernet gets an address but no traffic, `settings put global captive_portal_mode 0` as root helps
  ([#443](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/443)).
- **VirtualBox 7.2**: reaches the desktop with VMSVGA and 3D acceleration on ([#34](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/34)). In live mode give it 4 GB of RAM
  or more. Set the pointing device to "PS/2 Mouse". With 3D off it draws in software
  ([Software graphics](#software-graphics)), slowly.
- **Hyper-V** ([#202](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/202), Generation 1 and 2): `kernel/config.d/hyperv.config` builds in VMBus, the SCSI storage driver
  (the DVD of a Generation 2 VM is a VMBus SCSI disk, so `pc-init` finds the ISO), the network, keyboard and mouse
  drivers, the heartbeat/shutdown/time services, the memory balloon, vsock and `hyperv_drm`. The VM has no GPU, so it
  draws in software like safe graphics (see [Software graphics](#software-graphics)). Generation 2 also needs Secure
  Boot off or the "Microsoft UEFI Certificate Authority" template. A user installed it and the keyboard works. The
  mouse is an absolute pointer without `BTN_TOUCH`, so it gets `touch/idc/QEMU_Tablet.idc` and a click is a touch.
  That fix is a test patch for 20261226-1213, not confirmed ([#594](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/594)).
- **QEMU/KVM**: our own test VM. Video can freeze the screen with virgl. Without KVM, or with a CPU model
  without SSE4.2, the kernel panics at the start of Android. `iso/run_vm.sh --tablet` or
  `--virtio-tablet` starts it with an absolute pointing device that works as a touch screen (not confirmed on
  another host yet) ([#169](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/169)).
- **Proxmox VE and QEMU without virgl** ([#358](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/358)): with the display set to "Standard VGA" (`bochs-drm`) or
  "VirtIO-GPU" (`virtio_gpu` without 3D) the system draws in software
  ([Software graphics](#software-graphics)). The disk on the default VirtIO SCSI controller boots since
  20261217-0910 (`SCSI_VIRTIO` is built in), and the reporter wrote that it works without issue. "VirtIO-GPU
  (virgl)" gives 3D where the host has a GPU.
- **TrueNAS VM**: boots. The VirtIO and e1000 cards got no address by DHCP. A static IP can be set since
  20261217-1600, outcome not stated ([#358](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/358)).
- USB webcams: on a PC with a Radeon (model not given), the preview, photos and video work in the camera app ([#15](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/15)).
  `camera/media_profiles_V1_0.xml` gives the USB webcams (cameras 100 to 107) a 480p profile at 640x480 and a 720p one
  at 1280x720, so webcams with only 16:9 sizes work in Google's desktop Camera too ([#502](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/502)).

To add or correct a device, open an issue with the model, the ISO and the logs (see
[Logs and panics](#logs-and-panics)).

### Software graphics

A PC or VM without a 3D GPU draws with Mesa's llvmpipe: safe graphics (`nomodeset`, simpledrm on the
firmware's framebuffer), Hyper-V (`hyperv_drm`), VirtualBox without 3D, and QEMU or Proxmox without virgl
(standard VGA on `bochs-drm`, virtio-gpu without 3D). Nothing chooses this mode; each part falls back on its
own. llvmpipe compiles shaders to native code with LLVM and draws on every CPU core; softpipe, one thread
without a compiler, stays as the fallback (`setprop debug.mesa.gallium.driver softpipe`, then restart the
framework). The renderer string says which one runs (`dumpsys SurfaceFlinger | grep GLES`: "llvmpipe (LLVM
16.0.0, 256 bits)", 128 bits on a CPU without AVX). Builds before #358's llvmpipe ran softpipe.

- minigbm allocates dumb buffers on the KMS card when there is no render node, or when the render node cannot
  render (vmwgfx with 3D off, virtio-gpu without virgl). Mesa's gbm makes them with llvmpipe on the card
  (`kms_swrast`), which exports them as dma-bufs (softpipe does since 9b1566f89 in our external/mesa3d). Before
  that, every buffer came without an fd and SurfaceFlinger aborted in a loop with "output buffer not gpu
  writeable" (#358).
- Mesa's EGL finds no render node it can use and draws with llvmpipe in every process. llvmpipe imports the
  buffers as dma-bufs and draws in them in place (external/mesa3d, `dri_sw` winsys). A virtio-gpu without 3D
  takes the same path, and EGL drops DRM master on any card it opens, so the composer keeps the screen
  (external/mesa3d 0b2eae2ba; SurfaceFlinger held master and the composer fell back to a headless
  display).
- drm_hwcomposer shows the RGBA client target as it is where the screen takes it (simpledrm with kernel patch
  0027, virtio-gpu with virgl). A screen that lists only XRGB8888 (`hyperv_drm`, `vboxvideo`), or that refuses
  the client target (vmwgfx without 3D), gets a CPU copy of each frame with red and blue swapped
  (`hwc/ClientTargetConverter.cpp`, logcat tag `drmhwc`: "the CPU converts the client target").

## Battery

`android.hardware.health-service.pc` (`health/`) is AOSP's default health HAL with two changes for ACPI
batteries. It reads the battery every minute while the PC is awake (a timer that does not wake it from
sleep): many laptops' firmware sends no event when the charge changes, and the level stayed up to 10
minutes behind. For batteries that report energy and power only (`energy_now`, `power_now`), it works out
the charge and the current with the battery's voltage, so Settings and battery usage see the real
capacity instead of a few mAh.
On AC the HAL arms no wake alarm: AOSP's health loop woke the PC from sleep every 60 s while a charger was
online, so a PC on the mains woke up seconds after it went to sleep (#323). On battery the 10 minute check
during sleep stays.
A PC on the mains never shuts down for a low battery: a worn out battery that reads 0% and not charging
only shows the level (BatteryService, #284). The HAL has its own sepolicy for `/sys/class/power_supply`.

Battery usage counts CPU time per frequency step of every cpufreq policy. A PC whose firmware turns Intel
Speed Shift (HWP) off runs on acpi-cpufreq, with one policy per CPU and 16 or more P-states each, so a 20
thread Raptor Lake has more than 255 steps. AOSP stored those counts with a one byte length and system_server
died five seconds after every start, so the boot animation never ended (#533). Our frameworks/base writes
such a descriptor with its lengths as ints (PowerStats parcel version 3, only when a length is over 255) and
reads both versions; the native reader counts the steps in 32 bits.

## Power

`android.hardware.power-service.pc` (`power/`) is the device's IPower (AIDL V7), in place of AOSP's
example, which did nothing. It runs as root without capabilities in its own domain, `hal_power_pc`.
Every knob is optional: what a PC does not have is skipped.

**Profiles**, chosen in Settings (`persist.sys.pc.power.profile`, balanced when unset) and applied to
every CPU policy's `energy_performance_preference` (intel_pstate, amd-pstate) and to
`/sys/firmware/acpi/platform_profile`:

| Profile | EPP | Platform profile |
|---|---|---|
| `balanced` | `balance_performance` (or `default`) on AC, `balance_power` on battery | `balanced` |
| `saving` | `power` (or `balance_power`) | `low-power` (or `quiet`, `cool`) |
| `performance` | `performance` | `performance` (or `balanced-performance`) |

On an Intel hybrid CPU the performance cores and the efficient cores get their own EPP (a policy that
covers only one kind; the kinds come from `/sys/devices/cpu_core/cpus` and `cpu_atom/cpus`, or from
`cpuN/cpu_capacity` when there are exactly two values). A CPU that is not hybrid, and a policy over both
kinds, takes the performance cores' value: before #466 it kept `balance_performance` on battery too.
Each pick comes from the policy's `energy_performance_available_preferences`, falling back to the
table's value. Ideas from the CapivaOS phase 1 policy package shared on Reddit.

| Profile | Performance cores | Efficient cores |
|---|---|---|
| `saving` | `power` | `power` |
| `balanced` on battery | `balance_power` | `power` |
| `balanced` on AC | `balance_performance` | `balance_power` |
| `performance` | `performance` | `balance_performance` |

Android's battery saver (`Mode::LOW_POWER`) switches to `saving` and back to the chosen profile, and
only when `saving` changes something.

Two more knobs follow the profile, both saved before the first write and given back like the others
(`vendor.pc.power.epp_boost_original`, `vendor.pc.power.min_freq_original.policyN`, and when the HAL stops):

| Knob | `saving` | `balanced` | `performance` |
|---|---|---|---|
| `/sys/module/amd_pstate/parameters/epp_boost` (amd-pstate in active mode only; the per-core boost of `kernel/patches/0102`) | `0` | `1` | `0` |
| each policy's `scaling_min_freq` | `cpuinfo_min_freq` (amd-pstate otherwise raises it to its lowest non-linear frequency) | the value found at boot | the value found at boot |

**Boosts and hint sessions** raise the CPU's response for a moment: the EPP of the `performance` profile
on every policy and `epp_boost` `1`, then the profile's own values come back. In `balanced` on battery a
boost takes `balanced` on AC instead (`balance_performance` on the performance cores and on a CPU that is not
hybrid, `balance_power` on the efficient cores), one step above the battery values: touch, animations and
hint sessions kept a Surface Pro 6 boosted 55% of the time on battery, on the `performance` EPP, at about
17 W (#466). Nothing in `saving`. They
come from `Mode::LAUNCH` (1 s), `Boost::INTERACTION` and `Boost::DISPLAY_UPDATE_IMMINENT` (the duration the
framework gives, 1 s without one), and from ADPF hint sessions (`createHintSession`,
`createHintSessionWithConfig`, `getHintSessionPreferredRate`, 2 ms): a reported work duration over the
session's target boosts for 200 ms, and the hints `CPU_LOAD_UP` and `CPU_LOAD_SPIKE` for 500 ms. Sessions place
no threads and set no frequency; the CPU's own governor does that. The platform profile and the fans are not
touched by a boost. To check it:

```
adb shell dumpsys android.hardware.power.IPower/default   # profile, boost requests and starts, epp_boost, sessions
adb logcat -d | grep -E "boost (on|off)|epp boost"            # one line per boost start and end
cat /sys/devices/system/cpu/cpufreq/policy0/energy_performance_preference   # performance while boosted
```

**On battery** (no Mains supply online; a PC without a battery is always on AC), checked at start and on
every `power_supply` uevent:

| Knob | On battery |
|---|---|
| `/sys/bus/usb/devices/*/power/control` | `auto`, except HID (mice, touchpads), audio and mass storage (card readers and drives rescan their partitions on resume); Bluetooth adapters never sleep: btusb is loaded with `enable_autosuspend=0` (`kernel/modules.options`), so an adapter stays `on` from the moment it binds, hotplugged ones too (#167, #459: the Barrot dongle `33fa:0001` stopped answering HCI Reset after a suspend until it was replugged). On the Flex10A the dock's keyboard and touchpad (`0603:0002`) stays awake, as a touchpad move did not wake it from its sleep. A USB keyboard with a wakeup switch (a boot keyboard interface, like the Surface Type Cover's) sleeps too, unless it also has a boot mouse interface (a wireless mouse receiver with media keys, #416) or a touchpad or mouse on another HID interface (`INPUT_PROP_POINTER` or `REL_X` on one of its input devices: the ROG Flow Z13's keyboard `0b05:1a30`, whose touchpad did not wake it, so the pointer stayed dead until a key or the screen woke the keyboard, #486), which stays awake; only a Microsoft (`045e`) device on a Surface, the keyboard covers, sleeps despite its touchpad: `power/wakeup` `enabled` (the kernel only suspends an open HID device that may wake the PC, and keyboards wake it anyway), `autosuspend_delay_ms` `3000`, `control` `auto`. That lets the USB controller reach D3, one of the S0ix blockers, and saved about 0.8 W on a Surface Pro 7 (#190). Mice and touchpads alone stay on, so they never wake the PC |
| `/sys/class/scsi_host/host*/link_power_management_policy` | `med_power_with_dipm` |
| `/sys/module/snd_hda_intel/parameters/power_save`, `power_save_controller` | `1`, `Y` |
| `/sys/bus/pci/devices/*/power/control` | `auto`. Left out, so they keep what the kernel or their driver chose: storage controllers (PCI class `0x01xx`: SATA, NVMe, RAID) stay `on`, as the system image is read from the disk behind one; wired network cards (class `0x0200`): r8169 suspends a card that is up without a cable, and on the ASUS X550CC's RTL8411 a cable plugged in later never woke it, so the other end showed a link and Android did not (#389); GPUs (class `0x03xx`): i915, xe, nouveau and amdgpu allow runtime PM themselves where it works; USB controllers (class `0x0c03`): xhci-pci allows it on the controllers known to handle it (xHCI 1.2 and later, Ice Lake, Tiger Lake, some AMD ones) and keeps the rest `on`, such as the AMD Raven and Picasso ones (`1022:15e0`, `15e1`) of the HP 245 G8 that froze on battery (#410). USB controllers get `power/wakeup` `enabled`, and on the Mobile Demand Flex10A (DMI `MobileDemand`, `Flex10A`, #294) `d3cold_allowed` `0`, since D3cold cut the keyboard dock's port power and the dock came back as a new device |
| `/sys/class/drm/card*-eDP-*/amdgpu/panel_power_savings` | `3`, amdgpu's adaptive backlight (ABM) on a built-in LCD panel (amdgpu offers no node for OLED panels or with `amdgpu.abmlevel` set): lower backlight, higher contrast on bright content, as power-profiles-daemon and tuned's powersave profile do on battery. `0` (off) on AC. The kernel applies a new level at the next commit that carries the panel's connector, so after plugging or unplugging AC it shows from the next time the screen turns on (#351) |
| `/sys/devices/system/cpu/intel_pstate/hwp_dynamic_boost` | `0` in the `saving` profile and the `balanced` profile on battery; the value found before the first write in the others (never turned on if it was off). Ideas from the CapivaOS phase 1 policy package shared on Reddit |
| `/sys/devices/system/cpu/cpuidle/intel_c1_demotion` (intel_idle, CPUs that support it) | same as above: `0` while saving, the value found before the first write otherwise |

The value those two held is also kept in `vendor.pc.power.hwp_boost_original` and
`vendor.pc.power.c1_demotion_original`, set just before the HAL's first write. They last until reboot, like the
kernel's state, so a HAL that died while saving (crash, `kill -9`) gives back the real value on its next start
instead of taking the `0` it left as the original. A reboot resets both the kernel and the record. No
`persist` property or file is needed, so the sepolicy only gained the two names and a `get_prop` for the HAL.

The PCIe ASPM policy (`/sys/module/pcie_aspm/parameters/policy`) is not touched: it stays `default` on AC
and on battery, so every link keeps the ASPM states its firmware gave it. An NVMe drive whose firmware put its
link in L1 keeps that saving (#351). Earlier builds wrote `powersupersave`, which turned L0s,
L1 and the L1 substates on for links the firmware had left off; the Samsung AHCI SSD of the MacBook Air 7,2
left the bus (#184), and an HP 245 G8 (Ryzen 3 3300U, AMD AHCI `1022:7901`) froze the moment the charger came
out and hung a few seconds after booting on battery (#410). A PC whose firmware leaves ASPM off on some links
may draw a little more on battery now; a link the firmware already put in L1, as on most NVMe drives, is
unchanged.

On AC and on battery alike, a PCI device no driver is bound to (the Surface Pro 7's IPU4 at `0000:00:05.0` stayed in D0 and blocked S0ix, #190) gets `power/control` `auto` so it goes to D3. Bridges (class `0x06xx`) are left alone. The LPSS (LPIO) functions and the PCIe root ports take the PCI row above on battery while the PC sleeps with s2idle; with S3, bridges, the LPSS functions (class `0x1180`), the SMBus host and the PMC are left out of that row and stay awake, since S3 needs no device in D3. The sensors HAL also writes the accelerometer's `sampling_frequency` (Hz) from the period the listeners asked for: a HID sensor hub otherwise streamed about 120 reports a second, each one an interrupt that kept the package out of its deep states. To check S0ix after a sleep: `/sys/kernel/debug/pmc_core/slp_s0_residency_usec` above 0 and `slp_s0_debug_status` without `No` blockers. The i915 frame buffer compression of that report (the primary plane's pixel format) is a SurfaceFlinger and kernel matter and is not changed here.

**Intel GPU frequency cap**: the profiles cap the GPU's maximum frequency, as a percentage of its factory
maximum (RP0, read only, so a cap left by a HAL that died is never taken for the original) and never below its
minimum: `saving` 75% on battery and 82% on AC, `balanced` 90% on battery, 100% (RP0) otherwise. A GPU that
shows no RP0 falls back to the maximum found at start. The GPU is the DRM card whose PCI vendor is `0x8086`,
not assumed to be `card0`. i915 uses `gt/gtN/rps_max_freq_mhz` and `rps_RP0_freq_mhz` (or `gt_max_freq_mhz`
and `gt_RP0_freq_mhz` beside the card), xe uses `tileN/gtN/freq0/max_freq` and `rp0_freq` of the PCI device.
The HAL puts RP0 back when it stops (SIGTERM) and on the next start. To check it: `logcat -s PowerPcGpuCap`
shows each value written, and `getprop vendor.pc.power.gpu_cap` shows the cap in effect (`card0:i915:75`;
`100` is no cap). Ideas from the CapivaOS phase 1 policy package shared on Reddit.

On AC each knob gets back the value it had before (the kernel's), so a PC that never runs on battery
is never touched. If the HAL restarts while on battery, AC gets `on`, `max_performance`,
`0` and `N` (and `0` for the panel power savings) instead (`vendor.pc.power.battery_tuned` tells it). Devices plugged in on battery get the
battery values too. Wi-Fi power save is left to the framework and wpa_supplicant: nl80211 needs
`CAP_NET_ADMIN`, which a HAL other than Wi-Fi may not have.

**Charge limit** (`persist.sys.pc.power.charge_limit`: a percentage, `0` charges to 100% again, unset
leaves the firmware as it is): `charge_control_end_threshold` on each battery, with
`charge_control_start_threshold` 5 below where it exists (ThinkPad, Dell, Huawei...) and Dell's
`charge_types` switched to `Custom`; machines with only a fixed cap use `charge_types` `Long_Life` or
IdeaPad's `conservation_mode` (about 60%).

**Processor and cooling**, in Settings > System > Power when the PC has them:

| Choice | Property | What it writes |
|---|---|---|
| Turbo | `persist.sys.pc.power.turbo` (`1`, `0`; unset leaves the firmware's) | `intel_pstate/no_turbo`, or `cpufreq/boost` (acpi-cpufreq, amd-pstate) |
| Idle states | `persist.sys.pc.power.cstates` (`all`, `light`, `shallow`) | `cpuN/cpuidle/stateM/disable` for states whose exit latency is over 200 us (`light`) or 2 us (`shallow`) |
| Power limits | `persist.sys.pc.power.pl1_ac`, `pl1_battery`, `pl2_ac`, `pl2_battery` (watts; `0` is the firmware's) | ASUS `asus-armoury` `ppt_pl1_spl` and `ppt_pl2_sppt`, else Intel RAPL's package `constraint_0` (long term) and `constraint_1` (short term); the value follows the power source |
| Fan curve (older choice) | `persist.sys.pc.power.fan_curve` (`auto`, `quiet`, `cool`), ignored once `fan_mode` is set (`quiet` maps to `quiet`, `performance` to `cool`, the rest to `auto`) | `asus_custom_fan_curve`'s eight points per fan and `pwmN_enable` (`1` ours, `2` the firmware's), again after every profile change. Before each write the HAL loads the firmware's curve of the current profile (`pwmN_enable` = `3`) and fits ours to the fan: no point below the slowest speed the firmware runs that fan at (30% when the firmware's curve tells nothing), and a stopped fan only where the firmware's curve stops it too. Below that speed the fan stalls and starts again over and over, which is loud (#486: Quiet asked for 0 to 15% around the 49 degrees a ROG Flow Z13 GZ302EA idles at). The firmware's curve of the current profile is also what `auto` runs, so `quiet` never asks more than it at any of its temperatures and `cool` never less (#486: in the saving profile the Z13's own curve is gentler than our Quiet, which blew harder than Automatic); when the result is the firmware's curve at every point, the firmware keeps the fan with its own curve. The HAL logs the firmware's curve it read and the duties it wrote per fan. On a MacBook (`applesmc`, #189) the SMC keeps running the fans and only holds them above `fanN_min`: `cool` raises that floor 30% of the way from the firmware's minimum to `fanN_max` (so the fans already turn at idle), `auto` and `quiet` put the firmware's minimum back. The minimum found before the first write is kept in `vendor.pc.power.fan_min_original`, as with the other saved knobs |

**Fan speed** (`power/FanControl.cpp`, #283). The firmware's own control is the default (`auto`, today's behaviour: nothing is
written and the loop sleeps). Settings picks a mode with `persist.sys.pc.power.fan_mode` (`auto`, `quiet`, `balanced`,
`performance`, `custom`); `custom` takes its curve from `persist.sys.pc.power.fan_points`, `"45:0,60:30,75:100"`
(temperature in degrees Celsius, then duty in percent; 2 to 10 points, temperature strictly rising, duty never falling,
20 to 110 degrees; anything else is `auto`). The presets are curves of the same kind:

| Mode | Points (degrees:percent) |
|---|---|
| quiet | 45:0, 60:25, 70:45, 78:75, 84:100 |
| balanced | 40:15, 55:30, 65:55, 75:80, 82:100 |
| performance | 35:30, 50:50, 60:70, 70:90, 78:100 |

Every 2 seconds the loop reads the hottest of the CPU package sensors (`coretemp` Package id, `k10temp`/`zenpower` Tctl or
Tdie) and the thermal zones (Wi-Fi, battery and NVMe zones left out), reads the curve linearly between points, and writes
`pwmN_enable` = 1 and `pwmN` (0 to 255) of every fan of an allowed driver. The curve is read at a temperature that follows a
rise at once and a fall only after 3 degrees (no hunting around a point). Safety, none of it optional:

- A floor under every curve: 20% from 55 degrees, 40% from 65, 70% from 75. No fan stops on a hot CPU, whatever the curve says.
- From 85 degrees the firmware gets the fans back (`pwmN_enable` = 2) until the temperature is 75 or less.
- Three failed temperature readings in a row (a sensor went away) give the fans back to the firmware.
- The service stopping (SIGTERM from init) gives them back. A crash leaves them in manual only until init restarts the HAL:
  `vendor.pc.power.fan_manual` = 1 tells the new run to give them back first. A driver with no automatic setting gets
  `pwmN_enable` = 0, full speed.
- Resume: the loop writes the enable file again on every tick, so a firmware that reset it is overridden.
- A driver that refuses manual control drops the mode to `auto`; a file the driver shows read only is not offered.

| Driver (hwmon name) | What it allows | Here |
|---|---|---|
| `thinkpad` (thinkpad_acpi) | 8 levels through `pwm1`/`pwm1_enable`, with the module's `fan_control=1`, set in `kernel/modules.options` (#489). Without it the files still look writable but refuse every write, so the HAL checks the parameter | levels, full modes |
| `dell_smm` (dell-smm-hwmon) | 3 steps (off, low, high) through `pwmN` | levels, full modes |
| `steamdeck*` (steamdeck-hwmon) | `pwm1` and `pwm1_enable`; the Deck's driver is not in this kernel tree | pwm, full modes once the driver is in |
| `it87`, `it8*`, `nct6*`, `f71*` | full PWM per channel (desktop boards: every channel with a fan and a writable enable file follows the CPU curve) | pwm, full modes |
| `asus` (asus-wmi hwmon) | `pwm1` and `pwm1_enable` where the model has them | pwm, full modes |
| `asus_custom_fan_curve` | the firmware takes eight points per fan; ours are lifted to the fan's slowest running speed and kept under (quiet) or over (performance) the firmware's own curve (#486) | `FanCurve.cpp`: quiet, performance |
| `applesmc` | the SMC runs the fans and holds them above `fanN_min`; `fanN_manual` would switch its protection off | `FanCurve.cpp`: quiet, performance (floor), no manual |
| `amdgpu`, `nouveau`, `nvidia` fans | follow the GPU's temperature, not the CPU's | never touched |

`asus-wmi`'s fan boost mode (`throttle_thermal_policy`) is the platform profile and comes with the power profiles. Where the
HAL has a fan of its own, Settings offers all five modes (`vendor.pc.power.fan_modes`, `vendor.pc.power.fan_kind` is `pwm` or
`levels`); on a laptop with only a firmware curve, `auto,quiet,performance`; otherwise the property is empty and Settings
shows nothing. `vendor.pc.power.fan_status` (`temp=62 percent=40 rpm=3100`) is set while a mode of ours runs.
`dumpsys android.hardware.power.IPower/default` lists the fans found.

Properties the HAL sets for Settings: `vendor.pc.power.turbo`, `.cstates`, `.fan_curve` (`1` when the
control exists), `vendor.pc.power.pl1` and `.pl2` (`min,max` in watts), `.pl1_firmware` and
`.pl2_firmware` (the limits the firmware set, the highest seen before the HAL first writes one; the default writes them back whenever the firmware lets one fall below, such as an EC cutting PL2 to 2 W on battery), `vendor.pc.power.profiles` (the profiles this PC can apply, comma
separated, empty without EPP or platform profile), `vendor.pc.power.charge_limit` (`1` when a limit can
be set) and `vendor.pc.power.charge_limit_fixed` (the fixed cap, when that is all there is). SELinux:
`pc_power_settings_prop` (system_ext public, set by `system_app`) and `vendor_pc_power_prop` (vendor).

## Kernel tuning

Changes taken from CachyOS for memory and scheduling, one at a time (#98): each has its own config fragment
in `kernel/config.d/` (merged after `pc.config` and checked like it), its own block in
`rootdir/init.pc.tuning.rc`, and its own kernel patch when it needs one, so it can be measured and
reverted on its own. None of them changes the CPU baseline: the kernel still starts on every x86_64 CPU.

**zram**: compressed swap in RAM, half the RAM's size, compressed with zstd (`kernel/config.d/zram.config`,
`rootdir/fstab.zram.*`). Before, the kernel built zram as a module and nothing set up swap: lmkd killed
cached apps as soon as RAM ran out. Now their memory is compressed first, which matters most on the 4 GB
PCs. zram is built in, so `/dev/block/zram0` exists when init runs `swapon_all` (at `post-fs-data`, after
init has loaded the persist properties). `cat /proc/swaps` shows it. The size is a setting (#326):
`persist.sys.pc.zram` is `auto` (also when unset: half the RAM, as before), `50`, `25`, `off` or `custom`, and
it applies after a restart; the algorithm stays zstd. `custom` takes the size from `persist.sys.pc.zram_percent`
(percent of the RAM; Settings offers 10 to 100, fs_mgr takes up to 200): init writes a one line
`/data/vendor/fstab.zram.custom` at `post-fs-data`, and `/vendor/etc/fstab.zram.custom` links to it
(`rootdir/Android.bp`), so the same `swapon_all` turns it on before zygote. Settings (System > Power > Memory) writes
them, or `setprop persist.sys.pc.zram_percent 75; setprop persist.sys.pc.zram custom`.

**No swap read-ahead** (`vm.page-cluster 0`, as in CachyOS): zram has no seek time, so reading 8 pages for
every one needed only takes memory. On a Celeron N4100 with 8 GB and 80% of the RAM taken, no app was
killed in 15 relaunches (3 with the default).

**BORE** (Burst-Oriented Response Enhancer, `kernel/patches/0100`, `kernel/config.d/bore.config`): EEVDF
with a burst score per task, so a task that runs in short bursts (an app's UI thread, input) keeps its
place ahead of one that holds the CPU for long stretches (dex2oat, a build in the Linux terminal). On a
Ryzen 5 5600G it took the p90 scheduling latency under load from 1430 µs to 55 µs (#98).
`echo 0 > /proc/sys/kernel/sched_bore` (root) turns it off until the next boot, for an A/B on one kernel.

**MGLRU** (`kernel/patches/0101`, three commits from CachyOS's 7.2/fixes branch, by Baolin Wang): MGLRU
(on in Fedora's config) reclaimed the code pages of running programs after one use, where the classic LRU
keeps them, so under memory pressure an app's code was read back from disk on its next frame. Mapped
executable pages are now promoted after their first use. No option: it changes how MGLRU reclaims.

**Sysctls** (`rootdir/init.pc.tuning.rc`, at `boot`): `kernel.nmi_watchdog` 0, `kernel.sched_schedstats` 0 and
`kernel.sched_autogroup_enabled` 0. On the Ryzen 5 5600G they saved about 0.05 W at idle (inside the noise); they
cost nothing and nothing on the device reads what they turned off.

**Memory maps per process** (`vm.max_map_count` 1048576, at `boot`, as Fedora): the kernel's default of 65530
was too few for Where Winds Meet, which aborted in Scudo with "internal map failure" at 65530 maps (#465,
#479). It is only a limit.

**TCP BBR**, opt-in (`kernel/config.d/bbr.config`): built in, cubic stays the default.
`setprop persist.vendor.pc.tcp_bbr 1` switches to BBR, `0` back to cubic, and the choice is kept across
reboots. It only paces what this PC sends.

**amd-pstate** (`kernel/patches/0102`, five commits from CachyOS's 7.2/amd-pstate branch): fixes to how
the driver caches the EPP value, and a per-core EPP boost, off by default. With `amd_pstate.epp_boost=1` on
the command line (or `1` in `/sys/module/amd_pstate/parameters/epp_boost`), a core that stays at least half
busy gets EPP `performance`, and the policy's EPP comes back 300 ms after it calms down. The policy's EPP
is still the one the Power HAL writes, so the profiles keep working. Active mode, MSR-based Ryzens only. The Power HAL drives it (`1` in `balanced`, `0` in
the other profiles, and during a boost), see Power.

**Android's cgroups** (`kernel/patches/0014`, from Android's common kernel): system_server moves each app's
processes between the cgroup v1 groups of `cgroups.json` (cpuset, cpu and blkio: top-app, foreground,
background) as the app's state changes. Mainline lets a task move another one there only when it is root or
the same user, and every app is a user of its own, so each move failed (`libprocessgroup: AddTidToCgroup
failed to write ...: Permission denied`, about 2000 times a boot on a Celeron N4100): apps stayed in the group
they started in, and the background groups' limits (`blkio.bfq.weight 10` in `init.rc`) did not reach them.
As in Android's kernel, a task with CAP_SYS_NICE (system_server) may now move any task.

**Direct I/O on the loop devices** (#229, `initrd/pc_init.c`): pc-init attaches `system.img`, `data.img`, the
add-ons, the live stick's `userdata.img` and an ISO kept as a file (Ventoy) with `LO_FLAGS_DIRECT_IO`, as apexd does for
the APEXes. The loop device then reads the disk straight into the page cache of the file system inside it; before,
every read went through a second page cache of the image file, with that file's own read-ahead on top. The kernel
keeps direct I/O only when the loop device's block size is at least the alignment the image file needs, so pc-init
sets it to that alignment: `statx(STATX_DIOALIGN)` where the file system reports it (ext4, f2fs), else the logical
block size of the disk under it (512 bytes on most disks, 4096 on 4Kn ones). A file system without direct I/O (ISO
9660: the live ISO's system on a DVD or a stick) keeps 512-byte blocks and the page cache, as before; so does an image
that does not mount on the larger block size (pc-init tries again the old way). The kernel log says which one each
loop device got (`pc-init: loop0: /mnt/src/lineage/system.img, direct I/O on, 512-byte blocks`), and
`/sys/block/loop0/loop/dio` reads `1`.

## Last audio output

The output you pick for media (Settings output switcher, quick settings) is remembered across restarts (#317).
`AudioManagerRouteController` (frameworks/base, `services/core/.../media/`) keeps the wired or USB device, by
type and address, in `persist.sys.pc.audio.last_output` (`LastMediaOutput`), and when that device is connected,
at boot (the device callback replays what is already there) or when it is plugged in again, it sets it as the
media strategy's preferred device (`setPreferredDeviceForStrategy`), ahead of the other devices of the same
batch, so a monitor's HDMI sound does not take its place. Picking Bluetooth clears it: the last connected
device is the default route again. No setting: it follows the picks. A device that comes up later than the HDMI
one in a separate callback still takes the output when it is added.

## Bit-perfect USB audio

Music to a USB DAC can go out unchanged (#317): no AudioFlinger mixing, resampling or volume, at the rate, format
and channels the DAC reports (up to 24 bit / 192 kHz, whatever it supports). `audio/usb_audio_policy_configuration.xml`
is AOSP's USB policy file plus a `usb_device bit-perfect output` mix port (`AUDIO_OUTPUT_FLAG_BIT_PERFECT`, no
profiles: the audio HAL fills them from the connected DAC, as for the normal USB port, and opens the PCM with exactly
the requested rate and format). Apps that know the API use `AudioManager.setPreferredMixerAttributes()` with
`MIXER_BEHAVIOR_BIT_PERFECT`. **Settings > Sound > Audio > Bit-perfect USB audio** (off by default,
`persist.sys.pc.audio.usb_bitperfect`) does the same for every player: our frameworks/av (46cd3fb793) makes the audio
policy give a media track on a USB output the bit-perfect path, with the track's own configuration, when the DAC has
it. It applies from the next track. A player that sends a rate or format the DAC lacks is mixed as usual.
The volume keys never touch the samples of a bit-perfect track: the volume goes to the DAC's own volume control
(`PCM Playback Volume` or similar), as on an iPhone. Our hardware/interfaces (d1785fde9f) makes the audio HAL set that
control by the dB scale the DAC declares, so each step of the volume curve is the attenuation it should be, and
volume 0 also turns off the control's switch when the DAC has one. A DAC without a volume control plays at full
scale. A player that opens its 24-bit tracks as float (Apple Music) is covered
by frameworks/av 03fbd1c851: the DAC's 32-bit format at the track's own rate is used and AudioTrack converts the float samples to
integers as the app writes them (lossless for 24-bit content). That needs the DAC to have 32-bit at that rate;
otherwise the track is mixed as usual.
`dumpsys media.audio_policy` shows the port under the `usb` module and the active choice under "Preferred mixer audio
configuration".

A USB DAC connected while the PC starts is an output from the first boot (#317). `UsbAlsaManager` (frameworks/base)
heard of ALSA cards only from new `/dev/snd` nodes, so at boot it never saw the cards that were already there, and a
USB device whose card was missing at the moment it was reported (`pc-audio.sh` binds the sound cards again while it
moves the analog card to card 0) was dropped until a replug. Now it takes the existing nodes when it starts, pairs a
waiting USB device when its card appears, releases and pairs again a device whose card goes away and comes back (a
driver bound again, maybe with another card number), and on boot completed and each user switch sends AudioService
again a selected USB device the audio system does not list. `pc-audio.sh` no longer unbinds a USB card while it
moves the analog one, so the DAC keeps its number and its PCM. A DAC that probed before the PC's own cards took card 0,
and making room for the analog card unbound its control interface: the streaming interface stayed claimed by the
card that went away, the card that came back had a control and no PCM (`/proc/asound/pcm` without `01-00`), and the
audio policy refused the DAC (`APM failed to make available device ... error=1`) until a replug.
`kernel/modules.options` now loads `snd_usb_audio` with `index=-2` for each card, any free slot but card 0, so a USB
card never holds card 0; and when `pc-audio.sh` binds a USB microphone's card again (#141) it unbinds every interface
the driver holds first, so the new probe takes the streaming ones too.

## Ad blocking

Settings > Network & internet > Ad blocking blocks ad and tracker domains in every app, from the block lists you
add by URL (hosts files such as StevenBlack's, plain domain lists), minus your allowed domains, plus your own.
Lists update once a day and with Update now. The system app PcAdBlock downloads and merges them into a hosts
file, and a root init service binds it over `/system/etc/hosts`; the system resolver reads that file before
it asks any DNS server, so it also works with Private DNS on. It does not cover apps with their own DNS over
HTTPS (Chrome's Secure DNS, Firefox), a VPN that resolves names remotely, or per-app rules. The network manager
can add rules for every app in `/data/misc/pc-dnsfilter/app-rules.json`
(`{"version":1,"rules":[{"uid":-1,"domain":"example.com","action":"block"}]}`; rules for a single uid are ignored,
a hosts file cannot tell the apps apart). Details: packages/apps/PcAdBlock/README.md.

## Root access

Off by default. Settings > System > Root access (shown while Developer options are on) turns on `su` for apps; each
app then needs your approval in a prompt, remembered in the Root manager app, which also lists the apps that asked
and a log of root use. With the switch off there is no `su` on the device under any name or path a root detector
checks (the client is `/system_ext/bin/pcroot/pcroot-client`, on no PATH, and a root the person adds is not
shadowed); turning the switch on mounts it as `/vendor/xbin/su` and turning it off removes it, in every process,
without a reboot. Details: packages/apps/PcRoot/README.md.

KernelSU is on by default. Its module (`external/kernelsu`, our fork of tiann/KernelSU v3.3.2, built by
`kernel/build_kernelsu.sh` and signed with the builder's key like the other modules) is in every image as
`/vendor/lib/modules/kernelsu.ko`, and pc-init loads it on every start, also after an update of an older install (the
initrd comes with the update). It starts without it when the kernel command line has `pc.ksu=0` (the GRUB entry
"LineageOS (<place>), without KernelSU" in the install's more options submenu, or "LineageOS (without KernelSU)" on the
live ISO) or when Settings > System > KernelSU is off: that switch sets `persist.sys.pc.ksu`, and init
(`rootdir/pc-ksu.rc`) keeps `/metadata/pc-ksu.off` while it is off, which pc-init reads before Android starts.
20261221-1630's module killed init on Intel CPUs with IBT (11th generation and newer, #494): it called kernel functions
found through kallsyms by pointer, and IBT stops an indirect call that does not land on an ENDBR. Our fork calls them as
static calls (a6c89f64), and 20261222-0749 had KernelSU off by default meanwhile; a switch turned off there stays off. Install KernelSU's
manager (upstream's APK, v3.3.2 or newer) to grant root and add modules; without it no app gets root from KernelSU.
If a KernelSU module stops the start, start the entry without KernelSU and turn the switch off, or press the volume
down key three times or more while it starts (KernelSU's safe mode: modules off) and remove the module in the
manager. It is not built into the kernel because it patches the kernel's syscall path at load time, which takes back
a Spectre mitigation (branch history injection) while it is loaded.
With KernelSU running, pc-init sets `ro.pc.ksu=1` (in the ramdisk properties) and Settings hides Root access, so
only KernelSU asks for root; with the switch off, Root access is back after the restart.

## Desktop

On top of the base system, the desktop is made by `vendor/pc/ui` and the `pc` branches of frameworks/base
and Launcher3: a status bar with a media chip (an equalizer in the album's color and the title; a click
opens the Pulse media player, which the notifications shade shows too, not quick settings), a clipboard
history button and notification cards at the top end; a taskbar with All Apps panel; a desktop with icons,
files and apps dropped on it; the power button set in Settings > System > Power (sleep, power menu, shut down).
That choice is for the PC's own power button (ACPI, on an internal bus). A power key on a USB or Bluetooth keyboard
sleeps the PC instead of shutting it down or opening the power menu. As a general guard, a power key press less than
30 ms after the previous release of the same device is a bounce, so a burst counts as one press and never opens the
camera as a double tap (`PhoneWindowManager` and `GestureLauncherService` in our `frameworks/base`).
Some firmware sends the power button's press notification (0x80) from a wake GPE while the PC is awake: an AMD
desktop's `\_GPE._L19`, the PME of the bridge behind its USB controllers, sent three 0x80 and three 0x02 (wake)
notifications to `\_SB.PWRB` for each PME, so the ACPI Power Button reported three presses within 1 ms, and with the
power button set to shut down the PC turned itself off (#381). The kernel's ACPI button driver now reports a 0x80
50 ms later, and only when no 0x02 for the same button came in that moment; a real press sends 0x80 alone
(`kernel/patches/0057-*`, the kernel log says "status notification sent with a wake notification, not a press:
ignored").
On the Steam Deck LCD (DMI Valve Jupiter) the EC reports the power button through the AT keyboard, and the ACPI
Power Button (LNXPWRBN) reported the same press again about 40 ms after the release, so a short press slept the Deck
and opened the camera, and a long press opened the power menu and slept at once (#434). On PCs listed in
`dmi_keyboard_power_key` the ACPI power button sends no KEY_POWER; it still wakes the PC and turns the screen on
after a resume (`kernel/patches/0066-*`, the kernel log says "the keyboard reports the power button: no KEY_POWER
from ACPI"). The Steam Deck OLED (Galileo) is not listed until a log shows it has the same double report.
Settings > System > Keyboard has **Show on-screen keyboard**, which opens it even with a physical keyboard connected
(tablets with a detachable keyboard often report one that is not attached). On a tablet or detachable (SMBIOS chassis
30 and 32) it starts on (`rootdir/pc-tablet.sh`).
On a Surface Go, Go 2 or Go 3 (DMI product name) the firmware's PS/2 keyboard, which the machine does not have, is
released at boot (`rootdir/pc-tablet.sh`), so the on-screen keyboard opens by itself with the Type Cover off. On every
other PC the i8042 keyboard is left alone: it may be the real one.
With two or more keyboard languages on, the status bar shows the one in use (EN, PT, RU), next to the other
chips; Ctrl+Space and Ctrl+Shift+Space change it, and so does a click, which lists the languages with the current one
marked. In the Single bar it sits on the taskbar and the list opens above it.

A window whose app hides the system bars (a video's fullscreen button, a game, a remote desktop) fills the screen over
the bars, taskbar included (`DesktopImmersiveRequestRule`,
[#240](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/240), now without the game exception).
Full screen from the Immersive option of the header's layout menu, or F11 (the fullscreen key too), keeps every window
in its desk, also one whose app keeps its bars (a browser): the window fills the screen, the status bar and the
taskbar are hidden while it is on screen (`DesktopImmersiveBars`), and the taskbar lists the app as running when it
comes back at the bottom edge. It used to leave the desk for plain fullscreen, which dropped the header and the app from the taskbar
([#315](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/315)). The same option or F11 brings the
window back. A window capturing the keyboard keeps F11. In full screen the mouse resting at the top edge for half a
second reveals the bars and the window header (maximize button to leave, close), also with the Single bar, whose
status bar is at the bottom. The layout menu no longer shows the row of windowing mode icons under Immersive,
Maximize and Resize (`config_layoutMenuShowsWindowingPill`): they read as the icons of those options.
**Always on top**, in the window menu (the app name on the header) or with Win+Shift+T (the Keyboard shortcuts page
can move it, #376): the window stays above the other windows of its desk, still under the bars, the shade and popups, and
keeps it when moved, resized, minimized and restored or sent to another desk; the menu item shows a check while it is
on. Maximizing the window or taking it to full screen turns it off. WM core already keeps the always-on-top child tasks
of a desk above the others (`Task.getAdjustedChildPosition`); it now gives the focus to the window last brought to the
front under them (`Task.mPreferredTopFocusableChild`, the focus search in `DisplayContent`), and the surface of such a
window follows it to the minimization root, another desk or display (`Task.reparentSurfaceControl`).
For an app that asks for it right at launch (GameActivity or winit games), the request is reported to the desktop only
after the task's first window has drawn (`Task.fillTaskInfo`, `Task.onFirstWindowDrawn`), so the window is never
resized before its surface exists. Apps that exited in that gap now start
([#191](https://github.com/mateusseiboth/android_device_pc_x86_64/issues/191)).

## Single bar

Settings > System > Taskbar > Layout > Single bar (`Settings.Secure` `pc_single_bar`, 0 when unset) puts the PC's
two bars in one. The top status bar goes away (its window has no top inset) and the taskbar holds everything:
the 3 navigation buttons at the left end (Launcher3's `TaskbarNavLayoutter`) and, at the right end,
SystemUI's desktop status bar contents: activity, media and keyboard language chips, notifications, clipboard, status icons
and, last, the clock and date. That is a small SystemUI window at the bottom right, as tall as
`taskbar_frame_height`, over the taskbar. The shade (notifications and quick settings) opens above its button,
centered on it and kept on the screen, like the calendar and media popups (`PcSingleBar.findPanelAnchorPx`,
#346), in the dock too. Off, nothing changes.

In the Single bar the notifications bell and the status icons are one button (as in Windows 11): a click
opens the quick settings with the notifications stacked above them in the same column above the status icons, and a
click outside or on the button closes both. The bell's unread dot shows on that button. The two bars layout keeps
the bell and the status icons apart.

More options sit on the same page, Settings > System > Taskbar:

- **Classic layout** (`pc_classic_bar`, 0 when unset, only with the Single bar): the apps button and the app icons
  start at the left edge, like Windows 10, and Back, Home and Overview go to the right end, after the status
  contents. The status window leaves `PcBarSettings.CLASSIC_NAV_RESERVE_DP` free at the right edge for them.
  With gesture navigation there are no buttons, and the apps button and icons keep their place at the left
  (the status window goes to the right edge). The start menu (All Apps panel) opens at the left, above the apps
  button, and the button has its own icon (three dots and a magnifier, `ic_taskbar_all_apps_start`, tinted with the
  theme, inside its pill with room around it). The app icons are 22 dp with Google's Material look (`PcBar.MaterialTileLook`): a round state layer under the pointer, no tile behind the focused app, and a pill under the icon in the palette's primary color, short for an open app, long for the focused one, grey when minimized. In the notification center the Clear all button works in both bar layouts: on a wide screen
  the notification stack is never made untouchable when Quick Settings opens with it. A change in the width of the status contents lays the icons out again, it does not recreate the taskbar.
- **Dock mode** (`pc_bar_dock`, 0 when unset, two bars and Single bar, not the classic layout): the taskbar floats
  6 dp above the screen edge, centered and as wide as what it holds, and grows or shrinks with every app, status
  icon or badge. In the Single bar the dock holds the apps, the status area and Back, Home and Overview at its right
  end, with a line between them; with two bars it holds the apps, then the buttons. The launcher centers the group around the status
  width SystemUI reports (`pc_status_width_px`) and says where the status area ends (`Settings.System`
  `pc_dock_status_end_px`); the status window moves there.
- **Floating bar** (`pc_bar_floating`, 1 when unset, #315): the Single bar and the docks float 6 dp above the edge. Off puts
  them on the edge with no gap (no rounded corners or shadow either). **Attach to the edge when a window is maximized**
  (`pc_bar_attach_maximized`, 0 when unset, needs the floating bar): the floating bar slides onto the edge (220 ms, the gap, the
  corners, the shadow and the side inset close) while the focused freeform window of its display is maximized, and floats
  again when none is. "Maximized" is the shell's own test, `DesktopModeUtils.isTaskMaximized` (the task's bounds equal the
  display's stable bounds): `PcBarAttachReporter` in the window decoration view model writes `Settings.System`
  `pc_bar_attached` (`_<displayId>` for other displays) on every change of the focused task. With the option on, the
  desktop's maximize bounds (`DisplayLayout`) stop above the bar alone, and the taskbar reports the height without the gap
  to the apps (`PcBar.insetsReductionPx`), so a maximized window never leaves a gap or goes under the bar. The
  status window follows the same slide. SystemUI restarts on a change of either option.
- **Opaque when a window is maximized** (`pc_bar_opaque_maximized`, 0 when unset, needs Transparency and blur, as
  in dash-to-panel): while the focused window of a display is maximized (the same `pc_bar_attached` report, which
  `PcBarAttachReporter` writes while this option or the one above is on, followed live), the frosted taskbar in any
  layout and the two bars' top bar fade to their tone at full opacity (220 ms, Launcher3's `PcBar.animateOpacity`,
  SystemUI's `rememberTopBarGlassColor`), and back when none is. The taskbar is made again on a change of the option.
- **Clock before the network icon** (`pc_clock_before_status`, 0 when unset, Single bar and Classic layout): the
  clock moves to the left of the status icons, so the status area reads clipboard, clock, network, notifications bell.
  SystemUI follows it live (`PcBarSettings.clockBeforeStatus`). Settings > System > Taskbar > Status area.
- **Taskbar size** (`pc_taskbar_size`, 0 when unset, #248): 0 Small (1x), 1 Medium (1.25x), 2 Large (1.5x); the labels
  were Normal, Large and Larger before #346, the stored values did not change. Launcher3's `PcBar` scales the bar's
  height, the app tiles and icons, the Start button, the divider and the navigation buttons (`PcBarSize` holds the
  size to factor table); SystemUI's `PcBarSettings` scales the single bar's status window and its contents, and
  `DisplayLayout` the taskbar height that maximized apps stop above. The taskbar is made again on a change, SystemUI
  restarts like it does for the layout. The gap under a floating bar and the bar's side margins stay the same.
  Settings > System > Taskbar.
- **Separate panels** (`pc_separate_shade`, 0 when unset, Single bar and Classic layout): the status icons open
  the quick settings panel and the bell opens the notifications panel, each alone and highlighting only its own
  button, instead of one column of both from either button (`PcMergedShadeStartable` and the stacking in
  `OverlayShade` are off). Each panel opens above its own button. Meant for small screens, where the combined column does not fit. SystemUI restarts on a
  change, like it does for the layout. Settings > System > Taskbar.
- **Media player on the bar** (`pc_media_chip`, 1 when unset): off hides the media chip and its popup.
- **Auto hide the taskbar** (`pc_taskbar_autohide`) and **Auto hide the top bar** (`pc_top_bar_autohide`), each 0
  when unset (#313): two switches, so the top bar can stay while the taskbar hides, or the other way round. A hidden
  bar lets apps (maximized and fullscreen windows too) use its space: it provides no inset (the taskbar reports 0 to
  `TaskbarInsetsController`, the top bar provides no status bar inset) and `DisplayLayout` leaves only that bar out
  of the desktop's maximize bounds. While hidden, the bar's window is a 4 dp strip at the screen's edge: the pointer
  reaching it, or a touch on it, shows the bar over the apps, without pushing them. It hides 0.6 s after the pointer
  leaves, or 4 s after a touch, and stays while a popup, a drag or the app list is open. With the dock the bar hides
  when the pointer is on the empty sides of its row, not only when it leaves the window (`PcBar.isOverBar`). The
  Single bar and Classic layouts have no top bar: the taskbar switch hides the whole bar, SystemUI's status window
  following the taskbar through `Settings.System` `pc_bar_revealed` while it is attached, and Settings hides the top
  bar switch. The taskbar's hide button (`pc_bar_hide_button`) writes `pc_taskbar_autohide`. Both replace
  `pc_bar_autohide`: `SettingsProvider` (database version 239) copies its value to both once, and keeps it. SystemUI
  restarts when the top bar's changes; the taskbar's is followed live (`PcSingleBarTaskbarStartable`, the shell's
  `DisplayController`), since a restart showed the lock screen on every click of the hide button (#298). A user
  switch to someone with another value still restarts it. Windows already maximized follow too: when only the bottom
  of the stable bounds moves, `DesktopDisplayEventHandler` gives the new bounds to the resizable windows maximized to
  the old ones (#387). `PcBarCrashGuard` turns both off. Same screen as the layout (Settings > System > Taskbar).
- **Top bar opacity** (`pc_top_bar_opacity`, Settings.Secure, 0 to 100, unset keeps today's look, #577): a slider
  under Transparency and blur for the top bar of the two bars layout. 0 is a clear bar with no blur, 100 is solid,
  in between the bar takes the palette tone at that opacity and is blurred only when Transparency and blur is on.
  From 50% up the bar contents follow the theme, below it they follow what is behind the bar. Opaque when a window
  is maximized still turns the bar solid, which gives the dynamic mode of Dash to Dock.
- **Transparency and blur** (`pc_ui_blur`, 1 when unset, #248): the taskbar, the top bar, the shade panels, the app
  library, the top bar's calendar and media popups and the clipboard panel (PcClipboard, #346) are frosted, a
  translucent tone of the wallpaper palette (secondary, `system_accent2_50` at 60% on the bars and 70% on the panels
  in light, `system_accent2_900` at 55% and 65% in dark) with only the screen behind each of them blurred (48 dp): a
  blur region of the window (`BackgroundBlurDrawable`), never the whole screen, and the panels stay interactive. The
  lines and pills on a frosted bar are the text color, see through; the bar contents follow the theme. Opening the
  shade no longer blurs and veils the whole screen on a PC (`isBlurredWallpaperOnShadeSupported` is false, no overlay
  scrim). Off, everything is opaque as before. It needs `ro.surface_flinger.supports_background_blur=1` (`device.mk`);
  Reduce blur effects (`disable_window_blurs`), battery saver and the thermal state pause it
  (`CrossWindowBlurListeners`). SystemUI (`PcBarSettings.glass`, `WindowRootViewBlurRepository`) and the launcher
  (`Modules.provideWindowBlurState`) follow it live; the taskbar is made again when it changes. Overview and folders
  follow the launcher's blur state too.
- **Swipe down from the top edge** (touch, #243): with the Single bar and the classic layout there is no status bar on
  top; the launcher forwards a swipe that starts at the top edge to SystemUI, which opens the notifications from
  the start side and Quick Settings from the end side (`config_invocationGestureSplitRatio`, as the two bars' status
  bar). `LauncherProxyService` moves the gesture up to the top edge and sets the expansion intent from its x.

**Look of the bars.** Frosted with Transparency and blur (above), else solid surfaces in the theme's colors (light or
dark with the system). The Single bar floats 6 dp above the bottom edge, 10 dp from the sides, 56 dp tall with 16 dp corners and a
short shadow: Back, Home and Overview in one pill at the left; the Start button (`ic_taskbar_all_apps_start`, a 22 dp
glyph on a rounded pill that takes the palette's accent container while the app list is open) and the apps at the center (30 dp icons in 46 dp buttons, the 3 buttons too, all on one center line:
an open app has a short grey mark, the focused one a tile and a long mark in the accent color); the status icons in a
pill, the time over the date and the notifications button with a count badge at the right. With two bars the top bar
is solid, its items where they were (the status icons in a pill), and the taskbar (52 dp, edge to edge) has the apps
at the center and the buttons at the right. The classic layout is 50 dp, edge to edge.

Changing the layout restarts SystemUI and recreates the taskbar (both read the setting when they start), so the
change is live after a moment. The window manager removes the desks (root tasks of the shell) with the
process. Before it ends, SystemUI moves the open windows out of the desks (`PcSingleBarRestartStartable`), and the
new shell puts them back on its desk (`DesktopTasksController.adoptParkedDesktopTasks`): the apps stay open and the
taskbar brings them up with one click. The sizes and colors live in
Launcher3's `taskbar/pc/PcBar.kt` and SystemUI's `desktop/PcBarSettings.kt` and `PcBarColors.kt`; the taskbar
reserves the bar and its gap (`DisplayLayout` uses the same height for the desktop's maximize bounds).

The notifications in that panel never fade out as the quick settings expand: in the shade's dual mode AOSP fades
them on a narrow screen, where the quick settings cover them, but on a wide screen (smallest width 600 dp or more)
both are shown at once and the fade left an empty card (#182, frameworks/base `SharedNotificationContainerViewModel`).

**Pointer style and the Trash icon** (#165). Settings > System > Touchpad & mouse > Mouse > **Pointer style**
(`Settings.Secure` `pc_pointer_style`, 0 when unset): 0 default (black), 1 default white, 2 with tail (the arrow
with a tail, as on Googlebook), 3 with tail white. It is the framework's vector pointer set
(`enable_vector_cursor_a11y_settings`, on in this tree): `InputSettingsObserver` hands the value to
`PointerIconCache`, which loads the pointers with the white colors (`PointerIconVectorStylePcWhite`: white fill,
black outline, only while the accessibility fill and stroke colors are the defaults, so the colors the person
chose there still win) and the arrow of `pointer_arrow_tailed_vector_icon` (`VectorPointerTailed`; the hand, text,
resize and the other pointers keep their shapes and take the white colors), then asks the input reader to reload
them: the change is live. Linux apps of the Terminal show the same pointer: PcWayland offers `wp_cursor_shape_v1`
and shows Android's pointer of the shape the app asks for (GTK 4 and Qt 6 use it); an app that draws its own
cursor image (GTK 3 and older) still shows that image. The desktop's Trash icon (the Files app's `ic_trash`) is a
light gray symbolic trash can with no background, like the minimal folder icons.

Settings > System > Status bar (LineageParts) hides the options the desktop bars ignore: clock position, the
clock's auto hide, quick pulldown, the brightness slider's show and position, and the network traffic position
(`patches/packages/apps/LineageParts`).

**System font.** Settings > Display > **Font** sets the font of the system UI and the apps: Default (Roboto in
apps, Google Sans Flex in the bars), Roboto, Google Sans Flex, Roboto Flex, Source Sans Pro, Noto Serif, Lato,
Rubik and Comfortaa (OFL; Lato and Rubik come from `external/google-fonts`, Comfortaa is `fonts/Comfortaa-VariableFont_wght.ttf`, both added by `device.mk`), or **Add font**, a TTF or
OTF file the person picks. It goes through the platform's updatable fonts (`FontManager.updateFontFamily`): the
chosen family replaces the named families `sans-serif` (the apps' default) and `google-sans*` / `variable-*`
(SystemUI's text). A variable font gets weights 100 to 900, and italics from its `ital` or `slnt` axis; a static
file is one style and the others are synthesized. Our frameworks/base `FontManagerService` takes font files
without a signature from the system uid (Settings) only, lets a named family point at a preinstalled font by
PostScript name, and drops a family's update for the PostScript name `pc.reset-named-family` (Default). Files not
in the system's font map (Lato, Rubik, Comfortaa, added fonts) are copied to `/data/fonts`, sealed with fs-verity
when `/data` has it (the installer's `data.img` does). A `userdata/` folder on ext4 without the `verity` feature
and the live ISO (RAM) have none: the fonts of the system uid are kept there without it, and only they. New apps start with the new font;
SystemUI restarts itself (`Settings.Global` `pc_system_font`, `PcSingleBarRestartStartable`), Settings restarts
the home app, and apps already open change when they are opened again. Only an admin user changes it; it is
the device's, for every user. `adb shell cmd font clear` removes every font update (Settings keeps showing the last
choice until another one is picked).

**Scale and resolution.** Settings > Display > **Scale** sets how big the interface is, as on a desktop: Automatic,
100%, 125%, 150%, 175% or 200%. 100% is 160 dpi (what `init.pc.rc` gives a PC, or `androidboot.lcd_density=N`), each
step adds 25% (200, 240, 280 and 320 dpi). Automatic takes the step closest to the monitor's physical dpi (a 14"
1080p laptop gets 100%, a 14" 4K gets 200%). It sets the forced density of the internal display
(`DisplayDensityConfiguration`, `Settings.Secure` `pc_display_scale` remembers Automatic); "Display size & text"
still fine-tunes from there. Settings > Display > **Resolution** lists every resolution the monitor offers
(the modes `drm_hwcomposer` reads from the DRM connector, one per resolution, keeping the current refresh rate) and
applies the pick with `DisplayManager.setUserPreferredDisplayMode`, kept across restarts. The row is hidden when the
screen offers one resolution. Both act on the internal (default) display. Settings holds
`MODIFY_USER_PREFERRED_DISPLAY_MODE` through its system uid.

**Refresh rate follows the content on AMD panels.** `kernel/modules.options` loads amdgpu with `freesync_video=1`:
a screen with a variable refresh range also lists the usual video rates under its top one (those of 24, 25, 30, 48,
50, 60, 72, 96 and 120 Hz inside the range), made from the top mode with a longer vertical blank, and amdgpu switches between
them without a modeset. `drm_hwcomposer` test-commits every mode of the built-in panel against the active one without
allowing a modeset (`SetConfigGroupsForActiveConfig`), and the modes that pass share its config group, so
SurfaceFlinger can lower the panel's refresh to the frame rate of what is on screen, a video for example. Without
the option no mode passed, since amdgpu needs a full modeset for any other mode, and the ROG Flow Z13's panel
stayed at 180 Hz (#351). There is no cap: Settings > Display > **Refresh rate** sets the minimum and peak rate to the
pick, which still decides. External monitors get the extra rates in that list too, but their modes stay in groups of
their own, so they never switch by themselves.

**Variable refresh rate** (#351). On a screen that can vary its refresh (the connector's `vrr_capable`, read again at
every mode set and screen on because it comes from the EDID of what is plugged in), `drm_hwcomposer` sets the CRTC's `VRR_ENABLED`
while the mode is the fastest of its resolution: SurfaceFlinger has no rate to keep then, and the panel refreshes
when a frame is ready, down to the bottom of its range when nothing changes (48 to 180 Hz on the ROG Flow Z13). A slower
mode is one SurfaceFlinger picked for a video's frame rate, one of the `freesync_video` modes above: `VRR_ENABLED` goes
off in the same commit and the mode keeps its exact rate. The property is set only when it changes. Off for good with
`persist.sys.pc.display.vrr=false` (the switch in Settings > Display, set by Settings through
`pc_display_settings_prop`), or for a test with `setprop vendor.hwc.drm.vrr 0` (read every frame, `1` forces it on
where the screen allows it, an empty value goes back). SurfaceFlinger still sees fixed modes: the HWC3 `vrrConfig`
(frame rate categories instead of mode switches) is a later step. `VRR_ENABLED` is never on in a commit that sets a
mode or turns the screen on or off: it goes off in a commit of its own while the screen is still lit, and the first frame
after turns it back on (#486). amdgpu takes its vblank reference and holds Panel Replay off only when VRR goes from off
to on on a lit screen, so VRR kept on across a suspend came back without them, and the panel lagged. The bottom of the
range needs nothing from Android: amdgpu caps the vertical blank at the slowest rate of the range and repeats frames below it.

## To do

Not started, in rough order:

- **Battery temperature and cycle count** in the health HAL (`health/`), for batteries that report them in
  other files.
- **Panel self refresh state**: i915 reports it only in debugfs, which apps cannot read.
- **Sound from Steam games** in PcWayland (see its README).

## Tree

| Path | What |
|---|---|
| `kernel/` | kernel config fragments, `fetch_microcode.sh` (CPU microcode for the early loader), our kernel patches (`patches/`, and `patches-on-surface/` for files the linux-surface series adds), `kconfig.py` (merge/check against android-base.config), build and firmware scripts |
| `initrd/` | `pc_init.c`, the initrd's `/init` |
| `iso/` | `build_iso.py`: live ISO (BIOS and UEFI with Secure Boot); also builds the installed system's GRUB (`grubx64.efi`, and `grub-pc/` for BIOS) |
| `secureboot/` | `make_keys.sh` (your key pair), `fetch_shim.sh` (Fedora's shim), `secureboot.py` (key and shim lookup, SBAT, layout), `sb_boot_test.py` (QEMU check) |
| `vulkan/` | `vulkan.pc`: picks the Mesa Vulkan driver from the GPU's DRM driver (Intel: anv Gen9+, hasvk Gen7/8, none Gen6-; NVIDIA: NVK from Turing, none before; virtio-gpu: Venus when the host has it); `pc-vulkan-probe`: the same lookup, for the Vulkan features at boot |
| `gles/` | `pc-gles-probe`: the highest OpenGL ES version the GPU's Mesa driver runs, for `ro.opengles.version` at boot (`rootdir/pc-opengles.sh`) |
| `gbm_mesa_wrapper/` | builds minigbm's wrapper around Mesa's GBM |
| `rootdir/` | `init.pc.rc`, `ueventd.rc`, fstab and the boot scripts (`pc-drivers`, `pc-gpu-power`, `pc-opengles`, `pc-modprobe`, `pc-audio`, `pc-wakeup`, `pc-bootlog`) |
| `terminal/` | KVM detection (`pc-hypervisor.sh`) and default permissions for the AVF terminal |
| `sensors/`, `lights/` | the sensors HAL (IIO accelerometer, gyroscope, magnetometer, rotation vector and light sensor) and the backlight HAL |
| `codec2/` | hardware video: `bridge/` (cros-codecs' VA-API decoders behind a C interface), `encoder/` (H.264 on libva) and `service/`, the Codec2 HAL on top of both. `pc_vadec_try` and `pc_vaenc_try` try a driver without it; `tools/av1-check/` is the AV1 check kit of #472: `pc-av1-check.sh` runs `pc_vadec_try` (the VA driver's read, and with `gl` the GPU's read through an EGL dmabuf import) and `pc_av1_bq_try` (system_ext, the Codec2 decoder into an AImageReader as Chrome does) over a few streams and says which step corrupts the picture. The kit's own copies of the two tools (`bin/` beside the script) go first when they start, `pc_vadec_try` from `/data/local/tests/vendor`, which the linker treats as a vendor directory, so it finds `libpc_vadec.so` (from the kit folder it did not start, kit 4); a tool that decodes nothing leaves its step not judged instead of failing it. `pc_av1_bq_try` starts a binder thread pool, without which the Codec2 HAL's frames never reached it. Its `vk` mode (kit 6, #472, #550) reads each image as Chrome's GPU process does on Vulkan: the AHardwareBuffer imported with `VK_ANDROID_external_memory_android_hardware_buffer`, sampled through a `VkSamplerYcbcrConversion` with the identity model and put back together as I420, so it compares with the reference MD5s; `--vkinfo` prints the Vulkan device. The script ends by collecting the Vulkan device, the decoder's gralloc layout lines, Mesa's messages and Chrome's GPU lines, and its last four lines are one per step (va, gl, bq, vk) |
| `touch/` | `pc-iptsd`: iptsd for Surface touch screens and pens |
| `patches/` | fixes for projects we do not fork, applied by `apply.sh` |
| `addons/` | `make_addon.py`, the add-on zips (no Google services, Google's apps) |
| `docs/` | `UPDATES.md` (update and patch format) and the screenshots |
| `bootlog/` | `pc-bootlog`, the boot animation that shows the live log |
| `power/` | `android.hardware.power-service.pc`, the Power HAL (profiles, battery tuning, charge limit) |
| `modem/` | `pc-modemd` (the WWAN modem's daemon: MBIM data session, GNSS strategies), `android.hardware.gnss-service.pc` (the GNSS HAL) and `PcModem` (the app that gives Android the modem's network) |
| `kernel/build_wl.sh` | builds Broadcom's `wl` against the kernel and installs it, signed, with the in-tree modules |
| `kernel/build_facetimehd.sh` | clones patjak's `facetimehd` at a pinned commit, builds it against the kernel and installs it, signed, with the in-tree modules |
| `kernel/build_vd55g0.sh` | clones ST's `vd55g0` driver (the Surface Pro 9 IR camera) from our fork at a pinned commit, builds it against the kernel and installs it, signed, with the in-tree modules |
| `kernel/build_kernelsu.sh` | builds KernelSU's module from `external/kernelsu` against the kernel and installs it, signed, with the in-tree modules (`KERNEL_KSU=0` leaves it out); `kernel/patches/0069` exports what it calls |
| `audio/`, `wifi/`, `camera/` | HAL configuration; `wifi/pc-radios.sh` turns Wi-Fi back on when a laptop's Wi-Fi key lifts the radio's hardware block (Android does not follow rfkill); `wifi/pc-radio-keys` sends the airplane mode, Wi-Fi and Bluetooth keys to Android's switches instead of rfkill-input |
| `keyboard/` | the AT keyboard's IDC, and `pc-keymap`, which names a laptop's extra keys from systemd's keyboard hwdb (`60-keyboard.hwdb`, LGPL-2.1-or-later, `NOTICE.md`) and our own records for machines it does not list (`61-pc-keyboard.hwdb`) |
| `sepolicy/` | vendor policy, and system_ext policy in `sepolicy/public` and `sepolicy/private` (SELinux is permissive while it is completed) |
| `health/` | `android.hardware.health-service.pc`, the health HAL (see Battery) |
| `browser/` | `fetch_chromium.sh` and `chromium.mk`, the default browser (see Default browser) |
| `a11y/` | `fetch_a11y.sh`, `a11y.mk` and `pc-espeak-voices.sh`: BackTalk and eSpeak NG (see Screen reader and speech engine) |
| `editions/` | the overlays, overlay configs, preferred apps and `PcPreferredApps` that differ between the microG and the Google apps edition |
| `ndk-translation-fixes/` | the byte patches for libndk_translation (see ARM apps) |
| `usbmodeswitch/` | `pc-usb-modeswitch`, which takes USB Wi-Fi dongles out of their driver CD mode |
| `waydroid_x86_64/` | the board files of the `lineage_waydroid_x86_64` target (see Waydroid images) |

Tests: `python3 -m unittest` in `kernel/`, `initrd/`, `iso/`, `secureboot/`, `vulkan/`, `terminal/`, `bootlog/`, `touch/`, `rootdir/`, `addons/` and `waydroid_x86_64/`, and `test_local_manifest.py` at the root; `secureboot/sb_boot_test.py` boots an ISO in QEMU.

## Trying it in a VM

`iso/run_vm.sh` boots `out/lineage-pc.iso` in QEMU/KVM like a PC: UEFI firmware, the GRUB menu, the
live system, a `virtio-vga-gl` screen (virgl) at 1920x1080 in an SDL window, USB keyboard and mouse,
and user networking. Click in the window to use the mouse; Ctrl+Alt+G gives it back.

```sh
device/pc/pc_x86_64/iso/run_vm.sh --direct        # QEMU loads the ISO's kernel itself (no firmware, no GRUB)
device/pc/pc_x86_64/iso/run_vm.sh                 # live, nothing kept
device/pc/pc_x86_64/iso/run_vm.sh --disk          # plus a 64 GB SATA disk (out/vm/disk.qcow2: GPT, EFI partition, ext4)
device/pc/pc_x86_64/iso/run_vm.sh --disk --no-iso # the installed system
device/pc/pc_x86_64/iso/run_vm.sh --res 1366x768 --bios
device/pc/pc_x86_64/iso/run_vm.sh --tablet        # QEMU usb-tablet: absolute coordinates, as a touch screen
device/pc/pc_x86_64/iso/run_vm.sh --virtio-tablet # virtio-tablet-pci: absolute coordinates, as a touch screen
```

The mouse is relative (`usb-mouse`) unless `--tablet` or `--virtio-tablet` starts QEMU with its
absolute pointing device instead. Both tablets are touch screens here (`touch/idc/QEMU_Tablet.idc`,
our frameworks/native fork, 4bcd92a7d8): a click is a touch down at the pointer's absolute position, a drag moves
it, and a release lifts it. Android draws no cursor for a touch screen, so these two options pass
`show-cursor=on` to QEMU's display; without it a tablet is blind clicking (QEMU 10 dropped the old
`-show-cursor` option, use the display suboption). VMware's VMMouse is the same kind of absolute device without
`BTN_TOUCH`; `pc-drivers.sh` switches it back to plain PS/2 at boot, so VMware hands over a relative
mouse with the VM's default settings (click into the window to capture it, Ctrl+Alt releases it). On VMware,
turn on "Accelerate 3D graphics": vmwgfx and Mesa's svga driver show the desktop with the RGBA
fixes in `kernel/patches/0004`, `0005` and external/mesa3d 879d8ce29. VirtualBox needs VMSVGA with 3D acceleration. QEMU's virtio-gpu does not come back from suspend:
the VM has no S3/S4, and Android keeps the screen on when it finds the CPU's hypervisor flag.

## ARM apps

Apps that only ship ARM code run through Google's libndk_translation native bridge (Berberis; arm64 only:
Android 17 is 64-bit). It is proprietary, so it is not in the tree: `device.mk` inherits
`vendor/pc-ndk-local/ndk_translation.mk` only when that local-only folder exists, and the builder makes it
from the Android 17 emulator image (`system-images;android-37.0;google_apis;x86_64`). A local
`vendor/gbos-local/BoardConfigLocal.mk` (also optional, included by `BoardConfig.mk`) sets
`TARGET_NATIVE_BRIDGE_ABI := arm64-v8a` when the translation is there, which adds `arm64-v8a` after `x86_64`
in the `ro.product.cpu.abilist*` properties. ARM executables run through binfmt_misc
(`CONFIG_BINFMT_MISC=y`). Never publish these folders.

**32-bit ARM apps** (`armeabi-v7a`, `armeabi`) run through Intel Houdini 14 (`14.0.0_y.GoogleGame_com1.3`, the
build of Google Play Games for PC), taken from the `14.0` folder of
[SGNight/Arm-NativeBridge](https://github.com/SGNight/Arm-NativeBridge) (commit `01df305`), which took it from
supremegamers' `vendor_intel_proprietary_houdini` (`hpe-14`). Only its 32-bit half is used; arm64 stays on
libndk_translation. The local `vendor/pc-ndk-local/houdini/houdini.mk`, included by `ndk_translation.mk`,
installs the stock `libhoudini.so` as `/system/lib/libndk_translation.so` (one bridge name serves both
zygotes), its guest libraries in `/system/lib/arm`, and its runner as the interpreter of the `arm_exe`/`arm_dyn`
binfmt_misc handlers; it sets `ro.dalvik.vm.isa.arm=x86` and `ndk_translation.mk` adds `armeabi-v7a,armeabi`
after the native ABIs. Houdini dlopens its x86 helper `/system/lib/arm/libtcb.so` by full path, so
`patches/system/linkerconfig` permits `/system/${LIB}/arm` in the system namespace (the same source builds
the `linkerconfig` of the runtime APEX that init runs). The build stops when a Houdini file is missing, so
an image never announces the 32-bit ARM ABIs without the bridge behind them. Houdini is Intel's proprietary
binary; its source repository ships it without a license file or redistribution terms, so it is never put in
git and stays in the local-only folder, like libndk_translation.

**ARM libraries are always extracted** (#586). `NativeLibraryHelper` in frameworks/base extracts the libraries
of an app installed for a translated ABI (one where `ro.dalvik.vm.isa.<isa>` is set) into `nativeLibraryDir`, even
when the app ships `extractNativeLibs=false`. Loaders bundled in apps, like the SoLoader of older React Native
releases, look inside the APK under the first entry of `Build.SUPPORTED_ABIS` (`x86_64`) and missed the ARM
libraries (Galactic Empire: `couldn't find DSO to load: libreactnative.so`). Native ABIs still load from the APK.
It applies when the app is installed or updated.

**The CPU list ARM apps see** (#402). Both translators answer `/proc/cpuinfo` with a fixed file:
`/system/etc/berberis/cpuinfo.arm64.txt` (2 CPUs) for arm64 and Houdini's `/system/lib/arm/cpuinfo` (4 CPUs) for
32-bit ARM. `/sys/devices/system/cpu` is not translated, so apps see every real CPU there. The cpuinfo library that
TensorFlow Lite, LiteRT and XNNPack use reads both, and when CPUs in sysfs are missing from `/proc/cpuinfo` it counts
no L2 cache and then writes one: TikTok crashed with a NULL write in `cpuinfo_arm_linux_init` a few seconds after
start. `rootdir/pc-arm-cpuinfo.sh` (domain `pc_arm_cpuinfo`, `sepolicy/private`) writes both files again at
`post-fs-data` into `/dev/pc-arm-cpuinfo`, with the CPUs of `/sys/devices/system/cpu/present`, each entry a copy of
the file's first one with its CPU number, and the file's header and footer kept; `pc-arm-cpuinfo.rc` then binds them
over the originals, before zygote starts. Both are installed only when `vendor/pc-ndk-local` is there. To check on
a running system: `adb shell grep -c ^processor /system/etc/berberis/cpuinfo.arm64.txt` gives the PC's CPU count.

**Translation mode** (#119, #601, #505). The arm64 translator runs in its default `two-gear` mode: code is
translated quickly on its first run and optimized again once it is hot. `init.pc.rc` no longer sets
`berberis.mode=heavy-optimize`, which optimized every piece of code before its first run: Chromium based
browsers (Quetta, Titanium) spent over 5 s at a time in `HeavyOptimizeRegion` on their main thread and were
reported as not responding. The translator maps all of its code with `MAP_32BIT`, which the kernel kept in the
1 GB between 1 GB and 2 GB, and the two copies of hot code filled it in Call of Duty Mobile (#119,
`mmap_posix.cc:128: CHECK failed`). `kernel/patches/0103` starts that window at 256 MB, so the translator gets
1.75 GB and its code still lands below 2 GB. To try another mode until the next restart:
`su -c 'setprop berberis.mode heavy-optimize'` and restart the app (an unknown mode name aborts every ARM app).

**Fixes to libndk_translation 37.2 r08** (`ndk-translation-fixes/`). The folder holds byte patches for five
bugs in the translator. The first two crashed WordCraft at start, the third aborted Where Winds Meet after
hours of play (#526), the fourth sent arm64 seccomp filters (Chromium's renderer sandbox) to the host kernel (#601),
the fifth killed every renderer of arm64 Chromium browsers such as Vivaldi, Edge and Quetta (#601, #505):

1. The JNI and proxy trampolines leave the old `JNIEnv*` in the high bits of `x0` after a `jboolean`, `jbyte`,
   `jchar` or `jshort` result. Rust's `jni` crate then panics with `Expected an exception after ExceptionCheck`.
2. The heavy optimizer folds a 32-bit `lsr`/`ubfx` of a constant without truncating the constant first.
   `mov x9, #0xffffffff00000000; lsr w0, w9, #5` gives `0xf8000000`.
3. A child made by arm64 `vfork()` (`popen`, `posix_spawn`) stays in the guest thread table after its `execve`.
   When the kernel reuses its pid for a new thread of the app, the app aborts with
   `guest_thread_map.cc:48: CHECK failed: result.second`.
4. Guest `seccomp()` and `prctl(PR_SET_SECCOMP)` reach the host with the guest's arm64 BPF filter, which kills
   the process on x86_64. Both now fail with `EINVAL`, like a kernel without seccomp, so Chromium's renderer
   runs without seccomp-bpf instead of trapping on every syscall.
5. The translator wraps the host JNI function table only once per process. An app zygote wraps zygote's
   `JNI<true>` table in its preload, and the renderers it forks move to `JNI<false>`, so their first JNI call
   (`NewStringUTF`) dies in `HandleNoExec`. It now wraps again whenever the table changes.

`python3 ndk-translation-fixes/apply_ndk_fixes.py vendor/pc-ndk-local` patches the local folder:

- it only acts on the original 37.2 r08 files and does nothing when they are already patched;
- a library patched by an older table is patched again from its kept original;
- it keeps the originals as `<library>.orig-37.2r08` outside `system/`.

Its README lists every patched offset with its old and new bytes.

**Old apps** that target an SDK below 24 install only after the user turns on **Settings > System > Install
old apps** (off by default). The switch writes `Settings.Global` `pc_allow_old_apps` (Settings `pc`,
`PcAllowOldAppsPreferenceController` in `BootLogPreferenceController.kt`), and the package manager (`InstallPackageHelper`, frameworks/base `pc`)
reads it at each install and then skips the low target SDK block, as
`adb install --bypass-low-target-sdk-block` does. It stays off by default because Android blocks those apps
on purpose: they escape the newer permission and privacy rules. Some old 32-bit ARM apps are only available
that way: the Eloquence TTS engine (targetSdk 19) failed with `INSTALL_FAILED_DEPRECATED_SDK_VERSION` (#208).
From adb: `adb shell settings put global pc_allow_old_apps 1`.

The same switch lets **32-bit ARM libraries with text relocations** (`TEXTREL`) load. Houdini's ARM linker
asks the host linker for the app's target SDK and refuses them from 23 on (`has text relocations`), which
stopped a copy of Eloquence repackaged to targetSdk 30. With the switch on, `ProcessList` (frameworks/base
`pc`) gives each 32-bit ARM app that targets 23 or later the `Zygote.ALLOW_TEXT_RELOCATIONS` runtime flag
(logged as `ARM libraries with text relocations allowed`); the zygote child then tells the linker target
SDK 22 (`android_set_application_target_sdk_version`) before the native bridge starts and again after
`RuntimeInit` sets the real target. ART keeps the app's real target SDK, so hidden API and compatibility
rules do not change, and x86, x86_64 and arm64 processes never get the flag. The setting is read when the
app starts: force stop a running app after turning it on. Under an enforcing SELinux policy an app that
targets 29 or later has no `execmod`, which text relocations may need; the policy is permissive for now.

## Google services

The public build has microG (GmsCore, GsfProxy, FakeStore) and F-Droid from
[LineageOS for microG's vendor/partner_gms](https://github.com/lineageos4microg/android_vendor_partner_gms);
its `vendorsetup.sh` downloads the APKs and checks their signatures. LineageOS 24 lets only microG's
GmsCore spoof Google's signature (`MicrogUtils`). SafetyNet and DroidGuard are on from the start
(`patches/vendor/partner_gms/0001`): with them off, YouTube's playback check failed and videos stopped after
60 seconds. Passkeys on another device (QR code and Bluetooth) work: the framework overlay names Google Play
services' `RemoteService` as Credential Manager's hybrid service (microG declares one with the same name), #91.

**Google apps edition.** A builder with the files can build with Google's apps instead: the optional,
local-only `vendor/gbos-local` (made by the builder from a GoogleBook OS image they own, never published)
adds Google's services, Play Store and the rest when the build runs with `WITH_GMS=true`.
`lineage_pc_x86_64.mk` then skips microG, as the package names are the same. Without the folder or the
flag, nothing changes.

**Google apps as an add-on (one ISO, one OTA).** There is one ISO, `lineage-pc-combined-<stamp>.iso`, with microG built
in. The Google services are an add-on, `google-apps`, added from System updates (Add-ons) like the Chrome add-on, or
from the first start setup's page. 20261216-1607 was the last release with a Google apps OTA; since then there is one
OTA, the microG system, for every install: on a Google apps edition install the System updates app downloads that OTA together with the
`google-apps` add-on made for the same build and applies both at once, so the first start of the new system already
has Google Play services, the Play Store, Chrome and the Google apps, with the same Google device ID and Play Store data
(docs/UPDATES.md, "One update for every edition"). `make_addon.py google-apps --from DIR --version V --build B -o ZIP` makes it
from the same reference folder as the Google apps edition (`GOOGLE_REF`, `~/android/gbos-ref`). It holds everything the
Google apps edition has beyond microG, so the ISO plus the add-on is the Google apps edition: Chrome and its
library, Google's Android System WebView, the Google Play services APEX, the Services Framework, the Play Store, ConfigUpdater, the Googlebook's apps
(Camera, Photos, Clock, Calendar, Calculator, Text, Viewer, Gboard, TalkBack, Google's voice), the edition overlay
config, and their permission files: the privileged allowlists (`privapp-permissions-google-p.xml`, `-se.xml`, the
Clock's and Gboard's, without which a priv-app stops system_server at boot, the 20261209-1019 boot loop), split
permissions, sysconfig, default permissions and preferred apps (`GOOGLE_APPS_DESTS`). It hides `GOOGLE_APPS_HIDDEN` with whiteouts: microG (same
package names, so signature spoofing has nothing to spoof), our Chromium, and the open apps the Googlebook's replace
(Aperture, Text, Calculator, Clock, Etar, Glimpse, PcViewer, LatinIME, BackTalk, eSpeak). Chrome also has its own add-on `chrome`,
for microG users who want only the browser, and the WebView its own add-on `webview` (below); neither stacks with
`google-apps`: pc-installd removes the `chrome` and `webview` add-ons in the same apply that installs `google-apps`,
refuses them (`addon_included`) while `google-apps` is in, and the System updates list does not offer them then.
Removing `google-apps` later takes Chrome and the WebView with it and does not bring those add-ons back: they show up in
the list again as add-ons to add.

**Google's WebView (#584).** `make_addon.py webview --from DIR --version V -o ZIP` makes the `webview` add-on from the
same reference folder: `product/app/WebViewGoogle/WebViewGoogle.apk` of the Googlebook image (`WEBVIEW_FILES`, also part
of `google-apps`), with the APK's versionName as V. It hides nothing, so microG keeps working. The Googlebook's WebView
is the standalone one (`com.google.android.webview`, x86_64 libraries in the APK, no `uses-static-library`): it does not
need Chrome's `TrichromeLibrary`, so its version does not have to match Chrome's, and it needs no Google Play services.
Every edition's framework lists it as the first WebView provider (`vendor/lineage` overlay
`config_webview_packages.xml`, its signature the APK's certificate, SHA-256 `6faf3c41...ba6fe5`); AOSP's `com.android.webview`
stays in the system. `WebViewUpdateServiceImpl2` takes the first installed provider marked `availableByDefault` as the
default when system_server starts, and uses it unless the person picked another one in Developer options (the
`webview_provider` setting is written only by that choice), so after the restart the add-on asks for, Google's WebView is
the WebView of every app; a system app passes the signature check either way. When the add-on goes, the next start has no
Google WebView in the system and AOSP's is the default again (an update of Google's WebView installed later from a store
stays as a normal app with Google's signature, and the framework keeps using it as long as it is installed). The add-on carries `product/etc/pc-addons/google-apps/addon.json`: pc-installd and the System
updates app read that folder first and tell the edition `microg`, so the install keeps getting the microG update
(the Google apps stay at the add-on's version, updated by a newer add-on; the Play Store updates the rest).
`/data` is not touched: the Google device ID (the GSF android_id in Google Play services' `gservices.db`) survives the
add-on's updates, OTAs and a restart. The add-on alone is refused on an install that already is the Google apps
edition; it goes in there only with the microG OTA. `--build` (the system's `ro.system.build.date.utc`) goes into
`addon.json`: an OTA takes along only the add-on made for its own build.

**Removing the Google apps brings microG back clean.** microG and Google's apps share three package names
(`com.google.android.gms`, `com.google.android.gsf`, `com.android.vending`), and the add-on only switches which copy the
system has. The Play Store updates Google Play services and itself into `/data`, signed with Google's key and newer than
microG; AOSP keeps such an update over a new system copy whenever the update is newer, and checks its signature only
against the package's last signature, not the new copy's (`InstallPackageHelper.scanPackageForInitLI`,
`PackageManagerServiceUtils.verifySignatures`). So after removing the add-on Google Play services and the Play Store kept
running from `/data` over microG, and Google's "device not certified" notification showed up after every restart.
`rootdir/pc-gms-signature.xml` (`/product/etc/sysconfig`, every edition) lists the three names with
`require-strict-signature`: PackageManager then compares an update with the system's copy, and at the first boot
without the add-on it deletes the Google-signed updates ("Updated system app mismatches cert on /system", "Deleting
invalid package") and brings microG's copies back. With the add-on in, the system's copies are Google's and the Play
Store's updates still match. The cost is a signature check of those updates in `/data` at each boot. PackageManager keeps
the data of a system app whose signature changed ("signature changed; retaining data"), so
`rootdir/pc-google-services-data.sh` (when the boot completed) clears the three packages' data for every user with
`pm clear`, as "Clear storage" in Settings does, once: `/data/vendor/pc-addons/google-play-services` marks the boots
where microG is hidden (`/system/product/priv-app/GmsCore` missing), and at the first boot with microG visible again the
data goes and the mark too. PackageManager also clears the credential-encrypted data of a person who has not signed in
yet (it finds the folder by its inode). An install whose add-on went away before this existed is checked once
(`microg-checked`): Google Play services' module folder in device-encrypted storage
(`/data/user_de/<user>/com.google.android.gms/app_chimera`, which microG never makes) means its data is still there.
A Play services module update staged as an APEX (`/data/apex/active/com.google.android.gmssystem@*.apex`) is deleted
too: apexd no longer activates it without the add-on's copy. The Google accounts stay in Android's account list; microG
asks to sign in again. The other Google apps follow AOSP: one the Play Store never updated goes away with its data, and an
updated one (Chrome, Photos...) stays as an ordinary app the person can uninstall. Erase all data (Settings > System >
Reset options) clears all of it too: pc-init formats the data on the next boot (see Factory reset, #531).

**Google apps right from the installer.** The installer's install screen has **Include Google apps** (live installs;
on by default only when the stick has the add-on, below). With it on, the new install gets the `google-apps` add-on in its `addons/` before its first start,
the same file System updates writes, so the first start has the Play Store and the Google apps and every OTA keeps
them. The installer takes the add-on made for the live ISO's build only: from the stick when `lineage-pc-addons/` has
it (below), else downloaded from the online list (needs the internet in the live session; without it the screen says
so and the install can go on without them). PcInstaller README, "Include Google apps".

**Google apps in the live session.** Put the add-on zip of the same release as the ISO, as downloaded
(`google-apps-<release>-<build>.zip`, such as `google-apps-20261226-1213-1798313910.zip`, from
`https://download.capivapp.com.br/addon/`, the `url` of the `google-apps`
entry in lineage-pc-updates' `updates.json`; do not unpack it), in a folder `lineage-pc-addons` at the root of the
stick:

- **Ventoy:** the exFAT partition that holds the ISO file, next to the ISO.
- **Rufus in ISO mode** (or any stick where the ISO's files were copied to a FAT32 or exFAT partition): the root of
  that partition, next to the `lineage` folder.
- **A stick written with dd, Etcher or Rufus in DD mode** (read-only ISO 9660): a second USB stick, FAT32 or exFAT,
  plugged in before power-on, with the `lineage-pc-addons` folder at its root.

Every live boot then has Google Play services, the Play Store and the Google apps: pc-init finds the zips (name order,
up to 8 layers), reads `addon.img` and `addon.json` (stored, as `make_addon.py` writes them) and mounts each image
read-only straight from its bytes in the zip (a loop device with `lo_offset`/`lo_sizelimit`, through the page cache),
laid over the live system with overlayfs like an install's `addons/`. Nothing is written to the stick. A zip whose
`addon.json` names another `build` than the live system's `ro.system.build.date.utc` is left out (`pc-init: ... left
out: made for build ...` in the boot log), so the zip must be the one released with that ISO; one that names no build
goes in. `pc.addons=0` on the kernel line (GRUB, `e`) boots without them. The live user data is RAM, so every live boot
is a first start: Android scans and optimizes the Google apps each time (a slower first minute) and Google Play
services gets a new device ID each boot. That device ID is not registered with Google, which leaves about a day of
use before the Play Store may ask for certification: enough to test; registering it
(https://www.google.com/android/uncertified) only lasts with the persistent live USB below. The installer copies the
same zip into a new install when the switch is on. With the add-on `/` is an overlay without a device, so pc-installd
finds the live system through the loop device of `<folder>/system.img` (`loop/backing_file`), and pc-disksd the same way.

A change of the layers is an upgrade for PackageManager, as an OTA is (#409): pc-init sets `ro.oem.build.fingerprint`
(no partition here sets it, and PackageManager digests it with the other partitions' fingerprints) to
`pc-layers/<count>/<hash>` of the mounted add-ons and patches (path, size, time), through the boot image ramdisk's
properties (`/second_stage_resources/system/etc/ramdisk/build.prop`). Without it PackageManager trusted packages.xml
after adding the add-on: the Play Store took the ABI of microG's FakeStore (none, same package name) and could not
load its libraries, and the people set up before never got the Google apps' default permissions. Without layers
the property stays unset. Google's Clock declares `original-package com.android.deskclock`, so over an install
where AOSP's DeskClock has run it takes DeskClock's package name and data; `rootdir/pc-clock-data.sh` (post-fs-data,
before any app) clears a user's `com.android.deskclock` data when its `alarms.db` is the other clock's.

Other choices are add-ons: ext4 images in the install folder's `addons/`, laid over the system by
`pc-init` with overlayfs (in name order; an update replaces the system and keeps them). Whiteouts in an
add-on hide microG. `addons/make_addon.py` makes them as zips:

```sh
device/pc/pc_x86_64/addons/make_addon.py none -o no-google.zip                  # no Google services
device/pc/pc_x86_64/addons/make_addon.py google --from DIR -o google-apps.zip   # Google's apps
device/pc/pc_x86_64/addons/make_addon.py google-apps --from DIR --version 20261216 --build 1797369844 -o google-apps.zip   # everything of the Google apps edition, Chrome included
device/pc/pc_x86_64/addons/make_addon.py webview --from DIR --version 149.0.7827.5 -o webview.zip   # Google's WebView alone, over microG
```

Every edition declares `com.google.desktop.gms` (`rootdir/pc-desktop-gms.xml`), the feature a Googlebook declares
and Google's desktop apps require: with it the Play Store (or the Aurora Store on microG) offers and updates the
desktop Chrome instead of the phone one. The Google apps edition browses with that Chrome, taken from the Googlebook
image like the other Google apps, and leaves our Chromium out.
It also takes Google's desktop Camera (`com.google.android.desktop.camera`, `AL_Camera.apk`) from that image and leaves
Aperture out (#204); the microG edition keeps Aperture. Aperture does not rebind the camera for a preference change that
arrives before its first camera configuration, and takes the first camera of each facing as a main camera, so a
laptop's built-in webcam (front camera 100) shows up (#520, `patches/packages/apps/Aperture`).
The Googlebook's other own apps replace ours there too (#204, `GOOGLEBOOK_APPS` in `addons/make_addon.py`): Text
for PcTextEditor, Calculator for ExactCalculator, Clock for DeskClock, Calendar for Etar, Photos for Glimpse, and
Viewer (`com.google.android.desktop.backpack.client`) for PcViewer and Camelot; the framework overlays of Glimpse
and Aperture go with their apps. The microG edition keeps the open apps.
The keyboard is the Googlebook's Gboard (`com.google.android.inputmethod.latin`, `LatinIMEGoogleDesktopPrebuilt.apk`
in `/product/priv-app`, x86_64 libraries stored in the APK, #468) instead of the AOSP keyboard (LatinIME). Its
privileged permissions (the Googlebook's `privapp-permissions-android-desktop-common.xml` entry) are in
`editions/privapp-permissions-pc-gboard.xml`. No default needs setting. On a new install (the add-on in before the
first start) the input method service enables and selects the system keyboard marked default, Gboard, for every
person. Gboard declares `original-package com.android.inputmethod.latin` and its keyboard service is
`com.android.inputmethod.latin.LatinIME`: on a system that already ran with LatinIME, PackageManager keeps the old
name for Gboard on the first start with the add-on (`InstallPackageHelper.getOriginalPackageLocked`: the old package
was a system app and is gone), so there Gboard runs as `com.android.inputmethod.latin` with LatinIME's input method id
and stays the selected keyboard. That is why the allowlist names both packages: under the old name without it, that
first start would loop. The physical keyboard layout keeps following the keyboard's language either way (Gboard's subtypes
carry a locale, as LatinIME's did).
The Google apps edition also takes the Googlebook's Digital Wellbeing (`com.google.android.apps.wellbeing`,
`WellbeingPrebuilt.apk` in `/product/priv-app`, with `sysconfig/wellbeing.xml`, #357). Its privileged permissions are
in Google's `privapp-permissions-google-p.xml`, and `PcGoogleViewerFrameworkOverlay` sets `config_systemWellbeing`, so
it holds the system wellbeing role and Settings shows "Digital Wellbeing & parental controls" (a tile the app injects
under Security & privacy). It needs Google Play services: the microG edition has no Digital Wellbeing.
For Family Link it also takes the Googlebook's supervision app (`com.google.android.gms.supervision`,
`KidsSupervisionStub.apk` in `/product/priv-app`, #445), whose privileged permissions are in the same
`privapp-permissions-google-p.xml`. `PcGoogleViewerFrameworkOverlay` sets the two values a Googlebook sets:
`config_systemSupervision` (that app holds the `SYSTEM_SUPERVISION` role, which only a system app may hold, and
AppBindingService binds its supervision service) and `config_defaultSupervisionProfileOwnerComponent`
(`com.google.android.gms/.kids.account.receiver.ProfileOwnerReceiver`). After a person is set up, DevicePolicyManager
accepts only that component or the supervision app as profile owner, and SupervisionService turns supervision on
for either of them. With both empty, as on
microG and AOSP, a child account stalls on "Setting up supervision". The Family Link app the Play Store installs is
a plain user app on a Googlebook too and needs nothing more.

Android never asks which app to use there. Calendar, calculator, clock and gallery have one app each. For files,
the Googlebook's `preferred-apps/google-desktop.xml` makes Viewer the default for images, video, audio and PDF and
Text for text files; `editions/preferred-apps-pc-google.xml` (installed in every edition as
`/product/etc/preferred-apps/pc-google-apps.xml`, it sets nothing where Google's apps are missing) adds Viewer for
editing images and Calendar for calendar files. Android applies these files only when a person is set up:
`PcPreferredApps` (`editions/PcPreferredApps`, platform signed) applies them at the first start after an update
that changes them, for the people set up before, and only where Android would otherwise ask, so a choice a person
made stays. The same app, once per person, puts the accessibility shortcut's default (BackTalk on microG) back
when Android had stored an empty target (`ShortcutTarget`): Android does that at the first start when the default
service is not installed yet, and never reads an empty value as "use the default" again.

The share sheet's image editor and the file manager's quick viewer depend on the edition: two pairs of overlays in
`/system_ext/overlay` (`editions/PcViewer*Overlay` and `editions/PcGoogleViewer*Overlay`, plus
`PcBackTalkFrameworkOverlay`, the microG screen reader shortcut) are switched by
`/system_ext/overlay/config/config.xml`. The overlays are `system_ext_specific`: a config only governs the overlays
of its own partition (an overlay in another one, product by default for a `runtime_resource_overlay`, stays off and
mutable, which left BackTalk, PcViewer as the image editor and the quick viewer off). The build installs
`editions/overlay-config.xml` (PcViewer and BackTalk on); the Google apps edition puts
`editions/overlay-config-google.xml` in its place (`EDITION_FILES` in `addons/make_addon.py`), which turns Google's
Viewer on. A partition with a config turns off every overlay it does not list, static ones too: the config lists
Lineage's static `android.overlay.lineage` (the only other overlay in `/system_ext/overlay`) and must list any
overlay added there later. Every overlay a config names must be in the same partition, or zygote stops the boot.
The two DocumentsUI overlays name DocumentsUI's overlayable in their manifest (`android:targetName="DocumentsUICustomization"`):
without it idmap2 maps none of the resources and the overlay stays in `STATE_NO_IDMAP`, enabled but doing nothing. A
`system_ext` overlay satisfies the `system` policy of that overlayable, so no change to DocumentsUI is needed.
Launcher3's default workspaces have the
clock widget twice in the same place, Google's Clock and AOSP's: only the installed one is added.

**Default desktop (#195).** `default_workspace_desktop.xml` also lays out a new desktop: two columns at the top
left (store, browser, Files, Settings, Gallery, Calendar), the clock and date widget at the top right and the
Trash at the bottom right. Each entry is resolved on the device, so the one file serves both editions: the
Play Store or F-Droid, Chrome or our Chromium, Photos or our Gallery, Google's Clock or AOSP's. It is read only
when a desktop is created (a new user or after a reset); a desktop that exists is never touched. No weather or
search bar widget ships in either edition, so those two are not part of it.

`DIR` holds `product/` and `system_ext/` of an Android 17 x86_64 Google image you own. Google's apps
may not be redistributed: keep that zip to yourself.

**Chrome's native services (#196).** Chrome 150 declares isolated services with `android:nativeService`
(`NativeOnlySandboxedProcessService0/1`) that Android 17 starts in the native zygote (`zygote_next`, which
turns `persist.zygote.zygote_next.start_on_boot` on by itself at the first use). On these systems the
renderers exited at once and the browser closed after about 5 seconds. Refusing those services is no way
out: Chromium has no fallback for a native service that does not start, so no renderer comes up and no page
draws (#167). They run in the native zygote again by default.

The native zygote loads the service library with the host linker and has no native bridge, so an app whose
code is ARM only (Titanium, Edge from an ARM split: Chromium 159) cannot start its renderers there (#505).
For such an app (`ro.dalvik.vm.isa.<isa>` is set for its ABI) `ServiceRecord` keeps the service out of the
native zygote and ActivityManager starts it in a regular isolated process from the managed app zygote.
`ActivityThread` then runs `com.android.internal.os.NativeServiceHost` in place of the missing Java class: it
loads the library (`PROPERTY_NATIVE_SERVICE_LIBRARY_NAME`, passed in `ServiceInfo.metaData`) through the
app's class loader namespace, which goes through the native bridge, calls the entry point
(`PROPERTY_NATIVE_SERVICE_FUNCTION_NAME`) through a `NativeBridgeGetTrampoline2` trampoline
(`@CriticalNative` style, no JNIEnv) and forwards onBind, onUnbind, onRebind, onTrimMemory and onDestroy to
the `ANativeService` callbacks. The translator's own libandroid wraps those callbacks for the host already;
a raw ARM address still gets a trampoline. `persist.pc.native_services=false` runs every app's native
services this way. If an older build is stuck: `setprop persist.zygote.zygote_next.start_on_boot false` and
reboot.

## Default browser

The default browser is Chromium's **Android Desktop** build (`org.chromium.chrome`, desktop UI with a tab
strip and extensions), from the Chromium project's snapshots
(`chromium-browser-snapshots/AndroidDesktop_x64`). It replaces LineageOS's Jelly. Google's APK is never in
git: `browser/fetch_chromium.sh` downloads one pinned snapshot (number, size and sha256 in the script),
checks it, and puts `Chromium.apk` and a generated `Android.bp` in the local `vendor/pc-chromium-local`
(outside every repository). `browser/chromium.mk` (inherited by `device.mk`) adds the module `PcChromium`,
an `android_app_import` in the `product` partition that `overrides` Jelly. Credits and licenses:
[browser/NOTICE.md](browser/NOTICE.md); the browser lists its third party code at `chrome://credits`.

```sh
export PC_CHROMIUM_CERT=$HOME/keys/pc-chromium     # path without extension: .x509.pem and .pk8
device/pc/pc_x86_64/browser/fetch_chromium.sh      # idempotent; offline once Chromium.apk is verified
```

**The signing key.** Chromium's own APK is signed with Chromium's public debug key, and the build's
test-keys are public too: anyone could sign an "update" of a browser signed with either. So the build
re-signs the APK with a dedicated key of ours. Make it once, outside the source tree and outside git:

```sh
mkdir -p ~/keys && development/tools/make_key ~/keys/pc-chromium '/CN=LineageOS for PCs Chromium/'
# an empty password, so the build can read pc-chromium.pk8 (Soong cannot ask for one)
```

Keep a backup of both files (`.pk8` and `.x509.pem`) somewhere safe and never put them in git. Lose the
key and no installed browser can ever be updated again: Android refuses an update signed by another key.
Without the pair the script removes the module and the build says "Chromium left out" and keeps Jelly; it
never signs with test-keys. Only the signature changes; the APK's content stays as Google built it.

Facts for builders: the APK is about 427 MB (`libchrome.so` alone is 282 MB, stored uncompressed as the
manifest asks), so the system image, the ISO and the update grow by that much. Only `x86_64`. The default
browser role needs no overlay: the browser role's fallback holder is the only browser in the system
(`BrowserRoleBehavior`), and the taskbar pins the browser by intent category (`default_workspace_desktop.xml`).
The desktop UI needs `android.hardware.type.pc`, which this device declares. WebView is unchanged.

What people lose and gain compared with Jelly: no automatic browser updates between our system versions
(security fixes come with our updates), no Google account sign-in or sync (Chromium has no Google API
keys), a larger image. They gain a full Chromium engine with extensions, WebRTC and a desktop interface.
DRM video goes through the system's MediaDrm, so it works only on builds that have Widevine (the
local-only `vendor/gbos-local`); H.264/AAC go through the system's MediaCodec.

**Web apps (PWA).** Chromium installs a PWA ("Install app" in the menu) through Android's own web app
installer, the `com.android.webapp` module (`WebAppService`), because the Google server that makes WebAPKs
is only open to Chrome. The installer makes a small app for the site: its own icon and name in the launcher
and the taskbar, and its own window and task. It stays off until `enable_webapp_minter` is 1, so the settings
database sets it to 1 on first boot and on update (`SettingsProvider`, version 238). Developer options >
"Enable Web App Installer Service" turns it off again, and a value the user chose is kept. With it off, Chromium
cannot install the PWA and only offers a shortcut that opens the site in a browser tab.

## Screen reader and speech engine

The microG edition ships **BackTalk** (`fyi.quin.backtalk`, a TalkBack fork, Apache License 2.0,
[trypsynth/backtalk](https://github.com/trypsynth/backtalk)) as the screen reader and **eSpeak NG**
(`com.reecedunn.espeak`, GPL-3.0, [espeak-ng](https://github.com/espeak-ng/espeak-ng)) as the speech engine (#254).
Both are in `/product/app` (`PcBackTalk`, `PcEspeak`) and keep their upstream signatures. Their x86_64 code runs natively
(BackTalk and eSpeak NG both carry `x86_64`), so they need no ARM translation.

- **Ctrl+Alt+Z** starts BackTalk: `PcBackTalkFrameworkOverlay` (`editions/`) sets `config_defaultAccessibilityService` to
  `fyi.quin.backtalk/com.google.android.marvin.talkback.TalkBackService`. It is only the shortcut target: BackTalk stays
  off until the person uses the shortcut or turns it on in Settings > Accessibility. The Google apps edition hides
  BackTalk, so its `overlay-config-google.xml` turns on `PcTalkBackFrameworkOverlay` instead, with Google's
  `com.google.android.marvin.talkback/com.google.android.marvin.talkback.TalkBackService`: without a default the
  shortcut and the login and lock screens' screen reader had nothing to start.
- **Before unlocking**: Ctrl+Alt+Z also works on the login and lock screens. `AccessibilityShortcutController` treats
  `accessibility_shortcut_on_lock_screen` and `accessibility_shortcut_dialog_shown` as on when nothing is stored (stock
  Android needs the first-use warning confirmed first, so a blind person could not start the reader there). The login
  screen (`PcLogin`) has a "Screen reader" button that does the same as the shortcut. BackTalk's `TalkBackService` and
  eSpeak NG's `TtsService` are `directBootAware`, so they start before the first unlock.
- **Ctrl+Alt+Shift+L** saves the logs zip into Download, and onto any USB drive plugged in, without the screen (#540):
  a beep when it starts, a rising
  double beep when it is saved, a low buzz when it failed (`KEY_GESTURE_TYPE_PC_SAVE_LOGS` in `KeyGestureController`,
  Diagnostics' `SaveLogsActivity` and `LogSaveService`). For a person whose screen reader stopped speaking.
- eSpeak NG is the default voice: `PcPreferredApps` (`SpeechEngine`) sets `tts_default_synth` to it once per person when
  nothing was chosen (with no value Android would take the highest ranked engine, and eSpeak NG is the only one in the
  microG edition). A choice in Settings > Accessibility > Text-to-speech wins.
- eSpeak NG needs two things on disk, or it is mute (BackTalk starts and says nothing, 20261211-0956):
  - Its JNI library. Its manifest has `extractNativeLibs=true` and `android_app_import` never unpacks libraries, so the
    service died with `UnsatisfiedLinkError: libttsespeak.so not found` ("eSpeak keeps stopping"). `fetch_a11y.sh` pulls
    `lib/x86_64/libttsespeak.so` out of the APK and `a11y.mk` copies it to `/product/app/PcEspeak/lib/x86_64/`.
  - Its voice data (`espeak-ng-data`, all languages including Russian), which it unpacks from its APK into its own
    device protected storage (`/data/user_de/<user>/com.reecedunn.espeak/app_voices/espeak-ng-data`, one copy per
    user) only when its install screen (`DownloadVoiceData`) runs. Its service asks for that screen when the data is
    missing or of another version, and Android starts no activity in the headless system user: in user 0 (the login
    screen) that call threw "Cannot start activity ... for this user" and the service crashed at every boot, with no
    voice. So nothing here starts that screen. `a11y/fetch_a11y.sh` pulls the data and its version out of the APK
    (`res/t8.zip`, `res/KJ`) into `espeak-ng-data.tar` and `espeak-ng-data.version` (in `/product/etc/pc-espeak`), and
    `a11y/pc-espeak-voices.sh`, started by init at `post-fs-data` as root (`pc-espeak-voices.rc`), copies the folder
    into every user's storage that has none or has another version, with the app's owner and label, by renaming a
    finished copy into place (the version file is the last to arrive). It runs before the engine on every boot, so a
    system updated by OTA gets the data at its first boot, and it watches for a new person or a first boot's app
    folder. Nothing is remembered between runs: what is on disk decides, so clearing eSpeak NG's data in Settings is
    repaired at the next boot. Works on the live stick too. (SELinux is permissive for now: at enforcing, init needs
    a rule to write `app_data_file`, which the platform's neverallow rules allow only to the app and `installd`.)
- **Startup sound**: a short chime once the login screen is up, so a person who cannot see the screen knows the PC
  has started. `PcPreferredApps` (`StartupSoundReceiver`, `StartupSound`) plays it in user 0 at
  `LOCKED_BOOT_COMPLETED`, which Android sends after the boot animation is gone and the login screen (or, on the first
  boot, the setup wizard) is drawn. The people's users get that broadcast at sign in and are skipped. It plays once per
  kernel boot (it keeps `/proc/sys/kernel/random/boot_id` in its device protected storage), so a restart of
  system_server, SystemUI or the app repeats nothing. `Settings.Global` `pc_startup_sound` decides: unset or `-1`
  plays it when any user, the login screen's own included, has an accessibility service with spoken feedback on
  (BackTalk, TalkBack; not silent services such as the key mapper's), `1` always, `0` never. The sound is AOSP's
  `NFCSuccess.ogg` (`/product/media/audio/ui`, from `AudioPackage14`, Apache 2.0) at half level on the system
  stream, which is the media volume here (`config_single_volume`); nothing plays while that volume is muted or at
  zero. Logcat tag `PcStartupSound`. Try it with `adb shell settings put global pc_startup_sound 1` and a restart.
- The Google apps edition hides both (`GAPPS_HIDDEN` in `addons/make_addon.py`), leaves the overlay off
  (`editions/overlay-config-google.xml`) and keeps TalkBack and Google's voice from the Googlebook image (#156).
- The APKs are never in git. `a11y/fetch_a11y.sh` downloads the pinned releases (size and sha256 in the script) into the
  local `vendor/pc-a11y-local` with a generated `Android.bp`; `a11y/a11y.mk` (inherited by `device.mk`) adds the
  apps only when that folder exists. Run it before the build; it is idempotent and offline once the files verify.
  BackTalk's `dev` release is a rolling tag, so the pin must be updated when upstream replaces it.
- Notices: `a11y/NOTICE.md`. eSpeak NG is GPL-3.0: its source is at the espeak-ng link above (tag 1.52.0).

## Writing the stick

Write the ISO as a disk image (Rufus's DD mode, balenaEtcher, `dd`). Rufus's ISO mode copies the files to a FAT32 or
NTFS stick (`system.img` is an EROFS image under FAT32's 4 GB): the ISO holds the EFI partition's files in `EFI/BOOT` for it, and its GRUB
finds the stick by `lineage/install-live.id` when the ISO's UUID is not there.

## Multiboot sticks (Ventoy)

The ISO also boots as a file on a multiboot stick. In Ventoy's normal mode pc-init looks for our ISO
(volume label `LINEAGE_PC`) at the root and one folder down of every partition, loop-mounts it and
boots the folder inside. Loaders that boot ISOs through `boot/grub/loopback.cfg` (Ventoy's GRUB2 mode,
Super GRUB2 and the like) pass `iso-scan/filename=${iso_path}` instead, naming the file directly.

A live boot looks at removable disks (USB, SD, optical) first, and at the computer's own disks only when none of
them holds the ISO. While a USB storage interface has no disk below it yet (usb-storage scans a new stick a second
after it appears), pc-init waits for it, up to 10 seconds. Before this, a copy of the ISO kept on the internal disk
(a Downloads folder) could be found before the Ventoy stick had attached, the live system ran from that disk and the
installer kept the whole disk out of reach (#597).

Ventoy 1.1.19 takes a kernel whose version text holds `android.google` (our clang's URL) for Android-x86 and runs
`sed -i` on `/init` to add a line after its first one. That broke a binary `/init` (`/init: not found`, `sh` exits
127, in normal and GRUB2 mode). The initrd's `/init` is now a one-line script (`#!/pc-init`) and the static binary
is `/pc-init`, so the added line does no harm. Releases before 20261213 do not boot from Ventoy 1.1.19.

## Screenshots

Taken in QEMU/KVM at 1920x1080: the boot log, panic and first boot from the live ISO; the desktop, app list and login
screen from a system installed and updated to 20261203-1052, in Brazilian Portuguese.

![Boot log with the live logcat.](docs/screenshots/01-bootlog.png)

Boot log with the live logcat.

![The kernel panic screen.](docs/screenshots/kernel-panic.png)

The kernel panic screen (a panic asked for with SysRq).

![First boot.](docs/screenshots/02-setup-wizard.png)

First boot.

![Desktop.](docs/screenshots/03-desktop.png)

The desktop.

![App list.](docs/screenshots/04-apps.png)

The app list, from the search button of the task bar.

![Login screen of an installed system.](docs/screenshots/08-login.png)

Login screen of an installed system, from the second boot on.

**Login screen options** (Settings > System > Login screen, #313): hide "Use as guest" (`pc_login_hide_guest`) and
"Add user" (`pc_login_hide_add_user`), pick a default user (`pc_login_default_user`, one of the full users,
cleared when that user is removed) and go straight to it (`pc_login_straight`, only with a default user). All
four are `Settings.Global`, because PcLogin runs as the headless system user and Settings writes as the person's
own user. With "straight" on, the login screen skips the cards and opens the default user's PIN, password or
pattern panel; the first visit after boot signs a user without a lock in with no click. "Other users" on the panel
shows the cards, so it never locks anyone out. Defaults: everything off and no default user, the screen as before.
PcLogin follows the keys live (a content observer) when it is showing, and reads them at its next start otherwise.

## License

Apache License 2.0, see [LICENSE](LICENSE). Copyright 2026 Mateus Seiboth. Third-party code keeps its own
license (see Credits).

## Credits

- [LineageOS](https://lineageos.org) ([GitHub](https://github.com/LineageOS)): the base system and build this is part of.
- [Android Open Source Project](https://source.android.com): the platform, its APIs and build system.
- [BlissOS](https://blissos.org) ([GitHub](https://github.com/BlissOS)) and the [Android-Generic Project](https://github.com/android-generic): the approach to running Android on PCs that this project follows.
  - `camera/external_camera_config.xml` comes from BlissOS's [device/generic/common](https://github.com/BlissOS/device_generic_common).
  - The [minigbm](https://github.com/mateusseiboth/android_external_minigbm) and [aospext](https://github.com/mateusseiboth/android_glodroid_aospext) forks come from android-generic.
- [facetimehd](https://github.com/patjak/facetimehd) by Patrik Jakobsson and contributors (GPL-2.0): the FaceTime HD camera driver, built by `kernel/build_facetimehd.sh`; [facetimehd-firmware](https://github.com/patjak/facetimehd-firmware): where the offsets and checksums of Apple's firmware and sensor files in `rootdir/pc-facetimehd-firmware.sh` come from. The firmware is Apple's and is downloaded from Apple, never shipped.
- [vd55g0-linux-driver](https://github.com/STMicroelectronics/vd55g0-linux-driver) by STMicroelectronics (GPL-2.0): the VD55G0 sensor driver of the Surface Pro 9 IR camera, built by `kernel/build_vd55g0.sh` from our fork; its Surface support (ACPI, supplies, IR emitter, RAW10) is XCraftTM's patch from #228.
- [KernelSU](https://github.com/tiann/KernelSU) by weishu and contributors (GPL-2.0 for the kernel module): the KernelSU root (on by default, turned off in Settings > System > KernelSU or with the boot entry without it), built by `kernel/build_kernelsu.sh` from our fork ([mateusseiboth/KernelSU](https://github.com/mateusseiboth/KernelSU), branch `lineage-24.0`). Its manager is upstream's APK, not shipped.
- [BackTalk](https://github.com/trypsynth/backtalk) (Apache-2.0): the screen reader of the microG edition, and [eSpeak NG](https://github.com/espeak-ng/espeak-ng) (GPL-3.0) for Android: its speech engine. Both APKs are upstream's, fetched by `a11y/fetch_a11y.sh`, not changed.
- [Android-x86](https://www.android-x86.org): the original Android-on-PC work, including installing into a folder and booting through GRUB.
- [GloDroid](https://github.com/GloDroid): aospext (Mesa built inside the Android build) and minigbm's gbm_mesa backend.
- The [Android Virtualization Framework](https://source.android.com/docs/core/virtualization) and [crosvm](https://crosvm.dev): the Linux terminal and its VM.
- AOSP Cuttlefish: `audio/primary_audio_policy_configuration.xml` comes from [device/google/cuttlefish](https://android.googlesource.com/device/google/cuttlefish).
- [shim](https://github.com/rhboot/shim): the first-stage loader signed by Microsoft and its MokManager; the ISO and installs use [Fedora](https://src.fedoraproject.org/rpms/shim)'s signed `shim-x64` build as distributions do. Its SBAT format and revocation levels define our GRUB's `.sbat`.
- [GRUB](https://www.gnu.org/software/grub/): the boot loader on the ISO and on installs (Fedora's grub2 build).
- [sbsigntools](https://git.kernel.org/pub/scm/linux/kernel/git/jejb/sbsigntools.git): `sbsign` and `sbverify` sign and check GRUB and the kernel.
- [mokutil](https://github.com/lcp/mokutil): the reference for queuing a key (MokNew/MokAuth) that pc-installd follows.
- [GNU xorriso](https://www.gnu.org/software/xorriso/), [mtools](https://www.gnu.org/software/mtools/) and [OpenSSL](https://www.openssl.org): the hybrid ISO, its EFI partition and the key pair.
- [EDK II](https://github.com/tianocore/edk2) (OVMF) and [QEMU](https://www.qemu.org): the Secure Boot test.
- [libmbim](https://gitlab.freedesktop.org/mobile-broadband/libmbim), [libqmi](https://gitlab.freedesktop.org/mobile-broadband/libqmi) and [ModemManager](https://www.freedesktop.org/wiki/Software/ModemManager/): read for the MBIM and QMI message layouts (the UUID of the QMI service, the LOC service's messages) that `modem/` implements with its own code; nothing is copied from them.
- The boot log comes from Mateus Seiboth's (me) projector boot log, [hy300-rk3566/android/bootlog](https://github.com/mateusseiboth/hy300-rk3566/tree/main/android/bootlog): its log model, stages and look, ported here to its native version.
  - Logo: capybara artwork by Mateus Seiboth (me).
  - `bootlog/font/` holds glyph strips rasterized from AOSP's DroidSansMono (`frameworks/base/data/fonts`, Apache License 2.0, `bootlog/font/NOTICE`).
- [linux-surface](https://github.com/linux-surface/linux-surface): the Microsoft Surface kernel patches (touch screens, Wi-Fi quirks, Surface Aggregator and more), applied from our fork [mateusseiboth/linux-surface](https://github.com/mateusseiboth/linux-surface).
  - [iptsd](https://github.com/linux-surface/iptsd): the touch screen and pen daemon (all its touch processing), built for Android from our fork [mateusseiboth/iptsd](https://github.com/mateusseiboth/iptsd), whose port is by Mateus Seiboth (me).
- [broadcom-wl-linux-mainline](https://github.com/joanbm/broadcom-wl-linux-mainline) by joanbm: the patches that keep Broadcom's `wl` (broadcom-sta, 6.30.223.271) building on current kernels, used from our fork [mateusseiboth/broadcom-wl-linux-mainline](https://github.com/mateusseiboth/broadcom-wl-linux-mainline) (the PCI ids and `wlan0`). The driver and its binary are Broadcom's, under Broadcom's license.
- [SamsungGalaxyBook12](https://github.com/Teetoow/SamsungGalaxyBook12) by Teetoow (Aurelien Croc, AP2C, GPL-2.0): the OLED brightness tool and the ALC298 amplifier sequence of the Samsung Galaxy Book 12, used from our fork [mateusseiboth/SamsungGalaxyBook12](https://github.com/mateusseiboth/SamsungGalaxyBook12) (the brightness tool, built for Android) and ported to a kernel fixup (`kernel/patches/0026`); the sequence was worked out in [Launchpad bug 1851518](https://bugs.launchpad.net/ubuntu/+source/alsa-driver/+bug/1851518).
- [Arm-NativeBridge](https://github.com/SGNight/Arm-NativeBridge) by SGNight: the Intel Houdini 14 files for 32-bit ARM apps (from supremegamers' `vendor_intel_proprietary_houdini`). Houdini is Intel's proprietary binary, kept out of git.
- [Mesa](https://mesa3d.org), [minigbm](https://chromium.googlesource.com/chromiumos/platform/minigbm) (ChromiumOS), [drm_hwcomposer](https://gitlab.freedesktop.org/drm/hwcomposer), [linux-firmware](https://gitlab.com/kernel-firmware/linux-firmware), the [Linux kernel](https://kernel.org) and [Fedora](https://fedoraproject.org)'s kernel configuration, used as the base of `kernel/fedora-7.2.config`.

Thanks to everyone behind these projects. Files taken from them keep their original licenses and copyright notices.

## Mobile mode: device profiles (Settings > System > Device for Play Store)

Per app, the Play Store, Play Services, the Services Framework and the apps the person marks see another device: a
phone, a tablet or a Googlebook. The system and the other apps keep seeing this PC. The code is in `frameworks/base`
(`docs/pc-mobile-mode.md` there has the keys, the native property overlay and the SELinux mask).

- **Apps: Selected apps / All apps.** "Selected apps" is the list above. "All apps" is a system-wide phone mode: every
  app that is not a system app sees the device, except the ones on "Apps that keep seeing this PC" (the person adds
  and removes them, for example Chrome to keep the desktop Chrome). In that mode the system apps (desktop, Launcher3,
  SystemUI, Settings, our Pc apps) and the Play Store, Play services/microG and the Services Framework always keep this
  PC, so the Play Store still offers the desktop apps. Launchers the person installed are added to the exclusions when
  "All apps" is turned on. Changing the mode, the device or the switch in "All apps" closes no app: each app changes
  the next time it starts (`pc_device_profile_all_apps`, `pc_device_profile_excluded`).

- **ARM processor** (#455, #636): the apps on "Apps that see an ARM processor" see an ARM phone: the ABI lists of
  `Build` and `ro.*.cpu.abi*`, the SoC (`Build.SOC_MANUFACTURER`, `SOC_MODEL`, `BOARD`, `ro.soc.*`,
  `ro.board.platform`) and, through the zygote, the ARM translators' CPU list as `/proc/cpuinfo` (the files
  `pc-arm-cpuinfo.sh` writes). With "All apps", the switch `pc_device_profile_arm_abi_all` (off by default) gives it
  to every app that gets the device. The Play packages never get it.
- **Phone GPU** (#636): the apps on `pc_device_profile_gpu_packages` (or every app that gets the device with "All
  apps" and `pc_device_profile_gpu_all`, both off by default) see a phone GPU: GL vendor, renderer and version text,
  Vulkan vendor and device IDs, device name and driver, and ANGLE's GL strings. The framework sets them in that app's
  own process environment; Mesa (`external/mesa3d`, `MESA_VK_*_OVERRIDE`, `MESA_GL_VERSION_INFO_OVERRIDE`) and ANGLE
  read them. The default is an Adreno 740 and the SoC a Snapdragon 8 Gen 2; a profile can set its own with the
  `GPU.*` and `SoC.*` keys. Details in `frameworks/base` `docs/pc-mobile-mode.md`.
- **ARM phone without emulator traces** (#653, same list and switch as the ARM processor, nothing new to turn on):
  the ABI lists and SoC now also reach native code (`__system_property_get`, `getprop`, ARM code) through a second
  property file the zygote uses for these apps (`/data/system/pc-mobile-mode/<user>.arm.props`). The translator's
  properties are hidden (`ro.dalvik.vm.native.bridge` reads `0`, `ro.enable.native.bridge.exec` and
  `ro.berberis.version` are absent, as are `ro.kernel.qemu` and `ro.boot.qemu`), `ro.boot.hardware` is the profile's
  hardware and `ro.build.characteristics` says `default` instead of `desktop`. `uname -m` says `aarch64`: the zygote
  gives the app its own UTS namespace and writes `/proc/sys/kernel/arch`, which kernel patch
  `0104-uts-kernel.arch-writable-in-a-UTS-namespace-of-its-own` allows only outside the initial namespace. The Galaxy
  S25 Ultra profile carries its own SoC (SM8750, `sun`) and GPU (Adreno 830), so profile + ARM processor + phone GPU
  name one phone. Still visible: `/proc/self/maps` (translator libraries), `ro.hardware.egl=mesa`, the PC's sensors
  and battery, the GL/Vulkan extension lists, `getauxval(AT_HWCAP)`.
- The profiles are files in `/product/etc/pc-device-profiles/*.properties`, one module each
  (`pc-device-profile-<id>`, listed in `device.mk`; the sources are `frameworks/base/data/pc-device-profiles`). A new
  profile is a new file, a new `prebuilt_etc` there and a new line in `device.mk`.
- 19 come from the [Aurora Store](https://gitlab.com/AuroraOSS/gplayapi) device list (GPL-3.0-or-later; only the device identifiers, rewritten in our format), 3 from the LineageOS device trees (Pixel 9a, Pixel Tablet, partial Galaxy
  S25) and 3 are Googlebooks. Each file says where its values come from and what is not confirmed.
- A desktop (Googlebook) profile must be an x86_64 Googlebook. The HP Googlebook 14 and the Dell XPS Googlebook are ARM
  machines and were removed (#450): with their identity the Play Store installed the arm64 Google Play services, which
  then ran under the ARM translator, loaded Google's x86_64 modules next to its ARM code and crashed every few seconds.
  A person who had one of them chosen is back on "This PC".
- "This PC" (no profile) and a Googlebook profile keep `type.pc` and add `com.google.desktop.gms`, so the Play offers the
  desktop Chrome; a phone profile hides the PC features.
- **Device details** (#511): under the device list, every field the chosen profile sets (brand, manufacturer, model,
  device, product, fingerprint, build ID, hardware, bootloader, security patch) can be edited one by one. A value is
  checked before it is saved: not empty, 91 characters at most, no spaces in brand, device, product, build ID,
  hardware and bootloader, printable ASCII in manufacturer and model, the fingerprint in its
  `brand/product/device:release/id/incremental:type/tags` format and the security patch a real date. A refused value
  is not written and the previous values stay. Reset brings back the shipped profile exactly, and choosing another
  device drops the edits. Only the fields that differ are stored (`pc_device_profile_edits`); a person who never edits
  gets the shipped profile unchanged. The rules are in `frameworks/base` `DeviceProfileEdit`.
- `pc-mobile-mode-selinux-enforce` is the one-byte file the zygote mounts over `/sys/fs/selinux/enforce` for a marked
  app.

## Alt+F4

Alt+F4 closes the focused window or app, like the close button in the window header (the same gesture as
Meta+Ctrl+W, bound in `InputGestureManager`). It works on freeform, fullscreen and split apps; the launcher is never
closed. A Linux app (PcWayland) gets a close request first, from any close (header button, Alt+F4, taskbar,
Overview): `AppCloseRequest` (frameworks/base) sends it instead of removing the task, PcWayland sends
`xdg_toplevel.close` (WM_DELETE_WINDOW for X11 through xwayland-satellite) and the window stays up until the app closes
it, so a save prompt does not make it vanish. An app silent for 8 s gets a "not responding" dialog with Close app and
Wait (Close app ends the app through pc-containerd's `kill`, or `pc-x11-kill` for an X11 app). Only system apps that declare `org.lineageos.window.PROPERTY_HANDLES_CLOSE_REQUEST` are handled this way; other
apps are removed as before. The shortcut is listed in the shortcuts helper (Meta+/).

## Windows keys

- **Win+V** opens or closes the clipboard history panel, like a click on the status bar's clipboard button (a PC
  key gesture, `KEY_GESTURE_TYPE_TOGGLE_CLIPBOARD_HISTORY`, handled by SystemUI's `ClipboardHistoryShortcut`, #347).
  The panel is a window of PcClipboard's history service (an application overlay, under the bars), not an
  activity: the window in front keeps the focus and its title bar stays active, as with the other bar popups. It
  takes the keyboard only once clicked, and closes on a click outside, Esc, the button or Win+V (#346).
- **Win+A** opens quick settings (#347). Both are listed in the shortcuts helper (Meta+/).
- **Copilot key** (Meta+Shift+F23): opens the assistant, or the assistant choice in Settings when no assistant app is
  set (`PhoneWindowManager`, #347). It no longer turns the built-in touchpad off (`PcTouchpadToggleController`, #345).
- **Keyboard shortcuts page** (#376): Settings > System > Keyboard > Physical keyboard > **Keyboard shortcuts**
  (`PcKeyboardShortcutsFragment`) lists every system shortcut by section (system, screenshots, windows, desktops,
  keyboard language, accessibility). Each one can get other keys (Change), a second combination (Add another), be
  turned off or go back to its default; Reset all shortcuts clears everything. Keys already used by another action ask
  before they move. Win+Space can now switch the keyboard language: give it to Next language and the assistant row
  says it moved. Defaults are unchanged.
  - Fixed and shown as such: the Copilot key (assistant, never the touchpad, #345), Alt+Tab, the Win key alone (app
    list) and Ctrl+Alt+Z. Ctrl+C/V/X/Z/Y/A stay reserved for apps.
  - Built on Android's custom input gestures, stored per user (`InputDataStore`, survives reboots and updates) and
    applied at once. A custom gesture on a default's keys takes them (`InputGestureManager`); one of type
    `KEY_GESTURE_TYPE_PC_DISABLED` turns that default off and the keys go to the app.
    `KEY_GESTURE_TYPE_LANGUAGE_SWITCH_PREVIOUS` is the previous-language action (Ctrl+Shift+Space by default).
    Ctrl+Space, Ctrl+Shift+Space, Print Screen and F11 are handled in `KeyGestureController` code and are listed and
    changeable the same way. Settings reads the defaults with `InputManager.getDefaultInputGestures`.
  - The shortcuts list (Win+/) stays a viewer: defaults whose keys the user moved or turned off are hidden there, and
    the user's keyboard language keys show under Input.
