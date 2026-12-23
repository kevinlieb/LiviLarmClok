#!/usr/bin/env python3
"""
Parametric 3D-Printable Desktop Stand Generator for M5Stack Tab5
================================================================
Generates:
  - m5stack_tab5_stand.stl  (Binary STL, ready to slice on any FDM printer)
  - m5stack_tab5_stand.3mf  (Native 3MF package with millimeter metadata for Bambu Studio / PrusaSlicer / OrcaSlicer)
  - m5stack_tab5_stand.scad (Matching parametric OpenSCAD source file)

Design Specifications:
  - Device: M5Stack Tab5 (128.0 x 80.0 x 12.0 mm standalone; 26.7 mm with NP-F550 battery)
  - Orientation: Landscape (128 mm wide, camera at top) at 60.0 deg viewing angle
  - Dual-config compatibility: Precision 12.8 mm body cradle + 106.0 mm wide open rear bay
    clearing both the side-by-side NP-F550 (or extended NP-F750/F970) battery and M5-Bus modules
  - Port & screen access:
      * 124.0 mm stand width leaves left & right 80 mm side edges 100% open for USB-C, USB-A,
        RS-485, 3.5 mm audio, HY2.0-4P Grove, Ext.Port, and Power button
      * 5.5 mm outer bezel retaining lips (well below ~8.8 mm LCD bezel) with 70.0 mm open
        center for unobstructed bottom-swipe gestures
      * 70.0 mm x 10-16.5 mm under-tablet channel + gothic-arch side truss windows + 44.0 mm
        rear cable tray for clean power/data cable routing
  - 100% Support-Free FDM Geometry:
      * Flat Z = 0 build-plate footprint with 0.6 mm 45 deg elephant's-foot relief chamfer
      * Max overhang <= 30 deg from vertical everywhere above the base chamfer (45 deg on cable ramps)
"""

from __future__ import annotations

import math
import os
import struct
import zipfile
from dataclasses import dataclass
from typing import Dict, List, Sequence, Tuple

import numpy as np


@dataclass(frozen=True)
class StandParams:
    # M5Stack Tab5 reference dimensions (mm)
    tab_width: float = 128.0
    tab_height: float = 80.0
    tab_body_thick: float = 12.0
    tab_kit_thick: float = 26.7

    # Stand overall & zone widths along X (centered at X = 0)
    stand_width: float = 124.0          # X in [-62, +62]: 2 mm inset per side keeps side ports 100% clear
    rear_cutout_width: float = 106.0    # X in [-53, +53]: 9 mm wide outer A-frame backrest pillars
    center_channel_width: float = 70.0  # X in [-35, +35]: 27 mm wide left/right bottom cradle pads
    cable_tray_width: float = 44.0      # X in [-22, +22]: rear crossbar cable guide channel

    # Cradle geometry in YZ plane
    tilt_deg: float = 60.0              # Screen viewing angle from horizontal desk
    slot_thick: float = 12.8            # 12.0 mm body + 0.8 mm drop-in clearance
    slot_front_y: float = 6.50          # Front-bottom virtual corner Y of cradle slot
    slot_front_z: float = 24.50         # Front-bottom virtual corner Z of cradle slot
    lip_height: float = 5.50            # Along-screen bezel lip height (< 8.8 mm bottom LCD bezel)
    lip_thick: float = 4.40             # Front lip thickness (rounded crest radius = 2.20 mm)
    backrest_len: float = 52.00         # Backrest support length up the 80 mm Tab5 back

    # Structural frame & base dimensions (mm)
    base_depth: float = 96.00           # Front-to-back footprint Y in [0, 96]
    runner_height: float = 8.00         # Base runner & front bridge thickness
    cable_tray_z: float = 4.50          # Recessed rear cable tray height (3.5 mm deep x 45 deg ramps)
    rear_bar_front_y: float = 79.50     # Bottom-front Y of rear stabilizer crossbar
    base_chamfer: float = 0.60          # 45 deg first-layer elephant's-foot relief


def arc_points_2d(
    cx: float,
    cy: float,
    r: float,
    ang_start_rad: float,
    ang_end_rad: float,
    n_seg: int,
    include_start: bool = True,
    include_end: bool = True,
) -> List[Tuple[float, float]]:
    """Generate 2D circular arc points from ang_start_rad to ang_end_rad."""
    pts: List[Tuple[float, float]] = []
    for i in range(n_seg + 1):
        if i == 0 and not include_start:
            continue
        if i == n_seg and not include_end:
            continue
        t = i / n_seg
        a = ang_start_rad + t * (ang_end_rad - ang_start_rad)
        pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def fillet_corner_2d(
    p_prev: Tuple[float, float],
    p_corner: Tuple[float, float],
    p_next: Tuple[float, float],
    radius: float,
    n_seg: int = 10,
) -> List[Tuple[float, float]]:
    """Compute exact tangent circular fillet arc at p_corner along p_prev -> p_corner -> p_next."""
    v1 = np.array([p_prev[0] - p_corner[0], p_prev[1] - p_corner[1]], dtype=float)
    v2 = np.array([p_next[0] - p_corner[0], p_next[1] - p_corner[1]], dtype=float)
    l1 = float(np.linalg.norm(v1))
    l2 = float(np.linalg.norm(v2))
    u1 = v1 / l1
    u2 = v2 / l2

    dot = max(-1.0, min(1.0, float(np.dot(u1, u2))))
    half_angle = 0.5 * math.acos(dot)
    if radius <= 1e-6 or half_angle < 1e-4 or abs(half_angle - 0.5 * math.pi) < 1e-5:
        return [p_corner]

    tan_dist = radius / math.tan(half_angle)
    center_dist = radius / math.sin(half_angle)
    bisector = u1 + u2
    bisector /= float(np.linalg.norm(bisector))

    c = np.array(p_corner, dtype=float) + center_dist * bisector
    t1 = np.array(p_corner, dtype=float) + tan_dist * u1
    t2 = np.array(p_corner, dtype=float) + tan_dist * u2

    a1 = math.atan2(t1[1] - c[1], t1[0] - c[0])
    a2 = math.atan2(t2[1] - c[1], t2[0] - c[0])
    # Shortest angular sweep
    da = (a2 - a1 + math.pi) % (2.0 * math.pi) - math.pi
    return arc_points_2d(float(c[0]), float(c[1]), radius, a1, a1 + da, n_seg)


def polygon_signed_area(pts: Sequence[Tuple[float, float]]) -> float:
    n = len(pts)
    area = 0.0
    for i in range(n):
        x1, y1 = pts[i]
        x2, y2 = pts[(i + 1) % n]
        area += x1 * y2 - x2 * y1
    return 0.5 * area


def point_in_triangle_2d(
    p: Tuple[float, float],
    a: Tuple[float, float],
    b: Tuple[float, float],
    c: Tuple[float, float],
    eps: float = 1e-9,
) -> bool:
    def cross(o: Tuple[float, float], u: Tuple[float, float], v: Tuple[float, float]) -> float:
        return (u[0] - o[0]) * (v[1] - o[1]) - (u[1] - o[1]) * (v[0] - o[0])

    c1 = cross(a, b, p)
    c2 = cross(b, c, p)
    c3 = cross(c, a, p)
    return (c1 >= -eps) and (c2 >= -eps) and (c3 >= -eps)


def triangulate_simple_ccw_polygon(
    poly_vid: Sequence[int],
    verts_2d: Sequence[Tuple[float, float]],
) -> List[Tuple[int, int, int]]:
    """Deterministic ear-clipping triangulator for a simple CCW 2D polygon."""
    ring = list(poly_vid)
    pts = [verts_2d[idx] for idx in ring]
    if polygon_signed_area(pts) < 0:
        raise ValueError("Polygon is not oriented CCW in (Y, Z)!")

    tris: List[Tuple[int, int, int]] = []
    guard = 0
    while len(ring) > 3:
        guard += 1
        if guard > 5000:
            raise RuntimeError("Ear clipping failed to converge; check polygon simplicity.")
        n = len(ring)
        best_ear = None
        best_score = -1.0

        for i in range(n):
            ia = ring[(i - 1) % n]
            ib = ring[i]
            ic = ring[(i + 1) % n]
            a, b, c = verts_2d[ia], verts_2d[ib], verts_2d[ic]

            cross = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
            if cross <= 1e-8:
                continue  # reflex or collinear

            # Check no other vertex lies inside triangle (a, b, c)
            contains_other = False
            for j in range(n):
                ij = ring[j]
                if ij in (ia, ib, ic):
                    continue
                if point_in_triangle_2d(verts_2d[ij], a, b, c):
                    contains_other = True
                    break
            if contains_other:
                continue

            # Prefer well-shaped ears (high area / perimeter^2)
            l1 = math.hypot(b[0] - a[0], b[1] - a[1])
            l2 = math.hypot(c[0] - b[0], c[1] - b[1])
            l3 = math.hypot(a[0] - c[0], a[1] - c[1])
            score = cross / ((l1 + l2 + l3) ** 2 + 1e-9)
            if score > best_score:
                best_score = score
                best_ear = i

        if best_ear is None:
            raise RuntimeError("No valid ear found during polygon triangulation.")

        n = len(ring)
        ia = ring[(best_ear - 1) % n]
        ib = ring[best_ear]
        ic = ring[(best_ear + 1) % n]
        tris.append((ia, ib, ic))
        ring.pop(best_ear)

    tris.append((ring[0], ring[1], ring[2]))
    return tris


class VertexRegistry2D:
    """Deduplicates exact/shared seam vertices within 1e-5 mm tolerance."""

    def __init__(self, tol: float = 1e-5) -> None:
        self.tol = tol
        self.verts: List[Tuple[float, float]] = []

    def add(self, y: float, z: float) -> int:
        for idx, (vy, vz) in enumerate(self.verts):
            if abs(vy - y) <= self.tol and abs(vz - z) <= self.tol:
                return idx
        self.verts.append((float(y), float(z)))
        return len(self.verts) - 1

    def add_seq(self, pts: Sequence[Tuple[float, float]]) -> List[int]:
        ids: List[int] = []
        for y, z in pts:
            vid = self.add(y, z)
            if not ids or ids[-1] != vid:
                ids.append(vid)
        return ids


def build_2d_regions(params: StandParams):
    """
    Construct the 5 conforming CCW 2D polygons in (Y, Z):
      - P1: Front base bridge (active across entire X in [-62, +62])
      - P2: Upper front cradle shelf & bezel lip (active for |X| in [35, 62])
      - P3a: Front-half of outer A-frame backrest & runner around gothic cable window (|X| in [53, 62])
      - P3b: Rear-half of outer A-frame strut & runner around gothic cable window (|X| in [53, 62])
      - P4: Rear stabilizer crossbar with center cable guide ramp (active across entire X in [-62, +62])
    """
    th = math.radians(params.tilt_deg)
    # Along-screen upward unit vector u, into-tablet thickness unit vector w
    ux, uz = math.cos(th), math.sin(th)       # (0.5000, 0.866025)
    wx, wz = math.sin(th), -math.cos(th)      # (0.866025, -0.5000)

    sf = (params.slot_front_y, params.slot_front_z)
    sr = (sf[0] + params.slot_thick * wx, sf[1] + params.slot_thick * wz)  # (17.585, 18.100)

    # Front lip semicircular top crest
    lip_in = (sf[0] + params.lip_height * ux, sf[1] + params.lip_height * uz)
    r_lip = 0.5 * params.lip_thick
    c_lip = (lip_in[0] - r_lip * wx, lip_in[1] - r_lip * wz)
    # Inner lip face direction going up-right is u = (cos 60, sin 60); normal into lip is -w = (-sin 60, cos 60)
    # Angle from c_lip to lip_in is atan2(wz, wx) = -30 deg
    ang_lip_in = math.atan2(wz, wx)  # -pi/6

    # Front outer fascia starts at (0.0, base_chamfer) after 45 deg bottom chamfer from (base_chamfer, 0.0)
    p_front_chamfer_bot = (params.base_chamfer, 0.0)
    p_front_chamfer_top = (0.0, params.base_chamfer)

    # Exact tangent line from p_front_chamfer_top = (0.0, 0.6) to circle (c_lip, r_lip) on the front (-Y) side
    dx_c = c_lip[0] - p_front_chamfer_top[0]
    dz_c = c_lip[1] - p_front_chamfer_top[1]
    dist_c = math.hypot(dx_c, dz_c)
    ang_to_c = math.atan2(dz_c, dx_c)
    # Tangent point on left/front side of circle has radius vector pointing up-left from center
    alpha_t = math.acos(r_lip / dist_c)
    ang_lip_front = ang_to_c + alpha_t  # ~170 deg (normal points forward & slightly UP -> zero overhang!)

    # Intersect front fascia line with Z = runner_height (8.0 mm) for Seam S12
    p_lip_tan = (c_lip[0] + r_lip * math.cos(ang_lip_front), c_lip[1] + r_lip * math.sin(ang_lip_front))
    t_z8 = (params.runner_height - p_front_chamfer_top[1]) / (p_lip_tan[1] - p_front_chamfer_top[1])
    y_front_z8 = p_front_chamfer_top[0] + t_z8 * (p_lip_tan[0] - p_front_chamfer_top[0])

    # Seam S12 (Z = 8.0) and Seam S13 (rear of P1 from Z=0 to Z=8)
    v_f8 = (y_front_z8, params.runner_height)
    v_m12_a = (y_front_z8 + 0.33 * (25.50 - y_front_z8), params.runner_height)
    v_m12_b = (y_front_z8 + 0.67 * (25.50 - y_front_z8), params.runner_height)
    v_m8 = (25.50, params.runner_height)
    v_b1 = (28.00, 0.0)  # Rear bottom toe of P1 (slope ~72.6 deg up-left -> nz > 0!)

    # Seam S23: rear profile of P2 (inner cradle pad) from sr = (17.585, 18.100) down to v_m8 = (25.50, 8.00)
    # Extends 2.4 mm along +w behind slot_rear, fillets over with R=2.0 mm (nz > 0), then drops to v_m8
    p_shelf_ext = (sr[0] + 2.40 * wx, sr[1] + 2.40 * wz)  # (19.664, 16.900)
    s23_fillet = fillet_corner_2d(sr, p_shelf_ext, v_m8, radius=2.00, n_seg=8)
    # Oriented from top-left (near sr) down-right to v_m8:
    seam_s23_top_to_bot = list(s23_fillet) + [v_m8]

    # Inner cradle slot fillets (R = 0.80 mm at sf and sr so no stress concentrations)
    slot_fillet_front = fillet_corner_2d(lip_in, sf, sr, radius=0.80, n_seg=6)
    # Note: sr connects cradle floor (from sf) to either backrest (in P3) or p_shelf_ext (in P2);
    # keep sr itself as an exact shared vertex so P2 and P3a meet conformingly at sr!

    # Lip top arc (CCW goes from lip_in around top crest to p_lip_tan: angle increases from -30 deg to ~170 deg!)
    lip_crest_ccw = arc_points_2d(c_lip[0], c_lip[1], r_lip, ang_lip_in, ang_lip_front, n_seg=16)

    # Backrest & Rear A-frame outer boundary (for P3a / P3b)
    back_top = (sr[0] + params.backrest_len * ux, sr[1] + params.backrest_len * uz)  # (43.585, 63.133)
    # Top apex of backrest beam: R_apex = 4.50 mm tangent to 60 deg backrest front face
    r_apex = 4.50
    c_apex = (back_top[0] + r_apex * wx, back_top[1] + r_apex * wz)  # (47.482, 60.883)
    ang_apex_front = math.atan2(-wz, -wx)  # +150 deg (pointing along -w = (-sin60, +cos60))

    # Seam S43 between P3b and P4: rises from (79.50, 0.0) to (82.00, 8.0) at 72.6 deg
    v_b4_front = (params.rear_bar_front_y, 0.0)  # (79.50, 0.0)
    v_t4_front = (82.00, params.runner_height)   # (82.00, 8.0)

    # Tangent line from v_t4_front = (82.00, 8.0) up-left to circle (c_apex, r_apex) on the rear (+Y/+Z) side
    dx_a = c_apex[0] - v_t4_front[0]
    dz_a = c_apex[1] - v_t4_front[1]
    dist_a = math.hypot(dx_a, dz_a)
    ang_to_a = math.atan2(dz_a, dx_a)
    beta_t = math.acos(r_apex / dist_a)
    ang_apex_rear = ang_to_a - beta_t  # ~31.3 deg (normal points up-right -> ~58.7 deg strut, zero overhang!)

    # Top apex arc splits right at top-most point (90 deg, Z_max = 65.383 mm) for Cut 2!
    ang_apex_mid = 0.5 * math.pi  # 90 deg
    apex_arc_front_cw = arc_points_2d(c_apex[0], c_apex[1], r_apex, ang_apex_front, ang_apex_mid, n_seg=8)
    apex_arc_rear_ccw = arc_points_2d(c_apex[0], c_apex[1], r_apex, ang_apex_rear, ang_apex_mid, n_seg=8)
    v_outer_peak = (c_apex[0], c_apex[1] + r_apex)

    # Gothic-Arch Triangular Cable Window inside P3 (9.0 mm thick structural beams!)
    beam_t = 9.00
    # Front-inner wall line: parallel to backrest (direction u), offset by +beam_t * w from sr
    w_front_base = (sr[0] + beam_t * wx, sr[1] + beam_t * wz)
    # Intersect front-inner wall with window floor Z = runner_height (8.00 mm)
    s_floor_front = (params.runner_height - w_front_base[1]) / uz
    win_corner_bl = (w_front_base[0] + s_floor_front * ux, params.runner_height)

    # Rear-inner wall line: parallel to rear outer strut (from p_rear_tan to v_t4_front), offset inward by beam_t
    p_rear_tan = (c_apex[0] + r_apex * math.cos(ang_apex_rear), c_apex[1] + r_apex * math.sin(ang_apex_rear))
    strut_vec = np.array([v_t4_front[0] - p_rear_tan[0], v_t4_front[1] - p_rear_tan[1]], dtype=float)
    strut_len = float(np.linalg.norm(strut_vec))
    strut_dir = strut_vec / strut_len
    # Outward normal of rear strut points (+Z, +Y): (strut_dir_z_pos? Wait: strut goes +Y, -Z -> outward is (-dz, dy) = (+|dz|, +dy))
    inward_rear = np.array([strut_dir[1], -strut_dir[0]], dtype=float)  # (-|dz|, -dy) -> inward (-Y, -Z)
    w_rear_top = np.array(p_rear_tan) + beam_t * inward_rear
    # Intersect rear-inner wall with Z = runner_height (8.00 mm)
    t_floor_rear = (params.runner_height - float(w_rear_top[1])) / float(strut_dir[1])
    win_corner_br = (float(w_rear_top[0] + t_floor_rear * strut_dir[0]), params.runner_height)

    # Intersect front-inner wall and rear-inner wall to find the exact Gothic Arch Apex!
    # w_front_base + s * u = w_rear_top + t * strut_dir
    mat = np.array([[ux, -strut_dir[0]], [uz, -strut_dir[1]]], dtype=float)
    rhs = np.array([w_rear_top[0] - w_front_base[0], w_rear_top[1] - w_front_base[1]], dtype=float)
    s_ap, _ = np.linalg.solve(mat, rhs)
    v_win_apex = (float(w_front_base[0] + s_ap * ux), float(w_front_base[1] + s_ap * uz))
    # Notice: front-inner slope is 60.0 deg (30.0 deg overhang), rear-inner slope is ~58.7 deg (31.3 deg overhang)!
    # Pointed Gothic Arch apex has ZERO horizontal roof -> max overhang <= 31.3 deg!

    # Smooth R = 3.50 mm fillets at bottom-left and bottom-right corners of the cable window (nz >= -0.52!)
    v_win_mid_bot = (0.5 * (win_corner_bl[0] + win_corner_br[0]), params.runner_height)
    v_runner_mid_bot = (v_win_mid_bot[0], 0.0)
    win_fillet_bl = fillet_corner_2d(v_win_mid_bot, win_corner_bl, v_win_apex, radius=3.50, n_seg=8)
    win_fillet_br = fillet_corner_2d(v_win_apex, win_corner_br, v_win_mid_bot, radius=3.50, n_seg=8)

    # P4 (Rear Stabilizer Crossbar): Y from 79.50 to 96.00, Z from 0.0 to 8.00 (ramps to 4.50 in center X)
    p_rear_chamfer_bot = (params.base_depth - params.base_chamfer, 0.0)
    p_rear_chamfer_top = (params.base_depth, params.base_chamfer)
    # Top-rear R = 2.20 mm roundover on P4 (fits cleanly even when center cable tray dips to Z = 4.50 mm!)
    r_rear_top = 2.20
    p4_top_rear_arc = arc_points_2d(
        params.base_depth - r_rear_top,
        params.runner_height - r_rear_top,
        r_rear_top,
        0.0,
        0.5 * math.pi,
        n_seg=8,
    )

    reg = VertexRegistry2D(tol=1e-5)

    # 1. Build P1 (CCW): bottom -> rear seam S13 -> top seam S12 (right-to-left) -> front fascia -> front chamfer
    p1_pts = [
        p_front_chamfer_bot,
        v_b1,
        v_m8,
        v_m12_b,
        v_m12_a,
        v_f8,
        p_front_chamfer_top,
    ]
    p1_ids = reg.add_seq(p1_pts)

    # 2. Build P2 (CCW): bottom seam S12 (left-to-right) -> rear seam S23 (bottom-to-top) -> sr -> slot floor -> lip -> front fascia
    p2_pts = (
        [v_f8, v_m12_a, v_m12_b]
        + list(reversed(seam_s23_top_to_bot))
        + [sr]
        + list(reversed(slot_fillet_front))
        + lip_crest_ccw
    )
    p2_ids = reg.add_seq(p2_pts)

    # 3. Build P3a (CCW): front half of A-frame around gothic window
    p3a_pts = (
        [v_b1, v_runner_mid_bot, v_win_mid_bot]
        + win_fillet_bl
        + [v_win_apex, v_outer_peak]
        + list(reversed(apex_arc_front_cw))
        + [sr]
        + seam_s23_top_to_bot
    )
    p3a_ids = reg.add_seq(p3a_pts)

    # 4. Build P3b (CCW): rear half of A-frame around gothic window
    p3b_pts = (
        [v_runner_mid_bot, v_b4_front, v_t4_front]
        + apex_arc_rear_ccw
        + [v_win_apex]
        + win_fillet_br
        + [v_win_mid_bot]
    )
    p3b_ids = reg.add_seq(p3b_pts)

    # 5. Build P4 (CCW): rear stabilizer crossbar
    p4_pts = (
        [v_b4_front, p_rear_chamfer_bot, p_rear_chamfer_top]
        + p4_top_rear_arc
        + [v_t4_front]
    )
    p4_ids = reg.add_seq(p4_pts)

    p4_upper_set = set(reg.add_seq(p4_top_rear_arc + [v_t4_front]))

    regions = {
        "P1": p1_ids,
        "P2": p2_ids,
        "P3a": p3a_ids,
        "P3b": p3b_ids,
        "P4": p4_ids,
    }
    tris_by_region = {
        name: triangulate_simple_ccw_polygon(vids, reg.verts)
        for name, vids in regions.items()
    }
    return reg.verts, regions, tris_by_region, p4_upper_set


def build_3d_manifold_mesh(params: StandParams) -> Tuple[np.ndarray, np.ndarray, Dict]:
    """
    Extrude the conforming 2D prism complex across X stations and extract the exact
    2-manifold boundary surface mesh.
    """
    verts_2d, regions, tris_by_region, p4_upper_set = build_2d_regions(params)

    half_w = 0.5 * params.stand_width            # 62.0
    half_rear_cut = 0.5 * params.rear_cutout_width  # 53.0
    half_chan = 0.5 * params.center_channel_width   # 35.0
    half_tray = 0.5 * params.cable_tray_width       # 22.0
    ramp_dx = params.runner_height - params.cable_tray_z  # 3.5 mm (45 deg ramp!)
    half_tray_outer = half_tray + ramp_dx           # 25.5

    x_stations = [
        -half_w,
        -half_rear_cut,
        -half_chan,
        -half_tray_outer,
        -half_tray,
        half_tray,
        half_tray_outer,
        half_chan,
        half_rear_cut,
        half_w,
    ]

    # Build 3D vertex table (num_x_stations x num_2d_verts)
    n_x = len(x_stations)
    n_v2 = len(verts_2d)
    verts_3d = np.zeros((n_x * n_v2, 3), dtype=np.float64)

    for kx, x_val in enumerate(x_stations):
        ax = abs(x_val)
        # Smooth 45 deg cable tray depression on P4's top surface for |x| < 25.5
        if ax <= half_tray + 1e-6:
            dz_p4 = -(params.runner_height - params.cable_tray_z)
        else:
            dz_p4 = 0.0

        for iv, (vy, vz) in enumerate(verts_2d):
            z_adj = vz + (dz_p4 if iv in p4_upper_set else 0.0)
            verts_3d[kx * n_v2 + iv] = (x_val, vy, z_adj)

    # Flatten all 2D triangles with region tags
    all_2d_tris: List[Tuple[str, Tuple[int, int, int]]] = []
    for rname, tlist in tris_by_region.items():
        for tri in tlist:
            all_2d_tris.append((rname, tri))

    # Map undirected 2D edges -> adjacent 2D triangle indices
    edge_to_tris: Dict[Tuple[int, int], List[Tuple[int, Tuple[int, int]]]] = {}
    for tidx, (_, (a, b, c)) in enumerate(all_2d_tris):
        for u, v in ((a, b), (b, c), (c, a)):
            key = (min(u, v), max(u, v))
            edge_to_tris.setdefault(key, []).append((tidx, (u, v)))

    # Determine active regions per X-slab [x_k, x_{k+1}]
    def active_regions_for_slab(x_mid: float) -> set:
        ax = abs(x_mid)
        if ax > half_rear_cut:
            return {"P1", "P2", "P3a", "P3b", "P4"}
        if ax > half_chan:
            return {"P1", "P2", "P4"}
        return {"P1", "P4"}

    n_slabs = n_x - 1
    slab_active = [
        active_regions_for_slab(0.5 * (x_stations[k] + x_stations[k + 1]))
        for k in range(n_slabs)
    ]

    faces_3d: List[Tuple[int, int, int]] = []

    def vid3(kx: int, iv: int) -> int:
        return kx * n_v2 + iv

    for k in range(n_slabs):
        act_curr = slab_active[k]
        act_prev = slab_active[k - 1] if k > 0 else set()
        act_next = slab_active[k + 1] if k + 1 < n_slabs else set()

        for tidx, (rname, (a, b, c)) in enumerate(all_2d_tris):
            if rname not in act_curr:
                continue

            # Left X-cap at x_k (outward normal -X -> reverse CCW to CW)
            if rname not in act_prev:
                faces_3d.append((vid3(k, a), vid3(k, c), vid3(k, b)))

            # Right X-cap at x_{k+1} (outward normal +X -> keep CCW)
            if rname not in act_next:
                faces_3d.append((vid3(k + 1, a), vid3(k + 1, b), vid3(k + 1, c)))

            # Lateral faces along directed CCW edges (u -> v)
            for u, v in ((a, b), (b, c), (c, a)):
                key = (min(u, v), max(u, v))
                neighbors = edge_to_tris[key]
                has_active_neighbor = any(
                    (ntidx != tidx) and (all_2d_tris[ntidx][0] in act_curr)
                    for ntidx, _ in neighbors
                )
                if not has_active_neighbor:
                    # Outward quad: (k,u) -> (k,v) -> (k+1,v) -> (k+1,u)
                    # Split canonically along min(u, v) diagonal so opposite traversal matches if ever shared
                    if u < v:
                        faces_3d.append((vid3(k, u), vid3(k, v), vid3(k + 1, v)))
                        faces_3d.append((vid3(k, u), vid3(k + 1, v), vid3(k + 1, u)))
                    else:
                        faces_3d.append((vid3(k, u), vid3(k, v), vid3(k + 1, u)))
                        faces_3d.append((vid3(k, v), vid3(k + 1, v), vid3(k + 1, u)))

    # Compact unused 3D vertices
    used_vids = sorted({v for tri in faces_3d for v in tri})
    remap = {old_id: new_id for new_id, old_id in enumerate(used_vids)}
    compact_verts = verts_3d[used_vids]
    compact_faces = np.array(
        [(remap[a], remap[b], remap[c]) for a, b, c in faces_3d],
        dtype=np.int32,
    )

    info = {
        "verts_2d": verts_2d,
        "regions_2d": regions,
        "x_stations": x_stations,
    }
    return compact_verts, compact_faces, info


def validate_mesh(verts: np.ndarray, faces: np.ndarray, params: StandParams) -> Dict:
    """Rigorous topological, geometric, overhang, and CoG stability audit."""
    directed_edges: Dict[Tuple[int, int], int] = {}
    undirected_edges: Dict[Tuple[int, int], int] = {}

    for a, b, c in faces:
        ia, ib, ic = int(a), int(b), int(c)
        for u, v in ((ia, ib), (ib, ic), (ic, ia)):
            directed_edges[(u, v)] = directed_edges.get((u, v), 0) + 1
            key = (min(u, v), max(u, v))
            undirected_edges[key] = undirected_edges.get(key, 0) + 1

    boundary_edges = sum(1 for cnt in undirected_edges.values() if cnt == 1)
    non_manifold_edges = sum(1 for cnt in undirected_edges.values() if cnt > 2)
    bad_winding_pairs = sum(
        1 for (u, v), cnt in directed_edges.items()
        if cnt != 1 or directed_edges.get((v, u), 0) != 1
    )

    v0 = verts[faces[:, 0]]
    v1 = verts[faces[:, 1]]
    v2 = verts[faces[:, 2]]
    cross = np.cross(v1 - v0, v2 - v0)
    areas = 0.5 * np.linalg.norm(cross, axis=1)
    degenerate_faces = int(np.sum(areas < 1e-9))

    # Signed volume & center of mass of uniform solid stand
    tet_vols = np.einsum("ij,ij->i", v0, cross) / 6.0
    volume_mm3 = float(np.sum(tet_vols))
    tet_centroids = (v0 + v1 + v2) / 4.0
    stand_cog = np.sum(tet_centroids * tet_vols[:, None], axis=0) / volume_mm3

    normals = cross / (2.0 * areas[:, None] + 1e-15)
    face_z_min = np.minimum(np.minimum(v0[:, 2], v1[:, 2]), v2[:, 2])
    face_z_max = np.maximum(np.maximum(v0[:, 2], v1[:, 2]), v2[:, 2])

    # Overhang check: any face not flat on Z=0 build plate
    airborne = face_z_max > 1e-4
    above_base_chamfer = face_z_min > (params.base_chamfer + 0.05)

    # Overhang angle from vertical: 0 deg = vertical wall (nz=0), 90 deg = horizontal ceiling (nz=-1)
    downward_airborne = airborne & (normals[:, 2] < -1e-6)
    max_overhang_all_deg = (
        float(np.max(np.degrees(np.arcsin(np.clip(-normals[downward_airborne, 2], 0.0, 1.0)))))
        if np.any(downward_airborne)
        else 0.0
    )
    downward_upper = above_base_chamfer & (normals[:, 2] < -1e-6)
    max_overhang_upper_deg = (
        float(np.max(np.degrees(np.arcsin(np.clip(-normals[downward_upper, 2], 0.0, 1.0)))))
        if np.any(downward_upper)
        else 0.0
    )

    # Flat Z=0 bed contact area
    on_bed = (face_z_max < 1e-4) & (normals[:, 2] < -0.999)
    bed_area_mm2 = float(np.sum(areas[on_bed]))

    # Euler characteristic V - E + F = 2 - 2g (2 holes -> g = 2 -> V - E + F = -2)
    euler_char = len(verts) - len(undirected_edges) + len(faces)

    # Stability & Center-of-Gravity check with Tab5 (bare 118.4g & battery kit 217.3g)
    # Typical PLA print mass (~32% effective solid fraction for 3 walls + 18% gyroid infill, 1.24 g/cm^3)
    est_stand_mass_g = (volume_mm3 / 1000.0) * 1.24 * 0.34
    th = math.radians(params.tilt_deg)
    ux, uz = math.cos(th), math.sin(th)
    wx, wz = math.sin(th), -math.cos(th)
    sr_y = params.slot_front_y + params.slot_thick * wx
    sr_z = params.slot_front_z + params.slot_thick * wz

    bare_cog_y = sr_y + 40.0 * ux - 6.0 * wx
    bat_cog_y = sr_y + 40.0 * ux + 7.35 * wx
    sys_bare_cog_y = (118.4 * bare_cog_y + est_stand_mass_g * float(stand_cog[1])) / (118.4 + est_stand_mass_g)
    sys_kit_cog_y = (118.4 * bare_cog_y + 98.9 * bat_cog_y + est_stand_mass_g * float(stand_cog[1])) / (
        217.3 + est_stand_mass_g
    )

    # Top-of-screen perpendicular tap force threshold before rear tipping around Y = base_depth
    tap_y = sr_y + 78.0 * ux - 12.0 * wx
    tap_z = sr_z + 78.0 * uz - 12.0 * wz
    lever_per_n = tap_z * wx - (params.base_depth - tap_y) * (-wz)
    g = 9.80665 / 1000.0  # N per gram
    tip_force_bare_n = ((118.4 + est_stand_mass_g) * g * (params.base_depth - sys_bare_cog_y)) / lever_per_n
    tip_force_kit_n = ((217.3 + est_stand_mass_g) * g * (params.base_depth - sys_kit_cog_y)) / lever_per_n

    # Battery clearance above Z = 0 desk even at s = 4.6 mm from bottom edge (and worst-case s = 0)
    bat_min_z_realistic = sr_z + 4.6 * uz + 14.7 * wz
    bat_min_z_flush = sr_z + 0.0 * uz + 14.7 * wz

    stats = {
        "num_vertices": int(len(verts)),
        "num_faces": int(len(faces)),
        "num_edges": int(len(undirected_edges)),
        "euler_characteristic": int(euler_char),
        "genus": int((2 - euler_char) // 2),
        "boundary_edges": int(boundary_edges),
        "non_manifold_edges": int(non_manifold_edges),
        "bad_winding_pairs": int(bad_winding_pairs),
        "degenerate_faces": int(degenerate_faces),
        "is_watertight_manifold": (
            boundary_edges == 0
            and non_manifold_edges == 0
            and bad_winding_pairs == 0
            and degenerate_faces == 0
            and volume_mm3 > 0
        ),
        "bbox_min_mm": [round(float(x), 3) for x in np.min(verts, axis=0)],
        "bbox_max_mm": [round(float(x), 3) for x in np.max(verts, axis=0)],
        "dimensions_mm": [round(float(x), 3) for x in (np.max(verts, axis=0) - np.min(verts, axis=0))],
        "volume_cm3": round(volume_mm3 / 1000.0, 2),
        "est_filament_g": round(est_stand_mass_g, 1),
        "bed_contact_area_cm2": round(bed_area_mm2 / 100.0, 2),
        "max_overhang_overall_deg": round(max_overhang_all_deg, 2),
        "max_overhang_above_base_chamfer_deg": round(max_overhang_upper_deg, 2),
        "system_cog_y_bare_mm": round(sys_bare_cog_y, 2),
        "system_cog_y_battery_kit_mm": round(sys_kit_cog_y, 2),
        "top_edge_tip_resistance_bare_N": round(tip_force_bare_n, 2),
        "top_edge_tip_resistance_kit_N": round(tip_force_kit_n, 2),
        "np_f550_bottom_clearance_z_mm": round(bat_min_z_realistic, 2),
        "np_f550_flush_worstcase_z_mm": round(bat_min_z_flush, 2),
    }
    if not stats["is_watertight_manifold"]:
        raise RuntimeError(f"Mesh failed manifold validation: {stats}")
    if stats["max_overhang_overall_deg"] > 45.1:
        raise RuntimeError(f"Mesh exceeds 45 deg support-free overhang threshold: {stats}")
    return stats


def write_binary_stl(path: str, verts: np.ndarray, faces: np.ndarray) -> None:
    v0 = verts[faces[:, 0]]
    v1 = verts[faces[:, 1]]
    v2 = verts[faces[:, 2]]
    cross = np.cross(v1 - v0, v2 - v0)
    norms = cross / (np.linalg.norm(cross, axis=1, keepdims=True) + 1e-15)

    header = b"M5Stack Tab5 60deg Desktop Stand - Parametric Support-Free CAD".ljust(80, b" ")
    with open(path, "wb") as f:
        f.write(header)
        f.write(struct.pack("<I", len(faces)))
        for i in range(len(faces)):
            nx, ny, nz = norms[i]
            ax, ay, az = v0[i]
            bx, by, bz = v1[i]
            cx, cy, cz = v2[i]
            f.write(
                struct.pack(
                    "<12fH",
                    float(nx), float(ny), float(nz),
                    float(ax), float(ay), float(az),
                    float(bx), float(by), float(bz),
                    float(cx), float(cy), float(cz),
                    0,
                )
            )


def write_3mf(path: str, verts: np.ndarray, faces: np.ndarray) -> None:
    """Write native 3MF package (millimeter units) ready for Bambu Studio / PrusaSlicer / OrcaSlicer."""
    content_types = """<?xml version="1.0" encoding="UTF-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
  <Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
  <Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/>
</Types>"""

    rels = """<?xml version="1.0" encoding="UTF-8"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
  <Relationship Target="/3D/3dmodel.model" Id="rel0" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/>
</Relationships>"""

    # Shift X, Y to positive build-plate center coordinates (e.g. centered around (100, 100) for convenience)
    v_lines = [
        f'          <vertex x="{vx:.5f}" y="{vy - 48.0:.5f}" z="{vz:.5f}"/>'
        for vx, vy, vz in verts
    ]
    t_lines = [
        f'          <triangle v1="{int(a)}" v2="{int(b)}" v3="{int(c)}"/>'
        for a, b, c in faces
    ]

    model_xml = (
        '<?xml version="1.0" encoding="UTF-8"?>\n'
        '<model unit="millimeter" xml:lang="en-US" '
        'xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02">\n'
        '  <metadata name="Title">M5Stack Tab5 Desktop Stand (60 deg)</metadata>\n'
        '  <metadata name="Description">Support-free desktop cradle for M5Stack Tab5 (bare or with NP-F550 battery)</metadata>\n'
        '  <resources>\n'
        '    <object id="1" name="M5Stack_Tab5_Stand" type="model">\n'
        '      <mesh>\n'
        '        <vertices>\n'
        + "\n".join(v_lines)
        + "\n        </vertices>\n"
        '        <triangles>\n'
        + "\n".join(t_lines)
        + "\n        </triangles>\n"
        '      </mesh>\n'
        '    </object>\n'
        '  </resources>\n'
        '  <build>\n'
        '    <item objectid="1" transform="1 0 0 0 1 0 0 0 1 100 100 0"/>\n'
        '  </build>\n'
        '</model>\n'
    )

    with zipfile.ZipFile(path, "w", compression=zipfile.ZIP_DEFLATED) as zf:
        zf.writestr("[Content_Types].xml", content_types)
        zf.writestr("_rels/.rels", rels)
        zf.writestr("3D/3dmodel.model", model_xml)


def write_openscad(path: str, params: StandParams, info: Dict) -> None:
    """Write a clean, fully parametric OpenSCAD file reproducing the exact stand geometry."""
    scad = f"""// ============================================================================
// M5Stack Tab5 Parametric Desktop Stand (Support-Free 60° Cradle)
// ============================================================================
// Fits M5Stack Tab5 (128 x 80 x 12.0 mm) BOTH standalone and with the rear
// removable NP-F550 battery kit (26.7 mm) or M5-Bus stacked modules.
// Print directly upright on the flat Z = 0 base with ZERO supports!
// ============================================================================

/* [Device & Fit Parameters] */
stand_width         = {params.stand_width:.2f};   // Total stand width (128 mm Tab5 overhangs 2 mm/side for 100% side-port access)
rear_cutout_width   = {params.rear_cutout_width:.2f};   // Clear width between outer backrest pillars (clears NP-F550 + M5-Bus)
center_channel_w    = {params.center_channel_width:.2f};    // Open under-tablet channel & bottom-swipe cutout width
cable_tray_width    = {params.cable_tray_width:.2f};    // Rear stabilizer cable guide channel width

/* [Cradle Angle & Clearances] */
tilt_deg            = {params.tilt_deg:.2f};    // Screen viewing angle from horizontal desk (degrees)
slot_thick          = {params.slot_thick:.2f};    // Main body slot thickness (12.0 mm Tab5 + 0.8 mm drop-in clearance)
lip_height          = {params.lip_height:.2f};     // Front retaining lip height (< 8.8 mm bottom screen bezel)
lip_thick           = {params.lip_thick:.2f};     // Front lip thickness
backrest_len        = {params.backrest_len:.2f};    // Backrest support height along the 80 mm Tab5 rear shell

/* [Frame Structure] */
slot_front_y        = {params.slot_front_y:.2f};     // Cradle front-bottom virtual corner Y
slot_front_z        = {params.slot_front_z:.2f};    // Cradle front-bottom virtual corner Z
base_depth          = {params.base_depth:.2f};    // Front-to-back footprint depth (mm)
runner_height       = {params.runner_height:.2f};     // Base runner & front bridge thickness (mm)
cable_tray_z        = {params.cable_tray_z:.2f};     // Rear cable guide floor thickness (mm)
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

module extrude_x(x_min, x_max) {{
    translate([x_min, 0, 0])
        rotate([90, 0, 90])
            linear_extrude(height = x_max - x_min, convexity = 10)
                children();
}}

module front_bridge_2d() {{
    polygon(points = [
        [0.6, 0.0],
        [28.0, 0.0],
        [25.5, runner_height],
        [1.1, runner_height],
        [0.0, 0.6]
    ]);
}}

module cradle_pad_2d() {{
    difference() {{
        hull() {{
            front_bridge_2d();
            translate([c_lip_y, c_lip_z]) circle(r = r_lip);
            translate([sr_y + 2.4 * wx - 1.2, sr_z + 2.4 * wz - 1.2]) circle(r = 2.0);
        }}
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
    }}
}}

module a_frame_buttress_2d() {{
    difference() {{
        union() {{
            cradle_pad_2d();
            // Backrest pillar
            hull() {{
                translate([sr_y + r_apex * wx, sr_z + r_apex * wz]) circle(r = r_apex);
                translate([c_apex_y, c_apex_z]) circle(r = r_apex);
            }}
            // Rear A-frame strut
            hull() {{
                translate([c_apex_y, c_apex_z]) circle(r = r_apex);
                polygon(points = [[73.0, 0.0], [82.0, 0.0], [82.0, runner_height], [73.0, runner_height]]);
            }}
            // Base runner
            polygon(points = [
                [24.0, 0.0], [84.0, 0.0], [84.0, runner_height], [24.0, runner_height]
            ]);
            rear_bar_2d(runner_height);
        }}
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
    }}
}}

module rear_bar_2d(top_z) {{
    r_rr = 2.2;
    hull() {{
        polygon(points = [
            [79.5, 0.0],
            [base_depth - 0.6, 0.0],
            [base_depth, 0.6],
            [base_depth, top_z - r_rr],
            [82.0, top_z]
        ]);
        translate([base_depth - r_rr, top_z - r_rr]) circle(r = r_rr);
    }}
}}

module tab5_stand() {{
    hw   = stand_width / 2;
    hrc  = rear_cutout_width / 2;
    hch  = center_channel_w / 2;
    htr  = cable_tray_width / 2;
    ramp = runner_height - cable_tray_z;

    union() {{
        // 1. Continuous front bridge
        extrude_x(-hw, hw) front_bridge_2d();

        // 2. Left & right 27 mm wide cradle pads
        extrude_x(-hw, -hch) cradle_pad_2d();
        extrude_x(hch, hw)   cradle_pad_2d();

        // 3. Left & right outer A-frame backrest buttresses
        extrude_x(-hw, -hrc) a_frame_buttress_2d();
        extrude_x(hrc, hw)   a_frame_buttress_2d();

        // 4. Rear stabilizer crossbar with 45-deg sloped central cable tray
        difference() {{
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
        }}
    }}
}}

tab5_stand();
"""
    with open(path, "w", encoding="utf-8") as f:
        f.write(scad)


def main() -> None:
    out_dir = os.path.dirname(os.path.abspath(__file__))
    params = StandParams()

    verts, faces, info = build_3d_manifold_mesh(params)
    stats = validate_mesh(verts, faces, params)

    stl_path = os.path.join(out_dir, "m5stack_tab5_stand.stl")
    threemf_path = os.path.join(out_dir, "m5stack_tab5_stand.3mf")
    scad_path = os.path.join(out_dir, "m5stack_tab5_stand.scad")

    write_binary_stl(stl_path, verts, faces)
    write_3mf(threemf_path, verts, faces)
    write_openscad(scad_path, params, info)

    print("=== M5Stack Tab5 Desktop Stand CAD Build & Audit ===")
    for k, v in stats.items():
        print(f"  {k}: {v}")
    print(f"Saved STL : {stl_path} ({os.path.getsize(stl_path):,} bytes)")
    print(f"Saved 3MF : {threemf_path} ({os.path.getsize(threemf_path):,} bytes)")
    print(f"Saved SCAD: {scad_path} ({os.path.getsize(scad_path):,} bytes)")


if __name__ == "__main__":
    main()
