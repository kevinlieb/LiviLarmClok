#include <Arduino.h>
#include <M5Unified.h>
#include <WiFi.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <ESPmDNS.h>
#include <FS.h>
#include <LittleFS.h>
#include <Update.h>
#include <esp_heap_caps.h>
#include <time.h>
#include <sys/time.h>

#include "config_store.h"
#include "seven_seg.h"
#include "liquid_glass.h"
#include "siren_synth.h"
#include "web_portal.h"

// Captive Portal AP Configuration
static const char* AP_SSID = "Tab5-Clock-Setup";
static const IPAddress AP_IP(192, 168, 4, 1);
static const IPAddress AP_NETMASK(255, 255, 255, 0);
static constexpr byte DNS_PORT = 53;

static ConfigStore configStore;
static ClockSettings settings;

static DNSServer dnsServer;
static WebServer server(80);

// Display geometry (M5.Display stays at rotation 0 so tile pushes use hardware linear memcpy!)
static bool nativePortrait  = false;
static uint8_t logicalRot   = 1;
static constexpr int screenW = 1280;
static constexpr int screenH = 720;

// Pre-rotated native-depth sprite wrapper: draws in logical 1280x720 landscape coordinates
// while storing pixels in native 720x1280 rgb565_nonswapped order for raw memcpy pushSprite!
struct FastTile {
    M5Canvas cv;
    int lw = 0;
    int lh = 0;

    FastTile() : cv(&M5.Display) {}

    void init(int logicalW, int logicalH, bool usePsram) {
        lw = logicalW;
        lh = logicalH;
        cv.setPsram(usePsram);
        cv.setColorDepth(M5.Display.getColorDepth());
        void* ptr = nullptr;
        if (nativePortrait) {
            ptr = cv.createSprite(lh, lw);
        } else {
            ptr = cv.createSprite(lw, lh);
        }
        if (!ptr && !usePsram) {
            // Automatic fallback to PSRAM if internal SRAM block is fragmented
            cv.setPsram(true);
            if (nativePortrait) cv.createSprite(lh, lw);
            else cv.createSprite(lw, lh);
        }
        cv.setRotation(logicalRot);
    }

    void updateRotation() {
        cv.setRotation(logicalRot);
    }

    void getNativeBox(int lx, int ly, int& nx, int& ny, int& rawW, int& rawH) const {
        if (nativePortrait) {
            nx   = (logicalRot == 1) ? (720 - (ly + lh)) : ly;
            ny   = (logicalRot == 1) ? lx : (1280 - (lx + lw));
            rawW = lh;
            rawH = lw;
        } else {
            nx   = (logicalRot == 2) ? (1280 - (lx + lw)) : lx;
            ny   = (logicalRot == 2) ? (720 - (ly + lh)) : ly;
            rawW = lw;
            rawH = lh;
        }
    }

    void push(int lx, int ly) {
        int nx, ny, rawW, rawH;
        getNativeBox(lx, ly, nx, ny, rawW, rawH);
        cv.pushSprite(nx, ny);
    }
};

static FastTile topBarTile;  // 1280 x 76
static FastTile dockTile;    // 1280 x 84
static FastTile digit6Tile;  // 170 x 382
static FastTile digit4Tile;  // 249 x 452
static FastTile colon6Tile;  // 47 x 214
static FastTile colon4Tile;  // 60 x 260
static FastTile ampmTile;    // 92 x 36
static FastTile modalTile;   // 916 x 466
static FastTile bgOrigTile;  // 1280 x 720 (PSRAM: decoded original photo)
static FastTile bgReadyTile; // 1280 x 720 (PSRAM: dimmed ready-to-blit photo)
static LiquidGlass::GlassAtlas glassAtlas;

// Background Image & LittleFS state
static const char* BG_IMG_PATH = "/bg.img";
static const char* BG_TMP_PATH = "/bg_tmp.img";
static constexpr size_t MAX_BG_UPLOAD_BYTES = 1024 * 1024; // 1 MB max upload
static bool littleFsMounted     = false;
static bool hasBgImageFile      = false;
static size_t bgImageFileBytes  = 0;
static uint32_t bgImageVersion  = 1;

static uint8_t* uploadPsramBuf  = nullptr;
static size_t uploadLen         = 0;
static bool uploadOverflow      = false;
static bool uploadSuccess       = false;
static String uploadErrorMsg    = "";

static inline bool bgPhotoActive() {
    return hasBgImageFile && settings.useBgImage;
}

// Networking & Sync state
static bool apEnabled           = true;
static bool staConnecting       = false;
static uint32_t staStartMs      = 0;
static uint32_t lastAutoRetryMs = 0;
static bool mdnsStarted         = false;
static bool ntpConfigured       = false;
static bool ntpSynced           = false;
static uint32_t lastRtcSyncMs   = 0;

// Cached slow hardware queries (prevents I2C & ESP-Hosted SDIO RPC stalls in render loop)
static bool cachedWifiOk        = false;
static String cachedWifiSsid    = "";
static String cachedLocalIp     = "";
static int cachedWifiRssi       = 0;
static int32_t cachedBatPct     = -1;
static uint32_t lastNetCacheMs  = 0;
static uint32_t lastBatCacheMs  = 0;
static uint32_t lastM5UpdateMs  = 0;

// UI & Dirty-Tile Render State
static bool showPortalModal     = false;
static bool showAlarmModal      = false;
static size_t currentPresetIdx  = 0;
static uint32_t lastRenderMs    = 0;

// Air Raid Siren & Alarm Schedule State
static AirRaidSiren siren;
static bool alarmRinging             = false;
static bool sirenTesting             = false;
static uint32_t alarmRingStartMs     = 0;
static bool pendingAlarmNvsSave      = false;
static time_t lastTriggeredEpochMin  = -1;
static bool snoozeActive             = false;
static time_t snoozeTargetSec        = 0;

// Onboard BMI270 6-axis IMU Shake-to-Cancel Detector State
static bool imuAvailable             = false;
static uint32_t lastImuPollMs        = 0;
static uint32_t shakeDetectorArmMs   = 0;
static bool shakeGravSeeded          = false;
static float shakeGravX              = 0.0f;
static float shakeGravY              = 0.0f;
static float shakeGravZ              = 1.0f;
static float lastStrokeDx            = 0.0f;
static float lastStrokeDy            = 0.0f;
static float lastStrokeDz            = 0.0f;
static float lastStrokeMag           = 0.0f;
static uint32_t lastStrokeMs         = 0;
static uint8_t shakeStrokeCount      = 0;
static uint8_t shakeReversalCount    = 0;
static bool shakeDroppedNeutral      = true;
static bool shakeCancelBannerActive  = false;
static uint32_t lastShakeCancelMs    = 0;

static bool otaUpdateOk              = false;
static String otaErrorMsg            = "";

static bool fullInvalidate      = true;
static bool topBarDirty         = true;
static bool dockDirty           = true;
static bool modalDirty          = true;
static bool ampmDirty           = true;
static bool digitDirty[6]       = {true, true, true, true, true, true};

// Per-digit smooth 115ms phosphor cross-fade tracking
static constexpr uint32_t DIGIT_FADE_MS = 115;
static int prevDigits[6]        = {-9, -9, -9, -9, -9, -9};
static int curDigits[6]         = {-9, -9, -9, -9, -9, -9};
static uint32_t digitChangeMs[6] = {0, 0, 0, 0, 0, 0};
static int lastRenderedMin      = -1;
static int lastRenderedAmPm     = -1;
static int lastColonAlpha       = -1;
static bool tapHighlightWasOn   = false;
static uint8_t rainbowCycleSlot = 0;

// Auto-hide on-screen buttons & status pills unless screen was recently touched
static constexpr int32_t HUD_AUTO_HIDE_MS   = 8000;
static constexpr int32_t MODAL_AUTO_HIDE_MS = 35000;
static bool hudVisible                      = false;
static uint32_t lastHudTouchMs              = 0;

// Frame timing telemetry
static uint32_t frameCount      = 0;
static uint32_t frameSumUs      = 0;
static uint32_t frameMaxUs      = 0;
static uint32_t lastPerfLogMs   = 0;

// Touch button helper with generous vertical touch target padding
struct TouchRect {
    int x, y, w, h;
    bool contains(int px, int py, int padX = 4, int padY = 22) const {
        return px >= (x - padX) && px < (x + w + padX) &&
               py >= (y - padY) && py < (y + h + padY);
    }
};

// Top Bar & Bottom Dock Touch Targets (1280 x 720)
static TouchRect dynTopNetPill = {660, 6, 240, 48};
static TouchRect dynTopAlmPill = {910, 6, 196, 48};

static const TouchRect BTN_PORTAL = {24,   646, 354, 54};
static const TouchRect BTN_ALARM  = {388,  646, 144, 54};
static const TouchRect BTN_FONT   = {542,  646, 144, 54};
static const TouchRect BTN_24H    = {696,  646, 130, 54};
static const TouchRect BTN_SEC    = {836,  646, 130, 54};
static const TouchRect BTN_THEME  = {976,  646, 128, 54};
static const TouchRect BTN_FLIP   = {1114, 646, 142, 54};

// Portal Modal Buttons
static const TouchRect MODAL_AP_TOGGLE = {350, 470, 270, 62};
static const TouchRect MODAL_CLOSE     = {660, 470, 270, 62};

// On-Screen Touch Alarm Editor Modal Buttons (inside 190..1090 x 120..570)
static const TouchRect ALM_HR_UP    = {238, 190, 154, 54};
static const TouchRect ALM_M10_UP   = {432, 190, 120, 54};
static const TouchRect ALM_M1_UP    = {564, 190, 120, 54};
static const TouchRect ALM_AMPM_BTN = {718, 190, 134, 54};
static const TouchRect ALM_ARM_BTN  = {866, 190, 186, 118};

static const TouchRect ALM_HR_DN    = {238, 366, 154, 54};
static const TouchRect ALM_M10_DN   = {432, 366, 120, 54};
static const TouchRect ALM_M1_DN    = {564, 366, 120, 54};
static const TouchRect ALM_VOL_DN   = {718, 366, 158, 54};
static const TouchRect ALM_VOL_UP   = {894, 366, 158, 54};

static const TouchRect ALM_SOUND_BTN = {214, 482, 232, 60};
static const TouchRect ALM_SHAKE_BTN = {456, 482, 198, 60};
static const TouchRect ALM_TEST_BTN  = {664, 482, 194, 60};
static const TouchRect ALM_DONE_BTN  = {868, 482, 198, 60};

// Full-Modal Ringing Alarm Emergency Buttons
static const TouchRect RING_SNOOZE_BTN = {232, 388, 384, 120};
static const TouchRect RING_STOP_BTN   = {664, 388, 384, 120};

// Direct non-blocking GT911 / ST7123 touch state
static bool gt911DirectMode         = false;
static int  touchI2cPort            = 1;
static uint8_t gt911Addr            = 0x14;
static bool touchCurrentlyDown      = false;
static uint32_t lastTouchPollMs     = 0;
static uint32_t lastTouchPressMs    = 0;
static uint32_t lastTouchSeenDownMs = 0;
static int lastTapX              = -1;
static int lastTapY              = -1;
static uint32_t lastTapVisualMs  = 0;

static void markAllVisualsDirty(bool clearFullScreen) {
    if (clearFullScreen) {
        fullInvalidate = true;
    }
    topBarDirty  = true;
    dockDirty    = true;
    modalDirty   = true;
    ampmDirty    = true;
    for (int i = 0; i < 6; ++i) digitDirty[i] = true;
    lastColonAlpha = -1;
}

static void initTab5Touch() {
    if (auto* tch = M5.Display.touch()) {
        touchI2cPort = tch->config().i2c_port;
        m5gfx::i2c::init(touchI2cPort, tch->config().pin_sda, tch->config().pin_scl);
    } else {
        touchI2cPort = 1;
        m5gfx::i2c::init(touchI2cPort, 31, 32);
    }
    const uint8_t candidateAddrs[2] = {0x14, 0x5D};
    const uint8_t regProductId[2]   = {0x81, 0x40};
    const uint8_t cmdClear[3]       = {0x81, 0x4E, 0x00};

    // Retry across brief post-wakeup window so warm OTA reboots always detect GT911 reliably
    for (int attempt = 0; attempt < 12; ++attempt) {
        for (uint8_t addr : candidateAddrs) {
            uint8_t pid[4] = {0};
            if (m5gfx::i2c::transactionWriteRead(touchI2cPort, addr, regProductId, 2, pid, 4, 400000).has_value() &&
                pid[0] == '9' && pid[1] == '1' && pid[2] == '1') {
                gt911DirectMode = true;
                gt911Addr       = addr;
                // Disable M5.Touch polling so it cannot race on GT911 0x814E status clears
                M5.Touch.end();
                m5gfx::i2c::transactionWrite(touchI2cPort, gt911Addr, cmdClear, 3, 400000);
                Serial.printf("Tab5 Touch: Direct GT911 reader active on port %d addr 0x%02X\n", touchI2cPort, gt911Addr);
                return;
            }
        }
        delay(10);
    }
    M5.Touch.end();
    Serial.println("Tab5 Touch: Using M5GFX native touch driver (ST7123/ST7121)");
}

static void mapRawTouchToLogical(m5gfx::touch_point_t& tp, int& outX, int& outY) {
    // Convert raw touch ADC/pixel range to native rotation-0 coordinates first
    M5.Display.convertRawXY(&tp, 1);
    if (nativePortrait) {
        if (logicalRot == 1) {
            outX = tp.y;
            outY = 719 - tp.x;
        } else {
            outX = 1279 - tp.y;
            outY = tp.x;
        }
    } else {
        if (logicalRot == 2) {
            outX = 1279 - tp.x;
            outY = 719 - tp.y;
        } else {
            outX = tp.x;
            outY = tp.y;
        }
    }
    outX = constrain(outX, 0, screenW - 1);
    outY = constrain(outY, 0, screenH - 1);
}

// Non-blocking touch poll returning true once per finger press with rotated screen coordinates
static bool pollTouchPress(int& outX, int& outY) {
    uint32_t nowMs = millis();
    if (nowMs - lastTouchPollMs < 15) return false;
    lastTouchPollMs = nowMs;

    if (gt911DirectMode) {
        static const uint8_t regStatus[2] = {0x81, 0x4E};
        static const uint8_t regPoint0[2] = {0x81, 0x4F};
        static const uint8_t cmdClear[3]  = {0x81, 0x4E, 0x00};

        uint8_t status = 0;
        if (!m5gfx::i2c::transactionWriteRead(touchI2cPort, gt911Addr, regStatus, 2, &status, 1, 400000).has_value()) {
            return false;
        }
        if (!(status & 0x80)) {
            // Auto-release if >110ms passed without any active touch frames (in case a single lift packet was missed)
            if (touchCurrentlyDown && (int32_t)(nowMs - lastTouchSeenDownMs) > 110) {
                touchCurrentlyDown = false;
            }
            return false;
        }

        uint8_t points = status & 0x0F;
        if (points > 0) {
            uint8_t ptBuf[8] = {0};
            bool ok = m5gfx::i2c::transactionWriteRead(touchI2cPort, gt911Addr, regPoint0, 2, ptBuf, 8, 400000).has_value();
            m5gfx::i2c::transactionWrite(touchI2cPort, gt911Addr, cmdClear, 3, 400000);
            if (!ok) return false;

            m5gfx::touch_point_t tp = {};
            tp.id   = ptBuf[0];
            tp.x    = (int16_t)(ptBuf[1] | ((uint16_t)ptBuf[2] << 8));
            tp.y    = (int16_t)(ptBuf[3] | ((uint16_t)ptBuf[4] << 8));
            tp.size = ptBuf[5];

            bool isNewPress = !touchCurrentlyDown && ((int32_t)(nowMs - lastTouchPressMs) > 130);
            touchCurrentlyDown  = true;
            lastTouchSeenDownMs = nowMs;
            if (isNewPress) {
                lastTouchPressMs = nowMs;
                mapRawTouchToLogical(tp, outX, outY);
                return true;
            }
        } else {
            m5gfx::i2c::transactionWrite(touchI2cPort, gt911Addr, cmdClear, 3, 400000);
            touchCurrentlyDown = false;
        }
        return false;
    }

    // Fallback for ST7123 / ST7121 Tab5 panels
    m5gfx::touch_point_t tp = {};
    bool down = (M5.Display.getTouchRaw(&tp, 1) > 0);
    bool isNewPress = down && !touchCurrentlyDown && (nowMs - lastTouchPressMs > 170);
    touchCurrentlyDown = down;
    if (isNewPress) {
        lastTouchPressMs = nowMs;
        mapRawTouchToLogical(tp, outX, outY);
        return true;
    }
    return false;
}

static void formatAlarmTimeText(uint8_t hr24, uint8_t mn, bool use24, char* outBuf, size_t outLen, bool compact = false) {
    if (use24) {
        snprintf(outBuf, outLen, "%02u:%02u", (unsigned)hr24, (unsigned)mn);
    } else {
        bool pm = (hr24 >= 12);
        unsigned h12 = hr24 % 12;
        if (h12 == 0) h12 = 12;
        if (compact) {
            snprintf(outBuf, outLen, "%u:%02u%c", h12, (unsigned)mn, pm ? 'P' : 'A');
        } else {
            snprintf(outBuf, outLen, "%u:%02u %s", h12, (unsigned)mn, pm ? "PM" : "AM");
        }
    }
}

static void renderClockFrame();

static void resetShakeDetector(uint32_t graceMs = 220) {
    shakeDetectorArmMs  = millis() + graceMs;
    shakeGravSeeded     = false;
    shakeStrokeCount    = 0;
    shakeReversalCount  = 0;
    shakeDroppedNeutral = true;
    lastStrokeMs        = 0;
}

static void triggerAlarmNow() {
    alarmRinging            = true;
    sirenTesting            = false;
    shakeCancelBannerActive = false;
    showPortalModal         = false;
    showAlarmModal          = false;
    alarmRingStartMs        = millis();
    resetShakeDetector(180);
    topBarDirty = true;
    dockDirty   = true;
    modalDirty  = true;
    // Draw the static emergency alert screen once BEFORE starting I2S siren playback
    renderClockFrame();
    siren.start(settings.alarmVolume, 0, settings.alarmSound);
    Serial.println("ALARM TRIGGERED!");
}

static void stopRingingAlarm(bool clearSnooze = true) {
    alarmRinging = false;
    sirenTesting = false;
    hudVisible   = false;
    siren.stop();
    if (clearSnooze) {
        snoozeActive = false;
    }
    markAllVisualsDirty(true);
}

static void snoozeRingingAlarm() {
    alarmRinging    = false;
    sirenTesting    = false;
    hudVisible      = false;
    siren.stop();
    snoozeActive    = true;
    snoozeTargetSec = time(nullptr) + (time_t)constrain((int)settings.snoozeMins, 1, 30) * 60;
    markAllVisualsDirty(true);
    Serial.printf("ALARM SNOOZED for %u minutes\n", (unsigned)settings.snoozeMins);
}

// Polls onboard BMI270 6-axis IMU at 40 Hz during active alarm to detect intentional multi-stroke shaking
static void pollImuShakeCancel() {
    if ((!alarmRinging && !sirenTesting) || !settings.shakeToCancel || !imuAvailable) {
        return;
    }

    uint32_t nowMs = millis();
    if (nowMs - lastImuPollMs < 25) return;
    lastImuPollMs = nowMs;

    auto mask = M5.Imu.update();
    if (!(mask & m5::IMU_Class::sensor_mask_accel)) {
        return;
    }

    m5::imu_data_t imu = {};
    M5.Imu.getImuData(&imu);
    const float ax = imu.accel.x;
    const float ay = imu.accel.y;
    const float az = imu.accel.z;

    if (!shakeGravSeeded) {
        shakeGravX      = ax;
        shakeGravY      = ay;
        shakeGravZ      = az;
        shakeGravSeeded = true;
        return;
    }

    // Track 1G gravity vector with ~185ms time constant so detection works in any 3D stand/hand orientation
    static constexpr float GRAV_LP_ALPHA = 0.12f;
    shakeGravX += GRAV_LP_ALPHA * (ax - shakeGravX);
    shakeGravY += GRAV_LP_ALPHA * (ay - shakeGravY);
    shakeGravZ += GRAV_LP_ALPHA * (az - shakeGravZ);

    // Brief post-start grace window prevents the finger tap on "TEST SOUND" from registering as stroke 1
    if ((int32_t)(nowMs - shakeDetectorArmMs) < 0) {
        return;
    }

    const float dx   = ax - shakeGravX;
    const float dy   = ay - shakeGravY;
    const float dz   = az - shakeGravZ;
    const float dMag = sqrtf(dx * dx + dy * dy + dz * dz);

    const float gx   = imu.gyro.x;
    const float gy   = imu.gyro.y;
    const float gz   = imu.gyro.z;
    const float gMag = sqrtf(gx * gx + gy * gy + gz * gz);

    // Combine linear G impulse with rotational wrist-shake boost (gated on linear motion so slow rotation ignores)
    const float dynScore = dMag + ((dMag >= 0.35f) ? fminf(0.40f, gMag * 0.0012f) : 0.0f);

    if (dMag < 0.28f) {
        shakeDroppedNeutral = true;
    }

    if (shakeStrokeCount > 0 && (nowMs - lastStrokeMs > 950)) {
        shakeStrokeCount    = 0;
        shakeReversalCount  = 0;
        shakeDroppedNeutral = true;
    }

    // Require >=3 strong strokes (>=1 direction reversal) within 950ms: immune to speaker vibration & single taps
    if (dMag >= 0.55f && dynScore >= 0.74f) {
        if (shakeStrokeCount == 0) {
            shakeStrokeCount    = 1;
            shakeReversalCount  = 0;
            lastStrokeDx        = dx;
            lastStrokeDy        = dy;
            lastStrokeDz        = dz;
            lastStrokeMag       = dMag;
            lastStrokeMs        = nowMs;
            shakeDroppedNeutral = false;
        } else if (nowMs - lastStrokeMs >= 65) {
            const float dot = dx * lastStrokeDx + dy * lastStrokeDy + dz * lastStrokeDz;
            const float cosSim = dot / (dMag * lastStrokeMag + 1e-4f);
            const bool reversed = (cosSim < 0.20f);
            const bool distinctPulse = shakeDroppedNeutral && (nowMs - lastStrokeMs >= 120);

            if (reversed || distinctPulse) {
                shakeStrokeCount++;
                if (reversed) {
                    shakeReversalCount++;
                }
                lastStrokeDx        = dx;
                lastStrokeDy        = dy;
                lastStrokeDz        = dz;
                lastStrokeMag       = dMag;
                lastStrokeMs        = nowMs;
                shakeDroppedNeutral = false;

                if ((shakeStrokeCount >= 3 && shakeReversalCount >= 1) || shakeStrokeCount >= 4) {
                    shakeStrokeCount        = 0;
                    shakeReversalCount      = 0;
                    shakeCancelBannerActive = true;
                    lastShakeCancelMs       = nowMs;

                    if (alarmRinging) {
                        Serial.println("ALARM CANCELLED BY IMU SHAKE!");
                        stopRingingAlarm(true);
                    } else if (sirenTesting) {
                        Serial.println("ALARM TEST STOPPED BY IMU SHAKE!");
                        sirenTesting = false;
                        siren.stop();
                        markAllVisualsDirty(false);
                        topBarDirty = true;
                        modalDirty  = true;
                    }
                }
            }
        }
    }
}

static void updateAlarmScheduler() {
    siren.update();

    if (sirenTesting && !siren.isActive()) {
        sirenTesting = false;
        markAllVisualsDirty(false);
        modalDirty = true;
    }

    if (pendingAlarmNvsSave && !siren.isActive()) {
        pendingAlarmNvsSave = false;
        configStore.saveAlarm(settings);
    }

    if (alarmRinging && (millis() - alarmRingStartMs > 600000UL)) {
        // Safety auto-cutoff after 10 minutes of continuous ringing
        stopRingingAlarm(false);
        return;
    }

    time_t nowSec = time(nullptr);
    struct tm ti = {};
    localtime_r(&nowSec, &ti);
    if (ti.tm_year < 124) return; // Wait until valid clock time before firing scheduled alarms

    if (snoozeActive && !alarmRinging && nowSec >= snoozeTargetSec) {
        snoozeActive = false;
        triggerAlarmNow();
        return;
    }

    time_t curEpochMin = nowSec / 60;
    if (settings.alarmEnabled && !alarmRinging &&
        ti.tm_hour == (int)settings.alarmHour &&
        ti.tm_min  == (int)settings.alarmMin &&
        ti.tm_sec  < 15 &&
        curEpochMin != lastTriggeredEpochMin) {
        lastTriggeredEpochMin = curEpochMin;
        snoozeActive = false;
        triggerAlarmNow();
    }
}

static void applyTimezone() {
    setenv("TZ", settings.tzPosix.c_str(), 1);
    tzset();
}

static void initSystemTimeFromHardwareRtc() {
    if (!M5.Rtc.isEnabled()) return;

    m5::rtc_datetime_t dt;
    if (!M5.Rtc.getDateTime(&dt)) return;
    if (dt.date.year < 2025 || dt.date.year > 2099) return;

    struct tm tmUtc = {};
    tmUtc.tm_year = dt.date.year - 1900;
    tmUtc.tm_mon  = dt.date.month - 1;
    tmUtc.tm_mday = dt.date.date;
    tmUtc.tm_hour = dt.time.hours;
    tmUtc.tm_min  = dt.time.minutes;
    tmUtc.tm_sec  = dt.time.seconds;
    tmUtc.tm_isdst = 0;

    setenv("TZ", "UTC0", 1);
    tzset();
    time_t epoch = mktime(&tmUtc);
    if (epoch > 1700000000) {
        struct timeval tv = { .tv_sec = epoch, .tv_usec = 0 };
        settimeofday(&tv, nullptr);
    }
    applyTimezone();
}

static void syncHardwareRtcFromSystem() {
    if (!M5.Rtc.isEnabled()) return;
    time_t now = time(nullptr);
    if (now < 1735689600) return;
    struct tm utcTm = {};
    gmtime_r(&now, &utcTm);
    M5.Rtc.setDateTime(&utcTm);
}

// Rebuild dimmed 1280x720 PSRAM photo buffer (~3 ms at 360 MHz, live-draggable!)
static void rebuildDimmedBackground() {
    uint16_t* src = (uint16_t*)bgOrigTile.cv.getBuffer();
    uint16_t* dst = (uint16_t*)bgReadyTile.cv.getBuffer();
    if (!src || !dst) return;

    const size_t totalPx = (size_t)screenW * (size_t)screenH;
    int dim = constrain((int)settings.bgDimPct, 0, 92);
    if (dim == 0) {
        memcpy(dst, src, totalPx * sizeof(uint16_t));
        return;
    }
    uint32_t keep = (uint32_t)((100 - dim) * 256 / 100);
    for (size_t i = 0; i < totalPx; ++i) {
        uint32_t px = src[i];
        uint32_t r  = (((px >> 11) & 0x1F) * keep) >> 8;
        uint32_t g  = (((px >> 5)  & 0x3F) * keep) >> 8;
        uint32_t b  = (( px        & 0x1F) * keep) >> 8;
        dst[i] = (uint16_t)((r << 11) | (g << 5) | b);
    }
}

static bool decodeImageBufferToBg(const uint8_t* buf, size_t len) {
    if (!buf || len < 16) return false;
    bgOrigTile.updateRotation();
    bgReadyTile.updateRotation();
    bgOrigTile.cv.fillScreen(toRGB565(settings.bgCol));

    bool ok = false;
    if (buf[0] == 0xFF && buf[1] == 0xD8) {
        ok = bgOrigTile.cv.drawJpg(buf, (uint32_t)len, 0, 0, screenW, screenH);
    } else if (buf[0] == 0x89 && buf[1] == 'P' && buf[2] == 'N' && buf[3] == 'G') {
        ok = bgOrigTile.cv.drawPng(buf, (uint32_t)len, 0, 0, screenW, screenH);
    } else if (buf[0] == 'B' && buf[1] == 'M') {
        ok = bgOrigTile.cv.drawBmp(buf, (uint32_t)len, 0, 0, screenW, screenH);
    }
    if (ok) {
        rebuildDimmedBackground();
    }
    return ok;
}

static bool loadBgFromLittleFS() {
    if (!littleFsMounted || !LittleFS.exists(BG_IMG_PATH)) {
        hasBgImageFile   = false;
        bgImageFileBytes = 0;
        return false;
    }
    File f = LittleFS.open(BG_IMG_PATH, "r");
    if (!f) {
        hasBgImageFile = false;
        return false;
    }
    size_t sz = f.size();
    if (sz < 16 || sz > MAX_BG_UPLOAD_BYTES) {
        f.close();
        hasBgImageFile = false;
        return false;
    }
    uint8_t* tmp = (uint8_t*)heap_caps_malloc(sz, MALLOC_CAP_SPIRAM);
    if (!tmp) {
        f.close();
        return false;
    }
    size_t rd = f.read(tmp, sz);
    f.close();

    bool ok = (rd == sz) && decodeImageBufferToBg(tmp, sz);
    heap_caps_free(tmp);
    hasBgImageFile   = ok;
    bgImageFileBytes = ok ? sz : 0;
    return ok;
}

// Copy exact aligned sub-rectangle of dimmed background photo into a FastTile
static void copyBgRectToTile(FastTile& tile, int lx, int ly) {
    uint16_t* bgBuf   = (uint16_t*)bgReadyTile.cv.getBuffer();
    uint16_t* tileBuf = (uint16_t*)tile.cv.getBuffer();
    if (!bgBuf || !tileBuf) return;

    int nx, ny, rawW, rawH;
    tile.getNativeBox(lx, ly, nx, ny, rawW, rawH);
    const int bgRawW = nativePortrait ? 720 : 1280;
    const int bgRawH = nativePortrait ? 1280 : 720;

    for (int row = 0; row < rawH; ++row) {
        int by = ny + row;
        if (by < 0 || by >= bgRawH) continue;
        int bx = max(0, nx);
        int copyW = min(rawW, bgRawW - bx);
        if (copyW > 0) {
            memcpy(&tileBuf[row * rawW + (bx - nx)], &bgBuf[by * bgRawW + bx], copyW * sizeof(uint16_t));
        }
    }
}

// Darken a logical sub-rectangle inside a FastTile for frosted smoked-glass pills/buttons
static void darkenLogicalRectInTile(FastTile& tile, int rx, int ry, int rw, int rh, uint32_t keep256) {
    uint16_t* tileBuf = (uint16_t*)tile.cv.getBuffer();
    if (!tileBuf) return;

    int tileRawW = nativePortrait ? tile.lh : tile.lw;
    int tileRawH = nativePortrait ? tile.lw : tile.lh;
    int sx, sy, sw, sh;
    if (nativePortrait) {
        sx = (logicalRot == 1) ? (tile.lh - (ry + rh)) : ry;
        sy = (logicalRot == 1) ? rx : (tile.lw - (rx + rw));
        sw = rh;
        sh = rw;
    } else {
        sx = (logicalRot == 2) ? (tile.lw - (rx + rw)) : rx;
        sy = (logicalRot == 2) ? (tile.lh - (ry + rh)) : ry;
        sw = rw;
        sh = rh;
    }
    int x0 = constrain(sx, 0, tileRawW);
    int x1 = constrain(sx + sw, 0, tileRawW);
    int y0 = constrain(sy, 0, tileRawH);
    int y1 = constrain(sy + sh, 0, tileRawH);

    for (int row = y0; row < y1; ++row) {
        uint16_t* p = &tileBuf[row * tileRawW];
        for (int col = x0; col < x1; ++col) {
            uint32_t px = p[col];
            uint32_t r  = (((px >> 11) & 0x1F) * keep256) >> 8;
            uint32_t g  = (((px >> 5)  & 0x3F) * keep256) >> 8;
            uint32_t b  = (( px        & 0x1F) * keep256) >> 8;
            p[col] = (uint16_t)((r << 11) | (g << 5) | b);
        }
    }
}

// Premultiplied-alpha neon glow & digit compositor over dimmed background photo (~0.45 ms/digit!)
static void compositeGlowTileOverBg(FastTile& tile, int lx, int ly) {
    uint16_t* bgBuf   = (uint16_t*)bgReadyTile.cv.getBuffer();
    uint16_t* tileBuf = (uint16_t*)tile.cv.getBuffer();
    if (!bgBuf || !tileBuf) return;

    int nx, ny, rawW, rawH;
    tile.getNativeBox(lx, ly, nx, ny, rawW, rawH);
    const int bgRawW = nativePortrait ? 720 : 1280;
    const int bgRawH = nativePortrait ? 1280 : 720;

    for (int row = 0; row < rawH; ++row) {
        int by = ny + row;
        if (by < 0 || by >= bgRawH) continue;
        uint16_t* tRow = &tileBuf[row * rawW];
        const uint16_t* bRow = &bgBuf[by * bgRawW + nx];
        for (int col = 0; col < rawW; ++col) {
            uint16_t fg = tRow[col];
            if (fg == 0) {
                tRow[col] = bRow[col];
            } else {
                uint32_t fr  = (fg >> 11) & 0x1F;
                uint32_t fg6 = (fg >> 5)  & 0x3F;
                uint32_t fb  =  fg        & 0x1F;
                uint32_t maxC = fr << 1;
                if (fg6 > maxC) maxC = fg6;
                if ((fb << 1) > maxC) maxC = (fb << 1);

                if (maxC < 34) {
                    uint32_t alpha = (maxC * 64u) / 34u;
                    uint32_t inv   = 64u - alpha;
                    uint32_t bg    = bRow[col];
                    uint32_t or5   = fr  + ((((bg >> 11) & 0x1F) * inv) >> 6);
                    uint32_t og6   = fg6 + ((((bg >> 5)  & 0x3F) * inv) >> 6);
                    uint32_t ob5   = fb  + ((( bg        & 0x1F) * inv) >> 6);
                    if (or5 > 31) or5 = 31;
                    if (og6 > 63) og6 = 63;
                    if (ob5 > 31) ob5 = 31;
                    tRow[col] = (uint16_t)((or5 << 11) | (og6 << 5) | ob5);
                }
            }
        }
    }
}

// Render pre-baked 3D Liquid Glass optical maps directly into a native-order FastTile
static void renderTileWithLiquidGlass(
    FastTile& tile, int lx, int ly,
    const LiquidGlass::GlassPx* mapA, const LiquidGlass::GlassPx* mapB,
    float blend01, const ClockRGB& fg, bool overPhoto, uint8_t pulseAlpha255 = 255
) {
    int nx, ny, rawW, rawH;
    tile.getNativeBox(lx, ly, nx, ny, rawW, rawH);
    const uint16_t* bgBuf = overPhoto ? (const uint16_t*)bgReadyTile.cv.getBuffer() : nullptr;
    const int bgRawW = nativePortrait ? 720 : 1280;
    const int bgRawH = nativePortrait ? 1280 : 720;
    int blend256 = constrain((int)lroundf(blend01 * 256.0f), 0, 256);

    LiquidGlass::renderGlassMapsToBuffer(
        (uint16_t*)tile.cv.getBuffer(),
        nx, ny, rawW, rawH,
        bgBuf, bgRawW, bgRawH, overPhoto,
        mapA, mapB, blend256,
        fg, settings.bgCol,
        settings.glowPct, pulseAlpha255
    );
}

static void applyDisplayRotation() {
    uint8_t prevRot = logicalRot;
    if (nativePortrait) {
        logicalRot = settings.flipScreen ? 3 : 1;
    } else {
        logicalRot = settings.flipScreen ? 2 : 0;
    }
    // Keep M5.Display at native rotation 0 so every FastTile pushSprite uses linear row memcpy!
    M5.Display.setRotation(0);
    topBarTile.updateRotation();
    dockTile.updateRotation();
    digit6Tile.updateRotation();
    digit4Tile.updateRotation();
    colon6Tile.updateRotation();
    colon4Tile.updateRotation();
    ampmTile.updateRotation();
    modalTile.updateRotation();
    bgOrigTile.updateRotation();
    bgReadyTile.updateRotation();
    if (prevRot != logicalRot && hasBgImageFile) {
        loadBgFromLittleFS();
    }
    markAllVisualsDirty(true);
}

static void refreshCachedNetworkState(bool forceNow = false) {
    uint32_t nowMs = millis();
    if (!forceNow && (nowMs - lastNetCacheMs < 500)) return;
    lastNetCacheMs = nowMs;

    bool ok = (WiFi.status() == WL_CONNECTED);
    String ip = ok ? WiFi.localIP().toString() : String("");
    String ssid = ok ? WiFi.SSID() : String("");
    int rssi = ok ? WiFi.RSSI() : 0;

    if (ok != cachedWifiOk || ip != cachedLocalIp || ssid != cachedWifiSsid) {
        cachedWifiOk   = ok;
        cachedLocalIp  = ip;
        cachedWifiSsid = ssid;
        topBarDirty    = true;
        dockDirty      = true;
        modalDirty     = true;
    }
    cachedWifiRssi = rssi;
}

static void refreshCachedBatteryState(bool forceNow = false) {
    uint32_t nowMs = millis();
    if (!forceNow && (nowMs - lastBatCacheMs < 15000)) return;
    lastBatCacheMs = nowMs;

    int32_t b = M5.Power.getBatteryLevel();
    if (b != cachedBatPct) {
        cachedBatPct = b;
        topBarDirty  = true;
    }
}

static void startNtpSync() {
    applyTimezone();
    configTzTime(settings.tzPosix.c_str(), "pool.ntp.org", "time.nist.gov", "time.google.com");
    ntpConfigured = true;
}

static void enableCaptiveAp(bool enable) {
    apEnabled = enable;
    if (apEnabled) {
        if (cachedWifiOk || staConnecting) {
            WiFi.mode(WIFI_AP_STA);
        } else {
            WiFi.mode(WIFI_AP);
        }
        WiFi.softAPConfig(AP_IP, AP_IP, AP_NETMASK, IPAddress(192, 168, 4, 2), AP_IP);
        WiFi.softAP(AP_SSID);
        dnsServer.setErrorReplyCode(DNSReplyCode::NoError);
        dnsServer.start(DNS_PORT, "*", AP_IP);
    } else {
        dnsServer.stop();
        WiFi.softAPdisconnect(true);
        WiFi.mode(WIFI_STA);
    }
    topBarDirty = true;
    dockDirty   = true;
    modalDirty  = true;
}

static void beginStaConnection() {
    if (settings.wifiSsid.isEmpty()) return;

    if (apEnabled) {
        WiFi.mode(WIFI_AP_STA);
        WiFi.softAPConfig(AP_IP, AP_IP, AP_NETMASK, IPAddress(192, 168, 4, 2), AP_IP);
        WiFi.softAP(AP_SSID);
        dnsServer.setErrorReplyCode(DNSReplyCode::NoError);
        dnsServer.start(DNS_PORT, "*", AP_IP);
    } else {
        WiFi.mode(WIFI_STA);
    }

    WiFi.setAutoReconnect(true);
    if (settings.wifiPass.isEmpty()) {
        WiFi.begin(settings.wifiSsid.c_str());
    } else {
        WiFi.begin(settings.wifiSsid.c_str(), settings.wifiPass.c_str());
    }
    staConnecting   = true;
    staStartMs      = millis();
    lastAutoRetryMs = millis();
    ntpConfigured   = false;
    topBarDirty     = true;
    dockDirty       = true;
    modalDirty      = true;
}

static String jsonEscape(const String& s) {
    String out;
    out.reserve(s.length() + 8);
    for (size_t i = 0; i < s.length(); ++i) {
        char c = s[i];
        if (c == '\"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "";
        else if ((uint8_t)c >= 0x20) out += c;
    }
    return out;
}

static void sendPortalPage() {
    server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
    server.sendHeader("Pragma", "no-cache");
    server.sendHeader("Expires", "-1");
    server.send_P(200, "text/html; charset=utf-8", PORTAL_HTML);
}

static void handleCaptiveRedirect() {
    String target = "http://";
    if (cachedWifiOk && server.client().localIP().toString() == cachedLocalIp) {
        target += cachedLocalIp;
    } else {
        target += AP_IP.toString();
    }
    target += "/";
    server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
    server.sendHeader("Location", target, true);
    server.send(302, "text/plain", "Redirecting to Tab5 Clock Portal");
}

static void setupWebRoutes() {
    server.on("/", HTTP_GET, sendPortalPage);

    // Captive Portal OS detection endpoints (iOS, macOS, Android, Windows, Linux)
    server.on("/hotspot-detect.html", HTTP_GET, handleCaptiveRedirect);
    server.on("/library/test/success.html", HTTP_GET, handleCaptiveRedirect);
    server.on("/generate_204", HTTP_GET, handleCaptiveRedirect);
    server.on("/gen_204", HTTP_GET, handleCaptiveRedirect);
    server.on("/connecttest.txt", HTTP_GET, handleCaptiveRedirect);
    server.on("/ncsi.txt", HTTP_GET, handleCaptiveRedirect);
    server.on("/redirect", HTTP_GET, handleCaptiveRedirect);
    server.on("/canonical.html", HTTP_GET, handleCaptiveRedirect);
    server.on("/success.txt", HTTP_GET, handleCaptiveRedirect);
    server.on("/favicon.ico", HTTP_GET, []() { server.send(204); });

    // GET /api/state
    server.on("/api/state", HTTP_GET, []() {
        time_t now = time(nullptr);
        struct tm ti = {};
        localtime_r(&now, &ti);

        int dispHr = ti.tm_hour;
        if (!settings.use24h) {
            dispHr = dispHr % 12;
            if (dispHr == 0) dispHr = 12;
        }
        char hrBuf[8], mnBuf[8], scBuf[8], dateBuf[48];
        snprintf(hrBuf, sizeof(hrBuf), settings.use24h ? "%02d" : "%2d", dispHr);
        snprintf(mnBuf, sizeof(mnBuf), "%02d", ti.tm_min);
        snprintf(scBuf, sizeof(scBuf), "%02d", ti.tm_sec);
        if (ti.tm_year >= 124) {
            strftime(dateBuf, sizeof(dateBuf), "%A, %b %d", &ti);
        } else {
            snprintf(dateBuf, sizeof(dateBuf), "WAITING FOR WIFI TIME SYNC");
        }

        String json = "{";
        auto addCol = [&](const char* key, const ClockRGB& c) {
            json += "\""; json += key; json += "\":[";
            json += String(c.r) + "," + String(c.g) + "," + String(c.b) + "],";
        };
        addCol("hr", settings.hourCol);
        addCol("mn", settings.minCol);
        addCol("sc", settings.secCol);
        addCol("cl", settings.colonCol);
        addCol("dt", settings.dateCol);
        addCol("bg", settings.bgCol);

        json += "\"bright\":" + String(settings.brightness) + ",";
        json += "\"font\":" + String(settings.fontStyle) + ",";
        json += "\"glow\":" + String(settings.glowPct) + ",";
        json += "\"ghost\":" + String(settings.ghostPct) + ",";
        json += "\"rainbow\":" + String(settings.rainbowMode ? "true" : "false") + ",";
        json += "\"rbSpd\":" + String(settings.rainbowSpeed) + ",";
        json += "\"use24h\":" + String(settings.use24h ? "true" : "false") + ",";
        json += "\"showSec\":" + String(settings.showSeconds ? "true" : "false") + ",";
        json += "\"flip\":" + String(settings.flipScreen ? "true" : "false") + ",";
        json += "\"wifiConnected\":" + String(cachedWifiOk ? "true" : "false") + ",";
        json += "\"ssid\":\"" + jsonEscape(cachedWifiSsid) + "\",";
        json += "\"savedSsid\":\"" + jsonEscape(settings.wifiSsid) + "\",";
        json += "\"staIp\":\"" + cachedLocalIp + "\",";
        json += "\"rssi\":" + String(cachedWifiRssi) + ",";
        json += "\"apActive\":" + String(apEnabled ? "true" : "false") + ",";
        json += "\"apSsid\":\"" + String(AP_SSID) + "\",";
        json += "\"apIp\":\"" + AP_IP.toString() + "\",";
        json += "\"ntpSynced\":" + String(ntpSynced ? "true" : "false") + ",";
        json += "\"gt911\":" + String(gt911DirectMode ? "true" : "false") + ",";
        json += "\"hud\":" + String(hudVisible ? "true" : "false") + ",";
        json += "\"hasBgImg\":" + String(hasBgImageFile ? "true" : "false") + ",";
        json += "\"useBgImg\":" + String(settings.useBgImage ? "true" : "false") + ",";
        json += "\"bgDim\":" + String(settings.bgDimPct) + ",";
        json += "\"bgBytes\":" + String((unsigned long)bgImageFileBytes) + ",";
        json += "\"bgVer\":" + String((unsigned long)bgImageVersion) + ",";
        json += "\"almEn\":" + String(settings.alarmEnabled ? "true" : "false") + ",";
        json += "\"almShake\":" + String(settings.shakeToCancel ? "true" : "false") + ",";
        json += "\"imuOk\":" + String(imuAvailable ? "true" : "false") + ",";
        json += "\"almSnd\":" + String(settings.alarmSound) + ",";
        json += "\"almHr\":" + String(settings.alarmHour) + ",";
        json += "\"almMn\":" + String(settings.alarmMin) + ",";
        json += "\"almVol\":" + String(settings.alarmVolume) + ",";
        json += "\"almSnz\":" + String(settings.snoozeMins) + ",";
        json += "\"almRinging\":" + String(alarmRinging ? "true" : "false") + ",";
        json += "\"almSnoozing\":" + String(snoozeActive ? "true" : "false") + ",";
        long snzRem = (snoozeActive && snoozeTargetSec > now) ? (long)(snoozeTargetSec - now) : 0L;
        json += "\"almSnzRem\":" + String(snzRem) + ",";
        json += "\"sirenTest\":" + String(sirenTesting ? "true" : "false") + ",";
        json += "\"tz\":\"" + jsonEscape(settings.tzPosix) + "\",";
        json += "\"dateStr\":\"" + jsonEscape(String(dateBuf)) + "\",";
        json += "\"timeParts\":[\"" + jsonEscape(String(hrBuf)) + "\",\"" + String(mnBuf) + "\",\"" + String(scBuf) + "\"]";
        json += "}";

        server.sendHeader("Cache-Control", "no-store");
        server.send(200, "application/json", json);
    });

    // POST /api/colors (live slider updates + optional NVS save)
    server.on("/api/colors", HTTP_POST, []() {
        ClockRGB oldBg      = settings.bgCol;
        bool oldShowSec     = settings.showSeconds;
        bool oldUse24h      = settings.use24h;
        uint8_t oldFont     = settings.fontStyle;

        auto readCol = [&](const char* prefix, ClockRGB& c) {
            String kr = String(prefix) + "R";
            String kg = String(prefix) + "G";
            String kb = String(prefix) + "B";
            if (server.hasArg(kr)) c.r = (uint8_t)constrain(server.arg(kr).toInt(), 0, 255);
            if (server.hasArg(kg)) c.g = (uint8_t)constrain(server.arg(kg).toInt(), 0, 255);
            if (server.hasArg(kb)) c.b = (uint8_t)constrain(server.arg(kb).toInt(), 0, 255);
        };

        readCol("hr", settings.hourCol);
        readCol("mn", settings.minCol);
        readCol("sc", settings.secCol);
        readCol("cl", settings.colonCol);
        readCol("dt", settings.dateCol);
        readCol("bg", settings.bgCol);

        if (server.hasArg("bright")) {
            settings.brightness = (uint8_t)constrain(server.arg("bright").toInt(), 20, 255);
            M5.Display.setBrightness(settings.brightness);
        }
        if (server.hasArg("font"))    settings.fontStyle    = (uint8_t)constrain(server.arg("font").toInt(), 0, 1);
        if (server.hasArg("glow"))    settings.glowPct      = (uint8_t)constrain(server.arg("glow").toInt(), 0, 100);
        if (server.hasArg("ghost"))   settings.ghostPct     = (uint8_t)constrain(server.arg("ghost").toInt(), 0, 35);
        if (server.hasArg("rainbow")) settings.rainbowMode  = (server.arg("rainbow") == "1");
        if (server.hasArg("rbSpd"))   settings.rainbowSpeed = (uint8_t)constrain(server.arg("rbSpd").toInt(), 1, 100);
        if (server.hasArg("use24h"))  settings.use24h       = (server.arg("use24h") == "1");
        if (server.hasArg("showSec")) settings.showSeconds  = (server.arg("showSec") == "1");

        bool bgChanged = (oldBg.r != settings.bgCol.r || oldBg.g != settings.bgCol.g || oldBg.b != settings.bgCol.b);
        bool layoutChanged = (oldShowSec != settings.showSeconds) || (oldUse24h != settings.use24h) || (oldFont != settings.fontStyle);

        if (server.hasArg("flip")) {
            bool newFlip = (server.arg("flip") == "1");
            if (newFlip != settings.flipScreen) {
                settings.flipScreen = newFlip;
                applyDisplayRotation();
                layoutChanged = true;
            }
        }

        if (server.hasArg("save") && server.arg("save") == "1") {
            configStore.saveVisuals(settings);
        }

        markAllVisualsDirty(bgChanged || layoutChanged);
        server.send(200, "application/json", "{\"ok\":true}");
    });

    // GET /api/scan
    server.on("/api/scan", HTTP_GET, []() {
        int n = WiFi.scanNetworks(false, false);
        String json = "[";
        bool first = true;
        for (int i = 0; i < n; ++i) {
            String ssid = WiFi.SSID(i);
            if (ssid.isEmpty()) continue;
            bool dup = false;
            for (int j = 0; j < i; ++j) {
                if (WiFi.SSID(j) == ssid) { dup = true; break; }
            }
            if (dup) continue;

            if (!first) json += ",";
            first = false;
            bool isOpen = (WiFi.encryptionType(i) == WIFI_AUTH_OPEN);
            json += "{\"ssid\":\"" + jsonEscape(ssid) + "\",";
            json += "\"rssi\":" + String(WiFi.RSSI(i)) + ",";
            json += "\"open\":" + String(isOpen ? "true" : "false") + "}";
        }
        json += "]";
        WiFi.scanDelete();
        server.sendHeader("Cache-Control", "no-store");
        server.send(200, "application/json", json);
    });

    // POST /api/wifi
    server.on("/api/wifi", HTTP_POST, []() {
        if (server.hasArg("ssid")) {
            String newSsid = server.arg("ssid");
            newSsid.trim();
            if (!newSsid.isEmpty()) settings.wifiSsid = newSsid;
        }
        if (server.hasArg("pass")) {
            settings.wifiPass = server.arg("pass");
        }
        if (server.hasArg("tz")) {
            String newTz = server.arg("tz");
            newTz.trim();
            if (!newTz.isEmpty()) {
                settings.tzPosix = newTz;
                applyTimezone();
                markAllVisualsDirty(false);
                if (cachedWifiOk) {
                    startNtpSync();
                }
            }
        }
        configStore.saveWifiAndTz(settings);
        server.send(200, "application/json", "{\"ok\":true}");

        delay(40);
        beginStaConnection();
    });

    // GET /api/bg-image (serves currently uploaded background photo for browser preview)
    server.on("/api/bg-image", HTTP_GET, []() {
        if (!littleFsMounted || !hasBgImageFile || !LittleFS.exists(BG_IMG_PATH)) {
            server.send(404, "text/plain", "No background image");
            return;
        }
        File f = LittleFS.open(BG_IMG_PATH, "r");
        if (!f) {
            server.send(404, "text/plain", "Open failed");
            return;
        }
        uint8_t hdr[4] = {0};
        f.read(hdr, 4);
        f.seek(0);
        const char* mime = "image/jpeg";
        if (hdr[0] == 0x89 && hdr[1] == 'P') mime = "image/png";
        else if (hdr[0] == 'B' && hdr[1] == 'M') mime = "image/bmp";
        server.sendHeader("Cache-Control", "no-cache");
        server.streamFile(f, mime);
        f.close();
    });

    // POST /api/bg-opts (live background dimming slider & enable/disable toggle)
    server.on("/api/bg-opts", HTTP_POST, []() {
        bool changed = false;
        if (server.hasArg("useBgImg")) {
            bool u = (server.arg("useBgImg") == "1");
            if (u != settings.useBgImage) {
                settings.useBgImage = u;
                changed = true;
            }
        }
        if (server.hasArg("bgDim")) {
            uint8_t d = (uint8_t)constrain(server.arg("bgDim").toInt(), 0, 92);
            if (d != settings.bgDimPct) {
                settings.bgDimPct = d;
                if (hasBgImageFile) {
                    rebuildDimmedBackground();
                }
                changed = true;
            }
        }
        if (server.hasArg("save") && server.arg("save") == "1") {
            configStore.saveVisuals(settings);
        }
        if (changed) {
            markAllVisualsDirty(true);
        }
        server.send(200, "application/json", "{\"ok\":true}");
    });

    // POST /api/bg-clear (remove custom background image and revert to solid color)
    server.on("/api/bg-clear", HTTP_POST, []() {
        if (littleFsMounted && LittleFS.exists(BG_IMG_PATH)) {
            LittleFS.remove(BG_IMG_PATH);
        }
        hasBgImageFile      = false;
        bgImageFileBytes    = 0;
        settings.useBgImage = false;
        bgImageVersion++;
        configStore.saveVisuals(settings);
        markAllVisualsDirty(true);
        server.send(200, "application/json", "{\"ok\":true}");
    });

    // POST /api/alarm (set alarm time, armed state, siren volume, snooze minutes)
    server.on("/api/alarm", HTTP_POST, []() {
        bool scheduleChanged = false;
        if (server.hasArg("en")) {
            bool newEn = (server.arg("en") == "1");
            if (newEn != settings.alarmEnabled) {
                settings.alarmEnabled = newEn;
                scheduleChanged = true;
                if (!newEn) {
                    snoozeActive = false;
                    if (alarmRinging) stopRingingAlarm(true);
                }
            }
        }
        if (server.hasArg("hr")) {
            uint8_t h = (uint8_t)(constrain(server.arg("hr").toInt(), 0, 23));
            if (h != settings.alarmHour) {
                settings.alarmHour = h;
                scheduleChanged = true;
            }
        }
        if (server.hasArg("mn")) {
            uint8_t m = (uint8_t)(constrain(server.arg("mn").toInt(), 0, 59));
            if (m != settings.alarmMin) {
                settings.alarmMin = m;
                scheduleChanged = true;
            }
        }
        if (server.hasArg("snd")) {
            uint8_t ns = (uint8_t)constrain(server.arg("snd").toInt(), 0, 1);
            if (ns != settings.alarmSound) {
                settings.alarmSound = ns;
                if (sirenTesting && siren.isActive()) {
                    uint32_t previewMs = (ns == ALM_SOUND_MORSE) ? 16800 : 6500;
                    siren.start(settings.alarmVolume, previewMs, ns);
                }
            }
        }
        if (server.hasArg("vol")) {
            settings.alarmVolume = (uint8_t)constrain(server.arg("vol").toInt(), 20, 255);
            siren.setVolume(settings.alarmVolume);
        }
        if (server.hasArg("snz")) {
            settings.snoozeMins = (uint8_t)constrain(server.arg("snz").toInt(), 1, 30);
        }
        if (server.hasArg("shake")) {
            bool shk = (server.arg("shake") == "1");
            if (shk != settings.shakeToCancel) {
                settings.shakeToCancel = shk;
                if (shk && (alarmRinging || sirenTesting)) {
                    resetShakeDetector(150);
                }
            }
        }
        if (scheduleChanged) {
            lastTriggeredEpochMin = -1;
        }
        if (!server.hasArg("save") || server.arg("save") == "1") {
            if (siren.isActive()) {
                pendingAlarmNvsSave = true;
            } else {
                pendingAlarmNvsSave = false;
                configStore.saveAlarm(settings);
            }
        }
        topBarDirty = true;
        dockDirty   = true;
        modalDirty  = true;
        server.send(200, "application/json", "{\"ok\":true}");
    });

    // POST /api/alarm-action (test air raid siren, stop test, snooze, or stop ringing alarm)
    server.on("/api/alarm-action", HTTP_POST, []() {
        String act = server.arg("action");
        if (act == "test") {
            if (!alarmRinging) {
                sirenTesting = true;
                resetShakeDetector(220);
                modalDirty   = true;
                renderClockFrame();
                uint32_t previewMs = (settings.alarmSound == ALM_SOUND_MORSE) ? 16800 : 6500;
                siren.start(settings.alarmVolume, previewMs, settings.alarmSound);
            }
        } else if (act == "stop_test") {
            sirenTesting = false;
            if (!alarmRinging) {
                siren.stop();
            }
            markAllVisualsDirty(false);
            modalDirty = true;
        } else if (act == "snooze") {
            if (alarmRinging) {
                snoozeRingingAlarm();
            }
        } else if (act == "stop") {
            stopRingingAlarm(true);
        }
        server.send(200, "application/json", "{\"ok\":true}");
    });

    // POST /api/ota (optional over-the-air firmware update via browser/curl)
    server.on(
        "/api/ota",
        HTTP_POST,
        []() {
            server.sendHeader("Connection", "close");
            if (otaUpdateOk) {
                server.send(200, "application/json", "{\"ok\":true}");
                delay(350);
                ESP.restart();
            } else {
                server.send(400, "application/json",
                            String("{\"ok\":false,\"err\":\"") + jsonEscape(otaErrorMsg) + "\"}");
            }
        },
        []() {
            HTTPUpload& up = server.upload();
            if (up.status == UPLOAD_FILE_START) {
                siren.stop();
                otaUpdateOk = false;
                otaErrorMsg = "";
                if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
                    otaErrorMsg = Update.errorString();
                }
            } else if (up.status == UPLOAD_FILE_WRITE) {
                if (otaErrorMsg.isEmpty()) {
                    if (Update.write(up.buf, up.currentSize) != up.currentSize) {
                        otaErrorMsg = Update.errorString();
                    }
                }
            } else if (up.status == UPLOAD_FILE_END) {
                if (otaErrorMsg.isEmpty()) {
                    if (Update.end(true)) {
                        otaUpdateOk = true;
                    } else {
                        otaErrorMsg = Update.errorString();
                    }
                }
            }
        }
    );

    // POST /api/bg-upload (multipart streaming background image upload into PSRAM + LittleFS)
    server.on(
        "/api/bg-upload",
        HTTP_POST,
        []() {
            if (uploadSuccess) {
                server.send(200, "application/json",
                            String("{\"ok\":true,\"bytes\":") + String((unsigned long)bgImageFileBytes) +
                            ",\"ver\":" + String((unsigned long)bgImageVersion) + "}");
            } else {
                server.send(400, "application/json",
                            String("{\"ok\":false,\"err\":\"") + jsonEscape(uploadErrorMsg) + "\"}");
            }
        },
        []() {
            HTTPUpload& up = server.upload();
            if (up.status == UPLOAD_FILE_START) {
                if (uploadPsramBuf) {
                    heap_caps_free(uploadPsramBuf);
                    uploadPsramBuf = nullptr;
                }
                uploadPsramBuf = (uint8_t*)heap_caps_malloc(MAX_BG_UPLOAD_BYTES, MALLOC_CAP_SPIRAM);
                uploadLen      = 0;
                uploadOverflow = (uploadPsramBuf == nullptr);
                uploadSuccess  = false;
                uploadErrorMsg = uploadOverflow ? "Out of PSRAM" : "";
            } else if (up.status == UPLOAD_FILE_WRITE) {
                if (uploadPsramBuf && !uploadOverflow) {
                    if (uploadLen + up.currentSize <= MAX_BG_UPLOAD_BYTES) {
                        memcpy(uploadPsramBuf + uploadLen, up.buf, up.currentSize);
                        uploadLen += up.currentSize;
                    } else {
                        uploadOverflow = true;
                        uploadErrorMsg = "Image file exceeds 1 MB limit";
                    }
                }
            } else if (up.status == UPLOAD_FILE_END) {
                if (uploadPsramBuf && !uploadOverflow && uploadLen >= 32) {
                    if (decodeImageBufferToBg(uploadPsramBuf, uploadLen)) {
                        bool saved = false;
                        if (littleFsMounted) {
                            File f = LittleFS.open(BG_TMP_PATH, "w");
                            if (f) {
                                size_t wr = f.write(uploadPsramBuf, uploadLen);
                                f.close();
                                if (wr == uploadLen) {
                                    if (LittleFS.exists(BG_IMG_PATH)) LittleFS.remove(BG_IMG_PATH);
                                    saved = LittleFS.rename(BG_TMP_PATH, BG_IMG_PATH);
                                }
                            }
                        }
                        hasBgImageFile      = true;
                        bgImageFileBytes    = uploadLen;
                        settings.useBgImage = true;
                        bgImageVersion++;
                        configStore.saveVisuals(settings);
                        markAllVisualsDirty(true);
                        uploadSuccess = true;
                        Serial.printf("Background image uploaded (%u bytes, saved=%d)\n", (unsigned)uploadLen, (int)saved);
                    } else {
                        uploadErrorMsg = "Could not decode image (use JPEG or PNG)";
                    }
                } else if (uploadErrorMsg.isEmpty()) {
                    uploadErrorMsg = "Empty upload";
                }
                if (uploadPsramBuf) {
                    heap_caps_free(uploadPsramBuf);
                    uploadPsramBuf = nullptr;
                }
            } else if (up.status == UPLOAD_FILE_ABORTED) {
                if (uploadPsramBuf) {
                    heap_caps_free(uploadPsramBuf);
                    uploadPsramBuf = nullptr;
                }
                uploadErrorMsg = "Upload aborted";
            }
        }
    );

    server.onNotFound(handleCaptiveRedirect);
    server.begin();
}

static void drawRoundedButtonOn(
    M5Canvas& cv,
    int x, int y, int w, int h,
    const char* label,
    uint16_t bgCol,
    uint16_t borderCol,
    uint16_t textCol,
    bool activeHighlight = false
) {
    cv.fillRoundRect(x, y, w, h, 14, bgCol);
    cv.drawRoundRect(x, y, w, h, 14, activeHighlight ? toRGB565(0, 229, 255) : borderCol);
    if (activeHighlight) {
        cv.drawRoundRect(x + 1, y + 1, w - 2, h - 2, 13, toRGB565(0, 229, 255));
    }
    cv.setFont(&fonts::DejaVu18);
    cv.setTextDatum(middle_center);
    cv.setTextColor(textCol);
    cv.drawString(label, x + w / 2, y + h / 2 + 1);
}

static void renderTopBar(const struct tm& ti, bool timeValid) {
    M5Canvas& cv = topBarTile.cv;
    const bool overPhoto = bgPhotoActive();
    if (overPhoto) {
        copyBgRectToTile(topBarTile, 0, 0);
    } else {
        cv.fillScreen(toRGB565(settings.bgCol));
    }

    char dateStr[64];
    if (timeValid) {
        strftime(dateStr, sizeof(dateStr), "%A, %b %d, %Y", &ti);
        for (char* p = dateStr; *p; ++p) *p = toupper((unsigned char)*p);
    } else {
        snprintf(dateStr, sizeof(dateStr), "CONNECT WIFI TO SYNC CLOCK");
    }

    cv.setFont(&fonts::DejaVu24);
    cv.setTextDatum(middle_left);
    if (overPhoto) {
        cv.setTextColor(0x0000);
        cv.drawString(dateStr, 30, 33);
    }
    cv.setTextColor(toRGB565(settings.dateCol));
    cv.drawString(dateStr, 28, 31);

    // Hide status/settings pills unless screen was touched (or alarm is actively ringing);
    // show AM/PM neatly in top-right corner when in 12-hour mode so full-screen digits fill down to bottom!
    if (!hudVisible && !alarmRinging) {
        if (shakeCancelBannerActive) {
            int bw = 278;
            int bx = screenW - 28 - bw;
            uint16_t okBg  = toRGB565(12, 72, 54);
            uint16_t okBrd = toRGB565(45, 245, 170);
            cv.fillRoundRect(bx, 9, bw, 42, 21, okBg);
            cv.drawRoundRect(bx, 9, bw, 42, 21, okBrd);
            cv.setFont(&fonts::DejaVu18);
            cv.setTextDatum(middle_center);
            cv.setTextColor(toRGB565(200, 255, 230));
            cv.drawString("SHAKE - ALARM CANCELLED", bx + bw / 2, 30);
        } else if (!settings.use24h && timeValid) {
            const char* ampmStr = (ti.tm_hour >= 12) ? "PM" : "AM";
            ClockRGB amCol = (settings.fontStyle == FONT_LIQUID_GLASS)
                ? blendRGB(settings.hourCol, {255, 255, 255}, 125)
                : settings.hourCol;
            cv.setFont(&fonts::DejaVu24);
            cv.setTextDatum(middle_right);
            if (overPhoto) {
                cv.setTextColor(0x0000);
                cv.drawString(ampmStr, screenW - 26, 33);
            }
            cv.setTextColor(toRGB565(amCol));
            cv.drawString(ampmStr, screenW - 28, 31);
        }
        topBarTile.push(0, 0);
        return;
    }

    ClockRGB pillBgRgb     = blendRGB(settings.bgCol, {255, 255, 255}, 22);
    ClockRGB pillBorderRgb = overPhoto ? ClockRGB{120, 155, 200} : blendRGB(settings.bgCol, {255, 255, 255}, 52);
    uint16_t pillBg        = toRGB565(pillBgRgb);
    uint16_t pillBorder    = toRGB565(pillBorderRgb);

    int rightCursor = screenW - 28;
    if (cachedBatPct >= 0 && cachedBatPct <= 100) {
        char batBuf[20];
        snprintf(batBuf, sizeof(batBuf), "BAT %d%%", (int)cachedBatPct);
        int bw = 114;
        int bx = rightCursor - bw;
        if (overPhoto) {
            darkenLogicalRectInTile(topBarTile, bx + 2, 10, bw - 4, 40, 96);
        } else {
            cv.fillRoundRect(bx, 9, bw, 42, 21, pillBg);
        }
        cv.drawRoundRect(bx, 9, bw, 42, 21, pillBorder);
        cv.setFont(&fonts::DejaVu18);
        cv.setTextDatum(middle_center);
        uint16_t batCol = (cachedBatPct <= 15) ? toRGB565(255, 75, 75) : toRGB565(215, 235, 255);
        cv.setTextColor(batCol);
        cv.drawString(batBuf, bx + bw / 2, 30);
        rightCursor = bx - 10;
    }

    // Alarm status pill (tappable to open Alarm Editor!)
    {
        char almTxt[32];
        ClockRGB almDot;
        uint16_t almBorder = pillBorder;
        if (alarmRinging) {
            snprintf(almTxt, sizeof(almTxt), "SIREN RINGING!");
            almDot    = {255, 45, 55};
            almBorder = toRGB565(255, 65, 65);
        } else if (snoozeActive) {
            struct tm snzTm = {};
            localtime_r(&snoozeTargetSec, &snzTm);
            char tStr[16];
            formatAlarmTimeText((uint8_t)snzTm.tm_hour, (uint8_t)snzTm.tm_min, settings.use24h, tStr, sizeof(tStr), false);
            snprintf(almTxt, sizeof(almTxt), "SNZ %s", tStr);
            almDot    = {255, 190, 20};
            almBorder = toRGB565(255, 190, 40);
        } else if (settings.alarmEnabled) {
            char tStr[16];
            formatAlarmTimeText(settings.alarmHour, settings.alarmMin, settings.use24h, tStr, sizeof(tStr), false);
            snprintf(almTxt, sizeof(almTxt), "ALM %s", tStr);
            almDot    = {30, 235, 155};
            almBorder = toRGB565(30, 200, 145);
        } else {
            snprintf(almTxt, sizeof(almTxt), "ALARM OFF");
            almDot    = {110, 130, 160};
        }
        int aw = 198;
        int ax = rightCursor - aw;
        dynTopAlmPill = {ax, 6, aw, 48};
        if (overPhoto) {
            darkenLogicalRectInTile(topBarTile, ax + 2, 10, aw - 4, 40, 96);
        } else {
            cv.fillRoundRect(ax, 9, aw, 42, 21, pillBg);
        }
        cv.drawRoundRect(ax, 9, aw, 42, 21, almBorder);
        cv.fillCircle(ax + 20, 30, 6, toRGB565(almDot));
        cv.setFont(&fonts::DejaVu18);
        cv.setTextDatum(middle_left);
        cv.setTextColor((settings.alarmEnabled || snoozeActive) ? toRGB565(240, 250, 255) : toRGB565(175, 195, 220));
        cv.drawString(almTxt, ax + 34, 31);
        rightCursor = ax - 10;
    }

    String netBadge;
    ClockRGB dotCol;
    if (cachedWifiOk && ntpSynced) {
        netBadge = "WIFI - NTP SYNCED";
        dotCol   = {30, 235, 155};
    } else if (cachedWifiOk) {
        netBadge = "WIFI - SYNCING NTP";
        dotCol   = {0, 215, 255};
    } else if (staConnecting) {
        netBadge = "CONNECTING WIFI...";
        dotCol   = {80, 180, 255};
    } else {
        netBadge = "SETUP AP ACTIVE";
        dotCol   = {255, 184, 0};
    }
    int nw = 238;
    int nx = rightCursor - nw;
    dynTopNetPill = {nx, 6, nw, 48};
    if (overPhoto) {
        darkenLogicalRectInTile(topBarTile, nx + 2, 10, nw - 4, 40, 96);
    } else {
        cv.fillRoundRect(nx, 9, nw, 42, 21, pillBg);
    }
    cv.drawRoundRect(nx, 9, nw, 42, 21, pillBorder);
    cv.fillCircle(nx + 20, 30, 6, toRGB565(dotCol));
    cv.setFont(&fonts::DejaVu18);
    cv.setTextDatum(middle_left);
    cv.setTextColor(toRGB565(230, 242, 255));
    cv.drawString(netBadge, nx + 34, 31);

    topBarTile.push(0, 0);
}

static void renderBottomDock(bool flashActive) {
    static constexpr int DOCK_Y = 640;
    M5Canvas& cv = dockTile.cv;
    const bool overPhoto = bgPhotoActive();
    if (overPhoto) {
        copyBgRectToTile(dockTile, 0, DOCK_Y);
    } else {
        cv.fillScreen(toRGB565(settings.bgCol));
    }

    // Hide bottom settings/buttons dock unless screen was recently touched
    if (!hudVisible) {
        dockTile.push(0, DOCK_Y);
        return;
    }

    String portalHint;
    if (cachedWifiOk) {
        portalHint = "Portal: http://" + cachedLocalIp;
    } else if (apEnabled) {
        portalHint = String("Join \"") + AP_SSID + "\" (192.168.4.1)";
    } else {
        portalHint = "Wi-Fi & Color Portal Info";
    }

    uint16_t dockBg     = toRGB565(blendRGB(settings.bgCol, {255, 255, 255}, 20));
    uint16_t dockBorder = overPhoto ? toRGB565(115, 150, 195) : toRGB565(blendRGB(settings.bgCol, {255, 255, 255}, 50));
    uint16_t dockTxt    = toRGB565(225, 238, 255);

    auto drawDockBtn = [&](const TouchRect& b, const char* lbl, uint16_t txtCol, bool active) {
        int rx = b.x;
        int ry = b.y - DOCK_Y;
        if (overPhoto) {
            darkenLogicalRectInTile(dockTile, rx + 2, ry + 2, b.w - 4, b.h - 4, 88);
            uint16_t bc = active ? toRGB565(0, 229, 255) : dockBorder;
            cv.drawRoundRect(rx, ry, b.w, b.h, 14, bc);
            if (active) cv.drawRoundRect(rx + 1, ry + 1, b.w - 2, b.h - 2, 13, bc);
            cv.setFont(&fonts::DejaVu18);
            cv.setTextDatum(middle_center);
            cv.setTextColor(txtCol);
            cv.drawString(lbl, rx + b.w / 2, ry + b.h / 2 + 1);
        } else {
            drawRoundedButtonOn(cv, rx, ry, b.w, b.h, lbl, dockBg, dockBorder, txtCol, active);
        }
    };

    char almDockLbl[24];
    uint16_t almDockCol = dockTxt;
    if (alarmRinging) {
        snprintf(almDockLbl, sizeof(almDockLbl), "SIREN!!");
        almDockCol = toRGB565(255, 70, 70);
    } else if (snoozeActive) {
        snprintf(almDockLbl, sizeof(almDockLbl), "SNOOZED");
        almDockCol = toRGB565(255, 200, 50);
    } else if (settings.alarmEnabled) {
        char tStr[14];
        formatAlarmTimeText(settings.alarmHour, settings.alarmMin, settings.use24h, tStr, sizeof(tStr), true);
        snprintf(almDockLbl, sizeof(almDockLbl), "ALM %s", tStr);
        almDockCol = toRGB565(50, 245, 170);
    } else {
        snprintf(almDockLbl, sizeof(almDockLbl), "ALARM");
    }

    const bool isGlass = (settings.fontStyle == FONT_LIQUID_GLASS);
    drawDockBtn(BTN_PORTAL, portalHint.c_str(), toRGB565(150, 235, 255), !cachedWifiOk || (flashActive && BTN_PORTAL.contains(lastTapX, lastTapY)));
    drawDockBtn(BTN_ALARM,  almDockLbl, almDockCol, settings.alarmEnabled || snoozeActive || (flashActive && BTN_ALARM.contains(lastTapX, lastTapY)));
    drawDockBtn(BTN_FONT,   isGlass ? "FONT: GLASS" : "FONT: 7-SEG", isGlass ? toRGB565(155, 245, 255) : dockTxt, isGlass || (flashActive && BTN_FONT.contains(lastTapX, lastTapY)));
    drawDockBtn(BTN_24H,    settings.use24h ? "24-HOUR" : "12-HOUR", dockTxt, flashActive && BTN_24H.contains(lastTapX, lastTapY));
    drawDockBtn(BTN_SEC,    settings.showSeconds ? "SEC: ON" : "SEC: OFF", dockTxt, flashActive && BTN_SEC.contains(lastTapX, lastTapY));
    drawDockBtn(BTN_THEME,  "THEME", dockTxt, flashActive && BTN_THEME.contains(lastTapX, lastTapY));
    drawDockBtn(BTN_FLIP,   "FLIP 180", dockTxt, flashActive && BTN_FLIP.contains(lastTapX, lastTapY));

    dockTile.push(0, DOCK_Y);
}

static void renderPortalOverlayModal() {
    static constexpr int OX = 182;
    static constexpr int OY = 112;
    static constexpr int OW = 916;
    M5Canvas& cv = modalTile.cv;

    if (bgPhotoActive()) {
        copyBgRectToTile(modalTile, OX, OY);
    } else {
        cv.fillScreen(toRGB565(settings.bgCol));
    }
    ClockRGB modalBg = blendRGB(settings.bgCol, {18, 26, 48}, 235);
    uint16_t card565 = toRGB565(modalBg);
    uint16_t border565 = toRGB565(0, 215, 255);

    int mx = 190 - OX, my = 120 - OY, mw = 900, mh = 450;
    cv.fillRoundRect(mx - 6, my - 6, mw + 12, mh + 12, 26, toRGB565(blendRGB(settings.bgCol, {0, 0, 0}, 190)));
    cv.fillRoundRect(mx, my, mw, mh, 22, card565);
    cv.drawRoundRect(mx, my, mw, mh, 22, border565);
    cv.drawRoundRect(mx + 1, my + 1, mw - 2, mh - 2, 21, border565);

    int midX = OW / 2;
    cv.setTextDatum(top_center);
    cv.setFont(&fonts::DejaVu24);
    cv.setTextColor(toRGB565(0, 229, 255));
    cv.drawString("WI-FI & COLOR SLIDERS WEB PORTAL", midX, my + 28);

    cv.setFont(&fonts::DejaVu18);
    cv.setTextColor(toRGB565(225, 236, 255));

    int yLine = my + 86;
    if (apEnabled) {
        String step1 = String("1. Captive Portal Wi-Fi Station:  Join \"") + AP_SSID + "\"  (Open)";
        cv.drawString(step1, midX, yLine);
        yLine += 38;
        cv.setTextColor(toRGB565(255, 200, 60));
        cv.drawString("2. Portal pops up automatically, or open:  http://192.168.4.1", midX, yLine);
        yLine += 46;
    } else {
        cv.setTextColor(toRGB565(170, 190, 220));
        cv.drawString("Captive Portal AP Station is currently turned OFF.", midX, yLine + 16);
        yLine += 70;
    }

    if (cachedWifiOk) {
        cv.setTextColor(toRGB565(40, 240, 160));
        String lan1 = "Connected to Home Wi-Fi:  " + cachedWifiSsid + "  (" + String(cachedWifiRssi) + " dBm)";
        cv.drawString(lan1, midX, yLine);
        yLine += 38;
        cv.setFont(&fonts::DejaVu24);
        cv.setTextColor(toRGB565(255, 255, 255));
        String lan2 = "LAN Web Sliders:  http://" + cachedLocalIp + "   or   http://tab5clock.local";
        cv.drawString(lan2, midX, yLine);
    } else if (staConnecting) {
        cv.setTextColor(toRGB565(120, 210, 255));
        cv.drawString("Connecting to \"" + settings.wifiSsid + "\"...", midX, yLine + 12);
    } else {
        cv.setTextColor(toRGB565(255, 145, 110));
        cv.drawString("Home Wi-Fi not connected yet - set up Wi-Fi in the portal above.", midX, yLine + 12);
    }

    uint16_t btnBg     = toRGB565(28, 42, 74);
    uint16_t btnBorder = toRGB565(85, 120, 175);
    drawRoundedButtonOn(
        cv,
        MODAL_AP_TOGGLE.x - OX, MODAL_AP_TOGGLE.y - OY, MODAL_AP_TOGGLE.w, MODAL_AP_TOGGLE.h,
        apEnabled ? "Setup AP: ON" : "Setup AP: OFF",
        btnBg, btnBorder,
        apEnabled ? toRGB565(40, 240, 160) : toRGB565(200, 210, 230),
        apEnabled
    );
    drawRoundedButtonOn(
        cv,
        MODAL_CLOSE.x - OX, MODAL_CLOSE.y - OY, MODAL_CLOSE.w, MODAL_CLOSE.h,
        "Close", toRGB565(0, 130, 215), toRGB565(0, 229, 255), TFT_WHITE, false
    );

    modalTile.push(OX, OY);
}

static void renderAlarmEditorModal() {
    static constexpr int OX = 182;
    static constexpr int OY = 112;
    static constexpr int OW = 916;
    M5Canvas& cv = modalTile.cv;

    if (bgPhotoActive()) {
        copyBgRectToTile(modalTile, OX, OY);
    } else {
        cv.fillScreen(toRGB565(settings.bgCol));
    }

    ClockRGB cardRgb   = {16, 23, 44};
    uint16_t card565   = toRGB565(cardRgb);
    uint16_t border565 = settings.alarmEnabled ? toRGB565(40, 240, 165) : toRGB565(0, 210, 255);

    int mx = 190 - OX, my = 120 - OY, mw = 900, mh = 450;
    cv.fillRoundRect(mx - 6, my - 6, mw + 12, mh + 12, 26, toRGB565(4, 6, 14));
    cv.fillRoundRect(mx, my, mw, mh, 22, card565);
    cv.drawRoundRect(mx, my, mw, mh, 22, border565);
    cv.drawRoundRect(mx + 1, my + 1, mw - 2, mh - 2, 21, border565);

    const bool isMorse = (settings.alarmSound == ALM_SOUND_MORSE);
    cv.setTextDatum(top_center);
    cv.setFont(&fonts::DejaVu24);
    cv.setTextColor(settings.alarmEnabled ? toRGB565(50, 245, 175) : toRGB565(0, 229, 255));
    cv.drawString(isMorse ? "SET ALARM - MORSE 10WPM (1170HZ)" : "SET ALARM - AIR RAID SIREN", OW / 2, my + 20);

    uint16_t stepBg     = toRGB565(30, 44, 78);
    uint16_t stepBorder = toRGB565(90, 130, 190);

    auto drawModalBtn = [&](const TouchRect& r, const char* lbl, uint16_t bg, uint16_t brd, uint16_t txt, bool hi = false) {
        drawRoundedButtonOn(cv, r.x - OX, r.y - OY, r.w, r.h, lbl, bg, brd, txt, hi);
    };

    // Top row (+) stepper buttons
    drawModalBtn(ALM_HR_UP,  "HOUR +",  stepBg, stepBorder, TFT_WHITE);
    drawModalBtn(ALM_M10_UP, "+10 MIN", stepBg, stepBorder, TFT_WHITE);
    drawModalBtn(ALM_M1_UP,  "+1 MIN",  stepBg, stepBorder, TFT_WHITE);

    bool isPm = (settings.alarmHour >= 12);
    if (!settings.use24h) {
        drawModalBtn(ALM_AMPM_BTN, isPm ? "PM (Tap)" : "AM (Tap)", stepBg, stepBorder, toRGB565(255, 215, 90));
    } else {
        drawModalBtn(ALM_AMPM_BTN, "24H MODE", toRGB565(20, 30, 52), toRGB565(60, 80, 120), toRGB565(140, 165, 205));
    }

    // Large Armed ON/OFF toggle
    drawModalBtn(
        ALM_ARM_BTN,
        settings.alarmEnabled ? "ALARM: ON" : "ALARM: OFF",
        settings.alarmEnabled ? toRGB565(16, 98, 70) : toRGB565(42, 30, 46),
        settings.alarmEnabled ? toRGB565(45, 245, 170) : toRGB565(140, 95, 120),
        settings.alarmEnabled ? toRGB565(190, 255, 225) : toRGB565(225, 185, 200),
        settings.alarmEnabled
    );

    // Vector 7-segment Alarm Time digits right between the [+] and [-] steppers!
    int dispHr = settings.alarmHour;
    if (!settings.use24h) {
        dispHr = dispHr % 12;
        if (dispHr == 0) dispHr = 12;
    }
    int ah1 = dispHr / 10;
    int ah2 = dispHr % 10;
    if (!settings.use24h && ah1 == 0) ah1 = -1;
    int am1 = settings.alarmMin / 10;
    int am2 = settings.alarmMin % 10;

    ClockRGB digHrCol = settings.alarmEnabled ? ClockRGB{0, 235, 255} : ClockRGB{120, 155, 195};
    ClockRGB digMnCol = settings.alarmEnabled ? ClockRGB{255, 65, 150} : ClockRGB{135, 150, 185};
    ClockRGB digClCol = settings.alarmEnabled ? ClockRGB{255, 195, 30} : ClockRGB{120, 140, 170};

    const float dw = 54.0f, dh = 96.0f;
    const float dy = (float)(256 - OY);
    SevenSeg::drawDigit(cv, ah1, (float)(254 - OX), dy, dw, dh, digHrCol, cardRgb, 40, 10);
    SevenSeg::drawDigit(cv, ah2, (float)(324 - OX), dy, dw, dh, digHrCol, cardRgb, 40, 10);
    SevenSeg::drawColon(cv, (float)(408 - OX), dy, dh, 5.0f, digClCol, cardRgb, 40, 245);
    SevenSeg::drawDigit(cv, am1, (float)(464 - OX), dy, dw, dh, digMnCol, cardRgb, 40, 10);
    SevenSeg::drawDigit(cv, am2, (float)(596 - OX), dy, dw, dh, digMnCol, cardRgb, 40, 10);

    if (!settings.use24h) {
        cv.setFont(&fonts::DejaVu24);
        cv.setTextDatum(middle_center);
        cv.setTextColor(toRGB565(255, 215, 90));
        cv.drawString(isPm ? "PM" : "AM", 785 - OX, 304 - OY);
    }

    // Volume label above VOL - / VOL +
    char volLbl[32];
    int volPct = constrain((int)lroundf(settings.alarmVolume * 100.0f / 255.0f), 8, 100);
    snprintf(volLbl, sizeof(volLbl), "ALARM VOL: %d%%", volPct);
    cv.setFont(&fonts::DejaVu18);
    cv.setTextDatum(middle_center);
    cv.setTextColor(toRGB565(190, 220, 255));
    cv.drawString(volLbl, 885 - OX, 336 - OY);

    // Bottom row (-) stepper & volume buttons
    drawModalBtn(ALM_HR_DN,  "HOUR -",  stepBg, stepBorder, TFT_WHITE);
    drawModalBtn(ALM_M10_DN, "-10 MIN", stepBg, stepBorder, TFT_WHITE);
    drawModalBtn(ALM_M1_DN,  "-1 MIN",  stepBg, stepBorder, TFT_WHITE);
    drawModalBtn(ALM_VOL_DN, "VOL -",   stepBg, stepBorder, TFT_WHITE);
    drawModalBtn(ALM_VOL_UP, "VOL +",   stepBg, stepBorder, TFT_WHITE);

    if (snoozeActive) {
        cv.setFont(&fonts::DejaVu18);
        cv.setTextDatum(middle_center);
        cv.setTextColor(toRGB565(255, 200, 60));
        cv.drawString("Snooze is active - toggling ALARM OFF cancels snooze", OW / 2, 448 - OY);
    }

    // Action row: Sound Type, IMU Shake-to-Cancel, Test Sound, & Save/Close
    const bool shkOn = settings.shakeToCancel && imuAvailable;
    drawModalBtn(
        ALM_SOUND_BTN,
        isMorse ? "SND: MORSE 1170" : "SND: AIR RAID",
        isMorse ? toRGB565(24, 68, 92) : toRGB565(58, 34, 52),
        isMorse ? toRGB565(65, 225, 255) : toRGB565(255, 150, 95),
        isMorse ? toRGB565(180, 248, 255) : toRGB565(255, 220, 190),
        isMorse
    );
    drawModalBtn(
        ALM_SHAKE_BTN,
        !imuAvailable ? "IMU: N/A" : (settings.shakeToCancel ? "SHAKE: ON" : "SHAKE: OFF"),
        shkOn ? toRGB565(16, 78, 60) : toRGB565(34, 38, 56),
        shkOn ? toRGB565(45, 240, 170) : toRGB565(105, 120, 155),
        shkOn ? toRGB565(195, 255, 228) : toRGB565(190, 205, 225),
        shkOn
    );
    drawModalBtn(
        ALM_TEST_BTN,
        sirenTesting ? "STOP TEST" : "TEST SOUND",
        sirenTesting ? toRGB565(175, 32, 42) : toRGB565(92, 46, 22),
        sirenTesting ? toRGB565(255, 95, 95) : toRGB565(255, 165, 45),
        TFT_WHITE,
        sirenTesting
    );
    drawModalBtn(
        ALM_DONE_BTN,
        "SAVE & CLOSE",
        toRGB565(0, 125, 210),
        toRGB565(0, 229, 255),
        TFT_WHITE
    );

    modalTile.push(OX, OY);
}

static void renderAlarmRingingModal(const struct tm& ti) {
    static constexpr int OX = 182;
    static constexpr int OY = 112;
    static constexpr int OW = 916;
    M5Canvas& cv = modalTile.cv;

    ClockRGB cardRgb   = ClockRGB{58, 12, 18};
    uint16_t border565 = toRGB565(255, 70, 45);

    if (bgPhotoActive()) {
        copyBgRectToTile(modalTile, OX, OY);
    } else {
        cv.fillScreen(toRGB565(settings.bgCol));
    }

    int mx = 190 - OX, my = 120 - OY, mw = 900, mh = 450;
    cv.fillRoundRect(mx - 6, my - 6, mw + 12, mh + 12, 26, toRGB565(0, 0, 0));
    cv.fillRoundRect(mx, my, mw, mh, 22, toRGB565(cardRgb));
    cv.drawRoundRect(mx, my, mw, mh, 22, border565);
    cv.drawRoundRect(mx + 1, my + 1, mw - 2, mh - 2, 21, border565);
    cv.drawRoundRect(mx + 2, my + 2, mw - 4, mh - 4, 20, border565);

    const bool isMorse = (settings.alarmSound == ALM_SOUND_MORSE);
    cv.setTextDatum(top_center);
    cv.setFont(&fonts::DejaVu40);
    cv.setTextColor(toRGB565(255, 220, 80));
    cv.drawString(isMorse ? "!! WAKE THE HELL UP !!" : "!! AIR RAID ALARM !!", OW / 2, my + 38);

    char nowBuf[32];
    formatAlarmTimeText((uint8_t)ti.tm_hour, (uint8_t)ti.tm_min, settings.use24h, nowBuf, sizeof(nowBuf), false);
    cv.setFont(&fonts::DejaVu40);
    cv.setTextColor(TFT_WHITE);
    cv.drawString(nowBuf, OW / 2, my + 128);

    const bool shkActive = settings.shakeToCancel && imuAvailable;
    cv.setFont(&fonts::DejaVu24);
    cv.setTextColor(toRGB565(255, 200, 175));
    if (shkActive) {
        cv.drawString(isMorse ? "MORSE 10 WPM (1170 HZ) - SHAKE CLOCK OR TAP BELOW"
                              : "SHAKE CLOCK TO CANCEL - OR TAP SNOOZE / STOP", OW / 2, my + 202);
    } else {
        cv.drawString(isMorse ? "MORSE 10 WPM (1170 HZ) - TAP TO SNOOZE OR DISMISS"
                              : "WAKE UP - TAP BELOW TO SNOOZE OR DISMISS", OW / 2, my + 202);
    }

    char snzLbl[32];
    snprintf(snzLbl, sizeof(snzLbl), "SNOOZE (%u MIN)", (unsigned)settings.snoozeMins);

    auto drawBigBtn = [&](const TouchRect& r, const char* lbl, uint16_t bg, uint16_t brd) {
        int bx = r.x - OX, by = r.y - OY;
        cv.fillRoundRect(bx, by, r.w, r.h, 20, bg);
        cv.drawRoundRect(bx, by, r.w, r.h, 20, brd);
        cv.drawRoundRect(bx + 1, by + 1, r.w - 2, r.h - 2, 19, brd);
        cv.setFont(&fonts::DejaVu24);
        cv.setTextDatum(middle_center);
        cv.setTextColor(TFT_WHITE);
        cv.drawString(lbl, bx + r.w / 2, by + r.h / 2 + 2);
    };

    drawBigBtn(RING_SNOOZE_BTN, snzLbl,        toRGB565(165, 95, 10), toRGB565(255, 210, 60));
    drawBigBtn(RING_STOP_BTN,   "STOP ALARM",  toRGB565(185, 22, 36), toRGB565(255, 110, 110));

    modalTile.push(OX, OY);
}

static void renderClockFrame() {
    uint32_t tStartUs = micros();
    uint32_t nowMs    = millis();

    // Exact wall-clock seconds + microsecond phase for rock-solid metronomic ticking
    struct timeval tv = {};
    gettimeofday(&tv, nullptr);
    time_t nowSec = tv.tv_sec;
    float secFrac = (float)tv.tv_usec * 1e-6f;

    struct tm ti = {};
    localtime_r(&nowSec, &ti);
    bool timeValid = (ti.tm_year >= 124);

    if (fullInvalidate) {
        fullInvalidate = false;
        if (bgPhotoActive()) {
            bgReadyTile.push(0, 0);
        } else {
            M5.Display.fillScreen(toRGB565(settings.bgCol));
        }
        topBarDirty    = true;
        dockDirty      = true;
        modalDirty     = true;
        ampmDirty      = true;
        for (int i = 0; i < 6; ++i) digitDirty[i] = true;
        lastColonAlpha = -1;
    }

    // Track minute rollover for date/header update
    if (ti.tm_min != lastRenderedMin) {
        lastRenderedMin = ti.tm_min;
        topBarDirty = true;
    }

    // Track tap visual highlight timeout (pause tap highlight timer redraw while siren plays)
    bool flashActive = !siren.isActive() && (nowMs - lastTapVisualMs < 220);
    if (flashActive != tapHighlightWasOn) {
        tapHighlightWasOn = flashActive;
        if (!siren.isActive()) dockDirty = true;
    }

    if (topBarDirty) {
        topBarDirty = false;
        renderTopBar(ti, timeValid);
    }

    if (dockDirty) {
        dockDirty = false;
        renderBottomDock(flashActive);
    }

    // While Ringing Alert, Alarm Editor, or Setup Modal is open, render modal statically (no continuous redraw strobe during siren)
    if (alarmRinging) {
        if (modalDirty) {
            modalDirty = false;
            renderAlarmRingingModal(ti);
        }
        return;
    }

    if (showAlarmModal) {
        if (modalDirty) {
            modalDirty = false;
            renderAlarmEditorModal();
        }
        return;
    }

    if (showPortalModal) {
        if (modalDirty) {
            modalDirty = false;
            renderPortalOverlayModal();
        }
        return;
    }

    // Freeze clock digit/colon/rainbow animations while the air raid siren is actively playing
    if (siren.isActive()) {
        return;
    }

    // Compute current 6 digit values
    int rawHour = ti.tm_hour;
    bool isPm = (rawHour >= 12);
    int dispHour = rawHour;
    if (!settings.use24h) {
        dispHour = rawHour % 12;
        if (dispHour == 0) dispHour = 12;
    }

    int targetDigits[6];
    targetDigits[0] = dispHour / 10;
    targetDigits[1] = dispHour % 10;
    if (!settings.use24h && targetDigits[0] == 0) {
        targetDigits[0] = -1; // Authentic unlit ghost leading digit in 12-hour mode
    }
    targetDigits[2] = ti.tm_min / 10;
    targetDigits[3] = ti.tm_min % 10;
    targetDigits[4] = ti.tm_sec / 10;
    targetDigits[5] = ti.tm_sec % 10;

    // Detect per-digit changes & arm smooth 115ms phosphor cross-fade
    float digitBlend[6];
    for (int i = 0; i < 6; ++i) {
        if (curDigits[i] == -9) {
            prevDigits[i]    = targetDigits[i];
            curDigits[i]     = targetDigits[i];
            digitChangeMs[i] = nowMs - DIGIT_FADE_MS;
            digitBlend[i]    = 1.0f;
            digitDirty[i]    = true;
        } else if (targetDigits[i] != curDigits[i]) {
            prevDigits[i]    = curDigits[i];
            curDigits[i]     = targetDigits[i];
            digitChangeMs[i] = nowMs;
            digitBlend[i]    = 0.0f;
            digitDirty[i]    = true;
        } else {
            uint32_t elapsed = nowMs - digitChangeMs[i];
            if (elapsed < DIGIT_FADE_MS) {
                float t = (float)elapsed / (float)DIGIT_FADE_MS;
                digitBlend[i] = t * (2.0f - t);
                digitDirty[i] = true;
            } else {
                digitBlend[i] = 1.0f;
                if (prevDigits[i] != curDigits[i]) {
                    prevDigits[i] = curDigits[i];
                    digitDirty[i] = true;
                }
            }
        }
    }

    if (settings.rainbowMode) {
        // Stagger background rainbow hue updates 1 digit per 16ms frame (~10.4 Hz per digit)
        // so actively ticking digits (seconds) animate at locked 50-62 FPS with zero frame drops!
        int numSlots = settings.showSeconds ? 6 : 4;
        rainbowCycleSlot = (rainbowCycleSlot + 1) % numSlots;
        digitDirty[rainbowCycleSlot] = true;
        if (rainbowCycleSlot == 0) ampmDirty = true;
    }

    int ampmState = settings.use24h ? 2 : (isPm ? 1 : 0);
    if (ampmState != lastRenderedAmPm) {
        lastRenderedAmPm = ampmState;
        topBarDirty = true;
    }

    // Color computation
    float baseHue = fmodf((nowMs * (0.004f + settings.rainbowSpeed * 0.0022f)), 360.0f);
    auto slotColor = [&](int slotIdx, const ClockRGB& custom) -> ClockRGB {
        if (!settings.rainbowMode) return custom;
        return hsvToRgb(baseHue + slotIdx * 44.0f, 0.95f, 1.0f);
    };

    ClockRGB colH1 = slotColor(0, settings.hourCol);
    ClockRGB colH2 = slotColor(1, settings.hourCol);
    ClockRGB colC1 = slotColor(2, settings.colonCol);
    ClockRGB colM1 = slotColor(3, settings.minCol);
    ClockRGB colM2 = slotColor(4, settings.minCol);
    ClockRGB colC2 = slotColor(5, settings.colonCol);
    ClockRGB colS1 = slotColor(6, settings.secCol);
    ClockRGB colS2 = slotColor(7, settings.secCol);

    // Smooth 1 Hz breathing pulse on colons phase-locked to exact wall-clock tv_usec
    float wave = 0.5f + 0.5f * cosf(secFrac * 2.0f * PI);
    uint8_t colonAlpha = (uint8_t)(135 + (int)(wave * 120.0f));
    bool colonNeedsDraw = settings.rainbowMode || (lastColonAlpha < 0) || (abs((int)colonAlpha - lastColonAlpha) >= 2);

    const bool overPhoto = bgPhotoActive();
    const bool useGlass  = (settings.fontStyle == FONT_LIQUID_GLASS);
    const ClockRGB renderBg = overPhoto ? ClockRGB{0, 0, 0} : settings.bgCol;
    const uint16_t bg565 = toRGB565(renderBg);

    if (useGlass) {
        if (settings.showSeconds) {
            glassAtlas.ensureReady(
                false, nativePortrait, logicalRot,
                digit6Tile.lw, digit6Tile.lh, 10, 10, 172.0f, 556.0f,
                colon6Tile.lw, colon6Tile.lh, 21.0f, 72.0f - 178.0f, 15.0f
            );
        } else {
            glassAtlas.ensureReady(
                true, nativePortrait, logicalRot,
                digit4Tile.lw, digit4Tile.lh, 13, 10, 264.0f, 558.0f,
                colon4Tile.lw, colon4Tile.lh, 31.0f, 70.0f - 166.0f, 21.0f
            );
        }
    }

    M5.Display.startWrite();

    if (settings.showSeconds) {
        // 6 Full-Screen Giant Digits: HH : MM : SS edge-to-edge across 1280x720 (100% non-overlapping tiles)
        static constexpr float dw      = 172.0f;
        static constexpr float dh      = 556.0f;
        static constexpr float pairGap = 23.0f;
        static constexpr float colonW  = 68.0f;
        static constexpr float pairW   = dw * 2.0f + pairGap;               // 367px
        static constexpr float totalW  = pairW * 3.0f + colonW * 2.0f;      // 1237px
        static constexpr int   padL    = 10;
        static constexpr int   padT    = 10;
        static constexpr float yTop    = 72.0f;                             // tile y: 62..639

        float x0 = (screenW - totalW) * 0.5f; // 21.5px
        float pairX[3] = {
            x0,
            x0 + pairW + colonW,
            x0 + (pairW + colonW) * 2.0f
        };
        float digX[6] = {
            pairX[0], pairX[0] + dw + pairGap,
            pairX[1], pairX[1] + dw + pairGap,
            pairX[2], pairX[2] + dw + pairGap
        };
        const ClockRGB digCols[6] = {colH1, colH2, colM1, colM2, colS1, colS2};

        for (int i = 0; i < 6; ++i) {
            if (!digitDirty[i]) continue;
            digitDirty[i] = false;

            int lx = (int)lroundf(digX[i]) - padL;
            int ly = (int)lroundf(yTop) - padT;
            if (useGlass && glassAtlas.isReady()) {
                renderTileWithLiquidGlass(
                    digit6Tile, lx, ly,
                    glassAtlas.digitMap(prevDigits[i]),
                    glassAtlas.digitMap(curDigits[i]),
                    digitBlend[i], digCols[i], overPhoto
                );
            } else {
                digit6Tile.cv.fillScreen(bg565);
                SevenSeg::drawDigitTransition(
                    digit6Tile.cv, prevDigits[i], curDigits[i], digitBlend[i],
                    (float)padL, (float)padT, dw, dh,
                    digCols[i], renderBg, settings.glowPct, settings.ghostPct
                );
                if (overPhoto) compositeGlowTileOverBg(digit6Tile, lx, ly);
            }
            digit6Tile.push(lx, ly);
        }

        if (colonNeedsDraw) {
            lastColonAlpha = colonAlpha;
            static constexpr int COLON_Y = 178;
            const ClockRGB cCols[2] = {colC1, colC2};
            for (int c = 0; c < 2; ++c) {
                int cSpriteX = (int)lroundf(pairX[c] + pairW) + 12;
                if (useGlass && glassAtlas.isReady()) {
                    renderTileWithLiquidGlass(
                        colon6Tile, cSpriteX, COLON_Y,
                        glassAtlas.colonMap(), glassAtlas.colonMap(),
                        1.0f, cCols[c], overPhoto, colonAlpha
                    );
                } else {
                    colon6Tile.cv.fillScreen(bg565);
                    SevenSeg::drawColon(
                        colon6Tile.cv,
                        21.0f, yTop - (float)COLON_Y, dh, 13.5f,
                        cCols[c], renderBg, settings.glowPct, colonAlpha
                    );
                    if (overPhoto) compositeGlowTileOverBg(colon6Tile, cSpriteX, COLON_Y);
                }
                colon6Tile.push(cSpriteX, COLON_Y);
            }
        }
    } else {
        // 4 Full-Screen Ultra-Massive Digits: HH : MM edge-to-edge across 1280x720 (non-overlapping tiles)
        static constexpr float dw      = 264.0f;
        static constexpr float dh      = 558.0f;
        static constexpr float pairGap = 32.0f;
        static constexpr float colonW  = 104.0f;
        static constexpr float pairW   = dw * 2.0f + pairGap;          // 560px
        static constexpr float totalW  = pairW * 2.0f + colonW;        // 1224px
        static constexpr int   padL    = 13;
        static constexpr int   padT    = 10;
        static constexpr float yTop    = 70.0f;                        // tile y: 60..639

        float x0 = (screenW - totalW) * 0.5f; // 28px
        float pairX[2] = { x0, x0 + pairW + colonW };
        float digX[4] = {
            pairX[0], pairX[0] + dw + pairGap,
            pairX[1], pairX[1] + dw + pairGap
        };
        const ClockRGB digCols[4] = {colH1, colH2, colM1, colM2};

        for (int i = 0; i < 4; ++i) {
            if (!digitDirty[i]) continue;
            digitDirty[i] = false;

            int lx = (int)lroundf(digX[i]) - padL;
            int ly = (int)lroundf(yTop) - padT;
            if (useGlass && glassAtlas.isReady()) {
                renderTileWithLiquidGlass(
                    digit4Tile, lx, ly,
                    glassAtlas.digitMap(prevDigits[i]),
                    glassAtlas.digitMap(curDigits[i]),
                    digitBlend[i], digCols[i], overPhoto
                );
            } else {
                digit4Tile.cv.fillScreen(bg565);
                SevenSeg::drawDigitTransition(
                    digit4Tile.cv, prevDigits[i], curDigits[i], digitBlend[i],
                    (float)padL, (float)padT, dw, dh,
                    digCols[i], renderBg, settings.glowPct, settings.ghostPct
                );
                if (overPhoto) compositeGlowTileOverBg(digit4Tile, lx, ly);
            }
            digit4Tile.push(lx, ly);
        }

        if (colonNeedsDraw) {
            lastColonAlpha = colonAlpha;
            static constexpr int COLON_Y = 166;
            int cSpriteX = (int)lroundf(pairX[0] + pairW) + 19;
            if (useGlass && glassAtlas.isReady()) {
                renderTileWithLiquidGlass(
                    colon4Tile, cSpriteX, COLON_Y,
                    glassAtlas.colonMap(), glassAtlas.colonMap(),
                    1.0f, colC1, overPhoto, colonAlpha
                );
            } else {
                colon4Tile.cv.fillScreen(bg565);
                SevenSeg::drawColon(
                    colon4Tile.cv,
                    31.0f, yTop - (float)COLON_Y, dh, 18.5f,
                    colC1, renderBg, settings.glowPct, colonAlpha
                );
                if (overPhoto) compositeGlowTileOverBg(colon4Tile, cSpriteX, COLON_Y);
            }
            colon4Tile.push(cSpriteX, COLON_Y);
        }
    }

    M5.Display.endWrite();

    uint32_t dtUs = micros() - tStartUs;
    frameCount++;
    frameSumUs += dtUs;
    if (dtUs > frameMaxUs) frameMaxUs = dtUs;
    if (nowMs - lastPerfLogMs >= 3000) {
        Serial.printf("[PERF] rb=%d frames=%u avg=%u us max=%u us (~%.1f fps)\n",
                      (int)settings.rainbowMode, frameCount,
                      frameCount ? (frameSumUs / frameCount) : 0,
                      frameMaxUs, frameCount * 1000.0f / (float)(nowMs - lastPerfLogMs));
        frameCount    = 0;
        frameSumUs    = 0;
        frameMaxUs    = 0;
        lastPerfLogMs = nowMs;
    }
}

static void handleTouchInput() {
    int tx = 0, ty = 0;
    if (!pollTouchPress(tx, ty)) return;

    uint32_t nowMs = millis();
    Serial.printf("Touch tap at (%d, %d)\n", tx, ty);

    if (alarmRinging) {
        if (RING_SNOOZE_BTN.contains(tx, ty, 14, 18)) {
            snoozeRingingAlarm();
        } else if (RING_STOP_BTN.contains(tx, ty, 14, 18)) {
            stopRingingAlarm(true);
        }
        return;
    }

    lastHudTouchMs = nowMs;

    // First touch when controls are hidden simply reveals the HUD without blind-firing hidden buttons
    if (!hudVisible) {
        hudVisible  = true;
        topBarDirty = true;
        dockDirty   = true;
        return;
    }

    lastTapX        = tx;
    lastTapY        = ty;
    lastTapVisualMs = nowMs;
    dockDirty       = true;

    if (showAlarmModal) {
        bool schedMod   = false;
        bool saveNeeded = false;
        if (ALM_HR_UP.contains(tx, ty, 6, 10)) {
            settings.alarmHour = (settings.alarmHour + 1) % 24;
            schedMod = true;
        } else if (ALM_HR_DN.contains(tx, ty, 6, 10)) {
            settings.alarmHour = (settings.alarmHour + 23) % 24;
            schedMod = true;
        } else if (ALM_M10_UP.contains(tx, ty, 5, 10)) {
            settings.alarmMin = (settings.alarmMin + 10) % 60;
            schedMod = true;
        } else if (ALM_M10_DN.contains(tx, ty, 5, 10)) {
            settings.alarmMin = (settings.alarmMin + 50) % 60;
            schedMod = true;
        } else if (ALM_M1_UP.contains(tx, ty, 5, 10)) {
            settings.alarmMin = (settings.alarmMin + 1) % 60;
            schedMod = true;
        } else if (ALM_M1_DN.contains(tx, ty, 5, 10)) {
            settings.alarmMin = (settings.alarmMin + 59) % 60;
            schedMod = true;
        } else if (!settings.use24h && ALM_AMPM_BTN.contains(tx, ty, 6, 10)) {
            settings.alarmHour = (settings.alarmHour + 12) % 24;
            schedMod = true;
        } else if (ALM_ARM_BTN.contains(tx, ty, 8, 10)) {
            settings.alarmEnabled = !settings.alarmEnabled;
            if (!settings.alarmEnabled) snoozeActive = false;
            schedMod = true;
        } else if (ALM_VOL_DN.contains(tx, ty, 6, 10)) {
            settings.alarmVolume = (uint8_t)constrain((int)settings.alarmVolume - 20, 20, 255);
            siren.setVolume(settings.alarmVolume);
            saveNeeded = true;
        } else if (ALM_VOL_UP.contains(tx, ty, 6, 10)) {
            settings.alarmVolume = (uint8_t)constrain((int)settings.alarmVolume + 20, 20, 255);
            siren.setVolume(settings.alarmVolume);
            saveNeeded = true;
        } else if (ALM_SOUND_BTN.contains(tx, ty, 6, 12)) {
            settings.alarmSound = (settings.alarmSound == ALM_SOUND_MORSE) ? ALM_SOUND_SIREN : ALM_SOUND_MORSE;
            saveNeeded = true;
            if (sirenTesting && siren.isActive()) {
                modalDirty = true;
                dockDirty  = false;
                renderClockFrame();
                uint32_t previewMs = (settings.alarmSound == ALM_SOUND_MORSE) ? 16800 : 6500;
                siren.start(settings.alarmVolume, previewMs, settings.alarmSound);
                pendingAlarmNvsSave = true;
                return;
            }
        } else if (ALM_SHAKE_BTN.contains(tx, ty, 6, 12)) {
            if (imuAvailable) {
                settings.shakeToCancel = !settings.shakeToCancel;
                if (settings.shakeToCancel && sirenTesting) {
                    resetShakeDetector(200);
                }
                saveNeeded = true;
            }
        } else if (ALM_TEST_BTN.contains(tx, ty, 6, 12)) {
            if (sirenTesting) {
                sirenTesting = false;
                siren.stop();
                modalDirty = true;
            } else {
                sirenTesting = true;
                resetShakeDetector(240);
                modalDirty   = true;
                dockDirty    = false;
                renderClockFrame(); // Update button graphic BEFORE starting audio
                uint32_t previewMs = (settings.alarmSound == ALM_SOUND_MORSE) ? 16800 : 6500;
                siren.start(settings.alarmVolume, previewMs, settings.alarmSound);
            }
            return;
        } else if (ALM_DONE_BTN.contains(tx, ty, 10, 14) ||
                   tx < 182 || tx > 1098 || ty < 112 || ty > 578) {
            if (sirenTesting) {
                sirenTesting = false;
                siren.stop();
            }
            configStore.saveAlarm(settings);
            showAlarmModal = false;
            markAllVisualsDirty(true);
            return;
        }

        if (schedMod) {
            lastTriggeredEpochMin = -1;
            saveNeeded = true;
        }
        // Avoid NVS flash-erase cache stalls while live siren audio is streaming; save immediately once idle
        if (saveNeeded) {
            if (siren.isActive()) {
                pendingAlarmNvsSave = true;
            } else {
                pendingAlarmNvsSave = false;
                configStore.saveAlarm(settings);
            }
        }
        topBarDirty = true;
        dockDirty   = true;
        modalDirty  = true;
        return;
    }

    if (showPortalModal) {
        if (MODAL_AP_TOGGLE.contains(tx, ty, 10, 16)) {
            enableCaptiveAp(!apEnabled);
        } else {
            showPortalModal = false;
            markAllVisualsDirty(true);
        }
        return;
    }

    if (BTN_ALARM.contains(tx, ty) || dynTopAlmPill.contains(tx, ty, 6, 12)) {
        showAlarmModal = true;
        modalDirty     = true;
    } else if (BTN_PORTAL.contains(tx, ty) || dynTopNetPill.contains(tx, ty, 6, 12)) {
        showPortalModal = true;
        modalDirty      = true;
    } else if (BTN_FONT.contains(tx, ty)) {
        settings.fontStyle = (settings.fontStyle == FONT_LIQUID_GLASS) ? FONT_SEVEN_SEG : FONT_LIQUID_GLASS;
        configStore.saveVisuals(settings);
        markAllVisualsDirty(true);
    } else if (BTN_24H.contains(tx, ty)) {
        settings.use24h = !settings.use24h;
        configStore.saveVisuals(settings);
        markAllVisualsDirty(false);
    } else if (BTN_SEC.contains(tx, ty)) {
        settings.showSeconds = !settings.showSeconds;
        configStore.saveVisuals(settings);
        markAllVisualsDirty(true);
    } else if (BTN_THEME.contains(tx, ty)) {
        currentPresetIdx = (currentPresetIdx + 1) % NUM_THEME_PRESETS;
        applyThemePreset(settings, currentPresetIdx);
        configStore.saveVisuals(settings);
        markAllVisualsDirty(true);
    } else if (BTN_FLIP.contains(tx, ty)) {
        settings.flipScreen = !settings.flipScreen;
        applyDisplayRotation();
        configStore.saveVisuals(settings);
    } else {
        // Tapping empty clock space while HUD is shown hides buttons & pills immediately
        hudVisible  = false;
        topBarDirty = true;
        dockDirty   = true;
    }
}

static void initSprites() {
    // Keep all tile buffers in L2-cached PSRAM so ESP-Hosted C6 SDIO DMA has 100% of internal DMA SRAM!
    digit6Tile.init(194,  578, true);
    colon6Tile.init(45,   356, true);
    colon4Tile.init(68,   380, true);
    ampmTile.init(92,     36,  true);
    digit4Tile.init(294,  580, true);
    topBarTile.init(1280, 60,  true);
    dockTile.init(1280,   80,  true);
    modalTile.init(916,   466, true);
    bgOrigTile.init(1280, 720, true);
    bgReadyTile.init(1280, 720, true);
}

void setup() {
    auto cfg = M5.config();
    M5.begin(cfg);
    Serial.begin(115200);
    siren.init();

    imuAvailable = M5.Imu.isEnabled();
    if (!imuAvailable) {
        imuAvailable = M5.Imu.begin(&M5.In_I2C, M5.getBoard());
    }
    Serial.printf("Tab5 IMU active: %d (type=%d)\n", (int)imuAvailable, (int)M5.Imu.getType());

    M5.Display.setRotation(0);
    nativePortrait = (M5.Display.width() < M5.Display.height());

    initTab5Touch();
    configStore.load(settings);

    // Only show HUD briefly on boot if Wi-Fi has never been configured yet; otherwise boot completely clean
    if (settings.wifiSsid.isEmpty()) {
        hudVisible     = true;
        lastHudTouchMs = millis();
    } else {
        hudVisible     = false;
    }

    if (nativePortrait) {
        logicalRot = settings.flipScreen ? 3 : 1;
    } else {
        logicalRot = settings.flipScreen ? 2 : 0;
    }
    M5.Display.setBrightness(settings.brightness);

    littleFsMounted = LittleFS.begin(true);
    Serial.printf("LittleFS mounted: %d\n", (int)littleFsMounted);

    initSprites();
    applyDisplayRotation();
    if (littleFsMounted) {
        loadBgFromLittleFS();
        markAllVisualsDirty(true);
    }

    applyTimezone();
    initSystemTimeFromHardwareRtc();
    refreshCachedBatteryState(true);

    renderClockFrame();

    // Configure ESP32-P4 <-> ESP32-C6 ESP-Hosted SDIO pins on M5Stack Tab5
#ifdef BOARD_HAS_SDIO_ESP_HOSTED
    WiFi.setPins(
        BOARD_SDIO_ESP_HOSTED_CLK,
        BOARD_SDIO_ESP_HOSTED_CMD,
        BOARD_SDIO_ESP_HOSTED_D0,
        BOARD_SDIO_ESP_HOSTED_D1,
        BOARD_SDIO_ESP_HOSTED_D2,
        BOARD_SDIO_ESP_HOSTED_D3,
        BOARD_SDIO_ESP_HOSTED_RESET
    );
#else
    WiFi.setPins(12, 13, 11, 10, 9, 8, 15);
#endif

    enableCaptiveAp(true);
    setupWebRoutes();

    if (!settings.wifiSsid.isEmpty()) {
        beginStaConnection();
    }

    lastPerfLogMs = millis();
    Serial.printf("Tab5 Digital Clock started (%dx%d). Setup AP: %s (%s)\n",
                  screenW, screenH, AP_SSID, AP_IP.toString().c_str());
}

void loop() {
    uint32_t nowMs = millis();
    const bool sirenBusy = siren.isActive();

    // Pause PMIC I2C polling while siren audio is playing (shares M5.In_I2C with ES8388)
    if (!sirenBusy && (nowMs - lastM5UpdateMs >= 250)) {
        lastM5UpdateMs = nowMs;
        M5.update();
    }

    handleTouchInput();
    pollImuShakeCancel();
    updateAlarmScheduler();

    // Refresh nowMs AFTER handleTouchInput() and use signed delta so a newer lastHudTouchMs never underflows uint32_t!
    nowMs = millis();
    if (shakeCancelBannerActive && (int32_t)(nowMs - lastShakeCancelMs) >= 2800) {
        shakeCancelBannerActive = false;
        topBarDirty             = true;
    }
    if (!alarmRinging && !siren.isActive()) {
        int32_t hudIdleMs = (int32_t)(nowMs - lastHudTouchMs);
        if ((showAlarmModal || showPortalModal) && hudIdleMs >= MODAL_AUTO_HIDE_MS) {
            if (showAlarmModal) {
                configStore.saveAlarm(settings);
            }
            showAlarmModal  = false;
            showPortalModal = false;
            hudVisible      = false;
            markAllVisualsDirty(true);
        } else if (hudVisible && !showAlarmModal && !showPortalModal && hudIdleMs >= HUD_AUTO_HIDE_MS) {
            hudVisible  = false;
            topBarDirty = true;
            dockDirty   = true;
        }
    }

    if (apEnabled) {
        dnsServer.processNextRequest();
    }
    server.handleClient();

    if (!siren.isActive()) {
        refreshCachedNetworkState();
        refreshCachedBatteryState();
    }

    // Manage non-blocking Wi-Fi STA connection & stop channel-hopping on timeout so AP stays stable
    if (staConnecting) {
        if (cachedWifiOk) {
            staConnecting = false;
            Serial.printf("Wi-Fi connected! SSID=%s IP=%s\n",
                          cachedWifiSsid.c_str(), cachedLocalIp.c_str());
            startNtpSync();
            if (!mdnsStarted && MDNS.begin("tab5clock")) {
                MDNS.addService("http", "tcp", 80);
                mdnsStarted = true;
            }
            topBarDirty = true;
            dockDirty   = true;
            modalDirty  = true;
        } else if (nowMs - staStartMs > 14000) {
            staConnecting = false;
            WiFi.disconnect(false);
            Serial.println("Wi-Fi connect timed out; keeping Captive Portal AP stable.");
            topBarDirty = true;
            modalDirty  = true;
        }
    } else if (cachedWifiOk) {
        if (!ntpConfigured) {
            startNtpSync();
        }
        if (!mdnsStarted && MDNS.begin("tab5clock")) {
            MDNS.addService("http", "tcp", 80);
            mdnsStarted = true;
        }
    } else if (!settings.wifiSsid.isEmpty() && (nowMs - lastAutoRetryMs > 90000)) {
        // Check 90s timer BEFORE querying softAPgetStationNum() over SDIO!
        lastAutoRetryMs = nowMs;
        int apClients = apEnabled ? WiFi.softAPgetStationNum() : 0;
        if (apClients == 0) {
            beginStaConnection();
        }
    }

    // Check NTP sync & periodically update onboard RX8130 hardware RTC
    if (cachedWifiOk && ntpConfigured) {
        time_t now = time(nullptr);
        if (now > 1735689600) {
            if (!ntpSynced || (nowMs - lastRtcSyncMs > 3600000UL)) {
                ntpSynced     = true;
                lastRtcSyncMs = nowMs;
                syncHardwareRtcFromSystem();
                topBarDirty   = true;
                modalDirty    = true;
            }
        }
    }

    // Pause 62.5 FPS continuous animations while siren is playing; only service explicit UI dirty flags
    const bool modalOpen = alarmRinging || showAlarmModal || showPortalModal;
    const bool uiDirty   = fullInvalidate || topBarDirty || dockDirty || (modalOpen && modalDirty);
    if (uiDirty || (!siren.isActive() && (nowMs - lastRenderMs >= 16))) {
        lastRenderMs = nowMs;
        renderClockFrame();
    }
}
