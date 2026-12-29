"""Exact-coordinate CircuiTikZ exporter for Qucs-SE schematics and derived Lcapy models."""

from __future__ import annotations

import re
from collections import Counter
from typing import Any, Callable, Dict, List, Optional, Tuple

from .schematic import ResolvedComponent, Schematic, strip_spice_braces
from .tex_renderer import wrap_standalone


def escape_latex_text(text: str) -> str:
    repl = {
        "\\": r"\textbackslash{}",
        "&": r"\&",
        "%": r"\%",
        "$": r"\$",
        "#": r"\#",
        "_": r"\_",
        "{": r"\{",
        "}": r"\}",
        "~": r"\textasciitilde{}",
        "^": r"\textasciicircum{}",
    }
    return "".join(repl.get(ch, ch) for ch in text)


def format_designator_latex(des: str) -> str:
    """Convert 'R1' -> 'R_{1}', 'V_in' -> 'V_{in}' for crisp LaTeX math labels."""
    m = re.match(r"^([A-Za-z]+)_?([A-Za-z0-9]+)$", des.strip())
    if m:
        return f"{m.group(1)}_{{{m.group(2)}}}"
    return escape_latex_text(des)


def format_value_latex(raw_val: str, prefix: str) -> str:
    """Format a component value nicely for CircuiTikZ labels."""
    txt = strip_spice_braces(raw_val)
    if not txt:
        return ""
    unit_map = {"R": r"\Omega", "C": "F", "L": "H"}
    unit = unit_map.get(prefix.upper(), "")
    m_frac = re.fullmatch(r"([+-]?\d+)\s*/\s*(\d+)", txt)
    if m_frac:
        unit_tex = rf"\,\mathrm{{{unit}}}" if unit else ""
        return rf"$\frac{{{m_frac.group(1)}}}{{{m_frac.group(2)}}}{unit_tex}$"
    m = re.match(
        r"^([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?)\s*(meg|[tgkmunpfµμ])?$",
        txt,
        re.IGNORECASE,
    )
    if m and unit:
        num = m.group(1)
        suf = m.group(2) or ""
        if suf.lower() == "meg":
            suf_tex = "M"
        elif suf.lower() in ("u", "µ", "μ"):
            suf_tex = r"\mu "
        elif suf.lower() == "k":
            suf_tex = "k"
        else:
            suf_tex = suf
        return f"${num}\\,\\mathrm{{{suf_tex}{unit}}}$"
    return escape_latex_text(txt)


def coord_fmt(v: float) -> str:
    if abs(v) < 1e-6:
        return "0"
    return f"{v:.3f}".rstrip("0").rstrip(".")


def _build_projection(
    schematic: Schematic, units_per_cm: float
) -> Optional[Callable[[float, float], str]]:
    all_xs: List[float] = []
    all_ys: List[float] = []
    for w in schematic.wires:
        all_xs.extend([w.x1, w.x2])
        all_ys.extend([w.y1, w.y2])
    for c in schematic.components:
        all_xs.append(c.x)
        all_ys.append(c.y)
        for px, py in c.pin_coords.values():
            all_xs.append(px)
            all_ys.append(py)
    for lbl in schematic.labels:
        all_xs.append(lbl.x)
        all_ys.append(lbl.y)
    if not all_xs:
        return None
    min_x = min(all_xs)
    max_y = max(all_ys)

    def pt_str(x: float, y: float) -> str:
        tx = (x - min_x) / units_per_cm
        ty = (max_y - y) / units_per_cm
        return f"({coord_fmt(tx)},{coord_fmt(ty)})"

    return pt_str


def _compute_junction_points(schematic: Schematic) -> List[Tuple[int, int]]:
    degree: Counter[Tuple[int, int]] = Counter()
    for w in schematic.wires:
        pa = (int(round(w.x1)), int(round(w.y1)))
        pb = (int(round(w.x2)), int(round(w.y2)))
        if pa != pb:
            degree[pa] += 1
            degree[pb] += 1
    for c in schematic.components:
        for px, py in c.pin_coords.values():
            degree[(int(round(px)), int(round(py)))] += 1

    t_junctions: set[Tuple[int, int]] = set()
    all_pts = list(degree.keys())
    for w in schematic.wires:
        pa = (int(round(w.x1)), int(round(w.y1)))
        pb = (int(round(w.x2)), int(round(w.y2)))
        for pt in all_pts:
            if pt != pa and pt != pb:
                cross = (pb[0] - pa[0]) * (pt[1] - pa[1]) - (pb[1] - pa[1]) * (pt[0] - pa[0])
                if (
                    cross == 0
                    and min(pa[0], pb[0]) <= pt[0] <= max(pa[0], pb[0])
                    and min(pa[1], pb[1]) <= pt[1] <= max(pa[1], pb[1])
                ):
                    t_junctions.add(pt)

    return sorted(pt for pt, deg in degree.items() if deg >= 3 or pt in t_junctions)


def _emit_ground_or_rail(
    c: ResolvedComponent, pt_str: Callable[[float, float], str], lines: List[str]
) -> bool:
    pins = c.pin_order
    if c.is_ground:
        p = c.pin_coords.get(pins[0], (c.x, c.y)) if pins else (c.x, c.y)
        rot_opt = f", rotate={-c.rotation}" if c.rotation % 360 != 0 else ""
        lines.append(f"    \\draw {pt_str(p[0], p[1])} node[ground{rot_opt}] {{}};")
        return True
    if c.is_power_rail:
        p = c.pin_coords.get(pins[0], (c.x, c.y)) if pins else (c.x, c.y)
        rail_name = (
            c.parameters.get("net")
            or c.parameters.get("value")
            or (c.symbol.get("defaultNetName", "") if c.symbol else "")
            or c.designator
        )
        rail_tex = escape_latex_text(rail_name)
        elem = c.circuitikz_element
        if elem in ("vcc", "tground"):
            lines.append(f"    \\draw {pt_str(p[0], p[1])} node[vcc] {{{rail_tex}}};")
        elif elem == "vee":
            lines.append(f"    \\draw {pt_str(p[0], p[1])} node[vee] {{{rail_tex}}};")
        else:
            lines.append(
                f"    \\draw {pt_str(p[0], p[1])} node[ocirc, label=above:{{{rail_tex}}}] {{}};"
            )
        return True
    return False


def _emit_labels(
    schematic: Schematic, pt_str: Callable[[float, float], str], lines: List[str]
) -> None:
    visible_labels = [lbl for lbl in schematic.labels if lbl.name and lbl.name != "0"]
    if not visible_labels:
        return
    lines.append("    % Net labels")
    for lbl in visible_labels:
        anchor_dir = "above"
        if lbl.text_offset:
            ox, oy = lbl.text_offset
            if abs(ox) > abs(oy):
                anchor_dir = "right" if ox > 0 else "left"
            else:
                anchor_dir = "below" if oy > 0 else "above"
        lines.append(
            f"    \\node[ocirc, label={anchor_dir}:{{\\texttt{{{escape_latex_text(lbl.name)}}}}}] "
            f"at {pt_str(lbl.x, lbl.y)} {{}};"
        )


def _source_bipole_endpoints(
    elem: str, c: ResolvedComponent, fallback: Tuple[Tuple[float, float], Tuple[float, float]]
) -> Tuple[Tuple[float, float], Tuple[float, float]]:
    """Return (start, end) coordinates matching CircuiTikZ american polarity conventions.

    In CircuiTikZ american style:
      - to[V] / to[cV]: places '+' at the FIRST point and '-' at the SECOND point.
      - to[I] / to[cI]: arrow points from FIRST point toward SECOND point.
        Our independent current source (isource) has pin '+' at top and '-' at bottom with
        arrow pointing upward toward '+', so start='-', end='+'.
        Our controlled current sources (vccs/cccs) have pins n+ (top) and n- (bottom) with
        SPICE current flowing from n+ to n-, so start='n+', end='n-'.
    """
    if elem in ("V", "cV"):
        if "+" in c.pin_coords and "-" in c.pin_coords:
            return c.pin_coords["+"], c.pin_coords["-"]
        if "n+" in c.pin_coords and "n-" in c.pin_coords:
            return c.pin_coords["n+"], c.pin_coords["n-"]
    elif elem == "I":
        if "+" in c.pin_coords and "-" in c.pin_coords:
            return c.pin_coords["-"], c.pin_coords["+"]
    elif elem == "cI":
        if "n+" in c.pin_coords and "n-" in c.pin_coords:
            return c.pin_coords["n+"], c.pin_coords["n-"]
        if "+" in c.pin_coords and "-" in c.pin_coords:
            return c.pin_coords["-"], c.pin_coords["+"]
    return fallback


_BIPOLE_ELEMENTS = {
    "R",
    "european resistor",
    "C",
    "L",
    "V",
    "I",
    "D",
    "leD",
    "sD",
    "zD",
    "cV",
    "cI",
    "nos",
}


def to_circuitikz(
    schematic: Schematic,
    symbolic: bool = False,
    standalone: bool = False,
    units_per_cm: float = 40.0,
) -> Dict[str, Any]:
    """Generate exact-coordinate CircuiTikZ LaTeX directly from Qucs-SE schematic geometry."""
    warnings: List[str] = list(schematic.warnings)

    pt_str = _build_projection(schematic, units_per_cm)
    if pt_str is None:
        body = "\\begin{circuitikz}[american]\n    % Empty schematic\n\\end{circuitikz}\n"
        return {
            "latex": wrap_standalone(body) if standalone else body,
            "snippet_latex": body,
            "standalone_latex": wrap_standalone(body),
            "warnings": warnings,
        }

    lines: List[str] = [
        f"% Generated by Qucs-SE from: {schematic.title}",
        "\\begin{circuitikz}[american, voltage shift=0.5]",
    ]

    # 1. Wires
    if schematic.wires:
        lines.append("    % Wires")
        for w in schematic.wires:
            if abs(w.x1 - w.x2) < 1e-6 and abs(w.y1 - w.y2) < 1e-6:
                continue
            lines.append(f"    \\draw {pt_str(w.x1, w.y1)} -- {pt_str(w.x2, w.y2)};")

    # 2. Components
    lines.append("    % Components")
    for c in schematic.components:
        if _emit_ground_or_rail(c, pt_str, lines):
            continue

        elem = c.circuitikz_element
        pins = c.pin_order
        prefix = c.lcapy_prefix.upper()

        # 2-pin bipoles (and 4-pin controlled sources / switches with bipole body + sensing pins)
        if elem in _BIPOLE_ELEMENTS and len(pins) >= 2:
            if elem == "nos" and "1" in c.pin_coords and "2" in c.pin_coords:
                start_p, end_p = c.pin_coords["1"], c.pin_coords["2"]
            elif elem in ("cV", "cI") and "n+" in c.pin_coords and "n-" in c.pin_coords:
                start_p, end_p = _source_bipole_endpoints(
                    elem, c, (c.pin_coords["n+"], c.pin_coords["n-"])
                )
            else:
                p1 = c.pin_coords.get(pins[0])
                p2 = c.pin_coords.get(pins[1])
                if not (p1 and p2):
                    continue
                start_p, end_p = _source_bipole_endpoints(elem, c, (p1, p2))

            label_parts: List[str] = []
            if c.show_designator and c.designator:
                label_parts.append(f"${format_designator_latex(c.designator)}$")
            if not symbolic and c.show_value and c.value:
                val_tex = format_value_latex(c.value, prefix)
                if val_tex:
                    label_parts.append(val_tex)

            opt_parts = [elem]
            if len(label_parts) == 2:
                opt_parts.append(f"l={{{label_parts[0]}}}")
                opt_parts.append(f"a={{{label_parts[1]}}}")
            elif len(label_parts) == 1:
                opt_parts.append(f"l={{{label_parts[0]}}}")

            opts = ", ".join(opt_parts)
            lines.append(
                f"    \\draw {pt_str(start_p[0], start_p[1])} to[{opts}] {pt_str(end_p[0], end_p[1])};"
            )
            # Emit open sensing terminals for 4-pin controlled sources (vcvs/vccs) & vswitch
            if "nc+" in c.pin_coords and "nc-" in c.pin_coords:
                nc_p = c.pin_coords["nc+"]
                nc_m = c.pin_coords["nc-"]
                lines.append(
                    f"    \\node[ocirc, label=left:{{$+$}}] at {pt_str(nc_p[0], nc_p[1])} {{}};"
                )
                lines.append(
                    f"    \\node[ocirc, label=left:{{$-$}}] at {pt_str(nc_m[0], nc_m[1])} {{}};"
                )
            continue

        # Multi-pin node symbols (transistors, op-amps, logic gates, transformers)
        if elem:
            safe_id = re.sub(r"[^A-Za-z0-9]", "", c.designator or c.id) or "U1"
            node_opts = [elem]
            if elem == "op amp" and "+" in c.pin_coords and "-" in c.pin_coords:
                if c.pin_coords["+"][1] < c.pin_coords["-"][1]:
                    node_opts.append("noinv input up")
            if c.mirror_x:
                node_opts.append("xscale=-1")
            if c.rotation % 360 != 0:
                node_opts.append(f"rotate={-c.rotation}")
            lbl_text = f"${format_designator_latex(c.designator)}$" if c.show_designator else ""
            lines.append(
                f"    \\node[{', '.join(node_opts)}] ({safe_id}) at {pt_str(c.x, c.y)} {{{lbl_text}}};"
            )
            anchor_map = {
                "B": "B",
                "C": "C",
                "E": "E",
                "G": "G",
                "D": "D",
                "S": "S",
                "+": "+",
                "-": "-",
                "v+": "up",
                "v-": "down",
                "out": "out",
                "Y": "out",
                "A": "in" if "not port" in elem else "in 1",
                "B_in": "in 2",
                "P1": "A1",
                "P2": "A2",
                "S1": "B1",
                "S2": "B2",
            }
            for pname in pins:
                pc = c.pin_coords.get(pname)
                if not pc:
                    continue
                if elem.endswith("port") and pname == "B":
                    anchor = "in 2"
                else:
                    anchor = anchor_map.get(pname)
                if anchor:
                    lines.append(f"    \\draw ({safe_id}.{anchor}) -- {pt_str(pc[0], pc[1])};")
            continue

        warnings.append(
            f"Component '{c.designator}' ({c.symbol_id}) has no CircuiTikZ mapping; omitted."
        )

    # 3. Junction dots
    junction_pts = _compute_junction_points(schematic)
    if junction_pts:
        lines.append("    % Junction dots")
        for jx, jy in junction_pts:
            lines.append(f"    \\node[circ] at {pt_str(float(jx), float(jy))} {{}};")

    # 4. Net labels
    _emit_labels(schematic, pt_str, lines)

    lines.append("\\end{circuitikz}")
    body = "\n".join(lines) + "\n"
    standalone_tex = wrap_standalone(body)
    return {
        "latex": standalone_tex if standalone else body,
        "snippet_latex": body,
        "standalone_latex": standalone_tex,
        "warnings": warnings,
    }


def _lcapy_arg_to_latex(elem: Any) -> str:
    """Convert an Lcapy transformed element value (Z, Y, V, I, R, C, L) to clean LaTeX."""
    etype = getattr(elem, "type", "")
    try:
        import sympy as sp  # type: ignore

        if etype == "Z" and hasattr(elem, "cpt") and hasattr(elem.cpt, "Z"):
            val = elem.cpt.Z
            if val is not None and hasattr(val, "latex"):
                return str(val.latex())
        elif etype == "Y" and hasattr(elem, "cpt") and hasattr(elem.cpt, "Y"):
            val = elem.cpt.Y
            if val is not None and hasattr(val, "latex"):
                return str(val.latex())
        elif etype == "V" and hasattr(elem, "cpt") and hasattr(elem.cpt, "Voc"):
            val = elem.cpt.Voc
            if val is not None and hasattr(val, "latex"):
                return str(val.latex())
        elif etype == "I" and hasattr(elem, "cpt") and hasattr(elem.cpt, "Isc"):
            val = elem.cpt.Isc
            if val is not None and hasattr(val, "latex"):
                return str(val.latex())

        if hasattr(elem, "args") and elem.args:
            raw = str(elem.args[0]).strip().strip("{}")
            if raw:
                expr = sp.sympify(raw)
                return str(sp.latex(expr, imaginary_unit=r"\mathrm{j}"))
    except Exception:
        pass
    if hasattr(elem, "args") and elem.args:
        return escape_latex_text(str(elem.args[0]).strip().strip("{}"))
    return ""


def render_derived_lcapy_circuit_to_tikz(
    schematic: Schematic,
    lcapy_cct: Any,
    title: str = "Lcapy Model",
) -> Optional[str]:
    """Render an Lcapy Circuit derived from `schematic` (s_model(), ac_model(), kill())
    onto the exact 2D coordinates of Qucs-SE, using generic impedance boxes for Z elements."""
    elems = getattr(lcapy_cct, "elements", None)
    if not isinstance(elems, dict):
        return None

    linear_comps = [c for c in schematic.components if not c.is_ground and not c.is_power_rail]
    if not linear_comps:
        return None

    matched: Dict[str, Any] = {}
    for c in linear_comps:
        des = re.sub(r"[^A-Za-z0-9_]", "_", c.designator.strip())
        for cand in (des, f"Z{des}", f"Y{des}"):
            if cand in elems:
                matched[c.id] = elems[cand]
                break

    non_wire_elems = [e for e in elems.values() if getattr(e, "type", "") != "W"]
    if not matched or (non_wire_elems and len(matched) < max(1, len(non_wire_elems) // 2)):
        return None

    pt_str = _build_projection(schematic, units_per_cm=40.0)
    if pt_str is None:
        return None

    lines: List[str] = [
        f"% {title} (Qucs-SE geometry + Lcapy model)",
        "\\begin{circuitikz}[american, voltage shift=0.5]",
    ]

    for w in schematic.wires:
        if abs(w.x1 - w.x2) < 1e-6 and abs(w.y1 - w.y2) < 1e-6:
            continue
        lines.append(f"    \\draw {pt_str(w.x1, w.y1)} -- {pt_str(w.x2, w.y2)};")

    for c in schematic.components:
        if _emit_ground_or_rail(c, pt_str, lines):
            continue

        pins = c.pin_order
        if len(pins) < 2:
            continue
        p1 = c.pin_coords.get(pins[0])
        p2 = c.pin_coords.get(pins[1])
        if not (p1 and p2):
            continue

        elem = matched.get(c.id)
        if elem is None:
            if c.lcapy_prefix.upper() == "V":
                lines.append(f"    \\draw {pt_str(p1[0], p1[1])} -- {pt_str(p2[0], p2[1])};")
            else:
                lines.append(f"    \\node[ocirc] at {pt_str(p1[0], p1[1])} {{}};")
                lines.append(f"    \\node[ocirc] at {pt_str(p2[0], p2[1])} {{}};")
            continue

        etype = getattr(elem, "type", "")
        ename = getattr(elem, "name", c.designator)
        val_tex = _lcapy_arg_to_latex(elem)
        lbl_tex = format_designator_latex(ename)

        if etype == "Z":
            opts = f"generic, l={{${lbl_tex}$}}"
            if val_tex:
                opts += f", a={{${val_tex}$}}"
            lines.append(f"    \\draw {pt_str(p1[0], p1[1])} to[{opts}] {pt_str(p2[0], p2[1])};")
        elif etype in ("V", "I"):
            start_p, end_p = _source_bipole_endpoints(etype, c, (p1, p2))
            opts = f"{etype}, l={{${lbl_tex}$}}"
            if val_tex:
                opts += f", a={{${val_tex}$}}"
            lines.append(
                f"    \\draw {pt_str(start_p[0], start_p[1])} to[{opts}] {pt_str(end_p[0], end_p[1])};"
            )
        else:
            ck_elem = c.circuitikz_element or etype or "generic"
            opts = f"{ck_elem}, l={{${lbl_tex}$}}"
            if val_tex:
                opts += f", a={{${val_tex}$}}"
            lines.append(f"    \\draw {pt_str(p1[0], p1[1])} to[{opts}] {pt_str(p2[0], p2[1])};")

    for jx, jy in _compute_junction_points(schematic):
        lines.append(f"    \\node[circ] at {pt_str(float(jx), float(jy))} {{}};")

    _emit_labels(schematic, pt_str, lines)
    lines.append("\\end{circuitikz}")
    return "\n".join(lines) + "\n"
