// ============================================================================
// M5Stack Tab5 Parametric Desktop Stand (Support-Free 60° Cradle)
// ============================================================================
// Fits M5Stack Tab5 (128 x 80 x 12.0 mm) BOTH standalone and with the rear
// removable NP-F550 battery kit (26.7 mm) or M5-Bus stacked modules.
// Print directly upright on the flat Z = 0 base with ZERO supports!
// ============================================================================

/* [Device & Fit Parameters] */
stand_width         = 124.00;   // Total stand width (128 mm Tab5 overhangs 2 mm/side for 100% side-port access)
rear_cutout_width   = 106.00;   // Clear width between outer backrest pillars (clears NP-F550 + M5-Bus)
center_channel_w    = 70.00;    // Open under-tablet channel & bottom-swipe cutout width
cable_tray_width    = 44.00;    // Rear stabilizer cable guide channel width

/* [Cradle Angle & Clearances] */
tilt_deg            = 60.00;    // Screen viewing angle from horizontal desk (degrees)
slot_thick          = 12.80;    // Main body slot thickness (12.0 mm Tab5 + 0.8 mm drop-in clearance)
lip_height          = 5.50;     // Front retaining lip height (< 8.8 mm bottom screen bezel)
lip_thick           = 4.40;     // Front lip thickness
backrest_len        = 52.00;    // Backrest support height along the 80 mm Tab5 rear shell

/* [Frame Structure] */
slot_front_y        = 6.50;     // Cradle front-bottom virtual corner Y
slot_front_z        = 24.50;    // Cradle front-bottom virtual corner Z
base_depth          = 96.00;    // Front-to-back footprint depth (mm)
runner_height       = 8.00;     // Base runner & front bridge thickness (mm)
cable_tray_z        = 4.50;     // Rear cable guide floor thickness (mm)
beam_thick          = 9.00;     // A-frame truss beam thickness (mm)
$fn                 = 64;

// Derived unit vectors in (Y, Z)
ux = cos(tilt_deg);
uz = sin(tilt_deg);
wx = sin(tilt_deg);
wz = -cos(tilt_deg);

sr_y = slot_front_y + slot_thick * wx;
sr_z = slot_front_z + slot_thick * wz;
lip_in_y = slot_front_y + lip_height * ux;
lip_in_z = slot_front_z + lip_height * uz;
r_lip = lip_thick / 2;
c_lip_y = lip_in_y - r_lip * wx;
c_lip_z = lip_in_z - r_lip * wz;

back_top_y = sr_y + backrest_len * ux;
back_top_z = sr_z + backrest_len * uz;
r_apex = 4.5;
c_apex_y = back_top_y + r_apex * wx;
c_apex_z = back_top_z + r_apex * wz;

module extrude_x(x_min, x_max) {
    translate([x_min, 0, 0])
        rotate([90, 0, 90])
            linear_extrude(height = x_max - x_min, convexity = 10)
                children();
}

module front_bridge_2d() {
    polygon(points = [
        [0.6, 0.0],
        [28.0, 0.0],
        [25.5, runner_height],
        [1.1, runner_height],
        [0.0, 0.6]
    ]);
}

module cradle_pad_2d() {
    difference() {
        hull() {
            front_bridge_2d();
            translate([c_lip_y, c_lip_z]) circle(r = r_lip);
            translate([sr_y + 2.4 * wx - 1.2, sr_z + 2.4 * wz - 1.2]) circle(r = 2.0);
        }
        // Precision 12.8 mm tilted Tab5 cradle cutout
        translate([slot_front_y, slot_front_z])
            rotate([0, 0, tilt_deg - 90])
                offset(r = 0.8) offset(delta = -0.8)
                    square([slot_thick, 100]);
        // Keep rear above cradle floor clear for NP-F550 battery
        polygon(points = [
            [sr_y, sr_z],
            [sr_y + 50 * ux, sr_z + 50 * uz],
            [base_depth, sr_z + 50 * uz],
            [base_depth, sr_z + 2.4 * wz]
        ]);
    }
}

module a_frame_buttress_2d() {
    difference() {
        union() {
            cradle_pad_2d();
            // Backrest pillar
            hull() {
                translate([sr_y + r_apex * wx, sr_z + r_apex * wz]) circle(r = r_apex);
                translate([c_apex_y, c_apex_z]) circle(r = r_apex);
            }
            // Rear A-frame strut
            hull() {
                translate([c_apex_y, c_apex_z]) circle(r = r_apex);
                polygon(points = [[73.0, 0.0], [82.0, 0.0], [82.0, runner_height], [73.0, runner_height]]);
            }
            // Base runner
            polygon(points = [
                [24.0, 0.0], [84.0, 0.0], [84.0, runner_height], [24.0, runner_height]
            ]);
            rear_bar_2d(runner_height);
        }
        // Tab5 body slot clearance
        translate([slot_front_y, slot_front_z])
            rotate([0, 0, tilt_deg - 90])
                square([slot_thick, 100]);
        // Support-free Gothic-arch triangular truss & side-cable window
        offset(r = 2.5) offset(delta = -2.5)
            polygon(points = [
                [33.3, runner_height],
                [69.7, runner_height],
                [48.1, 45.4]
            ]);
    }
}

module rear_bar_2d(top_z) {
    r_rr = 2.2;
    hull() {
        polygon(points = [
            [79.5, 0.0],
            [base_depth - 0.6, 0.0],
            [base_depth, 0.6],
            [base_depth, top_z - r_rr],
            [82.0, top_z]
        ]);
        translate([base_depth - r_rr, top_z - r_rr]) circle(r = r_rr);
    }
}

module tab5_stand() {
    hw   = stand_width / 2;
    hrc  = rear_cutout_width / 2;
    hch  = center_channel_w / 2;
    htr  = cable_tray_width / 2;
    ramp = runner_height - cable_tray_z;

    union() {
        // 1. Continuous front bridge
        extrude_x(-hw, hw) front_bridge_2d();

        // 2. Left & right 27 mm wide cradle pads
        extrude_x(-hw, -hch) cradle_pad_2d();
        extrude_x(hch, hw)   cradle_pad_2d();

        // 3. Left & right outer A-frame backrest buttresses
        extrude_x(-hw, -hrc) a_frame_buttress_2d();
        extrude_x(hrc, hw)   a_frame_buttress_2d();

        // 4. Rear stabilizer crossbar with 45-deg sloped central cable tray
        difference() {
            extrude_x(-hw, hw) rear_bar_2d(runner_height);
            translate([0, 88.0, runner_height])
                rotate([90, 0, 0])
                    linear_extrude(height = 30.0, center = true)
                        polygon(points = [
                            [-htr - ramp, 0.1],
                            [-htr, -ramp],
                            [htr, -ramp],
                            [htr + ramp, 0.1]
                        ]);
        }
    }
}

tab5_stand();
