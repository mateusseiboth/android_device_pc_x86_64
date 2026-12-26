#!/system/bin/sh
# Checks the PC's AV1 hardware decoding three ways, to tell where a corrupt picture appears (#472).
#
#   su -c 'sh /path/to/pc-av1-check.sh [DIR | FILE...]'
#
#   DIR   the folder with the streams: .ivf files (and, for the bq mode, .webm/.mp4/.mkv with an AV1
#         track), each with a NAME.md5 beside it when there is a reference (default: this folder);
#   FILE  one or more streams, by path (a NAME.md5 beside one is its reference).
#
# The streams of the kit are three (any other file works the same):
#   sintel-720p-yt       1280x720, what the first kit decoded (the YouTube-like encode, film grain tables);
#   sintel-1080p         1920x1080, the size where tiles and the tiled layout differ most;
#   sintel-excerpt       2 to 3 minutes, to give the surfaces and buffers time to be reused.
#
# How to make the last two on a Linux host (nothing is downloaded by this script; SRC is the Sintel
# trailer, https://download.blender.org/durian/trailer/sintel_trailer-1080p.mp4, CC BY 3.0, or any
# source of the same size you already have):
#
#   ffmpeg -i SRC -t 10 -vf scale=1920:1080 -c:v libaom-av1 -cpu-used 6 -row-mt 1 -tile-columns 1 \
#          -g 240 -lag-in-frames 35 -an sintel-1080p.ivf
#   ffmpeg -ss 0:10 -t 150 -i SRC -c:v libaom-av1 -cpu-used 6 -row-mt 1 -tile-columns 1 \
#          -g 240 -lag-in-frames 35 -an sintel-excerpt.ivf        (a source shorter than that: loop it
#                                                                  with -stream_loop 2 before -i)
#   aomenc alternative:  ffmpeg -i SRC -pix_fmt yuv420p -f yuv4mpegpipe - | aomenc - --ivf --cpu-used=6 \
#          --row-mt=1 --tile-columns=1 --kf-max-dist=240 --lag-in-frames=35 -o sintel-excerpt.ivf
#   a webm for the bq mode (it also reads the .ivf, so this is only for comparing containers):
#          ffmpeg -i sintel-1080p.ivf -c copy sintel-1080p.webm
#   the reference pictures (one MD5 per shown picture, I420, film grain not applied as the bridge does):
#          ffmpeg -i sintel-1080p.ivf -f framemd5 -pix_fmt yuv420p - | awk '!/^#/ {gsub(",",""); print $NF}' > sintel-1080p.md5
#   (with dav1d as the decoder, so film grain is off; without a .md5 the script compares the readings
#   with each other, which still finds a reading that is wrong but not a decoder that is wrong.)
#
# Each stream is decoded three ways:
#   va  pc_vadec_try av1 linear: the picture read by the CPU through gralloc and by the VA driver from its
#       surface (vaGetImage). This is the decoder itself;
#   gl  pc_vadec_try av1 native FILE gl (and linear, too): the same picture read the way the GPU reads
#       the buffer, as an EGL image imported from its dmabuf (plane 0 R8, plane 1 GR88, with the
#       offsets, strides and modifier gralloc gives);
#   bq  pc_av1_bq_try: the Chrome path. The Codec2 decoder into an AImageReader (PRIVATE, GPU_SAMPLED_IMAGE
#       | COMPOSER_OVERLAY, 5 images), up to 4 held, 1 image in 7 dropped unread; each held image is read
#       by the GPU (RGB) when it is acquired and again before it is released, and a picture that
#       changed while held is reported.
#   vk  pc_av1_bq_try FILE vk: the Chrome path read the way Chrome's GPU process reads it on Vulkan (ANGLE
#       and Skia): each image's AHardwareBuffer imported with VK_ANDROID_external_memory_android_hardware_buffer
#       into the format or external format the driver reports, sampled through a VkSamplerYcbcrConversion
#       (identity model, so the samples come back as stored) and put back together as I420, compared with
#       the reference like va and gl. No image is dropped. A failed import names the Vulkan call and its error.
# After the streams one step collects the rest in the same run: the Vulkan device and driver (and
# vulkaninfo --summary when the system has it), the gralloc layout of a decoded frame (the decoder's
# PcOutputBlocks lines and what the vk mode was told for its first buffer), Mesa's messages, and Chrome's
# GPU process lines from the log (play a video in Chrome before the run to have them).
# The summary goes to the screen and to pc-av1-check.txt in DIR: attach that file to the issue. Its last
# four lines are one per path: va, gl, bq and vk.
#
# How to read it (the last lines of the file say it for your device):
#   va fails                   the decoder writes wrong pictures: driver or bridge, nothing past it matters;
#   va ok, gl fails            the decoder is right but the GPU reads the buffer differently: the layout
#                              the video driver (iHD) writes is not the one the graphics driver (iris)
#                              reads (modifier, offset, pitch or tiling);
#   va ok, gl ok, bq fails     the buffers are right and the layout is read right, but a picture changes
#                              while the app holds it: the image-reader path (rotation of the buffers
#                              of the AImageReader / SurfaceCache dropping a frame);
#   all three ok               the pictures are right at every step the bridge can see: look at Chrome
#                              itself and SurfaceFlinger (composition, overlay), with a screen recording.
#   va, gl, bq ok, vk fails    the buffers are right, but the Vulkan driver imports them differently from
#                              how gralloc laid them out (AHardwareBuffer import: planes, offsets, pitch,
#                              modifier), or does not import them at all ("error", the call is named).
#   all four ok                Chrome's own Vulkan read of the buffers is right too.
streams=
dir=
for arg in "$@"; do
    if [ -d "$arg" ]; then dir=$arg; elif [ -f "$arg" ]; then streams="$streams $arg"; fi
done
if [ -z "$dir" ] && [ -n "$streams" ]; then
    dir=$(dirname "$(echo $streams | cut -d' ' -f1)")
elif [ -z "$dir" ]; then
    dir=$(cd "$(dirname "$0")" && pwd)
fi
if [ -z "$streams" ]; then
    for f in "$dir"/*.ivf "$dir"/*.webm "$dir"/*.mp4 "$dir"/*.mkv; do
        [ -f "$f" ] && streams="$streams $f"
    done
fi
out=$dir/pc-av1-check.txt
tmp=/data/local/tmp/pc-av1-check
mkdir -p "$tmp"

# Chrome's state first, before the streams fill the log: its GPU process lines, the layout the decoder
# gave its buffers, and how SurfaceFlinger composes its video (GPU or a display plane). Chrome playing or
# paused on a video that glitches is what this is for; the lines go at the end of the file.
chrome=$(ps -A -o PID,NAME 2> /dev/null | grep -i -E 'chrom' | awk '{ print $1 }' | tr '\n' ' ')
logcat -d 2> /dev/null | grep -E 'chromium|cr_MediaCodec|ANGLE|GrPromiseImage|SharedImage|shared_image|c2\.pc\.|vulkan|Vulkan|MESA' |
    grep -v -E 'ev_root_ca_metadata|CONSOLE|cr_Linker|nativeloader|SystemConfig|avc: ' | tail -n 150 > "$tmp/chrome.log"
logcat -d -s PcOutputBlocks 2> /dev/null | grep -v '^-' | tail -n 10 > "$tmp/chrome-layout.log"
dumpsys SurfaceFlinger 2> /dev/null | awk '/HWC layers/ { on = 1 } on { print; n++ } on && /^$/ { on = 0 } n > 120 { exit }' > "$tmp/sf.txt"

# The tools: the kit's copies in bin/ beside this script when they run here (they are newer than the
# system's), else the system's. A vendor binary finds the vendor's libraries (libpc_vadec.so) only when it
# runs from a vendor directory, so the kit's pc_vadec_try runs from /data/local/tests/vendor, which the
# linker treats as one: from the kit's folder it did not even start (kit 4, "library libpc_vadec.so not
# found"). A copy built against a newer libpc_vadec than the system's does not start either, and then the
# system's tool is used.
here=$(cd "$(dirname "$0")" && pwd)
vendor_tmp=/data/local/tests/vendor/pc-av1-check
is_running() { "$1" 2>&1 | grep -q "usage: $(basename "$1")"; }
vatool=/vendor/bin/pc_vadec_try
if [ -f "$here/bin/pc_vadec_try" ] && mkdir -p "$vendor_tmp" &&
        cp "$here/bin/pc_vadec_try" "$vendor_tmp/" && chmod 755 "$vendor_tmp/pc_vadec_try" &&
        is_running "$vendor_tmp/pc_vadec_try"; then
    vatool=$vendor_tmp/pc_vadec_try
fi
bqtool=/system_ext/bin/pc_av1_bq_try
if [ -f "$here/bin/pc_av1_bq_try" ] && chmod 755 "$here/bin/pc_av1_bq_try" &&
        is_running "$here/bin/pc_av1_bq_try"; then
    bqtool=$here/bin/pc_av1_bq_try
fi

say() { echo "$*"; echo "$*" >> "$out"; }

: > "$out"
say "build: $(getprop ro.build.version.incremental)  gpu: $(getprop vendor.pc.gpu.render_node) $(cat /sys/class/drm/card*/device/uevent 2> /dev/null | grep -m1 PCI_ID)"
say "tools: $vatool $bqtool"
[ -x "$vatool" ] || { say "pc_vadec_try is missing ($vatool)"; exit 1; }
HAS_BQ=1
[ -x "$bqtool" ] || { HAS_BQ=0; say "pc_av1_bq_try is missing ($bqtool): no bq mode"; }
# The tool's gl mode (a seventh column) is there only in the kit-4 build.
"$vatool" 2>&1 | grep -q '\[gl\]' && HAS_GL=1 || HAS_GL=0
[ "$HAS_GL" = 1 ] || say "this pc_vadec_try has no gl mode"
# The tool's vk mode is there only in the kit-6 build.
HAS_VK=0
[ "$HAS_BQ" = 1 ] && "$bqtool" 2>&1 | grep -q '\[vk\]' && HAS_VK=1
[ "$HAS_VK" = 1 ] || say "this pc_av1_bq_try has no vk mode"
VA=ok GL=ok BQ=ok VK=ok
[ "$HAS_GL" = 1 ] || GL=skipped
[ "$HAS_BQ" = 1 ] || BQ=skipped
[ "$HAS_VK" = 1 ] || VK=skipped

# The first line where column COL of file GOT differs from the one-column list REF, as its number;
# "count WANT GOT" when one is shorter; nothing when all match.
first_difference() {
    awk -v col="$3" 'NR == FNR { want[FNR] = $1; n = FNR; next }
         { got = FNR; if (want[FNR] != $col) { print FNR; found = 1; exit } }
         END { if (!found && got != n) print "count", n, got + 0 }' "$1" "$2"
}

# How column COL of GOT compares with REF, as a sentence; the status is 0 when all match, 1 when not.
verdict() {
    ref=$1 got=$2 col=$3 label=$4
    diff=$(first_difference "$ref" "$got" "$col")
    case "$diff" in
        "") echo "$label: all $(wc -l < "$ref") pictures match"; return 0 ;;
        count*) echo "$label: $(echo "$diff" | cut -d' ' -f2) pictures expected, $(echo "$diff" | cut -d' ' -f3) decoded"; return 1 ;;
        *) echo "$label: picture $diff differs (expected $(sed -n "${diff}p" "$ref"), got $(awk -v n="$diff" -v col="$col" 'FNR == n { print $col }' "$got"), $(awk -v n="$diff" 'FNR == n { printf "buffer %s surface %s", $4, $6 }' "$got"))"; return 1 ;;
    esac
}

# The verdict of the vk mode (its MD5 is the third column, the one taken when the image was acquired).
vk_verdict() {
    diff=$(first_difference "$1" "$2" 3)
    case "$diff" in
        "") echo "all $(wc -l < "$1") pictures match"; return 0 ;;
        count*) echo "$(echo "$diff" | cut -d' ' -f2) pictures expected, $(echo "$diff" | cut -d' ' -f3) read"; return 1 ;;
        *) echo "picture $diff differs (expected $(sed -n "${diff}p" "$1"), got $(awk -v n="$diff" 'FNR == n { print $3 }' "$2"))"; return 1 ;;
    esac
}

# Marks mode VAR (VA, GL, BQ or VK) as VALUE: bad or error. A bad mode stays bad: a tool that decoded nothing
# for one stream does not hide a wrong picture in another.
mark() {
    eval "current=\$$1"
    case "$current/$2" in
        bad/*) ;;
        *) eval "$1=$2" ;;
    esac
}

# How many pictures differ in column COL, to tell one bad picture from all of them.
count_bad() {
    awk -v col="$3" 'NR == FNR { want[FNR] = $1; next } want[FNR] != $col { bad++ } END { print bad + 0 }' "$1" "$2"
}

for stream in $streams; do
    name=$(basename "$stream")
    name=${name%.*}
    ref=${stream%.*}.md5
    # The decoded streams are the .ivf; a container file only runs the bq mode.
    case "$stream" in
        *.ivf) IS_IVF=1 ;;
        *) IS_IVF=0 ;;
    esac
    say "== $name =="
    if [ "$IS_IVF" = 1 ]; then
        if [ "$HAS_GL" = 1 ]; then
            "$vatool" av1 linear "$stream" gl > "$tmp/$name.linear" 2> "$tmp/$name.linear.err"
        else
            "$vatool" av1 linear "$stream" > "$tmp/$name.linear" 2> "$tmp/$name.linear.err"
        fi
        status=$?
        say "$name decode: exit $status ($(tail -n 1 "$tmp/$name.linear.err"))"
        if [ "$status" != 0 ] && [ ! -s "$tmp/$name.linear" ]; then
            # The tool did not run or stopped before a picture: nothing about the GPU in that.
            say "$name va: the tool decoded nothing, so this stream is not judged"
            mark VA error
            [ "$HAS_GL" = 1 ] && mark GL error
        else
            if [ ! -f "$ref" ]; then
                # No reference: the CPU's reading through gralloc stands for it (it is the older, simpler one).
                ref=$tmp/$name.md5
                awk '{ print $1 }' "$tmp/$name.linear" > "$ref"
                say "$name: no .md5 beside it, the gralloc reading is the reference"
            fi
            line=$(verdict "$ref" "$tmp/$name.linear" 2 driver) || mark VA bad
            say "$name va linear: $line"
            if [ "$HAS_GL" = 1 ]; then
                line=$(verdict "$ref" "$tmp/$name.linear" 7 gl) || mark GL bad
                say "$name gl linear: $line"
                "$vatool" av1 native "$stream" gl > "$tmp/$name.native" 2> "$tmp/$name.native.err"
                say "$name native: exit $? ($(tail -n 1 "$tmp/$name.native.err"))"
                line=$(verdict "$ref" "$tmp/$name.native" 2 driver) || mark VA bad
                say "$name va native: $line"
                line=$(verdict "$ref" "$tmp/$name.native" 7 gl) || mark GL bad
                say "$name gl native: $line"
                bad=$(count_bad "$ref" "$tmp/$name.native" 7)
                if [ "$bad" != 0 ]; then
                    say "$name gl native: $bad of $(wc -l < "$ref") pictures differ; the first lines of the tool's output:"
                    head -n 3 "$tmp/$name.native" | while read -r row; do say "    $row"; done
                fi
            fi
        fi
    fi
    if [ "$HAS_BQ" = 1 ]; then
        "$bqtool" "$stream" > "$tmp/$name.bq" 2> "$tmp/$name.bq.err"
        status=$?
        changed=$(grep -c CHANGED "$tmp/$name.bq")
        dropped=$(awk '$5 == 1 { n++ } END { print n + 0 }' "$tmp/$name.bq")
        kept=$(awk '$5 == 0 { n++ } END { print n + 0 }' "$tmp/$name.bq")
        say "$name bq: exit $status, $kept images read, $dropped dropped, $changed changed while held ($(tail -n 1 "$tmp/$name.bq.err"))"
        if [ $((kept + dropped)) = 0 ]; then
            # No picture came out at all (kit 4's tool took no binder calls): nothing about the GPU.
            say "$name bq: no picture came out, so this stream is not judged"
            mark BQ error
        elif [ "$status" != 0 ] || [ "$changed" != 0 ]; then
            mark BQ bad
            grep CHANGED "$tmp/$name.bq" | head -n 5 | while read -r line; do say "    $line"; done
        fi
    fi
    if [ "$HAS_VK" = 1 ]; then
        "$bqtool" "$stream" vk > "$tmp/$name.vk" 2> "$tmp/$name.vk.err"
        status=$?
        read_ok=$(awk '$3 != "-" { n++ } END { print n + 0 }' "$tmp/$name.vk")
        unread=$(awk '$3 == "-" { n++ } END { print n + 0 }' "$tmp/$name.vk")
        changed=$(grep -c CHANGED "$tmp/$name.vk")
        say "$name vk: exit $status, $read_ok images read through Vulkan, $unread not read, $changed changed while held ($(tail -n 1 "$tmp/$name.vk.err"))"
        # The Vulkan calls that failed, and Mesa's own words on stderr (an import refused says why).
        grep -v '^done\|^FAILED\|^note:' "$tmp/$name.vk.err" | grep -i 'vk:.*VK_\|error\|imported\|import\|dimensions' |
            sort -u | head -n 6 | while read -r line; do say "    $line"; done
        if [ "$read_ok" = 0 ]; then
            say "$name vk: Vulkan read no image, so this stream is not judged by picture"
            mark VK error
        else
            if [ -f "$ref" ]; then
                line=$(vk_verdict "$ref" "$tmp/$name.vk") || mark VK bad
                say "$name vk: $line"
                bad=$(count_bad "$ref" "$tmp/$name.vk" 3)
                [ "$bad" != 0 ] && say "$name vk: $bad of $(wc -l < "$ref") pictures differ"
            else
                say "$name vk: no reference for this file, only checked for changes while held"
            fi
            [ "$changed" != 0 ] && mark VK bad
            [ "$unread" != 0 ] && mark VK bad
        fi
    fi
done

say "== summary =="
say "va (the decoder): $VA   gl (the GPU's read of the buffer): $GL   bq (the Chrome path): $BQ"
case "$VA/$GL/$BQ" in
    bad/*) say "va fails: the decoder itself writes wrong pictures (driver or bridge); nothing past it can be judged." ;;
    ok/bad/bad) say "gl and bq fail, va passes: the GPU reads the buffers differently from how the decoder wrote them (layout, iHD vs iris); bq fails for the same reason." ;;
    ok/bad/ok) say "only gl fails: the decoder is right and the Chrome path works, but a direct import reads the layout wrong: the layout the video driver (iHD) writes is not what the graphics driver (iris) reads." ;;
    ok/bad/*) say "gl fails, va passes: the GPU reads the buffers differently from how the decoder wrote them (layout, iHD vs iris); bq: $BQ." ;;
    ok/ok/bad) say "only bq fails: the buffers and their layout are right, but a picture changes while the app holds it: the AImageReader path (rotation of its buffers, or the surface cache dropping a frame)." ;;
    ok/ok/ok) say "all three pass: the pictures are right at every step the bridge can see; look at Chrome and SurfaceFlinger (composition, overlay)." ;;
    *error*) say "a tool decoded nothing here (va $VA, gl $GL, bq $BQ), so those steps are not judged; the lines above say which stream." ;;
    *) say "a mode was skipped (its tool is missing from this build): the verdict is partial." ;;
esac
case "$VA/$GL/$BQ/$VK" in
    bad/*) ;;
    *bad*/bad) say "vk fails as well: the same fault as the step before it." ;;
    ok/ok/ok/bad) say "only vk fails: the buffers are right and GLES reads them right, but the Vulkan driver imports them differently from how gralloc laid them out (planes, offsets, pitch or modifier): the path Chrome's GPU process takes." ;;
    */error) say "vk: Vulkan did not import the decoder's buffers (the failing call is above): Chrome's GPU process gets no picture either." ;;
    ok/ok/ok/ok) say "all four pass: Chrome's own Vulkan read of the buffers is right too." ;;
    */skipped) say "vk was skipped (its tool is missing from this build)." ;;
esac
say "done; driver messages: logcat -d -s pc_vadec | tail -50"
logcat -d -s pc_vadec 2> /dev/null | tail -50 >> "$out"

# The rest of what is needed, in the same run.
say "== system =="
say "hwvideo: $(getprop persist.vendor.pc.hwvideo)  vulkan: $(getprop ro.hardware.vulkan)  egl: $(getprop ro.hardware.egl)  gralloc: $(getprop ro.hardware.gralloc)  hwui: $(getprop debug.hwui.renderer)"
if [ "$HAS_VK" = 1 ]; then
    "$bqtool" --vkinfo 2>&1 | while read -r line; do say "$line"; done
fi
if command -v vulkaninfo > /dev/null 2>&1; then
    vulkaninfo --summary 2>&1 | head -n 60 >> "$out"
fi
say "== gralloc layout of a decoded frame =="
# What the decoder read from gralloc (format, modifier, strides, offsets), one line per layout.
logcat -d -s PcOutputBlocks 2> /dev/null | grep -v '^-' | tail -n 10 | while read -r line; do say "$line"; done
# What the Vulkan driver reported for the first buffer of each stream, and gralloc's CPU view of it.
for f in "$tmp"/*.vk.err; do
    [ -f "$f" ] || continue
    grep -m 1 '^vk: buffer' "$f" | while read -r line; do say "$(basename "$f" .vk.err): $line"; done
done
say "== Mesa =="
logcat -d -s MESA mesa radv anv 2> /dev/null | grep -v '^-' | tail -n 30 | while read -r line; do say "$line"; done
say "== Chrome =="
if [ -n "$chrome" ]; then
    say "Chrome processes when the check started: $chrome"
else
    say "Chrome was not open when the check started: these are the lines the log still had from it"
fi
cat "$tmp/chrome.log" >> "$out"
say "(Chrome's GPU process lines, the decoder's layout while Chrome played, and how SurfaceFlinger composed the screen are in pc-av1-check.txt)"
echo "-- PcOutputBlocks while Chrome played --" >> "$out"
cat "$tmp/chrome-layout.log" >> "$out"
echo "-- SurfaceFlinger, HWC layers --" >> "$out"
cat "$tmp/sf.txt" >> "$out"

say "== result =="
say "va: $VA"
say "gl: $GL"
say "bq: $BQ"
say "vk: $VK"
