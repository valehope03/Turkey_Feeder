#include <Arduino.h>
#include <EEPROM.h>
#include <DS3231.h>
#include <Wire.h>
#include <Keypad.h>
#include "BasicStepperDriver.h"
#include <string.h>
#include <math.h>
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

float rotations = 0.0;

Keypad keypad = Keypad( makeKeymap(keys), rowPins, colPins, ROWS, COLS );
RTClib rtcRead; //(A4, A5);
DS3231 rtcSet; 

//Use the TMP100 onboard sensor
TI_TMP100 tmp100;

// 2-wire basic config, microstepping is hardwired on the driver
BasicStepperDriver stepper(MOTOR_STEPS, dirPin, stepPin, sleepPin);

TextDisplay OLED;

// Program values
String feed1, feed2;
String sDate;
bool debug = false;
byte dButtonRegister = 0;
byte useRTCTemp = 0;
byte htrControlButton = 0;
byte loopCount = 0;
byte setDebug = 0;
bool dateFlag = false;
float temperature = 99.0;
bool htrStatus = false;
bool EHeater = false;
byte heaterSetpoint = 0;
int tempAvgRaw[32] = {0,0,0,0,0,0,0,0,
                      0,0,0,0,0,0,0,0,
                      0,0,0,0,0,0,0,0,
                      0,0,0,0,0,0,0,0,};
bool reprintDisplay = true; // Make sure it prints the first time

/*****************************************************************************/
// INITIALIZE HARDWARE
/*****************************************************************************/
 void setup() {
  Serial.begin(115200); 
  Serial.print(F("Start Display \n"));
  Wire.begin(); // Start I2C Interface
  OLED.init(0); 
  OLED.clearAll();
  OLED.inverted(false);
  OLED.flipDisplay(false);
  OLED.write(0, "Turkey Feeder V2  ");
  delay(1000);
  Serial.print(F("Setup RTC to report 24h time \n"));
  rtcSet.setClockMode(false);  // set to 24h
  Serial.println(F("Setup Motor pins..."));
  stepper.begin(RPM, MICROSTEPS);
  stepper.setEnableActiveState(LOW);
  Serial.println(F("Get default turns from EEPROM"));
  EEPROM.get(C_EepromRotationsAddr,rotations);
  Serial.print(F("EEPROM turns was: "));
  Serial.println(rotations, DEC);
  Serial.println(F("Get feed time from EEPROM"));  
  feed1 = readStringFromEEPROM(C_EepromFeed1Addr);
  feed2 = readStringFromEEPROM(C_EepromFeed2Addr);
  Serial.print(F("Feed1 was: "));
  Serial.println(feed1);
  Serial.print(F("Feed2 was: "));
  Serial.println(feed2);

  // Setup Heater IO
  pinMode(htrPin, OUTPUT);
  digitalWrite(htrPin, LOW);
  Serial.println("Heater pin 13 set to off");

  // Get Temp source from EEPROM
  EEPROM.get(C_EepromTempSrcAddr, useRTCTemp);
  Serial.print(F("Temperature source set is: "));
  Serial.println(useRTCTemp);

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
  String nownow;
  char key[20] = {0x20};
  char charLine[18] = "";
  char charTemp[2] = "";
  String sTime;
  byte j = 0;
  char button = '*';
  bool useMinus = false;

  const String C_Row2Text = "TEMP: " ;
  const String C_Row3Text = "FEED1: " ;
  const String C_Row4Text = "FEED2: " ;
  const String C_Row5TextRot = "ROT:      " ;
  const String C_Row2TextHtr = "HTR: " ;

  sTime = getTimeStr();
  if (!dateFlag || sTime.compareTo("00:00:01") == 0){
    sDate = getDateStr();
    dateFlag = true;
  }
  switch (useRTCTemp) {
    case 0:
      byte tempLen = sizeof(tempAvgRaw)/sizeof(int);
      tempAvgRaw[loopCount] = getTemp();       
      if (loopCount < tempLen - 1) { 
        loopCount++;
      }
      else if (loopCount == tempLen - 1) {
        loopCount = 0;
      }
      int tempAvg = 0;
      for (byte i=0; i<tempLen;i++) {
        tempAvg = tempAvg + tempAvgRaw[i];
      }
      temperature = tempAvg / tempLen;
      if (debug && setDebug == 0) {
        Serial.print(F("Src 0, temp is: "));
      }
      break;
    case 1:
      temperature = rtcSet.getTemperature();
      //temperature = tmp100.readTemperatureC();
      temperature = temperature * (9.0 / 5.0) + 32.0;
      useMinus = true;
      if (debug && setDebug == 0) {
        Serial.print(F("Src 1, temp is: "));
      }
      break;
    case 2:
      temperature = tmp100.readTemperatureF();
      if (debug && setDebug == 0) {
        Serial.print(F("Src 2, temp is: "));
      }
      break;
    default:
      byte tempLen2 = sizeof(tempAvgRaw)/sizeof(int);
      tempAvgRaw[loopCount] = getTemp();       
      if (loopCount < tempLen2 - 1) { 
        loopCount++;
      }
      else if (loopCount == tempLen2 - 1) {
        loopCount = 0;
      }
      int tempAvg2 = 0;
      for (byte i=0; i<tempLen2;i++) {
        tempAvg2 = tempAvg2 + tempAvgRaw[i];
      }
      temperature = tempAvg2 / tempLen2;
      if (debug && setDebug == 0) {
        Serial.print(F("Default, temp is: "));
      }
      break;
  }
  if (debug && setDebug == 0) {
    Serial.println(temperature);
  }
  /*if (debug && setDebug == 0) {
    Serial.println("Debug mode active.");
    Serial.println();
    setDebug++;
  }*/
  if (heaterSetpoint > 127) {
    heaterSetpoint = 0;
  }
  // Turn on the heater if we are 5 degrees under the setpoint
  if (EHeater == false) {
    if (temperature < heaterSetpoint - 5){
      digitalWrite(htrPin, HIGH);
      htrStatus = true;
    }
     // Disable the heater if we are 5 degrees over the setpoint
    if (temperature > heaterSetpoint + 5){
      digitalWrite(htrPin, LOW);
      htrStatus = false;
    }
  }
   sDate.remove(8,sDate.length()-8);
   nownow += sDate;
   nownow += " ";
   nownow += sTime;
   nownow += " ";
   OLED.write(0, nownow.c_str());
   nownow = C_Row2Text;
   if (temperature >= 0){
      nownow += "+";
   }
   else{
    //Do nothing unless useRTCTemp = 1
    if (useMinus == true) {
      nownow += "-";
    }
   }
   nownow += String(temperature, 0);
   nownow += "F ";
   nownow += C_Row2TextHtr;
   nownow += htrStatus ;
   nownow += " "; // Will be one char short of a full display
   OLED.write(1, nownow.c_str());
   if (reprintDisplay) {
    nownow = C_Row3Text;
    nownow += feed1;
    nownow += "   "; // Fill the display, 3 extra spaces
    OLED.write(2, nownow.c_str());
    nownow = C_Row4Text;
    nownow += feed2;
    nownow += "   "; // Fill the display, 3 extra spaces
    OLED.write(3, nownow.c_str());
    reprintDisplay = false;
   }
    
   button = keypad.getKey();
   /***************************************************************************/
   // Set feed times
   /***************************************************************************/
   if ((button == 'A') || (button == 'B')){
    reprintDisplay = true;
    char index;    
    if(button == 'A'){
      index = '1';
      Serial.println("1");
    }
    else {
      index = '2';
    }
    OLED.clearAll();
    const String front = "Enter FEED";
    const String back = ": HH:MM";
    byte val;
    if (debug) {
      Serial.print(button);
      Serial.println();
    }
    nownow = front;
    nownow += index;
    nownow += back;
    OLED.write(0, nownow.c_str());
    byte hrCheck = 0;
    char feed[20] = {0x20};
    for (byte j=1;j<6;j++) {
      nownow = " ";
      feed[j] = keypad.waitForKey();
      val = keyToInt(feed[j]);
      switch (j) {
        case 1: 
        if (val == 2) {
          hrCheck = 1;
          break;
        }
        else if (val > 2) {
          OLED.clearAll();
          OLED.write(0, "Invalid Time. Was: ");
          OLED.write(1, feed);
          delay(1000);
          OLED.clearAll();
          nownow = front;
          nownow += index;
          nownow += back;
          OLED.write(0, nownow.c_str());  
          for (byte mm=0;mm<=5;mm++) {
            feed[mm] = 0x20;
          }
          j=0;
          break;
        }
        else {
          break;
        }
        case 2:
        feed[j+1] = ':';
        j++;
        if (val > 3 && hrCheck == 1) {
          OLED.clearAll();
          OLED.write(0, "Invalid Time. Was: ");
          OLED.write(1, feed);
          delay(1000);
          OLED.clearAll();
          nownow = front;
          nownow += index;
          nownow += back;
          OLED.write(0, nownow.c_str());            
          for (byte mm=0;mm<=5;mm++) {
            feed[mm] = 0x20;
          }
          j=0;
          break;          
        }
        else {
          break;
        }
        case 4:
        if (val > 5) {
          OLED.clearAll();
          OLED.write(0, "Invalid Time. Was: ");
          OLED.write(1, feed);
          delay(1000);
          OLED.clearAll();
          nownow = front;
          nownow += index;
          nownow += back;
          OLED.write(0, nownow.c_str());            
          for (byte mm=0;mm<=5;mm++) {
            feed[mm] = 0x20;
          }
          hrCheck = 0;
          j=0;
          break;          
        }
        else {
          break;        
        }
        case 5:
        if (val > 9) {
          OLED.clearAll();
          OLED.write(0, "Invalid Time. Was: ");
          OLED.write(1, feed);
          delay(1000);
          OLED.clearAll();
          nownow = front;
          nownow += index;
          nownow += back;
          OLED.write(0, nownow.c_str());            
          for (byte mm=0;mm<=8;mm++) {
            feed[mm] = 0x20;
          }
          hrCheck = 0;
          j=0;
          break;          
        }
        else {
          break;        
        }
      }
      nownow = feed;
      nownow += "              ";
      OLED.write(1, nownow.c_str());
    }
    Serial.println(F("Time check passed"));
    if(index == '1'){
      feed[6] = ':';
      feed[7] = '0';
      feed[8] = '0';
      feed1 = feed;
      writeStringToEEPROM(C_EepromFeed1Addr, feed1);
    }
    else if (index == '2') {
      feed[6] = ':';
      feed[7] = '0';
      feed[8] = '0';
      feed2 = feed;
      writeStringToEEPROM(C_EepromFeed2Addr, feed2);
    }
    if (debug) {
      if (index == '1') {Serial.println(feed1);}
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
    while (exit == 0) {
      loop:
      OLED.clearAll();
      nownow = "Debug Mode: ";
      nownow += debug;
      nownow += "      ";
      OLED.write(0, nownow.c_str());      
      OLED.write(2, "Use Cheatsheet     ");
      ButtonArea:
      char debugButton = keypad.getKey();
      if (debugButton == 'D') {   
        if (debug == false) {
          Serial.println("Debug mode active");
          debug = true;
          goto loop;
        }
        else {
          debug = false;
          setDebug = 0;
          Serial.println("Debug mode no longer active.");
          Serial.println();
          goto loop;
        }
      }
      else if (debugButton == '1') {
        exit = 1;
      }
      else if (debugButton == '2') {
        switch (useRTCTemp) {
          case 0: 
          useRTCTemp = 1;
          nownow = "Temp SRC: RTC      ";
          EEPROM.write(C_EepromTempSrcAddr, useRTCTemp);
          OLED.clearLine(1);
          OLED.write(3, nownow.c_str());
          delay(1000);
          //OLED.clearLine(1);
          OLED.clearLine(3);
          goto ButtonArea;
          case 1: 
          useRTCTemp = 2;
          nownow = "Temp SRC: TMP100   ";
          EEPROM.write(C_EepromTempSrcAddr, useRTCTemp);
          OLED.clearLine(1);
          OLED.write(3, nownow.c_str());
          delay(1000);
          //OLED.clearLine(1);
          OLED.clearLine(3);
          goto ButtonArea;
          case 2:
          useRTCTemp = 0;
          nownow = "Temp SRC: TMP36    ";
          EEPROM.write(C_EepromTempSrcAddr, useRTCTemp);
          OLED.clearLine(1);
          OLED.write(3, nownow.c_str());
          delay(1000);
          //OLED.clearLine(1);
          OLED.clearLine(3);
          goto ButtonArea;
          default:
          useRTCTemp = 1;
          nownow = "Temp SRC: RTC      ";
          EEPROM.write(C_EepromTempSrcAddr, useRTCTemp);
          OLED.clearLine(1);
          OLED.write(3, nownow.c_str());
          delay(1000);
          //OLED.clearLine(1);
          OLED.clearLine(3);
          goto ButtonArea;
        }
      }
      else if (debugButton == '3') {
        switch (htrControlButton) {
          case 0: 
          EHeater = false; 
          eHeaterStatus();
          htrControlButton++;
          delay(1000);
          OLED.clearLine(1);
          OLED.clearLine(3);
          goto ButtonArea;
          case 1:
          EHeater = true;
          digitalWrite(htrPin, HIGH);
          htrStatus = true;
          eHeaterStatus();
          htrControlButton++;
          delay(1000);
          OLED.clearLine(1);
          OLED.clearLine(3);
          goto ButtonArea;          
          case 2:
          digitalWrite(htrPin, LOW);
          htrStatus = false;
          eHeaterStatus();
          htrControlButton = 0;
          delay(1000);
          OLED.clearLine(1);
          OLED.clearLine(3);
          goto ButtonArea;
        }
      }
      else if (debugButton == '4') {
        Serial.println();
        OLED.write(1, "Printed Space      ");
        delay(1000);
        OLED.clearLine(1);
        OLED.clearLine(3);
      }
      else if (debugButton == '5') {
        float rotCheck = 0.00;
        EEPROM.get(C_EepromRotationsAddr, rotCheck);
        nownow = "Rotations: ";
        nownow += String(rotCheck, DEC);
        OLED.write(1, nownow.c_str());
        delay(1000);
        OLED.clearLine(1);
        OLED.clearLine(3);
        goto ButtonArea;
      }
      else if (debugButton == '6') {
        const String dateError1 = "Error,0-9 only    ";
        const String dateError2 = "Try Again...      ";
        byte heaterSetPoint = 0;
        char htrSPChar[2] = {0x20};
        for (byte mm=0;mm<=2;mm++) {
          htrSPChar[mm] = 0x20;
        }
        byte val;
        bool isNegative = false;
        byte keyCnt = 2;
        for (byte i=0;i<keyCnt;i++) {
          OLED.write(1, "Enter HTR Setpoint.");
          OLED.write(3, htrSPChar);
          htrSPChar[i] = keypad.waitForKey();
          val = keyToInt(htrSPChar[i]);
          // Bad entry, tell the tail and let them try again
          if (val > C_NotNum){
            OLED.clearAll();
            OLED.write(0, dateError1.c_str());
            OLED.write(1, dateError2.c_str());
            j=0;
            for (byte mm=0; mm<=8; mm++){
              key[mm] = 0x20;
            }
            delay(1000);
          }
          else {
            switch (i) {
              case 0: heaterSetPoint = val * 10; break;
              case 1: heaterSetPoint = heaterSetPoint + val; break;
            }
          }
        }
        OLED.write(1, "Enter HTR Setpoint.");
        OLED.write(3, htrSPChar);
        delay(1000);
        OLED.clearLine(1);
        OLED.clearLine(3);
        EEPROM.put(C_EepromHTRSetAddr, heaterSetPoint);
        Serial.println("Saved htrSetPoint Value to EEPROM");
        goto ButtonArea;
      }
      else if (debugButton == '7') {
        byte setPoint = 0;
        EEPROM.get(C_EepromHTRSetAddr, setPoint);
        Serial.println(String(setPoint));
        nownow = "HTR Set Point: ";
        nownow += String(setPoint);
        nownow += " ";
        Serial.println(nownow);
        OLED.write(1, nownow.c_str());
        delay(1000);
        OLED.clearLine(1);
        OLED.clearLine(3);
        goto ButtonArea;
      }
      else {
        goto ButtonArea;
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
    OLED.write(0, "Running Motor...   ");
    stepper.enable();
    stepper.rotate(360 * rotations);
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
    const String dateError1 = "Error,0-9 only    ";
    const String dateError2 = "Try Again...      ";
    const String dateAsk = "Enter MM/DD/YY    ";
    byte val, year, month, day;
    byte monthCheck = 0, dayCheck = 0, hrCheck2 = 0;
    OLED.clearAll();
    for (j=1;j<9;j++){    
      OLED.write(0, dateAsk.c_str());
      key[j] = keypad.waitForKey();
      val = keyToInt(key[j]);
      // Bad entry, tell the tail and let them try again
      if (val > C_NotNum){
        OLED.clearAll();
        OLED.write(0, dateError1.c_str());
        OLED.write(1, dateError2.c_str());
        j=0;
        for (byte mm=0; mm<=8; mm++){
          key[mm] = 0x20;
        }
        delay(1000);
      }
      else{
        switch (j){
          case 1: 
            month = val * 10;
            if (val > 1) {
              OLED.clearAll();
              OLED.write(0, dateError1.c_str());
              OLED.write(1, dateError2.c_str());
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
          case 2: // and 3
            // Calculate the full month, put a colon on the LCD and double increment the count
            month = month + val; 
            key[3] = '/';            
            j++;
            if (val > 2 && monthCheck == 1) {
              OLED.clearAll();
              OLED.write(0, dateError1.c_str());
              OLED.write(1, dateError2.c_str());
              j=0;
              for (byte mm=0; mm<=8; mm++){
                key[mm] = 0x20;
              }
              delay(1000);
              break;
            }
            else if (val == 0 && monthCheck == 0) {
              OLED.clearAll();
              OLED.write(0, dateError1.c_str());
              OLED.write(1, dateError2.c_str());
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
          case 4: 
            day = val * 10;
            if (val > 3) {
              OLED.clearAll();
              OLED.write(0, dateError1.c_str());
              OLED.write(1, dateError2.c_str());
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
          case 5: // and 6
            // Calculate the full day, put a colon on the LCD and double increment the count
            day = day + val;  
            key[6] = '/';
            key[8] = 0x20;  
            j++;
            if (val > 1 && dayCheck == 1) {
              OLED.clearAll();
              OLED.write(0, dateError1.c_str());
              OLED.write(1, dateError2.c_str());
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
          case 7:  
            year = val * 10; break;
            key[8] = 0x20;
            break;
          case 8:  
            year = year + val; break;
            break;
          default: break;
        }  
        nownow = key;
        nownow += "               ";
        OLED.write(1, nownow.c_str()) ;
        Serial.print("Month: ");
        Serial.println(month);
        Serial.print("Day: "); 
        Serial.println(day);
        Serial.print("Year: "); 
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
    sDate = getDateStr();
    nownow = "Date is: ";
    nownow += sDate;
    nownow += " ";
    OLED.write(0, nownow.c_str());
    delay(3000);


    /************************** GET THE TIME NOW *****************************/
    for (byte mm=0; mm <= 8; mm++){
      key[mm] = 0x20;
    }
    OLED.clearAll();
    const String timeAskRef = "Enter HH:MM:SS    ";
    String timeAsk = timeAskRef;
    delay(500);
    for (j=1;j<9;j++){
      timeAsk = timeAskRef;
      OLED.write(0, timeAsk.c_str());
      Serial.println(timeAsk.c_str());
      key[j] = keypad.waitForKey();
      val = keyToInt(key[j]);
      // Bad entry, tell the tail and let them try again
      if (val > C_NotNum){;
        OLED.clearAll();
        OLED.write(0, dateError1.c_str());
        OLED.write(1, dateError2.c_str());
        delay(3000);
        j=0;
        for (byte mm=0; mm <= 8; mm++){
          key[mm] = 0x20;
        }
      }
      else{
        switch (j){
          case 1: 
            month = val * 10;
            key[8] = 0x20;
            if (val > 2) {
              OLED.clearAll();
              OLED.write(0, dateError1.c_str());
              OLED.write(1, dateError2.c_str());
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
          case 2: // and 3
            // Calculate the full month, put a colon on the LCD and double increment the count
            month = month + val; 
            key[3] = ':';
            j++;
            if (val > 3 && hrCheck2 == 1) {
              OLED.clearAll();
              OLED.write(0, dateError1.c_str());
              OLED.write(1, dateError2.c_str());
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
          case 4: 
            day = val * 10;
            if (val > 5) {
              OLED.clearAll();
              OLED.write(0, dateError1.c_str());
              OLED.write(1, dateError2.c_str());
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
          case 5: // and 6
            // Calculate the full month, put a colon on the LCD and double increment the count
            day = day + val;  
            key[6] = ':';
            j++;
            key[8] = 0x20;
            break;
          case 7:
            year = val * 10;
            if (val > 5) {
              OLED.clearAll();
              OLED.write(0, dateError1.c_str());
              OLED.write(1, dateError2.c_str());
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
          case 8:
            year = year + val;
            break;
          default: break;
        }
        nownow = key;
        nownow += "          ";
        OLED.write(1, nownow.c_str()) ;       
      }
    }
    rtcSet.setHour(month);
    rtcSet.setMinute(day);
    rtcSet.setSecond(year);
    delay(500);
    OLED.clearAll();
    nownow = "Time is: ";
    nownow += getTimeStr();
    nownow += " ";
    OLED.write(0, nownow.c_str());
    delay(3000);
    OLED.clearAll();
   }

   /**************************************************************************/
   // Program new rotations value
   /**************************************************************************/
   if(button == '*'){
    if (debug) {
      Serial.print(F("*"));
      Serial.println();
    }
    reprintDisplay = true;
    const String errorRow1 = "Error,0-9,* only   ";
    const String errorRow2 = "Try again...       ";
    const String rotConst = "Rotations: ";
    const byte C_ten = 10;
    byte val;
    String rotAsk;
    rotAsk.reserve(15);
    OLED.clearAll();
    for (j=1;j<5;j++){
      OLED.write(0, "Enter Rotations   ");
      OLED.write(1, "As XX*X, Eg 07*5  ");
      nownow = rotConst;
      nownow += key;
      nownow += "       ";
      OLED.write(2, nownow.c_str());
      key[j] = keypad.waitForKey();
      val = keyToInt(key[j]);
      // Bad entry, tell the tail and let them try again
      if ((val > C_NotNum) and (val != C_Asterisk)){
        OLED.clearAll();
        OLED.write(0, errorRow1.c_str());
        OLED.write(1, errorRow2.c_str());
        for (byte mm=0;mm<9;mm++) {
          key[mm] = 0x20;
        }
        j=0;
        delay(3000);
        OLED.clearAll();
      }
      else{
        switch (j) {
          case 1: rotations = val * C_ten; break;
          case 2: rotations = rotations + val; break;
          case 3: 
            // Check to see if we get a decimal, aka *
            if (val != C_Asterisk) {
              // Error, invalid character sent
              OLED.clearAll();
              OLED.write(0, "Not an Astrisk     ");
              OLED.write(1, errorRow2.c_str());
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
          case 4: rotations = rotations + (float)val/C_ten; break;
          default: break;
        }
        nownow = rotConst;
        nownow += key;
        nownow += "       ";
        OLED.write(2, nownow.c_str());  
      }
    }
    Serial.print(rotConst);
    Serial.println(rotations, DEC);
    EEPROM.put(C_EepromRotationsAddr, rotations);
    delay(500);
    EEPROM.get(C_EepromRotationsAddr, rotations);
    OLED.clearAll();
    rotAsk = rotConst;
    rotAsk += String(rotations, DEC);
    rotAsk += "  ";
    OLED.write(0, rotAsk.c_str());
    Serial.print(rotConst);
    Serial.println(rotations, DEC);
    delay(3000);
    OLED.clearAll();
   }

   /**************************************************************************/
   // If its the first feeding time
   /**************************************************************************/
   if (feed1.substring(1,9) == sTime)
   {  
    stepper.enable();
    stepper.rotate(360*rotations);
    stepper.disable();
    delay(1000);
   } 
   if (feed2.substring(1,9) == sTime)
   { 
    stepper.enable();
    stepper.rotate(360*rotations);
    stepper.disable();
    delay(1000);
   } 
   //Report button pressed
   if (button != '*' && button != NULL){
    Serial.print("Who the heck pushed ");
    Serial.println(button);
   }
   delay(200); // Maybe we don't need to look that often...
} 
 
char* getTimeStr()
{
  static char output[8] = "xxxxxxxx";
  DateTime t;
  const byte zeroOffset = 48; // ascii zero
  const byte tensFactor = 10;

  t=rtcRead.now();
  if (t.hour() < tensFactor) {
    output[0]=zeroOffset;
  }
  else{
    output[0]=char((t.hour() / tensFactor) + zeroOffset);
  }
  output[1]=char((t.hour() % tensFactor) + zeroOffset);
  output[2]=58;
  if (t.minute() < tensFactor) {
    output[3]=zeroOffset;
  }
  else {
    output[3]=char((t.minute() / tensFactor) + zeroOffset);
  }
  output[4]=char((t.minute() % tensFactor) + zeroOffset);
  output[5]=58;
  if (t.second() < tensFactor){
    output[6]=zeroOffset;
  }
  else {
    output[6]=char((t.second() / tensFactor) + zeroOffset);
  }
  output[7]=char((t.second() % tensFactor) + zeroOffset);
  output[8]=0;
  if (debug) {
    Serial.print(output);
    Serial.println();
  }
  return (char*)&output;
}

char* getDateStr()
{
  static char output[8] = "xxxxxxxx";
  byte val;
  bool boolFlag ;
  const byte divider = 0x2F; // ascii slash
  const byte zeroOffset = 48; // ascii zero
  const byte thousandFactor = 1000;
  const byte hundredFactor = 100;
  const byte tensFactor = 10;

  val = rtcSet.getMonth(boolFlag);
  if (val<tensFactor){
    output[0]=zeroOffset;
  }
  else {
    output[0]=char((val / tensFactor) + zeroOffset);
  }
  output[1]=char((val % tensFactor) + zeroOffset);
  output[2]=divider;
  val = rtcSet.getDate();
  if (val < tensFactor){
    output[3]=zeroOffset;
  }
  else {
    output[3]=char((val / tensFactor) + zeroOffset);
  }
  output[4]=char((val % tensFactor) + zeroOffset);
  output[5]=divider;
  val = rtcSet.getYear();
  Serial.println(val);
  if (val < tensFactor){
    output[6]=zeroOffset;
  }
  else {
    output[6]=char((val / tensFactor) + zeroOffset);
  }
  output[7]=char((val % tensFactor) + zeroOffset);
  if (debug) {
    Serial.print(output);
    Serial.println();
  }
  return (char*)&output;
}

byte keyToInt(char key)
{
  byte val ;
  switch (key) {
    case '0': val = 0; break;
    case '1': val = 1; break;
    case '2': val = 2; break;
    case '3': val = 3; break;
    case '4': val = 4; break;
    case '5': val = 5; break;
    case '6': val = 6; break;
    case '7': val = 7; break;
    case '8': val = 8; break;
    case '9': val = 9; break;
    case 'A': val = 10; break;
    case 'B': val = 11; break;
    case 'C': val = 12; break;
    case 'D': val = 13; break;
    case '*': val = 14; break;
    case '#': val = 15; break;
    default: val = 99 ; break;
  }
  return val;
}

void writeStringToEEPROM(int addrOffset, const String &strToWrite)
{
  byte len = strToWrite.length();
  EEPROM.write(addrOffset, len);
  for (int i = 0; i < len; i++)
  {
    EEPROM.write(addrOffset + 1 + i, strToWrite[i]);
  }
}

String readStringFromEEPROM(int addrOffset)
{
  int newStrLen = EEPROM.read(addrOffset);
  char data[newStrLen + 1];
  for (int i = 0; i < newStrLen; i++)
  {
    data[i] = EEPROM.read(addrOffset + 1 + i);
  }
  data[newStrLen] = '\0';
  return String(data);
}

signed int getTemp()
{
  float raw = analogRead(analogPin);
  float read = (analogRead(analogPin) * 0.49);
  int roundedRead = ceil(read);
  signed int CTemp = 0;
  if (roundedRead > 50) {
    //Add difference between read value and 50 onto CTemp
    CTemp = CTemp + (roundedRead - 50);
  }
  else if (roundedRead < 50) {
    //Subtract difference between 50 and read value from CTemp
    CTemp = CTemp - (50 - roundedRead);
  }
  else {
    //Do Nothing because temp is in fact 0C
  }
  return ((CTemp * 1.8) + 32);
}
void eHeaterStatus() 
{
  String nownow2 = "";
  nownow2 = "EHeater: ";
  nownow2 += EHeater;
  nownow2 += "         ";
  OLED.write(1, nownow2.c_str());
  nownow2 = "HTR: ";
  nownow2 += htrStatus;
  nownow2 += "             ";
  OLED.write(3, nownow2.c_str());
}