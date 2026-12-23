#pragma once

#include <Arduino.h>
#include <M5Unified.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <math.h>
#include "config_store.h"

class AirRaidSiren {
public:
    void init() {
        if (initialized_) return;

        // Build 1024-point pneumatic chopper rotor LUT + pure sine LUT in internal SRAM
        float maxAbs = 0.001f;
        float raw[LUT_SIZE];
        for (size_t i = 0; i < LUT_SIZE; ++i) {
            float th = (2.0f * (float)M_PI * (float)i) / (float)LUT_SIZE;
            sineLut_[i] = (int16_t)lroundf(sinf(th) * 32000.0f);

            // Slotted pneumatic chopper port harmonic series + nonlinear air-jet compression
            float v = 1.00f * sinf(th)
                    + 0.52f * sinf(2.0f * th + 0.30f)
                    + 0.31f * sinf(3.0f * th)
                    + 0.16f * sinf(4.0f * th + 0.70f)
                    + 0.08f * sinf(5.0f * th);
            v = tanhf(1.38f * v);
            raw[i] = v;
            if (fabsf(v) > maxAbs) maxAbs = fabsf(v);
        }
        for (size_t i = 0; i < LUT_SIZE; ++i) {
            waveLut_[i] = (int16_t)lroundf((raw[i] / maxAbs) * 32000.0f);
        }

        // Configure M5.Speaker I2S DMA & real-time mixer task on Core 0 so Wi-Fi/HTTP/Display never starve audio
        auto spkCfg = M5.Speaker.config();
        spkCfg.sample_rate      = SAMPLE_RATE; // Native 48 kHz (1:1 with ES8388 clock, zero resampling overhead)
        spkCfg.dma_buf_len      = 512;         // 512 frames per DMA descriptor
        spkCfg.dma_buf_count    = 12;          // 12 * 512 / 48000 = 128 ms hardware I2S DMA cushion
        spkCfg.task_priority    = 21;          // Real-time priority above lwIP / HTTP / loopTask
        spkCfg.task_pinned_core = 0;           // Pin I2S mixer to Core 0 (separate from Core 1 UI/render loop)
        M5.Speaker.config(spkCfg);

        feedMutex_ = xSemaphoreCreateMutex();
        xTaskCreatePinnedToCore(feedTaskEntry, "siren_feed", 4096, this, 19, &feedTaskHandle_, 0);
        initialized_ = true;
    }

    void start(uint8_t volume, uint32_t autoStopDurationMs = 0, uint8_t soundMode = ALM_SOUND_SIREN) {
        init();

        xSemaphoreTake(feedMutex_, portMAX_DELAY);
        bool wasActive = active_;
        bool modeChanged = (soundMode_ != soundMode);
        active_ = false; // Pause feeder momentarily while initializing/priming
        xSemaphoreGive(feedMutex_);

        if (!M5.Speaker.isRunning()) {
            // Run ES8388 + PI4IO1 I2C startup strictly on Core 1 (same core as all other M5.In_I2C traffic)
            M5.Speaker.begin();
        }
        M5.Speaker.setVolume(volume);
        M5.Speaker.setChannelVolume(SIREN_CH, 255);

        xSemaphoreTake(feedMutex_, portMAX_DELAY);
        soundMode_ = soundMode;
        if (!wasActive || modeChanged) {
            M5.Speaker.stop(SIREN_CH);
            uint32_t t0 = millis();
            while (M5.Speaker.isPlaying(SIREN_CH) != 0 && (millis() - t0 < 30)) {
                delay(1);
            }
            resetSynthState();
            bufIdx_ = 0;

            // Pre-prime both M5.Speaker channel slots (2 x 50ms = 100ms) immediately before returning
            while (M5.Speaker.isPlaying(SIREN_CH) < 2) {
                int16_t* out = pcmBuf_[bufIdx_];
                synthesizeChunk(out, CHUNK_SAMPLES);
                if (!M5.Speaker.playRaw(out, CHUNK_SAMPLES, SAMPLE_RATE, false, 1, SIREN_CH, false)) {
                    break;
                }
                bufIdx_ = (bufIdx_ + 1) % 3;
            }
        }
        startMs_    = millis();
        durationMs_ = autoStopDurationMs;
        active_     = true;
        xSemaphoreGive(feedMutex_);

        if (feedTaskHandle_) {
            xTaskNotifyGive(feedTaskHandle_);
        }
    }

    void setVolume(uint8_t volume) {
        if (active_ && M5.Speaker.isRunning()) {
            M5.Speaker.setVolume(volume);
        }
    }

    void stop() {
        if (!initialized_) return;

        xSemaphoreTake(feedMutex_, portMAX_DELAY);
        bool wasActive = active_;
        active_ = false;
        xSemaphoreGive(feedMutex_);

        if (!wasActive && !M5.Speaker.isRunning()) return;

        if (M5.Speaker.isRunning()) {
            M5.Speaker.stop(SIREN_CH);
            // Power down ES8388 DAC & Tab5 speaker amp on Core 1 so idle nightstand operation has zero hiss
            M5.Speaker.end();
        }
    }

    bool isActive() const {
        return active_;
    }

    // Lightweight lifecycle check called from loop() on Core 1 (actual PCM streaming runs on Core 0 at priority 19!)
    void update() {
        if (!active_) return;
        if (durationMs_ > 0 && (millis() - startMs_ >= durationMs_)) {
            stop();
        }
    }

private:
    static constexpr uint32_t SAMPLE_RATE   = 48000;
    static constexpr size_t   CHUNK_SAMPLES = 2400; // 50 ms per buffer (3 x 2400 x 2 = 14.4 KB in internal SRAM)
    static constexpr size_t   LUT_BITS      = 10;
    static constexpr size_t   LUT_SIZE      = (1u << LUT_BITS); // 1024
    static constexpr uint8_t  SIREN_CH      = 0;

    // 10 WPM ITU PARIS Morse timing: T_dit = 1200 / 10 = 120 ms = 5,760 samples @ 48 kHz
    static constexpr uint32_t MORSE_UNIT_SAMPLES = (SAMPLE_RATE * 120) / 1000; // 5760

    struct MorseSeg {
        uint8_t keyOn;
        uint8_t units;
    };

    bool initialized_             = false;
    volatile bool active_         = false;
    uint8_t soundMode_            = ALM_SOUND_SIREN;

    // Dual-rotor Air Raid Siren state
    uint32_t phase1_              = 0;
    uint32_t phase2_              = 0;
    float sirenTime_              = 0.0f;
    float fadeEnv_                = 0.0f;

    // 10 WPM 1170 Hz Morse + Twin-Bell Mechanical Ringer state
    uint32_t cwPhase_             = 0;
    int32_t  cwEnvQ14_            = 0;
    size_t   morseStepIdx_        = 0;
    uint32_t morseSamplesLeft_    = 0;
    uint32_t bellPhase1_          = 0;
    uint32_t bellPhase2_          = 0;
    uint32_t bellPhase3_          = 0;
    uint32_t bellStrikeCountdown_ = 0;
    uint32_t bellCycleSample_     = 0;
    int32_t  bellEnvQ15_          = 0;
    uint8_t  bellDomeAlt_         = 0;
    uint32_t noiseLfsr_           = 0xACE1u;

    uint8_t bufIdx_               = 0;
    volatile uint32_t startMs_    = 0;
    volatile uint32_t durationMs_ = 0;

    SemaphoreHandle_t feedMutex_  = nullptr;
    TaskHandle_t feedTaskHandle_  = nullptr;

    int16_t waveLut_[LUT_SIZE];
    int16_t sineLut_[LUT_SIZE];
    int16_t pcmBuf_[3][CHUNK_SAMPLES];

    void resetSynthState() {
        phase1_    = 0;
        phase2_    = 0;
        sirenTime_ = 0.0f;
        fadeEnv_   = 0.0f;

        cwPhase_             = 0;
        cwEnvQ14_            = 0;
        morseStepIdx_        = 0;
        morseSamplesLeft_    = 0;
        bellPhase1_          = 0;
        bellPhase2_          = 0;
        bellPhase3_          = 0;
        bellStrikeCountdown_ = 1;
        bellCycleSample_     = 0;
        bellEnvQ15_          = 0;
        bellDomeAlt_         = 0;
        noiseLfsr_           = 0xACE1u;
    }

    static void feedTaskEntry(void* arg) {
        static_cast<AirRaidSiren*>(arg)->feedTaskLoop();
    }

    void feedTaskLoop() {
        for (;;) {
            if (!active_) {
                ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
                continue;
            }

            xSemaphoreTake(feedMutex_, portMAX_DELAY);
            if (active_ && M5.Speaker.isRunning()) {
                while (active_ && M5.Speaker.isPlaying(SIREN_CH) < 2) {
                    int16_t* out = pcmBuf_[bufIdx_];
                    synthesizeChunk(out, CHUNK_SAMPLES);
                    if (!M5.Speaker.playRaw(out, CHUNK_SAMPLES, SAMPLE_RATE, false, 1, SIREN_CH, false)) {
                        break;
                    }
                    bufIdx_ = (bufIdx_ + 1) % 3;
                }
            }
            xSemaphoreGive(feedMutex_);

            // Poll every 10 ms on Core 0 (against 50 ms chunks + 128 ms I2S DMA = 228 ms total cushion)
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(10));
        }
    }

    // Mechanical dual-rotor RPM trajectory (8.2s wail cycle: spin-up -> crest -> coast-down)
    static float computeRpmNorm(float cyclePosSec) {
        static constexpr float T_UP    = 3.2f;
        static constexpr float T_HOLD  = 4.3f;
        static constexpr float T_TOTAL = 8.2f;
        static constexpr float MIN_RPM = 0.20f;

        if (cyclePosSec < T_UP) {
            float u = cyclePosSec / T_UP;
            const float normDenom = 1.0f - expf(-3.3f);
            float curve = (1.0f - expf(-3.3f * u)) / normDenom;
            return MIN_RPM + (1.0f - MIN_RPM) * curve;
        } else if (cyclePosSec < T_HOLD) {
            float h = cyclePosSec - T_UP;
            return 1.0f - 0.008f * (1.0f - cosf(h * 5.5f));
        } else {
            float d = (cyclePosSec - T_HOLD) / (T_TOTAL - T_HOLD);
            const float normDenom = 1.0f - expf(-2.6f);
            float decay = (expf(-2.6f * d) - expf(-2.6f)) / normDenom;
            return MIN_RPM + (1.0f - MIN_RPM) * decay;
        }
    }

    void synthesizeChunk(int16_t* dst, size_t count) {
        if (soundMode_ == ALM_SOUND_MORSE) {
            synthesizeMorseBellChunk(dst, count);
        } else {
            synthesizeAirRaidChunk(dst, count);
        }
    }

    // Synthesizes "WAKE THE HELL UP" in 10 WPM ITU Morse code @ 1170 Hz over a twin-bell mechanical alarm ringer
    void synthesizeMorseBellChunk(int16_t* dst, size_t count) {
        // Exact ITU Morse sequence for "WAKE THE HELL UP" (2-unit bell lead-in + 128-unit message + 8-unit tail = 138 units = 16.56s @ 10 WPM)
        static constexpr MorseSeg SEQ[] = {
            {0, 2}, // 240ms ringing bell lead-in so amp settles before first 'W' dit
            // W: .--
            {1, 1}, {0, 1}, {1, 3}, {0, 1}, {1, 3}, {0, 3},
            // A: .-
            {1, 1}, {0, 1}, {1, 3}, {0, 3},
            // K: -.-
            {1, 3}, {0, 1}, {1, 1}, {0, 1}, {1, 3}, {0, 3},
            // E: .   (+ 7-unit word space)
            {1, 1}, {0, 7},

            // T: -
            {1, 3}, {0, 3},
            // H: ....
            {1, 1}, {0, 1}, {1, 1}, {0, 1}, {1, 1}, {0, 1}, {1, 1}, {0, 3},
            // E: .   (+ 7-unit word space)
            {1, 1}, {0, 7},

            // H: ....
            {1, 1}, {0, 1}, {1, 1}, {0, 1}, {1, 1}, {0, 1}, {1, 1}, {0, 3},
            // E: .
            {1, 1}, {0, 3},
            // L: .-..
            {1, 1}, {0, 1}, {1, 3}, {0, 1}, {1, 1}, {0, 1}, {1, 1}, {0, 3},
            // L: .-.. (+ 7-unit word space)
            {1, 1}, {0, 1}, {1, 3}, {0, 1}, {1, 1}, {0, 1}, {1, 1}, {0, 7},

            // U: ..-
            {1, 1}, {0, 1}, {1, 1}, {0, 1}, {1, 3}, {0, 3},
            // P: .--. (+ 8-unit tail + 2-unit lead-in = 10-unit inter-phrase gap)
            {1, 1}, {0, 1}, {1, 3}, {0, 1}, {1, 3}, {0, 1}, {1, 1}, {0, 8}
        };
        static constexpr size_t SEQ_LEN = sizeof(SEQ) / sizeof(SEQ[0]);

        static constexpr double PHASE_K = 4294967296.0 / (double)SAMPLE_RATE;
        // 1170.0 Hz CW Morse tone increment
        static constexpr uint32_t INC_CW_1170 = (uint32_t)(1170.0 * PHASE_K + 0.5);

        // Twin-bell inharmonic brass/steel partials (spectrally separated from 1170 Hz so CW tone cuts right through!)
        // Left dome:  785 Hz, 2115 Hz, 3210 Hz
        // Right dome: 838 Hz, 2255 Hz, 3410 Hz
        static constexpr uint32_t INC_BELL_A1 = (uint32_t)( 785.0 * PHASE_K + 0.5);
        static constexpr uint32_t INC_BELL_A2 = (uint32_t)(2115.0 * PHASE_K + 0.5);
        static constexpr uint32_t INC_BELL_A3 = (uint32_t)(3210.0 * PHASE_K + 0.5);
        static constexpr uint32_t INC_BELL_B1 = (uint32_t)( 838.0 * PHASE_K + 0.5);
        static constexpr uint32_t INC_BELL_B2 = (uint32_t)(2255.0 * PHASE_K + 0.5);
        static constexpr uint32_t INC_BELL_B3 = (uint32_t)(3410.0 * PHASE_K + 0.5);

        // 19 Hz alternating clapper strikes (1.85s active ring / 0.40s resonant ring-out cadence)
        static constexpr uint32_t STRIKE_PERIOD_SAMPLES = SAMPLE_RATE / 19;          // 2526 (~52.6 ms)
        static constexpr uint32_t RING_ON_SAMPLES       = (SAMPLE_RATE * 185) / 100; // 1.85 s
        static constexpr uint32_t RING_CYCLE_SAMPLES    = (SAMPLE_RATE * 225) / 100; // 2.25 s

        // 5.5 ms click-free CW rise/fall ramp (16384 / 264 = 62 per sample @ 48 kHz)
        static constexpr int32_t CW_RAMP_STEP = 62;

        if (morseSamplesLeft_ == 0) {
            morseStepIdx_     = 0;
            morseSamplesLeft_ = (uint32_t)SEQ[0].units * MORSE_UNIT_SAMPLES;
        }

        for (size_t i = 0; i < count; ++i) {
            // 1. Advance 10 WPM Morse timeline
            if (morseSamplesLeft_ == 0) {
                morseStepIdx_ = (morseStepIdx_ + 1) % SEQ_LEN;
                morseSamplesLeft_ = (uint32_t)SEQ[morseStepIdx_].units * MORSE_UNIT_SAMPLES;
            }
            const bool keyDown = (SEQ[morseStepIdx_].keyOn != 0);
            --morseSamplesLeft_;

            if (keyDown) {
                cwEnvQ14_ += CW_RAMP_STEP;
                if (cwEnvQ14_ > 16384) cwEnvQ14_ = 16384;
            } else {
                cwEnvQ14_ -= CW_RAMP_STEP;
                if (cwEnvQ14_ < 0) cwEnvQ14_ = 0;
            }

            int32_t cwSample = 0;
            if (cwEnvQ14_ > 0) {
                cwPhase_ += INC_CW_1170;
                uint32_t idx1 = cwPhase_ >> (32 - LUT_BITS);
                uint32_t idx2 = (cwPhase_ << 1) >> (32 - LUT_BITS); // subtle 2nd harmonic (2340 Hz) for warm radio CW presence
                int32_t wave  = sineLut_[idx1] + (sineLut_[idx2] >> 4);
                // Peak ~22,200 (leaves clean headroom for simultaneous ringing bell)
                cwSample = (((wave * 178) >> 8) * cwEnvQ14_) >> 14;
            }

            // 2. Background mechanical twin-bell ringer
            if (++bellCycleSample_ >= RING_CYCLE_SAMPLES) {
                bellCycleSample_     = 0;
                bellStrikeCountdown_ = 1;
            }
            const bool clapperActive = (bellCycleSample_ < RING_ON_SAMPLES);
            if (clapperActive) {
                if (bellStrikeCountdown_ <= 1) {
                    bellStrikeCountdown_ = STRIKE_PERIOD_SAMPLES;
                    bellDomeAlt_        ^= 1;
                    bellEnvQ15_          = 32767;
                } else {
                    --bellStrikeCountdown_;
                }
            }

            // Exponential metallic bell decay (~30 ms decay constant during rapid strikes, ~110 ms ring-out during pause)
            bellEnvQ15_ = (bellEnvQ15_ * (clapperActive ? 32744 : 32761)) >> 15;

            if (bellDomeAlt_ == 0) {
                bellPhase1_ += INC_BELL_A1;
                bellPhase2_ += INC_BELL_A2;
                bellPhase3_ += INC_BELL_A3;
            } else {
                bellPhase1_ += INC_BELL_B1;
                bellPhase2_ += INC_BELL_B2;
                bellPhase3_ += INC_BELL_B3;
            }

            int32_t b1 = sineLut_[bellPhase1_ >> (32 - LUT_BITS)];
            int32_t b2 = sineLut_[bellPhase2_ >> (32 - LUT_BITS)];
            int32_t b3 = sineLut_[bellPhase3_ >> (32 - LUT_BITS)];
            int32_t bellRaw = (b1 * 92 + b2 * 108 + b3 * 56) >> 8;

            // Brief 1.3ms metallic hammer impact transient at the start of each clapper strike
            if (clapperActive && bellStrikeCountdown_ > (STRIKE_PERIOD_SAMPLES - 64)) {
                noiseLfsr_ = (noiseLfsr_ >> 1) ^ (-(int32_t)(noiseLfsr_ & 1u) & 0xB400u);
                int32_t click = (int16_t)(noiseLfsr_ << 1) >> 3;
                bellRaw = (bellRaw * 3 + click) >> 2;
            }

            // Subtle sidechain ducking when CW tone is keyed down so 1170 Hz Morse is 100% crisp & legible
            int32_t bellGain256 = 78 - ((cwEnvQ14_ * 20) >> 14); // ~30% background level, ~23% under CW key-down
            int32_t bellSample  = (((bellRaw * bellEnvQ15_) >> 15) * bellGain256) >> 8;

            int32_t total = cwSample + bellSample;
            if (total > 32767) total = 32767;
            else if (total < -32768) total = -32768;
            dst[i] = (int16_t)total;
        }
    }

    void synthesizeAirRaidChunk(int16_t* dst, size_t count) {
        static constexpr float DT          = 1.0f / (float)SAMPLE_RATE;
        static constexpr float CYCLE_SEC   = 8.2f;
        static constexpr float F1_MAX_HZ   = 540.0f; // 10-port rotor peak (108 Hz .. 540 Hz)
        static constexpr float ROTOR_RATIO = 1.20f;  // 12-port / 10-port = 6:5 minor-third dual tone
        static constexpr float PHASE_SCALE = 4294967296.0f / (float)SAMPLE_RATE;

        // Evaluate motor physics every 64 samples (1.33 ms @ 48 kHz) with fast integer inner loop
        size_t pos = 0;
        while (pos < count) {
            size_t step = min<size_t>(64, count - pos);

            float cyc0 = fmodf(sirenTime_, CYCLE_SEC);
            float rpm0 = computeRpmNorm(cyc0);

            float nextTime = sirenTime_ + step * DT;
            float cyc1 = fmodf(nextTime, CYCLE_SEC);
            float rpm1 = computeRpmNorm(cyc1);

            float f1Start = F1_MAX_HZ * rpm0;
            float f1End   = F1_MAX_HZ * rpm1;

            // Centrifugal air pressure + smooth 55 ms pop-free attack envelope
            float fade0 = fadeEnv_;
            float fade1 = min(1.0f, fadeEnv_ + (step * DT) * 18.0f);
            fadeEnv_ = fade1;

            float env0 = (0.36f + 0.64f * sqrtf(rpm0)) * fade0;
            float env1 = (0.36f + 0.64f * sqrtf(rpm1)) * fade1;

            float invStep = 1.0f / (float)step;
            uint32_t inc1  = (uint32_t)(f1Start * PHASE_SCALE);
            int32_t  dInc1 = (int32_t)(((f1End - f1Start) * PHASE_SCALE) * invStep);
            uint32_t inc2  = (uint32_t)((f1Start * ROTOR_RATIO) * PHASE_SCALE);
            int32_t  dInc2 = (int32_t)((((f1End - f1Start) * ROTOR_RATIO) * PHASE_SCALE) * invStep);

            // Q22 fixed-point amplitude envelope (shifted >> 8 to Q14 in inner loop)
            int32_t envQ22  = (int32_t)(env0 * 4194304.0f);
            int32_t dEnvQ22 = (int32_t)(((env1 - env0) * 4194304.0f) * invStep);

            uint32_t p1 = phase1_;
            uint32_t p2 = phase2_;

            for (size_t i = 0; i < step; ++i) {
                p1 += inc1;
                p2 += inc2;
                inc1 = (uint32_t)((int32_t)inc1 + dInc1);
                inc2 = (uint32_t)((int32_t)inc2 + dInc2);

                int32_t s1 = waveLut_[p1 >> (32 - LUT_BITS)];
                int32_t s2 = waveLut_[p2 >> (32 - LUT_BITS)];

                // Mix 10-port and 12-port rotors (54% / 46% acoustic balance)
                int32_t mixed  = (s1 * 138 + s2 * 118) >> 8;
                int32_t gain14 = envQ22 >> 8;
                int32_t sample = (mixed * gain14) >> 14;
                if (sample > 32767) sample = 32767;
                else if (sample < -32768) sample = -32768;

                dst[pos + i] = (int16_t)sample;
                envQ22 += dEnvQ22;
            }

            phase1_ = p1;
            phase2_ = p2;
            sirenTime_ = nextTime;
            if (sirenTime_ >= CYCLE_SEC * 1000.0f) {
                sirenTime_ = fmodf(sirenTime_, CYCLE_SEC);
            }
            pos += step;
        }
    }
};
