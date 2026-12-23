#pragma once

#include <Arduino.h>
#include <M5Unified.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <vector>
#include "config_store.h"

namespace LiquidGlass {

// Compact 4-byte pre-baked optical sample per native tile pixel:
// - (dx, dy): native-buffer refraction displacement (-28..+28 px)
// - cov:      0 = pure background, 1..64 = soft floating drop shadow, 65..255 = glass body alpha
// - light:    high nibble (0..15) = glossy white specular + jewel rim, low nibble (0..15) = caustic/Fresnel tint
struct GlassPx {
    int8_t  dx;
    int8_t  dy;
    uint8_t cov;
    uint8_t light;
};

struct Pt2 {
    float x;
    float y;
};

struct Seg2 {
    float ax, ay, bx, by;
};

struct SegChain {
    float minX, minY, maxX, maxY;
    std::vector<Seg2> segs;
};

class GlassAtlas {
public:
    void ensureReady(
        bool fourDigitMode,
        bool nativePortrait,
        uint8_t logicalRot,
        int digLW, int digLH, int padL, int padT, float dw, float dh,
        int colLW, int colLH, float colCX, float colYTopRel, float colDotR
    ) {
        if (ready_ &&
            fourDigitMode_  == fourDigitMode &&
            nativePortrait_ == nativePortrait &&
            logicalRot_     == logicalRot &&
            digLW_ == digLW && digLH_ == digLH &&
            colLW_ == colLW && colLH_ == colLH) {
            return;
        }

        size_t digPx = (size_t)digLW * (size_t)digLH;
        size_t colPx = (size_t)colLW * (size_t)colLH;
        size_t totalEntries = digPx * 10 + colPx;

        if (!slab_ || totalEntries > slabCapacity_) {
            if (slab_) {
                heap_caps_free(slab_);
                slab_ = nullptr;
            }
            // Allocate once at max full-screen 4-digit capacity (~6.9 MB out of 32 MB PSRAM) so mode switches never fragment heap
            size_t maxEntries = max<size_t>(totalEntries, (size_t)294 * 580 * 10 + (size_t)68 * 380);
            slab_ = (GlassPx*)heap_caps_malloc(maxEntries * sizeof(GlassPx), MALLOC_CAP_SPIRAM);
            slabCapacity_ = slab_ ? maxEntries : 0;
        }
        if (!slab_) return;

        uint32_t t0 = millis();
        fourDigitMode_  = fourDigitMode;
        nativePortrait_ = nativePortrait;
        logicalRot_     = logicalRot;
        digLW_          = digLW;
        digLH_          = digLH;
        colLW_          = colLW;
        colLH_          = colLH;
        digStride_      = digPx;

        // Reusable half-resolution SDF scratch buffer
        int maxGW = (max(digLW, colLW) + 1) / 2 + 4;
        int maxGH = (max(digLH, colLH) + 1) / 2 + 4;
        std::vector<float> sdfLow((size_t)maxGW * (size_t)maxGH, 999.0f);

        for (int d = 0; d < 10; ++d) {
            std::vector<SegChain> chains;
            float strokeR = buildDigitChains(d, dw, dh, (float)padL, (float)padT, chains);
            bakeTileToNative(
                chains, strokeR, digLW, digLH,
                nativePortrait, logicalRot,
                sdfLow.data(),
                slab_ + (size_t)d * digStride_
            );
        }

        // Bake plump liquid-glass colon capsules
        {
            std::vector<SegChain> cChains;
            float y1 = colYTopRel + dh * 0.32f;
            float y2 = colYTopRel + dh * 0.68f;
            addPolylineChain(cChains, {{colCX, y1 - colDotR * 0.18f}, {colCX, y1 + colDotR * 0.18f}});
            addPolylineChain(cChains, {{colCX, y2 - colDotR * 0.18f}, {colCX, y2 + colDotR * 0.18f}});
            bakeTileToNative(
                cChains, colDotR, colLW, colLH,
                nativePortrait, logicalRot,
                sdfLow.data(),
                slab_ + 10 * digStride_
            );
        }

        ready_ = true;
        Serial.printf("[LiquidGlass] Baked 10 ultra-bold digits + colon (%dx%d, rot=%u) in %u ms\n",
                      digLW, digLH, (unsigned)logicalRot, (unsigned)(millis() - t0));
    }

    const GlassPx* digitMap(int d) const {
        if (!ready_ || !slab_ || d < 0 || d > 9) return nullptr;
        return slab_ + (size_t)d * digStride_;
    }

    const GlassPx* colonMap() const {
        if (!ready_ || !slab_) return nullptr;
        return slab_ + 10 * digStride_;
    }

    bool isReady() const { return ready_ && slab_ != nullptr; }

private:
    GlassPx* slab_         = nullptr;
    size_t   slabCapacity_ = 0;
    size_t   digStride_    = 0;
    bool     ready_        = false;
    bool     fourDigitMode_  = false;
    bool     nativePortrait_ = true;
    uint8_t  logicalRot_     = 1;
    int      digLW_ = 0, digLH_ = 0;
    int      colLW_ = 0, colLH_ = 0;

    static inline Pt2 evalCubic(Pt2 p0, Pt2 p1, Pt2 p2, Pt2 p3, float t) {
        float u  = 1.0f - t;
        float tt = t * t;
        float uu = u * u;
        return {
            uu * u * p0.x + 3.0f * uu * t * p1.x + 3.0f * u * tt * p2.x + tt * t * p3.x,
            uu * u * p0.y + 3.0f * uu * t * p1.y + 3.0f * u * tt * p2.y + tt * t * p3.y
        };
    }

    static inline float segDist(float px, float py, const Seg2& s) {
        float vx = s.bx - s.ax, vy = s.by - s.ay;
        float wx = px - s.ax,   wy = py - s.ay;
        float vv = vx * vx + vy * vy;
        float t  = (vv <= 1e-6f) ? 0.0f : constrain((wx * vx + wy * vy) / vv, 0.0f, 1.0f);
        float dx = wx - t * vx, dy = wy - t * vy;
        return sqrtf(dx * dx + dy * dy);
    }

    static inline float sminPoly(float a, float b, float k) {
        float diff = fabsf(a - b);
        if (diff >= k) return (a < b) ? a : b;
        float h = (k - diff) / k;
        return ((a < b) ? a : b) - h * h * k * 0.25f;
    }

    static void appendArc(std::vector<Pt2>& out, float cx, float cy, float rx, float ry,
                          float deg0, float deg1, int steps, bool skipFirst = false) {
        for (int i = (skipFirst ? 1 : 0); i <= steps; ++i) {
            float deg = deg0 + (deg1 - deg0) * ((float)i / (float)steps);
            float rad = deg * ((float)M_PI / 180.0f);
            out.push_back({cx + rx * cosf(rad), cy + ry * sinf(rad)});
        }
    }

    static void appendCubic(std::vector<Pt2>& out, Pt2 p0, Pt2 p1, Pt2 p2, Pt2 p3,
                            int steps, bool skipFirst = false) {
        for (int i = (skipFirst ? 1 : 0); i <= steps; ++i) {
            out.push_back(evalCubic(p0, p1, p2, p3, (float)i / (float)steps));
        }
    }

    static void addPolylineChain(std::vector<SegChain>& chains, const std::vector<Pt2>& pts,
                                 float offX = 0.0f, float offY = 0.0f) {
        if (pts.size() < 2) return;
        SegChain ch;
        ch.minX = 1e9f; ch.minY = 1e9f;
        ch.maxX = -1e9f; ch.maxY = -1e9f;
        ch.segs.reserve(pts.size() - 1);
        for (size_t i = 0; i + 1 < pts.size(); ++i) {
            float ax = pts[i].x + offX,     ay = pts[i].y + offY;
            float bx = pts[i + 1].x + offX, by = pts[i + 1].y + offY;
            ch.segs.push_back({ax, ay, bx, by});
            ch.minX = min(ch.minX, min(ax, bx));
            ch.maxX = max(ch.maxX, max(ax, bx));
            ch.minY = min(ch.minY, min(ay, by));
            ch.maxY = max(ch.maxY, max(ay, by));
        }
        chains.push_back(std::move(ch));
    }

    // Ultra-bold modern rounded display numerals 0..9 (matches visual preview v3)
    static float buildDigitChains(int d, float w, float h, float padL, float padT,
                                  std::vector<SegChain>& chains) {
        const float R     = w * 0.182f;
        const float xL    = R + w * 0.025f;
        const float xR    = w - R - w * 0.025f;
        const float xC    = 0.5f * (xL + xR);
        const float rx    = 0.5f * (xR - xL);
        const float yT    = R + h * 0.015f;
        const float yB    = h - R - h * 0.015f;
        const float spanY = yB - yT;

        if (d == 0) {
            float ryCap = min(rx * 1.18f, spanY * 0.34f);
            float yTopC = yT + ryCap;
            float yBotC = yB - ryCap;
            std::vector<Pt2> pts;
            appendArc(pts, xC, yTopC, rx, ryCap, 180.0f, 360.0f, 20);
            appendArc(pts, xC, yBotC, rx, ryCap, 0.0f,   180.0f, 20);
            pts.push_back(pts.front());
            addPolylineChain(chains, pts, padL, padT);
        } else if (d == 1) {
            float xStem = xC + rx * 0.18f;
            std::vector<Pt2> pts;
            appendCubic(pts,
                        {xL + rx * 0.16f, yT + spanY * 0.16f},
                        {xL + rx * 0.52f, yT + spanY * 0.11f},
                        {xStem - rx * 0.20f, yT + spanY * 0.04f},
                        {xStem, yT}, 10);
            pts.push_back({xStem, yB});
            addPolylineChain(chains, pts, padL, padT);
        } else if (d == 2) {
            float ryTop = spanY * 0.235f;
            float cyTop = yT + ryTop;
            std::vector<Pt2> pts;
            appendArc(pts, xC, cyTop, rx, ryTop, 194.0f, 386.0f, 22);
            Pt2 endA = pts.back();
            appendCubic(pts,
                        endA,
                        {xR - rx * 0.04f, yT + spanY * 0.49f},
                        {xL + rx * 0.12f, yT + spanY * 0.72f},
                        {xL, yB}, 20, true);
            pts.push_back({xR, yB});
            addPolylineChain(chains, pts, padL, padT);
        } else if (d == 3) {
            float yWaist = yT + spanY * 0.472f;
            float ry1 = (yWaist - yT) * 0.5f, cy1 = yT + ry1;
            float ry2 = (yB - yWaist) * 0.5f, cy2 = yWaist + ry2;
            std::vector<Pt2> topPts, botPts;
            appendArc(topPts, xC - rx * 0.02f, cy1, rx * 0.95f, ry1, 450.0f, 198.0f, 24);
            topPts.insert(topPts.begin(), {xC - rx * 0.30f, yWaist});
            appendArc(botPts, xC, cy2, rx * 1.02f, ry2, 270.0f, 520.0f, 24);
            botPts.insert(botPts.begin(), {xC - rx * 0.30f, yWaist});
            addPolylineChain(chains, topPts, padL, padT);
            addPolylineChain(chains, botPts, padL, padT);
        } else if (d == 4) {
            float xStem = xL + (xR - xL) * 0.72f;
            float yBar  = yT + spanY * 0.635f;
            addPolylineChain(chains, {{xStem, yT}, {xL, yBar}, {xR + rx * 0.08f, yBar}}, padL, padT);
            addPolylineChain(chains, {{xStem, yT}, {xStem, yB}}, padL, padT);
        } else if (d == 5) {
            float yWaist = yT + spanY * 0.435f;
            float ry2    = (yB - (yWaist - spanY * 0.055f)) * 0.5f;
            float cy2    = yB - ry2;
            addPolylineChain(chains, {
                {xR * 0.96f + xL * 0.04f, yT},
                {xL + rx * 0.08f, yT},
                {xL + rx * 0.02f, yWaist}
            }, padL, padT);
            std::vector<Pt2> bowl;
            appendArc(bowl, xC, cy2, rx * 1.01f, ry2, 224.0f, 514.0f, 26);
            addPolylineChain(chains, bowl, padL, padT);
        } else if (d == 6) {
            float ryBowl = spanY * 0.255f, cyBowl = yB - ryBowl;
            float ryTop  = spanY * 0.235f, cyTop  = yT + ryTop;
            std::vector<Pt2> hook, bowl;
            appendArc(hook, xC, cyTop, rx, ryTop, 336.0f, 180.0f, 18);
            hook.push_back({xL, cyBowl});
            appendArc(bowl, xC, cyBowl, rx, ryBowl, 180.0f, -180.0f, 28);
            addPolylineChain(chains, hook, padL, padT);
            addPolylineChain(chains, bowl, padL, padT);
        } else if (d == 7) {
            std::vector<Pt2> pts = {{xL, yT}};
            appendCubic(pts,
                        {xR, yT},
                        {xR - rx * 0.24f, yT + spanY * 0.28f},
                        {xC - rx * 0.05f, yT + spanY * 0.62f},
                        {xC - rx * 0.18f, yB}, 20);
            addPolylineChain(chains, pts, padL, padT);
        } else if (d == 8) {
            float yWaist = yT + spanY * 0.472f;
            float ry1 = (yWaist - yT) * 0.5f, cy1 = yT + ry1;
            float ry2 = (yB - yWaist) * 0.5f, cy2 = yWaist + ry2;
            std::vector<Pt2> topL, botL;
            appendArc(topL, xC, cy1, rx * 0.90f, ry1, 0.0f, 360.0f, 26);
            appendArc(botL, xC, cy2, rx * 1.02f, ry2, 0.0f, 360.0f, 28);
            addPolylineChain(chains, topL, padL, padT);
            addPolylineChain(chains, botL, padL, padT);
        } else if (d == 9) {
            float ryBowl = spanY * 0.255f, cyBowl = yT + ryBowl;
            float ryBot  = spanY * 0.235f, cyBot  = yB - ryBot;
            std::vector<Pt2> hook, bowl;
            appendArc(hook, xC, cyBot, rx, ryBot, 156.0f, 0.0f, 18);
            hook.push_back({xR, cyBowl});
            appendArc(bowl, xC, cyBowl, rx, ryBowl, 0.0f, 360.0f, 28);
            addPolylineChain(chains, hook, padL, padT);
            addPolylineChain(chains, bowl, padL, padT);
        }
        return R;
    }

    static void bakeTileToNative(
        const std::vector<SegChain>& chains,
        float R,
        int tileLW, int tileLH,
        bool nativePortrait, uint8_t logicalRot,
        float* sdfLow,
        GlassPx* outNative
    ) {
        const int gw = (tileLW + 1) / 2 + 3;
        const int gh = (tileLH + 1) / 2 + 3;
        const float cutoff  = R + 22.0f;
        const float smoothK = R * 0.22f;

        for (int gy = 0; gy < gh; ++gy) {
            float py = gy * 2.0f;
            float* rowPtr = &sdfLow[gy * gw];
            for (int gx = 0; gx < gw; ++gx) {
                float px = gx * 2.0f;
                float dComb = 999.0f;
                for (const auto& ch : chains) {
                    if (px < ch.minX - cutoff || px > ch.maxX + cutoff ||
                        py < ch.minY - cutoff || py > ch.maxY + cutoff) {
                        continue;
                    }
                    float dChain = 999.0f;
                    for (const auto& seg : ch.segs) {
                        float dd = segDist(px, py, seg);
                        if (dd < dChain) dChain = dd;
                    }
                    dComb = (dComb > 900.0f) ? dChain : sminPoly(dComb, dChain, smoothK);
                }
                rowPtr[gx] = dComb - R;
            }
        }

        auto sampleSdf = [&](float x, float y) -> float {
            float fx = max(0.0f, x * 0.5f);
            float fy = max(0.0f, y * 0.5f);
            int ix = min(gw - 2, (int)fx);
            int iy = min(gh - 2, (int)fy);
            float tx = fx - (float)ix;
            float ty = fy - (float)iy;
            const float* r0 = &sdfLow[iy * gw + ix];
            const float* r1 = r0 + gw;
            float v0 = r0[0] + (r0[1] - r0[0]) * tx;
            float v1 = r1[0] + (r1[1] - r1[0]) * tx;
            return v0 + (v1 - v0) * ty;
        };

        const int rawW = nativePortrait ? tileLH : tileLW;
        const int rawH = nativePortrait ? tileLW : tileLH;
        memset(outNative, 0, (size_t)rawW * (size_t)rawH * sizeof(GlassPx));

        const float invR = 1.0f / max(1.0f, R);
        static constexpr float Lx = -0.52f, Ly = -0.61f, Lz = 0.60f;
        static constexpr float Cx =  0.54f, Cy =  0.63f, Cz = 0.56f;

        for (int ty = 0; ty < tileLH; ++ty) {
            for (int tx = 0; tx < tileLW; ++tx) {
                float d0  = sampleSdf((float)tx, (float)ty);
                float dSh = sampleSdf((float)tx - 4.0f, (float)ty - 5.5f);

                GlassPx g = {0, 0, 0, 0};
                if (d0 > 1.2f) {
                    if (dSh < 8.5f) {
                        float t = constrain(1.0f - max(0.0f, dSh + 1.5f) * 0.1f, 0.0f, 1.0f);
                        int sh = (int)lroundf(t * t * 63.0f);
                        if (sh > 0) g.cov = (uint8_t)min(64, sh);
                    }
                } else {
                    float bodyA = constrain(0.5f - d0 * 0.58f, 0.0f, 1.0f);
                    if (bodyA > 0.01f) {
                        float gx = sampleSdf((float)tx - 1.2f, (float)ty) - sampleSdf((float)tx + 1.2f, (float)ty);
                        float gy = sampleSdf((float)tx, (float)ty - 1.2f) - sampleSdf((float)tx, (float)ty + 1.2f);
                        float invLen = 1.0f / (sqrtf(gx * gx + gy * gy) + 1e-5f);
                        gx *= invLen;
                        gy *= invLen;

                        float u    = constrain(-d0 * invR, 0.0f, 1.0f);
                        float edge = powf(1.0f - u, 1.25f);
                        float nx   = -gx * edge * 0.90f;
                        float ny   = -gy * edge * 0.90f;
                        float nz   = sqrtf(max(0.05f, 1.0f - nx * nx - ny * ny));

                        float refrMag = 18.0f * edge + 3.5f * u;
                        int dlx = constrain((int)lroundf(nx * refrMag), -28, 28);
                        int dly = constrain((int)lroundf(ny * refrMag), -28, 28);

                        // Pre-rotate logical refraction (dlx, dly) into native buffer (dCol, dRow)
                        int dCol = dlx, dRow = dly;
                        if (nativePortrait) {
                            if (logicalRot == 1) { dCol = -dly; dRow =  dlx; }
                            else                 { dCol =  dly; dRow = -dlx; }
                        } else if (logicalRot == 2) {
                            dCol = -dlx; dRow = -dly;
                        }
                        g.dx = (int8_t)dCol;
                        g.dy = (int8_t)dRow;

                        float ndotl   = max(0.0f, nx * Lx + ny * Ly + nz * Lz);
                        float ndotl2  = ndotl * ndotl;
                        float ndotl4  = ndotl2 * ndotl2;
                        float ndotl16 = (ndotl4 * ndotl4) * (ndotl4 * ndotl4);
                        float spec    = ndotl16 * 1.15f + ndotl4 * 0.18f;

                        float oneMinusNz = 1.0f - nz;
                        float fresnel    = oneMinusNz * oneMinusNz * oneMinusNz;
                        float rimBand    = max(0.0f, 1.0f - u * (1.0f / 0.15f)) * 0.48f;
                        float specTot    = min(1.0f, spec + fresnel * 0.35f + rimBand);

                        float ndotc   = max(0.0f, nx * Cx + ny * Cy + nz * Cz);
                        float ndotc2  = ndotc * ndotc;
                        float caustic = min(1.0f, (ndotc2 * ndotc2) * 0.80f + fresnel * 0.58f + 0.25f);

                        g.cov = (uint8_t)(65 + (int)lroundf(bodyA * 190.0f));
                        uint8_t spec4 = (uint8_t)constrain((int)lroundf(specTot * 15.0f), 0, 15);
                        uint8_t rim4  = (uint8_t)constrain((int)lroundf(caustic * 15.0f), 0, 15);
                        g.light = (uint8_t)((spec4 << 4) | rim4);
                    }
                }

                if (g.cov != 0) {
                    int col, row;
                    if (nativePortrait) {
                        col = (logicalRot == 1) ? (tileLH - 1 - ty) : ty;
                        row = (logicalRot == 1) ? tx : (tileLW - 1 - tx);
                    } else {
                        col = (logicalRot == 2) ? (tileLW - 1 - tx) : tx;
                        row = (logicalRot == 2) ? (tileLH - 1 - ty) : ty;
                    }
                    outNative[row * rawW + col] = g;
                }
            }
        }
    }
};

// High-speed 100% integer native-order compositor: renders refracted frosted glass + specular + caustics + shadow
inline void renderGlassMapsToBuffer(
    uint16_t* tileBuf,
    int nx, int ny, int rawW, int rawH,
    const uint16_t* bgBuf, int bgRawW, int bgRawH, bool overPhoto,
    const GlassPx* mapA, const GlassPx* mapB, int blend256,
    const ClockRGB& fg, const ClockRGB& bgCol,
    uint8_t glowPct, uint8_t pulseAlpha255 = 255
) {
    if (!tileBuf) return;
    const uint16_t flatBg565 = toRGB565(bgCol);

    // If neither map has pixels (e.g. blank leading 12h digit -1 -> -1), fast clear and return!
    if (!mapA && !mapB) {
        if (overPhoto && bgBuf) {
            for (int row = 0; row < rawH; ++row) {
                int by = ny + row;
                if (by >= 0 && by < bgRawH) {
                    memcpy(&tileBuf[row * rawW], &bgBuf[by * bgRawW + nx], (size_t)rawW * sizeof(uint16_t));
                }
            }
        } else {
            size_t n = (size_t)rawW * (size_t)rawH;
            for (size_t i = 0; i < n; ++i) tileBuf[i] = flatBg565;
        }
        return;
    }

    const bool isTrans = (mapA != mapB) && (blend256 < 256);
    if (!isTrans) {
        mapA = mapB; // Single-map fast path
    }
    const int inv256 = 256 - blend256;

    // Precompute 16-entry tint & specular lookup tables (eliminates multiplies in pixel loop!)
    int tintBase = ((86 + ((int)glowPct * 78) / 100) * (int)pulseAlpha255) / 255;
    int specBase = ((182 + ((int)glowPct * 110) / 100) * (110 + ((int)pulseAlpha255 * 145) / 255)) / 255;
    uint16_t tintLut[16];
    uint16_t specLut[16];
    for (int i = 0; i < 16; ++i) {
        tintLut[i] = (uint16_t)min(224, (tintBase * (122 + i * 13)) >> 8);
        specLut[i] = (uint16_t)((i * specBase) >> 4);
    }

    const uint32_t fgR = fg.r, fgG = fg.g, fgB = fg.b;
    const uint32_t bgR0 = bgCol.r, bgG0 = bgCol.g, bgB0 = bgCol.b;
    const int maxBx = bgRawW - 3;
    const int maxBy = bgRawH - 3;

    for (int row = 0; row < rawH; ++row) {
        const int by = ny + row;
        uint16_t* dstRow = &tileBuf[row * rawW];
        const uint16_t* bgRow = (overPhoto && bgBuf && by >= 0 && by < bgRawH) ? &bgBuf[by * bgRawW] : nullptr;
        const size_t rowBase = (size_t)row * (size_t)rawW;

        for (int col = 0; col < rawW; ++col) {
            const int bx = nx + col;
            const size_t idx = rowBase + (size_t)col;

            GlassPx g;
            int shadow64  = 0;
            int bodyA256  = 0;

            if (!isTrans) {
                g = mapA ? mapA[idx] : GlassPx{0, 0, 0, 0};
                if (g.cov == 0) {
                    dstRow[col] = bgRow ? bgRow[bx] : flatBg565;
                    continue;
                }
                if (g.cov <= 64) {
                    shadow64 = g.cov;
                } else {
                    bodyA256 = ((int)(g.cov - 65) * 256) / 190;
                    if (bodyA256 < 255) shadow64 = 38;
                }
            } else {
                const GlassPx a = mapA ? mapA[idx] : GlassPx{0, 0, 0, 0};
                const GlassPx b = mapB ? mapB[idx] : GlassPx{0, 0, 0, 0};
                if ((a.cov | b.cov) == 0) {
                    dstRow[col] = bgRow ? bgRow[bx] : flatBg565;
                    continue;
                }
                const int shA = (a.cov == 0) ? 0 : ((a.cov <= 64) ? a.cov : 46);
                const int shB = (b.cov == 0) ? 0 : ((b.cov <= 64) ? b.cov : 46);
                shadow64 = (shA * inv256 + shB * blend256) >> 8;

                const int baA = (a.cov > 64) ? (((int)(a.cov - 65) * 256) / 190) : 0;
                const int baB = (b.cov > 64) ? (((int)(b.cov - 65) * 256) / 190) : 0;
                bodyA256 = (baA * inv256 + baB * blend256) >> 8;

                if (bodyA256 > 2) {
                    if (baA > 0 && baB > 0) {
                        g.dx = (int8_t)((a.dx * inv256 + b.dx * blend256) >> 8);
                        g.dy = (int8_t)((a.dy * inv256 + b.dy * blend256) >> 8);
                        int sp = (((a.light >> 4) * inv256 + (b.light >> 4) * blend256) >> 8);
                        int rm = (((a.light & 0x0F) * inv256 + (b.light & 0x0F) * blend256) >> 8);
                        g.light = (uint8_t)((sp << 4) | rm);
                    } else if (baB > 0) {
                        g = b;
                    } else {
                        g = a;
                    }
                }
            }

            // Base background pixel (with soft floating shadow applied underneath anti-aliased edges too!)
            uint32_t baseR, baseG, baseB;
            if (bgRow) {
                uint32_t bp = bgRow[bx];
                baseR = ((bp >> 11) & 0x1F) << 3;
                baseG = ((bp >> 5)  & 0x3F) << 2;
                baseB = ( bp        & 0x1F) << 3;
            } else {
                baseR = bgR0; baseG = bgG0; baseB = bgB0;
            }

            if (shadow64 > 0) {
                uint32_t keep256 = 256 - (uint32_t)((shadow64 * 144) >> 6); // up to 56% contact shadow
                baseR = (baseR * keep256) >> 8;
                baseG = (baseG * keep256) >> 8;
                baseB = (baseB * keep256) >> 8;
            }

            if (bodyA256 <= 2) {
                dstRow[col] = (uint16_t)(((baseR & 0xF8) << 8) | ((baseG & 0xFC) << 3) | (baseB >> 3));
                continue;
            }

            // Sample 4-tap spread frosted refraction (+-2 px) through the curved 3D glass lens!
            uint32_t rR, rG, rB;
            if (overPhoto && bgBuf) {
                int rx = bx + g.dx;
                int ry = by + g.dy;
                if (rx < 2) rx = 2; else if (rx > maxBx) rx = maxBx;
                if (ry < 2) ry = 2; else if (ry > maxBy) ry = maxBy;

                const uint16_t* rRow0 = &bgBuf[(ry - 2) * bgRawW];
                const uint16_t* rRow1 = &bgBuf[(ry + 2) * bgRawW];
                uint32_t p0 = rRow0[rx - 2];
                uint32_t p1 = rRow0[rx + 2];
                uint32_t p2 = rRow1[rx - 2];
                uint32_t p3 = rRow1[rx + 2];

                uint32_t sumR5 = ((p0 >> 11) & 0x1F) + ((p1 >> 11) & 0x1F) + ((p2 >> 11) & 0x1F) + ((p3 >> 11) & 0x1F);
                uint32_t sumG6 = ((p0 >> 5)  & 0x3F) + ((p1 >> 5)  & 0x3F) + ((p2 >> 5)  & 0x3F) + ((p3 >> 5)  & 0x3F);
                uint32_t sumB5 = ( p0        & 0x1F) + ( p1        & 0x1F) + ( p2        & 0x1F) + ( p3        & 0x1F);

                rR = (sumR5 << 1) + (sumR5 >> 4);
                rG = sumG6 + (sumG6 >> 6);
                rB = (sumB5 << 1) + (sumB5 >> 4);
            } else {
                // Procedural studio horizon reflection when running over solid color background
                int envWave = constrain(28 + (((col + g.dx * 3) * 64) / max(1, rawW)), 10, 96);
                uint32_t invE = 256 - (uint32_t)envWave;
                rR = (bgR0 * invE + fgR * (uint32_t)envWave) >> 8;
                rG = (bgG0 * invE + fgG * (uint32_t)envWave) >> 8;
                rB = (bgB0 * invE + fgB * (uint32_t)envWave) >> 8;
            }

            // Milky translucent glass frost lift + colored internal caustic + glossy white specular
            uint32_t gR = ((rR * 205) >> 8) + 36;
            uint32_t gG = ((rG * 205) >> 8) + 38;
            uint32_t gB = ((rB * 205) >> 8) + 44;

            uint32_t tAmt = tintLut[g.light & 0x0F];
            uint32_t invT = 256 - tAmt;
            gR = (gR * invT + fgR * tAmt) >> 8;
            gG = (gG * invT + fgG * tAmt) >> 8;
            gB = (gB * invT + fgB * tAmt) >> 8;

            uint32_t sp = specLut[g.light >> 4];
            gR += sp; if (gR > 255) gR = 255;
            gG += sp; if (gG > 255) gG = 255;
            gB += sp; if (gB > 255) gB = 255;

            uint32_t outR, outG, outB;
            if (bodyA256 >= 255) {
                outR = gR; outG = gG; outB = gB;
            } else {
                uint32_t invB = 256 - (uint32_t)bodyA256;
                outR = (baseR * invB + gR * (uint32_t)bodyA256) >> 8;
                outG = (baseG * invB + gG * (uint32_t)bodyA256) >> 8;
                outB = (baseB * invB + gB * (uint32_t)bodyA256) >> 8;
            }

            dstRow[col] = (uint16_t)(((outR & 0xF8) << 8) | ((outG & 0xFC) << 3) | (outB >> 3));
        }
    }
}

} // namespace LiquidGlass
