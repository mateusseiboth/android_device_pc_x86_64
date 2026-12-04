#!/system/bin/sh
# The Play Store back in the headless system user (user 0) on installs where 20261204-1506 took it out
# (#123): the Play Store of the person's user starts its installs through a service of user 0's Play
# Store (MultiUserCoordinatorService), and without it every install stayed pending (#138).

[ "$(getprop ro.fw.mu.headless_system_user)" = true ] || exit 0
pm list packages --user 0 com.android.vending | grep -qx 'package:com.android.vending' && exit 0
pm install-existing --user 0 com.android.vending > /dev/kmsg 2>&1
