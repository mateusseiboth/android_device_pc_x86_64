#!/vendor/bin/sh
# Turns Wi-Fi back on when a laptop's Wi-Fi key or switch turns its radio on (init.pc.rc, from boot), and
# flips airplane mode, Wi-Fi or Bluetooth for the radio keys (pc-radio-keys).
# Some keys and switches block the radio in hardware (rfkill "hard", which software cannot undo), and
# Android does not follow rfkill: Wi-Fi turned on while the radio was off fails, stays off, and nothing
# tries again once the key turns the radio back on. A Wi-Fi radio's hard block that lifts while Wi-Fi is
# meant to be on (wifi_on 1, or 2 for on in airplane mode) turns Wi-Fi on again. Checked every 2 seconds.
# The switches themselves (settings, cmd) are system_server's, which a vendor domain may not call: this script only
# names the action in vendor.pc.radios.action, and init (pc-platform.rc) runs pc-radio-switch.sh (rootdir/, system_ext),
# which flips it.
#   pc-radios.sh [SYSFS]   (default /sys)
#   pc-radios.sh presence   says in vendor.pc.wifi.present whether this PC has Wi-Fi hardware (SystemUI hides the Wi-Fi
#     tile and icon on a PC without it). Looks for /sys/class/ieee80211/phy*, which stays while Wi-Fi is off. It turns
#     true at once and false only after 10 s without an adapter (a driver still loading at boot); a USB adapter that
#     appears later turns it back to true.
#   pc-radios.sh key KEY   a radio key or slider (pc-radio-keys), through the switches Quick Settings uses:
#     rfkill: airplane mode on or off; wlan: Wi-Fi on or off; bluetooth: Bluetooth on or off;
#     switch-off, switch-on: a radio slider turned the radios off or on: airplane mode on or off.
#   pc-radios.sh reset-supplicant   the vendor half of Wi-Fi starting over (init.pc.rc, as wifi, once
#     pc-radio-switch.sh turned Wi-Fi off and init stopped wpa_supplicant): the supplicant's sockets go, then Wi-Fi
#     turns on again.

if [ "$1" = key ]; then
    [ "$(getprop sys.boot_completed)" = 1 ] || exit 0
    case $2 in
        rfkill|switch-off|switch-on|wlan|bluetooth) setprop vendor.pc.radios.action "$2" ;;
    esac
    exit 0
fi

# The try made while the radio was blocked leaves wlan0 added in wpa_supplicant ("ctrl_iface exists and
# seems to be in use"), and every later try fails on it: Wi-Fi starts over with a new supplicant.
if [ "$1" = reset-supplicant ]; then
    sleep 1
    rm -f /data/vendor/wifi/wpa/sockets/*
    setprop vendor.pc.radios.action wifi-on
    exit 0
fi

if [ "$1" = presence ]; then
    absent=0
    last=
    while :; do
        present=false
        for phy in /sys/class/ieee80211/*; do
            [ -e "$phy" ] && present=true && break
        done
        [ "$present" = true ] && absent=0 || absent=$((absent + 1))
        # Unset means present for SystemUI: only a settled absence says false.
        if [ "$present" = true ] || [ "$absent" -ge 5 ]; then
            [ "$present" = "$last" ] || setprop vendor.pc.wifi.present "$present"
            last=$present
        fi
        sleep 2
    done
fi

rfkill=${1:-/sys}/class/rfkill

# 1 while any Wi-Fi radio is hard blocked, else 0.
read_wlan_block() {
    for radio in "$rfkill"/rfkill*; do
        read -r type < "$radio/type" || continue
        read -r hard < "$radio/hard" || continue
        [ "$type" = wlan ] && [ "$hard" = 1 ] && { echo 1; return; }
    done
    echo 0
}

previous=$(read_wlan_block 2>/dev/null)
while sleep 2; do
    current=$(read_wlan_block 2>/dev/null)
    # pc-radio-switch.sh checks that Wi-Fi is meant to be on.
    [ "$previous$current" = 10 ] && setprop vendor.pc.radios.action resume-wifi
    previous=$current
done
