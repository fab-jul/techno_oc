/*
 * Standalone Bare-Metal DAC8565 16-bit Quad DAC SPI Driver
 * Optimized for Teensy 3.2 on the Ornament & Crime module.
 *
 * Uses SPIFIFO (Teensy bare-metal SPI FIFO) — the same driver
 * mechanism used by Phazerville/O&C stock firmware. The Arduino
 * SPI library configures the SPI peripheral differently and does
 * NOT work reliably with this hardware.
 *
 * DAC8565 24-bit command word structure:
 *   DB23 = 0    (always 0)
 *   DB22 = 0    (always 0)
 *   DB21 = 0, DB20 = 1   (single-channel update)
 *   DB19 = 0    (always 0)
 *   DB18:DB17 = DAC channel select (00=A, 01=B, 10=C, 11=D)
 *   DB16 = 0    (power down mode off)
 *   DB15:DB0 = 16-bit data
 *
 * O&C hardware uses an inverting output buffer, so data must be
 * written as (65535 - value) to produce the correct output voltage.
 *
 * Jack-to-DAC-channel mapping (standard O&C):
 *   Output 1 (top left)    = DAC Channel B  (cmd byte 0x12)
 *   Output 2 (top right)   = DAC Channel A  (cmd byte 0x10)
 *   Output 3 (bottom left) = DAC Channel D  (cmd byte 0x16)
 *   Output 4 (bottom right)= DAC Channel C  (cmd byte 0x14)
 *
 * Pinout:
 * - DAC CS: Pin 10 (hardware SPI CS via SPIFIFO)
 * - DAC RST: Pin 9
 * - MOSI: Pin 11
 * - SCK: Pin 13
 */

#ifndef DAC8565_SPI_H_
#define DAC8565_SPI_H_

#include <Arduino.h>
#include <SPIFIFO.h>

// Bare-metal SPI initialization (same as Phazerville SPI_init).
// Configures SPI0 clock gate, MOSI (pin 11) and SCK (pin 13) with
// high drive strength, bypassing the Arduino SPI library entirely.
inline void SPI_init() {
    SIM_SCGC6 |= SIM_SCGC6_SPI0;
    CORE_PIN11_CONFIG = PORT_PCR_DSE | PORT_PCR_MUX(2); // MOSI, high drive
    CORE_PIN13_CONFIG = PORT_PCR_DSE | PORT_PCR_MUX(2); // SCK, high drive
}

// SPI clock speed matching Phazerville: 24MHz (which runs at 20MHz at 120MHz CPU)
// SPIFIFO.h defines SPI_CLOCK_24MHz etc. based on F_BUS.
#if F_BUS >= 48000000
#define DAC_SPI_SPEED SPI_CLOCK_24MHz
#else
#define DAC_SPI_SPEED SPI_CLOCK_12MHz
#endif

class AD5764_SPI {
public:
    static constexpr int kDacCsPin = 10;
    static constexpr int kDacRstPin = 9;

    static void Init() {
        pinMode(kDacRstPin, OUTPUT);
        digitalWriteFast(kDacRstPin, HIGH); // DAC8565: RST is active-low, pull high

        // Initialize bare-metal SPI with hardware CS on pin 10.
        // This configures SPI0 registers (MCR, CTAR0 for 8-bit, CTAR1 for 16-bit),
        // and sets pin 10 to hardware SPI PCS0 (PORT_PCR_MUX(2)).
        // Also configures MOSI (pin 11) and SCK (pin 13) pins.
        SPI_init();
        SPIFIFO.begin(kDacCsPin, DAC_SPI_SPEED, SPI_MODE0);
    }

    // Writes 16-bit value (0-65535) to a specific channel (0 to 3).
    // The O&C hardware inverts the output, so we send (65535 - value).
    //
    // Protocol: 8-bit command byte (SPI_CONTINUE keeps CS low),
    //           followed by 16-bit data (releases CS).
    //           Then read twice to drain the SPI RX FIFO.
    static void Write(int channel, uint16_t value) {
        // Restore SPIFIFO settings before writing, in case the Arduino SPI library modified registers.
        // This makes SPIFIFO completely compatible and robust when sharing the SPI bus with the OLED display!
        Init();

        // DAC8565 command byte:
        //   Bits [7:5] = 000 (fixed)
        //   Bit  [4]   = 1   (single-channel update)
        //   Bit  [3]   = 0   (fixed)
        //   Bits [2:1]  = channel (00=A, 01=B, 10=C, 11=D)
        //   Bit  [0]   = 0   (normal operation, not power-down)
        uint8_t cmd = 0x10 | ((channel & 0x03) << 1);

        // Invert data for O&C inverting output stage
        uint16_t inverted = 65535 - value;

        SPIFIFO.write(cmd, SPI_CONTINUE);  // 8-bit command, CS stays low
        SPIFIFO.write16(inverted);         // 16-bit data, CS releases
        SPIFIFO.read();                    // Drain RX FIFO (8-bit transfer)
        SPIFIFO.read();                    // Drain RX FIFO (16-bit transfer)
    }
};

#endif // DAC8565_SPI_H_
