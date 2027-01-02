#!/system/bin/sh
# Touchscreen firmware that is not ours to ship, for the PCs of the table below.
# The Mobile Demand Flex10A (Silead GSL3680, ACPI MSSL1680:00, #294) has no firmware in linux-firmware, and the one that
# fits its panel is in the maker's Windows driver package, which the reporter published. The PC downloads that package
# itself, as pc-bt-firmware.sh and the FaceTime HD camera do, takes SileadTouch.fw out of it and converts it to the
# format silead_ts loads. The Gateway GWTC116-2 (ACPI MSSL1680:00) has none either: its file, cut out of the Windows
# driver SileadTouch.sys, is already in that format in the repository of the owner who made it
# (andymenard/gwtc116-linux), pinned to a commit. The EXO WinArt WP13 (ACPI MSSL1680:00, #779) has none either: its
# mssl1680.fw, from the tablet's Windows driver, is also in that format, in a zip the reporter attached to the issue.
# The result stays in /metadata/pc-firmware/silead (the install folder, kept by updates). The kernel only looks in
# /vendor/firmware, which is read-only, so the name has an empty placeholder there (device.mk, PRODUCT_COPY_FILES) and
# the stored file is bound over it.
#
# Runs at post-fs (init.pc.rc: binds a file already stored, nothing else) and with "download" once the system is up
# (service pc-touch-firmware, boot_completed). Does nothing on a PC that is not in the table (DMI vendor / product).
# The download waits for an unmetered network, retries with a growing delay (30 s up to 10 min) and gives up until the
# next boot. A file on raw.githubusercontent.com, which some countries block (China, #579), is fetched from jsDelivr's
# mirror of the same commit when GitHub fails. persist.vendor.pc.touchfw.download=0 turns it off. The zip (when ZIP_SHA
# is set), the file inside it and the converted file are checked against pinned SHA-256 sums. Every step goes to logcat
# (logcat -s pc-touch-firmware).
# After the file is bound, silead_ts is bound to its device again, once per boot (marker in /dev, a tmpfs).
#
# The Flex10A's conversion (what onitake/gsl-firmware tools/unscramble does): every byte of SileadTouch.fw XOR 0x88 is
# C source, and the {address,value} pairs of GSL_TS_CFG in it are written as packed little-endian 32-bit pairs, the format of
# mainline silead.c (5280 pairs, 42240 bytes). Done with od, awk and xxd, which the image has.
CACERTS=/system/etc/security/cacerts
store=/metadata/pc-firmware/silead
target=/vendor/firmware/silead
TAG=pc-touch-firmware
mode=${1:-apply}

# NAME: the firmware-name of touchscreen_dmi (kernel/patches), FW_SHA: the sum of the file silead_ts loads, fetch: how
# to get it. For a zip (fetch_package): RAW_GLOB, the file in it (unzip takes a glob); RAW_SHA, its sum; ZIP_SHA, the
# zip's sum (optional); convert, how that file becomes the one silead_ts loads.
case "$(cat /sys/class/dmi/id/sys_vendor 2> /dev/null)/$(cat /sys/class/dmi/id/product_name 2> /dev/null)" in
    MobileDemand/Flex10A)
        # The reporter's package on issue #294 and the sums of the file inside it and of the converted file.
        NAME=gsl3680-mobiledemand-flex10a.fw
        URL=https://github.com/user-attachments/files/36326510/Silead_touchpad.drivers.zip
        ZIP_SHA=8db5939f663a16d1b7734f82f2ef7c298faed88b86b2ebcf43bfaead9ea8fc9f
        RAW_SHA=cb0512080633805056f0aeef398935f2ba8b5ada5f28eb499ff9d8865d1adef3
        FW_SHA=61562824a9533343000d7ff5b389bec9494bc64db3328e04382888267b9419af
        # The glob also covers the Chinese folder name of the package.
        RAW_GLOB='*/SileadTouch.fw'
        fetch=fetch_package
        convert=unscramble
        TOOLS="unzip od awk xxd"
        ;;
    "GPU Company/GWTC116-2")
        NAME=mssl1680-gateway-gwtc116-2.fw
        URL=https://raw.githubusercontent.com/andymenard/gwtc116-linux/093df591c179baef4976307837d12b2a966ca5e9/firmware/silead/mssl1680.fw
        FW_SHA=fb36a08e3c52db26eb7fa952bf52400dacb599973e7394f3ac8baaffac40213e
        fetch=fetch_file
        TOOLS=
        ;;
    "EXO S.A./WinArt_WP13")
        # The reporter's zip on issue #779; only the file inside it is pinned. Its mssl1680.fw needs no conversion.
        NAME=mssl1680-exo-winart-wp13.fw
        # PLACEHOLDER (#779): the link of the zip attached to the issue goes here.
        URL=https://github.com/user-attachments/files/PLACEHOLDER-779/exo-winart-wp13-touch.zip
        RAW_GLOB='*mssl1680.fw'
        RAW_SHA=8a16a3feafe4f439187f825d3f87995e1ff79cae8ff30a936ae4bfbad56d5bad
        FW_SHA=$RAW_SHA
        fetch=fetch_package
        convert=keep
        TOOLS=unzip
        ;;
    *) exit 0 ;;
esac
DEVICE=i2c-MSSL1680:00
DRIVER=/sys/bus/i2c/drivers/silead_ts

note() { log -t "$TAG" "$*" 2> /dev/null; echo "$TAG: $*" > /dev/kmsg 2> /dev/null; }

is_valid() { [ -f "$1" ] && [ "$(sha256sum "$1" | cut -d' ' -f1)" = "$2" ]; }
is_bound() { grep -qF " $target/$NAME " /proc/mounts; }

# The network is there and not metered (Wi-Fi or Ethernet the person did not mark as metered). Partial connectivity
# counts: Android's check reaches Google over HTTPS, which China blocks, so a working network there never gets VALIDATED
# (#579). The file is checked against its sha256 either way.
is_unmetered() {
    net=$(dumpsys connectivity 2> /dev/null | grep -m1 'Active default network' | sed 's/.*: *//')
    [ -n "$net" ] && [ "$net" != none ] || return 1
    dumpsys connectivity 2> /dev/null | grep "NetworkAgentInfo.*network{$net}" | grep -m1 NOT_METERED |
        grep -qE 'VALIDATED|PARTIAL_CONNECTIVITY'
}

# mirror_of URL: the same file at the same commit on jsDelivr's GitHub mirror, for a URL on raw.githubusercontent.com
# (https://raw.githubusercontent.com/OWNER/REPO/COMMIT/PATH). Nothing for any other URL.
mirror_of() {
    case "$1" in
        https://raw.githubusercontent.com/*/*/*/?*) ;;
        *) return 0 ;;
    esac
    rest=${1#https://raw.githubusercontent.com/}
    owner=${rest%%/*}
    rest=${rest#*/}
    repo=${rest%%/*}
    rest=${rest#*/}
    commit=${rest%%/*}
    echo "https://cdn.jsdelivr.net/gh/$owner/$repo@$commit/${rest#*/}"
}

# $1 (the decoded C source, one byte per number) -> the {address,value} pairs of GSL_TS_CFG as little-endian hex,
# one pair per line. Bytes of 128 or more are the Chinese comments and carry nothing. xor(): b ^ 0x88.
pairs_from_raw() {
    od -An -v -tu1 "$1" | awk '
    function xor(b) { b = (b >= 128) ? b - 128 : b + 128; return (int(b / 8) % 2) ? b - 8 : b + 8 }
    function le(h) { h = substr("00000000" h, length(h) + 1); return substr(h, 7, 2) substr(h, 5, 2) substr(h, 3, 2) substr(h, 1, 2) }
    function line(text) {
        if (text ~ /GSL_TS_CFG/) { on = 1; return }
        if (!on || text !~ /^\{0x[0-9a-fA-F]+,0x[0-9a-fA-F]+\}/) return
        sub(/^\{0x/, "", text); split(text, part, /,0x|\}/)
        print le(tolower(part[1])) le(tolower(part[2]))
    }
    { for (i = 1; i <= NF; i++) {
        c = xor($i)
        if (c == 10) { line(text); text = "" }
        else if (c > 32 && c < 127) text = text sprintf("%c", c)
    } }'
}

# Downloads URL (or its mirror) to the file $1.
get_url() {
    mirror=$(mirror_of "$URL")
    for url in "$URL" ${mirror:+"$mirror"}; do
        curl -sSL --capath "$CACERTS" --connect-timeout 20 --max-time 120 -f -o "$1" "$url" 2> "$1.err" &&
            { rm -f "$1.err"; note "downloaded $url"; return 0; }
        code=$?
        note "curl exit $code from $url: $(cat "$1.err") (date: $(date))"
    done
    rm -f "$1" "$1.err"
    return 1
}

# One try each. 0 when the firmware is stored.
# URL is the firmware itself.
fetch_file() {
    file=$(mktemp "$store/fw.XXXXXX") || { note "cannot write $store"; return 1; }
    get_url "$file" || return 1
    is_valid "$file" "$FW_SHA" || { note "the firmware's checksum does not match, not used"; rm -f "$file"; return 1; }
    chmod 0644 "$file" && mv "$file" "$store/$NAME" || { note "cannot store it"; rm -f "$file"; return 1; }
    note "$NAME: downloaded and checked"
}

# convert: the file taken from the zip ($1) to the one silead_ts loads ($2).
# The maker's SileadTouch.fw: scrambled C source with the pairs in it.
unscramble() { pairs_from_raw "$1" | xxd -r -p > "$2"; }
# A file already in the format of silead_ts.
keep() { cp "$1" "$2"; }

# URL is a zip with the file RAW_GLOB in it.
fetch_package() {
    zip=$(mktemp "$store/zip.XXXXXX") || { note "cannot write $store"; return 1; }
    get_url "$zip" || return 1
    [ -z "$ZIP_SHA" ] || is_valid "$zip" "$ZIP_SHA" ||
        { note "the package's checksum does not match, not used"; rm -f "$zip"; return 1; }
    raw=$zip.raw
    unzip -p "$zip" "$RAW_GLOB" > "$raw" 2> /dev/null
    rm -f "$zip"
    is_valid "$raw" "$RAW_SHA" || { note "$RAW_GLOB in the package is not the expected file, not used"; rm -f "$raw"; return 1; }
    $convert "$raw" "$raw.fw"
    rm -f "$raw"
    is_valid "$raw.fw" "$FW_SHA" || { note "the converted firmware does not match, not installed"; rm -f "$raw.fw"; return 1; }
    chmod 0644 "$raw.fw" && mv "$raw.fw" "$store/$NAME" || { note "cannot store it"; rm -f "$raw.fw"; return 1; }
    note "$NAME: downloaded, converted and checked"
}

# Waits for the network and fetches the firmware. 0 when the file is stored.
download() {
    [ "$(getprop persist.vendor.pc.touchfw.download 1)" = 0 ] && { note "download turned off"; return 1; }
    mkdir -p "$store" || { note "cannot make $store"; return 1; }
    delay=30
    for attempt in 1 2 3 4 5 6 7; do
        is_unmetered && $fetch && return 0
        note "try $attempt of 7 failed or no unmetered network, again in $delay s"
        sleep "$delay"
        delay=$((delay * 2 > 600 ? 600 : delay * 2))
    done
    note "gave up until the next boot"
    return 1
}

# Binds the stored file over the placeholder, then binds silead_ts to the touchscreen again, once per boot.
install() {
    is_bound || mount -o bind,ro "$store/$NAME" "$target/$NAME" || { note "cannot bind it"; return 1; }
    marker=/dev/pc-touch-firmware-done
    [ -e "$marker" ] && return 0
    [ -d "/sys/bus/i2c/devices/$DEVICE" ] || return 0
    : > "$marker"
    note "firmware in place, binding silead_ts again"
    echo "$DEVICE" > "$DRIVER/unbind" 2> /dev/null
    echo "$DEVICE" > "$DRIVER/bind" || note "cannot bind silead_ts (is the module loaded?)"
}

is_valid "$store/$NAME" "$FW_SHA" || rm -f "$store/$NAME"
if [ ! -f "$store/$NAME" ]; then
    [ "$mode" = download ] || exit 0
    for tool in curl sha256sum mktemp cut $TOOLS; do
        command -v "$tool" > /dev/null 2>&1 || { note "$tool is missing from this system"; exit 1; }
    done
    download || exit 1
fi
install
