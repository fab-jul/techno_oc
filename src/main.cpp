/*
 * Standalone Bare-Metal C++ Firmware for Ornament & Crime (Teensy 3.2)
 * Developed from Scratch - TechnoSynth
 * 
 * Sets up custom SSD1306 SPI OLED Display, AD5764 Quad DAC SPI interface,
 * reads analogue inputs (CV1-CV4), polls rotary encoders and UI buttons,
 * and processes digital inputs via a high-speed 16.6kHz Timer Interrupt.
 */

#include <Arduino.h>
#include <SPI.h>
#include "AD5764_SPI.h"
#include "SSD1306_SPI.h"

// -------------------------------------------------------------
// HARDWARE PIN MAPPING CONSTANTS (Teensy 3.2 O&C)
// -------------------------------------------------------------
namespace PinMap {
    // 4 Digital Trigger Inputs
    static constexpr int kTrigPins[4] = {0, 1, 2, 3}; // TR1, TR2, TR3, TR4

    // 4 CV Analog Inputs
    // Teensy 3.2 dedicated analog-only pins (A10, A11, A12, A13)
    static constexpr int kCvPins[4] = {A13, A12, A11, A10}; // CV1, CV2, CV3, CV4

    // UI Buttons
    static constexpr int kButtonUp = 5;   // btn1 (Mute TR1)
    static constexpr int kButtonDown = 4; // btn2 (Mute TR2)

    // Encoder 1 (Select Pane / Cycle Levels)
    static constexpr int kEnc1A = 22;
    static constexpr int kEnc1B = 21;
    static constexpr int kEnc1Sw = 23;

    // Encoder 2 (Edit Values / Confirm)
    static constexpr int kEnc2A = 16;
    static constexpr int kEnc2B = 15;
    static constexpr int kEnc2Sw = 14;
}

// -------------------------------------------------------------
// FIRMWARE CONSTANTS & DATA
// -------------------------------------------------------------
namespace TechnoData {
    // Trigger patterns definitions
    const bool trig_patterns_6[3][6] = {
        {true, false, false, true, false, false},       // syncopated
        {true, false, true, false, true, false},       // triplets
        {true, false, false, false, true, false}        // spaced
    };

    const bool trig_patterns_8[4][8] = {
        {true, false, true, false, false, false, false, false}, // spec 1
        {true, false, false, true, false, false, true, false}, // spec 2
        {true, false, true, false, true, false, true, false}, // straight 8ths
        {false, false, true, false, false, false, true, false} // offbeats
    };

    const bool trig_patterns_16[5][16] = {
        {true, false, false, false, true, false, false, false, true, false, false, false, true, false, false, false}, // 4/4
        {false, false, false, false, true, false, false, false, false, false, false, false, true, false, false, false}, // snares
        {true, false, false, true, false, false, true, false, false, true, false, true, false, false, true, false}, // rolling
        {true, false, true, false, true, false, true, false, true, false, true, false, true, false, true, false}, // 16ths
        {true, false, false, false, false, false, true, false, false, false, true, false, false, false, true, false}  // groove
    };

    // E minor scale semitones
    const int e_minor_semitones[] = {0, 2, 3, 5, 7, 8, 10, 12, 14, 15, 17, 19, 20, 22, 24};
    const int num_e_minor_notes = 15;

    // E minor triads for Length = 3
    const int e_minor_triads[6][3] = {
        {0, 3, 7},   // Em (E, G, B)
        {3, 7, 10},  // G (G, B, D)
        {5, 8, 12},  // Am (A, C, E)
        {7, 10, 14}, // Bm (B, D, F#)
        {8, 12, 15}, // C (C, E, G)
        {10, 14, 17} // D (D, F#, A)
    };
}

// -------------------------------------------------------------
// DEBOUNCED TACTILE BUTTONS & QUADRATURE ENCODERS
// -------------------------------------------------------------
struct DebounceButton {
    int pin;
    bool last_state;
    uint32_t last_debounce_time;

    void Init(int p) {
        pin = p;
        pinMode(pin, INPUT_PULLUP);
        last_state = HIGH;
        last_debounce_time = 0;
    }

    bool WasPressed() {
        bool state = digitalRead(pin);
        if (state != last_state && (millis() - last_debounce_time > 40)) {
            last_state = state;
            last_debounce_time = millis();
            return (state == LOW); // Pressed (active low)
        }
        return false;
    }
};

struct QuadEncoder {
    int pinA;
    int pinB;
    int last_state;
    int accum;
    DebounceButton sw;

    void Init(int pA, int pB, int pSw) {
        pinA = pA;
        pinB = pB;
        pinMode(pinA, INPUT_PULLUP);
        pinMode(pinB, INPUT_PULLUP);
        sw.Init(pSw);
        accum = 0;
        last_state = (digitalRead(pinA) ? 2 : 0) | (digitalRead(pinB) ? 1 : 0);
    }

    // Returns rotation: 1 = clockwise, -1 = counter-clockwise, 0 = no rotation
    int PollRotation() {
        static constexpr int8_t table[16] = {
            0, -1, 1, 0,
            1, 0, 0, -1,
            -1, 0, 0, 1,
            0, 1, -1, 0
        };
        int now = (digitalRead(pinA) ? 2 : 0) | (digitalRead(pinB) ? 1 : 0);
        int movement = table[(last_state << 2) | now];
        last_state = now;
        accum += movement;
        
        if (accum >= 4) {
            accum = 0;
            return 1;
        }
        if (accum <= -4) {
            accum = 0;
            return -1;
        }
        return 0;
    }
};

// -------------------------------------------------------------
// STANDALONE FIRMWARE STATE & SEQUENCERS
// -------------------------------------------------------------
struct ChannelState {
    bool is_trig;        // Pane 1 & 2 = Trig, Pane 3 & 4 = CV/Seq
    int pattern_idx;     // active trigger pattern index
    int length;          // sequence length (6, 8, 16 for trig; 3-16 for seq)
    int division;        // clock division (1 to 16)
    float attenuation;   // attenuation level (0.0f to 5.0f volts)
    bool mute;           // mute active (trig 1 & 2 only)
    
    int step;            // current step index in loop
    int clock_counter;   // ticks divider accumulator
    float pattern[16];   // sampled continuous pitches (voltages 0.0f to 5.0f)
};

enum Level {
    LEVEL_1_VIEWS = 1,
    LEVEL_2_DIVISIONS = 2,
    LEVEL_3_LENGTHS = 3
};

// Global firmware structures
Level g_level = LEVEL_1_VIEWS;
int g_active_pane = 0; // 0 to 3
ChannelState g_channels[4];

// Global clock normalization state variables
volatile bool g_is_patched[4] = {false, false, false, false};
volatile uint32_t g_last_pulse_time[4] = {0, 0, 0, 0};
volatile float g_internal_bpm = 142.0f; // Default 142 BPM clock on T1
volatile uint32_t g_last_internal_tick_us = 0;

// Pre-computed internal clock interval (microseconds per 16th note)
// Updated whenever BPM changes, so the ISR never does float math.
volatile uint32_t g_internal_interval_us = 105634; // 15000000 / 142

// ISR-safe DAC staging: ISR writes here, main loop flushes to hardware.
volatile float g_pending_dac[4] = {0.0f, 0.0f, 0.0f, 0.0f};
volatile bool  g_dac_dirty[4]   = {false, false, false, false};

// Tick-based gate pulse countdown for trigger channels (ch 0 & 1).
// Each ISR tick = 60µs. 250 ticks ≈ 15ms gate width.
static constexpr uint16_t GATE_TICKS = 250;
volatile uint16_t g_gate_ticks_remaining[2] = {0, 0};

// Edit buffers for non-committed encoder rotations (Levels 2 & 3)
int g_edit_division[4] = {1, 1, 1, 1};
int g_edit_length[4] = {8, 8, 8, 8};

// Hardware controls instances
DebounceButton btn_mute1;
DebounceButton btn_mute2;
QuadEncoder enc1;
QuadEncoder enc2;

// Teensy Hardware interrupt timer for trigger ISR
IntervalTimer trig_timer;

// -------------------------------------------------------------
// SAMPLING MELODIES ALGORITHMS
// -------------------------------------------------------------
void SampleMelody(int ch_idx, int len) {
    ChannelState &ch = g_channels[ch_idx];
    
    if (len == 3) {
        // Triads quantized to E minor (1V/oct)
        int triad_idx = random(0, 6);
        int root = TechnoData::e_minor_triads[triad_idx][0];
        int third = TechnoData::e_minor_triads[triad_idx][1];
        int fifth = TechnoData::e_minor_triads[triad_idx][2];
        
        int notes[3] = {root, third, fifth};
        // Shuffle notes
        for (int i = 0; i < 3; i++) {
            int r = random(i, 3);
            int temp = notes[i];
            notes[i] = notes[r];
            notes[r] = temp;
        }
        
        float octave = static_cast<float>(random(0, 2)); // 0V or 1V
        for (int i = 0; i < 3; ++i) {
            ch.pattern[i] = octave + (static_cast<float>(notes[i]) / 12.0f);
        }
    } 
    else if (len == 5) {
        // 1 high note, 4 low notes (unquantized randoms)
        int high_idx = random(0, 5);
        for (int i = 0; i < 5; ++i) {
            if (i == high_idx) {
                ch.pattern[i] = 3.0f + (static_cast<float>(random(0, 1000)) / 1000.0f) * 2.0f; // 3.0V - 5.0V
            } else {
                ch.pattern[i] = (static_cast<float>(random(0, 1000)) / 1000.0f) * 1.5f;        // 0.0V - 1.5V
            }
        }
    } 
    else if (len == 8) {
        // 3/8 high, 5/8 low (random continuous)
        for (int i = 0; i < 8; ++i) {
            ch.pattern[i] = (static_cast<float>(random(0, 1000)) / 1000.0f) * 1.5f;
        }
        int high_count = 0;
        while (high_count < 3) {
            int r_idx = random(0, 8);
            if (ch.pattern[r_idx] <= 1.5f) {
                ch.pattern[r_idx] = 3.0f + (static_cast<float>(random(0, 1000)) / 1000.0f) * 2.0f;
                high_count++;
            }
        }
    } 
    else {
        // Standard E minor natural/pentatonic melody scale
        float octave = static_cast<float>(random(0, 2));
        for (int i = 0; i < len; ++i) {
            int note_idx = random(0, TechnoData::num_e_minor_notes);
            int semitone = TechnoData::e_minor_semitones[note_idx];
            ch.pattern[i] = octave + (static_cast<float>(semitone) / 12.0f);
        }
    }
}

// Writes voltage directly to high-precision Eurorack DAC output scale (-3V to +6V)
// Sequential output jack mapping for this specific unit (Out 1-4 mapped to DAC A, B, C, D)
static constexpr int kOutputToDacChannel[4] = {0, 1, 2, 3};

void WriteDacVoltage(int ch, float voltage) {
    // Uncalibrated O&C DAC math aligned with Phazerville/Hemisphere:
    // - 0V baseline offset = 24551 ticks (Octave Index 3 [19661] + DAC_OFFSET [4890])
    // - Scaling factor = 6553.6 ticks per Volt
    int32_t dac_ticks = 24551 + static_cast<int32_t>(voltage * 6553.6f);
    if (dac_ticks < 0) dac_ticks = 0;
    if (dac_ticks > 65535) dac_ticks = 65535;
    
    AD5764_SPI::Write(kOutputToDacChannel[ch], dac_ticks);
}

// -------------------------------------------------------------
// LOW-LATENCY INTERRUPT SERVICE ROUTINE (ISR) - 16.6kHz Timer
// -------------------------------------------------------------
// Visual trigger activity flags (for display glow effects)
volatile bool g_trig_pulse_active[4] = {false, false, false, false};

void TriggerChannel(int ch_idx) {
    ChannelState &ch = g_channels[ch_idx];
    
    if (ch.is_trig) {
        ch.step = (ch.step + 1) % ch.length;
        
        bool is_trigger = false;
        if (ch.length == 6) {
            is_trigger = TechnoData::trig_patterns_6[ch.pattern_idx][ch.step];
        } else if (ch.length == 16) {
            is_trigger = TechnoData::trig_patterns_16[ch.pattern_idx][ch.step];
        } else { // default 8
            is_trigger = TechnoData::trig_patterns_8[ch.pattern_idx][ch.step];
        }
        
        if (is_trigger && !ch.mute) {
            // Stage +5V trigger pulse into DAC buffer (flushed by main loop)
            g_pending_dac[ch_idx] = 5.0f;
            g_dac_dirty[ch_idx] = true;
            g_gate_ticks_remaining[ch_idx] = GATE_TICKS;
            g_trig_pulse_active[ch_idx] = true;
        } else {
            g_pending_dac[ch_idx] = 0.0f;
            g_dac_dirty[ch_idx] = true;
            g_trig_pulse_active[ch_idx] = false;
        }
    } 
    else {
        ch.step = (ch.step + 1) % ch.length;
        float output_volt = ch.pattern[ch.step] * (ch.attenuation / 5.0f);
        // Stage CV voltage into DAC buffer (flushed by main loop)
        g_pending_dac[ch_idx] = output_volt;
        g_dac_dirty[ch_idx] = true;
    }
}

int getClockSource(int i) {
    if (g_is_patched[i]) {
        return i + 1; // Patched in TR1-TR4 (1 to 4)
    }
    if (i == 0) {
        return 0; // T1 unpatched -> Internal clock (0)
    }
    return getClockSource(i - 1); // Inherit normalization from left
}

void FireClockPulse(int ch_idx) {
    ChannelState &ch = g_channels[ch_idx];
    ch.clock_counter++;
    if (ch.clock_counter >= ch.division) {
        ch.clock_counter = 0;
        TriggerChannel(ch_idx);
    }
}

void PropagatePulse(int ch_idx) {
    FireClockPulse(ch_idx);
    for (int next = ch_idx + 1; next < 4; ++next) {
        if (!g_is_patched[next]) {
            FireClockPulse(next);
        } else {
            break; // Break normalization chain at first patched channel
        }
    }
}

// ISR Timer Interrupt: checked every 60us
// IMPORTANT: This ISR must NEVER touch SPI. All DAC writes are staged
// into g_pending_dac[] and flushed by the main loop.
void hardware_trigger_isr() {
    uint32_t now_us = micros();
    
    // 0. Tick-based gate pulse countdown for trigger channels
    //    Each tick = 60µs. When countdown reaches 0, stage a 0V write.
    for (int i = 0; i < 2; ++i) {
        if (g_gate_ticks_remaining[i] > 0) {
            g_gate_ticks_remaining[i]--;
            if (g_gate_ticks_remaining[i] == 0) {
                g_pending_dac[i] = 0.0f;
                g_dac_dirty[i] = true;
                g_trig_pulse_active[i] = false;
            }
        }
    }
    
    // 1. Read 4 digital clock inputs and look for falling edge transitions (external rising triggers)
    //    Due to NPN transistor inversion, a rising edge at the Eurorack jack results in a falling edge on the pin.
    static bool last_trig_states[4] = {HIGH, HIGH, HIGH, HIGH};
    // Use a tick counter for auto-unpatch timing (millis() unreliable in ISR)
    static uint32_t isr_tick_count = 0;
    isr_tick_count++;
    // 2000ms / 60µs = ~33333 ticks per auto-unpatch window
    static constexpr uint32_t UNPATCH_TICKS = 33333;
    
    for (int i = 0; i < 4; ++i) {
        bool state = digitalReadFast(PinMap::kTrigPins[i]);
        if (state == LOW && last_trig_states[i] == HIGH) {
            // Falling edge on pin = rising edge at Eurorack jack!
            g_is_patched[i] = true;
            g_last_pulse_time[i] = isr_tick_count;
            
            // Trigger this channel and propagate to any normalled channels
            PropagatePulse(i);
        }
        last_trig_states[i] = state;
        
        // Auto-unpatch: if no physical pulses for ~2.0s, treat as unpatched
        if (g_is_patched[i] && (isr_tick_count - g_last_pulse_time[i] > UNPATCH_TICKS)) {
            g_is_patched[i] = false;
        }
    }
    
    // 2. Generate master internal ticks (16th notes) if T1 is not physically patched
    if (g_is_patched[0]) {
        g_last_internal_tick_us = now_us;
    } else {
        // Use pre-computed interval (no float math in ISR)
        uint32_t interval = g_internal_interval_us;
        if (now_us - g_last_internal_tick_us >= interval) {
            g_last_internal_tick_us += interval;
            
            // Trigger T1 and propagate through normaled channels
            PropagatePulse(0);
        }
    }
}

// -------------------------------------------------------------
// HARDWARE INITIALISATION & BOOT
// -------------------------------------------------------------
void setup() {
    // Setup random seed from analog noise pad
    randomSeed(analogRead(A14));

    // Setup digital trigger pins
    for (int i = 0; i < 4; ++i) {
        pinMode(PinMap::kTrigPins[i], INPUT_PULLUP); // Enable internal pull-up since NPN collector is open-collector
    }

    // Initialize display and DAC communication
    AD5764_SPI::Init();
    SSD1306_SPI::Init();

    // Setup global state channels
    for (int i = 0; i < 4; ++i) {
        g_channels[i].is_trig = (i < 2);
        g_channels[i].pattern_idx = (i == 1) ? 1 : 0;
        g_channels[i].length = 8;
        g_channels[i].division = 1;
        g_channels[i].attenuation = 5.0f;
        g_channels[i].mute = false;
        g_channels[i].step = 0;
        g_channels[i].clock_counter = 0;

        g_edit_division[i] = 1;
        g_edit_length[i] = 8;

        if (!g_channels[i].is_trig) {
            SampleMelody(i, g_channels[i].length);
        }
    }

    // Initialize UI Hardware
    btn_mute1.Init(PinMap::kButtonUp);
    btn_mute2.Init(PinMap::kButtonDown);
    enc1.Init(PinMap::kEnc1A, PinMap::kEnc1B, PinMap::kEnc1Sw);
    enc2.Init(PinMap::kEnc2A, PinMap::kEnc2B, PinMap::kEnc2Sw);

    // Initialize clock tick accumulator
    g_last_internal_tick_us = micros();

    // Startup high-speed digital trigger ISR hardware timer (16.6kHz)
    trig_timer.begin(hardware_trigger_isr, 60);
}

// -------------------------------------------------------------
// MAIN USER INTERFACE LOOP & DISPLAY RENDER (30Hz)
// -------------------------------------------------------------
uint32_t last_ui_render = 0;

void loop() {
    // 1. Flush staged DAC writes from ISR to hardware (SPI-safe context)
    //    Disable interrupts to prevent ISR from modifying buffers mid-flush
    //    and to prevent SPI bus contention.
    noInterrupts();
    for (int i = 0; i < 4; ++i) {
        if (g_dac_dirty[i]) {
            float v = g_pending_dac[i];
            g_dac_dirty[i] = false;
            interrupts();
            WriteDacVoltage(i, v);
            noInterrupts();
        }
    }
    interrupts();

    // 2. Poll Tact Buttons
    if (btn_mute1.WasPressed()) {
        g_channels[0].mute = !g_channels[0].mute;
    }
    if (btn_mute2.WasPressed()) {
        g_channels[1].mute = !g_channels[1].mute;
    }

    // 3. Poll Encoder 1 (Select Pane / Click cycles Levels)
    int enc1_rot = enc1.PollRotation();
    if (enc1_rot != 0) {
        // Reverse Encoder 1 rotation direction (subtract instead of add)
        g_active_pane = (g_active_pane - enc1_rot + 4) % 4;
        
        // Sync edits buffer values
        g_edit_division[g_active_pane] = g_channels[g_active_pane].division;
        g_edit_length[g_active_pane] = g_channels[g_active_pane].length;
    }
    if (enc1.sw.WasPressed()) {
        int next_lvl = static_cast<int>(g_level) + 1;
        if (next_lvl > 3) next_lvl = 1;
        g_level = static_cast<Level>(next_lvl);
        
        // Sync edit buffers
        g_edit_division[g_active_pane] = g_channels[g_active_pane].division;
        g_edit_length[g_active_pane] = g_channels[g_active_pane].length;
    }

    // 4. Poll Encoder 2 (Value adjustments / Click commits)
    int enc2_rot = enc2.PollRotation();
    ChannelState &ch = g_channels[g_active_pane];
    
    if (enc2_rot != 0) {
        if (g_level == LEVEL_1_VIEWS) {
            if (ch.is_trig) {
                // Instantly cycle hardcoded trigger patterns
                int max_pats = (ch.length == 6) ? 3 : (ch.length == 16) ? 5 : 4;
                ch.pattern_idx = (ch.pattern_idx + enc2_rot + max_pats) % max_pats;
            } else {
                // Instantly adjust sequencer attenuation (0V to 5V)
                ch.attenuation += enc2_rot * 0.1f;
                if (ch.attenuation < 0.0f) ch.attenuation = 0.0f;
                if (ch.attenuation > 5.0f) ch.attenuation = 5.0f;
            }
        } 
        else if (g_level == LEVEL_2_DIVISIONS) {
            // Select clock division in editBuffer
            g_edit_division[g_active_pane] = g_edit_division[g_active_pane] + enc2_rot;
            if (g_edit_division[g_active_pane] < 1) g_edit_division[g_active_pane] = 1;
            if (g_edit_division[g_active_pane] > 16) g_edit_division[g_active_pane] = 16;
        } 
        else if (g_level == LEVEL_3_LENGTHS) {
            // Select length in editBuffer
            if (ch.is_trig) {
                // 6, 8, or 16
                int lengths[] = {6, 8, 16};
                int cur_idx = 1;
                for (int l = 0; l < 3; ++l) {
                    if (lengths[l] == g_edit_length[g_active_pane]) cur_idx = l;
                }
                int next_idx = (cur_idx + enc2_rot + 3) % 3;
                g_edit_length[g_active_pane] = lengths[next_idx];
            } else {
                // 3 to 16
                g_edit_length[g_active_pane] += enc2_rot;
                if (g_edit_length[g_active_pane] < 3) g_edit_length[g_active_pane] = 3;
                if (g_edit_length[g_active_pane] > 16) g_edit_length[g_active_pane] = 16;
            }
        }
    }

    if (enc2.sw.WasPressed()) {
        if (g_level == LEVEL_1_VIEWS) {
            if (!ch.is_trig) {
                // Regenerate melody instantly!
                SampleMelody(g_active_pane, ch.length);
            }
        } 
        else if (g_level == LEVEL_2_DIVISIONS) {
            // Commit clock division from editBuffer
            ch.division = g_edit_division[g_active_pane];
            ch.clock_counter = 0;
        } 
        else if (g_level == LEVEL_3_LENGTHS) {
            // Commit sequence length
            ch.length = g_edit_length[g_active_pane];
            ch.step = 0;
            if (!ch.is_trig) {
                // Re-sample custom melody matching new length size
                SampleMelody(g_active_pane, ch.length);
            } else {
                ch.pattern_idx = 0;
            }
        }
    }

    // 5. Draw screen at ~30Hz Refresh rate
    if (millis() - last_ui_render > 33) {
        last_ui_render = millis();
        
        // Flush any remaining DAC writes before we take the SPI bus for OLED
        noInterrupts();
        for (int i = 0; i < 4; ++i) {
            if (g_dac_dirty[i]) {
                float v = g_pending_dac[i];
                g_dac_dirty[i] = false;
                interrupts();
                WriteDacVoltage(i, v);
                noInterrupts();
            }
        }
        interrupts();
        
        SSD1306_SPI::Clear();
        
        // Draw dividing grid lines
        SSD1306_SPI::DrawLine(64, 0, 64, 64, 1);
        SSD1306_SPI::DrawLine(0, 32, 128, 32, 1);

        for (int i = 0; i < 4; ++i) {
            ChannelState &c = g_channels[i];
            bool focused = (g_active_pane == i);
            int x = (i % 2) * 64;
            int y = (i / 2) * 32;

            // Highlight focused pane bounds
            if (focused) {
                SSD1306_SPI::DrawRect(x, y, 64, 32, 1);
                SSD1306_SPI::SetPixel(x + 2, y + 2, 1);
            }

            if (g_level == LEVEL_1_VIEWS) {
                // LEVEL 1
                if (c.is_trig) {
                    // 1. Draw a neat horizontal line to separate the header
                    SSD1306_SPI::DrawLine(x, y + 11, x + 63, y + 11, 1);

                    // 2. Print TRx label
                    char label[8];
                    sprintf(label, "TR%d", i + 1);
                    SSD1306_SPI::PrintText(x + 4, y + 2, label, 1);

                    // 3. Print Mute Status or Pattern & Clock Info
                    if (c.mute) {
                        // High-contrast inverted solid MUTE badge
                        SSD1306_SPI::DrawRectFilled(x + 40, y + 1, 21, 9, 1);
                        SSD1306_SPI::PrintText(x + 42, y + 2, "MUT", 0);
                    } else {
                        // Print active pattern index
                        char pat[16];
                        sprintf(pat, "P%d", c.pattern_idx + 1);
                        SSD1306_SPI::PrintText(x + 24, y + 2, pat, 1);

                        // Print resolved clock speed status
                        if (g_is_patched[i]) {
                            SSD1306_SPI::PrintText(x + 44, y + 2, "EXT", 1);
                        } else {
                            // Print running internal BPM
                            char bpm_str[8];
                            sprintf(bpm_str, "%d", static_cast<int>(g_internal_bpm));
                            SSD1306_SPI::PrintText(x + 44, y + 2, bpm_str, 1);
                        }
                    }

                    // 4. Render graphical step sequencer grid cells
                    int len = c.length;
                    int step_h = 5;
                    int start_y = y + 16;

                    if (len == 6) {
                        int step_w = 6;
                        int gap = 2;
                        int start_x = x + 9;
                        for (int s = 0; s < len; ++s) {
                            int step_x = start_x + s * (step_w + gap);
                            bool active = TechnoData::trig_patterns_6[c.pattern_idx][s];
                            
                            // Active step: solid filled rectangle, Inactive step: hollow frame
                            if (active) {
                                SSD1306_SPI::DrawRectFilled(step_x, start_y, step_w, step_h, 1);
                            } else {
                                SSD1306_SPI::DrawRect(step_x, start_y, step_w, step_h, 1);
                            }

                            // Current playing step cursor outline
                            if (s == c.step) {
                                SSD1306_SPI::DrawRect(step_x - 1, start_y - 1, step_w + 2, step_h + 2, 1);
                            }
                        }
                    } 
                    else if (len == 8) {
                        int step_w = 5;
                        int gap = 2;
                        int start_x = x + 5;
                        for (int s = 0; s < len; ++s) {
                            int step_x = start_x + s * (step_w + gap);
                            bool active = TechnoData::trig_patterns_8[c.pattern_idx][s];

                            if (active) {
                                SSD1306_SPI::DrawRectFilled(step_x, start_y, step_w, step_h, 1);
                            } else {
                                SSD1306_SPI::DrawRect(step_x, start_y, step_w, step_h, 1);
                            }

                            if (s == c.step) {
                                SSD1306_SPI::DrawRect(step_x - 1, start_y - 1, step_w + 2, step_h + 2, 1);
                            }
                        }
                    } 
                    else { // len == 16
                        int step_w = 2;
                        int gap = 1;
                        int start_x = x + 8;
                        for (int s = 0; s < len; ++s) {
                            int step_x = start_x + s * (step_w + gap);
                            bool active = TechnoData::trig_patterns_16[c.pattern_idx][s];

                            if (active) {
                                SSD1306_SPI::DrawRectFilled(step_x, start_y, step_w, step_h, 1);
                            } else {
                                // Draw inactive single centered pixel
                                SSD1306_SPI::SetPixel(step_x, start_y + 2, 1);
                            }

                            if (s == c.step) {
                                SSD1306_SPI::DrawRect(step_x - 1, start_y - 1, step_w + 2, step_h + 2, 1);
                            }
                        }
                    }
                } 
                else {
                    char label[8];
                    sprintf(label, "CV%d", i + 1);
                    SSD1306_SPI::PrintText(x + 5, y + 4, label, 1);

                    int whole = (int)c.attenuation;
                    int fraction = (int)((c.attenuation - whole) * 10.0f + 0.5f);
                    if (fraction >= 10) {
                        whole += 1;
                        fraction = 0;
                    }
                    char att[16];
                    sprintf(att, "%d.%dV", whole, fraction);
                    SSD1306_SPI::PrintText(x + 36, y + 4, att, 1);

                    // Render vertical waveform step bars
                    int max_bar_w = 48;
                    int bar_w = (max_bar_w / c.length) - 1;
                    if (bar_w < 1) bar_w = 1;

                    for (int s = 0; s < c.length; ++s) {
                        float v = c.pattern[s];
                        int bar_h = static_cast<int>((v / 5.0f) * 16.0f);
                        if (bar_h < 1) bar_h = 1;

                        int bar_x = x + 8 + (s * (bar_w + 1));
                        int bar_y = y + 12 + (16 - bar_h);

                        SSD1306_SPI::DrawRectFilled(bar_x, bar_y, bar_w, bar_h, 1);

                        // Highlight current playing step bar
                        if (s == c.step) {
                            SSD1306_SPI::DrawRect(bar_x, y + 12, bar_w, 16, 1);
                        }
                    }
                }
            } 
            else if (g_level == LEVEL_2_DIVISIONS) {
                // LEVEL 2
                char label[8];
                sprintf(label, "DIV %d", i + 1);
                SSD1306_SPI::PrintText(x + 5, y + 4, label, 1);

                // Add Clock Source Badge (I / pX) inside Division screen
                int src = getClockSource(i);
                char src_str[4];
                if (src == 0) {
                    sprintf(src_str, "I");
                } else {
                    sprintf(src_str, "p%d", src);
                }
                
                int text_x = (src == 0) ? (x + 53) : (x + 47);
                SSD1306_SPI::PrintText(text_x, y + 4, src_str, 1);

                bool editing = focused;
                int div = editing ? g_edit_division[i] : c.division;

                char val[8];
                sprintf(val, "/%d", div);
                SSD1306_SPI::PrintText(x + 18, y + 14, val, 1);

                if (editing) {
                    SSD1306_SPI::PrintText(x + 8, y + 24, "[PUSH ENC]", 1);
                }
            } 
            else if (g_level == LEVEL_3_LENGTHS) {
                // LEVEL 3
                char label[8];
                sprintf(label, "LEN %d", i + 1);
                SSD1306_SPI::PrintText(x + 5, y + 4, label, 1);

                bool editing = focused;
                int len = editing ? g_edit_length[i] : c.length;

                char val[8];
                sprintf(val, "L:%d", len);
                SSD1306_SPI::PrintText(x + 18, y + 14, val, 1);

                if (editing) {
                    SSD1306_SPI::PrintText(x + 8, y + 24, "[PUSH ENC]", 1);
                }
            }
        }
        
        SSD1306_SPI::Update(); // push framebuffer to OLED display
    }
}

// System-level linker stubs for bare-metal Teensy 3.2 standalone compilations
extern "C" {
    int _write(int file, char *ptr, int len) {
        return 0;
    }
    int _read(int file, char *ptr, int len) {
        return 0;
    }
    int _close(int file) {
        return -1;
    }
    int _fstat(int file, void *st) {
        return -1;
    }
    int _isatty(int file) {
        return 1;
    }
    int _lseek(int file, int ptr, int dir) {
        return 0;
    }
}

