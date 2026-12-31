#!/system/bin/sh
# Flips airplane mode, Wi-Fi or Bluetooth for the laptop's radio keys, and starts Wi-Fi over when its key turned the
# radio back on (pc-platform.rc, on vendor.pc.radios.action). wifi/pc-radios.sh and pc-radio-keys (vendor) see the keys
# and the radios; the switches are the ones Quick Settings uses, in system_server, which only a platform domain may call
# (pc_radio_switch.te).
#   pc-radio-switch.sh rfkill: airplane mode on or off; wlan: Wi-Fi on or off; bluetooth: Bluetooth on or off;
#     switch-off, switch-on: a radio slider turned the radios off or on: airplane mode on or off.
#   pc-radio-switch.sh resume-wifi: Wi-Fi meant to be on starts over: off, then sys.pc.wifi.reset_supplicant has init
#     stop wpa_supplicant and pc-radios.sh clear its sockets (init.pc.rc), which then asks for wifi-on.
#   pc-radio-switch.sh wifi-on: Wi-Fi on again.

# wifi_on and bluetooth_on are 1, or 2 for on in airplane mode, while they are on.
is_on() {
    case "$(settings get global "$1")" in
        1|2) return 0 ;;
    esac
    return 1
}

case $1 in
    rfkill)
        if [ "$(cmd connectivity airplane-mode)" = enabled ]; then
            cmd connectivity airplane-mode disable
        else
            cmd connectivity airplane-mode enable
        fi
        ;;
    switch-off) cmd connectivity airplane-mode enable ;;
    switch-on) cmd connectivity airplane-mode disable ;;
    wlan)
        if is_on wifi_on; then
            cmd wifi set-wifi-enabled disabled
        else
            cmd wifi set-wifi-enabled enabled
        fi
        ;;
    bluetooth)
        if is_on bluetooth_on; then
            cmd bluetooth_manager disable
        else
            cmd bluetooth_manager enable
        fi
        ;;
    resume-wifi)
        is_on wifi_on || exit 0
        cmd wifi set-wifi-enabled disabled
        sleep 2
        setprop sys.pc.wifi.reset_supplicant 1
        ;;
    wifi-on) cmd wifi set-wifi-enabled enabled ;;
esac
