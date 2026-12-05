# AT Translated Set 2 keyboard (i8042, atkbd), the built-in keyboard of most laptops.
# InputReader treats a built-in keyboard as part of the screen and turns the arrow keys with the display
# rotation. On a laptop whose panel is portrait-native (Chuwi MiniBook X, #142) the screen sits in rotation 90
# or 270 in normal use, so Left, Right, Up and Down went to the wrong direction. A laptop keyboard is fixed to
# the base: its arrows always point the way they are printed.
keyboard.orientationAware = 0
