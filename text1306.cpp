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

/*******************************************************************************
| write
|
| Supports writing a string from either RAM or PROGMEM to a specific line and 
| position on the display. Each char is written using the _writeChar function, 
| which handles the actual I2C with a high overhead penalty.
*******************************************************************************/
void TextDisplay::write(int line, const char* text)
{
    _writeCore(line, text, 0, false);
}

void TextDisplay::write(int line, const __FlashStringHelper* ifsh)
{
    _writeCore(line, (const char*)ifsh, 0, true);
}

void TextDisplay::write(int line, const char* text, int pos)
{
    _writeCore(line, text, pos, false);
}

void TextDisplay::write(int line, const __FlashStringHelper* ifsh, int pos)
{
    _writeCore(line, (const char*)ifsh, pos, true);
}

void TextDisplay::_writeCore(int line, const char * text, int pos, bool fromProgmem)
{
  if (C_LinesPerChar == 2){
    line = line << 1;
  }
  if(line < 0 || line > C_MaxLines){
    return;
  }

  char ch ;

  for(int i = 0; i < C_MaxCharPerRow - pos; i++){
    ch = fromProgmem ? pgm_read_byte(&text[i]) : text[i];
    if (ch == '\0') {
      break;
    }
    _writeChar(line, pos + i, ch);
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
      if (outer == 7) {
        Wire.write(0x00);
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

/*******************************************************************************
| _writeChar
*******************************************************************************/
void TextDisplay::_writeChar(int line, int col, char buffer){
    char fontBuffer[C_ColLen];
    byte charIndex;
    const byte C_font7x16Offset = 41;
    int lineIndex = line;
    int colIndex = col;

    for(int j=0;j<C_LinesPerChar;j++){
      #ifdef FONT_6X6
        // Make sure extended ASCII wasn't sent
        if (buffer > 127){
          charIndex = ' ';
        }
        else{
          charIndex = buffer;
        }
      #else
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
      #endif
      
      for(int i = 0; i < C_ColLen; i++){
          #ifdef FONT_6X6
            fontBuffer[i] = pgm_read_byte( &font[charIndex][i]);
          #else
            fontBuffer[i] = pgm_read_byte( &font_7x16[charIndex][i + (j * (C_ColLen - 1))]);
          #endif
          if(_flipped){
            fontBuffer[i] = reverse(fontBuffer[i]);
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
      Wire.write(0x00);               // Command Mode
      Wire.write(columnLowerNibble);
      Wire.write(columnHigherNibble);
      Wire.write(page);
      Wire.write(0x40);               // Data Mode
      // Save memory by writing a blank column first rather than storing into PROM
      if (C_LinesPerChar == 2 ){
        Wire.write(0x00);
      }
      for(int i = 0; i < C_ColLen; i++){
          Wire.write(fontBuffer[i]);
      }
      Wire.endTransmission();
    }
}

// From ChatGPT conversation
/*******************************************************************************
| writeLineStream
*******************************************************************************/
void TextDisplay::writeLineStream(int line, const char* text)
{
    _streamLineCore(line, text, false);
}

void TextDisplay::writeLineStream(int line, const __FlashStringHelper* ifsh)
{
    _streamLineCore(line, (const char*)ifsh, true);
}

void TextDisplay::_streamLineCore(int line, const char* text, bool fromProgmem)
{
    if (C_LinesPerChar == 2)
        line <<= 1;

    if (line < 0 || line > C_MaxLines)
        return;

    const uint8_t addr = 0x3C;

    for (int pageOffset = 0; pageOffset < C_LinesPerChar; pageOffset++)
    {
        int page = _flipped ? (C_MaxLines - (line + pageOffset)) : (line + pageOffset);

        // ---- Set page + column once ----
        Wire.beginTransmission(addr);
        Wire.write(0x00);
        Wire.write(0x00);
        Wire.write(0x10);
        Wire.write(0xB0 + page);
        Wire.endTransmission();

        int bytesSent = 0;
        bool readFlag = true;
        char ch;

        Wire.beginTransmission(addr);
        Wire.write(0x40);  // Data mode
        Wire.write(0x00);  // Offset one column

        for (int c = 0; c < C_MaxCharPerRow; c++)
        {
            if (readFlag) {
              ch = fromProgmem ? pgm_read_byte(&text[c]) : text[c];
              if (ch == '\0'){
                ch = ' ';
                readFlag = false; 
              }
            }

            // Adjust the char index for invalid values assuming 7x16 font
            uint8_t charIndex;
            #ifdef FONT_6X6
              // Make sure extended ASCII wasn't sent
              charIndex = (ch > 127) ? ' ' : ch ;
            #else
              // Handle undefined characters in the FONT map
              charIndex = (ch == ' ' || ch < 41 || ch > 122) ? 0 : ch - 41;
            #endif

            for (int i = 0; i < C_ColLen; i++)
            {
                uint8_t pixel;
                #ifdef FONT_6X6
                  pixel = pgm_read_byte(&font[charIndex][i]);
                #else
                  if (i == 0) {
                    // Save memory by writing a blank column first rather than storing into PROM
                    pixel = 0x00;
                  }
                  else {
                    pixel = pgm_read_byte(&font_7x16[charIndex][i - 1 + pageOffset * (C_ColLen - 1)]);
                  }
                #endif

                if (_flipped)
                  pixel = reverse(pixel);

                Wire.write(pixel);
                bytesSent++;

                // Flush before hitting 32-byte Wire buffer
                if (bytesSent >= 30)
                {
                    Wire.endTransmission();
                    Wire.beginTransmission(addr);
                    Wire.write(0x40);
                    bytesSent = 0;
                }
            }
        }
        // Clear the end of the row
        if ((C_MaxCharPerRow * C_ColLen) < C_DisplayColWidth) {
          for (int i = 0; i <= C_DisplayColWidth - (C_MaxCharPerRow * C_ColLen); i++) 
          {
            Wire.write(0x00);
          }
        }
        Wire.endTransmission();
    }
}

/*******************************************************************************
| writeLineGfxStream
*******************************************************************************/
void TextDisplay::writeGfxStream(int line, const char* gfxArray, int startCol, int endCol, bool invert)
{
    _streamGfxCore(line, gfxArray, startCol, endCol, false, invert);
}

void TextDisplay::writeGfxStream(int line, const __FlashStringHelper* ifsh, int startCol, int endCol, bool invert)
{
    _streamGfxCore(line, (const char*)ifsh, startCol, endCol, true, invert);
}

void TextDisplay::_streamGfxCore(int line, const char* gfxArray, int startCol, int endCol, bool fromProgmem, bool invert)
{
    if (line < 0 || line > C_MaxLines)
        return;

    const uint8_t addr = 0x3C;

    int page = _flipped ? (C_MaxLines - line) : (line);

    // ---- Set page + column once ----
    Wire.beginTransmission(addr);
    Wire.write(0x00);
    Wire.write(startCol & 0x0F);
    Wire.write(((startCol & 0xF0) >> 4) + 0x10);
    Wire.write(0xB0 + page);
    Wire.endTransmission();

    int bytesSent = 0;
    char ch;

    Wire.beginTransmission(addr);
    Wire.write(0x40);  // Data mode
    Wire.write(0x00);  // Offset one column

    for (int c = 0; c <= (endCol - startCol); c++)
    {
        ch = fromProgmem ? pgm_read_byte(&gfxArray[c]) : gfxArray[c];

        if (invert)
            ch = ~ch;

        if (_flipped)
          ch = reverse(ch);

        Wire.write(ch);
        bytesSent++;

        // Flush before hitting 32-byte Wire buffer
        if (bytesSent >= 30)
        {
            Wire.endTransmission();
            Wire.beginTransmission(addr);
            Wire.write(0x40);
            bytesSent = 0;
        }
    }
    Wire.endTransmission();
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
