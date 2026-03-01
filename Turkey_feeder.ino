#include <Arduino.h>
#include <EEPROM.h>
#include <DS3231.h>
#include <Wire.h>
#include <Keypad.h>
#include "BasicStepperDriver.h"
#include <string.h>
#include "text1306.h"
#include <Temperature_LM75_Derived.h>

// Motor steps per revolution. Most steppers are 200 steps or 1.8 degrees/step
// Set to 3X, motor steps is 200 but the gear ratio is 20teeth on the motor
//   and 60teeth on the Gear.
#define MOTOR_STEPS 200*3
#define RPM 60

// Since microstepping is set externally, make sure this matches the selected mode
// If it doesn't, the motor will move at a different RPM than chosen
// 1=full step, 2=half step etc.
#define MICROSTEPS 1

const byte ROWS = 4;
const byte COLS = 4;

// All the wires needed for full stepper functionality
const byte stepPin = 10;
const byte dirPin = 11;
const byte sleepPin = 12;
const byte htrPin = 13;
const int analogPin = A3;

const char keys[ROWS][COLS] = {
  {'1','2','3','A'},
  {'4','5','6','B'},
  {'7','8','9','C'},
  {'*','0','#','D'}
};
const byte C_NotNum = 9;  //Any value above this is not a decimal value
const byte C_Asterisk = 14; //* key value

// EEPROM Addresses
const byte C_EepromRotationsAddr = 0; // EEPROM address where the Rotations per feeding is stored
const byte C_EepromFeed1Addr = 10;    // EEPROM address where the first feed time array is stored
const byte C_EepromFeed2Addr = 20;    // EEPROM address where the second feed time array is stored
const byte C_EepromHTRSetAddr = 30;   // EEPROM address where the heater set point is stored
const byte C_EepromTempSrcAddr = 40;  // EEPROM address where the temperature source is measured
                                      // 0 = Analog 3 (TMP36), 1 = RTC Internal, 2 = TMP100

const byte rowPins[ROWS] = {9, 8, 7, 6}; //connect to the row pinouts of the keypad
const byte colPins[COLS] = {5, 4, 3, 2}; //connect to the column pinouts of the keypad

long rotations = 0;  // Store in 1/10th rotation per bit

Keypad keypad = Keypad( makeKeymap(keys), rowPins, colPins, ROWS, COLS );
RTClib rtcRead; //(A4, A5);
DS3231 rtcSet; 

//Use the TMP100 onboard sensor
TI_TMP100 tmp100;

// 2-wire basic config, microstepping is hardwired on the driver
BasicStepperDriver stepper(MOTOR_STEPS, dirPin, stepPin, sleepPin);

TextDisplay OLED;

// Program values
char key[9] = {0x20};
char charTemp[5];
char timeNow[9];
char timeLast[9];
char feed1[9], feed2[9];
char dateNow[9];
bool debug = false;
byte dButtonRegister = 0;
byte useRTCTemp = 0;
byte htrControlButton = 0;
byte loopCount = 0;
byte setDebug = 0;
bool dateFlag = false;
int temperature = 990;  // Store in 1/10th degrees per bit
int temperatureLast = 0;
bool htrStatus = false;
bool htrStatusLast = false;
bool EHeater = false;
int heaterSetpoint = 0;
char writeLine[19];     // Size of display plus null terminating character

// Exponential filtering for temperature
#define TEMP_FILTER_SHIFT 5
long filteredTemp;

bool reprintDisplay = true; // Make sure it prints the first time

// DISPLAY TEXT CONSTANTS IN PROM
const char C_Row2Text[] PROGMEM = "TEMP:";
const char C_Row2TextHtr[] PROGMEM = " HTR:";
const char C_Row3Text[] PROGMEM = "FEED1:" ;
const char C_Row4Text[] PROGMEM = "FEED2:" ;
const char front[] PROGMEM = "Enter FEED";
const char back[] PROGMEM = ": HH:MM";
const char dateAsk[] PROGMEM = "Enter MM/DD/YY    ";
const char timeAsk[] PROGMEM = "Enter HH:MM:SS";
const char errorRow1[] PROGMEM = "Error,0-9,* only   ";
const char errorRow2[] PROGMEM = "Try again...       ";
const char rotConst[] PROGMEM = "Rotations: ";

/*****************************************************************************/
// INITIALIZE HARDWARE
/*****************************************************************************/
 void setup() {
  Serial.begin(115200); 
  Serial.println(F("Start Display"));
  Wire.begin(); // Start I2C Interface

  // Configure Display
  OLED.init(0); 
  OLED.clearAll();
  OLED.inverted(false);
  OLED.flipDisplay(false);
  OLED.writeLineStream(0, F("Turkey Feeder V2"));
  delay(1000);

  // Setup RTC
  Serial.println(F("Setup RTC to report 24h time"));
  rtcSet.setClockMode(false);  // set to 24h

  // Setup Motor
  Serial.println(F("Setup Motor pins..."));
  stepper.begin(RPM, MICROSTEPS);
  stepper.setEnableActiveState(LOW);

  // Read EEPROM statics
  Serial.println(F("Get default turns from EEPROM"));
  EEPROM.get(C_EepromRotationsAddr,rotations);
  Serial.print(F("EEPROM turns was: "));
  Serial.println(rotations);
  Serial.println(F("Get feed time from EEPROM"));  
  readStringFromEEPROM(C_EepromFeed1Addr, feed1, sizeof(feed1));
  readStringFromEEPROM(C_EepromFeed2Addr, feed2, sizeof(feed2));
  Serial.print(F("Feed1 was: "));
  Serial.println(feed1);
  Serial.print(F("Feed2 was: "));
  Serial.println(feed2);

  // Setup Heater IO
  pinMode(htrPin, OUTPUT);
  digitalWrite(htrPin, LOW);
  Serial.println(F("Heater pin 13 set to off"));

  // Get Temp source from EEPROM
  EEPROM.get(C_EepromTempSrcAddr, useRTCTemp);
  Serial.print(F("Temperature source set is: "));
  Serial.println(useRTCTemp);

  // Primen the filter source for the TMP36
  filteredTemp = getTemp();

  // Get Heater setpoint from EEPROM
  EEPROM.get(C_EepromHTRSetAddr, heaterSetpoint);
  Serial.print(F("Heater setpoint is: "));
  Serial.println(heaterSetpoint);

  Serial.println(F("Turkey Feeder setup complete."));
}

/*****************************************************************************/
// MAIN LOOP
/*****************************************************************************/
void loop() {
  byte j = 0;
  char button = '*';

  getTimeStr(timeNow, sizeof(timeNow));
  if (!dateFlag || (memcmp(timeNow, "00:00:01", 8) == 0)){
    getDateStr(dateNow, sizeof(dateNow));
    dateFlag = true;
  }
  // Get temperature from various sources scaled to 1/10F per bit
  switch (useRTCTemp) {
    case 1: {
      temperature = int(rtcSet.getTemperature() * 10);
      temperature = temperature * 18 + 320;
      if (debug && setDebug == 0) {
        Serial.print(F("Src 1, temp is: "));
      }
      break;
    }
    case 2: {
      temperature = int(tmp100.readTemperatureF() * 10);
      if (debug && setDebug == 0) {
        Serial.print(F("Src 2, temp is: "));
      }
      break;
    }
    default: {
      updateTemperature();
      break;
    }
  }
  if (debug && setDebug == 0) {
    Serial.println(temperature / 10);
  }
  // Handle a fresh EEPROM
  if (heaterSetpoint == -32768) {
    heaterSetpoint = 320;
  }
  // Turn on the heater if we are 5 degrees under the setpoint
  if (EHeater == false) {
    if (temperature < (heaterSetpoint - 50)){
      digitalWrite(htrPin, HIGH);
      htrStatus = true;
    }
     // Disable the heater if we are 5 degrees over the setpoint
    else if (temperature > (heaterSetpoint + 50)){
      digitalWrite(htrPin, LOW);
      htrStatus = false;
    }
  }
  else {
    htrStatus = true;
  }

  // Write Line 0
  if (memcmp(timeLast, timeNow, sizeof(timeLast)) != 0) {
    resetWriteLine();
    memcpy(writeLine, dateNow, sizeof(dateNow) - 1);      // Nix null char
    memcpy(writeLine + 10, timeNow, sizeof(timeNow) - 1); // Nix null char
    OLED.writeLineStream(0, writeLine);
    memcpy(timeLast, timeNow, sizeof(timeNow));
  }

  // Write Line 1
  if (temperatureLast != temperature || htrStatus != htrStatusLast) {
    resetWriteLine();
    memcpy_P(writeLine, C_Row2Text, sizeof(C_Row2Text) - 1);      // Nix null char
    formatTemp(charTemp, temperature, sizeof(charTemp));
    memcpy(writeLine + 6, charTemp, sizeof(charTemp) - 1);
    memcpy_P(writeLine + 9, PSTR("F "), 2);
    memcpy_P(writeLine + 12, C_Row2TextHtr, sizeof(C_Row2TextHtr) - 1);
    writeLine[17] = htrStatus ? '1' : '0';
    OLED.writeLineStream(1, writeLine);
    temperatureLast = temperature;
    htrStatusLast = htrStatus;
  }

   // Refresh the lower 2 lines if needed
  if (reprintDisplay) {
    resetWriteLine();
    memcpy_P(writeLine, C_Row3Text, sizeof(C_Row3Text) - 1);      // Nix null char
    memcpy(writeLine + 7, feed1, sizeof(feed1) - 1); // Nix null char
    OLED.writeLineStream(2, writeLine);

    resetWriteLine();
    memcpy_P(writeLine, C_Row4Text, sizeof(C_Row4Text) - 1);      // Nix null char
    memcpy(writeLine + 7, feed2, sizeof(feed2) - 1); // Nix null char
    OLED.writeLineStream(3, writeLine);

    reprintDisplay = false;
  }
    
   button = keypad.getKey();
   /***************************************************************************/
   // Set feed times
   /***************************************************************************/
   if ((button == 'A') || (button == 'B')){
    reprintDisplay = true;
    char index[2] = {'0', '\0'};    
    if(button == 'A'){
      index[0] = '1';
      Serial.println("1");
    }
    else {
      index[0] = '2';
    }
    OLED.clearAll();

    byte val;
    if (debug) {
      Serial.print(button);
      Serial.println();
    }
    resetWriteLine();
    memcpy_P(writeLine, front, sizeof(front) - 1);      // Nix null char
    memcpy(writeLine + 10, index, 1); // Nix null char
    memcpy_P(writeLine + 11, back, sizeof(back) - 1);      // Nix null char
    OLED.writeLineStream(0, writeLine);
    
    byte hrCheck = 0;
    char feed[9] = {0x20};
    bool error = false;
    for (byte j = 0; j < 5; j++) {
      feed[j] = keypad.waitForKey();
      val = keyToInt(feed[j]);
      switch (j) {
        case 0: {
          if (val == 2) {
            hrCheck = 1;
          }
          else if (val > 2) {
            error = true;
          }
          break;
        }
        case 1: {
          feed[j+1] = ':';
          j++;
          if (val > 3 && hrCheck == 1) {
            error = true;   
          }
          break;
        }
        case 3: {
          if (val > 5) {
            error = true;       
          }
          break;   
        }     
        case 4: {
          if (val > 9) {
            error = true;        
          }
          break;  
        }
      } 
      // Check if an invalid entry was provided
      if (error == true) {
        OLED.clearAll();
        OLED.writeLineStream(0, F("Invalid Time. Was:"));
        OLED.writeLineStream(1, feed);
        delay(1000);
        
        OLED.clearAll();
        resetWriteLine();
        memcpy_P(writeLine, front, sizeof(front) - 1);      // Nix null char
        memcpy(writeLine + 10, index, 1); // Nix null char
        memcpy_P(writeLine + 11, back, sizeof(back) - 1);      // Nix null char
        OLED.writeLineStream(0, writeLine);
        for (byte mm = 0;mm <= sizeof(feed) - 1; mm++) {
          feed[mm] = 0x20;
        }
        j=0;
        error = false;       
      }

      // Show what was entered
      OLED.writeLineStream(1, feed);
    }
    Serial.println(F("Time check passed"));
    // Append time in seconds and null char for string formatting
    feed[5] = ':';
    feed[6] = '0';
    feed[7] = '0';
    feed[8] = '\0';
    if(index[0] == '1'){
      if (memcmp(feed, feed1, sizeof(feed1)) != 0) {
        memcpy(feed1, feed, sizeof(feed));
        writeStringToEEPROM(C_EepromFeed1Addr, feed1, sizeof(feed1));
      }
    }
    else if (index[0] == '2') {
      if (memcmp(feed, feed2, sizeof(feed2)) != 0) {
        memcpy(feed2, feed, sizeof(feed));
        writeStringToEEPROM(C_EepromFeed2Addr, feed2, sizeof(feed2));
      }
    }
    if (debug) {
      if (index[0] == '1') {Serial.println(feed1);}
      else {Serial.println(feed2);}
    }
    delay(1000);
    OLED.clearAll();
   }
   /***************************************************************************/
   // Show time and Date
   /***************************************************************************/
   if(button == 'D'){
    if (debug) {
      Serial.println(F("D"));
    }
    reprintDisplay = true;
    byte exit = 0;
    bool runSplash = true;
    while (exit == 0) {
      if (runSplash == true) {
        OLED.clearAll();
        resetWriteLine();
        memcpy_P(writeLine, PSTR("Debug Mode:"), 11);      // Nix null char
        writeLine[12] = (debug == true) ? '1' : '0';
        OLED.writeLineStream(0, writeLine);
        OLED.writeLineStream(2, F("Use Cheatsheet"));
      }

      char debugButton = keypad.getKey();
      if (debugButton == 'D') {  
        runSplash = true; 
        if (debug == false) {
          Serial.println(F("Debug mode active"));
          debug = true;
        }
        else {
          debug = false;
          setDebug = 0;
          Serial.println(F("Debug mode no longer active."));
          Serial.println();
        }
      }
      else if (debugButton == '1') {
        exit = 1;
      }
      else if (debugButton == '2') {
        runSplash = false;
        switch (useRTCTemp) {
          case 0: 
            useRTCTemp = 1;
            EEPROM.update(C_EepromTempSrcAddr, useRTCTemp);
            OLED.clearLine(1);
            OLED.writeLineStream(3, F("Temp SRC: RTC"));
            delay(1000);
            OLED.clearLine(3);
            break;
          case 1: 
            useRTCTemp = 2;
            EEPROM.update(C_EepromTempSrcAddr, useRTCTemp);
            OLED.clearLine(1);
            OLED.writeLineStream(3, F("Temp SRC: TMP100"));
            delay(1000);
            OLED.clearLine(3);
            break;
          case 2:
            useRTCTemp = 0;
            EEPROM.update(C_EepromTempSrcAddr, useRTCTemp);
            OLED.clearLine(1);
            OLED.writeLineStream(3, F("Temp SRC: TMP36"));
            delay(1000);
            OLED.clearLine(3);
            break;
          default:
            useRTCTemp = 3;
            EEPROM.update(C_EepromTempSrcAddr, useRTCTemp);
            OLED.clearLine(1);
            OLED.writeLineStream(3, F("Temp SRC: TMP36"));
            delay(1000);
            OLED.clearLine(3);
            break;
        }
      }
      else if (debugButton == '3') {
        runSplash = false;
        switch (htrControlButton) {
          case 0: {
            EHeater = false; 
            eHeaterStatus();
            htrControlButton++;
            break;
          }
          case 1: {
            EHeater = true;
            digitalWrite(htrPin, HIGH);
            htrStatus = true;
            eHeaterStatus();
            htrControlButton++; 
            break; 
          }       
          case 2: {
            digitalWrite(htrPin, LOW);
            htrStatus = false;
            eHeaterStatus();
            htrControlButton = 0;
            break;
          }
        }
        delay(1000);
        OLED.clearLine(1);
        OLED.clearLine(3);
      }
      else if (debugButton == '4') {
        runSplash = true;
        Serial.println();
        OLED.writeLineStream(1, F("Printed Space"));
        delay(1000);
        OLED.clearLine(1);
        OLED.clearLine(3);
      }
      else if (debugButton == '5') {
        runSplash = false;
        int rotCheck = 0;
        EEPROM.get(C_EepromRotationsAddr, rotCheck);
        char tempRot[5];
        tempRot[0] = (rotCheck / 100) % 10 + '0' ;
        tempRot[1] = (rotCheck / 10) % 10 + '0' ;
        tempRot[2] = '.';
        tempRot[3] = (rotCheck % 10) + '0' ;
        tempRot[4] = '\0';
        resetWriteLine();
        memcpy_P(writeLine, PSTR("Rotations:"), 10);
        memcpy(writeLine + 11, tempRot, sizeof(tempRot) - 1);
        OLED.writeLineStream(1, writeLine);
        delay(1000);
        OLED.clearLine(1);
        OLED.clearLine(3);
      }
      else if (debugButton == '6') {
        runSplash = false;
        char htrSPChar[3] = {0x20, 0x20, 0x00};
        byte val;
        byte keyCnt = 2;
        for (byte i=0;i<keyCnt;i++) {
          OLED.writeLineStream(1, F("Enter HTR Setpoint."));
          OLED.writeLineStream(3, htrSPChar);
          htrSPChar[i] = keypad.waitForKey();
          val = keyToInt(htrSPChar[i]);
          // Bad entry, tell the tail and let them try again
          if (val > C_NotNum){
            OLED.clearAll();
            OLED.writeLineStream(0, (const __FlashStringHelper*)errorRow1);
            OLED.writeLineStream(1, (const __FlashStringHelper*)errorRow2);
            j=0;
            for (byte mm=0; mm<=8; mm++){
              key[mm] = 0x20;
            }
            delay(1000);
          }
          else {
            switch (i) {
              // Store in 1/10th F per bit
              case 0: {heaterSetpoint = val * 100; break;}
              case 1: {heaterSetpoint = heaterSetpoint + (val * 10); break;}
            }
          }
        }
        OLED.writeLineStream(1, F("Enter HTR Setpoint."));
        OLED.writeLineStream(3, htrSPChar);
        delay(1000);
        OLED.clearLine(1);
        OLED.clearLine(3);
        EEPROM.put(C_EepromHTRSetAddr, heaterSetpoint);
        Serial.println(F("Saved htrSetPoint Value to EEPROM"));
      }
      else if (debugButton == '7') {
        runSplash = false;
        int setPoint = 0;
        EEPROM.get(C_EepromHTRSetAddr, setPoint);
        Serial.println(setPoint);
        resetWriteLine();
        memcpy_P(writeLine, PSTR("HTR Set Point:"), 14);
        memcpy(writeLine + 15, charTemp, sizeof(charTemp) - 1);
        OLED.writeLineStream(1, writeLine);
        Serial.print(F("HTR Set Point: "));
        Serial.println(setPoint);
        delay(1000);
        OLED.clearLine(1);
        OLED.clearLine(3);
      }
      else {
        runSplash = false;
      }
    }
   }

   /***************************************************************************/
   // Run Motor once
   /***************************************************************************/
   if(button == 'C'){  // 'C'
    if (debug) {
      Serial.println(F("C"));
    }
    reprintDisplay = true;
    OLED.clearAll();
    OLED.writeLineStream(0, F("Running Motor..."));
    stepper.enable();
    stepper.rotate((360 * rotations) / 10);
    stepper.disable();
   } 

   /***************************************************************************/
   // Set the Time
   /***************************************************************************/
   if(button == '#'){
    if (debug) {
      Serial.print(F("#"));
      Serial.println();
    }
    reprintDisplay = true;

    byte val, year, month, day;
    byte monthCheck = 0, dayCheck = 0, hrCheck2 = 0;
    OLED.clearAll();
    for (j=1;j<9;j++){    
      OLED.writeLineStream(0, (const __FlashStringHelper*)dateAsk);
      key[j] = keypad.waitForKey();
      val = keyToInt(key[j]);
      // Bad entry, tell the tail and let them try again
      if (val > C_NotNum){
        OLED.clearAll();
        OLED.writeLineStream(0, (const __FlashStringHelper*)errorRow1);
        OLED.writeLineStream(1, (const __FlashStringHelper*)errorRow2);
        j=0;
        for (byte mm=0; mm<=8; mm++){
          key[mm] = 0x20;
        }
        delay(1000);
      }
      else{
        switch (j){
          case 1: {
            month = val * 10;
            if (val > 1) {
              OLED.clearAll();
              OLED.writeLineStream(0, (const __FlashStringHelper*)errorRow1);
              OLED.writeLineStream(1, (const __FlashStringHelper*)errorRow2);
              j=0;
              for (byte mm=0; mm<=8; mm++){
                key[mm] = 0x20;
              }
              delay(1000);
              break;
            }
            else if (val == 1) {
              monthCheck = 1;
              break;
            }
            else {
              Serial.println(monthCheck);
              break;
            }
          }
          case 2: {// and 3
            // Calculate the full month, put a colon on the LCD and double increment the count
            month = month + val; 
            key[3] = '/';            
            j++;
            if (val > 2 && monthCheck == 1) {
              OLED.clearAll();
              OLED.writeLineStream(0, (const __FlashStringHelper*)errorRow1);
              OLED.writeLineStream(1, (const __FlashStringHelper*)errorRow2);
              j=0;
              for (byte mm=0; mm<=8; mm++){
                key[mm] = 0x20;
              }
              delay(1000);
              break;
            }
            else if (val == 0 && monthCheck == 0) {
              OLED.clearAll();
              OLED.writeLineStream(0, (const __FlashStringHelper*)errorRow1);
              OLED.writeLineStream(1, (const __FlashStringHelper*)errorRow2);
              j=0;
              for (byte mm=0; mm<=8; mm++){
                key[mm] = 0x20;
              }
              delay(1000);
              break;
            }
            else {
              break;
            }
          }
          case 4: {
            day = val * 10;
            if (val > 3) {
              OLED.clearAll();
              OLED.writeLineStream(0, (const __FlashStringHelper*)errorRow1);
              OLED.writeLineStream(1, (const __FlashStringHelper*)errorRow2);
              j=0;
              for (byte mm=0; mm<=8; mm++){
                key[mm] = 0x20;
              }
              monthCheck = 0;
              delay(1000);
              break;
            }
            else if (val == 3) {
              dayCheck = 1;
              break;
            }
            else {
              break;
            }
          }
          case 5: {// and 6
            // Calculate the full day, put a colon on the LCD and double increment the count
            day = day + val;  
            key[6] = '/';
            key[8] = 0x20;  
            j++;
            if (val > 1 && dayCheck == 1) {
              OLED.clearAll();
              OLED.writeLineStream(0, (const __FlashStringHelper*)errorRow1);
              OLED.writeLineStream(1, (const __FlashStringHelper*)errorRow2);
              j=0;
              for (byte mm=0; mm<=8; mm++){
                key[mm] = 0x20;
              }
              monthCheck = 0;
              delay(1000);
              break;
            }
            else {
              break;
            }
          }
          case 7: {
            year = val * 10; break;
            key[8] = 0x20;
            break;
          }
          case 8: {
            year = year + val; break;
            break;
          }
          default: {break;}
        }  
        OLED.writeLineStream(1, key) ;
        Serial.print(F("Month: "));
        Serial.println(month);
        Serial.print(F("Day: ")); 
        Serial.println(day);
        Serial.print(F("Year: ")); 
        Serial.println(year);     
      }
    }
    dayCheck = 0;
    rtcSet.setDate(day);
    rtcSet.setMonth(month);
    rtcSet.setYear(year);
    delay(500);
    OLED.clearAll();
    // Get and report the updated value
    getDateStr(dateNow, sizeof(dateNow));
    resetWriteLine();
    memcpy_P(writeLine, PSTR("Date is:"), 8);
    memcpy(writeLine + 9, dateNow, sizeof(dateNow) - 1);
    OLED.writeLineStream(1, writeLine);
    delay(3000);

    /************************** GET THE TIME NOW *****************************/
    for (byte mm=0; mm <= 8; mm++){
      key[mm] = 0x20;
    }
    OLED.clearAll();

    delay(500);
    for (j=1;j<9;j++){
      OLED.writeLineStream(0, (const __FlashStringHelper*)timeAsk);
      Serial.println(timeAsk);
      key[j] = keypad.waitForKey();
      val = keyToInt(key[j]);
      // Bad entry, tell the tail and let them try again
      if (val > C_NotNum){;
        OLED.clearAll();
        OLED.writeLineStream(0, (const __FlashStringHelper*)errorRow1);
        OLED.writeLineStream(1, (const __FlashStringHelper*)errorRow2);
        delay(3000);
        j=0;
        for (byte mm=0; mm <= 8; mm++){
          key[mm] = 0x20;
        }
      }
      else{
        switch (j){
          case 1: {
            month = val * 10;
            key[8] = 0x20;
            if (val > 2) {
              OLED.clearAll();
              OLED.writeLineStream(0, (const __FlashStringHelper*)errorRow1);
              OLED.writeLineStream(1, (const __FlashStringHelper*)errorRow2);
              j=0;
              for (byte mm=0; mm<=8; mm++){
                key[mm] = 0x20;
              }
              delay(1000);
              break;
            }
            else if (val == 2) {
              hrCheck2 = 1;
              break;
            }
            else {
              break;
            }
          }
          case 2: {// and 3
            // Calculate the full month, put a colon on the LCD and double increment the count
            month = month + val; 
            key[3] = ':';
            j++;
            if (val > 3 && hrCheck2 == 1) {
              OLED.clearAll();
              OLED.writeLineStream(0, (const __FlashStringHelper*)errorRow1);
              OLED.writeLineStream(1, (const __FlashStringHelper*)errorRow2);
              j=0;
              for (byte mm=0; mm<=8; mm++){
                key[mm] = 0x20;
              }
              delay(1000);
              break;
            }
            else {
              break;
            }
          }
          case 4: {
            day = val * 10;
            if (val > 5) {
              OLED.clearAll();
              OLED.writeLineStream(0, (const __FlashStringHelper*)errorRow1);
              OLED.writeLineStream(1, (const __FlashStringHelper*)errorRow2);
              j=0;
              for (byte mm=0; mm<=8; mm++){
                key[mm] = 0x20;
              }
              hrCheck2 = 0;
              delay(1000);
              break;
            }
            else {
              break;
            }
          }
          case 5: {// and 6
            // Calculate the full month, put a colon on the LCD and double increment the count
            day = day + val;  
            key[6] = ':';
            j++;
            key[8] = 0x20;
            break;
          }
          case 7: {
            year = val * 10;
            if (val > 5) {
              OLED.clearAll();
              OLED.writeLineStream(0, (const __FlashStringHelper*)errorRow1);
              OLED.writeLineStream(1, (const __FlashStringHelper*)errorRow2);
              j=0;
              for (byte mm=0; mm<=8; mm++){
                key[mm] = 0x20;
              }
              hrCheck2 = 0;
              delay(1000);
              break;
            }
            else {
              break;
            }
          }
          case 8: {
            year = year + val;
            break;
          }
          default: {break;}
        }
        OLED.writeLineStream(1, key) ;       
      }
    }
    rtcSet.setHour(month);
    rtcSet.setMinute(day);
    rtcSet.setSecond(year);
    delay(500);
    OLED.clearAll();
    resetWriteLine();
    memcpy_P(writeLine, PSTR("Time is:"), 8);
    memcpy(writeLine + 9, timeNow, sizeof(timeNow) - 1);
    OLED.writeLineStream(1, writeLine);
    delay(3000);
    OLED.clearAll();
   }

   /**************************************************************************/
   // Program new rotations value
   /**************************************************************************/
   // TODO: Add display for current rotations count
   // TODO: Add escape key option, '#'?
   if(button == '*'){
    if (debug) {
      Serial.print(F("*"));
      Serial.println();
    }
    reprintDisplay = true;

    const byte C_ten = 10;
    byte val;
    OLED.clearAll();
    for (j=1;j<5;j++){
      OLED.writeLineStream(0, F("Enter Rotations"));
      OLED.writeLineStream(1, F("As XX*X, Eg 07*5"));
      resetWriteLine();
      memcpy_P(writeLine, rotConst, sizeof(rotConst) - 1);
      memcpy(writeLine + 11, key, sizeof(key) - 1);
      OLED.writeLineStream(2, writeLine);

      key[j] = keypad.waitForKey();
      val = keyToInt(key[j]);
      // Bad entry, tell the tail and let them try again
      if ((val > C_NotNum) and (val != C_Asterisk)){
        OLED.clearAll();
        OLED.writeLineStream(0, (const __FlashStringHelper*)errorRow1);
        OLED.writeLineStream(1, (const __FlashStringHelper*)errorRow2);
        for (byte mm=0;mm<9;mm++) {
          key[mm] = 0x20;
        }
        j=0;
        delay(3000);
        OLED.clearAll();
      }
      else{
        switch (j) {
          // Store in 1/10th rotation per bit
          case 1: rotations = val * C_ten * C_ten; break;
          case 2: rotations = rotations + (val * C_ten); break;
          case 3: 
            // Check to see if we get a decimal, aka *
            if (val != C_Asterisk) {
              // Error, invalid character sent
              OLED.clearAll();
              OLED.writeLineStream(0, F("Not an Astrisk"));
              OLED.writeLineStream(1, (const __FlashStringHelper*)errorRow2);
              for (byte mm=0;mm<9;mm++) {
                key[mm] = 0x20;
              }
              j=0;
              delay(3000);
              OLED.clearAll();        
            }
            else{
              key[3] = '.';
              break;
            }           
            //break;
          case 4: rotations = rotations + val; break;
          default: break;
        }
        resetWriteLine();
        memcpy_P(writeLine, rotConst, sizeof(rotConst) - 1);
        memcpy(writeLine + 11, key, sizeof(key) - 1);
        OLED.writeLineStream(2, writeLine);
      }
    }
    EEPROM.put(C_EepromRotationsAddr, rotations);
    OLED.clearAll();
    char tempRot[5];
    tempRot[0] = (rotations / 100) % 10 + '0';
    tempRot[1] = (rotations / 10) % 10 + '0';
    tempRot[2] = '.';
    tempRot[3] = (rotations % 10) + '0';
    tempRot[4] = '\0';
    resetWriteLine();
    memcpy_P(writeLine, rotConst, sizeof(rotConst) - 1);
    memcpy(writeLine + 11, tempRot, sizeof(tempRot) - 1);
    OLED.writeLineStream(0, writeLine);
    Serial.print((__FlashStringHelper*)rotConst);
    Serial.println(rotations / 10, DEC);
    delay(3000);
    OLED.clearAll();
   }

   /**************************************************************************/
   // Check if its feeding time
   /**************************************************************************/
   if (memcmp(feed1, timeNow, 8) == 0)
   {  
    stepper.enable();
    stepper.rotate((360 * rotations) / 10);
    stepper.disable();
    delay(1000);
   } 
   if (memcmp(feed2, timeNow, 8) == 0)
   { 
    stepper.enable();
    stepper.rotate((360 * rotations) / 10);
    stepper.disable();
    delay(1000);
   } 

   //Report button pressed
   if (button != '*' && button != '\0'){
    Serial.print(F("Who the heck pushed "));
    Serial.println(button);
   }
   delay(200); // Maybe we don't need to look that often...
} 
 
void getTimeStr(char buffer[], size_t len)
{
  DateTime t;
  const byte zeroOffset = 48; // ascii zero
  const byte tensFactor = 10;

  if (len >= 9) {
    t=rtcRead.now();
    if (t.hour() < tensFactor) {
      buffer[0]=zeroOffset;
    }
    else{
      buffer[0]=char((t.hour() / tensFactor) + zeroOffset);
    }
    buffer[1]=char((t.hour() % tensFactor) + zeroOffset);
    buffer[2]=58;
    if (t.minute() < tensFactor) {
      buffer[3]=zeroOffset;
    }
    else {
      buffer[3]=char((t.minute() / tensFactor) + zeroOffset);
    }
    buffer[4]=char((t.minute() % tensFactor) + zeroOffset);
    buffer[5]=58;
    if (t.second() < tensFactor){
      buffer[6]=zeroOffset;
    }
    else {
      buffer[6]=char((t.second() / tensFactor) + zeroOffset);
    }
    buffer[7]=char((t.second() % tensFactor) + zeroOffset);
    buffer[8]=0;
    if (debug) {
      Serial.print(buffer);
      Serial.println();
    }
  }
  else {
    Serial.println(F("Error in getTimeStr: Size of buffer < 8"));
  }
  return;
}

void getDateStr(char buffer[], size_t len)
{
  byte val;
  bool boolFlag ;
  const byte divider = 0x2F; // ascii slash
  const byte zeroOffset = 48; // ascii zero
  const byte tensFactor = 10;

  if (len >= 9) {
    val = rtcSet.getMonth(boolFlag);
    if (val<tensFactor){
      buffer[0]=zeroOffset;
    }
    else {
      buffer[0]=char((val / tensFactor) + zeroOffset);
    }
    buffer[1]=char((val % tensFactor) + zeroOffset);
    buffer[2]=divider;
    val = rtcSet.getDate();
    if (val < tensFactor){
      buffer[3]=zeroOffset;
    }
    else {
      buffer[3]=char((val / tensFactor) + zeroOffset);
    }
    buffer[4]=char((val % tensFactor) + zeroOffset);
    buffer[5]=divider;
    val = rtcSet.getYear();
    if (val < tensFactor){
      buffer[6]=zeroOffset;
    }
    else {
      buffer[6]=char((val / tensFactor) + zeroOffset);
    }
    buffer[7]=char((val % tensFactor) + zeroOffset);
    buffer[8] = '\0';
    if (debug) {
      Serial.print(buffer);
      Serial.println();
    }
  }
  else {
    Serial.println(F("Error in getDateStr: Size of buffer < 8"));
  }
  return;
}

byte keyToInt(char key)
{
  byte val;
  if (key > '/' && key < ':') {
    val = key - '0';
  }
  else {
    switch (key) {
      case 'A': val = 10; break;
      case 'B': val = 11; break;
      case 'C': val = 12; break;
      case 'D': val = 13; break;
      case '*': val = 14; break;
      case '#': val = 15; break;
      default: val = 99 ; break;
    }
  }
  return val;
}

void writeStringToEEPROM(int addrOffset, char* strToWrite, size_t len)
{
  EEPROM.update(addrOffset, len);
  addrOffset++;
  for (int i = 0; i < len; i++)
  {
    EEPROM.update(addrOffset + i, strToWrite[i]);
  }
}

void readStringFromEEPROM(int addrOffset, char* buffer, size_t len)
{
  byte storedLen = EEPROM.read(addrOffset);
  addrOffset++;
  if (storedLen == 0xFF || storedLen == 0 || storedLen > len) {
    buffer[0] = '\0';
    return;
  }

  for (byte i = 0; i < storedLen; i++) {
    buffer[i] = EEPROM.read(addrOffset + i);
  }
}

signed int getTemp()
{
  int read = (analogRead(analogPin) * 488L) / 1000;
  signed int CTemp = 0;
  if (read > 50) {
    //Add difference between read value and 50 onto CTemp
    CTemp = CTemp + (read - 50);
  }
  else if (read < 50) {
    //Subtract difference between 50 and read value from CTemp
    CTemp = CTemp - (50 - read);
  }
  else {
    //Do Nothing because temp is in fact 0C
  }
  return ((CTemp * 18) + 320);
}

void eHeaterStatus() 
{
  OLED.clearLine(1);
  resetWriteLine();
  memcpy_P(writeLine, PSTR("EHeater:"), 8);
  writeLine[10] = EHeater ? '1' : '0';
  OLED.writeLineStream(1, writeLine);
  
  OLED.clearLine(3);
  resetWriteLine();
  memcpy_P(writeLine, PSTR("HTR:"), 4);
  writeLine[10] = htrStatus ? '1' : '0';
  OLED.writeLineStream(3, writeLine);
}

// Format a 1/10th degree per bit message into 5 char
void formatTemp(char buffer[], int value, size_t len)
{
  int absVal = abs(value);

  buffer[0] = (value < 0) ? '-' : '+';
  buffer[1] = (absVal / 1000) % 10 + '0';
  buffer[2] = (absVal / 100)  % 10 + '0';
  buffer[3] = (absVal / 10)   % 10 + '0';
  buffer[4] = '\0';
}

void updateTemperature() {
    int newTemp = getTemp();
    filteredTemp += ((long)newTemp - filteredTemp) >> TEMP_FILTER_SHIFT;
    temperature = int(filteredTemp);
}

void resetWriteLine()
{
  memset(writeLine, 0x20, sizeof(writeLine));
  writeLine[sizeof(writeLine) -1] = '\0';
}
