# The trackpad of the MacBook. The driver already leaves palms out and gives a pressure from 0 to 255.
device.internal = 1
touch.deviceType = touchPad
gestureProp.Pressure_Calibration_Offset = 0.0
gestureProp.Pressure_Calibration_Slope = 1.0
gestureProp.Tap_Minimum_Pressure = 20.0
gestureProp.Palm_Pressure = 200.0
# The curves count on a screen with 133 dots per inch, this one has 224
gestureProp.Point_X_Out_Scale = 1.6
gestureProp.Point_Y_Out_Scale = 1.6
gestureProp.Scroll_X_Out_Scale = 1.6
gestureProp.Scroll_Y_Out_Scale = 1.6
# Nothing moves when this trackpad is pressed, so a click does not have to stop the pointer: not for 0.2 s at each
# press and release, and not for as long after a finger has left
gestureProp.One_Finger_Click_Wiggle_Timeout = 0.05
gestureProp.Wiggle_Button_Down_Timeout = 0.05
gestureProp.Wiggle_Timeout = 0.03
gestureProp.Button_Evaluation_Timeout = 0.03
gestureProp.Change_Timeout = 0.06
# Palms are left out already, so the edges may be used
gestureProp.Palm_Edge_Zone_Width = 3.0
gestureProp.Tap_Exclusion_Border_Width = 2.0
