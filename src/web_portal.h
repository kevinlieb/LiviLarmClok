#pragma once

#include <Arduino.h>

static const char PORTAL_HTML[] PROGMEM = R"rawliteral(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<title>Tab5 Digital Clock Studio</title>
<style>
:root {
  --bg: #0b0f1c;
  --card: #141b2eff;
  --card2: #1b243d;
  --border: rgba(255,255,255,0.1);
  --text: #eef4ff;
  --muted: #8fa3c7;
  --accent: #00e5ff;
  --accent2: #ff2a85;
  --ok: #1ee89a;
  --warn: #ffb800;
  --danger: #ff4f6d;
}
* { box-sizing: border-box; -webkit-tap-highlight-color: transparent; }
body {
  margin: 0; padding: 14px;
  font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
  background: radial-gradient(circle at 20% 0%, #172240 0%, #090c16 70%);
  color: var(--text);
  min-height: 100vh;
}
.wrap { max-width: 540px; margin: 0 auto 36px auto; }
.hdr {
  display: flex; align-items: center; justify-content: space-between;
  margin-bottom: 12px;
}
.title { font-size: 1.22rem; font-weight: 800; letter-spacing: 0.3px; }
.sub { font-size: 0.78rem; color: var(--muted); margin-top: 2px; }
.badge {
  font-size: 0.74rem; font-weight: 700; padding: 5px 10px;
  border-radius: 999px; background: rgba(255,255,255,0.08);
  border: 1px solid var(--border); white-space: nowrap;
}
.badge.ok { color: var(--ok); border-color: rgba(30,232,154,0.35); background: rgba(30,232,154,0.1); }
.badge.ap { color: var(--warn); border-color: rgba(255,184,0,0.35); background: rgba(255,184,0,0.12); }

/* Live Mini Digital Preview */
.preview-box {
  position: relative; overflow: hidden;
  border-radius: 18px;
  padding: 16px 14px 14px;
  margin-bottom: 14px;
  border: 1px solid rgba(255,255,255,0.14);
  box-shadow: 0 10px 28px rgba(0,0,0,0.45), inset 0 1px 0 rgba(255,255,255,0.08);
  text-align: center;
  background-size: cover;
  background-position: center;
  transition: background-color 0.08s linear;
}
.pv-dim {
  position: absolute; inset: 0;
  background: rgba(0,0,0,0);
  pointer-events: none;
}
.pv-inner { position: relative; z-index: 2; }
.pv-date {
  font-size: 0.74rem; font-weight: 700; letter-spacing: 1.6px;
  text-transform: uppercase; margin-bottom: 6px; opacity: 0.94;
  text-shadow: 0 1px 4px rgba(0,0,0,0.8);
}
.pv-clock {
  font-family: "Courier New", ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 2.65rem; font-weight: 900; letter-spacing: 2px;
  line-height: 1.05;
  display: flex; align-items: baseline; justify-content: center; gap: 3px;
  font-style: italic;
}
.pv-clock.glass {
  font-family: ui-rounded, "SF Pro Rounded", -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
  font-style: normal;
  font-size: 2.85rem;
  font-weight: 900;
  letter-spacing: 1.5px;
}
.pv-sec { font-size: 2.05rem; }
.pv-clock.glass .pv-sec { font-size: 2.22rem; }

/* Font Style Selector Cards */
.font-grid {
  display: grid; grid-template-columns: 1fr 1fr; gap: 9px;
}
.font-opt {
  border: 1.5px solid var(--border); background: var(--card2);
  color: var(--text); border-radius: 13px; padding: 11px 10px;
  cursor: pointer; text-align: center; transition: all 0.15s;
}
.font-opt.active {
  border-color: var(--accent);
  background: linear-gradient(145deg, rgba(0,229,255,0.18), rgba(255,255,255,0.06));
  box-shadow: 0 4px 14px rgba(0,229,255,0.18), inset 0 1px 0 rgba(255,255,255,0.22);
}
.font-sample {
  font-size: 1.45rem; font-weight: 900; line-height: 1.1; margin-bottom: 4px;
}
.font-sample.seg {
  font-family: "Courier New", ui-monospace, monospace; font-style: italic;
  color: var(--accent); text-shadow: 0 0 8px rgba(0,229,255,0.55);
}
.font-sample.gls {
  font-family: ui-rounded, "SF Pro Rounded", -apple-system, system-ui, sans-serif;
  color: rgba(230,248,255,0.92);
  text-shadow: -1px -1px 0 #fff, 0 3px 8px rgba(0,0,0,0.6), 0 0 10px rgba(140,235,255,0.5);
}
.font-name { font-size: 0.8rem; font-weight: 800; }
.font-sub { font-size: 0.68rem; color: var(--muted); margin-top: 2px; }

/* Navigation Tabs (4 tabs) */
.tabs {
  display: grid; grid-template-columns: repeat(4, 1fr); gap: 5px;
  background: rgba(255,255,255,0.05); padding: 5px;
  border-radius: 14px; border: 1px solid var(--border);
  margin-bottom: 14px;
}
.tab-btn {
  border: none; background: transparent; color: var(--muted);
  font-size: 0.81rem; font-weight: 700; padding: 10px 4px;
  border-radius: 10px; cursor: pointer; transition: all 0.15s;
  white-space: nowrap;
}
.tab-btn.active {
  background: linear-gradient(135deg, #24335a, #1a2542);
  color: #fff; box-shadow: 0 3px 10px rgba(0,0,0,0.35);
  border: 1px solid rgba(0,229,255,0.3);
}
.tab-dot {
  display: inline-block; width: 6px; height: 6px; border-radius: 50%;
  background: var(--ok); margin-left: 4px; vertical-align: middle;
}
.tab-dot.ring { background: var(--danger); box-shadow: 0 0 6px var(--danger); }

/* Emergency Ringing / Snooze Banner */
@keyframes sirenPulse {
  0%, 100% { background: linear-gradient(135deg, #5a0b18, #350812); border-color: #ff4f6d; box-shadow: 0 0 22px rgba(255,55,90,0.45); }
  50% { background: linear-gradient(135deg, #911326, #571208); border-color: #ffb800; box-shadow: 0 0 30px rgba(255,184,0,0.55); }
}
.alm-banner {
  display: none; border-radius: 16px; padding: 13px 14px; margin-bottom: 13px;
  border: 1.5px solid var(--danger); background: #2c101b;
}
.alm-banner.ringing { display: block; animation: sirenPulse 0.85s infinite ease-in-out; }
.alm-banner.snoozing {
  display: block; background: rgba(255,184,0,0.13);
  border-color: rgba(255,184,0,0.5);
}
.alm-ban-hdr {
  display: flex; align-items: center; justify-content: space-between;
  font-weight: 900; font-size: 0.92rem; letter-spacing: 0.7px; margin-bottom: 10px;
}
.alm-ban-btns { display: grid; grid-template-columns: 1fr 1fr; gap: 9px; }
.btn.warn {
  background: linear-gradient(135deg, #ffb800, #e07b00);
  color: #120d00; box-shadow: 0 4px 14px rgba(255,165,0,0.35);
}
.btn.stop-red {
  background: linear-gradient(135deg, #ff3355, #c80e2b);
  color: #fff; box-shadow: 0 4px 14px rgba(255,40,75,0.45);
}
.btn.siren {
  background: linear-gradient(135deg, #ff6a00, #d61c38);
  color: #fff; box-shadow: 0 4px 15px rgba(235,55,45,0.38);
}

/* Alarm Time Picker & Stepper Grid */
.alm-time-hero {
  display: flex; align-items: center; justify-content: space-between; gap: 10px;
  background: #0c1222; border: 1px solid rgba(0,229,255,0.22);
  border-radius: 14px; padding: 12px 14px; margin: 12px 0 10px 0;
}
.alm-big-txt {
  font-family: "Courier New", ui-monospace, SFMono-Regular, Menlo, monospace;
  font-size: 2.15rem; font-weight: 900; letter-spacing: 1.5px; color: var(--accent);
  text-shadow: 0 0 12px rgba(0,229,255,0.35);
}
.alm-native-in {
  padding: 8px 10px; border-radius: 10px; border: 1px solid rgba(255,255,255,0.22);
  background: var(--card2); color: #fff; font-size: 0.95rem; font-weight: 700;
  color-scheme: dark; outline: none;
}
.alm-native-in:focus { border-color: var(--accent); }
.step-grid {
  display: grid; grid-template-columns: repeat(4, 1fr); gap: 7px;
  margin-bottom: 4px;
}
.step-col {
  background: #0e1526; border: 1px solid var(--border); border-radius: 11px;
  padding: 7px 6px; text-align: center;
}
.step-lbl { font-size: 0.68rem; font-weight: 800; color: var(--muted); margin-bottom: 5px; letter-spacing: 0.5px; }
.step-pair { display: grid; grid-template-columns: 1fr 1fr; gap: 4px; }
.step-btn {
  border: 1px solid rgba(255,255,255,0.14); background: var(--card2); color: #fff;
  font-size: 0.86rem; font-weight: 800; padding: 8px 0; border-radius: 8px; cursor: pointer;
}
.step-btn.wide { width: 100%; }
.step-btn:active { transform: scale(0.95); background: #273558; }
.panel { display: none; }
.panel.active { display: block; }

.card {
  background: var(--card); border: 1px solid var(--border);
  border-radius: 16px; padding: 15px; margin-bottom: 13px;
  box-shadow: 0 6px 20px rgba(0,0,0,0.28);
}
.card-title {
  font-size: 0.85rem; font-weight: 800; text-transform: uppercase;
  letter-spacing: 0.9px; color: var(--muted); margin: 0 0 11px 0;
  display: flex; justify-content: space-between; align-items: center;
}

/* Preset Chips */
.chips { display: flex; flex-wrap: wrap; gap: 7px; }
.chip {
  border: 1px solid var(--border); background: var(--card2);
  color: var(--text); padding: 7px 12px; border-radius: 999px;
  font-size: 0.8rem; font-weight: 700; cursor: pointer;
}
.chip:active { transform: scale(0.96); }

/* Zone Selector Pills */
.zones {
  display: grid; grid-template-columns: repeat(3, 1fr); gap: 8px;
  margin-bottom: 14px;
}
.zone-btn {
  display: flex; align-items: center; gap: 7px;
  background: var(--card2); border: 1.5px solid var(--border);
  color: var(--text); padding: 9px 10px; border-radius: 11px;
  font-size: 0.82rem; font-weight: 700; cursor: pointer;
}
.zone-btn.active {
  border-color: var(--accent);
  background: rgba(0,229,255,0.12);
}
.swatch {
  width: 15px; height: 15px; border-radius: 50%;
  border: 1.5px solid rgba(255,255,255,0.65); flex-shrink: 0;
}

/* Sliders */
.slider-group { margin-bottom: 12px; }
.slider-group:last-child { margin-bottom: 2px; }
.slider-lbl {
  display: flex; justify-content: space-between;
  font-size: 0.8rem; font-weight: 700; margin-bottom: 5px; color: #d6e3ff;
}
.slider-val { color: var(--accent); font-variant-numeric: tabular-nums; }
input[type=range] {
  -webkit-appearance: none; appearance: none;
  width: 100%; height: 14px; border-radius: 999px;
  background: #273352; outline: none; margin: 3px 0;
  border: 1px solid rgba(255,255,255,0.15);
}
input[type=range]::-webkit-slider-thumb {
  -webkit-appearance: none; appearance: none;
  width: 26px; height: 26px; border-radius: 50%;
  background: #fff; border: 3px solid #0e1526;
  box-shadow: 0 2px 8px rgba(0,0,0,0.55); cursor: pointer;
}
#slHue {
  background: linear-gradient(to right, #ff0000 0%, #ffff00 17%, #00ff00 33%, #00ffff 50%, #0000ff 67%, #ff00ff 83%, #ff0000 100%);
}
.divider { height: 1px; background: var(--border); margin: 13px 0; }

/* Toggle Switches */
.toggles { display: grid; grid-template-columns: 1fr 1fr; gap: 9px; }
.tog {
  display: flex; align-items: center; justify-content: space-between;
  background: var(--card2); padding: 10px 12px; border-radius: 11px;
  border: 1px solid var(--border); font-size: 0.83rem; font-weight: 700;
  cursor: pointer;
}
.tog input { width: 18px; height: 18px; accent-color: var(--accent); }

/* Background Cropper & Uploader */
.file-drop {
  display: block; text-align: center; padding: 13px 14px;
  border: 1.5px dashed rgba(0,229,255,0.45); border-radius: 13px;
  background: rgba(0,229,255,0.06); color: #fff;
  font-weight: 800; font-size: 0.9rem; cursor: pointer;
  margin-bottom: 12px;
}
.file-drop:active { transform: scale(0.99); }
.crop-wrap {
  display: none; margin-bottom: 12px;
}
#bgCropCanvas {
  width: 100%; aspect-ratio: 16 / 9; display: block;
  border-radius: 12px; border: 1px solid rgba(255,255,255,0.2);
  background: #070a14; touch-action: none; cursor: grab;
  margin-bottom: 10px;
}
.hint-txt {
  font-size: 0.76rem; color: var(--muted); margin: 0 0 10px 0; text-align: center;
}

/* Forms & Buttons */
.field { margin-bottom: 12px; }
.field label { display: block; font-size: 0.8rem; font-weight: 700; color: var(--muted); margin-bottom: 5px; }
.field input, .field select {
  width: 100%; padding: 11px 12px; border-radius: 11px;
  border: 1px solid rgba(255,255,255,0.18); background: #0d1324;
  color: #fff; font-size: 0.95rem; outline: none;
}
.field input:focus, .field select:focus { border-color: var(--accent); }
.btn {
  width: 100%; padding: 12px 16px; border-radius: 12px; border: none;
  font-size: 0.95rem; font-weight: 800; cursor: pointer;
  background: linear-gradient(135deg, #00d2ff, #0077ff);
  color: #fff; box-shadow: 0 4px 14px rgba(0,140,255,0.35);
}
.btn:disabled { opacity: 0.55; cursor: default; }
.btn.sec {
  background: var(--card2); border: 1px solid var(--border);
  box-shadow: none; color: var(--text); margin-bottom: 10px;
}
.btn.danger {
  background: rgba(255,79,109,0.14); border: 1px solid rgba(255,79,109,0.4);
  box-shadow: none; color: #ff8da1; margin-top: 10px;
}
.btn:active { transform: scale(0.985); }
.net-list { max-height: 210px; overflow-y: auto; margin-bottom: 10px; display: none; }
.net-item {
  display: flex; justify-content: space-between; align-items: center;
  padding: 10px 12px; background: #0e1526; border: 1px solid var(--border);
  border-radius: 10px; margin-bottom: 6px; cursor: pointer; font-size: 0.88rem;
}
.net-item:hover { border-color: var(--accent); }
.status-grid {
  display: grid; grid-template-columns: 1fr 1fr; gap: 8px;
  font-size: 0.8rem;
}
.stat-cell {
  background: #0e1526; padding: 9px 11px; border-radius: 10px;
  border: 1px solid var(--border);
}
.stat-k { color: var(--muted); font-size: 0.72rem; margin-bottom: 2px; }
.stat-v { font-weight: 700; word-break: break-all; }
.toast {
  position: fixed; bottom: 14px; left: 50%; transform: translateX(-50%);
  background: #16233f; color: #fff; border: 1px solid var(--accent);
  padding: 9px 18px; border-radius: 999px; font-size: 0.83rem; font-weight: 700;
  box-shadow: 0 6px 20px rgba(0,0,0,0.5); opacity: 0; pointer-events: none;
  transition: opacity 0.2s; z-index: 99; white-space: nowrap;
}
.toast.show { opacity: 1; }
</style>
</head>
<body>
<div class="wrap">
  <div class="hdr">
    <div>
      <div class="title">M5Stack Tab5 Clock</div>
      <div class="sub" id="subTime">Syncing status...</div>
    </div>
    <div class="badge ap" id="connBadge">Portal Active</div>
  </div>

  <!-- Emergency Air Raid Ringing / Snooze Banner -->
  <div class="alm-banner" id="almBanner">
    <div class="alm-ban-hdr">
      <span id="almBanTitle">AIR RAID ALARM RINGING!</span>
      <span id="almBanSub" style="font-size:0.78rem;opacity:0.9"></span>
    </div>
    <div class="alm-ban-btns" id="almBanRingBtns">
      <button class="btn warn" type="button" id="btnBanSnooze" onclick="alarmAction('snooze')">Snooze</button>
      <button class="btn stop-red" type="button" onclick="alarmAction('stop')">Stop Alarm</button>
    </div>
    <div id="almBanSnzBtns" style="display:none">
      <button class="btn sec" style="margin:0" type="button" onclick="alarmAction('stop')">Cancel Snooze</button>
    </div>
  </div>

  <!-- Live Color & Background Preview -->
  <div class="preview-box" id="pvBox">
    <div class="pv-dim" id="pvDim"></div>
    <div class="pv-inner">
      <div class="pv-date" id="pvDate">THURSDAY, DEC 17</div>
      <div class="pv-clock" id="pvClock">
        <span id="pvHr">09</span><span id="pvC1">:</span><span id="pvMn">30</span><span id="pvC2">:</span><span class="pv-sec" id="pvSc">45</span>
      </div>
    </div>
  </div>

  <!-- Mode Tabs -->
  <div class="tabs">
    <button class="tab-btn active" id="tabColorsBtn" onclick="switchTab('colors')">Colors</button>
    <button class="tab-btn" id="tabAlarmBtn" onclick="switchTab('alarm')">Alarm<span id="tabAlmDot" class="tab-dot" style="display:none"></span></button>
    <button class="tab-btn" id="tabBgBtn" onclick="switchTab('bg')">Backgrd</button>
    <button class="tab-btn" id="tabWifiBtn" onclick="switchTab('wifi')">Wi-Fi</button>
  </div>

  <!-- TAB 1: COLOR SLIDERS -->
  <div class="panel active" id="panelColors">
    <div class="card">
      <div class="card-title">
        <span>Clock Number Style</span>
        <span id="fontStyleBadge" style="color:var(--accent);font-size:0.75rem">7-SEGMENT</span>
      </div>
      <div class="font-grid">
        <button class="font-opt active" type="button" id="btnFont0" onclick="selectFontStyle(0)">
          <div class="font-sample seg">12:45</div>
          <div class="font-name">7-Segment Neon</div>
          <div class="font-sub">Classic glowing LED</div>
        </button>
        <button class="font-opt" type="button" id="btnFont1" onclick="selectFontStyle(1)">
          <div class="font-sample gls">12:45</div>
          <div class="font-name">Bold Liquid Glass</div>
          <div class="font-sub">3D refractive glass</div>
        </button>
      </div>
    </div>

    <div class="card">
      <div class="card-title">
        <span>Color Zone &amp; Sliders</span>
        <span id="activeZoneLabel" style="color:var(--accent)">HOURS</span>
      </div>

      <div class="zones">
        <button class="zone-btn active" data-zone="hr" onclick="selectZone('hr')"><span class="swatch" id="sw_hr"></span>Hours</button>
        <button class="zone-btn" data-zone="mn" onclick="selectZone('mn')"><span class="swatch" id="sw_mn"></span>Minutes</button>
        <button class="zone-btn" data-zone="sc" onclick="selectZone('sc')"><span class="swatch" id="sw_sc"></span>Seconds</button>
        <button class="zone-btn" data-zone="cl" onclick="selectZone('cl')"><span class="swatch" id="sw_cl"></span>Colons</button>
        <button class="zone-btn" data-zone="dt" onclick="selectZone('dt')"><span class="swatch" id="sw_dt"></span>Date</button>
        <button class="zone-btn" data-zone="bg" onclick="selectZone('bg')"><span class="swatch" id="sw_bg"></span>Backgrd</button>
      </div>

      <!-- HSL Sliders -->
      <div class="slider-group">
        <div class="slider-lbl"><span>Hue</span><span class="slider-val" id="valHue">186°</span></div>
        <input type="range" id="slHue" min="0" max="360" value="186" oninput="onHslInput(false)" onchange="onHslInput(true)">
      </div>
      <div class="slider-group">
        <div class="slider-lbl"><span>Saturation</span><span class="slider-val" id="valSat">100%</span></div>
        <input type="range" id="slSat" min="0" max="100" value="100" oninput="onHslInput(false)" onchange="onHslInput(true)">
      </div>
      <div class="slider-group">
        <div class="slider-lbl"><span>Lightness</span><span class="slider-val" id="valLit">50%</span></div>
        <input type="range" id="slLit" min="0" max="100" value="50" oninput="onHslInput(false)" onchange="onHslInput(true)">
      </div>

      <div class="divider"></div>

      <!-- Fine RGB Sliders -->
      <div class="slider-group">
        <div class="slider-lbl"><span>Red</span><span class="slider-val" id="valR">0</span></div>
        <input type="range" id="slR" min="0" max="255" value="0" style="background:linear-gradient(to right,#1a0505,#ff2a2a)" oninput="onRgbInput(false)" onchange="onRgbInput(true)">
      </div>
      <div class="slider-group">
        <div class="slider-lbl"><span>Green</span><span class="slider-val" id="valG">229</span></div>
        <input type="range" id="slG" min="0" max="255" value="229" style="background:linear-gradient(to right,#051a0a,#1eff6b)" oninput="onRgbInput(false)" onchange="onRgbInput(true)">
      </div>
      <div class="slider-group">
        <div class="slider-lbl"><span>Blue</span><span class="slider-val" id="valB">255</span></div>
        <input type="range" id="slB" min="0" max="255" value="255" style="background:linear-gradient(to right,#050c1a,#2a8aff)" oninput="onRgbInput(false)" onchange="onRgbInput(true)">
      </div>
    </div>

    <!-- Quick Presets & Rainbow -->
    <div class="card">
      <div class="card-title"><span>Theme Presets &amp; Rainbow</span></div>
      <div class="chips" style="margin-bottom:12px">
        <button class="chip" onclick="applyPreset(0)">Neon Cyber</button>
        <button class="chip" onclick="applyPreset(1)">Synthwave</button>
        <button class="chip" onclick="applyPreset(2)">Rainbow Wave</button>
        <button class="chip" onclick="applyPreset(3)">Arcade Mint</button>
        <button class="chip" onclick="applyPreset(4)">Classic LED</button>
        <button class="chip" onclick="applyPreset(5)">Solar Gold</button>
        <button class="chip" onclick="applyPreset(6)">Crystal Glass</button>
      </div>
      <label class="tog" style="margin-bottom:10px">
        <span>Animated Rainbow Digits</span>
        <input type="checkbox" id="chkRainbow" onchange="pushVisuals(true)">
      </label>
      <div class="slider-group">
        <div class="slider-lbl"><span>Rainbow Wave Speed</span><span class="slider-val" id="valRbSpd">35%</span></div>
        <input type="range" id="slRbSpd" min="1" max="100" value="35" oninput="onEffectInput(false)" onchange="onEffectInput(true)">
      </div>
    </div>

    <!-- Display Brightness, Glow & Format -->
    <div class="card">
      <div class="card-title"><span>Display Glow &amp; Format</span></div>
      <div class="slider-group">
        <div class="slider-lbl"><span>Screen Brightness</span><span class="slider-val" id="valBright">88%</span></div>
        <input type="range" id="slBright" min="20" max="255" value="225" oninput="onEffectInput(false)" onchange="onEffectInput(true)">
      </div>
      <div class="slider-group">
        <div class="slider-lbl"><span id="lblGlowTitle">Neon Glow Halo</span><span class="slider-val" id="valGlow">55%</span></div>
        <input type="range" id="slGlow" min="0" max="100" value="55" oninput="onEffectInput(false)" onchange="onEffectInput(true)">
      </div>
      <div class="slider-group" id="grpGhost" style="margin-bottom:13px">
        <div class="slider-lbl"><span>7-Segment Ghost Dimness</span><span class="slider-val" id="valGhost">9%</span></div>
        <input type="range" id="slGhost" min="0" max="35" value="9" oninput="onEffectInput(false)" onchange="onEffectInput(true)">
      </div>

      <div class="toggles">
        <label class="tog"><span>24-Hour Clock</span><input type="checkbox" id="chk24h" onchange="pushVisuals(true)"></label>
        <label class="tog"><span>Show Seconds</span><input type="checkbox" id="chkSec" checked onchange="pushVisuals(true)"></label>
        <label class="tog" style="grid-column:span 2"><span>Flip Display 180° (Upside-Down Stand)</span><input type="checkbox" id="chkFlip" onchange="pushVisuals(true)"></label>
      </div>
    </div>
  </div>

  <!-- TAB 2: ALARM -->
  <div class="panel" id="panelAlarm">
    <div class="card">
      <div class="card-title">
        <span>Daily Wake-Up Alarm</span>
        <span id="almStatusBadge" style="color:var(--muted);font-size:0.76rem">OFF</span>
      </div>

      <label class="tog">
        <span>Enable Daily Alarm</span>
        <input type="checkbox" id="chkAlmEn" onchange="onAlarmToggle()">
      </label>

      <div class="alm-time-hero">
        <div>
          <div style="font-size:0.7rem;font-weight:700;color:var(--muted);margin-bottom:2px">WAKE-UP TIME</div>
          <div class="alm-big-txt" id="almBigReadout">7:00 AM</div>
        </div>
        <input type="time" class="alm-native-in" id="inAlmTime" value="07:00" onchange="onNativeTimeInput()">
      </div>

      <div class="step-grid">
        <div class="step-col">
          <div class="step-lbl">HOUR</div>
          <div class="step-pair">
            <button class="step-btn" type="button" onclick="stepAlarm(23,0)">-</button>
            <button class="step-btn" type="button" onclick="stepAlarm(1,0)">+</button>
          </div>
        </div>
        <div class="step-col">
          <div class="step-lbl">10 MIN</div>
          <div class="step-pair">
            <button class="step-btn" type="button" onclick="stepAlarm(0,-10)">-</button>
            <button class="step-btn" type="button" onclick="stepAlarm(0,10)">+</button>
          </div>
        </div>
        <div class="step-col">
          <div class="step-lbl">1 MIN</div>
          <div class="step-pair">
            <button class="step-btn" type="button" onclick="stepAlarm(0,-1)">-</button>
            <button class="step-btn" type="button" onclick="stepAlarm(0,1)">+</button>
          </div>
        </div>
        <div class="step-col">
          <div class="step-lbl">AM / PM</div>
          <button class="step-btn wide" type="button" id="btnAlmAmPm" onclick="stepAlarm(12,0)">AM</button>
        </div>
      </div>
    </div>

    <div class="card">
      <div class="card-title">
        <span>Alarm Sound &amp; Snooze</span>
        <span id="almSoundBadge" style="color:var(--warn);font-size:0.73rem">Air Raid Siren</span>
      </div>

      <div class="font-grid" style="margin-bottom:13px">
        <button class="font-opt active" type="button" id="btnAlmSnd0" onclick="selectAlarmSound(0)">
          <div class="font-name" style="font-size:0.86rem;margin-bottom:3px">Air Raid Siren</div>
          <div class="font-sub">Dual-rotor mechanical wail</div>
        </button>
        <button class="font-opt" type="button" id="btnAlmSnd1" onclick="selectAlarmSound(1)">
          <div class="font-name" style="font-size:0.86rem;margin-bottom:3px">Morse + Bell</div>
          <div class="font-sub">"WAKE THE HELL UP" · 10 WPM · 1170 Hz</div>
        </button>
      </div>

      <div class="slider-group">
        <div class="slider-lbl"><span>Alarm Volume</span><span class="slider-val" id="valAlmVol">84%</span></div>
        <input type="range" id="slAlmVol" min="20" max="255" value="215" oninput="onAlarmSlider(false)" onchange="onAlarmSlider(true)">
      </div>

      <div class="slider-group" style="margin-bottom:12px">
        <div class="slider-lbl"><span>Snooze Duration</span><span class="slider-val" id="valAlmSnz">9 min</span></div>
        <input type="range" id="slAlmSnz" min="1" max="30" value="9" oninput="onAlarmSlider(false)" onchange="onAlarmSlider(true)">
      </div>

      <label class="tog" style="margin-bottom:14px">
        <span id="lblAlmShake">Shake Clock to Cancel Alarm (IMU)</span>
        <input type="checkbox" id="chkAlmShake" checked onchange="onAlarmToggle()">
      </label>

      <button class="btn siren" type="button" id="btnTestSiren" onclick="toggleSirenTest()">Test Air Raid Siren (6.5s)</button>
    </div>
  </div>

  <!-- TAB 3: BACKGROUND IMAGE UPLOADER -->
  <div class="panel" id="panelBg">
    <div class="card">
      <div class="card-title">
        <span>Upload Background Image</span>
        <span style="color:var(--accent);font-size:0.75rem">1280 × 720 HD</span>
      </div>

      <label class="file-drop">
        <input type="file" id="inBgFile" accept="image/*" style="display:none" onchange="onBgFileSelected(event)">
        Choose Photo or Image from Device...
      </label>

      <div class="crop-wrap" id="cropWrap">
        <canvas id="bgCropCanvas" width="1280" height="720"></canvas>
        <p class="hint-txt">Drag image above to pan, or adjust framing below before uploading</p>

        <div class="field">
          <label>Framing Mode</label>
          <select id="selBgFit" onchange="renderCropCanvas()">
            <option value="cover">Fill Entire Screen (16:9 Cover)</option>
            <option value="contain">Fit Whole Image (Letterbox)</option>
          </select>
        </div>

        <div class="slider-group">
          <div class="slider-lbl"><span>Zoom</span><span class="slider-val" id="valZoom">100%</span></div>
          <input type="range" id="slZoom" min="100" max="250" value="100" oninput="onCropSlider()">
        </div>
        <div class="slider-group">
          <div class="slider-lbl"><span>Pan Horizontal</span><span class="slider-val" id="valPanX">0%</span></div>
          <input type="range" id="slPanX" min="-100" max="100" value="0" oninput="onCropSlider()">
        </div>
        <div class="slider-group" style="margin-bottom:14px">
          <div class="slider-lbl"><span>Pan Vertical</span><span class="slider-val" id="valPanY">0%</span></div>
          <input type="range" id="slPanY" min="-100" max="100" value="0" oninput="onCropSlider()">
        </div>

        <button class="btn" type="button" id="btnUploadBg" onclick="uploadBackground()">Upload &amp; Apply Background to Tab5</button>
      </div>
    </div>

    <div class="card">
      <div class="card-title">
        <span>Background Contrast &amp; Visibility</span>
        <span id="bgStatusBadge" style="font-size:0.74rem;color:var(--muted)">Solid Color</span>
      </div>

      <label class="tog" style="margin-bottom:12px">
        <span>Show Uploaded Background Image</span>
        <input type="checkbox" id="chkUseBgImg" onchange="pushBgOpts(true)">
      </label>

      <div class="slider-group">
        <div class="slider-lbl"><span>Photo Dimming (Boosts Digit Contrast)</span><span class="slider-val" id="valBgDim">35%</span></div>
        <input type="range" id="slBgDim" min="0" max="90" value="35" oninput="onBgDimInput(false)" onchange="onBgDimInput(true)">
      </div>

      <button class="btn danger" type="button" id="btnClearBg" style="display:none" onclick="clearBackground()">Delete Uploaded Image (Revert to Solid Color)</button>
    </div>
  </div>

  <!-- TAB 3: WI-FI & TIME -->
  <div class="panel" id="panelWifi">
    <div class="card">
      <div class="card-title"><span>Network &amp; NTP Status</span></div>
      <div class="status-grid">
        <div class="stat-cell"><div class="stat-k">Wi-Fi Status</div><div class="stat-v" id="stWifi">--</div></div>
        <div class="stat-cell"><div class="stat-k">LAN IP Address</div><div class="stat-v" id="stIp">--</div></div>
        <div class="stat-cell"><div class="stat-k">Setup AP IP</div><div class="stat-v" id="stAp">192.168.4.1</div></div>
        <div class="stat-cell"><div class="stat-k">NTP Clock Sync</div><div class="stat-v" id="stNtp">--</div></div>
      </div>
    </div>

    <div class="card">
      <div class="card-title"><span>Configure Wi-Fi &amp; Timezone</span></div>
      <button class="btn sec" type="button" id="btnScan" onclick="scanNetworks()">Scan Nearby Wi-Fi Networks</button>
      <div class="net-list" id="netList"></div>

      <div class="field">
        <label>Wi-Fi Network Name (SSID)</label>
        <input type="text" id="inSsid" placeholder="Enter Wi-Fi SSID" autocomplete="off">
      </div>
      <div class="field">
        <label>Wi-Fi Password</label>
        <input type="password" id="inPass" placeholder="Enter Wi-Fi Password (leave blank if open)">
      </div>
      <label class="tog" style="margin-bottom:12px;padding:8px 12px">
        <span>Show Password</span>
        <input type="checkbox" onchange="document.getElementById('inPass').type=this.checked?'text':'password'">
      </label>

      <div class="field">
        <label>Timezone (Auto-DST)</label>
        <select id="selTz" onchange="onTzSelect()">
          <option value="PST8PDT,M3.2.0,M11.1.0">US Pacific (Los Angeles / Seattle)</option>
          <option value="MST7MDT,M3.2.0,M11.1.0">US Mountain (Denver)</option>
          <option value="MST7">US Arizona (Phoenix - No DST)</option>
          <option value="CST6CDT,M3.2.0,M11.1.0">US Central (Chicago / Dallas)</option>
          <option value="EST5EDT,M3.2.0,M11.1.0">US Eastern (New York / Miami)</option>
          <option value="AKST9AKDT,M3.2.0,M11.1.0">US Alaska</option>
          <option value="HST10">US Hawaii</option>
          <option value="UTC0">UTC / GMT</option>
          <option value="GMT0BST,M3.5.0/1,M10.5.0">UK (London)</option>
          <option value="CET-1CEST,M3.5.0,M10.5.0/3">Central Europe (Paris / Berlin)</option>
          <option value="JST-9">Japan (Tokyo)</option>
          <option value="CST-8">China / Singapore / Perth</option>
          <option value="AEST-10AEDT,M10.1.0,M4.1.0/3">Australia Eastern (Sydney)</option>
          <option value="custom">Custom POSIX TZ String...</option>
        </select>
      </div>
      <div class="field" id="customTzWrap" style="display:none">
        <label>Custom POSIX Timezone</label>
        <input type="text" id="inCustomTz" placeholder="e.g. PST8PDT,M3.2.0,M11.1.0">
      </div>

      <button class="btn" type="button" onclick="saveWifi()">Save &amp; Connect Wi-Fi</button>
    </div>
  </div>
</div>

<div class="toast" id="toast">Saved</div>

<script>
const PRESETS = [
  {hr:[0,229,255], mn:[255,42,133], sc:[166,255,0], cl:[255,184,0], dt:[175,225,255], bg:[6,8,20], rb:false},
  {hr:[255,110,30], mn:[255,32,150], sc:[0,240,255], cl:[255,210,60], dt:[245,180,255], bg:[14,5,28], rb:false},
  {hr:[0,229,255], mn:[255,42,133], sc:[166,255,0], cl:[255,255,255], dt:[210,230,255], bg:[5,7,15], rb:true},
  {hr:[0,255,170], mn:[0,195,255], sc:[255,220,40], cl:[0,255,210], dt:[170,255,230], bg:[4,14,18], rb:false},
  {hr:[255,38,24], mn:[255,38,24], sc:[255,110,20], cl:[255,60,30], dt:[255,135,110], bg:[8,2,2], rb:false},
  {hr:[255,196,0], mn:[255,125,0], sc:[255,70,50], cl:[255,230,110], dt:[255,225,170], bg:[14,8,3], rb:false},
  {hr:[215,245,255], mn:[200,235,255], sc:[175,230,255], cl:[235,250,255], dt:[230,245,255], bg:[10,16,32], rb:false, font:1}
];

const ZONE_NAMES = {hr:'HOURS', mn:'MINUTES', sc:'SECONDS', cl:'COLONS', dt:'DATE TEXT', bg:'BACKGROUND'};
let activeZone = 'hr';
let fontStyle = 0;
let lastVisualEditMs = 0;
let colors = {
  hr:[0,229,255], mn:[255,42,133], sc:[166,255,0],
  cl:[255,184,0], dt:[175,225,255], bg:[6,8,20]
};
let hasBgImg = false;
let loadedBgVer = 0;
let firstLoad = true;
let pushTimer = null;
let pendingSave = false;
let bgOptTimer = null;
let bgOptPendingSave = false;

// Alarm UI state
let almHr = 7;
let almMn = 0;
let almSnd = 0;
let almTesting = false;
let almTestTimer = null;
let almTimer = null;
let almPendingSave = false;
let lastAlmEditMs = 0;

// Client-side image cropper state
let selectedImg = null;
let isDraggingCrop = false;
let dragStartX = 0, dragStartY = 0, dragBasePanX = 0, dragBasePanY = 0;

function showToast(msg) {
  const t = document.getElementById('toast');
  t.textContent = msg;
  t.classList.add('show');
  clearTimeout(t._tm);
  t._tm = setTimeout(() => t.classList.remove('show'), 2300);
}

function switchTab(name) {
  document.getElementById('tabColorsBtn').classList.toggle('active', name==='colors');
  document.getElementById('tabAlarmBtn').classList.toggle('active', name==='alarm');
  document.getElementById('tabBgBtn').classList.toggle('active', name==='bg');
  document.getElementById('tabWifiBtn').classList.toggle('active', name==='wifi');
  document.getElementById('panelColors').classList.toggle('active', name==='colors');
  document.getElementById('panelAlarm').classList.toggle('active', name==='alarm');
  document.getElementById('panelBg').classList.toggle('active', name==='bg');
  document.getElementById('panelWifi').classList.toggle('active', name==='wifi');
}

function rgbCss(arr) { return 'rgb(' + arr[0] + ',' + arr[1] + ',' + arr[2] + ')'; }

function rgbToHsl(r, g, b) {
  r /= 255; g /= 255; b /= 255;
  const max = Math.max(r, g, b), min = Math.min(r, g, b);
  let h = 0, s = 0, l = (max + min) / 2;
  if (max !== min) {
    const d = max - min;
    s = l > 0.5 ? d / (2 - max - min) : d / (max + min);
    switch (max) {
      case r: h = (g - b) / d + (g < b ? 6 : 0); break;
      case g: h = (b - r) / d + 2; break;
      case b: h = (r - g) / d + 4; break;
    }
    h /= 6;
  }
  return [Math.round(h * 360), Math.round(s * 100), Math.round(l * 100)];
}

function hslToRgb(h, s, l) {
  h /= 360; s /= 100; l /= 100;
  let r, g, b;
  if (s === 0) { r = g = b = l; }
  else {
    const hue2rgb = (p, q, t) => {
      if (t < 0) t += 1;
      if (t > 1) t -= 1;
      if (t < 1/6) return p + (q - p) * 6 * t;
      if (t < 1/2) return q;
      if (t < 2/3) return p + (q - p) * (2/3 - t) * 6;
      return p;
    };
    const q = l < 0.5 ? l * (1 + s) : l + s - l * s;
    const p = 2 * l - q;
    r = hue2rgb(p, q, h + 1/3);
    g = hue2rgb(p, q, h);
    b = hue2rgb(p, q, h - 1/3);
  }
  return [Math.round(r * 255), Math.round(g * 255), Math.round(b * 255)];
}

function syncSlidersFromZone() {
  const c = colors[activeZone];
  const hsl = rgbToHsl(c[0], c[1], c[2]);
  document.getElementById('slHue').value = hsl[0];
  document.getElementById('slSat').value = hsl[1];
  document.getElementById('slLit').value = hsl[2];
  document.getElementById('slR').value = c[0];
  document.getElementById('slG').value = c[1];
  document.getElementById('slB').value = c[2];
  updateSliderLabels(hsl[0], hsl[1], hsl[2], c[0], c[1], c[2]);
  updateSwatchesAndPreview();
}

function updateSliderLabels(h, s, l, r, g, b) {
  document.getElementById('valHue').textContent = h + '°';
  document.getElementById('valSat').textContent = s + '%';
  document.getElementById('valLit').textContent = l + '%';
  document.getElementById('valR').textContent = r;
  document.getElementById('valG').textContent = g;
  document.getElementById('valB').textContent = b;
  document.getElementById('slSat').style.background =
    `linear-gradient(to right, hsl(${h},0%,${l}%), hsl(${h},100%,${l}%))`;
  document.getElementById('slLit').style.background =
    `linear-gradient(to right, #000, hsl(${h},${s}%,50%), #fff)`;
}

function updateSwatchesAndPreview() {
  for (const k of Object.keys(colors)) {
    document.getElementById('sw_' + k).style.background = rgbCss(colors[k]);
  }
  const glow = parseInt(document.getElementById('slGlow').value) || 0;
  const blur = Math.round(glow * 0.22);
  const pv = document.getElementById('pvBox');
  const pvDim = document.getElementById('pvDim');
  const useImg = hasBgImg && document.getElementById('chkUseBgImg').checked;
  const dimPct = parseInt(document.getElementById('slBgDim').value) || 0;

  pv.style.backgroundColor = rgbCss(colors.bg);
  if (useImg && loadedBgVer > 0) {
    pv.style.backgroundImage = `url('/api/bg-image?v=${loadedBgVer}')`;
    pvDim.style.background = `rgba(0,0,0,${(dimPct / 100).toFixed(2)})`;
  } else {
    pv.style.backgroundImage = 'none';
    pvDim.style.background = 'rgba(0,0,0,0)';
  }

  const isGlass = (fontStyle === 1);
  document.getElementById('pvClock').classList.toggle('glass', isGlass);
  document.getElementById('btnFont0').classList.toggle('active', !isGlass);
  document.getElementById('btnFont1').classList.toggle('active', isGlass);
  document.getElementById('fontStyleBadge').textContent = isGlass ? 'LIQUID GLASS' : '7-SEGMENT';
  document.getElementById('lblGlowTitle').textContent = isGlass ? 'Glass Rim & Specular Brilliance' : 'Neon Glow Halo';
  document.getElementById('grpGhost').style.display = isGlass ? 'none' : '';

  const setSpan = (id, col) => {
    const el = document.getElementById(id);
    if (isGlass) {
      const gr = Math.round(col[0] * 0.55 + 255 * 0.45);
      const gg = Math.round(col[1] * 0.55 + 255 * 0.45);
      const gb = Math.round(col[2] * 0.55 + 255 * 0.45);
      el.style.color = `rgba(${gr},${gg},${gb},0.88)`;
      el.style.textShadow = `-1px -1.5px 0 rgba(255,255,255,0.9), 0 4px 10px rgba(0,0,0,0.58)` +
        (blur > 0 ? `, 0 0 ${blur}px rgba(${col[0]},${col[1]},${col[2]},0.65)` : '');
    } else {
      el.style.color = rgbCss(col);
      el.style.textShadow = blur > 0 ? `0 0 ${blur}px ${rgbCss(col)}` : 'none';
    }
  };
  setSpan('pvHr', colors.hr);
  setSpan('pvMn', colors.mn);
  setSpan('pvSc', colors.sc);
  setSpan('pvC1', colors.cl);
  setSpan('pvC2', colors.cl);
  document.getElementById('pvDate').style.color = rgbCss(colors.dt);
  const showSec = document.getElementById('chkSec').checked;
  document.getElementById('pvC2').style.display = showSec ? '' : 'none';
  document.getElementById('pvSc').style.display = showSec ? '' : 'none';
}

function selectZone(z) {
  activeZone = z;
  document.getElementById('activeZoneLabel').textContent = ZONE_NAMES[z];
  document.querySelectorAll('.zone-btn').forEach(b => b.classList.toggle('active', b.dataset.zone === z));
  syncSlidersFromZone();
}

function onHslInput(save) {
  const h = parseInt(document.getElementById('slHue').value);
  const s = parseInt(document.getElementById('slSat').value);
  const l = parseInt(document.getElementById('slLit').value);
  const rgb = hslToRgb(h, s, l);
  colors[activeZone] = rgb;
  document.getElementById('slR').value = rgb[0];
  document.getElementById('slG').value = rgb[1];
  document.getElementById('slB').value = rgb[2];
  updateSliderLabels(h, s, l, rgb[0], rgb[1], rgb[2]);
  updateSwatchesAndPreview();
  if (selectedImg) renderCropCanvas();
  pushVisuals(save);
}

function onRgbInput(save) {
  const r = parseInt(document.getElementById('slR').value);
  const g = parseInt(document.getElementById('slG').value);
  const b = parseInt(document.getElementById('slB').value);
  colors[activeZone] = [r, g, b];
  const hsl = rgbToHsl(r, g, b);
  document.getElementById('slHue').value = hsl[0];
  document.getElementById('slSat').value = hsl[1];
  document.getElementById('slLit').value = hsl[2];
  updateSliderLabels(hsl[0], hsl[1], hsl[2], r, g, b);
  updateSwatchesAndPreview();
  if (selectedImg) renderCropCanvas();
  pushVisuals(save);
}

function onEffectInput(save) {
  const br = parseInt(document.getElementById('slBright').value);
  document.getElementById('valBright').textContent = Math.round(br * 100 / 255) + '%';
  document.getElementById('valGlow').textContent = document.getElementById('slGlow').value + '%';
  document.getElementById('valGhost').textContent = document.getElementById('slGhost').value + '%';
  document.getElementById('valRbSpd').textContent = document.getElementById('slRbSpd').value + '%';
  updateSwatchesAndPreview();
  pushVisuals(save);
}

function selectFontStyle(f) {
  fontStyle = f ? 1 : 0;
  lastVisualEditMs = Date.now();
  updateSwatchesAndPreview();
  pushVisuals(true);
}

function applyPreset(idx) {
  const p = PRESETS[idx];
  colors.hr = [...p.hr]; colors.mn = [...p.mn]; colors.sc = [...p.sc];
  colors.cl = [...p.cl]; colors.dt = [...p.dt]; colors.bg = [...p.bg];
  if (p.font !== undefined) fontStyle = p.font;
  document.getElementById('chkRainbow').checked = p.rb;
  lastVisualEditMs = Date.now();
  syncSlidersFromZone();
  pushVisuals(true);
}

function pushVisuals(saveNow) {
  lastVisualEditMs = Date.now();
  if (saveNow) pendingSave = true;
  if (pushTimer) return;
  pushTimer = setTimeout(async () => {
    pushTimer = null;
    const doSave = pendingSave ? '1' : '0';
    pendingSave = false;
    updateSwatchesAndPreview();
    renderAlarmControls();
    const p = new URLSearchParams();
    for (const k of Object.keys(colors)) {
      p.set(k + 'R', colors[k][0]);
      p.set(k + 'G', colors[k][1]);
      p.set(k + 'B', colors[k][2]);
    }
    p.set('font', fontStyle);
    p.set('bright', document.getElementById('slBright').value);
    p.set('glow', document.getElementById('slGlow').value);
    p.set('ghost', document.getElementById('slGhost').value);
    p.set('rainbow', document.getElementById('chkRainbow').checked ? '1' : '0');
    p.set('rbSpd', document.getElementById('slRbSpd').value);
    p.set('use24h', document.getElementById('chk24h').checked ? '1' : '0');
    p.set('showSec', document.getElementById('chkSec').checked ? '1' : '0');
    p.set('flip', document.getElementById('chkFlip').checked ? '1' : '0');
    p.set('save', doSave);
    try {
      await fetch('/api/colors', {method:'POST', body:p});
      if (doSave === '1') showToast('Colors saved to Tab5');
    } catch (e) {}
  }, saveNow ? 10 : 55);
}

/* --- Background Image Framing, Upload & Dimming --- */
function onBgFileSelected(ev) {
  const file = ev.target.files && ev.target.files[0];
  if (!file) return;
  const reader = new FileReader();
  reader.onload = e => {
    const img = new Image();
    img.onload = () => {
      selectedImg = img;
      document.getElementById('slZoom').value = 100;
      document.getElementById('slPanX').value = 0;
      document.getElementById('slPanY').value = 0;
      document.getElementById('valZoom').textContent = '100%';
      document.getElementById('valPanX').textContent = '0%';
      document.getElementById('valPanY').textContent = '0%';
      document.getElementById('cropWrap').style.display = 'block';
      renderCropCanvas();
    };
    img.onerror = () => showToast('Unsupported image file');
    img.src = e.target.result;
  };
  reader.readAsDataURL(file);
}

function onCropSlider() {
  document.getElementById('valZoom').textContent = document.getElementById('slZoom').value + '%';
  document.getElementById('valPanX').textContent = document.getElementById('slPanX').value + '%';
  document.getElementById('valPanY').textContent = document.getElementById('slPanY').value + '%';
  renderCropCanvas();
}

function renderCropCanvas() {
  if (!selectedImg) return;
  const cv = document.getElementById('bgCropCanvas');
  const ctx = cv.getContext('2d');
  const W = 1280, H = 720;

  ctx.fillStyle = rgbCss(colors.bg);
  ctx.fillRect(0, 0, W, H);

  const fit = document.getElementById('selBgFit').value;
  const zoom = (parseInt(document.getElementById('slZoom').value) || 100) / 100;
  const panX = (parseInt(document.getElementById('slPanX').value) || 0) / 100;
  const panY = (parseInt(document.getElementById('slPanY').value) || 0) / 100;

  const iw = selectedImg.naturalWidth || selectedImg.width;
  const ih = selectedImg.naturalHeight || selectedImg.height;
  if (!iw || !ih) return;

  const baseScale = (fit === 'contain') ? Math.min(W / iw, H / ih) : Math.max(W / iw, H / ih);
  const scale = baseScale * zoom;
  const dw = iw * scale;
  const dh = ih * scale;

  const maxShiftX = Math.max(0, (dw - W) * 0.5);
  const maxShiftY = Math.max(0, (dh - H) * 0.5);
  const dx = (W - dw) * 0.5 - panX * maxShiftX;
  const dy = (H - dh) * 0.5 - panY * maxShiftY;

  ctx.imageSmoothingEnabled = true;
  ctx.imageSmoothingQuality = 'high';
  ctx.drawImage(selectedImg, dx, dy, dw, dh);
}

// Drag-to-pan directly on the 16:9 crop preview canvas
(function initCanvasDrag() {
  const cv = document.getElementById('bgCropCanvas');
  const pt = e => e.touches && e.touches.length ? e.touches[0] : e;
  const start = e => {
    if (!selectedImg) return;
    isDraggingCrop = true;
    const p = pt(e);
    dragStartX = p.clientX;
    dragStartY = p.clientY;
    dragBasePanX = parseInt(document.getElementById('slPanX').value) || 0;
    dragBasePanY = parseInt(document.getElementById('slPanY').value) || 0;
  };
  const move = e => {
    if (!isDraggingCrop || !selectedImg) return;
    if (e.cancelable) e.preventDefault();
    const p = pt(e);
    const rect = cv.getBoundingClientRect();
    const nx = Math.max(-100, Math.min(100, Math.round(dragBasePanX - ((p.clientX - dragStartX) / Math.max(1, rect.width)) * 200)));
    const ny = Math.max(-100, Math.min(100, Math.round(dragBasePanY - ((p.clientY - dragStartY) / Math.max(1, rect.height)) * 200)));
    document.getElementById('slPanX').value = nx;
    document.getElementById('slPanY').value = ny;
    onCropSlider();
  };
  const end = () => { isDraggingCrop = false; };
  cv.addEventListener('mousedown', start);
  window.addEventListener('mousemove', move);
  window.addEventListener('mouseup', end);
  cv.addEventListener('touchstart', start, {passive:true});
  cv.addEventListener('touchmove', move, {passive:false});
  cv.addEventListener('touchend', end);
})();

function dataUrlToBlob(dataUrl) {
  const parts = dataUrl.split(',');
  const byteStr = atob(parts[1]);
  const arr = new Uint8Array(byteStr.length);
  for (let i = 0; i < byteStr.length; i++) arr[i] = byteStr.charCodeAt(i);
  return new Blob([arr], {type: 'image/jpeg'});
}

async function uploadBackground() {
  if (!selectedImg) { showToast('Select an image first'); return; }
  const btn = document.getElementById('btnUploadBg');
  btn.disabled = true;
  btn.textContent = 'Encoding & Uploading 1280×720...';

  try {
    renderCropCanvas();
    const cv = document.getElementById('bgCropCanvas');
    let q = 0.88;
    let blob = dataUrlToBlob(cv.toDataURL('image/jpeg', q));
    if (blob.size > 850000) {
      q = 0.76;
      blob = dataUrlToBlob(cv.toDataURL('image/jpeg', q));
    }

    const fd = new FormData();
    fd.append('bg', blob, 'bg.jpg');
    const r = await fetch('/api/bg-upload', {method:'POST', body:fd});
    const res = await r.json();
    if (res && res.ok) {
      hasBgImg = true;
      loadedBgVer = res.ver || (loadedBgVer + 1);
      document.getElementById('chkUseBgImg').checked = true;
      updateBgUiStatus(true, res.bytes || blob.size);
      updateSwatchesAndPreview();
    renderAlarmControls();
      showToast('Background applied on Tab5!');
    } else {
      showToast('Upload error: ' + ((res && res.err) || 'Failed'));
    }
  } catch (e) {
    showToast('Upload failed — check connection');
  }

  btn.disabled = false;
  btn.textContent = 'Upload & Apply Background to Tab5';
}

function updateBgUiStatus(hasFile, byteCount) {
  hasBgImg = hasFile;
  const badge = document.getElementById('bgStatusBadge');
  const clearBtn = document.getElementById('btnClearBg');
  const useChk = document.getElementById('chkUseBgImg');
  if (hasFile) {
    const kb = Math.max(1, Math.round((byteCount || 0) / 1024));
    badge.textContent = useChk.checked ? ('Photo Active (' + kb + ' KB)') : ('Photo Saved (' + kb + ' KB, Off)');
    badge.style.color = useChk.checked ? 'var(--ok)' : 'var(--warn)';
    clearBtn.style.display = 'block';
  } else {
    badge.textContent = 'Solid Color';
    badge.style.color = 'var(--muted)';
    clearBtn.style.display = 'none';
  }
}

function onBgDimInput(save) {
  document.getElementById('valBgDim').textContent = document.getElementById('slBgDim').value + '%';
  updateSwatchesAndPreview();
  pushBgOpts(save);
}

function pushBgOpts(saveNow) {
  if (saveNow) bgOptPendingSave = true;
  if (bgOptTimer) return;
  bgOptTimer = setTimeout(async () => {
    bgOptTimer = null;
    const doSave = bgOptPendingSave ? '1' : '0';
    bgOptPendingSave = false;
    updateSwatchesAndPreview();
    renderAlarmControls();
    const p = new URLSearchParams();
    p.set('useBgImg', document.getElementById('chkUseBgImg').checked ? '1' : '0');
    p.set('bgDim', document.getElementById('slBgDim').value);
    p.set('save', doSave);
    try {
      await fetch('/api/bg-opts', {method:'POST', body:p});
      if (doSave === '1') {
        loadState();
        showToast('Background settings saved');
      }
    } catch (e) {}
  }, saveNow ? 10 : 55);
}

async function clearBackground() {
  try {
    await fetch('/api/bg-clear', {method:'POST'});
    hasBgImg = false;
    document.getElementById('chkUseBgImg').checked = false;
    updateBgUiStatus(false, 0);
    updateSwatchesAndPreview();
    renderAlarmControls();
    showToast('Background image deleted');
  } catch (e) {
    showToast('Could not delete image');
  }
}

function onTzSelect() {
  const v = document.getElementById('selTz').value;
  document.getElementById('customTzWrap').style.display = (v === 'custom') ? 'block' : 'none';
}

/* --- Air Raid Alarm Controls --- */
function formatAlarmText(h24, m) {
  const use24 = document.getElementById('chk24h').checked;
  const mm = String(m).padStart(2, '0');
  if (use24) return String(h24).padStart(2, '0') + ':' + mm;
  const pm = h24 >= 12;
  let h12 = h24 % 12;
  if (h12 === 0) h12 = 12;
  return h12 + ':' + mm + (pm ? ' PM' : ' AM');
}

function renderAlarmControls(s) {
  const hh = String(almHr).padStart(2, '0');
  const mm = String(almMn).padStart(2, '0');
  const timeIn = document.getElementById('inAlmTime');
  if (document.activeElement !== timeIn) {
    timeIn.value = hh + ':' + mm;
  }
  document.getElementById('almBigReadout').textContent = formatAlarmText(almHr, almMn);
  document.getElementById('btnAlmAmPm').textContent = (almHr >= 12) ? 'PM' : 'AM';

  const vol = parseInt(document.getElementById('slAlmVol').value) || 215;
  const snz = parseInt(document.getElementById('slAlmSnz').value) || 9;
  document.getElementById('valAlmVol').textContent = Math.round(vol * 100 / 255) + '%';
  document.getElementById('valAlmSnz').textContent = snz + ' min';

  const isMorse = (almSnd === 1);
  document.getElementById('btnAlmSnd0').classList.toggle('active', !isMorse);
  document.getElementById('btnAlmSnd1').classList.toggle('active', isMorse);
  document.getElementById('almSoundBadge').textContent = isMorse ? 'Morse 10 WPM · 1170 Hz' : 'Air Raid Siren';

  const en = document.getElementById('chkAlmEn').checked;
  const ringing = !!(s && s.almRinging);
  const snoozing = !!(s && s.almSnoozing);
  const snzRem = (s && s.almSnzRem) ? s.almSnzRem : 0;

  const badge = document.getElementById('almStatusBadge');
  const dot = document.getElementById('tabAlmDot');
  if (ringing) {
    badge.textContent = isMorse ? 'MORSE RINGING!' : 'SIREN RINGING!';
    badge.style.color = 'var(--danger)';
    dot.style.display = 'inline-block';
    dot.className = 'tab-dot ring';
  } else if (snoozing) {
    const rm = Math.floor(snzRem / 60), rs = snzRem % 60;
    badge.textContent = 'SNOOZING (' + rm + 'm ' + String(rs).padStart(2, '0') + 's)';
    badge.style.color = 'var(--warn)';
    dot.style.display = 'inline-block';
    dot.className = 'tab-dot';
  } else if (en) {
    badge.textContent = 'ARMED · ' + formatAlarmText(almHr, almMn);
    badge.style.color = 'var(--ok)';
    dot.style.display = 'inline-block';
    dot.className = 'tab-dot';
  } else {
    badge.textContent = 'OFF';
    badge.style.color = 'var(--muted)';
    dot.style.display = 'none';
  }

  // Emergency banner across all tabs
  const ban = document.getElementById('almBanner');
  const shkEn = document.getElementById('chkAlmShake').checked && (!s || s.imuOk !== false);
  if (ringing) {
    ban.className = 'alm-banner ringing';
    document.getElementById('almBanTitle').textContent = isMorse ? 'WAKE THE HELL UP! (MORSE)' : 'AIR RAID ALARM RINGING!';
    document.getElementById('almBanSub').textContent = formatAlarmText(almHr, almMn) + (shkEn ? ' · Shake clock to cancel' : '');
    document.getElementById('btnBanSnooze').textContent = 'Snooze (' + snz + 'm)';
    document.getElementById('almBanRingBtns').style.display = 'grid';
    document.getElementById('almBanSnzBtns').style.display = 'none';
  } else if (snoozing) {
    ban.className = 'alm-banner snoozing';
    const rm = Math.floor(snzRem / 60), rs = snzRem % 60;
    document.getElementById('almBanTitle').textContent = 'Alarm Snoozed';
    document.getElementById('almBanSub').textContent = 'Rings in ' + rm + 'm ' + String(rs).padStart(2, '0') + 's';
    document.getElementById('almBanRingBtns').style.display = 'none';
    document.getElementById('almBanSnzBtns').style.display = 'block';
  } else {
    ban.className = 'alm-banner';
  }

  // Alarm test button state
  const testBtn = document.getElementById('btnTestSiren');
  if (almTesting) {
    testBtn.textContent = 'Stop Alarm Preview';
    testBtn.className = 'btn stop-red';
  } else {
    testBtn.textContent = isMorse ? 'Test Morse "Wake The Hell Up" (16.6s)' : 'Test Air Raid Siren (6.5s)';
    testBtn.className = 'btn siren';
  }
}

function selectAlarmSound(snd) {
  almSnd = snd ? 1 : 0;
  lastAlmEditMs = Date.now();
  if (almTesting) {
    clearTimeout(almTestTimer);
    almTestTimer = setTimeout(() => { almTesting = false; loadState(); }, almSnd === 1 ? 17100 : 6750);
  }
  renderAlarmControls();
  pushAlarm(true);
}

function onAlarmToggle() {
  lastAlmEditMs = Date.now();
  renderAlarmControls();
  pushAlarm(true);
}

function onNativeTimeInput() {
  const val = document.getElementById('inAlmTime').value;
  if (!val || val.indexOf(':') < 0) return;
  const parts = val.split(':');
  const h = parseInt(parts[0], 10);
  const m = parseInt(parts[1], 10);
  if (!isNaN(h) && !isNaN(m)) {
    almHr = ((h % 24) + 24) % 24;
    almMn = ((m % 60) + 60) % 60;
    document.getElementById('chkAlmEn').checked = true;
    lastAlmEditMs = Date.now();
    renderAlarmControls();
    pushAlarm(true);
  }
}

function stepAlarm(dh, dm) {
  almHr = (almHr + dh + 24) % 24;
  almMn = (almMn + dm + 60) % 60;
  document.getElementById('chkAlmEn').checked = true;
  lastAlmEditMs = Date.now();
  renderAlarmControls();
  pushAlarm(true);
}

function onAlarmSlider(save) {
  lastAlmEditMs = Date.now();
  renderAlarmControls();
  pushAlarm(save);
}

function pushAlarm(saveNow) {
  if (saveNow) almPendingSave = true;
  if (almTimer) return;
  almTimer = setTimeout(async () => {
    almTimer = null;
    const doSave = almPendingSave ? '1' : '0';
    almPendingSave = false;
    const p = new URLSearchParams();
    p.set('en', document.getElementById('chkAlmEn').checked ? '1' : '0');
    p.set('shake', document.getElementById('chkAlmShake').checked ? '1' : '0');
    p.set('snd', almSnd);
    p.set('hr', almHr);
    p.set('mn', almMn);
    p.set('vol', document.getElementById('slAlmVol').value);
    p.set('snz', document.getElementById('slAlmSnz').value);
    p.set('save', doSave);
    try {
      await fetch('/api/alarm', {method:'POST', body:p});
      if (doSave === '1') {
        const en = document.getElementById('chkAlmEn').checked;
        showToast(en ? ('Alarm set for ' + formatAlarmText(almHr, almMn)) : 'Alarm turned off');
      }
    } catch (e) {}
  }, saveNow ? 15 : 65);
}

async function toggleSirenTest() {
  await alarmAction(almTesting ? 'stop_test' : 'test');
}

async function alarmAction(act) {
  const p = new URLSearchParams();
  p.set('action', act);
  try {
    await fetch('/api/alarm-action', {method:'POST', body:p});
    if (act === 'test') {
      almTesting = true;
      renderAlarmControls();
      showToast(almSnd === 1 ? 'Playing 10 WPM Morse "WAKE THE HELL UP"...' : 'Playing Air Raid Siren preview...');
      clearTimeout(almTestTimer);
      almTestTimer = setTimeout(() => { almTesting = false; loadState(); }, almSnd === 1 ? 17100 : 6750);
    } else if (act === 'stop_test') {
      almTesting = false;
      clearTimeout(almTestTimer);
      renderAlarmControls();
      showToast('Alarm preview stopped');
    } else if (act === 'snooze') {
      showToast('Alarm snoozed');
      loadState();
    } else if (act === 'stop') {
      almTesting = false;
      showToast('Alarm stopped');
      loadState();
    }
  } catch (e) {
    showToast('Action failed — check connection');
  }
}

async function loadState() {
  try {
    const r = await fetch('/api/state');
    const s = await r.json();
    if (firstLoad) {
      colors.hr = s.hr; colors.mn = s.mn; colors.sc = s.sc;
      colors.cl = s.cl; colors.dt = s.dt; colors.bg = s.bg;
      fontStyle = (s.font !== undefined) ? s.font : 0;
      document.getElementById('slBright').value = s.bright;
      document.getElementById('slGlow').value = s.glow;
      document.getElementById('slGhost').value = s.ghost;
      document.getElementById('slRbSpd').value = s.rbSpd;
      document.getElementById('chkRainbow').checked = s.rainbow;
      document.getElementById('chk24h').checked = s.use24h;
      document.getElementById('chkSec').checked = s.showSec;
      document.getElementById('chkFlip').checked = s.flip;
      document.getElementById('valBright').textContent = Math.round(s.bright * 100 / 255) + '%';
      document.getElementById('valGlow').textContent = s.glow + '%';
      document.getElementById('valGhost').textContent = s.ghost + '%';
      document.getElementById('valRbSpd').textContent = s.rbSpd + '%';

      document.getElementById('chkUseBgImg').checked = !!s.useBgImg;
      document.getElementById('slBgDim').value = (s.bgDim !== undefined) ? s.bgDim : 35;
      document.getElementById('valBgDim').textContent = document.getElementById('slBgDim').value + '%';

      if (s.almHr !== undefined) almHr = s.almHr;
      if (s.almMn !== undefined) almMn = s.almMn;
      if (s.almSnd !== undefined) almSnd = s.almSnd;
      document.getElementById('chkAlmEn').checked = !!s.almEn;
      if (s.almShake !== undefined) document.getElementById('chkAlmShake').checked = !!s.almShake;
      if (s.imuOk === false) document.getElementById('lblAlmShake').textContent = 'Shake Clock to Cancel Alarm (IMU Not Detected)';
      if (s.almVol !== undefined) document.getElementById('slAlmVol').value = s.almVol;
      if (s.almSnz !== undefined) document.getElementById('slAlmSnz').value = s.almSnz;
      almTesting = !!s.sirenTest;
      renderAlarmControls(s);

      if (s.savedSsid) document.getElementById('inSsid').value = s.savedSsid;

      const sel = document.getElementById('selTz');
      let matched = false;
      for (const opt of sel.options) {
        if (opt.value === s.tz) { sel.value = s.tz; matched = true; break; }
      }
      if (!matched && s.tz) {
        sel.value = 'custom';
        document.getElementById('customTzWrap').style.display = 'block';
        document.getElementById('inCustomTz').value = s.tz;
      }
      loadedBgVer = s.bgVer || 1;
      updateBgUiStatus(!!s.hasBgImg, s.bgBytes || 0);
      syncSlidersFromZone();

      if (!s.wifiConnected && !s.savedSsid) {
        switchTab('wifi');
      }
      firstLoad = false;
    } else {
      if (s.bgVer && s.bgVer !== loadedBgVer) {
        loadedBgVer = s.bgVer;
      }
      if (Date.now() - lastVisualEditMs > 3000 && !pushTimer && s.font !== undefined) {
        fontStyle = s.font;
      }
      updateBgUiStatus(!!s.hasBgImg, s.bgBytes || 0);
      updateSwatchesAndPreview();
    renderAlarmControls();

      if (Date.now() - lastAlmEditMs > 3200 && !almTimer) {
        if (s.almHr !== undefined) almHr = s.almHr;
        if (s.almMn !== undefined) almMn = s.almMn;
        if (s.almSnd !== undefined) almSnd = s.almSnd;
        document.getElementById('chkAlmEn').checked = !!s.almEn;
        if (s.almShake !== undefined) document.getElementById('chkAlmShake').checked = !!s.almShake;
        if (s.almVol !== undefined) document.getElementById('slAlmVol').value = s.almVol;
        if (s.almSnz !== undefined) document.getElementById('slAlmSnz').value = s.almSnz;
      }
      almTesting = !!s.sirenTest;
      renderAlarmControls(s);
    }

    if (s.timeParts) {
      document.getElementById('pvHr').textContent = s.timeParts[0];
      document.getElementById('pvMn').textContent = s.timeParts[1];
      document.getElementById('pvSc').textContent = s.timeParts[2];
    }
    if (s.dateStr) document.getElementById('pvDate').textContent = s.dateStr;
    document.getElementById('subTime').textContent = s.wifiConnected
      ? ('Wi-Fi: ' + s.ssid + ' (' + s.staIp + ')')
      : ('Setup AP: ' + s.apSsid + ' (192.168.4.1)');

    const b = document.getElementById('connBadge');
    if (s.wifiConnected) {
      b.textContent = s.ntpSynced ? 'Wi-Fi + NTP Synced' : 'Wi-Fi Connected';
      b.className = 'badge ok';
    } else {
      b.textContent = 'Setup Mode (AP)';
      b.className = 'badge ap';
    }

    document.getElementById('stWifi').textContent = s.wifiConnected ? (s.ssid + ' (' + s.rssi + ' dBm)') : 'Not Connected';
    document.getElementById('stIp').textContent = s.wifiConnected ? s.staIp : '--';
    document.getElementById('stAp').textContent = s.apActive ? (s.apSsid + ' / ' + s.apIp) : 'Off';
    document.getElementById('stNtp').textContent = s.ntpSynced ? 'Synced' : 'Waiting for Wi-Fi';
  } catch (e) {}
}

async function scanNetworks() {
  const btn = document.getElementById('btnScan');
  const list = document.getElementById('netList');
  btn.textContent = 'Scanning Wi-Fi...';
  btn.disabled = true;
  try {
    const r = await fetch('/api/scan');
    const nets = await r.json();
    list.innerHTML = '';
    list.style.display = 'block';
    if (!nets.length) {
      list.innerHTML = '<div class="net-item">No networks found. Try again.</div>';
    } else {
      nets.forEach(n => {
        const div = document.createElement('div');
        div.className = 'net-item';
        const lock = n.open ? 'Open' : 'Secured';
        div.innerHTML = `<strong></strong><span style="color:var(--muted);font-size:0.78rem">${n.rssi} dBm · ${lock}</span>`;
        div.querySelector('strong').textContent = n.ssid;
        div.onclick = () => {
          document.getElementById('inSsid').value = n.ssid;
          document.getElementById('inPass').focus();
        };
        list.appendChild(div);
      });
    }
  } catch (e) {
    showToast('Scan failed');
  }
  btn.textContent = 'Scan Nearby Wi-Fi Networks';
  btn.disabled = false;
}

async function saveWifi() {
  const ssid = document.getElementById('inSsid').value.trim();
  const pass = document.getElementById('inPass').value;
  let tz = document.getElementById('selTz').value;
  if (tz === 'custom') tz = document.getElementById('inCustomTz').value.trim() || 'UTC0';
  if (!ssid) { showToast('Please enter a Wi-Fi SSID'); return; }

  const p = new URLSearchParams();
  p.set('ssid', ssid);
  p.set('pass', pass);
  p.set('tz', tz);
  showToast('Connecting Tab5 to ' + ssid + '...');
  try {
    await fetch('/api/wifi', {method:'POST', body:p});
  } catch (e) {}
  setTimeout(loadState, 2500);
  setTimeout(loadState, 5500);
  setTimeout(loadState, 9000);
}

loadState();
setInterval(() => { if (!almTesting) loadState(); }, 3000);
</script>
</body>
</html>
)rawliteral";
