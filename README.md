# LiviLarmClok

Video: https://youtu.be/brKPrxSNGcg

Digital alarm clock firmware and 3D-printable 60° desktop stand for the **M5Stack Tab5** (`ESP32-P4`, 5" `1280×720` IPS display).

## Features
- **High-FPS Dual Clock Styles:** Switch between classic glowing **7-Segment Neon** LED digits (with phosphor cross-fade, glow halo, and ghost dimness controls) and **Bold Liquid Glass** 3D refractive digits, with 6-color zone customization, theme presets, and animated rainbow wave mode.
- **Daily Alarm & Synthesis:** Dual-rotor mechanical **Air Raid Siren** or **Morse Code + Bell** synthesis over I2S, configurable snooze, and **BMI270 6-axis IMU shake-to-cancel**.
- **Built-In Mobile Web Studio & Captive Portal:** Live preview, HSL/RGB sliders, alarm setup, `1280×720` custom background photo cropper/uploader (LittleFS), Wi-Fi & NTP sync (with RX8130 hardware RTC backup), and OTA firmware updates (`Tab5-Clock-Setup` AP at `192.168.4.1` or `http://tab5clock.local`).
- **3D-Printable 60° Desktop Stand:** Support-free parametric stand (`3MF`, `STL`, `OpenSCAD`, and Python generator) in [`m5stack-tab5-stand/`](./m5stack-tab5-stand/).

## Prebuilt Binaries (`bin/`)
Prebuilt binaries for the M5Stack Tab5 (`ESP32-P4`, 16 MB Flash) are included in [`bin/`](./bin/):

- **`bin/LiviLarmClok-tab5-merged.bin`** — Complete single-file flash image (bootloader + partition table + firmware) flashable directly at offset `0x0`:
  ```bash
  esptool --chip esp32p4 write-flash 0x0 bin/LiviLarmClok-tab5-merged.bin
  ```
- **`bin/firmware.bin`** — Application partition binary (flash at `0x10000` or upload via OTA update), alongside `bin/bootloader.bin` (`0x2000`) and `bin/partitions.bin` (`0x8000`).

## Building from Source
Requires [PlatformIO](https://platformio.org/):

```bash
# Compile firmware
pio run

# Compile and flash over USB
pio run -t upload
```
