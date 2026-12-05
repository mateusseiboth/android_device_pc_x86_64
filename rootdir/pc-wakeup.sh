#!/system/bin/sh
# Touchpads do not wake the PC from sleep (init.pc.rc, once the boot completed and every driver bound).
# An I2C touchpad (i2c-hid) is a wakeup source by default, and some send events while the PC goes to
# sleep or under a closed lid: a Dell Latitude 7490's woke it right after it slept. Keyboards and the
# power button still wake it. A touchpad is an input device with INPUT_PROP_POINTER (bit 0 of its
# properties); its I2C device is the one that holds the wakeup switch.
for props in /sys/bus/i2c/devices/*/*/input/input*/properties \
             /sys/bus/i2c/devices/*/*/*/input/input*/properties; do
    [ -r "$props" ] || continue
    # Bit 0 set: the last hex digit is odd.
    case $(cat "$props") in *[13579bdfBDF]) ;; *) continue ;; esac
    dev=${props%%/input/*}
    while [ "$dev" != /sys/bus/i2c/devices ] && [ ! -w "$dev/power/wakeup" ]; do
        dev=${dev%/*}
    done
    [ -w "$dev/power/wakeup" ] && echo disabled > "$dev/power/wakeup"
done
# Wired network cards (PCI class 0x0200) wake the PC when their link changes, and the link changes while
# the PC goes to sleep: every suspend of a Latitude 7490 (e1000e) aborted at once. Android has no use for
# wake-on-LAN; Wi-Fi cards are left as they are.
for dev in /sys/bus/pci/devices/*; do
    case $(cat "$dev/class" 2>/dev/null) in 0x0200*) ;; *) continue ;; esac
    [ -w "$dev/power/wakeup" ] && echo disabled > "$dev/power/wakeup"
done
# Firmware that sets the "low power S0" flag (most Intel laptops since Tiger Lake) makes Linux sleep with s2idle,
# which keeps the CPU, the memory and every device powered and only reaches a low state when every driver cooperates:
# a ThinkBook 21DM (i5-1235U) offered S3 ("supports S0 S3 S4 S5") but suspended with s2idle and lost 4% of the
# battery per hour with the lid closed (#121). S3 needs no driver to cooperate, so it is used whenever the firmware
# lists it. androidboot.pc.mem_sleep=s2idle (GRUB) keeps the kernel's choice for a machine whose S3 fails.
mem_sleep=/sys/power/mem_sleep
case $(cat "$mem_sleep" 2>/dev/null) in
    *deep*) [ "$(getprop ro.boot.pc.mem_sleep)" = s2idle ] || echo deep > "$mem_sleep" ;;
esac
exit 0
