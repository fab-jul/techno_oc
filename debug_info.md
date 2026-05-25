# Ornament & Crime (O&C) Custom Firmware Debugging & Hardware Knowledge Base

This document captures the hardware-specific constraints, critical bugs, and low-level engineering lessons discovered while debugging and rewriting the custom firmware for the **After Later Audio Ornament & Crime (O&C)** module. It is intended to guide other developer agents or engineers working on this codebase.

---

## 1. Low-Level Hardware Architecture

The O&C is a Teensy-based Eurorack module with the following core specs:
* **Microcontroller**: Teensy 3.1/3.2 (Freescale MK20DX256, 32-bit ARM Cortex-M4).
* **OLED Display**: 128x64 pixels (SPI interface, compatible with SSD1306 and SH1106 drivers).
* **DAC**: TI DAC8565 (16-bit, 4-channel precision DAC).
* **Outputs**: 4x precision control voltage (CV) outputs, calibrated for -3V to +6V.
* **Inputs**: 4x CV inputs (-3.5V to +6.5V) and 4x digital gate/trigger inputs.

---

## 2. SPI Bus Sharing & Register Conflicts (OLED vs. DAC)

### The Conflict: SPIFIFO vs. Arduino SPI Library
* **The Shared Bus**: The DAC8565 and the SSD1306/SH1106 OLED display share the same hardware SPI0 peripheral.
* **The Drivers**: 
  * The DAC is written using `SPIFIFO` (Teensy's bare-metal SPI register wrapper) to achieve fast, non-blocking 16.67kHz writes. It uses hardware Chip Select (CS) on **Pin 10** (`PORT_PCR_MUX(2)`).
  * The OLED display is updated using the standard Arduino `SPI` library with a software CS on **Pin 8**.
* **The Bug**: The Arduino `SPI.beginTransaction()` and `SPI.endTransaction()` calls reconfigure the SPI0 peripheral control registers (`MCR`, `CTAR0`, `CTAR1`). These standard library calls **overwrite** `SPIFIFO`'s configurations, disabling hardware CS on Pin 10 and resetting the baud rate and clock modes. Consequently, any DAC write following an OLED transfer failed silently.
* **The Resolution**: To enable robust bus sharing, the DAC driver must **re-initialize and restore** the `SPIFIFO` register configurations right before every DAC write:
  ```cpp
  static void Write(int channel, uint16_t value) {
      Init(); // Restores MCR, CTARs, and sets pin 10 back to hardware CS MUX(2)
      
      uint8_t cmd = 0x10 | ((channel & 0x03) << 1);
      uint16_t inverted = 65535 - value;

      SPIFIFO.write(cmd, SPI_CONTINUE);
      SPIFIFO.write16(inverted);
      SPIFIFO.read();
      SPIFIFO.read();
  }
  ```
  Calling `Init()` is extremely fast (under 1 microsecond) and guarantees that standard Arduino SPI transactions for the screen do not interfere with the DAC.

### SPI Baud Rate
* Standard `SPIFIFO.h` does not define `SPICLOCK_30MHz` (which is a custom macro in Phazerville's modified utility headers).
* Instead, use the standard `SPI_CLOCK_24MHz` speed constant. When the CPU is overclocked to 120MHz (`F_BUS = 60MHz`), `SPI_CLOCK_24MHz` clocks the SPI bus at a fast, robust, and highly reliable **20MHz** (well within the DAC8565's 50MHz limit).

---

## 3. Trigger Inputs: NPN Transistor Inversion & Pull-ups

### Open-Collector NPN Driver Circuit
The digital gate/trigger input jacks (TR1-TR4) are buffered using NPN transistors. The emitter is tied to ground, and the collector is wired directly to the Teensy input pins.

This configuration introduces two critical behaviors:
1. **Pull-up Requirement**: Since the transistor collectors are open-collector, they float if left in a standard high-impedance `INPUT` state. They require internal pull-ups (`INPUT_PULLUP`) to hold the default state at `HIGH` when no cable is patched or no trigger voltage is active.
2. **Polarity Inversion**: 
   * When the external Eurorack trigger is **LOW (0V)**, the transistor is **OFF**, and the internal pull-up holds the Teensy pin **HIGH**.
   * When an external Eurorack trigger goes **HIGH (> 2.5V)**, the transistor turns **ON**, pulling the Teensy pin **LOW**.
   * Therefore, a rising trigger at the modular synth jack corresponds to a **falling edge** on the Teensy pin!

### The Edge Detection Fix
To detect trigger events correctly, initialize `last_trig_states[]` to `HIGH` (to prevent boot-up trigger spikes) and look for `LOW` states following a `HIGH`:
```cpp
// setup()
for (int i = 0; i < 4; ++i) {
    pinMode(PinMap::kTrigPins[i], INPUT_PULLUP);
}

// ISR
bool state = digitalReadFast(PinMap::kTrigPins[i]);
if (state == LOW && last_trig_states[i] == HIGH) {
    // Falling edge detected on pin = rising edge on Eurorack jack!
    g_is_patched[i] = true;
    PropagatePulse(i);
}
last_trig_states[i] = state;
```

---

## 4. Teensy 3.2 Platform & Compiler Configurations

### 120MHz Overclocking
The O&C board requires the CPU to be overclocked to **120MHz** to match Phazerville's hardware profile and ensure that internal bus timing (`F_BUS = 60MHz`) behaves as expected for standard `SPIFIFO` calculations.

Configure this in `platformio.ini`:
```ini
[env:teensy31]
platform = teensy
board = teensy31
board_build.f_cpu = 120000000
```

### Compiler Optimization
Use `-O3` compilation flags to optimize speed and minimize execution latency in the 16.67kHz timer interrupts.

---

## 5. Physical Output Jack-to-DAC Mapping

The physical Eurorack output jacks are wired to the four-channel DAC8565. On this specific unit, they are mapped sequentially:
* **Output 1 (top-left)** $\rightarrow$ **DAC Channel A** (Command Byte: `0x10`, index 0)
* **Output 2 (top-right)** $\rightarrow$ **DAC Channel B** (Command Byte: `0x12`, index 1)
* **Output 3 (bottom-left)** $\rightarrow$ **DAC Channel C** (Command Byte: `0x14`, index 2)
* **Output 4 (bottom-right)** $\rightarrow$ **DAC Channel D** (Command Byte: `0x16`, index 3)

Ensure a mapping lookup is utilized when writing voltages:
```cpp
static constexpr int kOutputToDacChannel[4] = {0, 1, 2, 3}; // Translates Out 1-4 to A, B, C, D
```

### Uncalibrated DAC Voltage Calculations
By analyzing the original O&C firmware repositories (Phazerville/Hemisphere), we can derive the precise uncalibrated DAC calculations for the inverting output summing amplifier stages:
1. **1V/Octave Scaling:** The O&C output stage is designed for a default 10V overall span across the 16-bit range. Thus, the scaling factor is:
   $$\text{Scale Factor} = \frac{65536\,\text{ticks}}{10\,\text{V}} = 6553.6\,\text{ticks per Volt}$$
2. **0V Baseline Offset:** The uncalibrated default array specifies Octave Index 3 (`19661` ticks) as the 0V reference. Bipolar shifting is achieved by adding `DAC_OFFSET` (`4890` ticks) at startup:
   $$\text{Baseline 0V Offset} = 19661 + 4890 = 24551\,\text{ticks}$$
3. **Trigger Outputs:** Because of these calculations, trigger/gate outputs will correctly toggle between:
   * **Active HIGH (+5.0V):** `24551 + (5.0f * 6553.6) = 57319` ticks.
   * **Idle LOW (0.0V):** `24551` ticks.
   * This reduces idle gate levels from $+1.53\,\text{V}$ (which previously registered as stuck HIGH) to a true $0.0\,\text{V}$ logic LOW.

---

## 6. Interrupt (ISR) Timing Constraints

* **`millis()` in ISRs**: Inside Teensy `IntervalTimer` ISRs, `millis()` does **not** increment. This is because the system clock (`SysTick`) interrupt runs at a lower priority than pin/timer interrupts on Teensy 3.x.
* **The Fix**: 
  * Avoid `millis()` for counting down gate pulse lengths or auto-unpatch timeouts in the ISR.
  * Use a tick-based counter inside the ISR instead. With the ISR firing every $60\,\mu\text{s}$, a countdown of 250 ticks yields a precise $15\,\text{ms}$ gate pulse:
    ```cpp
    if (g_gate_ticks_remaining[i] > 0) {
        g_gate_ticks_remaining[i]--;
        if (g_gate_ticks_remaining[i] == 0) {
            g_pending_dac[i] = 0.0f; // Stage gate-off
            g_dac_dirty[i] = true;
        }
    }
    ```
  * For auto-unpatching (marking a jack as disconnected if no external clocks occur for 2 seconds), use a tick interval constant of $33333$ ticks ($33333 \times 60\,\mu\text{s} \approx 2.0\,\text{s}$).

* **Floating Point in ISR**: Keep floating-point operations out of high-frequency ISR ticks. Instead of computing `15000000.0f / bpm` on every interrupt call to get intervals, pre-compute the value into `volatile uint32_t g_internal_interval_us` inside UI-triggered threads, allowing the ISR to simply read a pre-cached integer value.
