/*

  text1306

  anthony shibitov

*/

#include "text1306.h"
#include "font.h"

TextDisplay::TextDisplay(){
}

void TextDisplay::init(int i2cSpeed){
    Wire.begin();
    if (i2cSpeed == 0){
      Wire.setClock(400000);
    }
    else {
      Wire.setClock(i2cSpeed);
    }
    Wire.beginTransmission(0x3C);
    Wire.write(0x00);
    Wire.write(0xAF); // Set Display ON
    Wire.write(0x20); // Set Horizontal Addressing
    Wire.write(0x02); // Horizontal Addressing type = PAGE
    Wire.write(0xA0); // Segment remap disabled
    _flipped = false;
    Wire.endTransmission();
}

void TextDisplay::inverted(bool invert){
    if(!invert){
        Wire.beginTransmission(0x3C);
        Wire.write(0x80);
        Wire.write(0xA6);
        Wire.endTransmission();
    } else {
        Wire.beginTransmission(0x3C);
        Wire.write(0x80);
        Wire.write(0xA7);
        Wire.endTransmission();
    }
}

// This will write a full line on the display
void TextDisplay::write(int line, const char * buffer){
  bool readFlag = true;
  if (C_LinesPerChar == 2){
    line = line << 1;
  }
  if(line < 0 || line > C_MaxLines){
    return;
  }

  char c;
  for(int i = 0; i < C_MaxCharPerRow; i++){
    // Read until we get the end of string null, then fill with spaces
    if (readFlag) {
      c = buffer[i];
      if (c == '\0') {
        c = ' ';
        readFlag = false;
      }
    }
    _writeChar(line, i, c);
  }
}

// PROGMEM friendly version
void TextDisplay::write(int line, const __FlashStringHelper * buffer){
  bool readFlag = true;
  if (C_LinesPerChar == 2){
    line = line << 1;
  }
  if(line < 0 || line > C_MaxLines){
    return;
  }

  PGM_P p = reinterpret_cast<PGM_P>(buffer);
  char c;
  for(int i = 0; i < C_MaxCharPerRow; i++){
    // Read until we get the end of string null, then fill with spaces
    if (readFlag) {
      c = pgm_read_byte(p + i);
      if (c == '\0') {
        c = ' ';
        readFlag = false;
      }
    }
    _writeChar(line, i, c);
  }
}

// This will write content starting from the specified position on the line.
// If too many characters are provided they will be ignored.
void TextDisplay::write(int line, const char * buffer, int pos){
  if (C_LinesPerChar == 2){
    line = line << 1;
  }
  if(line < 0 || line > C_MaxLines){
    return;
  }

  for(int i = 0; i < C_MaxCharPerRow - pos; i++){
    char c = buffer[i];
    if (c == '\0') {
      break;
    }
    _writeChar(line, pos + i, c);
  }
}

// PROGMEM friendly version
void TextDisplay::write(int line, const __FlashStringHelper * buffer, int pos){
  if (C_LinesPerChar == 2){
    line = line << 1;
  }
  if(line < 0 || line > C_MaxLines){
    return;
  }

  PGM_P p = reinterpret_cast<PGM_P>(buffer);

  for(int i = 0; i < C_MaxCharPerRow - pos; i++){
    char c = pgm_read_byte(p + i);
    if (c == '\0') {
      break;
    }
    _writeChar(line, pos + i, c);
  }
}

// Now handle single char writes
void TextDisplay::writeChar(int line, char c, int pos){
  if (C_LinesPerChar == 2){
    line = line << 1;
  }
  if(line < 0 || line > C_MaxLines){
    return;
  }
  _writeChar(line, pos, c);
}

void TextDisplay::clearLine(int line){
  byte lineOffset = line * C_LinesPerChar;
  byte lineIndex;
  for(int j=0;j<C_LinesPerChar;j++){
    Wire.beginTransmission(0x3C);
    Wire.write(0x00);
    Wire.write(0x00);
    Wire.write(0x10);
    if(_flipped){
      lineIndex = C_MaxLines - (lineOffset + j);
    }
    else {
      lineIndex = lineOffset + j;
    }
    byte page = lineIndex + 0xB0;;
    Wire.write(page);
    Wire.endTransmission();

    /* There's sometimes dead space on the righthand side. From corruption that
      is outside of the regular writing bounds, hence 5 loops for 128px wide */
    for(int outer = 0; outer < 8; outer++){
      Wire.beginTransmission(0x3C);
      Wire.write(0x40);
      /* Needs to be done in 16 byte bursts. I2C max buffer size is typically 32bytes for Wire.h */
      for(int col = 0; col < 16; col++){
        Wire.write(0x00);
      }
      Wire.endTransmission();
    }
  }
}

void TextDisplay::clearAll(){
  for(int currentPage = 0; currentPage < 8 / C_LinesPerChar ; currentPage++){ // was < 8
    clearLine(currentPage);
  }
}

void TextDisplay::_writeChar(int line, int col, char buffer){
    char fontBuffer[C_ColLen];
    byte charIndex;
    const byte C_font7x16Offset = 41;
    int lineIndex = line;
    int colIndex = col;

    for(int j=0;j<C_LinesPerChar;j++){
      if (C_LinesPerChar == 2){
        // Spaces are in memory addr 0
        if (buffer == ' ' ){
          charIndex = 0;
        }
        // If you are under the first defined char, send a space
        else if (buffer > 0 && buffer < (C_font7x16Offset - 1)){
          charIndex = 0;
        }
        // If you are over the last defined char, send a space
        else if (buffer > 122){
          charIndex = 0;
        }
        // Otherwise, offset the ASCII index to the memory array
        else{
          charIndex = buffer - C_font7x16Offset;
        }
      }
      else{
        // Make sure extended ASCII wasn't sent
        if (buffer > 127){
          charIndex = ' ';
        }
        else{
          charIndex = buffer;
        }
      }
      
      for(int i = 0; i < C_ColLen; i++){
          if (C_LinesPerChar == 2){
            fontBuffer[i] = pgm_read_byte( &font_7x16[charIndex][i + (j * (C_ColLen - 1))]);
          }
          else{
            fontBuffer[i] = pgm_read_byte( &font[charIndex][i]);
          }
          if(_flipped){
            fontBuffer[i] = reverse(fontBuffer[i]);
          } else {
            fontBuffer[i] = fontBuffer[i];
          }
      }

      col = colIndex * C_ColLen;
      /* Add one pixel to account for misalignment. */
      col++;
      char columnLowerNibble = col & 0x0F;
      char columnHigherNibble = ((col & 0xF0) >> 4) + 0x10;
      if(_flipped){
        lineIndex = C_MaxLines - (line + j);
      }
      else {
        lineIndex = line + j;
      }
      int page = lineIndex + 0xB0;

      Wire.beginTransmission(0x3C);
      Wire.write(0x00);
      Wire.write(columnLowerNibble);
      Wire.write(columnHigherNibble);
      Wire.write(page);
      Wire.endTransmission();

      Wire.beginTransmission(0x3C);
      Wire.write(0x40);
      if (C_LinesPerChar == 2 ){
        Wire.write(0x00);
      }
      for(int i = 0; i < C_ColLen; i++){
          Wire.write(fontBuffer[i]);
      }
      Wire.endTransmission();
    }
}

void TextDisplay::colClear(int line, int col){
    int lineIndex = line;

    for(int j=0;j<C_LinesPerChar;j++){
      char columnLowerNibble = col & 0x0F;
      char columnHigherNibble = ((col & 0xF0) >> 4) + 0x10;
      if(_flipped){
        lineIndex = C_MaxLines - (line + j);
      }
      else {
        lineIndex = line + j;
      }
      int page = lineIndex + 0xB0;

      Wire.beginTransmission(0x3C);
      Wire.write(0x00);
      Wire.write(columnLowerNibble);
      Wire.write(columnHigherNibble);
      Wire.write(page);
      Wire.write(0x40);
      Wire.write(0x00);
      Wire.endTransmission();
    }
}

void TextDisplay::flipDisplay(bool flip){
  if(flip == false){
    Wire.beginTransmission(0x3C);
    Wire.write(0x00);
    Wire.write(0xA0);
    Wire.endTransmission();  
    _flipped = false;
  }
  else {
    Wire.beginTransmission(0x3C);
    Wire.write(0x00);
    Wire.write(0xA1);
    Wire.endTransmission();
    _flipped = true;
  }
}

/* Credit: https://stackoverflow.com/a/2602885 */
unsigned char TextDisplay::reverse(unsigned char b) {
   b = (b & 0xF0) >> 4 | (b & 0x0F) << 4;
   b = (b & 0xCC) >> 2 | (b & 0x33) << 2;
   b = (b & 0xAA) >> 1 | (b & 0x55) << 1;
   return b;
}