# CapivaConnect's virtual keyboard (the phone typing on this computer, packages/apps/CapivaConnect, #763). It is a
# uinput device, which the input reader counts as built in, and a built-in keyboard turns its arrows with the panel
# and gets tied to the built-in display. The input service creates it with no display and waits for a keyboard with
# no display, so it gave up after a minute and the phone's keys went injected. Like any USB keyboard it does not
# belong to a display: keys go to the focused window of the focused display. The ids exist only for this file.
keyboard.orientationAware = 0
