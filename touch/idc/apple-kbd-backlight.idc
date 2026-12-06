# Apple MacBook internal keyboard (USB, driven by hid-apple): its backlight is the LED applesmc registers
# (smc::kbd_backlight), which sits under the SMC platform device and not under the keyboard, so the
# input reader does not find it by itself. Pointing the keyboard at it lets Android's keyboard backlight
# keys (F5/F6, KEYBOARD_BACKLIGHT_DOWN/UP) change the brightness. Installed once per keyboard product id
# from device.mk (#158).
device.additionalSysfsLedsNode = /sys/class/leds/smc::kbd_backlight
