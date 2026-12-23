#pragma once

#include <M5Unified.h>
#include "config_store.h"

namespace SevenSeg {

// Bitmask per digit 0..9 for segments A..G (bit0=A top, bit1=B top-right, bit2=C bot-right,
// bit3=D bottom, bit4=E bot-left, bit5=F top-left, bit6=G middle)
static constexpr uint8_t DIGIT_MASKS[10] = {
    0b0111111, // 0: A B C D E F
    0b0000110, // 1: B C
    0b1011011, // 2: A B D E G
    0b1001111, // 3: A B C D G
    0b1100110, // 4: B C F G
    0b1101101, // 5: A C D F G
    0b1111101, // 6: A C D E F G
    0b0000111, // 7: A B C
    0b1111111, // 8: A B C D E F G
    0b1101111  // 9: A B C D F G
};

inline void fillConvexHex(
    M5Canvas& cv,
    float x0, float y0,
    float x1, float y1,
    float x2, float y2,
    float x3, float y3,
    float x4, float y4,
    float x5, float y5,
    uint16_t col
) {
    int ix0 = (int)lroundf(x0), iy0 = (int)lroundf(y0);
    int ix1 = (int)lroundf(x1), iy1 = (int)lroundf(y1);
    int ix2 = (int)lroundf(x2), iy2 = (int)lroundf(y2);
    int ix3 = (int)lroundf(x3), iy3 = (int)lroundf(y3);
    int ix4 = (int)lroundf(x4), iy4 = (int)lroundf(y4);
    int ix5 = (int)lroundf(x5), iy5 = (int)lroundf(y5);

    cv.fillTriangle(ix0, iy0, ix1, iy1, ix2, iy2, col);
    cv.fillTriangle(ix0, iy0, ix2, iy2, ix3, iy3, col);
    cv.fillTriangle(ix0, iy0, ix3, iy3, ix4, iy4, col);
    cv.fillTriangle(ix0, iy0, ix4, iy4, ix5, iy5, col);
}

struct ShearTransform {
    float yTop;
    float height;
    float slantPx;

    inline float sx(float x, float y) const {
        float norm = 0.5f - ((y - yTop) / height);
        return x + slantPx * norm;
    }
};

inline void drawHorizSeg(
    M5Canvas& cv,
    float nodeX1, float nodeX2, float nodeY,
    float r, float gap,
    const ShearTransform& sh,
    uint16_t col
) {
    float cx1 = nodeX1 + gap;
    float cx2 = nodeX2 - gap;
    if (cx2 - cx1 <= 2.0f * r) return;

    float x0 = cx1,     y0 = nodeY;
    float x1 = cx1 + r, y1 = nodeY - r;
    float x2 = cx2 - r, y2 = nodeY - r;
    float x3 = cx2,     y3 = nodeY;
    float x4 = cx2 - r, y4 = nodeY + r;
    float x5 = cx1 + r, y5 = nodeY + r;

    fillConvexHex(
        cv,
        sh.sx(x0, y0), y0,
        sh.sx(x1, y1), y1,
        sh.sx(x2, y2), y2,
        sh.sx(x3, y3), y3,
        sh.sx(x4, y4), y4,
        sh.sx(x5, y5), y5,
        col
    );
}

inline void drawVertSeg(
    M5Canvas& cv,
    float nodeX, float nodeY1, float nodeY2,
    float r, float gap,
    const ShearTransform& sh,
    uint16_t col
) {
    float cy1 = nodeY1 + gap;
    float cy2 = nodeY2 - gap;
    if (cy2 - cy1 <= 2.0f * r) return;

    float x0 = nodeX,     y0 = cy1;
    float x1 = nodeX + r, y1 = cy1 + r;
    float x2 = nodeX + r, y2 = cy2 - r;
    float x3 = nodeX,     y3 = cy2;
    float x4 = nodeX - r, y4 = cy2 - r;
    float x5 = nodeX - r, y5 = cy1 + r;

    fillConvexHex(
        cv,
        sh.sx(x0, y0), y0,
        sh.sx(x1, y1), y1,
        sh.sx(x2, y2), y2,
        sh.sx(x3, y3), y3,
        sh.sx(x4, y4), y4,
        sh.sx(x5, y5), y5,
        col
    );
}

inline void drawSegmentByIndex(
    M5Canvas& cv,
    int segIdx,
    float xL, float xR, float yT, float yM, float yB,
    float r, float gap,
    const ShearTransform& sh,
    uint16_t col
) {
    switch (segIdx) {
        case 0: drawHorizSeg(cv, xL, xR, yT, r, gap, sh, col); break; // A
        case 1: drawVertSeg (cv, xR, yT, yM, r, gap, sh, col); break; // B
        case 2: drawVertSeg (cv, xR, yM, yB, r, gap, sh, col); break; // C
        case 3: drawHorizSeg(cv, xL, xR, yB, r, gap, sh, col); break; // D
        case 4: drawVertSeg (cv, xL, yM, yB, r, gap, sh, col); break; // E
        case 5: drawVertSeg (cv, xL, yT, yM, r, gap, sh, col); break; // F
        case 6: drawHorizSeg(cv, xL, xR, yM, r, gap, sh, col); break; // G
    }
}

// Draw a crisp vector 7-segment digit with smooth per-segment phosphor cross-fade
// (prevDigit == curDigit or blend01 >= 1.0f draws static crisp digit; digit < 0 is blank/ghost)
inline void drawDigitTransition(
    M5Canvas& cv,
    int prevDigit,
    int curDigit,
    float blend01,
    float x, float y, float w, float h,
    const ClockRGB& fg,
    const ClockRGB& bg,
    uint8_t glowPct,
    uint8_t ghostPct
) {
    uint8_t prevMask = (prevDigit >= 0 && prevDigit <= 9) ? DIGIT_MASKS[prevDigit] : 0;
    uint8_t curMask  = (curDigit  >= 0 && curDigit  <= 9) ? DIGIT_MASKS[curDigit]  : 0;
    if (blend01 >= 0.999f || prevMask == curMask) {
        prevMask = curMask;
        blend01 = 1.0f;
    } else if (blend01 < 0.0f) {
        blend01 = 0.0f;
    }

    float level[7];
    bool anyLit = false;
    for (int i = 0; i < 7; ++i) {
        bool wasOn = (prevMask & (1 << i)) != 0;
        bool nowOn = (curMask  & (1 << i)) != 0;
        if (wasOn && nowOn)       level[i] = 1.0f;
        else if (!wasOn && !nowOn) level[i] = 0.0f;
        else if (!wasOn && nowOn)  level[i] = blend01;
        else                       level[i] = 1.0f - blend01;
        if (level[i] > 0.02f) anyLit = true;
    }

    float thickness = w * 0.205f;
    float r = thickness * 0.5f;
    float gap = r * 0.24f;
    ShearTransform sh{y, h, w * 0.068f};

    float xL = x + r;
    float xR = x + w - r;
    float yT = y + r;
    float yM = y + h * 0.5f;
    float yB = y + h - r;

    // 1. Draw unlit ghost segments baseline
    ClockRGB ghostBase = bg;
    if (ghostPct > 0) {
        uint8_t ghostAlpha = (uint8_t)constrain((int)ghostPct * 255 / 100, 0, 140);
        ClockRGB ghostSrc = {
            (uint8_t)max<int>(fg.r, 50),
            (uint8_t)max<int>(fg.g, 55),
            (uint8_t)max<int>(fg.b, 70)
        };
        ghostBase = blendRGB(bg, ghostSrc, ghostAlpha);
        uint16_t ghost565 = toRGB565(ghostBase);
        for (int i = 0; i < 7; ++i) {
            if (level[i] < 0.99f) {
                drawSegmentByIndex(cv, i, xL, xR, yT, yM, yB, r * 0.94f, gap + 0.8f, sh, ghost565);
            }
        }
    }

    if (!anyLit) return;

    // 2. Soft outer neon glow halo around lit/transitioning segments
    if (glowPct > 0) {
        int baseOuter = constrain((int)glowPct * 88 / 100, 0, 120);
        int baseMid   = constrain((int)glowPct * 150 / 100, 0, 180);

        for (int i = 0; i < 7; ++i) {
            if (level[i] > 0.04f) {
                uint8_t a = (uint8_t)(baseOuter * level[i]);
                uint16_t outer565 = toRGB565(blendRGB(bg, fg, a));
                drawSegmentByIndex(cv, i, xL, xR, yT, yM, yB, r * 1.42f, max(0.5f, gap - 1.5f), sh, outer565);
            }
        }
        for (int i = 0; i < 7; ++i) {
            if (level[i] > 0.04f) {
                uint8_t a = (uint8_t)(baseMid * level[i]);
                uint16_t mid565 = toRGB565(blendRGB(bg, fg, a));
                drawSegmentByIndex(cv, i, xL, xR, yT, yM, yB, r * 1.18f, max(0.8f, gap - 0.7f), sh, mid565);
            }
        }
    }

    // 3. Main saturated lit segment body
    for (int i = 0; i < 7; ++i) {
        if (level[i] >= 0.99f) {
            drawSegmentByIndex(cv, i, xL, xR, yT, yM, yB, r, gap, sh, toRGB565(fg));
        } else if (level[i] > 0.02f) {
            uint8_t a = (uint8_t)(level[i] * 255.0f);
            uint16_t seg565 = toRGB565(blendRGB(ghostBase, fg, a));
            drawSegmentByIndex(cv, i, xL, xR, yT, yM, yB, r, gap, sh, seg565);
        }
    }

    // 4. Inner luminous core highlight for realistic glowing LED / VFD depth
    ClockRGB white = {255, 255, 255};
    ClockRGB fullCore = blendRGB(fg, white, 92);
    for (int i = 0; i < 7; ++i) {
        if (level[i] >= 0.99f) {
            drawSegmentByIndex(cv, i, xL, xR, yT, yM, yB, r * 0.44f, gap + r * 0.35f, sh, toRGB565(fullCore));
        } else if (level[i] > 0.12f) {
            uint8_t a = (uint8_t)(level[i] * 255.0f);
            uint16_t core565 = toRGB565(blendRGB(ghostBase, fullCore, a));
            drawSegmentByIndex(cv, i, xL, xR, yT, yM, yB, r * 0.44f, gap + r * 0.35f, sh, core565);
        }
    }
}

inline void drawDigit(
    M5Canvas& cv,
    int digit,
    float x, float y, float w, float h,
    const ClockRGB& fg,
    const ClockRGB& bg,
    uint8_t glowPct,
    uint8_t ghostPct
) {
    drawDigitTransition(cv, digit, digit, 1.0f, x, y, w, h, fg, bg, glowPct, ghostPct);
}

// Draw glowing diamond/beveled colon dots aligned to the digit slant
inline void drawColon(
    M5Canvas& cv,
    float centerX, float y, float h,
    float dotRadius,
    const ClockRGB& fg,
    const ClockRGB& bg,
    uint8_t glowPct,
    uint8_t pulseAlpha255
) {
    ShearTransform sh{y, h, h * 0.020f};
    float yPositions[2] = { y + h * 0.31f, y + h * 0.69f };

    ClockRGB litCol = blendRGB(bg, fg, pulseAlpha255);
    uint16_t main565 = toRGB565(litCol);
    ClockRGB white = {255, 255, 255};
    uint16_t core565 = toRGB565(blendRGB(litCol, white, (uint8_t)((int)pulseAlpha255 * 85 / 255)));

    for (int k = 0; k < 2; ++k) {
        float cy = yPositions[k];
        float cx = sh.sx(centerX, cy);
        int icx = (int)lroundf(cx);
        int icy = (int)lroundf(cy);
        int ir  = max(4, (int)lroundf(dotRadius));

        if (glowPct > 0 && pulseAlpha255 > 40) {
            uint8_t gAlpha = (uint8_t)((int)glowPct * pulseAlpha255 * 95 / (100 * 255));
            uint16_t glow565 = toRGB565(blendRGB(bg, fg, gAlpha));
            cv.fillCircle(icx, icy, (int)lroundf(dotRadius * 1.52f), glow565);
        }
        cv.fillCircle(icx, icy, ir, main565);
        cv.fillCircle(icx, icy, max(2, (int)lroundf(dotRadius * 0.42f)), core565);
    }
}

} // namespace SevenSeg
