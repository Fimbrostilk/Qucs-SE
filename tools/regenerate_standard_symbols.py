#!/usr/bin/env python3
"""
Regenerate Qucs-SE standard symbols (symbols/standard/*.sym.json) with 1:1 CircuiTikZ geometry.

Compiles each symbol directly using locally installed LaTeX + CircuiTikZ + dvisvgm,
extracts exact vector primitives (with anchor-calibrated coordinates), and aligns leads
cleanly onto each symbol's existing 20-unit grid pins so existing .qse.json schematics
remain 100% compatible.
"""

from __future__ import annotations

import json
import math
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

REPO_ROOT = Path(__file__).resolve().parent.parent
SYMBOLS_DIR = REPO_ROOT / "symbols" / "standard"

# Import SVG parsing utilities from circuitikz_extract.py
sys.path.insert(0, str(REPO_ROOT / "tools"))
import circuitikz_extract as ce  # noqa: E402

PT_PER_CM = 72.27 / 2.54  # TeX pt per cm (exact: 28.4527559...)
BP_PER_CM = 72.0 / 2.54   # PostScript / SVG bp per cm (28.3464567...)


def _compile_calibrated_svg(
    body_tikz: str,
    style_options: str = "american",
    anchor_exprs: Optional[Dict[str, str]] = None,
) -> Tuple[List[Dict[str, Any]], Dict[str, Tuple[float, float]]]:
    """
    Compile `body_tikz` inside a circuitikz environment and return:
      - raw SVG shapes (from dvisvgm) in SVG user coordinates (bp)
      - exact anchor positions in SVG user coordinates (bp), measured via two
        calibration circles at (0,0) and (1cm,0) plus each requested anchor!
    Using colored tiny marker circles (stroke=#ff00xx) lets us read the EXACT
    SVG coordinates of every CircuiTikZ anchor and strip the markers cleanly.
    """
    markers = {"__origin__": "(0,0)", "__unit_x__": "(1,0)", "__unit_y__": "(0,1)"}
    if anchor_exprs:
        markers.update(anchor_exprs)

    # Assign a unique RGB hex marker color to each anchor (0x010101 ..)
    color_to_name: Dict[str, str] = {}
    marker_lines: List[str] = []
    for idx, (mname, coord_expr) in enumerate(markers.items(), start=1):
        hex_col = f"fe00{idx:02x}"
        color_to_name[f"#{hex_col}"] = mname
        marker_lines.append(
            f"\\definecolor{{mk{idx}}}{{HTML}}{{{hex_col.upper()}}}"
            f"\\fill[mk{idx}] {coord_expr} circle[radius=0.5pt];"
        )

    tex = (
        "\\documentclass[dvisvgm,border=4pt]{standalone}\n"
        "\\usepackage{xcolor}\n"
        f"\\usepackage[{style_options}]{{circuitikz}}\n"
        "\\begin{document}\n"
        "\\begin{circuitikz}\n"
        f"{body_tikz}\n"
        + "\n".join(marker_lines)
        + "\n\\end{circuitikz}\n"
        "\\end{document}\n"
    )

    svg_text = ce._compile_to_svg(tex)
    root = ET.fromstring(svg_text)

    shapes: List[Dict[str, Any]] = []
    anchors: Dict[str, Tuple[float, float]] = {}

    # Index <defs> elements by id so <use xlink:href="#..."/> (e.g. TeX '+'/'-' glyphs) expand 1:1
    defs_by_id: Dict[str, ET.Element] = {}
    for elem in root.iter():
        eid = elem.attrib.get("id")
        if eid:
            defs_by_id[eid] = elem

    LEAF_TAGS = ("path", "line", "rect", "circle", "ellipse", "polyline", "polygon")

    def walk(elem: ET.Element, parent_m: ce.Matrix, parent_style: Dict[str, str]) -> None:
        tag = elem.tag.split("}")[-1]
        if tag in ("defs", "clipPath", "metadata", "title", "desc"):
            return
        local_m = ce._mul_matrix(parent_m, ce._parse_transform(elem.attrib.get("transform")))
        style = dict(parent_style)
        style.update(ce._parse_style_map(elem))

        # Expand <use xlink:href="#id" x="..." y="..."/>
        if tag == "use":
            href = (
                elem.attrib.get("{http://www.w3.org/1999/xlink}href")
                or elem.attrib.get("href")
                or ""
            )
            if href.startswith("#") and href[1:] in defs_by_id:
                ux = float(elem.attrib.get("x", 0.0))
                uy = float(elem.attrib.get("y", 0.0))
                use_m = ce._mul_matrix(local_m, (1.0, 0.0, 0.0, 1.0, ux, uy))
                walk(defs_by_id[href[1:]], use_m, style)
            return

        fill_val = style.get("fill", "none").lower()
        stroke_val = style.get("stroke", "none").lower()

        # Detect calibration marker on leaf geometry by unique fill hex color
        if tag in LEAF_TAGS and fill_val in color_to_name:
            mname = color_to_name[fill_val]
            pts: List[Tuple[float, float]] = []
            if tag == "path" and "d" in elem.attrib:
                for sp_pts, _ in ce._parse_svg_path(elem.attrib["d"]):
                    pts.extend(ce._apply_matrix(local_m, x, y) for (x, y) in sp_pts)
            elif tag in ("circle", "ellipse"):
                pts.append(
                    ce._apply_matrix(
                        local_m, float(elem.attrib.get("cx", 0)), float(elem.attrib.get("cy", 0))
                    )
                )
            if pts:
                ax = sum(p[0] for p in pts) / len(pts)
                ay = sum(p[1] for p in pts) / len(pts)
                anchors[mname] = (ax, ay)
            return

        # Skip white/background fills used by CircuiTikZ to erase behind shapes (keep outlines!)
        filled = fill_val not in ("none", "transparent", "", "#fff", "#ffffff", "white")
        stroked = stroke_val not in ("none", "transparent", "")
        if not filled and not stroked:
            if tag in LEAF_TAGS:
                if fill_val not in ("none", "transparent", "#fff", "#ffffff", "white"):
                    filled = True

        if tag not in LEAF_TAGS or (not filled and not stroked):
            for ch in elem:
                walk(ch, local_m, style)
            return

        sw_raw = style.get("stroke-width", "")
        try:
            sw = float(re.sub(r"[^0-9.]", "", sw_raw)) if sw_raw else 0.4
        except ValueError:
            sw = 0.4

        # Map CircuiTikZ stroke widths (in TeX pt) to crisp Qucs-SE strokeWidth values
        if filled and not stroked:
            q_sw = 0.25
        elif sw <= 0.48:
            q_sw = 0.0  # default 1.8
        elif sw <= 0.95:
            q_sw = 2.15
        elif sw <= 1.35:
            q_sw = 2.7
        else:
            q_sw = 3.2

        if tag == "path" and "d" in elem.attrib:
            for pts, closed in ce._parse_svg_path(elem.attrib["d"]):
                tpts = [ce._apply_matrix(local_m, x, y) for (x, y) in pts]
                if len(tpts) >= 2:
                    shapes.append(
                        {
                            "kind": "poly",
                            "points": tpts,
                            "closed": closed or filled,
                            "filled": filled,
                            "strokeWidth": q_sw,
                        }
                    )
        elif tag == "line":
            p1 = ce._apply_matrix(
                local_m, float(elem.attrib.get("x1", 0)), float(elem.attrib.get("y1", 0))
            )
            p2 = ce._apply_matrix(
                local_m, float(elem.attrib.get("x2", 0)), float(elem.attrib.get("y2", 0))
            )
            shapes.append(
                {"kind": "poly", "points": [p1, p2], "closed": False, "filled": False, "strokeWidth": q_sw}
            )
        elif tag == "rect":
            x = float(elem.attrib.get("x", 0))
            y = float(elem.attrib.get("y", 0))
            w = float(elem.attrib.get("width", 0))
            h = float(elem.attrib.get("height", 0))
            pts = [
                ce._apply_matrix(local_m, x, y),
                ce._apply_matrix(local_m, x + w, y),
                ce._apply_matrix(local_m, x + w, y + h),
                ce._apply_matrix(local_m, x, y + h),
            ]
            shapes.append(
                {"kind": "poly", "points": pts, "closed": True, "filled": filled, "strokeWidth": q_sw}
            )
        elif tag in ("polyline", "polygon") and "points" in elem.attrib:
            nums = [
                float(v)
                for v in re.findall(
                    r"[-+]?(?:\d*\.\d+|\d+)(?:[eE][-+]?\d+)?", elem.attrib["points"]
                )
            ]
            pts = [
                ce._apply_matrix(local_m, nums[k], nums[k + 1]) for k in range(0, len(nums) - 1, 2)
            ]
            if len(pts) >= 2:
                shapes.append(
                    {
                        "kind": "poly",
                        "points": pts,
                        "closed": tag == "polygon" or filled,
                        "filled": filled,
                        "strokeWidth": q_sw,
                    }
                )
        elif tag in ("circle", "ellipse"):
            cx = float(elem.attrib.get("cx", 0))
            cy = float(elem.attrib.get("cy", 0))
            rx = float(elem.attrib.get("r", elem.attrib.get("rx", 0)))
            ry = float(elem.attrib.get("r", elem.attrib.get("ry", 0)))
            p_tl = ce._apply_matrix(local_m, cx - rx, cy - ry)
            p_br = ce._apply_matrix(local_m, cx + rx, cy + ry)
            shapes.append({"kind": "ellipse", "tl": p_tl, "br": p_br, "filled": filled, "strokeWidth": q_sw})

        for ch in elem:
            walk(ch, local_m, style)

    walk(root, ce.IDENTITY, {})
    return shapes, anchors


def _shapes_to_calibrated_primitives(
    shapes: List[Dict[str, Any]],
    svg_origin: Tuple[float, float],
    scale_x: float,
    scale_y: float,
    offset_x: float = 0.0,
    offset_y: float = 0.0,
) -> List[Dict[str, Any]]:
    ox, oy = svg_origin

    def map_pt(x: float, y: float) -> Tuple[float, float]:
        return (round((x - ox) * scale_x + offset_x, 2), round((y - oy) * scale_y + offset_y, 2))

    primitives: List[Dict[str, Any]] = []
    for s in shapes:
        if s["kind"] == "ellipse":
            x1, y1 = map_pt(*s["tl"])
            x2, y2 = map_pt(*s["br"])
            rx, ry = min(x1, x2), min(y1, y2)
            rw, rh = round(abs(x2 - x1), 2), round(abs(y2 - y1), 2)
            if rw < 0.2 and rh < 0.2:
                continue
            prim: Dict[str, Any] = {
                "type": "ellipse",
                "x": rx,
                "y": ry,
                "width": rw,
                "height": rh,
                "role": "component",
            }
            if s.get("filled"):
                prim["filled"] = True
            if s.get("strokeWidth", 0.0) > 0.0:
                prim["strokeWidth"] = s["strokeWidth"]
            primitives.append(prim)
        elif s["kind"] == "poly":
            pts = [list(map_pt(x, y)) for (x, y) in s["points"]]
            dedup: List[List[float]] = []
            for pt in pts:
                if not dedup or (abs(dedup[-1][0] - pt[0]) > 0.06 or abs(dedup[-1][1] - pt[1]) > 0.06):
                    dedup.append(pt)
            if len(dedup) < 2:
                continue
            # Remove closing duplicate point if marked closed
            if s.get("closed") and len(dedup) > 2:
                if abs(dedup[0][0] - dedup[-1][0]) < 0.08 and abs(dedup[0][1] - dedup[-1][1]) < 0.08:
                    dedup.pop()
            if len(dedup) == 2 and not s.get("filled"):
                prim = {
                    "type": "line",
                    "x1": dedup[0][0],
                    "y1": dedup[0][1],
                    "x2": dedup[1][0],
                    "y2": dedup[1][1],
                    "role": "component",
                }
                if s.get("strokeWidth", 0.0) > 0.0:
                    prim["strokeWidth"] = s["strokeWidth"]
                primitives.append(prim)
            else:
                prim = {
                    "type": "polyline",
                    "points": dedup,
                    "role": "component",
                }
                if s.get("closed"):
                    prim["closed"] = True
                if s.get("filled"):
                    prim["filled"] = True
                if s.get("strokeWidth", 0.0) > 0.0:
                    prim["strokeWidth"] = s["strokeWidth"]
                primitives.append(prim)
    return primitives


def _extract_bipole(
    ctikz_elem: str,
    p1: Tuple[float, float],
    p2: Tuple[float, float],
    style_options: str = "american",
) -> List[Dict[str, Any]]:
    """Extract a 2-pin CircuiTikZ bipole drawn between exact target pins p1 -> p2."""
    dx = p2[0] - p1[0]
    dy = p2[1] - p1[1]
    dist_units = math.hypot(dx, dy)
    # 40 scene units = 1 cm (so 80 units = 2.0 cm, exact CircuiTikZ natural proportion!)
    # TikZ Y grows UP while Qt scene Y grows DOWN
    tx1, ty1 = p1[0] / 40.0, -p1[1] / 40.0
    tx2, ty2 = p2[0] / 40.0, -p2[1] / 40.0
    body = f"\\draw ({tx1:.4f},{ty1:.4f}) to[{ctikz_elem}] ({tx2:.4f},{ty2:.4f});"
    shapes, anchors = _compile_calibrated_svg(
        body,
        style_options=style_options,
        anchor_exprs={"p1": f"({tx1:.4f},{ty1:.4f})", "p2": f"({tx2:.4f},{ty2:.4f})"},
    )
    a1, a2 = anchors["p1"], anchors["p2"]
    svg_dist = math.hypot(a2[0] - a1[0], a2[1] - a1[1])
    scale = dist_units / max(svg_dist, 1e-6)
    svg_mid = (0.5 * (a1[0] + a2[0]), 0.5 * (a1[1] + a2[1]))
    target_mid = (0.5 * (p1[0] + p2[0]), 0.5 * (p1[1] + p2[1]))
    return _shapes_to_calibrated_primitives(
        shapes, svg_mid, scale, scale, offset_x=target_mid[0], offset_y=target_mid[1]
    )


def _extract_node_aligned(
    node_spec: str,
    anchor_to_pin: Dict[str, Tuple[float, float]],
    style_options: str = "american",
    extra_tikz: str = "",
    scale_override: Optional[float] = None,
    center_offset: Tuple[float, float] = (0.0, 0.0),
) -> List[Dict[str, Any]]:
    """
    Extract a CircuiTikZ node shape (npn, pnp, nmos, pmos, op amp, logic ports, ground, etc.)
    and cleanly extend leads from CircuiTikZ's real anchors to our exact 20-unit grid pins.
    """
    body = f"\\node[{node_spec}] (N) at (0,0) {{}};\n{extra_tikz}"
    anchor_exprs = {k: f"(N.{k})" for k in anchor_to_pin.keys()}
    anchor_exprs["center"] = "(N.center)"
    shapes, anchors = _compile_calibrated_svg(
        body, style_options=style_options, anchor_exprs=anchor_exprs
    )

    u_o = anchors["__origin__"]
    u_x = anchors["__unit_x__"]
    bp_per_cm = math.hypot(u_x[0] - u_o[0], u_x[1] - u_o[1])
    # Default: 40 scene units per 1 cm
    scale = scale_override if scale_override is not None else (40.0 / max(bp_per_cm, 1e-6))

    svg_center = anchors.get("center", u_o)
    prims = _shapes_to_calibrated_primitives(
        shapes, svg_center, scale, scale, offset_x=center_offset[0], offset_y=center_offset[1]
    )

    # Extend straight lead lines from each CircuiTikZ anchor to the exact target pin coordinate
    for anc_name, target_pin in anchor_to_pin.items():
        if anc_name not in anchors:
            continue
        ax_svg, ay_svg = anchors[anc_name]
        ax = round((ax_svg - svg_center[0]) * scale + center_offset[0], 2)
        ay = round((ay_svg - svg_center[1]) * scale + center_offset[1], 2)
        px, py = target_pin
        if math.hypot(px - ax, py - ay) > 0.35:
            # Prefer clean orthogonal lead when pin is off-axis by a tiny amount, or direct segment
            if abs(px - ax) > 0.35 and abs(py - ay) > 0.35:
                # L-bend: keep pin direction clean (horizontal for left/right pins, vertical for up/down)
                if abs(px) >= abs(py):
                    # Horizontal pin (e.g. Base, Gate, opamp +/-/out, gate inputs)
                    prims.append(
                        {"type": "line", "x1": ax, "y1": ay, "x2": ax, "y2": py, "role": "component"}
                    )
                    prims.append(
                        {"type": "line", "x1": ax, "y1": py, "x2": px, "y2": py, "role": "component"}
                    )
                else:
                    # Vertical pin (e.g. C, E, D, S)
                    prims.append(
                        {"type": "line", "x1": ax, "y1": ay, "x2": px, "y2": ay, "role": "component"}
                    )
                    prims.append(
                        {"type": "line", "x1": px, "y1": ay, "x2": px, "y2": py, "role": "component"}
                    )
            else:
                prims.append(
                    {"type": "line", "x1": ax, "y1": ay, "x2": px, "y2": py, "role": "component"}
                )
    return prims


def _extract_controlled_4pin(ctikz_elem: str) -> List[Dict[str, Any]]:
    """
    Build 4-pin VCVS (cV) or VCCS (cI) using the EXACT CircuiTikZ diamond centered at (16, 0)
    with top/bottom vertices at (16, -20) and (16, +20) so leads connect cleanly to
    n+=(40, -20) and n-=(40, +20), and clean open voltage-sensing terminals at
    nc+=(-40, -20), nc-=(-40, +20).
    """
    # In CircuiTikZ american style:
    #   (0, +0.65) to[cV] (0, -0.65) puts '+' at TOP (n+) and '-' at BOTTOM (n-)!
    #   (0, +0.65) to[cI] (0, -0.65) points arrow DOWN from TOP (n+) to BOTTOM (n-) matching SPICE G!
    body = f"\\draw (0,0.65) to[{ctikz_elem}] (0,-0.65);"
    shapes, anchors = _compile_calibrated_svg(
        body,
        style_options="american",
        anchor_exprs={"top": "(0,0.65)", "bot": "(0,-0.65)"},
    )
    # Find diamond vertical extent in SVG coords (exclude the short stub leads above/below diamond)
    # Better: filter out purely vertical 2-point stub lines touching bot/top, keep the diamond + interior!
    a_top, a_bot = anchors["top"], anchors["bot"]
    body_shapes: List[Dict[str, Any]] = []
    min_y, max_y = 1e9, -1e9
    cx_list: List[float] = []
    for s in shapes:
        if s["kind"] == "poly" and len(s["points"]) == 2 and not s.get("filled"):
            p0, p1 = s["points"]
            # Skip outer stub wires connecting to (0,-0.65) or (0,0.65)
            d_top = min(math.hypot(p0[0] - a_top[0], p0[1] - a_top[1]),
                        math.hypot(p1[0] - a_top[0], p1[1] - a_top[1]))
            d_bot = min(math.hypot(p0[0] - a_bot[0], p0[1] - a_bot[1]),
                        math.hypot(p1[0] - a_bot[0], p1[1] - a_bot[1]))
            if d_top < 1.0 or d_bot < 1.0:
                continue
        body_shapes.append(s)
        if s["kind"] == "poly":
            for x, y in s["points"]:
                min_y = min(min_y, y)
                max_y = max(max_y, y)
                cx_list.append(x)
        elif s["kind"] == "ellipse":
            min_y = min(min_y, s["tl"][1], s["br"][1])
            max_y = max(max_y, s["tl"][1], s["br"][1])
            cx_list.extend([s["tl"][0], s["br"][0]])

    svg_cx = 0.5 * (min(cx_list) + max(cx_list))
    svg_cy = 0.5 * (min_y + max_y)
    # Scale diamond height to EXACTLY 40 scene units (y = -20 to y = +20), centered at x = 16, y = 0!
    scale = 40.0 / max(max_y - min_y, 1e-6)
    prims = _shapes_to_calibrated_primitives(
        body_shapes, (svg_cx, svg_cy), scale, scale, offset_x=16.0, offset_y=0.0
    )

    # Clean output leads from diamond top (16,-20) & bottom (16,+20) to n+=(40,-20) & n-=(40,+20)
    prims.extend(
        [
            {"type": "line", "x1": 16.0, "y1": -20.0, "x2": 40.0, "y2": -20.0, "role": "component"},
            {"type": "line", "x1": 16.0, "y1": 20.0, "x2": 40.0, "y2": 20.0, "role": "component"},
            # Control input sensing terminals (open terminals with ocirc + '+'/'-' signs, no shorting bar!)
            {"type": "line", "x1": -40.0, "y1": -20.0, "x2": -22.0, "y2": -20.0, "role": "component"},
            {"type": "line", "x1": -40.0, "y1": 20.0, "x2": -22.0, "y2": 20.0, "role": "component"},
            {"type": "ellipse", "x": -22.0, "y": -23.0, "width": 6.0, "height": 6.0, "role": "accent"},
            {"type": "ellipse", "x": -22.0, "y": 17.0, "width": 6.0, "height": 6.0, "role": "accent"},
            # Subtle dashed control-coupling indicator between sensing pair and diamond
            {"type": "line", "x1": -19.0, "y1": -13.0, "x2": -19.0, "y2": -8.0, "strokeWidth": 1.1, "role": "accent"},
            {"type": "line", "x1": -19.0, "y1": -3.0, "x2": -19.0, "y2": 3.0, "strokeWidth": 1.1, "role": "accent"},
            {"type": "line", "x1": -19.0, "y1": 8.0, "x2": -19.0, "y2": 13.0, "strokeWidth": 1.1, "role": "accent"},
            {"type": "line", "x1": -15.0, "y1": 0.0, "x2": -10.0, "y2": 0.0, "strokeWidth": 1.1, "role": "accent"},
            # Crisp vector '+' and '-' polarity marks near nc+ / nc-
            {"type": "line", "x1": -34.0, "y1": -12.0, "x2": -28.0, "y2": -12.0, "strokeWidth": 1.3, "role": "accent"},
            {"type": "line", "x1": -31.0, "y1": -15.0, "x2": -31.0, "y2": -9.0, "strokeWidth": 1.3, "role": "accent"},
            {"type": "line", "x1": -34.0, "y1": 12.0, "x2": -28.0, "y2": 12.0, "strokeWidth": 1.3, "role": "accent"},
        ]
    )
    return prims


def _extract_transformer() -> List[Dict[str, Any]]:
    """Extract CircuiTikZ `transformer core` aligned cleanly to pins P1(-40,-20), P2(-40,20), S1(40,-20), S2(40,20)."""
    body = "\\node[transformer core] (N) at (0,0) {};"
    pin_targets = {
        "A1": (-40.0, -20.0),
        "A2": (-40.0, 20.0),
        "B1": (40.0, -20.0),
        "B2": (40.0, 20.0),
    }
    shapes, anchors = _compile_calibrated_svg(
        body,
        style_options="american",
        anchor_exprs={k: f"(N.{k})" for k in list(pin_targets.keys()) + ["center"]},
    )
    svg_dy = abs(anchors["A2"][1] - anchors["A1"][1])
    scale = 40.0 / max(svg_dy, 1e-6)
    svg_cx = 0.25 * sum(anchors[k][0] for k in pin_targets)
    svg_cy = 0.25 * sum(anchors[k][1] for k in pin_targets)
    prims = _shapes_to_calibrated_primitives(shapes, (svg_cx, svg_cy), scale, scale)

    # Extend straight horizontal leads from A1/A2/B1/B2 to exact pins (-40,±20) and (40,±20)
    for anc_name, (px, py) in pin_targets.items():
        ax = round((anchors[anc_name][0] - svg_cx) * scale, 2)
        ay = round((anchors[anc_name][1] - svg_cy) * scale, 2)
        if math.hypot(px - ax, py - ay) > 0.35:
            prims.append({"type": "line", "x1": ax, "y1": py, "x2": px, "y2": py, "role": "component"})
    return prims


def _extract_opamp(five_pin: bool) -> List[Dict[str, Any]]:
    """Extract exact CircuiTikZ `op amp` aligned flush to +(-40,-20), -(-40,20), out(40,0) (+ v+, v-)."""
    fname = "opamp_5pin.sym.json" if five_pin else "opamp_3pin.sym.json"
    existing = json.loads((SYMBOLS_DIR / fname).read_text(encoding="utf-8"))
    pin_map = {p["name"]: (float(p["x"]), float(p["y"])) for p in existing["pins"]}

    plus_is_top = pin_map["+"][1] < pin_map["-"][1]
    node_spec = "op amp, noinv input up" if plus_is_top else "op amp"
    anchors_target = {
        "+": pin_map["+"],
        "-": pin_map["-"],
        "out": pin_map["out"],
    }
    if five_pin:
        anchors_target["up"] = pin_map["v+"]
        anchors_target["down"] = pin_map["v-"]

    body = f"\\node[{node_spec}] (N) at (0,0) {{}};"
    shapes, anchors = _compile_calibrated_svg(
        body,
        style_options="american",
        anchor_exprs={k: f"(N.{k})" for k in list(anchors_target.keys()) + ["center", "up", "down"]},
    )
    svg_dy = abs(anchors["+"][1] - anchors["-"][1])
    target_dy = abs(pin_map["+"][1] - pin_map["-"][1])
    scale = target_dy / max(svg_dy, 1e-6)
    # Center horizontally on N.up/N.down axis so v+(0,-40) and v-(0,+40) are dead-straight vertical!
    svg_origin = (anchors["up"][0], 0.5 * (anchors["+"][1] + anchors["-"][1]))
    prims = _shapes_to_calibrated_primitives(shapes, svg_origin, scale, scale)

    # Clamp CircuiTikZ's outer horizontal stub leads cleanly to [-40, +40] so there's zero overhang past pins
    for p in prims:
        if p["type"] == "line" and abs(p["y1"] - p["y2"]) < 0.2:
            for key in ("x1", "x2"):
                if p[key] < -40.0:
                    p[key] = -40.0
                elif p[key] > 40.0:
                    p[key] = 40.0

    # Ensure leads reach every pin cleanly (especially v+ and v- vertical leads)
    for anc_name, (px, py) in anchors_target.items():
        ax = round((anchors[anc_name][0] - svg_origin[0]) * scale, 2)
        ay = round((anchors[anc_name][1] - svg_origin[1]) * scale, 2)
        if anc_name in ("up", "down"):
            if math.hypot(px - ax, py - ay) > 0.35:
                prims.append({"type": "line", "x1": px, "y1": ay, "x2": px, "y2": py, "role": "component"})
        else:
            # Horizontal pin: only extend if CircuiTikZ stub stopped short of ±40
            if (px < 0 and ax > px + 0.35) or (px > 0 and ax < px - 0.35):
                prims.append({"type": "line", "x1": ax, "y1": py, "x2": px, "y2": py, "role": "component"})

    if five_pin:
        prims.append({"type": "text", "x": 5.0, "y": -29.0, "text": "V+", "fontSize": 6.5, "role": "accent"})
        prims.append({"type": "text", "x": 5.0, "y": 32.0, "text": "V-", "fontSize": 6.5, "role": "accent"})
    return prims


def _leftmost_x_at_y(prims: List[Dict[str, Any]], target_y: float) -> float:
    """Find the leftmost x coordinate where any polyline/line body crosses y = target_y."""
    xs: List[float] = []
    for p in prims:
        segs: List[Tuple[Tuple[float, float], Tuple[float, float]]] = []
        if p["type"] == "line":
            segs.append(((p["x1"], p["y1"]), (p["x2"], p["y2"])))
        elif p["type"] == "polyline":
            pts = p["points"]
            for k in range(len(pts) - 1):
                segs.append(((pts[k][0], pts[k][1]), (pts[k + 1][0], pts[k + 1][1])))
            if p.get("closed") and len(pts) >= 3:
                segs.append(((pts[-1][0], pts[-1][1]), (pts[0][0], pts[0][1])))
        for (x1, y1), (x2, y2) in segs:
            if (y1 - target_y) * (y2 - target_y) <= 0.0:
                if abs(y2 - y1) > 1e-6:
                    t = (target_y - y1) / (y2 - y1)
                    xs.append(x1 + t * (x2 - x1))
                elif abs(y1 - target_y) < 0.2:
                    xs.extend([x1, x2])
    return min(xs) if xs else -26.0


def _extract_logic_gate(ctikz_port: str, sym_data: Dict[str, Any]) -> List[Dict[str, Any]]:
    """
    Extract exact, UNDISTORTED 1:1 CircuiTikZ American logic port scaled cleanly inside x=[-28,+28],
    with crisp horizontal leads meeting the exact gate body contour at pins A/B(-40,±20) and Y(40,0).
    """
    pin_map = {p["name"]: (float(p["x"]), float(p["y"])) for p in sym_data["pins"]}
    if "B" not in pin_map:
        # Single-input NOT gate: CircuiTikZ native leads fit [-40,+40] perfectly!
        anc_map = {"in": pin_map["A"], "out": pin_map["Y"]}
        body = f"\\node[{ctikz_port}] (N) at (0,0) {{}};"
        shapes, anchors = _compile_calibrated_svg(
            body,
            style_options="american",
            anchor_exprs={k: f"(N.{k})" for k in list(anc_map.keys()) + ["center"]},
        )
        svg_dx = abs(anchors["out"][0] - anchors["in"][0])
        scale = 80.0 / max(svg_dx, 1e-6)
        svg_mid_x = 0.5 * (anchors["in"][0] + anchors["out"][0])
        svg_mid_y = anchors["out"][1]
        return _shapes_to_calibrated_primitives(shapes, (svg_mid_x, svg_mid_y), scale, scale)

    # 2-input American logic gate: keep 100% undistorted CircuiTikZ body (and circular bubble!)
    # Strip CircuiTikZ's outer 0.4pt stub leads (strokeWidth == 0.0 and 2-point horizontal),
    # scale body uniformly to 54 units wide (centered in [-27, +27], height ~56 units [-28, +28]),
    # then connect straight leads from (-40, ±20) directly to the exact left body contour!
    body = f"\\node[{ctikz_port}] (N) at (0,0) {{}};"
    shapes, anchors = _compile_calibrated_svg(
        body,
        style_options="american",
        anchor_exprs={"in 1": "(N.in 1)", "in 2": "(N.in 2)", "out": "(N.out)", "center": "(N.center)"},
    )
    body_shapes = [
        s for s in shapes
        if not (s["kind"] == "poly" and len(s["points"]) == 2 and s.get("strokeWidth", 0.0) == 0.0)
    ]
    xs_all: List[float] = []
    ys_all: List[float] = []
    for s in body_shapes:
        if s["kind"] == "poly":
            for x, y in s["points"]:
                xs_all.append(x)
                ys_all.append(y)
        elif s["kind"] == "ellipse":
            xs_all.extend([s["tl"][0], s["br"][0]])
            ys_all.extend([s["tl"][1], s["br"][1]])

    min_x, max_x = min(xs_all), max(xs_all)
    min_y, max_y = min(ys_all), max(ys_all)
    svg_cx = 0.5 * (min_x + max_x)
    svg_cy = 0.5 * (min_y + max_y)

    # Uniform scale so body fits cleanly inside x ∈ [-27, +27] and y ∈ [-29, +29]
    # (so pins at y = ±20 sit well inside the gate body's vertical span!)
    scale_by_w = 54.0 / max(max_x - min_x, 1e-6)
    scale_by_h = 56.0 / max(max_y - min_y, 1e-6)
    scale = min(scale_by_w, scale_by_h)
    # Guarantee body half-height is at least 26 so y=±20 leads always hit cleanly inside the body
    if 0.5 * (max_y - min_y) * scale < 26.0:
        scale = 52.0 / max(max_y - min_y, 1e-6)

    prims = _shapes_to_calibrated_primitives(body_shapes, (svg_cx, svg_cy), scale, scale)
    body_right_x = round((max_x - svg_cx) * scale, 2)

    # Connect crisp horizontal leads from A(-40,-20), B(-40,+20) to exact left body contour, and output to Y(40,0)
    for pin_name in ("A", "B"):
        px, py = pin_map[pin_name]
        hit_x = round(_leftmost_x_at_y(prims, py), 2)
        prims.append({"type": "line", "x1": px, "y1": py, "x2": hit_x, "y2": py, "role": "component"})
    yx, yy = pin_map["Y"]
    prims.append({"type": "line", "x1": body_right_x, "y1": yy, "x2": yx, "y2": yy, "role": "component"})
    return prims


def _extract_transistor(ctikz_node: str, sym_data: Dict[str, Any]) -> List[Dict[str, Any]]:
    """Extract exact CircuiTikZ BJT (npn/pnp) or MOSFET (nmos/pmos) aligned to exact pins."""
    pin_map = {p["name"]: (float(p["x"]), float(p["y"])) for p in sym_data["pins"]}
    # CircuiTikZ anchor names match our pin names 1:1 (B, C, E for BJT; G, D, S for MOSFET!)
    anc_names = list(pin_map.keys())
    body = f"\\node[{ctikz_node}] (N) at (0,0) {{}};"
    shapes, anchors = _compile_calibrated_svg(
        body,
        style_options="american",
        anchor_exprs={k: f"(N.{k})" for k in anc_names + ["center"]},
    )

    # Top/bottom pins are C/E (BJT) or D/S (MOSFET): span = 80 units (-40 .. +40)
    top_pin_name = min(anc_names, key=lambda n: pin_map[n][1])
    bot_pin_name = max(anc_names, key=lambda n: pin_map[n][1])
    left_pin_name = min(anc_names, key=lambda n: pin_map[n][0])

    svg_dy = abs(anchors[bot_pin_name][1] - anchors[top_pin_name][1])
    target_dy = abs(pin_map[bot_pin_name][1] - pin_map[top_pin_name][1])
    scale = target_dy / max(svg_dy, 1e-6)

    # Align top/bottom vertical axis exactly to x = pin_map[top_pin_name][0] (20.0) and y_mid = 0.0!
    svg_axis_x = 0.5 * (anchors[top_pin_name][0] + anchors[bot_pin_name][0])
    svg_mid_y = 0.5 * (anchors[top_pin_name][1] + anchors[bot_pin_name][1])
    target_axis_x = pin_map[top_pin_name][0]
    target_mid_y = 0.5 * (pin_map[top_pin_name][1] + pin_map[bot_pin_name][1])

    prims = _shapes_to_calibrated_primitives(
        shapes, (svg_axis_x, svg_mid_y), scale, scale, offset_x=target_axis_x, offset_y=target_mid_y
    )

    # Extend Base/Gate lead cleanly to exact left pin (-40, 0) if shorter
    lx = round((anchors[left_pin_name][0] - svg_axis_x) * scale + target_axis_x, 2)
    ly = round((anchors[left_pin_name][1] - svg_mid_y) * scale + target_mid_y, 2)
    px, py = pin_map[left_pin_name]
    if math.hypot(px - lx, py - ly) > 0.35:
        prims.append({"type": "line", "x1": lx, "y1": ly, "x2": px, "y2": py, "role": "component"})

    return prims


def _extract_ground_or_rail(ctikz_spec: str, sym_data: Dict[str, Any]) -> List[Dict[str, Any]]:
    """Extract exact CircuiTikZ ground / vcc / vee / vdd-bar aligned to pin (0, 0)."""
    pin = sym_data["pins"][0]
    px, py = float(pin["x"]), float(pin["y"])
    if ctikz_spec == "vdd_tbar":
        body = "\\draw (0,0) -- (0,0.45) node[tground, yscale=-1]{};"
    else:
        body = f"\\draw (0,0) node[{ctikz_spec}] {{}};"
    shapes, anchors = _compile_calibrated_svg(
        body, style_options="american", anchor_exprs={"pin": "(0,0)"}
    )
    u_o = anchors["__origin__"]
    u_x = anchors["__unit_x__"]
    bp_per_cm = math.hypot(u_x[0] - u_o[0], u_x[1] - u_o[1])
    scale = 42.0 / max(bp_per_cm, 1e-6)
    return _shapes_to_calibrated_primitives(shapes, anchors["pin"], scale, scale, offset_x=px, offset_y=py)


def _extract_vswitch(sym_data: Dict[str, Any]) -> List[Dict[str, Any]]:
    """Extract exact CircuiTikZ `nos` switch for pins 1/2 + clean open control leads nc+/nc-."""
    pin_map = {p["name"]: (float(p["x"]), float(p["y"])) for p in sym_data["pins"]}
    prims = _extract_bipole("nos", pin_map["1"], pin_map["2"], style_options="american")
    nc_p = pin_map["nc+"]
    nc_m = pin_map["nc-"]
    # Clean open sensing terminals (no visual shorting bar!) + dashed coupling to switch blade
    prims.extend(
        [
            {"type": "line", "x1": nc_p[0], "y1": nc_p[1], "x2": nc_p[0], "y2": 25.0, "strokeWidth": 1.5, "role": "component"},
            {"type": "line", "x1": nc_m[0], "y1": nc_m[1], "x2": nc_m[0], "y2": 25.0, "strokeWidth": 1.5, "role": "component"},
            {"type": "ellipse", "x": nc_p[0] - 3.0, "y": 19.0, "width": 6.0, "height": 6.0, "role": "accent"},
            {"type": "ellipse", "x": nc_m[0] - 3.0, "y": 19.0, "width": 6.0, "height": 6.0, "role": "accent"},
            # Dashed horizontal coupling between open terminals + dashed vertical actuation line to blade
            {"type": "line", "x1": -14.0, "y1": 22.0, "x2": -8.0, "y2": 22.0, "strokeWidth": 1.1, "role": "accent"},
            {"type": "line", "x1": -3.0, "y1": 22.0, "x2": 3.0, "y2": 22.0, "strokeWidth": 1.1, "role": "accent"},
            {"type": "line", "x1": 8.0, "y1": 22.0, "x2": 14.0, "y2": 22.0, "strokeWidth": 1.1, "role": "accent"},
            {"type": "line", "x1": 0.0, "y1": 19.0, "x2": 0.0, "y2": 13.0, "strokeWidth": 1.1, "role": "accent"},
            {"type": "line", "x1": 0.0, "y1": 9.0, "x2": 0.0, "y2": 3.0, "strokeWidth": 1.1, "role": "accent"},
            # Vector '+' and '-'
            {"type": "line", "x1": nc_p[0] - 11.0, "y1": 31.0, "x2": nc_p[0] - 5.0, "y2": 31.0, "strokeWidth": 1.3, "role": "accent"},
            {"type": "line", "x1": nc_p[0] - 8.0, "y1": 28.0, "x2": nc_p[0] - 8.0, "y2": 34.0, "strokeWidth": 1.3, "role": "accent"},
            {"type": "line", "x1": nc_m[0] + 5.0, "y1": 31.0, "x2": nc_m[0] + 11.0, "y2": 31.0, "strokeWidth": 1.3, "role": "accent"},
        ]
    )
    return prims


def regenerate_all(only_files: Optional[List[str]] = None) -> None:
    # Increase Bezier sampling density for ultra-smooth CircuiTikZ curves
    orig_cubic = ce._sample_cubic
    ce._sample_cubic = lambda p0, p1, p2, p3, steps=12: orig_cubic(p0, p1, p2, p3, steps=12)

    bipole_specs: Dict[str, Tuple[str, str, bool]] = {
        # filename: (circuitikz_bipole, style_options, reverse_pins_for_polarity)
        "resistor.sym.json": ("R", "american", False),
        "resistor_iec.sym.json": ("european resistor", "european", False),
        "capacitor.sym.json": ("C", "american", False),
        "inductor.sym.json": ("L", "american", False),
        "diode.sym.json": ("D", "american", False),
        "zener.sym.json": ("zD", "american", False),
        "schottky.sym.json": ("sD", "american", False),
        "led.sym.json": ("leD", "american", False),
        # In CircuiTikZ american style:
        #   to[V] / to[cV] puts '+' at FIRST point (top, y=-40) and '-' at SECOND point (bottom, y=+40)
        #   to[I] / to[cI] points arrow from FIRST point toward SECOND point!
        "vsource.sym.json": ("V", "american", False),
        "isource.sym.json": ("I", "american", True),
        "ccvs.sym.json": ("cV", "american", False),
        "cccs.sym.json": ("cI", "american", False),
    }

    transistor_specs = {
        "npn.sym.json": "npn",
        "pnp.sym.json": "pnp",
        "nmos.sym.json": "nmos",
        "pmos.sym.json": "pmos",
    }

    gate_specs = {
        "gate_and.sym.json": "american and port",
        "gate_nand.sym.json": "american nand port",
        "gate_or.sym.json": "american or port",
        "gate_nor.sym.json": "american nor port",
        "gate_xor.sym.json": "american xor port",
        "gate_not.sym.json": "american not port",
    }

    ground_rail_specs = {
        "gnd.sym.json": "ground",
        "vcc.sym.json": "vcc",
        "vss.sym.json": "vee",
        "vdd.sym.json": "vdd_tbar",
    }

    updated = 0
    for path in sorted(SYMBOLS_DIR.glob("*.sym.json")):
        fname = path.name
        if only_files and fname not in only_files and fname.replace(".sym.json", "") not in only_files:
            continue
        data = json.loads(path.read_text(encoding="utf-8"))
        pins = data["pins"]

        if fname in bipole_specs:
            elem, style_opts, rev = bipole_specs[fname]
            p1 = (float(pins[0]["x"]), float(pins[0]["y"]))
            p2 = (float(pins[1]["x"]), float(pins[1]["y"]))
            if rev:
                p1, p2 = p2, p1
            prims = _extract_bipole(elem, p1, p2, style_options=style_opts)
        elif fname in transistor_specs:
            prims = _extract_transistor(transistor_specs[fname], data)
        elif fname in gate_specs:
            prims = _extract_logic_gate(gate_specs[fname], data)
        elif fname in ground_rail_specs:
            prims = _extract_ground_or_rail(ground_rail_specs[fname], data)
        elif fname == "opamp_3pin.sym.json":
            prims = _extract_opamp(five_pin=False)
        elif fname == "opamp_5pin.sym.json":
            prims = _extract_opamp(five_pin=True)
        elif fname == "vcvs.sym.json":
            prims = _extract_controlled_4pin("cV")
        elif fname == "vccs.sym.json":
            prims = _extract_controlled_4pin("cI")
        elif fname == "transformer.sym.json":
            prims = _extract_transformer()
        elif fname == "vswitch.sym.json":
            prims = _extract_vswitch(data)
        elif fname == "port.sym.json":
            # Keep clean custom net port flag untouched (not a CircuiTikZ component shape)
            print(f"  [keep] {fname}")
            continue
        else:
            print(f"  [skip] {fname}")
            continue

        if not prims:
            raise RuntimeError(f"Extraction produced 0 primitives for {fname}")

        data["primitives"] = prims
        path.write_text(json.dumps(data, indent=4) + "\n", encoding="utf-8")
        updated += 1
        print(f"  [ok]   {fname:24s} -> {len(prims):3d} CircuiTikZ primitives")

    print(f"\nRegenerated {updated} standard symbols directly from CircuiTikZ.")


if __name__ == "__main__":
    regenerate_all(sys.argv[1:] or None)
