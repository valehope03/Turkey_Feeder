#ifndef text1306_h
#define text1306_h

#include "Arduino.h"
#include "Wire.h"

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
        void write(int line, char * buffer);
        void writePos(int line, char * buffer, int pos);
        //void writeCol(int line, int col, char* buffer);
        void clearLine(int line);
        void colClear(int line, int col);
        void clearAll();
        void flipDisplay(bool);
        unsigned char reverse(unsigned char);
    private:
        void _writeChar(int, int, char);
        bool _flipped;
};

#endif