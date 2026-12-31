#!/system/bin/sh
# microG back clean after the google-apps add-on goes away.
#
# The add-on hides microG and brings Google Play services, the Services Framework and the Play Store under the same
# package names (com.google.android.gms, com.google.android.gsf, com.android.vending). Without the add-on those names
# are microG's again. PackageManager drops the Play Store's updates of Google's apps from /data at that boot
# (rootdir/pc-gms-signature.xml), but keeps each app's data for its new owner: microG would start on Google Play
# services' accounts, device ID and modules. This clears the data of the three packages for every user, as "Clear
# storage" in Settings would, once, at the first boot without the add-on.
#
# Runs when the boot completed (pc-platform.rc), from system_ext in the platform's pc_addon_data domain
# (sepolicy/private/pc_addon_data.te): PackageManager clears the credential-encrypted data of a user who has not signed in
# yet too (it finds the folder by its inode), which a script cannot do in post-fs-data. On the login screen the
# person's user has not started yet, so microG has not run on Google's data.

PACKAGES="com.google.android.gms com.google.android.gsf com.android.vending"
# Visible only while no add-on hides it: microG is the system's Play services.
MICROG=/system/product/priv-app/GmsCore
# /data/misc: a platform domain may not use /data/vendor (pc-platform.rc moved the old /data/vendor/pc-addons here once).
STATE_DIR=${PC_ADDON_STATE_DIR:-/data/misc/pc-addons}
# Written at every boot where Google Play services is the system's (the add-on is in).
GOOGLE_STATE=$STATE_DIR/google-play-services
# Written at the first boot with microG: installs whose add-on went away before this script existed are checked once.
CHECKED_STATE=$STATE_DIR/microg-checked

log() { echo "pc-google-services-data: $*" > /dev/kmsg; }

is_microg_in_system() { [ -d "$MICROG" ]; }

# Only the state says it: under SELinux only installd and the apps may look into an app's folder, so Google Play
# services' modules (Chimera, app_chimera in its device-encrypted storage) can no longer be the test for an install that
# lost the add-on before this script existed (those have had microg-checked for a long time).
is_google_state_left() { [ -e "$GOOGLE_STATE" ]; }

list_users() { pm list users 2>/dev/null | sed -n 's/^.*UserInfo{\([0-9][0-9]*\):.*$/\1/p'; }

clear_packages() {
    for user in $(list_users); do
        for pkg in $PACKAGES; do
            log "user $user: $pkg $(pm clear --user "$user" "$pkg" 2>&1)"
        done
    done
}

mkdir -p "$STATE_DIR"

if ! is_microg_in_system; then
    touch "$GOOGLE_STATE"
    exit 0
fi

if is_google_state_left; then
    log "Google Play services is gone: clearing the data it left"
    clear_packages
    # A Play services module update the Play Store staged as an APEX is not activated any more (no preinstalled one to
    # match): apexd deletes it itself once the boot completed (BootCompletedCleanup, RemoveInactiveDataApex).
fi
rm -f "$GOOGLE_STATE"
touch "$CHECKED_STATE"
exit 0
