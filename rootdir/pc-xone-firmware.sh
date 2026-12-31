#!/system/bin/sh
# Firmware of the Xbox Wireless Adapters for Windows (#704), which is Microsoft's and not ours to ship. The adapter is an
# MT7612U that runs Microsoft's firmware to talk GIP, the protocol of Xbox One and Series controllers, and xone
# (kernel/build_xone.sh) asks for it as xone_dongle_<product id>.bin when the adapter shows up. Microsoft publishes it in
# the adapter's Windows driver on Windows Update, a cabinet (.cab) with the firmware file in it: the PC the adapter is
# plugged into downloads that cabinet itself, as xone's own install/firmware.sh does on desktop Linux, and keeps the
# firmware in /metadata/pc-firmware/xone (the install folder, kept by updates). The kernel only looks in /vendor/firmware,
# which is read-only, so each file of the table has an empty placeholder there (device.mk, PRODUCT_COPY_FILES) and the
# stored file is bound over it.
#
# Two copies run, one in each half of SELinux's split (sepolicy/vendor/pc_firmware.te, private/pc_firmware_download.te).
# /vendor/bin's runs at post-fs (init.pc.rc: has init bind the files already stored, nothing else) and as "plugged"
# whenever an adapter is plugged in or is there at boot (pc-usb-modeswitch, which follows USB plugs, sets
# vendor.pc.xone.plugged, and init.pc.rc runs it) and once a download stored files (sys.pc.fw.xone.ready): it has init bind
# each stored file (only init may mount on vendor files: vendor.pc.bind.fw_<name>, pc-platform.rc), binds the adapter to
# xone again, and asks for a missing file (vendor.pc.fw.xone.wanted and .asked). /system_ext/bin's runs as "download"
# (service pc-xone-firmware, pc-platform.rc) and downloads what was asked for (curl and dumpsys are platform programs), then
# sets sys.pc.fw.xone.ready. Only the file of an adapter that is plugged in is downloaded, so any other PC is left alone.
# The download needs a working network (about 200 KB, metered or not: the person just plugged the adapter in to use it),
# retries with a growing delay (30 s up to 10 min) and gives up until the next plug or boot.
# persist.vendor.pc.xonefw.download=0 turns it off. The cabinet is checked against its pinned SHA-256 before it is
# opened, the firmware file inside it against its own, and the stored file again at every start. The cabinet is unpacked
# by pc-cabextract (external/libmspack: toybox cannot read cabinets; Microsoft compresses these with LZX).
# xone asks for the file for 30 s after the adapter shows up and then gives up: after a download (or a first bind) the
# adapter is bound to xone-dongle again, so it asks once more. Every step goes to logcat (logcat -s pc-xone-firmware);
# vendor.pc.xone.state is downloading, installed or failed (the download half sets sys.pc.fw.xone.state, which init.pc.rc
# copies there).
CACERTS=/system/etc/security/cacerts
CABEXTRACT=/system_ext/bin/pc-cabextract
store=/metadata/pc-firmware/xone
target=/vendor/firmware
DRIVER=/sys/bus/usb/drivers/xone-dongle
TAG=pc-xone-firmware
mode=${1:-apply}

# product-id member URL cabinet-sha256 file-sha256 (USB vendor 045e; the stored file is xone_dongle_<product-id>.bin).
# The cabinets and files are the ones xone's install/firmware.sh pins (dlundqvist/xone, 071ad3e), from Microsoft's
# Windows Update catalog: 02e6 the first adapter (2017-03, 70008 bytes), 02fe the second, smaller one (2017-07, 70620
# bytes), 02f9 the built-in adapter of ASUS and Lenovo PCs (2017-06, 73520 bytes), 091e the Surface Book 2's (2017-08,
# 74708 bytes).
TABLE='
02e6 FW_ACC_00U.bin https://catalog.s.download.windowsupdate.com/d/msdownload/update/driver/drvs/2017/03/2ea9591b-f751-442c-80ce-8f4692cdc67b_6b555a3a288153cf04aec6e03cba360afe2fce34.cab d89a72e8dc10b7c4f16d5c887fe7f54c34c22005ac1f360704d5d9462258ef32 080ce4091e53a4ef3e5fe29939f51fd91f46d6a88be6d67eb6e99a5723b3a223
02fe FW_ACC_00U.bin https://catalog.s.download.windowsupdate.com/c/msdownload/update/driver/drvs/2017/07/1cd6a87c-623f-4407-a52d-c31be49e925c_e19f60808bdcbfbd3c3df6be3e71ffc52e43261e.cab 65736a84ff4036645b8f8ec602bed91ab6353019c9cb3233decab9feec0f6f04 48084d9fa53b9bb04358f3bb127b7495dc8f7bb0b3ca1437bd24ef2b6eabdf66
02f9 FW_ACC_CL.bin https://catalog.s.download.windowsupdate.com/c/msdownload/update/driver/drvs/2017/06/1dbd7cb4-53bc-4857-a5b0-5955c8acaf71_9081931e7d664429a93ffda0db41b7545b7ac257.cab 90dd91fb67460d387407fd8109c0e7d0f18f4b659be0f62db858a1849ead2ee0 0023a7bae02974834500c665a281e25b1ba52c9226c84989f9084fa5ce591d9b
091e FW_ACC_BR.bin https://catalog.s.download.windowsupdate.com/d/msdownload/update/driver/drvs/2017/08/aeff215c-3bc4-4d36-a3ea-e14bfa8fa9d2_e58550c4f74a27e51e5cb6868b10ff633fa77164.cab 5a8fbad9521e58cc697a8734720ca497673098022d61d91a88be433002ccd8f2 e2710daf81e7b36d35985348f68a81d18bc537a2b0c508ffdfde6ac3eae1bad7
'

note() { log -t "$TAG" "$*" 2> /dev/null; echo "$TAG: $*" > /dev/kmsg 2> /dev/null; }

is_valid() { [ -f "$1" ] && [ "$(sha256sum "$1" | cut -d' ' -f1)" = "$2" ]; }
# /proc/mounts names the mount point by its real path (/vendor is a link to /system/vendor here), as in pc-ish-firmware.sh.
is_bound() { grep -qF " $(readlink -f "$target/$1") " /proc/mounts; }

# bind_through_init NAME: init binds the stored file over $target/NAME (pc-platform.rc's vendor.pc.bind.fw_<NAME, an
# underscore for each character but letters and digits>). Waits up to a minute for the mount.
bind_through_init() {
    setprop "vendor.pc.bind.fw_$(echo "$1" | tr 'A-Z' 'a-z' | sed 's/[^a-z0-9]/_/g')" 1 || return 1
    for _ in $(seq 120); do
        is_bound "$1" && return 0
        sleep 0.5
    done
    return 1
}

# A default network the system has validated (Wi-Fi, Ethernet or mobile, metered or not).
is_online() {
    net=$(dumpsys connectivity 2> /dev/null | grep -m1 'Active default network' | sed 's/.*: *//')
    [ -n "$net" ] && [ "$net" != none ] || return 1
    dumpsys connectivity 2> /dev/null | grep -m1 "NetworkAgentInfo.*network{$net}" | grep -q VALIDATED
}

# adapters PID: the sysfs folders of the plugged USB devices 045e:PID.
adapters() {
    for dev in /sys/bus/usb/devices/*; do
        [ "$(cat "$dev/idVendor" 2> /dev/null)" = 045e ] && [ "$(cat "$dev/idProduct" 2> /dev/null)" = "$1" ] && echo "$dev"
    done
}

# One try for product $1 (member $2, URL $3, cabinet sum $4, file sum $5). 0 when the file is stored.
fetch() {
    cab=$(mktemp "$store/cab.XXXXXX") || { note "cannot write $store"; return 1; }
    curl -sSL --capath "$CACERTS" --connect-timeout 20 --max-time 120 -f -o "$cab" "$3" 2> "$cab.err"
    code=$?
    [ "$code" -eq 0 ] || { note "curl exit $code: $(cat "$cab.err") (date: $(date))"; rm -f "$cab" "$cab.err"; return 1; }
    is_valid "$cab" "$4" || { note "the cabinet's checksum does not match, not used"; rm -f "$cab" "$cab.err"; return 1; }
    "$CABEXTRACT" "$cab" "$2" "$cab.bin" 2> "$cab.err" || note "$(cat "$cab.err")"
    rm -f "$cab" "$cab.err"
    is_valid "$cab.bin" "$5" || { note "$2 in the cabinet is not the expected file, not used"; rm -f "$cab.bin"; return 1; }
    chmod 0644 "$cab.bin" && mv "$cab.bin" "$store/xone_dongle_$1.bin" || { note "cannot store it"; rm -f "$cab.bin"; return 1; }
    note "xone_dongle_$1.bin: downloaded and checked"
}

# Waits for the network and fetches the cabinet. 0 when the file is stored.
download() {
    [ "$(getprop persist.vendor.pc.xonefw.download 1)" = 0 ] && { note "download turned off"; return 1; }
    mkdir -p "$store" || { note "cannot make $store"; return 1; }
    delay=30
    for attempt in 1 2 3 4 5 6 7; do
        is_online && fetch "$@" && return 0
        note "try $attempt of 7 failed or no network, again in $delay s"
        sleep "$delay"
        delay=$((delay * 2 > 600 ? 600 : delay * 2))
    done
    note "gave up until the adapter is plugged in again or the next boot"
    return 1
}

# Binds the adapters 045e:$1 to xone-dongle again, so the driver asks for the firmware once more.
rebind() {
    [ -d "$DRIVER" ] || /system/bin/modprobe -d /vendor/lib/modules xone_dongle 2> /dev/null
    for dev in $(adapters "$1"); do
        for intf in "$dev/${dev##*/}":*; do
            [ -e "$intf" ] || continue
            id=${intf##*/}
            [ -e "$DRIVER/$id" ] && echo "$id" > "$DRIVER/unbind" 2> /dev/null
            echo "$id" > "$DRIVER/bind" 2> /dev/null && note "$id bound to xone-dongle again"
        done
    done
}

# Each plug sets the trigger to 1 again (init.pc.rc starts this service on that change).
[ "$mode" = plugged ] && setprop vendor.pc.xone.plugged 0

# The table goes through a pipe, not a here-document: at post-fs an encrypted /data has no key yet, and sh writes a
# here-document to a file in /data/local (pc-ish-firmware.sh, #448).
printf '%s\n' "$TABLE" | {
    status=0
    wanted=
    stored=
    while read -r pid member url cab_sha file_sha; do
        [ -n "$pid" ] || continue
        name=xone_dongle_$pid.bin
        if [ "$mode" = download ]; then
            case " $(getprop vendor.pc.fw.xone.wanted) " in *" $pid "*) ;; *) continue ;; esac
            is_valid "$store/$name" "$file_sha" && continue
            rm -f "$store/$name"
            [ -n "$(adapters "$pid")" ] || continue
            for tool in curl sha256sum mktemp cut "$CABEXTRACT"; do
                command -v "$tool" > /dev/null 2>&1 || { note "$tool is missing from this system"; setprop sys.pc.fw.xone.state failed; exit 1; }
            done
            setprop sys.pc.fw.xone.state downloading
            download "$pid" "$member" "$url" "$cab_sha" "$file_sha" || { setprop sys.pc.fw.xone.state failed; status=1; continue; }
            stored=1
            continue
        fi
        fresh=0
        if ! is_valid "$store/$name" "$file_sha"; then
            [ "$mode" = plugged ] && [ -n "$(adapters "$pid")" ] && wanted="$wanted $pid"
            continue
        fi
        if ! is_bound "$name"; then
            bind_through_init "$name" || { note "init did not bind $name"; status=1; continue; }
            note "$name bound ($mode)"
            fresh=1
        fi
        [ "$mode" = plugged ] || continue
        [ -n "$(adapters "$pid")" ] || continue
        setprop vendor.pc.xone.state installed
        [ "$fresh" = 1 ] && rebind "$pid"
    done
    # The download half starts on asked (pc-platform.rc), a new value each time, and reads the product ids in wanted.
    [ -n "$wanted" ] && setprop vendor.pc.fw.xone.wanted "${wanted# }" && setprop vendor.pc.fw.xone.asked "$(cut -d' ' -f1 /proc/uptime)"
    [ -n "$stored" ] && setprop sys.pc.fw.xone.ready "$(cut -d' ' -f1 /proc/uptime)"
    exit "$status"
}
