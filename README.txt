Turkey Feeder

Built this project because I didn't want to have to go outside and
feed our turkeys in the winter. Originally, this was based on the 
Arduino UNO R3 but works well with the Arduino NANO. 

Credit to those I built on:
https://github.com/anthonyshibitov/text1306
Anthony's driver was a great launchpad for a lower RAM based SSD1306
driver compared to U8G2. The embedded version here adds a 7x16 double
row font as well as a lot of function overloading and I2C
streamlining.
https://www.instructables.com/Automatic-Arduino-Pet-Feeder-3D-Printed
-With-Stepp/
This is the core design for the actual feeder. While I made my own
chassis and control board this has a lot of great info to launch from.

An OLED was selected to handle the cold temperatures - below -20F -
and the display works great there; the Amazon driver chip not so much.
So, a heater was provisioned on the back of the display with the TMP36
mounted on the opposite corner to sense when heat is needed. Nominal
heater control is +32F +/- 5F.

A menu is available for configuration using the keypad
 - A : Set first feeder time, HH:MM
 - B : Set second feeder time, HH:MM
 - C : Manually feed
 - D : Debug Menu
 - * : Program Stepper Rotations
 - # : Program RTC Date/Time, MM/DD:YY HH:MM:SS
 
Configuration is stored in the onboard EEPROM:
 - Feed1 time, Default 08:00, 24 hr time
 - Feed2 time, Default 18:00, 24 hr time
 - Heater Setpoint, Default 32F (0C)
 - Stepper Rotations, Default 60

Featured Devices:
 - DS3231 RTC
 - TMP36 temperature sensor
 - SSD1306, or equivalent, 128x64 OLED display
 - 4x4 Matrix Keypad
 - A4988, or equivalent, Stepper Driver

Targetted Device: 
 - ATmega 328 or similar, ATmega 328PB preferred

Minimum Device Requirements:
 - 24kB FLASH
 - 2kB RAM
 - 128byte EEPROM

PCA Project:
 - https://365.altium.com/files/062F7A2C-8414-4690-BCF4-CBA9C109342A
 This project is imperfect but coming along. At least one white wire
 was required for the A4 build to function correctly.

Arduino IO Assignments:
 - D0  : UART RX
 - D1  : UART TX
 - D2  : COL4
 - D3  : COL3
 - D4  : COL2
 - D5  : COL1
 - D6  : ROW4
 - D7  : ROW3
 - D8  : ROW2
 - D9  : ROW1
 - D10 : MTR_STEP
 - D11 : MTR_DIR
 - D12 : MTR_EN_L
 - D13 : HTR_EN
 - A0  : NOT USED
 - A1  : NOT USED
 - A2  : NOT USED
 - A3  : TMP36
 - A4  : I2C_SDA
 - A5  : I2C_SCL
 - A6  : NOT USED
 - A7  : NOT USED
 