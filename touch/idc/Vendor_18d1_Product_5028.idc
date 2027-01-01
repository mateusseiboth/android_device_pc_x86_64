# Google Pixelbook (eve) touchpad, HID over I2C ("ACPI0C50:00 18D1:5028", hid-multitouch), #785.
# libgestures settings of ChromiumOS's own file for this touchpad (xorg-conf 50-touchpad-cmt-eve.conf, also in
# board-overlays overlay-eve gesture/), the same library with the same tuning: pressure scale, stationary wiggle
# filter and stationary move limits against a pointer that drifts or jumps while a finger rests or lifts, and the
# palm limits. The reporter found the pointer far too fast; these values are not a speed change, and the speed
# needs the touchpad's axis resolution from the reporter (getevent -lp) before anything is scaled.
gestureProp.Integrated_Touchpad = 1
gestureProp.Pressure_Calibration_Offset = 0.0
gestureProp.Pressure_Calibration_Slope = 2.0
gestureProp.Pressure_Minimum_Threshold = 0.1
gestureProp.Filter_Low_Pressure = 1
gestureProp.Stationary_Wiggle_Filter_Enabled = 1
gestureProp.Finger_Moving_Energy = 0.0008
gestureProp.Finger_Moving_Hysteresis = 0.0004
gestureProp.Max_Stationary_Move_Speed = 47
gestureProp.Max_Stationary_Move_Speed_Hysteresis = 1
gestureProp.Max_Stationary_Move_Suppress_Distance = 0.2
gestureProp.Box_Width = 0.2
gestureProp.Box_Height = 0.2
gestureProp.Pinch_Enable = 1
gestureProp.Palm_Pressure = 220.0
gestureProp.Palm_Width = 12.0
gestureProp.Multiple_Palm_Width = 30.0
gestureProp.Palm_Filter_Top_Edge_Enable = 1
gestureProp.Tap_Exclusion_Border_Width = 4.0
gestureProp.Palm_Edge_Zone_Width = 7.0
gestureProp.Smooth_Accel = 1
gestureProp.Tap_Minimum_Pressure = 15.0
