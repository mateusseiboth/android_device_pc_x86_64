#!/system/bin/sh
# The Wi-Fi features this PC's adapter can do, decided before the framework reads the feature list (pc-drivers.sh,
# post-fs). The image ships android.hardware.wifi.direct and android.hardware.wifi.passpoint for every PC; a feature
# no adapter here supports, or one that is not turned on, gets pc-no-wifi-<feature>.xml (unavailable-feature) laid
# over its file, as pc-drivers.sh does for Vulkan. iw lists what each radio (phy) offers:
#   Wi-Fi Direct  a P2P device among the interface modes: Android runs P2P on the supplicant's p2p-dev-wlan0
#                 (wifi.direct.interface in device.mk), which only a driver with a P2P device can create: iwlwifi,
#                 ath10k/11k/12k, mt76 (MT7921/MT7922/MT7925), brcmfmac. A radio with P2P-client and P2P-GO but no
#                 P2P device (rtw89, ath9k, many USB dongles) runs it on p2p0 instead, a second station interface on
#                 wlan0's radio (pc-wifi-p2p0.sh), when its interface combinations let p2p0 and then its group run
#                 beside wlan0. One that allows a single station beside a P2P group (rtw89: "#{ managed } <= 1,
#                 #{ AP, P2P-client, P2P-GO } <= 1, total <= 2") runs it on wlan0 itself, with each group on its own
#                 p2p-wlan0-N (patches/external/wpa_supplicant_8). "start_p2p_device" among the commands says
#                 nothing: mac80211 lists it for every driver, and only a P2P device mode lets nl80211 make one. The
#                 vendor HAL offers P2P only with a P2P device, so images with it keep to that.
#                 Opt-in: /metadata/pc-wifi-direct or pc.wifi=direct on the kernel command line.
#   Passpoint     the "frame" command (action frames for GAS/ANQP). Only a vendor Wi-Fi HAL reports Passpoint to the
#                 framework, so the file is there only on images built with PC_WIFI_HAL=true (device.mk).
#   Wi-Fi Aware   NAN among the interface modes (in kernel 7.2 only Intel BE200/BE201/BE202 with NAN firmware). The
#                 file is there only on images built with PC_WIFI_HAL=true and PC_WIFI_AWARE=true (device.mk).
#                 Opt-in: /metadata/pc-wifi-aware or pc.wifi=aware on the kernel command line.
# Both opt-ins on the command line: pc.wifi=direct,aware. The results go to vendor.pc.wifi.p2p (Wi-Fi Direct possible
# either way: Settings shows its switch), vendor.pc.wifi.p2p_iface (p2p-dev-wlan0, p2p0, wlan0 or off), vendor.pc.wifi.passpoint
# and vendor.pc.wifi.nan. A USB adapter plugged in after boot counts from the next boot.
#   pc-wifi-features.sh [SYSFS] [PERMISSIONS]   (defaults /sys and /vendor/etc/permissions)

sysfs=${1:-/sys}
permissions=${2:-/vendor/etc/permissions}
log() { echo "pc-wifi-features: $*" > /dev/kmsg; }

# A PCI network controller (class 0x0280) gets up to 5 s for its driver to load its firmware and register the radio.
has_pci_wifi() {
    for class in "$sysfs"/bus/pci/devices/*/class; do
        case "$(cat "$class" 2>/dev/null)" in 0x0280*) return 0 ;; esac
    done
    return 1
}
has_phy() {
    for phy in "$sysfs"/class/ieee80211/*; do
        [ -e "$phy" ] && return 0
    done
    return 1
}
if has_pci_wifi; then
    tries=0
    while ! has_phy && [ $tries -lt 50 ]; do
        sleep 0.1
        tries=$((tries + 1))
    done
fi

# Lines "mode:<interface mode>" and "cmd:<command>" for one radio, from the "Supported interface modes" and
# "Supported commands" lists of iw (other lists, such as the frame types, name the same modes), "combo:p2p0" when one
# of its interface combinations holds wlan0 with a second station (p2p0 looking for devices) and with a P2P group owner
# or client (p2p0 in a group), and "combo:group" when one holds wlan0 with a P2P group owner or client (wlan0 looking
# for devices, the group on p2p-wlan0-N). A combination is "#{ managed } <= 1, #{ AP, P2P-client, P2P-GO } <= 1,"
# with "total <= 2, #channels <= 1" on the next line; each interface takes a free place in the narrowest limit naming
# it.
phy_caps() {
    /vendor/bin/iw phy "$1" info 2>/dev/null | awk '
        function fits(need,    want, left, n, i, j, best) {
            n = split(need, want, "+")
            if (n > total) return 0
            for (j = 1; j <= nlim; j++) left[j] = lmax[j]
            for (i = 1; i <= n; i++) {
                best = 0
                for (j = 1; j <= nlim; j++) {
                    if (left[j] < 1 || index(ltypes[j], "," want[i] ",") == 0) continue
                    if (best == 0 || lcount[j] < lcount[best]) best = j
                }
                if (best == 0) return 0
                left[best]--
            }
            return 1
        }
        /^\t+ \* #\{ / {
            nlim = 0
            n = split($0, part, "#\\{ ")
            for (i = 2; i <= n; i++) {
                types = part[i]
                sub(/ \}.*/, "", types)
                nlim++
                lcount[nlim] = gsub(/, /, ",", types) + 1
                ltypes[nlim] = "," types ","
                max = part[i]
                sub(/.*\} <= /, "", max)
                sub(/[^0-9].*/, "", max)
                lmax[nlim] = max + 0
            }
            next
        }
        /^\t+   total <= / {
            total = $0
            sub(/.*total <= /, "", total)
            sub(/[^0-9].*/, "", total)
            total += 0
            group = nlim && fits("managed+P2P-GO") && fits("managed+P2P-client")
            if (group) print "combo:group"
            if (group && fits("managed+managed")) print "combo:p2p0"
            nlim = 0
            next
        }
        /^\tSupported interface modes:/ { m = 1; c = 0; next }
        /^\tSupported commands:/ { c = 1; m = 0; next }
        /^\t[^\t]/ { m = 0; c = 0 }
        /^\t\t \* / { sub(/^\t\t \* /, ""); if (m) print "mode:" $0; if (c) print "cmd:" $0 }'
}

has() {
    case "$caps" in *"$1"*) return 0 ;; esac
    return 1
}
# p2p: a radio with a P2P device (p2p-dev-wlan0). p2p0: wlan0's radio has none but can run p2p0 beside wlan0. p2p_sta:
# wlan0's radio has none but can run a P2P group beside wlan0, with P2P on wlan0 itself.
p2p=false
p2p0=false
p2p_sta=false
passpoint=false
nan=false
wlan0_phy=$(cat "$sysfs/class/net/wlan0/phy80211/name" 2>/dev/null)
for phy in "$sysfs"/class/ieee80211/*; do
    [ -e "$phy" ] || continue
    caps=$(phy_caps "${phy##*/}")
    has "mode:P2P-device" && p2p=true
    [ "${phy##*/}" = "$wlan0_phy" ] && has "mode:P2P-client" && has "mode:P2P-GO" && has "combo:p2p0" && p2p0=true
    [ "${phy##*/}" = "$wlan0_phy" ] && has "mode:P2P-client" && has "mode:P2P-GO" && has "combo:group" && p2p_sta=true
    has "cmd:frame" && passpoint=true
    has "mode:NAN" && nan=true
done
# The vendor HAL's interface matrix offers P2P only on a radio with a P2P device.
[ -e /vendor/etc/wifi/vendor_hals/pc.xml ] && p2p0=false && p2p_sta=false

# The features turned on: pc.wifi=<feature>[,<feature>] on the kernel command line, or /metadata/pc-wifi-<feature>.
wifi_on=,
for word in $(cat /proc/cmdline 2>/dev/null); do
    case "$word" in pc.wifi=*) wifi_on=",${word#pc.wifi=}," ;; esac
done
is_on() {
    case "$wifi_on" in *",$1,"*) return 0 ;; esac
    [ -e "/metadata/pc-wifi-$1" ]
}
direct_on=false
is_on direct && direct_on=true
aware_on=false
is_on aware && aware_on=true

# Lays pc-no-wifi-<name>.xml over the feature's file, unless the feature stays.
keep_or_hide() {
    file=$permissions/android.hardware.wifi.$1.xml
    [ -e "$file" ] || return 0
    [ "$2" = true ] && return 0
    # init lays it over (pc-platform.rc): only init may mount on vendor files.
    setprop "vendor.pc.bind.no_wifi_$1" 1
}
# Where Wi-Fi Direct runs. On p2p0 the group takes p2p0 itself (p2p_supplicant_p2p0_overlay.conf): these drivers allow
# two interfaces at once, not a third one for the group. init.pc.rc points wifi.direct.interface at p2p0 and runs
# pc-wifi-p2p0.sh, which adds it. On wlan0 init.pc.rc points wifi.direct.interface at wlan0: the supplicant starts P2P on
# the station interface when the framework adds it for Wi-Fi Direct, and each group gets p2p-wlan0-N
# (p2p_supplicant_overlay.conf).
direct_iface=off
[ "$direct_on" = true ] && [ "$p2p_sta" = true ] && direct_iface=wlan0
[ "$direct_on" = true ] && [ "$p2p0" = true ] && direct_iface=p2p0
[ "$direct_on" = true ] && [ "$p2p" = true ] && direct_iface=p2p-dev-wlan0
# init lays the p2p0 overlay over the usual one (pc-platform.rc): only init may mount on vendor files.
[ "$direct_iface" = p2p0 ] && setprop vendor.pc.bind.wifi_p2p0_overlay 1
keep_or_hide direct "$([ "$direct_iface" != off ] && echo true)"
keep_or_hide passpoint "$passpoint"
keep_or_hide aware "$([ "$nan" = true ] && [ "$aware_on" = true ] && echo true)"

setprop vendor.pc.wifi.p2p "$([ "$p2p" = true ] || [ "$p2p0" = true ] || [ "$p2p_sta" = true ] && echo true || echo false)"
setprop vendor.pc.wifi.p2p_iface "$direct_iface"
setprop vendor.pc.wifi.passpoint "$passpoint"
setprop vendor.pc.wifi.nan "$nan"
log "P2P device $p2p, P2P on p2p0 $p2p0, P2P on wlan0 $p2p_sta (turned on: $direct_on, on $direct_iface), action frames $passpoint, NAN $nan (turned on: $aware_on)"
