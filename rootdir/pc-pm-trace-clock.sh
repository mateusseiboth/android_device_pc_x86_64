#!/system/bin/sh
# The clock while the sleep trace is on (pc-wakeup.sh, #326): the RTC holds pm_trace's hash instead of the time, so the
# time is asked from the network after each wake. Split from pc-wakeup.sh for SELinux: it talks to the framework (cmd
# network_time_update_service), so it is installed in system_ext and runs in the platform's pc_pm_trace_clock domain
# (sepolicy/private/pc_pm_trace_clock.te), started and stopped by pc-platform.rc on persist.sys.pc.pm_trace.

# pc_pm_trace_clock (pc-platform.rc): after each wake with the trace on the kernel logs "Possible incorrect RTC due to
# pm_trace". The time is then asked from the network (NetworkTimeUpdateService's force_refresh, every 30 s for
# 10 minutes while there is no network); the time detector sets the clock from it and Android writes it into the RTC.
# One request at a time: a PC that wakes for a few seconds every few minutes would start one per wake.
fix_clock() {
    tries=20
    while [ $tries -gt 0 ]; do
        [ "$(cmd network_time_update_service force_refresh 2>/dev/null)" = true ] && return 0
        tries=$((tries - 1))
        sleep 30
    done
    log -p w -t pc-pm-trace "no network time after the wake: the clock stays behind by the time spent asleep"
}
# /dev/kmsg starts with the messages already logged; the line each watcher run writes marks where the new ones begin.
watch_clock() {
    mark="pc-pm-trace: clock watcher $$ started at $(cut -d' ' -f1 /proc/uptime)"
    echo "$mark" > /dev/kmsg
    started=0 fixer=
    cat /dev/kmsg | while IFS= read -r line; do
        case $line in
            *"$mark"*) started=1 ;;
            *"incorrect RTC due to pm_trace"*)
                [ $started = 1 ] || continue
                [ -n "$fixer" ] && kill -0 "$fixer" 2>/dev/null && continue
                fix_clock & fixer=$!
                ;;
        esac
    done
}
while :; do
    watch_clock
    sleep 5
done
