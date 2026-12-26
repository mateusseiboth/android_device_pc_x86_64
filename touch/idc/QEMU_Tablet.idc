# QEMU's usb-tablet and virtio-tablet-pci, and Hyper-V's synthetic mouse (hid-hyperv, #594), are
# absolute pointing devices: they report where the pointer is instead of how far it moved, with
# mouse buttons but no touch events. Android's InputReader has no class that uses them: it drops the
# USB tablet and the Hyper-V mouse (no BTN_TOUCH, no relative axes) and makes the virtio tablet a
# keyboard (its wheel keys), so clicks do nothing. touch.emulateTouch
# (patches/frameworks/native) makes this device a single-touch screen and its primary button the
# touch contact; touch.deviceType tells the touch mapper to use the absolute coordinates directly. device.mk installs this file under the names Android sees: the two
# names QEMU has used for its USB tablet, the virtio tablet's name, the virtio tablet's
# vendor/product ID (0627:0003) and the Hyper-V mouse's name. The USB tablet's 0627:0001 is shared
# by QEMU's mouse and keyboard, so only its name can identify it; Hyper-V's IDs come from the host.
touch.deviceType = touchScreen
touch.emulateTouch = 1
# The tablet's coordinates are fixed to the VM's display, like a panel's: rotate them with the screen.
touch.orientationAware = 1
# The VM's tablet is the built-in touch screen of its primary display, not a peripheral with its
# own display (and it must not look for an external one).
device.internal = 1
