#!/system/bin/sh
# Firmware of the Intel Integrated Sensor Hub (ISH) that is not ours to ship. A ChromeOS laptop's ISH has no firmware
# of its own to run: the kernel (ishtp-fw-loader) loads it from the file named by the "firmware-name" property of the
# ISH in the ACPI tables, intel/<board>_ish.bin, and that file comes with ChromeOS, not with linux-firmware (the Dell
# Latitude 7410 Chromebook Enterprise, drallion, asks for intel/drallion_ish.bin, #448). Without it the ISH stays
# silent and the accelerometers, gyroscope, magnetometer and lid angle of the ChromeOS EC never show up.
# The PC downloads the file itself, as pc-touch-firmware.sh and pc-bt-firmware.sh do for theirs, and keeps it in
# /metadata/pc-firmware/ish (the install folder, kept by updates). The kernel only looks in /vendor/firmware, which is
# read-only, so each file in the table has an empty placeholder there (device.mk, PRODUCT_COPY_FILES) and the stored
# file is bound over it.
#
# Two copies run, one in each half of SELinux's split (sepolicy/vendor/pc_firmware.te, private/pc_firmware_download.te):
# /vendor/bin's at post-fs (init.pc.rc) has init bind a stored file (only init may mount on vendor files:
# vendor.pc.bind.fw_intel_<name>, pc-platform.rc) and binds the ISH again, or asks for the file (vendor.pc.fw.ish.wanted
# and .asked), and runs again once it is stored (sys.pc.fw.ish.ready, init.pc.rc); /system_ext/bin's with "download" once
# the system is up (service pc-ish-firmware, pc-platform.rc) downloads what was asked for (curl, unzip and dumpsys are
# platform programs) and sets sys.pc.fw.ish.ready. The file to get is the one of this board (its DMI board name, the same
# board the ACPI "firmware-name" is made for) when the PC has an ISH, so any other PC is left alone. A stored file is
# bound for the board alone, before the ISH is on its driver if need be. The kernel's
# "Direct firmware load for intel/..." line was the test before: by boot_completed the audit messages had pushed it
# out of the kernel log, and the download never started (#448).
# The download waits for an unmetered network, retries with a growing delay (30 s up to 10 min) and gives up until the
# next boot. persist.vendor.pc.ishfw.download=0 turns it off. The zip and the file inside it are checked against pinned
# SHA-256 sums, and the stored file again at every start. Every step goes to logcat (logcat -s pc-ish-firmware).
# When the ISH runs no firmware once the file is in place (only the loader's client is on the ishtp bus), the ISH is
# bound to its driver again, once per boot (marker in /dev/pc-firmware, a tmpfs), so a file the hub rejects cannot loop.
CACERTS=/system/etc/security/cacerts
store=/metadata/pc-firmware/ish
target=/vendor/firmware/intel
DRIVER=/sys/bus/pci/drivers/intel_ish_ipc
TAG=pc-ish-firmware
mode=${1:-apply}

# board file URL zip-sha256 file-sha256 (the file is the only one in the zip; board is /sys/class/dmi/id/board_name).
# The reporter's package on issue #448, kept on our download server.
TABLE='
Drallion drallion_ish.bin https://download.capivapp.com.br/firmware/ish/drallion_ish.zip d25046dad26e6ff37aa7614c24c7a7639740326118c75703856dfafbf9cc607b 2a70cb304fd0abe6f217675858be17edffef2ca24b8912ea299b2eab0a66b98d
'

note() { log -t "$TAG" "$*" 2> /dev/null; echo "$TAG: $*" > /dev/kmsg 2> /dev/null; }

is_valid() { [ -f "$1" ] && [ "$(sha256sum "$1" | cut -d' ' -f1)" = "$2" ]; }
# /proc/mounts names the mount point by its real path (/vendor is a link to /system/vendor here): looked up by the
# /vendor path the bound file never showed as bound, and every run bound it once more over the last one.
is_bound() { grep -qF " $(readlink -f "$target/$1") " /proc/mounts; }

# bind_through_init NAME: init binds the stored file over $target/NAME (pc-platform.rc's vendor.pc.bind.fw_intel_<NAME,
# an underscore for each character but letters and digits>). Waits up to a minute for the mount.
bind_through_init() {
    setprop "vendor.pc.bind.fw_$(echo "intel/$1" | tr 'A-Z' 'a-z' | sed 's/[^a-z0-9]/_/g')" 1 || return 1
    for _ in $(seq 120); do
        is_bound "$1" && return 0
        sleep 0.5
    done
    return 1
}

# The network is there and not metered (Wi-Fi or Ethernet the person did not mark as metered).
is_unmetered() {
    net=$(dumpsys connectivity 2> /dev/null | grep -m1 'Active default network' | sed 's/.*: *//')
    [ -n "$net" ] && [ "$net" != none ] || return 1
    dumpsys connectivity 2> /dev/null | grep "NetworkAgentInfo.*network{$net}" | grep -m1 NOT_METERED | grep -q VALIDATED
}

LOADER_CLIENT='{C804D06A-55BD-4EA7-ADED-1E31228C76DC}'
ISHTP=/sys/bus/ishtp/devices

# Is this the board $1?
is_board() { [ "$(cat /sys/class/dmi/id/board_name 2> /dev/null)" = "$1" ]; }

# Is the ISH on its driver? At post-fs it can still be probing (intel_ish_ipc takes about a second), and then it reads
# the file the run below already bound when its loader asks for it.
has_ish() {
    for device in "$DRIVER"/0000:*; do [ -e "$device" ] && return 0; done
    return 1
}

# Does the ISH run its firmware? Without it only the loader's client is on the ishtp bus; with it the firmware's own
# clients (the ChromeOS EC's, the sensors') show up next to it.
is_running() {
    for client in "$ISHTP"/*; do
        [ -e "$client" ] || continue
        case "${client##*/}" in *"$LOADER_CLIENT"*) ;; *) return 0 ;; esac
    done
    return 1
}

# One try for $1 (URL $2, zip sum $3, file sum $4). 0 when the file is stored.
fetch() {
    zip=$(mktemp "$store/zip.XXXXXX") || { note "cannot write $store"; return 1; }
    curl -sSL --capath "$CACERTS" --connect-timeout 20 --max-time 120 -f -o "$zip" "$2" 2> "$zip.err"
    code=$?
    [ "$code" -eq 0 ] || { note "curl exit $code: $(cat "$zip.err") (date: $(date))"; rm -f "$zip" "$zip.err"; return 1; }
    rm -f "$zip.err"
    is_valid "$zip" "$3" || { note "the package's checksum does not match, not used"; rm -f "$zip"; return 1; }
    unzip -p "$zip" "$1" > "$zip.bin" 2> /dev/null
    rm -f "$zip"
    is_valid "$zip.bin" "$4" || { note "$1 in the package is not the expected file, not used"; rm -f "$zip.bin"; return 1; }
    chmod 0644 "$zip.bin" && mv "$zip.bin" "$store/$1" || { note "cannot store it"; rm -f "$zip.bin"; return 1; }
    note "$1: downloaded and checked"
}

# Waits for the network and fetches the package. 0 when the file is stored.
download() {
    [ "$(getprop persist.vendor.pc.ishfw.download 1)" = 0 ] && { note "download turned off"; return 1; }
    mkdir -p "$store" || { note "cannot make $store"; return 1; }
    delay=30
    for attempt in 1 2 3 4 5 6 7; do
        is_unmetered && fetch "$@" && return 0
        note "try $attempt of 7 failed or no unmetered network, again in $delay s"
        sleep "$delay"
        delay=$((delay * 2 > 600 ? 600 : delay * 2))
    done
    note "gave up until the next boot"
    return 1
}

# Binds the stored file $1 over the placeholder, then binds the ISH to its driver again, once per boot, if it runs no
# firmware (its loader asked for the file before it was there). An ISH not on its driver yet is left to its own probe.
install() {
    if ! is_bound "$1"; then
        bind_through_init "$1" || { note "init did not bind $1"; return 1; }
        note "$1 bound ($mode)"
    fi
    marker=/dev/pc-firmware/ish-done
    [ -e "$marker" ] && return 0
    has_ish || { note "$1 in place, the ISH is not on its driver yet"; return 0; }
    is_running && return 0
    : > "$marker"
    for device in "$DRIVER"/0000:*; do
        [ -e "$device" ] || continue
        id=${device##*/}
        note "$1 in place, binding $id again"
        echo "$id" > "$DRIVER/unbind" 2> /dev/null
        echo "$id" > "$DRIVER/bind" || note "cannot bind $id"
    done
}

# The table goes through a pipe, not a here-document: sh (mksh) writes a here-document to a file in /data/local, and at
# post-fs an encrypted /data has no key yet, so the file cannot be made and the loop never ran. The run exited with
# status 1 and logged nothing: the stored file was not bound, the ISH was not bound again, the sensors HAL saw only the
# empty placeholder and gave SensorService an empty list, and the hub came up only with the download run at
# boot_completed, too late for that list (#448).
printf '%s\n' "$TABLE" | {
    status=0
    wanted=
    stored=
    while read -r board name url zip_sha file_sha; do
        [ -n "$name" ] || continue
        is_board "$board" || continue
        if [ "$mode" = download ]; then
            case " $(getprop vendor.pc.fw.ish.wanted) " in *" $name "*) ;; *) continue ;; esac
            is_valid "$store/$name" "$file_sha" && continue
            rm -f "$store/$name"
            has_ish || continue
            for tool in curl sha256sum mktemp cut unzip; do
                command -v "$tool" > /dev/null 2>&1 || { note "$tool is missing from this system"; exit 1; }
            done
            download "$name" "$url" "$zip_sha" "$file_sha" || exit 1
            stored=1
            continue
        fi
        if ! is_valid "$store/$name" "$file_sha"; then
            # Asked for the board alone: the ISH may not be on its driver yet at post-fs; the download half checks it.
            wanted="$wanted $name"
            continue
        fi
        install "$name" || status=1
    done
    # The download half starts on asked (pc-platform.rc), a new value each time, and reads the names in wanted.
    [ -n "$wanted" ] && setprop vendor.pc.fw.ish.wanted "${wanted# }" && setprop vendor.pc.fw.ish.asked "$(cut -d' ' -f1 /proc/uptime)"
    [ -n "$stored" ] && setprop sys.pc.fw.ish.ready "$(cut -d' ' -f1 /proc/uptime)"
    exit "$status"
}
