#!/usr/bin/env python3
"""
Extract theme-aware Qucs-SE vector symbols (.sym.json) directly from LaTeX CircuiTikZ.

Uses locally installed `pdflatex` (or `lualatex`) + `dvisvgm` to compile a minimal
CircuiTikZ snippet to SVG, then converts SVG geometry into Qucs-SE declarative
JSON primitives aligned to the 20-unit schematic grid.

Zero runtime TeX dependency for Qucs-SE itself — this tool is used at authoring/build
time or optionally from the Symbol Editor's "Import from CircuiTikZ" dialog.
"""

from __future__ import annotations

import argparse
import json
import math
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence, Tuple


def _find_latex_tools() -> Tuple[List[str], str, bool]:
    # Prefer DVI output so dvisvgm converts directly without Ghostscript PDF dependency.
    latex_bin = shutil.which("latex")
    pdflatex_bin = shutil.which("pdflatex")
    lualatex_bin = shutil.which("lualatex")
    dvisvgm = shutil.which("dvisvgm")

    if not dvisvgm:
        raise RuntimeError(
            "'dvisvgm' was not found in PATH. Install dvisvgm (TeX Live) to convert TeX output to SVG."
        )

    if latex_bin:
        return [latex_bin, "-interaction=nonstopmode", "-halt-on-error"], dvisvgm, True
    if pdflatex_bin:
        return [
            pdflatex_bin,
            "-output-format=dvi",
            "-interaction=nonstopmode",
            "-halt-on-error",
        ], dvisvgm, True
    if lualatex_bin:
        return [
            lualatex_bin,
            "--output-format=dvi",
            "-interaction=nonstopmode",
            "-halt-on-error",
        ], dvisvgm, True

    raise RuntimeError(
        "Neither 'latex', 'pdflatex', nor 'lualatex' was found in PATH. "
        "Install TeX Live with circuitikz to extract symbols."
    )


def _build_tex_document(
    *,
    bipole: Optional[str],
    node: Optional[str],
    snippet: Optional[str],
    style_options: str,
) -> str:
    if snippet:
        body = snippet
    elif bipole:
        # 2cm span maps cleanly to 80 schematic units (-40 .. +40)
        body = f"\\draw (0,0) to[{bipole}] (2,0);"
    elif node:
        body = f"\\node[{node}] (N) at (0,0) {{}};"
    else:
        raise ValueError("One of --bipole, --node, or --snippet must be provided.")

    opts = f"[{style_options}]" if style_options.strip() else ""
    return (
        "\\documentclass[dvisvgm,border=2pt]{standalone}\n"
        f"\\usepackage{opts}{{circuitikz}}\n"
        "\\begin{document}\n"
        "\\begin{circuitikz}\n"
        f"{body}\n"
        "\\end{circuitikz}\n"
        "\\end{document}\n"
    )


def _compile_to_svg(tex_source: str) -> str:
    latex_cmd, dvisvgm, use_dvi = _find_latex_tools()
    with tempfile.TemporaryDirectory(prefix="qucsse_ctikz_") as tmp:
        tmp_path = Path(tmp)
        tex_file = tmp_path / "sym.tex"
        tex_file.write_text(tex_source, encoding="utf-8")

        proc = subprocess.run(
            [*latex_cmd, str(tex_file)],
            cwd=tmp_path,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            timeout=30,
        )
        out_file = tmp_path / ("sym.dvi" if use_dvi else "sym.pdf")
        if proc.returncode != 0 or not out_file.exists():
            tail = "\n".join(proc.stdout.splitlines()[-25:])
            raise RuntimeError(f"LaTeX compilation failed:\n{tail}")

        svg_file = tmp_path / "sym.svg"
        dvi_args = [dvisvgm, "--no-fonts", "-n", "-o", str(svg_file), str(out_file)]
        if not use_dvi:
            dvi_args.insert(1, "--pdf")
        conv = subprocess.run(
            dvi_args,
            cwd=tmp_path,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            timeout=30,
        )
        if conv.returncode != 0 or not svg_file.exists():
            raise RuntimeError(f"dvisvgm failed:\n{conv.stdout}")

        return svg_file.read_text(encoding="utf-8")


# 2D affine matrix represented as (a, b, c, d, e, f):
# x' = a*x + c*y + e, y' = b*x + d*y + f
Matrix = Tuple[float, float, float, float, float, float]
IDENTITY: Matrix = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)


def _mul_matrix(m1: Matrix, m2: Matrix) -> Matrix:
    a1, b1, c1, d1, e1, f1 = m1
    a2, b2, c2, d2, e2, f2 = m2
    return (
        a1 * a2 + c1 * b2,
        b1 * a2 + d1 * b2,
        a1 * c2 + c1 * d2,
        b1 * c2 + d1 * d2,
        a1 * e2 + c1 * f2 + e1,
        b1 * e2 + d1 * f2 + f1,
    )


def _apply_matrix(m: Matrix, x: float, y: float) -> Tuple[float, float]:
    a, b, c, d, e, f = m
    return (a * x + c * y + e, b * x + d * y + f)


def _parse_transform(attr: Optional[str]) -> Matrix:
    if not attr:
        return IDENTITY
    result = IDENTITY
    for match in re.finditer(r"([a-zA-Z]+)\s*\(([^)]*)\)", attr):
        fn = match.group(1).lower()
        nums = [float(v) for v in re.findall(r"[-+]?(?:\d*\.\d+|\d+)(?:[eE][-+]?\d+)?", match.group(2))]
        m = IDENTITY
        if fn == "matrix" and len(nums) == 6:
            m = (nums[0], nums[1], nums[2], nums[3], nums[4], nums[5])
        elif fn == "translate" and len(nums) >= 1:
            tx = nums[0]
            ty = nums[1] if len(nums) >= 2 else 0.0
            m = (1.0, 0.0, 0.0, 1.0, tx, ty)
        elif fn == "scale" and len(nums) >= 1:
            sx = nums[0]
            sy = nums[1] if len(nums) >= 2 else sx
            m = (sx, 0.0, 0.0, sy, 0.0, 0.0)
        elif fn == "rotate" and len(nums) >= 1:
            ang = math.radians(nums[0])
            ca, sa = math.cos(ang), math.sin(ang)
            m = (ca, sa, -sa, ca, 0.0, 0.0)
            if len(nums) == 3:
                cx, cy = nums[1], nums[2]
                m = _mul_matrix(_mul_matrix((1, 0, 0, 1, cx, cy), m), (1, 0, 0, 1, -cx, -cy))
        result = _mul_matrix(result, m)
    return result


def _sample_cubic(
    p0: Tuple[float, float],
    p1: Tuple[float, float],
    p2: Tuple[float, float],
    p3: Tuple[float, float],
    steps: int = 8,
) -> List[Tuple[float, float]]:
    pts: List[Tuple[float, float]] = []
    for i in range(1, steps + 1):
        t = i / steps
        mt = 1.0 - t
        x = mt**3 * p0[0] + 3 * mt**2 * t * p1[0] + 3 * mt * t**2 * p2[0] + t**3 * p3[0]
        y = mt**3 * p0[1] + 3 * mt**2 * t * p1[1] + 3 * mt * t**2 * p2[1] + t**3 * p3[1]
        pts.append((x, y))
    return pts


def _sample_quad(
    p0: Tuple[float, float],
    p1: Tuple[float, float],
    p2: Tuple[float, float],
    steps: int = 6,
) -> List[Tuple[float, float]]:
    pts: List[Tuple[float, float]] = []
    for i in range(1, steps + 1):
        t = i / steps
        mt = 1.0 - t
        x = mt**2 * p0[0] + 2 * mt * t * p1[0] + t**2 * p2[0]
        y = mt**2 * p0[1] + 2 * mt * t * p1[1] + t**2 * p2[1]
        pts.append((x, y))
    return pts


_PATH_TOKEN_RE = re.compile(
    r"[MmLlHhVvCcSsQqTtZz]|[-+]?(?:\d*\.\d+|\d+)(?:[eE][-+]?\d+)?"
)


def _parse_svg_path(d: str) -> List[Tuple[List[Tuple[float, float]], bool]]:
    tokens = _PATH_TOKEN_RE.findall(d)
    subpaths: List[Tuple[List[Tuple[float, float]], bool]] = []
    current: List[Tuple[float, float]] = []
    cx, cy = 0.0, 0.0
    sx, sy = 0.0, 0.0
    last_ctrl: Optional[Tuple[float, float]] = None
    cmd = ""
    i = 0

    def next_num() -> float:
        nonlocal i
        val = float(tokens[i])
        i += 1
        return val

    def is_cmd(tok: str) -> bool:
        return len(tok) == 1 and tok.isalpha()

    while i < len(tokens):
        if is_cmd(tokens[i]):
            cmd = tokens[i]
            i += 1
            if cmd in ("Z", "z"):
                if current:
                    subpaths.append((current, True))
                    current = []
                cx, cy = sx, sy
                last_ctrl = None
                continue
        if not cmd:
            break

        if cmd in ("M", "m"):
            if current:
                subpaths.append((current, False))
                current = []
            x, y = next_num(), next_num()
            if cmd == "m":
                x += cx
                y += cy
            cx, cy = x, y
            sx, sy = x, y
            current.append((cx, cy))
            cmd = "L" if cmd == "M" else "l"
            last_ctrl = None
        elif cmd in ("L", "l"):
            x, y = next_num(), next_num()
            if cmd == "l":
                x += cx
                y += cy
            cx, cy = x, y
            current.append((cx, cy))
            last_ctrl = None
        elif cmd in ("H", "h"):
            x = next_num()
            if cmd == "h":
                x += cx
            cx = x
            current.append((cx, cy))
            last_ctrl = None
        elif cmd in ("V", "v"):
            y = next_num()
            if cmd == "v":
                y += cy
            cy = y
            current.append((cx, cy))
            last_ctrl = None
        elif cmd in ("C", "c"):
            x1, y1 = next_num(), next_num()
            x2, y2 = next_num(), next_num()
            x, y = next_num(), next_num()
            if cmd == "c":
                x1 += cx
                y1 += cy
                x2 += cx
                y2 += cy
                x += cx
                y += cy
            current.extend(_sample_cubic((cx, cy), (x1, y1), (x2, y2), (x, y)))
            last_ctrl = (x2, y2)
            cx, cy = x, y
        elif cmd in ("S", "s"):
            x2, y2 = next_num(), next_num()
            x, y = next_num(), next_num()
            if cmd == "s":
                x2 += cx
                y2 += cy
                x += cx
                y += cy
            if last_ctrl is not None:
                x1 = 2 * cx - last_ctrl[0]
                y1 = 2 * cy - last_ctrl[1]
            else:
                x1, y1 = cx, cy
            current.extend(_sample_cubic((cx, cy), (x1, y1), (x2, y2), (x, y)))
            last_ctrl = (x2, y2)
            cx, cy = x, y
        elif cmd in ("Q", "q"):
            x1, y1 = next_num(), next_num()
            x, y = next_num(), next_num()
            if cmd == "q":
                x1 += cx
                y1 += cy
                x += cx
                y += cy
            current.extend(_sample_quad((cx, cy), (x1, y1), (x, y)))
            last_ctrl = (x1, y1)
            cx, cy = x, y
        elif cmd in ("T", "t"):
            x, y = next_num(), next_num()
            if cmd == "t":
                x += cx
                y += cy
            if last_ctrl is not None:
                x1 = 2 * cx - last_ctrl[0]
                y1 = 2 * cy - last_ctrl[1]
            else:
                x1, y1 = cx, cy
            current.extend(_sample_quad((cx, cy), (x1, y1), (x, y)))
            last_ctrl = (x1, y1)
            cx, cy = x, y
        else:
            break

    if current:
        subpaths.append((current, False))
    return subpaths


def _parse_style_map(elem: ET.Element) -> Dict[str, str]:
    style: Dict[str, str] = {}
    for k in ("fill", "stroke", "stroke-width"):
        if k in elem.attrib:
            style[k] = elem.attrib[k].strip()
    if "style" in elem.attrib:
        for item in elem.attrib["style"].split(";"):
            if ":" in item:
                k, v = item.split(":", 1)
                style[k.strip()] = v.strip()
    return style


def _svg_to_raw_shapes(svg_text: str) -> List[Dict[str, Any]]:
    root = ET.fromstring(svg_text)
    shapes: List[Dict[str, Any]] = []

    def walk(elem: ET.Element, parent_matrix: Matrix, parent_style: Dict[str, str]) -> None:
        tag = elem.tag.split("}")[-1]
        if tag in ("defs", "clipPath", "metadata", "title", "desc"):
            return
        local_m = _mul_matrix(parent_matrix, _parse_transform(elem.attrib.get("transform")))
        style = dict(parent_style)
        style.update(_parse_style_map(elem))

        fill_val = style.get("fill", "none").lower()
        stroke_val = style.get("stroke", "none").lower()
        filled = fill_val not in ("none", "transparent", "")
        stroked = stroke_val not in ("none", "transparent", "")
        if not filled and not stroked and tag in ("path", "line", "rect", "circle", "ellipse", "polyline", "polygon"):
            # SVG default fill is black if neither attribute is specified
            filled = True

        if tag == "path" and "d" in elem.attrib:
            for pts, closed in _parse_svg_path(elem.attrib["d"]):
                tpts = [_apply_matrix(local_m, x, y) for (x, y) in pts]
                if len(tpts) >= 2:
                    shapes.append({"kind": "poly", "points": tpts, "closed": closed or filled, "filled": filled})
        elif tag == "line":
            p1 = _apply_matrix(local_m, float(elem.attrib.get("x1", 0)), float(elem.attrib.get("y1", 0)))
            p2 = _apply_matrix(local_m, float(elem.attrib.get("x2", 0)), float(elem.attrib.get("y2", 0)))
            shapes.append({"kind": "poly", "points": [p1, p2], "closed": False, "filled": False})
        elif tag == "rect":
            x = float(elem.attrib.get("x", 0))
            y = float(elem.attrib.get("y", 0))
            w = float(elem.attrib.get("width", 0))
            h = float(elem.attrib.get("height", 0))
            pts = [
                _apply_matrix(local_m, x, y),
                _apply_matrix(local_m, x + w, y),
                _apply_matrix(local_m, x + w, y + h),
                _apply_matrix(local_m, x, y + h),
            ]
            shapes.append({"kind": "poly", "points": pts, "closed": True, "filled": filled})
        elif tag in ("polyline", "polygon") and "points" in elem.attrib:
            nums = [float(v) for v in re.findall(r"[-+]?(?:\d*\.\d+|\d+)(?:[eE][-+]?\d+)?", elem.attrib["points"])]
            pts = [_apply_matrix(local_m, nums[j], nums[j + 1]) for j in range(0, len(nums) - 1, 2)]
            if len(pts) >= 2:
                shapes.append({"kind": "poly", "points": pts, "closed": tag == "polygon", "filled": filled})
        elif tag in ("circle", "ellipse"):
            cx = float(elem.attrib.get("cx", 0))
            cy = float(elem.attrib.get("cy", 0))
            rx = float(elem.attrib.get("r", elem.attrib.get("rx", 0)))
            ry = float(elem.attrib.get("r", elem.attrib.get("ry", 0)))
            p_tl = _apply_matrix(local_m, cx - rx, cy - ry)
            p_br = _apply_matrix(local_m, cx + rx, cy + ry)
            shapes.append({"kind": "ellipse", "tl": p_tl, "br": p_br, "filled": filled})

        for child in elem:
            walk(child, local_m, style)

    walk(root, IDENTITY, {})
    return shapes


def _shapes_to_primitives(
    shapes: Sequence[Dict[str, Any]],
    target_span: float,
    snap_endpoints_to_grid: bool,
) -> Tuple[List[Dict[str, Any]], Tuple[float, float, float, float]]:
    all_x: List[float] = []
    all_y: List[float] = []
    for s in shapes:
        if s["kind"] == "poly":
            for x, y in s["points"]:
                all_x.append(x)
                all_y.append(y)
        elif s["kind"] == "ellipse":
            all_x.extend([s["tl"][0], s["br"][0]])
            all_y.extend([s["tl"][1], s["br"][1]])

    if not all_x or not all_y:
        return [], (-20.0, -20.0, 20.0, 20.0)

    min_x, max_x = min(all_x), max(all_x)
    min_y, max_y = min(all_y), max(all_y)
    cx = 0.5 * (min_x + max_x)
    cy = 0.5 * (min_y + max_y)
    span = max(max_x - min_x, max_y - min_y, 1e-6)
    scale = target_span / span

    def tx(x: float) -> float:
        return round((x - cx) * scale, 2)

    def ty(y: float) -> float:
        return round((y - cy) * scale, 2)

    primitives: List[Dict[str, Any]] = []
    for s in shapes:
        if s["kind"] == "ellipse":
            x1, y1 = tx(s["tl"][0]), ty(s["tl"][1])
            x2, y2 = tx(s["br"][0]), ty(s["br"][1])
            rx, ry = min(x1, x2), min(y1, y2)
            rw, rh = abs(x2 - x1), abs(y2 - y1)
            prim: Dict[str, Any] = {
                "type": "ellipse",
                "x": rx,
                "y": ry,
                "width": round(rw, 2),
                "height": round(rh, 2),
                "role": "component",
            }
            if s.get("filled"):
                prim["filled"] = True
            primitives.append(prim)
        elif s["kind"] == "poly":
            pts = [[tx(x), ty(y)] for (x, y) in s["points"]]
            # Deduplicate consecutive identical points
            dedup: List[List[float]] = []
            for pt in pts:
                if not dedup or (abs(dedup[-1][0] - pt[0]) > 0.05 or abs(dedup[-1][1] - pt[1]) > 0.05):
                    dedup.append(pt)
            if len(dedup) < 2:
                continue
            if len(dedup) == 2 and not s.get("filled"):
                primitives.append(
                    {
                        "type": "line",
                        "x1": dedup[0][0],
                        "y1": dedup[0][1],
                        "x2": dedup[1][0],
                        "y2": dedup[1][1],
                        "role": "component",
                    }
                )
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
                primitives.append(prim)

    out_bounds = (tx(min_x), ty(min_y), tx(max_x), ty(max_y))
    if snap_endpoints_to_grid:
        pass
    return primitives, out_bounds


def extract_symbol(
    *,
    bipole: Optional[str] = None,
    node: Optional[str] = None,
    snippet: Optional[str] = None,
    symbol_id: str = "custom:circuitikz_import",
    name: str = "CircuiTikZ Symbol",
    category: str = "Custom",
    style: str = "american",
    spice_prefix: str = "X",
    target_span: float = 80.0,
    style_options: str = "american",
) -> Dict[str, Any]:
    tex = _build_tex_document(
        bipole=bipole, node=node, snippet=snippet, style_options=style_options
    )
    svg = _compile_to_svg(tex)
    shapes = _svg_to_raw_shapes(svg)
    primitives, bounds = _shapes_to_primitives(shapes, target_span, snap_endpoints_to_grid=True)

    pins: List[Dict[str, Any]] = []
    if bipole:
        half = round((target_span / 2.0) / 20.0) * 20.0
        if half < 20.0:
            half = 40.0
        pins = [
            {"name": "1", "x": -half, "y": 0, "direction": "left"},
            {"name": "2", "x": half, "y": 0, "direction": "right"},
        ]
        tmpl = "{designator} {pin:1} {pin:2} {value}"
    else:
        bx1, _, bx2, _ = bounds
        left_x = math.floor(bx1 / 20.0) * 20.0
        right_x = math.ceil(bx2 / 20.0) * 20.0
        pins = [
            {"name": "1", "x": left_x, "y": 0, "direction": "left"},
            {"name": "2", "x": right_x, "y": 0, "direction": "right"},
        ]
        tmpl = "{designator} {pin:1} {pin:2} {value}"

    element_name = bipole or node or "custom"
    return {
        "schemaVersion": 1,
        "id": symbol_id,
        "name": name,
        "category": category,
        "style": style,
        "isGround": False,
        "spice": {
            "prefix": spice_prefix,
            "template": tmpl,
            "defaultParams": {"value": "1k"},
        },
        "circuitikz": {
            "element": element_name,
            "lcapyPrefix": spice_prefix,
        },
        "labelOffset": {"x": 0, "y": round(bounds[1] - 14.0, 1)},
        "valueOffset": {"x": 0, "y": round(bounds[3] + 16.0, 1)},
        "pins": pins,
        "primitives": primitives,
    }


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description="Extract Qucs-SE .sym.json vector symbols from LaTeX CircuiTikZ."
    )
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--bipole", help="CircuiTikZ bipole name (e.g. D, zD, leD, R, C, L)")
    group.add_argument("--node", help="CircuiTikZ node shape (e.g. npn, pnp, nmos, op amp)")
    group.add_argument("--snippet", help="Raw TikZ snippet placed inside circuitikz environment")

    parser.add_argument("--id", default="custom:circuitikz_import", help="Qucs-SE symbol ID")
    parser.add_argument("--name", default="CircuiTikZ Symbol", help="Display name")
    parser.add_argument("--category", default="Custom", help="Library category")
    parser.add_argument("--style", default="american", help="Symbol style tag")
    parser.add_argument("--prefix", default="X", help="SPICE designator prefix")
    parser.add_argument("--span", type=float, default=80.0, help="Target max dimension in scene units (default 80)")
    parser.add_argument("--ctikz-options", default="american", help="Options passed to \\usepackage[...]{circuitikz}")
    parser.add_argument("-o", "--output", help="Output .sym.json file path (stdout if omitted)")

    args = parser.parse_args(argv)
    try:
        sym = extract_symbol(
            bipole=args.bipole,
            node=args.node,
            snippet=args.snippet,
            symbol_id=args.id,
            name=args.name,
            category=args.category,
            style=args.style,
            spice_prefix=args.prefix,
            target_span=args.span,
            style_options=args.ctikz_options,
        )
    except Exception as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1

    text = json.dumps(sym, indent=4) + "\n"
    if args.output:
        out_path = Path(args.output)
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(text, encoding="utf-8")
    else:
        sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
