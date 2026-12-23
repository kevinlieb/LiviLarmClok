#pragma once

#include <Arduino.h>
#include <Preferences.h>

struct ClockRGB {
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

static constexpr uint8_t FONT_SEVEN_SEG    = 0;
static constexpr uint8_t FONT_LIQUID_GLASS = 1;

static constexpr uint8_t ALM_SOUND_SIREN   = 0;
static constexpr uint8_t ALM_SOUND_MORSE   = 1;

struct ClockSettings {
    String wifiSsid = "";
    String wifiPass = "";
    String tzPosix  = "PST8PDT,M3.2.0,M11.1.0";

    uint8_t fontStyle = FONT_SEVEN_SEG; // 0 = 7-Segment LED, 1 = Bold Liquid Glass
    bool use24h       = false;
    bool showSeconds = true;
    bool flipScreen  = false;
    bool rainbowMode = false;
    uint8_t rainbowSpeed = 35;  // 1..100

    ClockRGB hourCol  = {0, 229, 255};    // Electric Cyan
    ClockRGB minCol   = {255, 42, 133};   // Neon Magenta
    ClockRGB secCol   = {166, 255, 0};    // Cyber Lime
    ClockRGB colonCol = {255, 184, 0};    // Warm Amber
    ClockRGB dateCol  = {175, 225, 255};  // Soft Ice Blue
    ClockRGB bgCol    = {6, 8, 20};       // Midnight Navy

    uint8_t brightness = 225;  // 20..255
    uint8_t glowPct    = 55;   // 0..100
    uint8_t ghostPct   = 9;    // 0..35

    bool useBgImage    = false;
    uint8_t bgDimPct   = 35;   // 0..90% photo dimming behind digits

    bool alarmEnabled   = false;
    bool shakeToCancel  = true;             // Cancel ringing alarm by shaking Tab5 (BMI270 IMU)
    uint8_t alarmSound  = ALM_SOUND_SIREN; // 0 = Air Raid Siren, 1 = Morse "WAKE THE HELL UP" + Bell
    uint8_t alarmHour   = 7;    // 0..23
    uint8_t alarmMin    = 0;    // 0..59
    uint8_t alarmVolume = 215;  // 20..255
    uint8_t snoozeMins  = 9;    // 1..30
};

struct ThemePreset {
    const char* name;
    ClockRGB hourCol;
    ClockRGB minCol;
    ClockRGB secCol;
    ClockRGB colonCol;
    ClockRGB dateCol;
    ClockRGB bgCol;
    bool rainbow;
};

static const ThemePreset THEME_PRESETS[] = {
    {"Neon Cyber",    {0, 229, 255},   {255, 42, 133},  {166, 255, 0},   {255, 184, 0},   {175, 225, 255}, {6, 8, 20},    false},
    {"Synthwave",     {255, 110, 30},  {255, 32, 150},  {0, 240, 255},   {255, 210, 60},  {245, 180, 255}, {14, 5, 28},   false},
    {"Rainbow Wave",  {0, 229, 255},   {255, 42, 133},  {166, 255, 0},   {255, 255, 255}, {210, 230, 255}, {5, 7, 15},    true},
    {"Arcade Mint",   {0, 255, 170},   {0, 195, 255},   {255, 220, 40},  {0, 255, 210},   {170, 255, 230}, {4, 14, 18},   false},
    {"Classic LED",   {255, 38, 24},   {255, 38, 24},   {255, 110, 20},  {255, 60, 30},   {255, 135, 110}, {8, 2, 2},     false},
    {"Solar Gold",    {255, 196, 0},   {255, 125, 0},   {255, 70, 50},   {255, 230, 110}, {255, 225, 170}, {14, 8, 3},    false},
};
static constexpr size_t NUM_THEME_PRESETS = sizeof(THEME_PRESETS) / sizeof(THEME_PRESETS[0]);

inline void applyThemePreset(ClockSettings& s, size_t idx) {
    const auto& p = THEME_PRESETS[idx % NUM_THEME_PRESETS];
    s.hourCol     = p.hourCol;
    s.minCol      = p.minCol;
    s.secCol      = p.secCol;
    s.colonCol    = p.colonCol;
    s.dateCol     = p.dateCol;
    s.bgCol       = p.bgCol;
    s.rainbowMode = p.rainbow;
}

inline uint16_t toRGB565(uint8_t r, uint8_t g, uint8_t b) {
    return ((uint16_t)(r & 0xF8) << 8) | ((uint16_t)(g & 0xFC) << 3) | (b >> 3);
}

inline uint16_t toRGB565(const ClockRGB& c) {
    return toRGB565(c.r, c.g, c.b);
}

inline ClockRGB blendRGB(const ClockRGB& bg, const ClockRGB& fg, uint8_t alpha255) {
    uint16_t inv = 255 - alpha255;
    return {
        (uint8_t)((bg.r * inv + fg.r * alpha255) / 255),
        (uint8_t)((bg.g * inv + fg.g * alpha255) / 255),
        (uint8_t)((bg.b * inv + fg.b * alpha255) / 255)
    };
}

inline ClockRGB hsvToRgb(float hDeg, float s, float v) {
    while (hDeg < 0.0f) hDeg += 360.0f;
    while (hDeg >= 360.0f) hDeg -= 360.0f;
    float c = v * s;
    float x = c * (1.0f - fabsf(fmodf(hDeg / 60.0f, 2.0f) - 1.0f));
    float m = v - c;
    float r1 = 0, g1 = 0, b1 = 0;
    if (hDeg < 60.0f)       { r1 = c; g1 = x; b1 = 0; }
    else if (hDeg < 120.0f) { r1 = x; g1 = c; b1 = 0; }
    else if (hDeg < 180.0f) { r1 = 0; g1 = c; b1 = x; }
    else if (hDeg < 240.0f) { r1 = 0; g1 = x; b1 = c; }
    else if (hDeg < 300.0f) { r1 = x; g1 = 0; b1 = c; }
    else                    { r1 = c; g1 = 0; b1 = x; }
    return {
        (uint8_t)constrain((int)((r1 + m) * 255.0f), 0, 255),
        (uint8_t)constrain((int)((g1 + m) * 255.0f), 0, 255),
        (uint8_t)constrain((int)((b1 + m) * 255.0f), 0, 255)
    };
}

class ConfigStore {
public:
    void load(ClockSettings& s) {
        Preferences prefs;
        if (!prefs.begin("tab5clock", true)) return;

        s.wifiSsid     = prefs.getString("ssid", s.wifiSsid);
        s.wifiPass     = prefs.getString("pass", s.wifiPass);
        s.tzPosix      = prefs.getString("tz", s.tzPosix);
        s.fontStyle    = prefs.getUChar("font", s.fontStyle) % 2;
        s.use24h       = prefs.getBool("use24h", s.use24h);
        s.showSeconds  = prefs.getBool("showSec", s.showSeconds);
        s.flipScreen   = prefs.getBool("flip", s.flipScreen);
        s.rainbowMode  = prefs.getBool("rainbow", s.rainbowMode);
        s.rainbowSpeed = prefs.getUChar("rbSpd", s.rainbowSpeed);

        s.hourCol.r  = prefs.getUChar("hrR", s.hourCol.r);
        s.hourCol.g  = prefs.getUChar("hrG", s.hourCol.g);
        s.hourCol.b  = prefs.getUChar("hrB", s.hourCol.b);

        s.minCol.r   = prefs.getUChar("mnR", s.minCol.r);
        s.minCol.g   = prefs.getUChar("mnG", s.minCol.g);
        s.minCol.b   = prefs.getUChar("mnB", s.minCol.b);

        s.secCol.r   = prefs.getUChar("scR", s.secCol.r);
        s.secCol.g   = prefs.getUChar("scG", s.secCol.g);
        s.secCol.b   = prefs.getUChar("scB", s.secCol.b);

        s.colonCol.r = prefs.getUChar("clR", s.colonCol.r);
        s.colonCol.g = prefs.getUChar("clG", s.colonCol.g);
        s.colonCol.b = prefs.getUChar("clB", s.colonCol.b);

        s.dateCol.r  = prefs.getUChar("dtR", s.dateCol.r);
        s.dateCol.g  = prefs.getUChar("dtG", s.dateCol.g);
        s.dateCol.b  = prefs.getUChar("dtB", s.dateCol.b);

        s.bgCol.r    = prefs.getUChar("bgR", s.bgCol.r);
        s.bgCol.g    = prefs.getUChar("bgG", s.bgCol.g);
        s.bgCol.b    = prefs.getUChar("bgB", s.bgCol.b);

        s.brightness = prefs.getUChar("bright", s.brightness);
        s.glowPct    = prefs.getUChar("glow", s.glowPct);
        s.ghostPct   = prefs.getUChar("ghost", s.ghostPct);
        s.useBgImage = prefs.getBool("useBgImg", s.useBgImage);
        s.bgDimPct   = prefs.getUChar("bgDim", s.bgDimPct);

        s.alarmEnabled  = prefs.getBool("almEn", s.alarmEnabled);
        s.shakeToCancel = prefs.getBool("almShk", s.shakeToCancel);
        s.alarmSound    = prefs.getUChar("almSnd", s.alarmSound) % 2;
        s.alarmHour    = prefs.getUChar("almHr", s.alarmHour) % 24;
        s.alarmMin     = prefs.getUChar("almMn", s.alarmMin) % 60;
        s.alarmVolume  = prefs.getUChar("almVol", s.alarmVolume);
        s.snoozeMins   = constrain((int)prefs.getUChar("almSnz", s.snoozeMins), 1, 30);

        prefs.end();
    }

    void saveVisuals(const ClockSettings& s) {
        Preferences prefs;
        if (!prefs.begin("tab5clock", false)) return;

        prefs.putUChar("font", s.fontStyle % 2);
        prefs.putBool("use24h", s.use24h);
        prefs.putBool("showSec", s.showSeconds);
        prefs.putBool("flip", s.flipScreen);
        prefs.putBool("rainbow", s.rainbowMode);
        prefs.putUChar("rbSpd", s.rainbowSpeed);

        prefs.putUChar("hrR", s.hourCol.r);
        prefs.putUChar("hrG", s.hourCol.g);
        prefs.putUChar("hrB", s.hourCol.b);

        prefs.putUChar("mnR", s.minCol.r);
        prefs.putUChar("mnG", s.minCol.g);
        prefs.putUChar("mnB", s.minCol.b);

        prefs.putUChar("scR", s.secCol.r);
        prefs.putUChar("scG", s.secCol.g);
        prefs.putUChar("scB", s.secCol.b);

        prefs.putUChar("clR", s.colonCol.r);
        prefs.putUChar("clG", s.colonCol.g);
        prefs.putUChar("clB", s.colonCol.b);

        prefs.putUChar("dtR", s.dateCol.r);
        prefs.putUChar("dtG", s.dateCol.g);
        prefs.putUChar("dtB", s.dateCol.b);

        prefs.putUChar("bgR", s.bgCol.r);
        prefs.putUChar("bgG", s.bgCol.g);
        prefs.putUChar("bgB", s.bgCol.b);

        prefs.putUChar("bright", s.brightness);
        prefs.putUChar("glow", s.glowPct);
        prefs.putUChar("ghost", s.ghostPct);
        prefs.putBool("useBgImg", s.useBgImage);
        prefs.putUChar("bgDim", s.bgDimPct);

        prefs.end();
    }

    void saveWifiAndTz(const ClockSettings& s) {
        Preferences prefs;
        if (!prefs.begin("tab5clock", false)) return;

        prefs.putString("ssid", s.wifiSsid);
        prefs.putString("pass", s.wifiPass);
        prefs.putString("tz", s.tzPosix);

        prefs.end();
    }

    void saveAlarm(const ClockSettings& s) {
        Preferences prefs;
        if (!prefs.begin("tab5clock", false)) return;

        prefs.putBool("almEn", s.alarmEnabled);
        prefs.putBool("almShk", s.shakeToCancel);
        prefs.putUChar("almSnd", s.alarmSound % 2);
        prefs.putUChar("almHr", s.alarmHour % 24);
        prefs.putUChar("almMn", s.alarmMin % 60);
        prefs.putUChar("almVol", s.alarmVolume);
        prefs.putUChar("almSnz", constrain((int)s.snoozeMins, 1, 30));

        prefs.end();
    }
};
