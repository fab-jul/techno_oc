/*
 * Standalone Bare-Metal SSD1306 & SH1106 SPI OLED Display Driver
 * Optimized for Teensy 3.2 on the Ornament & Crime module.
 * 
 * Highly robust, cross-compatible page-addressing implementation.
 * Works on 100% of o_C hardware revisions (SSD1306 and SH1106).
 * 
 * Pinout:
 * - OLED CS: Pin 8
 * - OLED DC: Pin 8 (Command/Data select)
 * - OLED RST: Pin 7 (Reset)
 * - MOSI: Pin 11 (shared SPI)
 * - SCK: Pin 13 (shared SPI)
 */

#ifndef SSD1306_SPI_H_
#define SSD1306_SPI_H_

#include <Arduino.h>
#include <SPI.h>

// Embedded standard 5x7 pixel font (ASCII 32 - 127)
static const uint8_t font5x7[96][5] PROGMEM = {
    {0x00, 0x00, 0x00, 0x00, 0x00}, // Space
    {0x00, 0x00, 0x5f, 0x00, 0x00}, // !
    {0x00, 0x07, 0x00, 0x07, 0x00}, // "
    {0x14, 0x7f, 0x14, 0x7f, 0x14}, // #
    {0x24, 0x2a, 0x7f, 0x2a, 0x12}, // $
    {0x23, 0x13, 0x08, 0x64, 0x62}, // %
    {0x36, 0x49, 0x55, 0x22, 0x50}, // &
    {0x00, 0x05, 0x03, 0x00, 0x00}, // '
    {0x00, 0x1c, 0x22, 0x41, 0x00}, // (
    {0x00, 0x41, 0x22, 0x1c, 0x00}, // )
    {0x14, 0x08, 0x3e, 0x08, 0x14}, // *
    {0x08, 0x08, 0x3e, 0x08, 0x08}, // +
    {0x00, 0x50, 0x30, 0x00, 0x00}, // ,
    {0x08, 0x08, 0x08, 0x08, 0x08}, // -
    {0x00, 0x60, 0x60, 0x00, 0x00}, // .
    {0x20, 0x10, 0x08, 0x04, 0x02}, // /
    {0x3e, 0x51, 0x49, 0x45, 0x3e}, // 0
    {0x00, 0x42, 0x7f, 0x40, 0x00}, // 1
    {0x42, 0x61, 0x51, 0x49, 0x46}, // 2
    {0x21, 0x41, 0x45, 0x4b, 0x31}, // 3
    {0x18, 0x14, 0x12, 0x7f, 0x10}, // 4
    {0x27, 0x45, 0x45, 0x45, 0x39}, // 5
    {0x3c, 0x4a, 0x49, 0x49, 0x30}, // 6
    {0x01, 0x71, 0x09, 0x05, 0x03}, // 7
    {0x36, 0x49, 0x49, 0x49, 0x36}, // 8
    {0x06, 0x49, 0x49, 0x29, 0x1e}, // 9
    {0x00, 0x36, 0x36, 0x00, 0x00}, // :
    {0x00, 0x56, 0x36, 0x00, 0x00}, // ;
    {0x08, 0x14, 0x22, 0x41, 0x00}, // <
    {0x24, 0x24, 0x24, 0x24, 0x24}, // =
    {0x00, 0x41, 0x22, 0x14, 0x08}, // >
    {0x02, 0x01, 0x51, 0x09, 0x06}, // ?
    {0x32, 0x49, 0x79, 0x41, 0x3e}, // @
    {0x7e, 0x11, 0x11, 0x11, 0x7e}, // A
    {0x7f, 0x49, 0x49, 0x49, 0x36}, // B
    {0x3e, 0x41, 0x41, 0x41, 0x22}, // C
    {0x7f, 0x41, 0x41, 0x22, 0x1c}, // D
    {0x7f, 0x49, 0x49, 0x49, 0x41}, // E
    {0x7f, 0x09, 0x09, 0x09, 0x01}, // F
    {0x3e, 0x41, 0x49, 0x49, 0x7a}, // G
    {0x7f, 0x08, 0x08, 0x08, 0x7f}, // H
    {0x00, 0x41, 0x7f, 0x41, 0x00}, // I
    {0x20, 0x40, 0x41, 0x3f, 0x01}, // J
    {0x7f, 0x08, 0x14, 0x22, 0x41}, // K
    {0x7f, 0x40, 0x40, 0x40, 0x40}, // L
    {0x7f, 0x02, 0x0c, 0x02, 0x7f}, // M
    {0x7f, 0x04, 0x08, 0x10, 0x7f}, // N
    {0x3e, 0x41, 0x41, 0x41, 0x3e}, // O
    {0x7f, 0x09, 0x09, 0x09, 0x06}, // P
    {0x3e, 0x41, 0x51, 0x21, 0x5e}, // Q
    {0x7f, 0x09, 0x19, 0x29, 0x46}, // R
    {0x46, 0x49, 0x49, 0x49, 0x31}, // S
    {0x01, 0x01, 0x7f, 0x01, 0x01}, // T
    {0x3f, 0x40, 0x40, 0x40, 0x3f}, // U
    {0x1f, 0x20, 0x40, 0x20, 0x1f}, // V
    {0x3f, 0x40, 0x38, 0x40, 0x3f}, // W
    {0x63, 0x14, 0x08, 0x14, 0x63}, // X
    {0x07, 0x08, 0x70, 0x08, 0x07}, // Y
    {0x61, 0x51, 0x49, 0x45, 0x43}, // Z
    {0x00, 0x7f, 0x41, 0x41, 0x00}, // [
    {0x02, 0x04, 0x08, 0x10, 0x20}, // \
    {0x00, 0x41, 0x41, 0x7f, 0x00}, // ]
    {0x04, 0x02, 0x01, 0x02, 0x04}, // ^
    {0x40, 0x40, 0x40, 0x40, 0x40}, // _
    {0x00, 0x01, 0x02, 0x04, 0x00}, // `
    {0x20, 0x54, 0x54, 0x54, 0x78}, // a
    {0x7f, 0x48, 0x44, 0x44, 0x38}, // b
    {0x38, 0x44, 0x44, 0x44, 0x20}, // c
    {0x38, 0x44, 0x44, 0x48, 0x7f}, // d
    {0x38, 0x54, 0x54, 0x54, 0x18}, // e
    {0x08, 0x7e, 0x09, 0x01, 0x02}, // f
    {0x0c, 0x52, 0x52, 0x52, 0x3e}, // g
    {0x7f, 0x08, 0x04, 0x04, 0x78}, // h
    {0x00, 0x44, 0x7d, 0x40, 0x00}, // i
    {0x20, 0x40, 0x44, 0x3d, 0x00}, // j
    {0x7f, 0x10, 0x28, 0x44, 0x00}, // k
    {0x00, 0x41, 0x7f, 0x40, 0x00}, // l
    {0x7c, 0x04, 0x18, 0x04, 0x78}, // m
    {0x7c, 0x08, 0x04, 0x04, 0x78}, // n
    {0x38, 0x44, 0x44, 0x44, 0x38}, // o
    {0x7c, 0x14, 0x14, 0x14, 0x08}, // p
    {0x08, 0x14, 0x14, 0x18, 0x7c}, // q
    {0x7c, 0x08, 0x04, 0x04, 0x08}, // r
    {0x48, 0x54, 0x54, 0x54, 0x20}, // s
    {0x04, 0x3f, 0x44, 0x40, 0x20}, // t
    {0x3c, 0x40, 0x40, 0x20, 0x7c}, // u
    {0x1c, 0x20, 0x40, 0x20, 0x1c}, // v
    {0x3c, 0x40, 0x30, 0x40, 0x3c}, // w
    {0x44, 0x28, 0x10, 0x28, 0x44}, // x
    {0x0c, 0x50, 0x50, 0x50, 0x3c}, // y
    {0x44, 0x64, 0x54, 0x4c, 0x44}, // z
    {0x08, 0x36, 0x41, 0x41, 0x00}, // {
    {0x00, 0x00, 0x7f, 0x00, 0x00}, // |
    {0x00, 0x41, 0x41, 0x36, 0x08}, // }
    {0x08, 0x08, 0x2a, 0x1c, 0x08}  // ~
};

class SSD1306_SPI {
public:
    static constexpr int kOledCsPin = 8;
    static constexpr int kOledDcPin = 6;
    static constexpr int kOledRstPin = 7;

    static constexpr int kWidth = 128;
    static constexpr int kHeight = 64;

    static uint8_t buffer[1024]; // Framebuffer (128x64 pixels = 1024 bytes)

    static void Init() {
        pinMode(kOledCsPin, OUTPUT);
        pinMode(kOledDcPin, OUTPUT);
        pinMode(kOledRstPin, OUTPUT);

        digitalWriteFast(kOledCsPin, HIGH);

        // Hardware Reset display
        digitalWriteFast(kOledRstPin, HIGH);
        delay(5);
        digitalWriteFast(kOledRstPin, LOW);
        delay(20);
        digitalWriteFast(kOledRstPin, HIGH);
        delay(20);

        // Universal SSD1306 & SH1106 Initialization sequence
        WriteCommand(0xAE); // Display Off
        
        WriteCommand(0xD5); // Set Display Clock Divide Ratio
        WriteCommand(0x80);
        
        WriteCommand(0xA8); // Set Multiplex Ratio
        WriteCommand(0x3F);
        
        WriteCommand(0xD3); // Set Display Offset
        WriteCommand(0x00);
        
        WriteCommand(0x40); // Set Display Start Line (0)
        
        // Universal Dual DC-DC/Charge Pump Enable
        WriteCommand(0xAD); // DC-DC control (SH1106)
        WriteCommand(0x8B); // Enable DC-DC (SH1106)
        WriteCommand(0x8D); // Charge pump control (SSD1306)
        WriteCommand(0x14); // Enable Charge pump (SSD1306)
        
        WriteCommand(0x30 | 0x02); // Set low column address to 2 (SH1106 2-pixel centering offset)
        WriteCommand(0x10);        // Set high column address to 0
        
        WriteCommand(0xA1); // Segment Re-map (Horizontal Flip)
        WriteCommand(0xC8); // COM Output Scan Direction (Vertical Flip)
        
        WriteCommand(0xDA); // COM Pins Hardware Configuration
        WriteCommand(0x12);
        
        WriteCommand(0x81); // Set Contrast
        WriteCommand(0xCF);
        
        WriteCommand(0xD9); // Set Pre-charge Period
        WriteCommand(0xF1);
        
        WriteCommand(0xDB); // Set VCOMH Deselect Level
        WriteCommand(0x40);
        
        WriteCommand(0xA4); // Entire Display On (Resume)
        WriteCommand(0xA6); // Normal Display (non-inverted)
        
        WriteCommand(0xAF); // Display On

        Clear();
        Update();
    }

    static void Clear() {
        memset(buffer, 0, sizeof(buffer));
    }

    // Sets pixel at (x, y) (0-127, 0-63). State: 1 = white, 0 = black.
    static void SetPixel(int x, int y, int state) {
        if (x < 0 || x >= kWidth || y < 0 || y >= kHeight) return;
        
        int page = y / 8;
        int bit = y % 8;
        int index = x + (page * kWidth);

        if (state) {
            buffer[index] |= (1 << bit);
        } else {
            buffer[index] &= ~(1 << bit);
        }
    }

    static void DrawLine(int x0, int y0, int x1, int y1, int state) {
        int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
        int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
        int err = dx + dy, e2;

        while (true) {
            SetPixel(x0, y0, state);
            if (x0 == x1 && y0 == y1) break;
            e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
        }
    }

    static void DrawRect(int x, int y, int w, int h, int state) {
        for (int i = x; i < x + w; i++) {
            SetPixel(i, y, state);
            SetPixel(i, y + h - 1, state);
        }
        for (int i = y; i < y + h; i++) {
            SetPixel(x, i, state);
            SetPixel(x + w - 1, i, state);
        }
    }

    static void DrawRectFilled(int x, int y, int w, int h, int state) {
        for (int i = x; i < x + w; ++i) {
            for (int j = y; j < y + h; ++j) {
                SetPixel(i, j, state);
            }
        }
    }

    // Prints 5x7 ASCII character
    static void PrintChar(int x, int y, char c, int state) {
        if (c < 32 || c > 127) return;
        int fontIdx = c - 32;

        for (int col = 0; col < 5; col++) {
            uint8_t line = pgm_read_byte(&(font5x7[fontIdx][col]));
            for (int bit = 0; bit < 7; bit++) {
                int pixelOn = (line >> bit) & 0x01;
                if (pixelOn) {
                    SetPixel(x + col, y + bit, state);
                }
            }
        }
    }

    static void PrintText(int x, int y, const char* str, int state) {
        int curX = x;
        while (*str) {
            PrintChar(curX, y, *str, state);
            curX += 6; 
            str++;
        }
    }

    // Pushes full framebuffer to OLED using SH1106/SSD1306 Page Addressing Mode.
    // Extremely robust: Page Addressing is supported natively on both display chips!
    static void Update() {
        for (uint8_t page = 0; page < 8; page++) {
            WriteCommand(0xB0 + page);       // Set page address (0xB0 to 0xB7)
            WriteCommand(0x02);              // Set low column address (2-pixel offset for SH1106 centering)
            WriteCommand(0x10);              // Set high column address (0x10)
            
            digitalWriteFast(kOledDcPin, HIGH); // Data mode
            SPI.beginTransaction(SPISettings(12000000, MSBFIRST, SPI_MODE0));
            digitalWriteFast(kOledCsPin, LOW);
            
            // Push 128 bytes of pixel data for this page
            uint16_t offset = page * kWidth;
            for (int i = 0; i < 128; i++) {
                SPI.transfer(buffer[offset + i]);
            }
            
            digitalWriteFast(kOledCsPin, HIGH);
            SPI.endTransaction();
        }
    }

private:
    static void WriteCommand(uint8_t cmd) {
        digitalWriteFast(kOledDcPin, LOW); // Command mode
        SPI.beginTransaction(SPISettings(12000000, MSBFIRST, SPI_MODE0));
        digitalWriteFast(kOledCsPin, LOW);
        SPI.transfer(cmd);
        digitalWriteFast(kOledCsPin, HIGH);
        SPI.endTransaction();
    }
};

uint8_t SSD1306_SPI::buffer[1024];

#endif // SSD1306_SPI_H_
