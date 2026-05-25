# TechnoSynth - Standalone C++ Firmware for Ornament & Crime (Teensy 3.2)

TechnoSynth is a bare-metal, high-performance standalone C++ firmware for the **Ornament & Crime (o_C) Eurorack module** (Teensy 3.2/3.1). It replaces the standard menus with a streamlined, low-latency performance environment featuring a graphic step sequencer, dual trigger modes, physical CV sequencers, and an elegant clock normalization engine.

---

## 🧭 Overall Navigation & UI Structure

The interface is structured around a **3-Level Navigation Hierarchy** across **4 Independent Display Panes** (Pane 1 & 2 = Trigger sequencers, Pane 3 & 4 = CV/Melody sequencers).

### 🎛️ Physical Controls Mapping
1. **Encoder 1 (Left Encoder)**:
   * **Rotate**: Navigates focus between the 4 screen panes.
     * *Directional Alignment*: Turning the knob clockwise moves focus **right/down** (Pane 1 [Top-Left] $\rightarrow$ Pane 2 [Top-Right] $\rightarrow$ Pane 3 [Bottom-Left] $\rightarrow$ Pane 4 [Bottom-Right]).
   * **Push Click**: Cycles sequentially through the **3 Screen Edit Levels**:
     $$\text{Level 1: Views} \rightarrow \text{Level 2: Clock Divisions} \rightarrow \text{Level 3: Sequence Lengths}$$
2. **Encoder 2 (Right Encoder)**:
   * **Rotate**: Adjusts the parameter value of the focused pane in the current edit level.
   * **Push Click**: Commits values (Divisions, Lengths) or triggers performative functions (Melody sampling).
3. **Mute Buttons**:
   * **Button 1 (Up)**: Toggles mute state for Trigger Channel 1 (T1) in real-time.
   * **Button 2 (Down)**: Toggles mute state for Trigger Channel 2 (T2) in real-time.

---

## 🖥️ Screen Layouts & Menu Levels

### 🎚️ LEVEL 1: VIEWS (Perform & Monitor)
This is the default view designed for live performance monitoring.
* **Header Bar (`y < 11`)**: 
  * Separated from the step grids by a sharp horizontal pixel line.
  * Shows the track name on the left (e.g., `TR1`, `TR2`, `CV3`, `CV4`).
  * If Active: Shows the active pattern (e.g., `P1`) and resolved clock rate: `142` (default internal BPM clock) or `EXT` (when physically patched).
  * If Muted: Renders a high-contrast inverted solid white badge showing `MUT` in black text in the top-right corner.
* **Lower Area (`y >= 12`)**:
  * **Trigger Lanes (Panes 1 & 2)**: Displays your graphical grid cells. Active steps are solid white rectangles; inactive steps are empty boxes (6/8 steps) or single pixels (16 steps). A 1-pixel frame outlines the active playhead cursor.
    * *Adjustments*: Turning **Encoder 2** cycles through different hardcoded trigger patterns in real-time.
  * **CV Sequencers (Panes 3 & 4)**: Renders vertical bar graphs representing CV pitch output. A solid outer frame highlights the active playhead bar.
    * *Adjustments*: Turning **Encoder 2** adjusts the DAC output attenuation scaling ($0\text{V}$ to $5\text{V}$). Pushing **Encoder 2** instantly regenerates/shuffles the quantized melody scale.

---

### 🕒 LEVEL 2: CLOCK DIVISIONS (Menu Level 2)
Focuses on clock timing and trigger speed dividers.
* Shows the title `DIV X` and the active divisor (e.g., `/1` to `/16`).
* **Encoder 2 Rotate**: Changes the edit buffer divisor value.
* **Encoder 2 Push**: Commits the clock divisor to the channel.
* **Clock Source Badge (Top-Right)**: Renders a white badge showing the exact clock source driving the pane:
  * `i`: Running on T1's default internal 142 BPM clock.
  * `pX`: Locked to the physical input `X` (or normaled from it). 
  * *Example Layout*: If T1 and T3 are patched, you will see `p1  p1  p3  p3` in the division cells (T2 inherits T1; T4 inherits T3).

---

### 📏 LEVEL 3: SEQUENCE LENGTHS (Menu Level 3)
Focuses on pattern repetition boundaries.
* Shows the title `LEN X` and active sequence length.
* **Encoder 2 Rotate**:
  * *Trigger Panes*: Adjusts sequence length to cyclic boundaries (`6`, `8`, or `16` steps).
  * *CV Panes*: Adjusts sequence length sequentially (`3` to `16` steps).
* **Encoder 2 Push**: Commits the sequence length, resets the step playhead to `0`, and automatically re-samples a new CV melody to match the new size.

---

## 🚀 Key Features & Upgrades

### 1. Left-to-Right Clock Normalization Cascade
We modeled a true physical clock normaling signal chain:
* **Physical Cable Sensing**:
  * The high-speed 16.6kHz Timer Interrupt (`hardware_trigger_isr`) actively tracks rising edges on the 4 digital input pins.
  * If rising edges are detected on pin `i`, `g_is_patched[i]` is instantly set to `true`.
  * If no pulses are received on pin `i` for 2.0 seconds, it is automatically unpatched (`g_is_patched[i] = false`), functioning exactly like unplugging a patch cable.
* **Cascade Signal Propagation**:
  * We implemented recursive signal propagation `PropagatePulse(i)`.
  * When a clock triggers on `i`, it fires its step and flows down to propagate the pulse to the right to any normalled (unpatched) channels, breaking the chain at the first physically patched input.
* **Default 142 BPM Master Clock**:
  * If T1 is unpatched, a microsecond-accurate internal clock running at 142 BPM (16th notes) automatically drives T1. The signal propagates perfectly from left to right, meaning T2, T3, and T4 all lock to the stable 142 BPM internal clock by default.

---

## 🛠️ Critical Bug Fixes

### A. Fixed Trigger Lock & Screen Flicker Storm
* **The Bug**: On boot or transition, `g_last_internal_tick_us` would fall behind real-time. Once the digital inputs auto-unpatched, the microsecond scheduler would run a massive catch-up loop to process thousands of elapsed ticks in a single frame. This triggered the sequencers and SPI updates at 16.6kHz, locking the trigger outputs constantly at HIGH (5V) and starving the CPU, causing the screen to flicker violently.
* **The Fix**: We keep `g_last_internal_tick_us` continuously synchronized with `micros()` while T1 is physically patched. When T1 reverts to unpatched, the internal clock begins ticking starting from the exact current timestamp, completely eliminating catch-up overflow storms.

### B. SPI Font Renderer Text Inversion
* **The Bug**: The font renderer `SSD1306_SPI::PrintChar` was hardcoded to overwrite background pixels to `0` (black). Printing black text on a solid white badge would overwrite the entire bounding box back to black.
* **The Fix**: We modified `PrintChar` to only call `SetPixel` when `pixelOn` is true. This preserves background pixels perfectly, enabling clean, high-contrast inverted badge printing.

---

## 💾 Firmware Compilation

The firmware is built using **PlatformIO** targeting the Teensy 3.1/3.2 environment.

### Compile
To compile the standalone `.hex` and `.elf` files:
```bash
pio run
```

### Advanced Memory Footprint
* **RAM**: 9.5% used (6,248 bytes out of 65,536 bytes)
* **Flash**: 21.1% used (55,412 bytes out of 262,144 bytes)
