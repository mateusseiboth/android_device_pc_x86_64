#!/system/bin/sh
# Bluetooth patches that linux-firmware does not have and that are not ours to ship: Broadcom's WIDCOMM license forbids
# redistribution of its .hcd files, and MediaTek has not released the MT7927's (MT6639) Bluetooth firmware for
# redistribution (linux-firmware has its Wi-Fi files only). The PC that owns the controller downloads the file itself,
# as the FaceTime HD camera does (pc-facetimehd-firmware.sh), and the files stay in /metadata/pc-firmware/btfw (the
# install folder, kept by updates).
# The kernel only looks in /vendor/firmware, which is read-only, so each file in the table has an empty placeholder
# there (device.mk, PRODUCT_COPY_FILES) and the downloaded file is bound over it. The placeholder makes the kernel
# refuse the patch, so a PC without the download behaves as before (the controller stays on its ROM code).
#
# Two copies run, one in each half of SELinux's split (sepolicy/vendor/pc_firmware.te, private/pc_firmware_download.te):
# - /vendor/bin's at post-fs (init.pc.rc): binds a file already downloaded and re-enumerates the controller, and asks for
#   the missing ones (vendor.pc.fw.bt.wanted, then vendor.pc.fw.bt.asked). Only init may mount on vendor files, so it asks
#   init for each bind (vendor.pc.bind.fw_<path>, pc-platform.rc) and waits for it. It runs again, same mode, when a
#   download stored files (sys.pc.fw.bt.ready, init.pc.rc).
# - /system_ext/bin's with "download" once the system is up (service pc-bt-firmware, pc-platform.rc): downloads what was
#   asked for into the store and sets sys.pc.fw.bt.ready. curl, unzip and dumpsys are platform programs, and
#   /vendor/firmware is the vendor half's, so this copy never looks there.
# Does nothing on a PC without a controller of the table.
# The download waits for an unmetered network, retries with a growing delay (30 s up to 10 min, about 40 min in all) and
# gives up until the next boot. A file on raw.githubusercontent.com, which some countries block (China: curl exit 35,
# #579), is fetched from jsDelivr's mirror of the same commit when GitHub fails. persist.vendor.pc.btfw.download=0 turns
# it off. The file is checked against its pinned SHA-256 before it is installed and again at every start. Every step
# goes to logcat (logcat -s pc-bt-firmware).
# After a download the controller is re-enumerated once so btusb asks for the patch again. Once per controller and boot
# (marker in /dev/pc-firmware, a tmpfs), so a patch the controller rejects cannot loop.
# A controller on a UART (hci_uart, a tablet's) has no id of its own: the kernel asks for the chip's plain name
# (brcm/BCM4356A2.hcd), and the patch is the board's (its crystal and wiring). Its line names the board as brcmfmac does,
# "dmi:" and the DMI vendor and product with an underscore for each space, and the controller is bound again to
# hci_uart_bcm instead of re-enumerated.
CACERTS=/system/etc/security/cacerts
store=/metadata/pc-firmware/btfw
target=/vendor/firmware
TAG=pc-bt-firmware
mode=${1:-apply}

# VID:PID path URL sha256 [from] (one line per controller; the path is what the kernel asks for, under /vendor/firmware,
# and the file is kept in the store under its base name). Without "from" the URL is the file itself. With
# "zip:MEMBER:OFFSET:LENGTH" the URL is a ZIP archive and the file is LENGTH bytes at OFFSET of its MEMBER; the sha256 is
# always the file's.
# BCM4356A2-0a5c-6420.hcd: Huawei MateBook HZ-W19 (#322), build 0293 of winterheart/broadcom-bt-firmware at the pinned
# commit, 41531 bytes.
# BCM43142A0-0a5c-216d.hcd: HP 250 G4 (#516), build 0329, same commit, 29618 bytes. Without it the ROM code times out on
# Read Local Supported Features (0x1003), hci0 never finishes its setup and the Bluetooth switch stays greyed out.
# BCM4356A2.hcd on dmi:Xiaomi_Inc-Mipad2: the Xiaomi Mi Pad 2's UART BCM4356A2 (#579), "BCM4356 37.4MHz Xiaomi A3-0084",
# from xiaomi-latte-dev/docs (fix_file) at the pinned commit, 64031 bytes. Without it the chip stays on its ROM code.
# BT_RAM_CODE_MT6639_2_1_hdr.bin: MediaTek MT7927 (MT6639) Bluetooth, the USB ids btmtk lists for it (#665, ASUS ROG
# Crosshair X870E Glacial, 0489:e13a). It is in mtkwlan.dat of ASUS's MediaTek MT7925/MT7927 Wi-Fi driver V5.7.0.6054
# (zip sha256 f421e3e6ea7fa335ebb3fb70d76f550709fe2f8bd52633d518e4b42bfa0219cb, 24704280 bytes), build 20260611041233,
# 571349 bytes. Without it btmtk cannot set the controller up and the Bluetooth switch stays off.
TABLE='
0a5c:6420 brcm/BCM4356A2-0a5c-6420.hcd https://raw.githubusercontent.com/winterheart/broadcom-bt-firmware/f326999656515a0749258dfefb7cc6731e9933d5/brcm/BCM4356A2-0a5c-6420.hcd 1de8298472cc7fa7b794b51fb639d309bbcaf0082c6fa1fea3fa62713098f65a
0a5c:216d brcm/BCM43142A0-0a5c-216d.hcd https://raw.githubusercontent.com/winterheart/broadcom-bt-firmware/f326999656515a0749258dfefb7cc6731e9933d5/brcm/BCM43142A0-0a5c-216d.hcd 9ac1e0fac850eec21cda47977858039ffc774d0cfffc6688093a722efc5a3ec0
dmi:Xiaomi_Inc-Mipad2 brcm/BCM4356A2.hcd https://raw.githubusercontent.com/xiaomi-latte-dev/docs/c0c672d128e4e0dac497b4af7b40fea64df6ec19/fix_file/BCM4356A2.hcd a0043d2b08feca9541c72ddff7a14bd4a8811151aa0a1a19df575019cf608ca6
0489:e13a mediatek/mt7927/BT_RAM_CODE_MT6639_2_1_hdr.bin https://dlcdnets.asus.com/pub/ASUS/mb/08WIRELESS/DRV_WiFi_MTK_MT7925_27_TP_W11_64_V5706054_20260706R.zip 2135f2c4220cfa6e8eb9fdf430517098c13b862a95844bbff0153240a768efa8 zip:mtkwlan.dat:500236:571349
0489:e0fa mediatek/mt7927/BT_RAM_CODE_MT6639_2_1_hdr.bin https://dlcdnets.asus.com/pub/ASUS/mb/08WIRELESS/DRV_WiFi_MTK_MT7925_27_TP_W11_64_V5706054_20260706R.zip 2135f2c4220cfa6e8eb9fdf430517098c13b862a95844bbff0153240a768efa8 zip:mtkwlan.dat:500236:571349
0489:e10f mediatek/mt7927/BT_RAM_CODE_MT6639_2_1_hdr.bin https://dlcdnets.asus.com/pub/ASUS/mb/08WIRELESS/DRV_WiFi_MTK_MT7925_27_TP_W11_64_V5706054_20260706R.zip 2135f2c4220cfa6e8eb9fdf430517098c13b862a95844bbff0153240a768efa8 zip:mtkwlan.dat:500236:571349
0489:e110 mediatek/mt7927/BT_RAM_CODE_MT6639_2_1_hdr.bin https://dlcdnets.asus.com/pub/ASUS/mb/08WIRELESS/DRV_WiFi_MTK_MT7925_27_TP_W11_64_V5706054_20260706R.zip 2135f2c4220cfa6e8eb9fdf430517098c13b862a95844bbff0153240a768efa8 zip:mtkwlan.dat:500236:571349
0489:e116 mediatek/mt7927/BT_RAM_CODE_MT6639_2_1_hdr.bin https://dlcdnets.asus.com/pub/ASUS/mb/08WIRELESS/DRV_WiFi_MTK_MT7925_27_TP_W11_64_V5706054_20260706R.zip 2135f2c4220cfa6e8eb9fdf430517098c13b862a95844bbff0153240a768efa8 zip:mtkwlan.dat:500236:571349
13d3:3588 mediatek/mt7927/BT_RAM_CODE_MT6639_2_1_hdr.bin https://dlcdnets.asus.com/pub/ASUS/mb/08WIRELESS/DRV_WiFi_MTK_MT7925_27_TP_W11_64_V5706054_20260706R.zip 2135f2c4220cfa6e8eb9fdf430517098c13b862a95844bbff0153240a768efa8 zip:mtkwlan.dat:500236:571349
'

note() { log -t "$TAG" "$*" 2> /dev/null; echo "$TAG: $*" > /dev/kmsg 2> /dev/null; }

# usb_device VID:PID: the sysfs folder of the first USB device with that id.
usb_device() {
    for dev in /sys/bus/usb/devices/*; do
        [ "$(cat "$dev/idVendor" 2> /dev/null):$(cat "$dev/idProduct" 2> /dev/null)" = "$1" ] && { echo "$dev"; return 0; }
    done
    return 1
}

# The board as brcmfmac names it: DMI vendor-product, an underscore for each space.
board_name() {
    echo "$(cat /sys/class/dmi/id/sys_vendor 2> /dev/null)-$(cat /sys/class/dmi/id/product_name 2> /dev/null)" | tr ' ' _
}

# has_controller KEY: the PC has the controller of a line (a USB id, or dmi:<board>).
has_controller() {
    case "$1" in
        dmi:*) [ "$(board_name)" = "${1#dmi:}" ] ;;
        *) usb_device "$1" > /dev/null ;;
    esac
}

# Binds the UART controllers hci_uart_bcm drives again, so btbcm asks for the patch again.
rebind_uart() {
    driver=/sys/bus/serial/drivers/hci_uart_bcm
    for dev in "$driver"/serial*; do
        [ -e "$dev" ] || continue
        name=${dev##*/}
        echo "$name" > "$driver/unbind" && echo "$name" > "$driver/bind" || note "$name: cannot bind it again"
    done
}

is_valid() { [ -f "$1" ] && [ "$(sha256sum "$1" | cut -d' ' -f1)" = "$2" ]; }
# /proc/mounts names the mount point by its real path (/vendor is a link to /system/vendor here).
is_bound() { grep -qF " $(readlink -f "$target/$1") " /proc/mounts; }

# bind_through_init PATH: init binds the stored file over $target/PATH (pc-platform.rc's vendor.pc.bind.fw_<PATH, with
# an underscore for each character but letters and digits>). Waits up to a minute for the mount.
bind_through_init() {
    setprop "vendor.pc.bind.fw_$(echo "$1" | tr 'A-Z' 'a-z' | sed 's/[^a-z0-9]/_/g')" 1 || return 1
    for _ in $(seq 120); do
        is_bound "$1" && return 0
        sleep 0.5
    done
    return 1
}

# is_wanted NAME: the boot half asked for NAME (download mode).
is_wanted() { case " $(getprop vendor.pc.fw.bt.wanted) " in *" $1 "*) return 0 ;; esac; return 1; }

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

# zip_trim ARCHIVE: cuts what follows the end record of ARCHIVE's central directory and its comment. Android's unzip
# (libziparchive) refuses an archive with anything there ("Invalid file", it writes nothing), and ASUS's driver ZIPs end
# with 256 more bytes, a signature (#665); Info-ZIP's unzip skips them. The record is the last "PK\5\6" of the archive's
# last 128 KB whose central directory ends where the record starts. An archive without such a record is left as it is,
# and unzip says why it cannot read it.
zip_trim() {
    size=$(stat -c %s "$1") || return 1
    scan=$((size < 131072 ? size : 131072))
    end=$(tail -c "$scan" "$1" | od -An -v -tu1 | awk -v base=$((size - scan)) '
        function u16(p) { return b[p] + b[p + 1] * 256 }
        function u32(p) { return u16(p) + u16(p + 2) * 65536 }
        { for (i = 1; i <= NF; i++) b[n++] = $i }
        END {
            for (p = n - 22; p >= 0; p--)
                if (b[p] == 80 && b[p + 1] == 75 && b[p + 2] == 5 && b[p + 3] == 6 &&
                    u32(p + 16) + u32(p + 12) == base + p && p + 22 + u16(p + 20) <= n) {
                    print base + p + 22 + u16(p + 20)
                    exit
                }
        }')
    [ -n "$end" ] && [ "$end" -lt "$size" ] || return 0
    truncate -s "$end" "$1"
}

# unpack FROM ARCHIVE OUT: the file a "zip:MEMBER:OFFSET:LENGTH" line takes out of the downloaded ARCHIVE, written to OUT.
# 1, with unzip's message in OUT.err, when OUT does not have LENGTH bytes.
unpack() {
    spec=${1#zip:}
    member=${spec%%:*}
    spec=${spec#*:}
    offset=${spec%%:*}
    length=${spec#*:}
    zip_trim "$2" || echo "cannot cut the end of the archive" > "$3.err"
    unzip -p "$2" "$member" 2>> "$3.err" | head -c "$((offset + length))" | tail -c "$length" > "$3"
    [ "$(stat -c %s "$3" 2> /dev/null)" = "$length" ]
}

# One try: $1 (name), $2 (URL), $3 (sha256), $4 (from, may be empty). 0 when the file is stored. A ZIP archive is
# downloaded to /data/misc/pc-firmware (an MT7927 driver is 24 MB, more than /metadata should hold) and removed afterwards.
fetch() {
    tmp=$(mktemp "$store/$1.XXXXXX") || { note "cannot write $store"; return 1; }
    download_to=$tmp
    if [ -n "$4" ]; then
        download_to=$(mktemp /data/misc/pc-firmware/pc-bt-firmware.XXXXXX) || { note "cannot write /data/misc/pc-firmware"; rm -f "$tmp"; return 1; }
    fi
    mirror=$(mirror_of "$2")
    got=
    for url in "$2" ${mirror:+"$mirror"}; do
        curl -sSL --capath "$CACERTS" --connect-timeout 20 --max-time 600 -f -o "$download_to" "$url" 2> "$tmp.err" &&
            { got=$url; break; }
        code=$?
        note "$1: curl exit $code from $url: $(cat "$tmp.err") (date: $(date))"
    done
    rm -f "$tmp.err"
    [ -n "$got" ] || { rm -f "$tmp" "$download_to"; return 1; }
    if [ -n "$4" ]; then
        unpack "$4" "$download_to" "$tmp" || note "$1: cannot unpack it: $(cat "$tmp.err" 2> /dev/null)"
        rm -f "$download_to" "$tmp.err"
    fi
    is_valid "$tmp" "$3" || { note "$1: checksum does not match, not installed"; rm -f "$tmp"; return 1; }
    chmod 0644 "$tmp" && mv "$tmp" "$store/$1" || { note "$1: cannot store it"; rm -f "$tmp"; return 1; }
    note "$1: downloaded from $got and checked"
}

# Waits for the network and downloads $1 (name), $2 (URL), $3 (sha256), $4 (from). 0 when it is stored.
download() {
    [ "$(getprop persist.vendor.pc.btfw.download 1)" = 0 ] && { note "$1: download turned off"; return 1; }
    mkdir -p "$store" || { note "cannot make $store"; return 1; }
    delay=30
    for attempt in 1 2 3 4 5 6 7; do
        is_unmetered && fetch "$1" "$2" "$3" "$4" && return 0
        note "$1: try $attempt of 7 failed or no unmetered network, again in $delay s"
        sleep "$delay"
        delay=$((delay * 2 > 600 ? 600 : delay * 2))
    done
    note "$1: gave up until the next boot"
    return 1
}

# Binds the stored file $1 over the placeholder at $3 (path under /vendor/firmware), then re-enumerates the controller
# $2 once per boot.
install() {
    is_bound "$3" || bind_through_init "$3" || { note "$1: init did not bind it"; return 1; }
    marker=/dev/pc-firmware/bt-$(echo "$2" | tr : -)
    [ -e "$marker" ] && return 0
    case "$2" in
        dmi:*)
            : > "$marker"
            note "$1: patch in place, binding the UART controller again"
            rebind_uart
            return 0
            ;;
    esac
    dev=$(usb_device "$2") || return 0
    : > "$marker"
    note "$1: patch in place, re-enumerating $2"
    echo 0 > "$dev/authorized" && sleep 1 && echo 1 > "$dev/authorized" || note "$2: cannot re-enumerate it"
}

# The table goes through a pipe, not a here-document: sh (mksh) writes a here-document to a file in /data/local, which
# an encrypted /data cannot take at post-fs (no key yet), and the run at post-fs exited with status 1 doing nothing
# (pc-ish-firmware.sh, #448).
printf '%s\n' "$TABLE" | {
    status=0
    wanted=
    stored=
    while read -r ids path url hash from; do
        [ -n "$ids" ] || continue
        has_controller "$ids" || continue
        name=${path##*/}
        if [ "$mode" = download ]; then
            is_wanted "$name" || continue
            is_valid "$store/$name" "$hash" && continue
            rm -f "$store/$name"
            for tool in curl sha256sum mktemp cut unzip head tail stat od awk truncate; do command -v "$tool" > /dev/null 2>&1 || { note "$tool is missing from this system"; exit 1; }; done
            download "$name" "$url" "$hash" "$from" && stored=1
            continue
        fi
        # Only over an empty placeholder: an image whose linux-firmware has the file loads it as it is.
        [ -f "$target/$path" ] || continue
        [ -s "$target/$path" ] && ! is_bound "$path" && continue
        if ! is_valid "$store/$name" "$hash"; then
            case " $wanted " in *" $name "*) ;; *) wanted="$wanted $name" ;; esac
            continue
        fi
        install "$name" "$ids" "$path" || status=1
    done
    # The download half starts on asked (pc-platform.rc), a new value each time, and reads the names in wanted.
    [ -n "$wanted" ] && setprop vendor.pc.fw.bt.wanted "${wanted# }" && setprop vendor.pc.fw.bt.asked "$(cut -d' ' -f1 /proc/uptime)"
    [ -n "$stored" ] && setprop sys.pc.fw.bt.ready "$(cut -d' ' -f1 /proc/uptime)"
    exit "$status"
}
