#!/system/bin/sh
# Tablets and PCs with a detachable keyboard: Android hides the on-screen keyboard while it sees a physical one,
# and their firmware reports the built-in keyboard (i8042) with none attached. "Show on-screen keyboard" (Settings >
# System > Keyboard) starts on for them, once per person; whoever turns it off keeps it off.
# A Microsoft Surface Go has no PS/2 keyboard, yet its firmware reports one (the i8042 KBD port), which
# Android counts as a physical keyboard: with the Type Cover (USB) off, the on-screen keyboard stays
# hidden. The port is released, and put in manual bind mode so that a resume does not bind atkbd again.
# Only the DMI names below: on any other PC the i8042 keyboard may be the real one.
log() { echo "pc-tablet: $*" > /dev/kmsg; }

# In a virtual machine (vendor.pc.guest, pc-platform.rc) the screen stays on: a VM cannot always be woken from
# sleep. Same as svc power stayon true, which init could not run under SELinux.
if [ "$1" = stay-on ]; then
    settings put global stay_on_while_plugged_in 7 && log "screen stays on (virtual machine)"
    exit 0
fi

is_surface_go() {
    [ "$(cat /sys/class/dmi/id/sys_vendor 2>/dev/null)" = "Microsoft Corporation" ] || return 1
    case "$(cat /sys/class/dmi/id/product_name 2>/dev/null)" in
        "Surface Go"|"Surface Go 2"|"Surface Go 3") return 0 ;;
    esac
    return 1
}

release_phantom_keyboard() {
    is_surface_go || return 0
    for port in /sys/devices/platform/i8042/serio*; do
        [ "$(cat "$port/description" 2>/dev/null)" = "i8042 KBD port" ] || continue
        # No newline: the kernel compares the whole write with the word.
        printf manual > "$port/bind_mode" && printf none > "$port/drvctl" &&
            log "released ${port##*/} (no PS/2 keyboard on this Surface Go)" ||
            log "could not release ${port##*/}"
    done
}

release_phantom_keyboard
# A PC locks as soon as its screen turns off (AOSP waits 5 s), once per user, so a later choice in
# Settings > Security > Screen lock stays.
for dir in /data/system/users/*/; do
    user=$(basename "$dir")
    case "$user" in
        ''|*[!0-9]*) continue ;;
    esac
    [ "$(settings --user "$user" get secure pc_lock_immediately)" = null ] || continue
    settings --user "$user" put secure lock_screen_lock_after_timeout 0
    settings --user "$user" put secure pc_lock_immediately 1
done
# Settings > Display > Refresh rate up to 20261228 wrote the chosen rate as the minimum too, which held the screen at
# it during a video (#681). Once per user, a minimum equal to the peak goes back to the default; a rate picked
# since then sets only the peak.
for dir in /data/system/users/*/; do
    user=$(basename "$dir")
    case "$user" in
        ''|*[!0-9]*) continue ;;
    esac
    [ "$(settings --user "$user" get secure pc_min_rate_reset)" = null ] || continue
    min=$(settings --user "$user" get system min_refresh_rate)
    case "$min" in
        null|0|0.0) ;;
        *) [ "$min" = "$(settings --user "$user" get system peak_refresh_rate)" ] &&
            settings --user "$user" put system min_refresh_rate 0 && log "user $user: minimum refresh rate $min back to 0" ;;
    esac
    settings --user "$user" put secure pc_min_rate_reset 1
done
CHASSIS=$(cat /sys/class/dmi/id/chassis_type 2>/dev/null)
case "$CHASSIS" in
    # SMBIOS: 30 tablet, 32 detachable
    30|32) ;;
    *) exit 0 ;;
esac
for dir in /data/system/users/*/; do
    user=$(basename "$dir")
    case "$user" in
        ''|*[!0-9]*) continue ;;
    esac
    [ "$(settings --user "$user" get secure pc_ime_on_tablet)" = null ] || continue
    settings --user "$user" put secure show_ime_with_hard_keyboard 1
    settings --user "$user" put secure pc_ime_on_tablet 1
done
