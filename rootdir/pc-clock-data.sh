#!/system/bin/sh
# The Clock's data when the google-apps add-on comes or goes (#409).
#
# Google's Clock (com.google.android.deskclock) declares original-package com.android.deskclock. Over the microG
# edition, where AOSP's DeskClock has already run, PackageManager gives it DeskClock's package name and data
# (renamed package), and the two alarms.db have the same version (12) with different tables: Google's Clock stopped
# at every start (no such column external_uuid). Removing the add-on gives DeskClock Google's database the same way.
# The old Google apps edition never had DeskClock running before Google's Clock.
#
# When the clock in the system changed since the last boot (the state in /data/misc/pc-addons/clock), its data is
# cleared for every user, as "Clear storage" in Settings would. Under SELinux only installd and the apps themselves may
# touch an app's private folder, so this asks PackageManager (pm clear) once the system is up (pc-platform.rc), in the
# platform's pc_addon_data domain (sepolicy/private/pc_addon_data.te). pm clear also stops a Clock that already started
# on the other clock's database on this boot. An install with no state yet (the first boot with this script) only
# records which clock it has.

PKG=com.android.deskclock
GOOGLE_CLOCK_DIRS=/system/product/priv-app/DesktopPrebuiltDeskClockGoogle_*
STATE=${PC_ADDON_STATE_DIR:-/data/misc/pc-addons}/clock

log() { echo "pc-clock-data: $*" > /dev/kmsg; }

is_google_clock_installed() {
    for dir in $GOOGLE_CLOCK_DIRS; do
        [ -d "$dir" ] && return 0
    done
    return 1
}

list_users() { pm list users 2>/dev/null | sed -n 's/^.*UserInfo{\([0-9][0-9]*\):.*$/\1/p'; }

if is_google_clock_installed; then
    clock=google
else
    clock=aosp
fi
read -r last < "$STATE" 2>/dev/null

if [ -n "$last" ] && [ "$last" != "$clock" ]; then
    log "the $last clock's data is left under $PKG, now the $clock clock's: clearing it"
    for user in $(list_users); do
        log "user $user: $(pm clear --user "$user" "$PKG" 2>&1)"
    done
fi
echo "$clock" > "$STATE"
exit 0
