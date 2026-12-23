# M5Stack Tab5 — 3D-Printable 60° Desktop Stand

A one-piece, **100% support-free** desktop cradle engineered specifically for the **M5Stack Tab5** (`128.0 × 80.0 × 12.0 mm` standalone unit and `128.0 × 80.0 × 26.7 mm` kit with the rear removable **NP-F550 battery**).

![M5Stack Tab5 Installed Hero Render](./tab5_installed_hero.png)

![M5Stack Tab5 4-Angle Installed Assembly Sheet](./tab5_installed_4views.png)

![M5Stack Tab5 Engineering Cross-Section](./preview_views.png)

## Files Included
- **`m5stack_tab5_stand.3mf`** — Native millimeter 3MF project file (drag-and-drop directly into **Bambu Studio**, OrcaSlicer, or PrusaSlicer).
- **`m5stack_tab5_stand.stl`** — Universal binary STL mesh (`1,112` triangles, verified watertight 2-manifold, `0` non-manifold or boundary edges).
- **`m5stack_tab5_stand.scad`** — Parametric OpenSCAD source for customizing tilt angle, slot clearance, or widths.
- **`generate_tab5_stand.py`** — Standalone Python parametric mesh generator + topological, overhang, and Center-of-Gravity validator.
- **`preview_views.png`** — Multi-angle 3D isometric renders and `YZ` cross-section clearance diagram.

## Key Engineering & Hardware Clearances
| Feature | Specification | Purpose |
|---|---|---|
| **Viewing Angle** | `60.0°` Landscape | Ideal desktop HMI viewing & touch angle with the 2MP camera centered on top |
| **Overall Footprint** | `124.0 × 96.0 × 65.4 mm` | Compact desk footprint; fits all build plates including Bambu Lab A1 mini (`180×180 mm`) |
| **Cradle Slot Depth** | `12.8 mm` (`12.0 mm + 0.8 mm`) | Smooth one-handed drop-in fit for the `12.0 mm` Tab5 chassis without rattle or binding |
| **Rear Battery & M5-Bus Bay** | `106.0 mm` clear width, open depth | Clears both the side-by-side **NP-F550** (or larger **NP-F750 / NP-F970**) battery and rear **M5-Bus** modules simultaneously, with `14.7 mm` vertical clearance above the desk |
| **Side Port Clearance** | `100%` open left & right edges | `124 mm` stand width leaves `2 mm` overhang per side on the `128 mm` Tab5 so USB-C, USB-A, RS-485, 3.5 mm audio, HY2.0-4P Grove, Ext.Port, and Power button remain completely unobstructed |
| **Front Bezel Lip** | `5.5 mm` outer pads, `70 mm` open center | Secures the `~8.8 mm` bottom bezel (`>3.3 mm` below the active 5" IPS LCD) while keeping the center open for bottom-swipe gestures |
| **Cable Routing & Bottom Bay** | `70 × 10–16.5 mm` under-bay + side windows + `44 mm` rear tray | Clears bottom `Ext.Port1`, `1/4"-20` tripod nut, microSD, and speaker projection while routing rear or side cables cleanly out the back |

## Recommended 3D Print Settings
- **Print Orientation:** Upright on its flat `Z = 0` base (already pre-oriented in both `.3mf` and `.stl`).
- **Supports / Brim:** **None required** (`max overhang = 30.0°` from vertical on all upper structure and gothic-arch windows; `45.0°` on the `0.6 mm` elephant's-foot base chamfer and rear cable tray ramps).
- **Material:** PLA, Matte PLA, PETG, or ASA (`~34–42 g` filament).
- **Layer Height:** `0.20 mm` (`0.16 mm` optional for extra-smooth top radii).
- **Walls / Perimeters:** `3` wall loops (`4` for heavy workshop/industrial use).
- **Infill:** `15%–20%` Gyroid or Cubic.
- **Optional Desk Grip:** Stick four `8–10 mm` self-adhesive silicone bumper dots under the four corners of the flat base for extra grip on slick desks.
