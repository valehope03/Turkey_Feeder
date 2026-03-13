#ifndef text1306_h
#define text1306_h

#include "Arduino.h"
#include "Wire.h"
#include <avr/pgmspace.h>

//#define FONT_6X6

#ifdef FONT_6X6
const byte C_ColLen = 6;
const byte C_MaxCharPerRow = 21;
const byte C_MaxLines = 7;
const byte C_LinesPerChar = 1;
#else
const byte C_ColLen = 7;
const byte C_MaxCharPerRow = 18;
const byte C_MaxLines = 7;
const byte C_LinesPerChar = 2;
#endif

const byte C_DisplayColWidth = 128;

class TextDisplay {
    public:
        TextDisplay();
        void init(int i2cSpeed);
        void inverted(bool invert);
        void write(int line, const char * buffer);
        void write(int line, const char * buffer, int pos);
        void write(int line, const __FlashStringHelper * buffer);
        void write(int line, const __FlashStringHelper * buffer, int pos);
        void writeChar(int line, char c, int pos);
        void writeLineStream(int line, const char* text);
        void writeLineStream(int line, const __FlashStringHelper* ifsh);
        void writeGfxStream(int line, const char* text, int startCol, int endCol, bool invert);
        void writeGfxStream(int line, const __FlashStringHelper* ifsh, int startCol, int endCol, bool invert);
        void clearLine(int line);
        void colClear(int line, int col);
        void clearAll();
        void flipDisplay(bool);
        unsigned char reverse(unsigned char);
    private:
        void _writeChar(int, int, char);
        void _writeCore(int line, const char * buffer, int pos, bool fromProgmem);
        void _streamLineCore(int line, const char* text, bool fromProgmem);
        void _streamGfxCore(int line, const char* text, int startCol, int endCol, bool fromProgmem, bool invert);
        bool _flipped;
};

#endif