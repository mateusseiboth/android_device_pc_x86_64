#!/vendor/bin/sh
# The touchpad of the Surface Go 2's Type Cover (pc-typecover.rc, from boot; other PCs leave at once).
# A Windows touchpad starts in mouse mode, and hid-multitouch switches it to touchpad mode as it binds. The
# Type Cover sometimes misses that request (asked too soon after it connects: linux-surface #305 and #1059)
# and stays a plain mouse: a faster pointer, no tap or two-finger scroll, or a pointer that stops, until the
# cover is detached and attached again (#238). In touchpad mode the cover's "Mouse" input sends no motion,
# so motion on it means the request was lost. The first time, hid-multitouch binds the touchpad again,
# which sends the request again (the keyboard stays); if that was not enough, the cover connects again, as
# detaching it does. Two tries per attach (a fix that held for 5 minutes counts as done), then the script
# waits for the next attach. While the cover is attached it sleeps in a read of that input.
# The cover is also connected again once at boot and after every resume from sleep: a cover that lost the
# request then answers nothing at all (no motion to wait for), and attaching it again is what brings it back.
# The cover of a Go 2 can be the Go 3 one (045e:09b5, "Microsoft Surface Keyboard Mouse"), not only the Go
# and Go 2 one (045e:096f, "Microsoft Surface Type Cover Mouse").
#   pc-typecover.sh [SYSFS] [DEV]   (default /sys and /dev/input)
sysfs=${1:-/sys}
input=${2:-/dev/input}
# The vendor toolbox (dd, od, readlink, log), not the system one, which a vendor domain may not run.
PATH=/vendor/bin:$PATH
# Seconds after which a fix that held counts as done: the next loss gets both tries again.
held=300

read -r vendor 2>/dev/null < "$sysfs/class/dmi/id/sys_vendor"
read -r product 2>/dev/null < "$sysfs/class/dmi/id/product_name"
[ "$vendor:$product" = "Microsoft Corporation:Surface Go 2" ] || exit 0

note() { log -t pc-typecover -p i "$*"; }

# The event node (event15) of the Type Cover's mouse input, or nothing while the cover is detached.
find_mouse_event() {
    for name in "$sysfs"/class/input/event*/device/name; do
        case $(cat "$name" 2>/dev/null) in
            "Microsoft Surface Type Cover Mouse"|"Microsoft Surface Keyboard Mouse") ;;
            *) continue ;;
        esac
        event=${name%/device/name}
        echo "${event##*/}"
        return
    done
}

# .../1-7/1-7:1.3/0003:045E:096F.0007/input/input15/event15: the HID device, then the USB device.
hid_of() { path=$(readlink -f "$sysfs/class/input/$1") && echo "${path%/input/*}"; }
usb_of() { path=${1%/*} && echo "${path%/*}"; }

# Bus and device number: a new attach gets a new device number, a reconnect from here keeps it.
attach_of() { echo "$(cat "$1/busnum" 2>/dev/null)-$(cat "$1/devnum" 2>/dev/null)"; }

# Reads the node one event (24 bytes) at a time until one is relative motion (type 2, EV_REL): true then,
# false when the node goes away (the cover was detached or rebound).
wait_for_motion() {
    while :; do
        type=$(dd if="$1" bs=24 count=1 2>/dev/null | od -An -tu2 -j16 -N2)
        type=$(echo $type)
        [ -n "$type" ] || return 1
        [ "$type" = 2 ] && return 0
    done
}

rebind_touchpad() {
    driver=$sysfs/bus/hid/drivers/hid-multitouch
    echo "${1##*/}" > "$driver/unbind"
    echo "${1##*/}" > "$driver/bind"
}

reconnect_cover() {
    echo 0 > "$1/authorized"
    sleep 1
    echo 1 > "$1/authorized"
}

# The USB device of the cover that is attached now, or nothing.
find_cover() {
    event=$(find_mouse_event)
    [ -n "$event" ] || return 1
    hid=$(hid_of "$event") || return 1
    usb_of "$hid"
}

# Every resume from sleep: the count in suspend_stats grows. The cover connects again once its USB port is back,
# as a person detaching and attaching it would. Only a sleep that went through counts: a sleep cut short (the
# alarm clock, a wake event) leaves the cover as it was, and connecting it again then made the new keyboard
# send a key that woke the tablet seconds after it went to sleep, and the next sleep fail again (#270).
count_sleeps() {
    read -r ok 2>/dev/null < "$sysfs/power/suspend_stats/success" || return 1
    echo "$ok"
}

watch_resume() {
    seen=$(count_sleeps) || return 0
    while :; do
        sleep 3
        now=$(count_sleeps)
        [ "$now" != "$seen" ] || continue
        seen=$now
        sleep 2
        cover=$(find_cover) || continue
        note "resumed from sleep ($now): the Type Cover connects again ($cover)"
        reconnect_cover "$cover"
    done
}
watch_resume &

attach=
fixes=0
fixed_at=0
booted=0
while :; do
    event=$(find_mouse_event)
    [ -n "$event" ] || { sleep 3; continue; }
    hid=$(hid_of "$event")
    usb=$(usb_of "$hid")
    if [ "$booted" = 0 ]; then
        booted=1
        note "boot: the Type Cover connects again ($usb)"
        reconnect_cover "$usb"
        sleep 3
        continue
    fi
    current=$(attach_of "$usb")
    [ "$current" = "$attach" ] || { attach=$current; fixes=0; }
    [ $(($(date +%s) - fixed_at)) -lt "$held" ] || fixes=0
    [ "$fixes" -lt 2 ] || { sleep 5; continue; }
    wait_for_motion "$input/$event" || continue
    now=$(date +%s)
    [ $((now - fixed_at)) -lt "$held" ] || fixes=0
    fixes=$((fixes + 1))
    fixed_at=$now
    case $fixes in
        1) note "touchpad in mouse mode ($hid): hid-multitouch binds it again"
           rebind_touchpad "$hid" ;;
        2) note "touchpad still in mouse mode: the Type Cover connects again ($usb)"
           reconnect_cover "$usb" ;;
    esac
    sleep 3
done
