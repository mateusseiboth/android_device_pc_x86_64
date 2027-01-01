# Elantech touchpads on psmouse's PS/2 protocol (device name "ETPS/2 Elantech Touchpad"), as in the ThinkPad
# T14s Gen 1 AMD (#748), whose i2c-piix4 SMBus has no Host Notify, so elan_i2c never takes the pad over.
# The firmware's pressure is low: libinput counts a touch from 10 (AttrPressureRange=10:8 for every Elantech
# touchpad), while libgestures wants 25 for a tap, so light taps did not click on most of the pad.
gestureProp.Tap_Minimum_Pressure = 10.0
# Hardware version 4 reports the contact width in sensor traces of about 4.3 mm (touch major = traces *
# x_max / (x_traces - 1)). A fingertip reads 4 traces, 17 mm, and one trace more crossed libgestures' default
# Palm Width of 21.2 mm, which turned a firmer tap into a palm. Six traces (25.6 mm) are still a finger.
gestureProp.Palm_Width = 29.0
