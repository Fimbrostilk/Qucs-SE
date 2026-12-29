"""Lcapy netlist translation, symbolic circuit analysis, script runner, and diagram rendering."""

from __future__ import annotations

import contextlib
import io
import math
import re
import tempfile
import traceback
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

from .circuitikz_export import (
    escape_latex_text,
    render_derived_lcapy_circuit_to_tikz,
)
from .schematic import (
    ResolvedComponent,
    Schematic,
    expand_si_in_expr,
    format_lcapy_value_expr,
    parse_si_value,
    strip_spice_braces,
)
from .tex_renderer import render_tex_to_svg

_SIN_RE = re.compile(
    r"sin\s*\(\s*([^\s,]+)\s+([^\s,]+)\s+([^\s,)]+)(?:\s+([^\s,)]+))?",
    re.IGNORECASE,
)
_AC_RE = re.compile(r"\bac\s+([^\s)]+)(?:\s+([^\s)]+))?", re.IGNORECASE)
_DC_RE = re.compile(r"\bdc\s+([^\s)]+)", re.IGNORECASE)


def _format_number(val: float) -> str:
    if val == 0.0:
        return "0"
    if abs(val) >= 1e-3 and abs(val) < 1e6 and abs(val - round(val)) < 1e-12:
        return str(int(round(val)))
    return f"{val:.12g}"


def _direction_hint(p1: Tuple[float, float], p2: Tuple[float, float]) -> str:
    dx = p2[0] - p1[0]
    dy = p2[1] - p1[1]
    if abs(dx) >= abs(dy):
        return "right" if dx >= 0 else "left"
    return "down" if dy >= 0 else "up"


def _source_lcapy_spec(
    raw_value: str, symbolic: bool, laplace_symbolic: bool = False, designator: str = ""
) -> str:
    """Translate a SPICE V/I value expression into an Lcapy source value specification."""
    if symbolic:
        if laplace_symbolic and designator:
            low_name = re.sub(r"[^A-Za-z0-9_]", "_", designator.strip()).lower()
            return f"{{{low_name}(t)}}"
        return ""

    txt = raw_value.strip()
    if not txt:
        return "dc 1"

    m_sin = _SIN_RE.search(txt)
    if m_sin:
        va = parse_si_value(m_sin.group(2))
        freq = parse_si_value(m_sin.group(3))
        if va is not None and freq is not None:
            return f"ac {_format_number(va)} 0 {_format_number(freq)}"

    m_ac = _AC_RE.search(txt)
    if m_ac:
        mag = parse_si_value(m_ac.group(1))
        if mag is not None:
            return f"ac {_format_number(mag)}"

    m_dc = _DC_RE.search(txt)
    if m_dc:
        dc = parse_si_value(m_dc.group(1))
        if dc is not None:
            return f"dc {_format_number(dc)}"

    scalar = parse_si_value(txt)
    if scalar is not None and not re.search(r"[/()]", strip_spice_braces(txt)):
        return f"dc {_format_number(scalar)}"

    expr_spec = format_lcapy_value_expr(txt)
    if expr_spec is not None:
        return expr_spec
    return ""


def _sanitize_lcapy_node(net: str) -> str:
    cleaned = re.sub(r"[^A-Za-z0-9_]", "_", net.strip())
    return cleaned or "NC"


def _lcapy_component_line(
    comp: ResolvedComponent,
    symbolic: bool,
    include_hints: bool,
    warnings: List[str],
    laplace_symbolic: bool = False,
) -> Optional[str]:
    if comp.is_ground or comp.is_power_rail:
        return None
    if not comp.symbol:
        warnings.append(f"Skipped '{comp.designator}': symbol '{comp.symbol_id}' not found.")
        return None

    prefix = comp.lcapy_prefix.upper()
    des = re.sub(r"[^A-Za-z0-9_]", "_", comp.designator.strip()) or "X1"
    pins = comp.pin_order

    def net(pin_name: str) -> str:
        return _sanitize_lcapy_node(comp.pin_nets.get(pin_name, "NC"))

    hint = ""
    if include_hints and len(pins) >= 2:
        c1 = comp.pin_coords.get(pins[0])
        c2 = comp.pin_coords.get(pins[1])
        if c1 and c2:
            hint = f"; {_direction_hint(c1, c2)}"

    # Passive bipoles: R, C, L
    if prefix in ("R", "C", "L") and len(pins) >= 2:
        n1, n2 = net(pins[0]), net(pins[1])
        if not des.upper().startswith(prefix):
            des = f"{prefix}_{des}"
        if symbolic:
            return f"{des} {n1} {n2}{hint}"
        expr_val = format_lcapy_value_expr(comp.value)
        if expr_val is not None:
            return f"{des} {n1} {n2} {expr_val}{hint}"
        warnings.append(
            f"Could not parse numeric value '{comp.value}' for {comp.designator}; using symbolic."
        )
        return f"{des} {n1} {n2}{hint}"

    # Independent sources: V, I
    if prefix in ("V", "I") and len(pins) >= 2:
        n_pos = net("+" if "+" in comp.pin_nets else pins[0])
        n_neg = net("-" if "-" in comp.pin_nets else pins[1])
        if not des.upper().startswith(prefix):
            des = f"{prefix}_{des}"
        spec = _source_lcapy_spec(
            comp.value,
            symbolic=symbolic,
            laplace_symbolic=laplace_symbolic,
            designator=des,
        )
        val_part = f" {spec}" if spec else ""
        return f"{des} {n_pos} {n_neg}{val_part}{hint}"

    # Ideal op-amp (3-pin or 5-pin)
    if comp.symbol_id in ("circuitikz:opamp", "circuitikz:opamp_5pin"):
        n_out = net("out" if "out" in comp.pin_nets else pins[-1])
        n_p = net("+" if "+" in comp.pin_nets else pins[0])
        n_m = net("-" if "-" in comp.pin_nets else pins[1])
        op_des = des if des.upper().startswith("E") else f"E_{des}"
        return f"{op_des} {n_out} 0 opamp {n_p} {n_m}"

    # Controlled sources E (VCVS) and G (VCCS)
    if prefix in ("E", "G") and len(pins) >= 4:
        n_p = net("n+" if "n+" in comp.pin_nets else pins[0])
        n_m = net("n-" if "n-" in comp.pin_nets else pins[1])
        nc_p = net("nc+" if "nc+" in comp.pin_nets else pins[2])
        nc_m = net("nc-" if "nc-" in comp.pin_nets else pins[3])
        if not des.upper().startswith(prefix):
            des = f"{prefix}_{des}"
        if symbolic:
            return f"{des} {n_p} {n_m} {nc_p} {nc_m}"
        expr_val = format_lcapy_value_expr(comp.value)
        val_s = expr_val if expr_val is not None else comp.value
        return f"{des} {n_p} {n_m} {nc_p} {nc_m} {val_s}"

    # Transformer (ideal)
    if prefix == "TF" and len(pins) >= 4:
        p1, p2, s1, s2 = net("P1"), net("P2"), net("S1"), net("S2")
        tf_des = des if des.upper().startswith("TF") else f"TF_{des}"
        return f"{tf_des} {s1} {s2} {p1} {p2}"

    # Nonlinear / digital components — emit comment + warning
    if prefix in ("D", "Q", "M", "U", "SW", "F", "H"):
        warnings.append(
            f"Component '{comp.designator}' ({comp.symbol_id}) is nonlinear or unsupported for "
            f"direct linear Lcapy Laplace analysis; emitted as comment."
        )
        pin_str = " ".join(f"{p}={net(p)}" for p in pins)
        return f"# {des} ({comp.symbol_id}): {pin_str}"

    warnings.append(
        f"Component '{comp.designator}' ({comp.symbol_id}) has no Lcapy mapping; skipped."
    )
    return None


def to_lcapy_netlist(
    schematic: Schematic,
    symbolic: bool = True,
    include_hints: bool = True,
    exclude_port_sources: Optional[Tuple[str, str]] = None,
    laplace_symbolic: bool = False,
) -> Dict[str, Any]:
    """Generate an Lcapy netlist string and starter Python script from a Schematic."""
    warnings: List[str] = list(schematic.warnings)
    lines: List[str] = []

    port_pair: Optional[frozenset[str]] = None
    if exclude_port_sources is not None:
        port_pair = frozenset(
            (
                _sanitize_lcapy_node(exclude_port_sources[0]),
                _sanitize_lcapy_node(exclude_port_sources[1]),
            )
        )

    for comp in schematic.components:
        if port_pair is not None and comp.lcapy_prefix.upper() in ("V", "I"):
            pins = comp.pin_order
            if len(pins) >= 2:
                n1 = _sanitize_lcapy_node(comp.pin_nets.get(pins[0], "NC"))
                n2 = _sanitize_lcapy_node(comp.pin_nets.get(pins[1], "NC"))
                if frozenset((n1, n2)) == port_pair:
                    warnings.append(
                        f"Ignored independent source {comp.designator} across port "
                        f"({exclude_port_sources[0]}, {exclude_port_sources[1]}) to compute port impedance."
                    )
                    continue
        line = _lcapy_component_line(
            comp,
            symbolic=symbolic,
            include_hints=include_hints,
            warnings=warnings,
            laplace_symbolic=laplace_symbolic,
        )
        if line:
            lines.append(line)

    netlist = "\n".join(lines) + ("\n" if lines else "")

    sample_node = next((n for n in schematic.nets if n != "0"), "N001")
    script = (
        "from lcapy import Circuit, s, j, omega\n\n"
        f"# Generated by Qucs-SE from: {schematic.title}\n"
        'cct = Circuit("""\n'
        f"{netlist}"
        '""")\n\n'
        "# Example symbolic queries:\n"
        f"print('Node {sample_node} voltage V(s):', cct['{sample_node}'].V(s))\n"
        f"# print('Impedance Z(s):', cct.impedance('{sample_node}', 0)(s))\n"
        "# print('Transfer H(s):', cct.transfer('in', 0, 'out', 0)(s))\n"
    )

    return {
        "netlist": netlist,
        "python_script": script,
        "nets": schematic.nets,
        "warnings": warnings,
    }


def _parse_omega_rad_s(omega_str: str, unit: str = "rad/s") -> Optional[float]:
    """Parse an omega (rad/s) or frequency (Hz) string using safe AST-backed parse_si_value."""
    val = parse_si_value(omega_str or "")
    if val is None or not math.isfinite(val):
        return None
    if unit.strip().lower() == "hz":
        return val * 2.0 * math.pi
    return val


def _format_complex_eval(cval: complex, unit_kind: str = "") -> Tuple[str, str]:
    """Return (plain_text, latex) for a complex numeric evaluation (rect + polar)."""
    re_v = 0.0 if abs(cval.real) < 1e-15 else cval.real
    im_v = 0.0 if abs(cval.imag) < 1e-15 else cval.imag
    mag = abs(cval)
    deg = math.degrees(math.atan2(im_v, re_v))

    unit_txt_map = {"Z": " Ω", "Y": " S", "V": " V", "I": " A", "H": ""}
    unit_tex_map = {
        "Z": r"\,\Omega",
        "Y": r"\,\mathrm{S}",
        "V": r"\,\mathrm{V}",
        "I": r"\,\mathrm{A}",
        "H": "",
    }
    u_txt = unit_txt_map.get(unit_kind, "")
    u_tex = unit_tex_map.get(unit_kind, "")

    sign = "+" if im_v >= 0 else "-"
    rect_txt = f"{re_v:.6g} {sign} j{abs(im_v):.6g}{u_txt}"
    polar_txt = f"{mag:.6g} ∠ {deg:.3f}°{u_txt}"
    extra_txt = ""
    extra_tex = ""
    if unit_kind == "H" and mag > 0.0:
        db = 20.0 * math.log10(mag)
        extra_txt = f" ({db:.3f} dB)"
        extra_tex = rf",\ {db:.3f}\,\mathrm{{dB}}"

    plain = f"{rect_txt}   |   {polar_txt}{extra_txt}"
    latex = (
        rf"{re_v:.6g} {sign} \mathrm{{j}}\,{abs(im_v):.6g}{u_tex}"
        rf" \quad \left({mag:.6g} \angle {deg:.3f}^\circ{u_tex}{extra_tex}\right)"
    )
    return plain, latex


def _evaluate_expr_at_omega(
    expr: Any,
    schematic: Schematic,
    omega_rad_s: float,
    label_prefix: str,
    unit_kind: str,
    omega_display: str,
) -> Optional[Dict[str, str]]:
    """Substitute omega (and exact component expressions/SI values) into an Lcapy expression."""
    try:
        import sympy as sp  # type: ignore

        sym_expr = expr.sympy if hasattr(expr, "sympy") else sp.sympify(expr)
        comp_vals: Dict[str, Any] = {}
        for comp in schematic.components:
            if comp.is_ground or comp.is_power_rail:
                continue
            raw_v = strip_spice_braces(comp.value)
            if not raw_v or re.search(r"\b(dc|ac|pulse|pwl|sffm)\b", raw_v, re.IGNORECASE):
                continue
            des = re.sub(r"[^A-Za-z0-9_]", "_", comp.designator.strip())
            parsed_sym = None
            try:
                expanded = expand_si_in_expr(raw_v).replace("^", "**")
                parsed_sym = sp.sympify(expanded, rational=True)
            except Exception:
                v_num = parse_si_value(raw_v)
                if v_num is not None:
                    parsed_sym = sp.Float(v_num)
            if parsed_sym is not None:
                comp_vals[des] = parsed_sym
                comp_vals[des.replace("_", "")] = parsed_sym

        if abs(omega_rad_s - round(omega_rad_s)) < 1e-12:
            omega_sym = sp.Integer(int(round(omega_rad_s)))
        else:
            omega_sym = sp.Float(omega_rad_s)

        subs: Dict[Any, Any] = {}
        for sym in list(sym_expr.free_symbols):
            name = sym.name
            if name == "omega":
                subs[sym] = omega_sym
            elif name == "f":
                subs[sym] = omega_sym / (2 * sp.pi)
            elif name == "s":
                subs[sym] = sp.I * omega_sym
            elif name in comp_vals:
                subs[sym] = comp_vals[name]

        evaluated = sp.simplify(sym_expr.subs(subs))
        num = sp.N(evaluated, 12)
        if not num.free_symbols:
            cval = complex(num)
            plain, latex = _format_complex_eval(cval, unit_kind=unit_kind)
            if not evaluated.atoms(sp.Float):
                exact_str = str(evaluated).replace("*I", "*j").replace("I", "j")
                exact_tex = str(sp.latex(evaluated, imaginary_unit=r"\mathrm{j}"))
                if len(exact_str) <= 36 and exact_str != plain:
                    plain = f"{exact_str}  =  {plain}"
                    latex = rf"{exact_tex} = {latex}"
            return {
                "name": f"{label_prefix} @ {omega_display}",
                "text": plain,
                "latex": latex,
            }
        return {
            "name": f"{label_prefix} @ {omega_display}",
            "text": str(evaluated),
            "latex": str(sp.latex(evaluated, imaginary_unit=r"\mathrm{j}")),
        }
    except Exception:
        return None


def _build_aligned_latex(recs: List[Dict[str, str]], nodal_mode: bool = False) -> str:
    rows: List[str] = []
    for rec in recs:
        lhs = (
            escape_latex_text(rec["name"])
            .replace("jω", r"$j\omega$")
            .replace("ω", r"$\omega$")
        )
        if nodal_mode or rec["name"].startswith("Node "):
            rows.append(rf"\text{{{lhs}:}} \quad & {rec['latex']}")
        else:
            rows.append(rf"\text{{{lhs}}} &= {rec['latex']}")
    return "\\begin{aligned}\n" + " \\\\\n".join(rows) + "\n\\end{aligned}" if rows else ""


def _value_to_record(label: str, val: Any, sp_mod: Any = None) -> Dict[str, str]:
    if isinstance(val, dict):
        txt = ", ".join(f"{k} (mult {v})" for k, v in val.items()) if val else "none"
        ltx = (
            r",\ ".join(
                k.latex()
                if hasattr(k, "latex")
                else (
                    str(sp_mod.latex(k, imaginary_unit=r"\mathrm{j}"))
                    if sp_mod is not None
                    else escape_latex_text(str(k))
                )
                for k in val.keys()
            )
            if val
            else r"\text{none}"
        )
        return {"name": str(label), "text": txt, "latex": ltx}
    if hasattr(val, "latex"):
        try:
            ltx = str(val.latex())
        except Exception:
            ltx = escape_latex_text(str(val))
        return {"name": str(label), "text": str(val), "latex": ltx}
    if isinstance(val, str):
        return {"name": str(label), "text": val, "latex": rf"\text{{{escape_latex_text(val)}}}"}
    if sp_mod is not None:
        try:
            ltx = str(sp_mod.latex(val, imaginary_unit=r"\mathrm{j}"))
            return {"name": str(label), "text": str(val), "latex": ltx}
        except Exception:
            pass
    return {"name": str(label), "text": str(val), "latex": rf"\text{{{escape_latex_text(str(val))}}}"}


def run_symbolic_analysis(
    schematic: Schematic,
    analysis_type: str = "impedance",
    node_pos: str = "",
    node_neg: str = "0",
    in_pos: str = "",
    in_neg: str = "0",
    symbolic: bool = True,
    domain: str = "s",
    remove_port_sources: bool = True,
    omega_value: str = "",
    omega_unit: str = "rad/s",
) -> Dict[str, Any]:
    """Run Lcapy symbolic analysis on a Qucs-SE schematic."""
    try:
        import sympy as sp  # type: ignore
        from lcapy import Circuit, j, omega, s  # type: ignore
    except ImportError as exc:
        return {
            "ok": False,
            "error": (
                f"Python package 'lcapy' is not installed in the active interpreter ({exc}). "
                "Select a Python environment with lcapy in Edit → Preferences → Simulators."
            ),
            "expressions": [],
            "warnings": [],
            "lcapy_netlist": "",
        }

    non_gnd = [n for n in schematic.nets if n != "0"]
    if not node_pos:
        node_pos = non_gnd[0] if non_gnd else "0"
    if not node_neg:
        node_neg = "0"
    if not in_pos:
        in_pos = non_gnd[0] if non_gnd else "0"
    if not in_neg:
        in_neg = "0"

    exclude_pair: Optional[Tuple[str, str]] = None
    if analysis_type == "impedance" and remove_port_sources:
        exclude_pair = (node_pos, node_neg)

    net_info = to_lcapy_netlist(
        schematic,
        symbolic=symbolic,
        include_hints=False,
        exclude_port_sources=exclude_pair,
    )
    netlist_str = net_info["netlist"]
    warnings: List[str] = list(net_info["warnings"])

    active_lines = [
        ln for ln in netlist_str.splitlines() if ln.strip() and not ln.strip().startswith("#")
    ]
    if not active_lines:
        return {
            "ok": False,
            "error": "No linear components available for Lcapy symbolic analysis.",
            "expressions": [],
            "warnings": warnings,
            "lcapy_netlist": netlist_str,
        }

    try:
        cct = Circuit(netlist_str)
    except Exception as exc:
        return {
            "ok": False,
            "error": f"Failed to construct Lcapy Circuit: {exc}",
            "expressions": [],
            "warnings": warnings,
            "lcapy_netlist": netlist_str,
        }

    n_p = _sanitize_lcapy_node(node_pos)
    n_n = _sanitize_lcapy_node(node_neg)
    i_p = _sanitize_lcapy_node(in_pos)
    i_n = _sanitize_lcapy_node(in_neg)

    omega_rad_s: Optional[float] = None
    omega_display = ""
    if omega_value.strip():
        omega_rad_s = _parse_omega_rad_s(omega_value, omega_unit)
        if omega_rad_s is None:
            warnings.append(
                f"Could not parse ω / f value '{omega_value}' ({omega_unit}); skipped numeric evaluation."
            )
        else:
            if omega_unit.strip().lower() == "hz":
                omega_display = f"f = {omega_value.strip()} Hz (ω = {omega_rad_s:.6g} rad/s)"
            else:
                omega_display = f"ω = {omega_value.strip()} rad/s"

    expressions: List[Dict[str, str]] = []
    try:
        if analysis_type == "impedance":
            z_expr = cct.impedance(n_p, n_n)
            z_s = z_expr(s).simplify()
            expressions.append(_value_to_record(f"Z({n_p}, {n_n})(s)", z_s, sp))
            z_jw = None
            if domain in ("jw", "both", "s"):
                try:
                    z_jw = z_s(j * omega).simplify()
                    expressions.append(_value_to_record(f"Z({n_p}, {n_n})(jω)", z_jw, sp))
                except Exception:
                    pass
            if omega_rad_s is not None:
                rec = _evaluate_expr_at_omega(
                    z_jw if z_jw is not None else z_s,
                    schematic,
                    omega_rad_s,
                    f"Z({n_p}, {n_n})",
                    "Z",
                    omega_display,
                )
                if rec:
                    expressions.append(rec)
        elif analysis_type == "transfer":
            h_s = cct.transfer(i_p, i_n, n_p, n_n)(s).simplify()
            expressions.append(
                _value_to_record(f"H(s) = V({n_p},{n_n}) / V({i_p},{i_n})", h_s, sp)
            )
            h_jw = None
            try:
                h_jw = h_s(j * omega).simplify()
                expressions.append(_value_to_record("H(jω)", h_jw, sp))
            except Exception:
                pass
            if omega_rad_s is not None:
                rec = _evaluate_expr_at_omega(
                    h_jw if h_jw is not None else h_s,
                    schematic,
                    omega_rad_s,
                    "H",
                    "H",
                    omega_display,
                )
                if rec:
                    expressions.append(rec)
            for attr, lbl in (("poles", "Poles"), ("zeros", "Zeros")):
                try:
                    vals = getattr(h_s, attr)()
                    if vals:
                        expressions.append(_value_to_record(lbl, vals, sp))
                except Exception:
                    pass
        elif analysis_type == "node_voltage":
            if n_n == "0":
                v_s = cct[n_p].V(s).simplify()
                label = f"V({n_p})(s)"
            else:
                v_s = (cct[n_p].V(s) - cct[n_n].V(s)).simplify()
                label = f"V({n_p}, {n_n})(s)"
            expressions.append(_value_to_record(label, v_s, sp))
            v_jw = None
            try:
                v_jw = v_s(j * omega).simplify()
                expressions.append(_value_to_record(label.replace("(s)", "(jω)"), v_jw, sp))
            except Exception:
                pass
            if omega_rad_s is not None:
                rec = _evaluate_expr_at_omega(
                    v_jw if v_jw is not None else v_s,
                    schematic,
                    omega_rad_s,
                    label.replace("(s)", ""),
                    "V",
                    omega_display,
                )
                if rec:
                    expressions.append(rec)
        elif analysis_type == "thevenin":
            th = cct.thevenin(n_p, n_n)
            v_th = th.Voc(s).simplify()
            z_th = th.Z(s).simplify()
            expressions.append(_value_to_record(f"V_th({n_p}, {n_n})(s)", v_th, sp))
            expressions.append(_value_to_record(f"Z_th({n_p}, {n_n})(s)", z_th, sp))
            if omega_rad_s is not None:
                for expr_item, lbl_p, uk in (
                    (v_th, f"V_th({n_p}, {n_n})", "V"),
                    (z_th, f"Z_th({n_p}, {n_n})", "Z"),
                ):
                    rec = _evaluate_expr_at_omega(
                        expr_item, schematic, omega_rad_s, lbl_p, uk, omega_display
                    )
                    if rec:
                        expressions.append(rec)
        elif analysis_type == "norton":
            no = cct.norton(n_p, n_n)
            i_n_expr = no.Isc(s).simplify()
            y_n_expr = no.Y(s).simplify()
            expressions.append(_value_to_record(f"I_N({n_p}, {n_n})(s)", i_n_expr, sp))
            expressions.append(_value_to_record(f"Y_N({n_p}, {n_n})(s)", y_n_expr, sp))
            if omega_rad_s is not None:
                for expr_item, lbl_p, uk in (
                    (i_n_expr, f"I_N({n_p}, {n_n})", "I"),
                    (y_n_expr, f"Y_N({n_p}, {n_n})", "Y"),
                ):
                    rec = _evaluate_expr_at_omega(
                        expr_item, schematic, omega_rad_s, lbl_p, uk, omega_display
                    )
                    if rec:
                        expressions.append(rec)
        elif analysis_type == "nodal_equations":
            na = cct.nodal_analysis()
            eqs = na.nodal_equations()
            for node_key, eq in eqs.items():
                expressions.append(_value_to_record(f"Node {node_key}", eq, sp))
        else:
            return {
                "ok": False,
                "error": f"Unknown analysis type '{analysis_type}'.",
                "expressions": [],
                "warnings": warnings,
                "lcapy_netlist": netlist_str,
            }
    except Exception as exc:
        return {
            "ok": False,
            "error": f"Lcapy analysis failed: {exc}",
            "expressions": expressions,
            "warnings": warnings,
            "lcapy_netlist": netlist_str,
        }

    summary_lines = [f"{rec['name']} = {rec['text']}" for rec in expressions]
    combined_latex = _build_aligned_latex(
        expressions, nodal_mode=(analysis_type == "nodal_equations")
    )

    return {
        "ok": True,
        "summary_text": "\n".join(summary_lines),
        "latex": combined_latex,
        "expressions": expressions,
        "lcapy_netlist": netlist_str,
        "warnings": warnings,
        "error": "",
    }


def build_lcapy_script(schematic: Schematic) -> Dict[str, Any]:
    """Generate the complete Lcapy Python script from the schematic and its Lcapy code boxes."""
    num_info = to_lcapy_netlist(schematic, symbolic=False, include_hints=False)
    sym_info = to_lcapy_netlist(
        schematic, symbolic=True, include_hints=False, laplace_symbolic=True
    )

    warnings: List[str] = []
    for w in num_info["warnings"] + sym_info["warnings"]:
        if w not in warnings:
            warnings.append(w)

    lines: List[str] = [
        f"# {schematic.title} (generated by Qucs-SE for Lcapy)",
    ]
    for w in warnings:
        lines.append(f"# WARNING: {w}")
    lines.extend(
        [
            "from lcapy import Circuit, s, j, omega, t, f",
            "",
            'NETLIST = """',
            num_info["netlist"].rstrip("\n"),
            '"""',
            "",
            'NETLIST_SYM = """',
            sym_info["netlist"].rstrip("\n"),
            '"""',
            "",
            "cct = Circuit(NETLIST)",
            "cct_sym = Circuit(NETLIST_SYM)",
            "",
        ]
    )

    lcapy_blocks = [
        cb
        for cb in schematic.code_blocks
        if cb.get("enabled", True) and str(cb.get("kind", "")).strip() == "lcapy_code"
    ]
    lcapy_blocks.sort(key=lambda cb: int(cb.get("order", 0)))

    if lcapy_blocks:
        for cb in lcapy_blocks:
            code = str(cb.get("code", "")).strip()
            if not code:
                continue
            title = str(cb.get("title", "")).strip()
            if title:
                lines.append(f"# [{title}]")
            lines.append(code)
            lines.append("")
    else:
        lines.extend(
            [
                "# Place a Lcapy box from Components (e.g. Impedance Z(s), Transfer H(s),",
                "# Node Voltage, Thevenin, Nodal Equations, or Custom Script) and press F5.",
                f"# Available nets: {', '.join(schematic.nets) if schematic.nets else '(none)'}",
                "",
            ]
        )

    return {
        "script": "\n".join(lines),
        "netlist": num_info["netlist"],
        "netlist_sym": sym_info["netlist"],
        "nets": schematic.nets,
        "warnings": warnings,
    }


def _adapt_lcapy_standalone_tex(raw_tex: str, fg_hex: Optional[str]) -> Tuple[str, str]:
    """Rewrite Lcapy's standalone .tex to use dvisvgm + theme color, and extract snippet."""
    snippet_m = re.search(
        r"(\\begin\{(?:tikzpicture|circuitikz)\}.*?\\end\{(?:tikzpicture|circuitikz)\})",
        raw_tex,
        flags=re.DOTALL,
    )
    snippet = snippet_m.group(1) + "\n" if snippet_m else raw_tex

    color_pkg = "\\usepackage{xcolor}\n" if fg_hex else ""
    color_cmd = f"\\color[HTML]{{{fg_hex.lstrip('#')}}}\n" if fg_hex else ""
    adapted = re.sub(
        r"\\documentclass\[[^\]]*\]\{standalone\}",
        r"\\documentclass[dvisvgm,border=4pt]{standalone}",
        raw_tex,
    )
    if "\\usepackage{xcolor}" not in adapted and color_pkg:
        adapted = adapted.replace("\\begin{document}", f"{color_pkg}\\begin{{document}}")
    if color_cmd:
        adapted = adapted.replace("\\begin{document}", f"\\begin{{document}}\n{color_cmd}")
    return snippet, adapted


def draw_lcapy_object(
    obj: Any,
    schematic: Optional[Schematic] = None,
    title: str = "",
    fg_hex: Optional[str] = None,
    orig_netlist_draw: Any = None,
    orig_network_draw: Any = None,
) -> Dict[str, Any]:
    """Render any Lcapy drawable (s_model(), ac_model(), kill(), thevenin(), norton(), OnePort)
    to CircuiTikZ LaTeX + theme-tinted SVG."""
    label = title.strip() or f"{type(obj).__name__} Diagram"

    # 1. Prefer exact Qucs-SE coordinates for Circuits derived from the active schematic
    if schematic is not None and hasattr(obj, "elements"):
        derived_tikz = render_derived_lcapy_circuit_to_tikz(schematic, obj, title=label)
        if derived_tikz is not None:
            svg_res = render_tex_to_svg(derived_tikz, is_math=False, fg_hex=fg_hex)
            return {
                "ok": svg_res["ok"],
                "title": label,
                "latex": derived_tikz,
                "svg": svg_res.get("svg", ""),
                "error": svg_res.get("error", ""),
            }

    # 2. Fallback to Lcapy's native CircuiTikZ generator for new networks (thevenin, norton, OnePort)
    try:
        from lcapy.netlistmixin import NetlistMixin  # type: ignore
        from lcapy.network import Network  # type: ignore

        with tempfile.TemporaryDirectory(prefix="qucsse_lcapy_draw_") as tmp:
            tex_path = str(Path(tmp) / "lcapy_diag.tex")
            if isinstance(obj, NetlistMixin) and orig_netlist_draw is not None:
                orig_netlist_draw(obj, tex_path, style="american")
            elif isinstance(obj, Network) and orig_network_draw is not None:
                orig_network_draw(obj, tex_path, style="american")
            elif hasattr(obj, "draw"):
                obj.draw(tex_path, style="american")
            else:
                return {
                    "ok": False,
                    "title": label,
                    "latex": "",
                    "svg": "",
                    "error": f"Object of type '{type(obj).__name__}' does not support draw().",
                }
            raw_tex = Path(tex_path).read_text(encoding="utf-8")
    except Exception as exc:
        return {
            "ok": False,
            "title": label,
            "latex": "",
            "svg": "",
            "error": f"Lcapy draw() failed: {exc}",
        }

    snippet, full_tex = _adapt_lcapy_standalone_tex(raw_tex, fg_hex=fg_hex)
    svg_res = render_tex_to_svg(full_tex, is_math=False, fg_hex=fg_hex)
    return {
        "ok": svg_res["ok"],
        "title": label,
        "latex": snippet,
        "svg": svg_res.get("svg", ""),
        "error": svg_res.get("error", ""),
    }


def run_lcapy_script(
    script_code: str,
    schematic: Optional[Schematic] = None,
    fg_hex: Optional[str] = None,
    render_svg: bool = True,
    display_targets: Optional[List[Dict[str, Any]]] = None,
) -> Dict[str, Any]:
    """Execute a transparent Lcapy script and return expressions, diagrams, SVG, stdout, and variables."""
    try:
        import lcapy  # type: ignore
        import sympy as sp  # type: ignore
        from lcapy import Circuit, f, j, omega, s, t  # type: ignore
        from lcapy.netlistmixin import NetlistMixin  # type: ignore
        from lcapy.network import Network  # type: ignore
    except ImportError as exc:
        return {
            "ok": False,
            "error": (
                f"Python package 'lcapy' is not installed in the active interpreter ({exc}). "
                "Configure a Python environment with lcapy in Edit → Preferences → Simulators."
            ),
            "expressions": [],
            "diagrams": [],
            "variables": [],
            "stdout": "",
            "stderr": "",
            "summary_text": "",
            "latex": "",
            "svg": "",
        }

    expressions: List[Dict[str, str]] = []
    diagrams: List[Dict[str, Any]] = []
    orig_netlist_draw = NetlistMixin.draw
    orig_network_draw = Network.draw

    def _record(name: str, expr: Any) -> Any:
        expressions.append(_value_to_record(str(name), expr, sp))
        return expr

    def _draw_helper(title_or_obj: Any, maybe_obj: Any = None) -> Any:
        if maybe_obj is None:
            target_obj = title_or_obj
            diag_title = f"Diagram {len(diagrams) + 1}"
        else:
            diag_title = str(title_or_obj)
            target_obj = maybe_obj
        res = draw_lcapy_object(
            target_obj,
            schematic=schematic,
            title=diag_title,
            fg_hex=fg_hex,
            orig_netlist_draw=orig_netlist_draw,
            orig_network_draw=orig_network_draw,
        )
        diagrams.append(res)
        return target_obj

    def _patched_netlist_draw(self_obj: Any, filename: Any = None, **kwargs: Any) -> Any:
        if filename is None:
            return _draw_helper(f"Circuit Model {len(diagrams) + 1}", self_obj)
        return orig_netlist_draw(self_obj, filename, **kwargs)

    def _patched_network_draw(self_obj: Any, filename: Any = None, **kwargs: Any) -> Any:
        if filename is None:
            return _draw_helper(f"Network {len(diagrams) + 1}", self_obj)
        return orig_network_draw(self_obj, filename, **kwargs)

    def _cct_z(n1: Any, n2: Any = 0, symbolic: bool = False) -> Any:
        """Compute port impedance Z(n1, n2), automatically ignoring sources directly across the port."""
        if schematic is not None:
            info = to_lcapy_netlist(
                schematic,
                symbolic=bool(symbolic),
                include_hints=False,
                exclude_port_sources=(str(n1), str(n2)),
            )
            sub_cct = Circuit(info["netlist"])
            return sub_cct.impedance(str(n1), str(n2))
        target = ns.get("cct_sym" if symbolic else "cct")
        if target is None:
            raise ValueError("No active Circuit 'cct' found.")
        return target.impedance(str(n1), str(n2))

    def _eval_at(
        label: str,
        expr: Any,
        omega_val: Any = None,
        f_val: Any = None,
        unit: str = "",
        **kwargs: Any,
    ) -> Any:
        """Evaluate an expression at omega (rad/s) or f (Hz), recording exact + rect + polar."""
        if "omega" in kwargs and omega_val is None:
            omega_val = kwargs["omega"]
        if "f" in kwargs and f_val is None:
            f_val = kwargs["f"]

        if f_val is not None:
            w_rad = _parse_omega_rad_s(str(f_val), "Hz")
            w_disp = f"f = {f_val} Hz"
        elif omega_val is not None:
            w_rad = _parse_omega_rad_s(str(omega_val), "rad/s")
            w_disp = f"ω = {omega_val} rad/s"
        else:
            raise ValueError("eval_at() requires omega=... or f=...")

        if w_rad is None:
            raise ValueError(f"Could not parse frequency value ({omega_val or f_val}).")

        dummy_sch = schematic if schematic is not None else Schematic(title="Script")
        rec = _evaluate_expr_at_omega(expr, dummy_sch, w_rad, str(label), unit.upper(), w_disp)
        if rec:
            expressions.append(rec)
            return rec["text"]
        return None

    def _show_nodal(circuit: Any = None) -> Any:
        target = circuit if circuit is not None else ns.get("cct")
        if target is None:
            raise ValueError("No Circuit passed to show_nodal().")
        eqs = target.nodal_analysis().nodal_equations()
        for node_key, eq in eqs.items():
            _record(f"Node {node_key}", eq)
        return eqs

    builtin_helper_names = {
        "Circuit",
        "lcapy",
        "sp",
        "sympy",
        "s",
        "j",
        "omega",
        "t",
        "f",
        "pi",
        "show",
        "draw",
        "cct_z",
        "eval_at",
        "show_nodal",
    }

    ns: Dict[str, Any] = {
        "__name__": "__qucsse_lcapy__",
        "lcapy": lcapy,
        "Circuit": Circuit,
        "sp": sp,
        "sympy": sp,
        "s": s,
        "j": j,
        "omega": omega,
        "t": t,
        "f": f,
        "pi": sp.pi,
        "show": _record,
        "draw": _draw_helper,
        "cct_z": _cct_z,
        "eval_at": _eval_at,
        "show_nodal": _show_nodal,
    }

    stdout_buf = io.StringIO()
    stderr_buf = io.StringIO()
    ok = True
    error = ""
    NetlistMixin.draw = _patched_netlist_draw  # type: ignore[method-assign]
    Network.draw = _patched_network_draw  # type: ignore[method-assign]
    try:
        with contextlib.redirect_stdout(stdout_buf), contextlib.redirect_stderr(stderr_buf):
            try:
                exec(compile(script_code, "<qucsse-lcapy>", "exec"), ns)
            except Exception:
                ok = False
                error = traceback.format_exc()
    finally:
        NetlistMixin.draw = orig_netlist_draw  # type: ignore[method-assign]
        Network.draw = orig_network_draw  # type: ignore[method-assign]

    # Collect Python variables for the Output -> Python Variables tab
    user_vars: List[Dict[str, str]] = []
    circuit_vars: List[Dict[str, str]] = []
    env_vars: List[Dict[str, str]] = []

    for name, val in ns.items():
        if name.startswith("_"):
            continue
        tname = type(val).__name__
        if name in ("cct", "cct_sym"):
            try:
                nodes_list = ", ".join(str(n) for n in val.nodes)
                preview = f"Circuit(nodes=[{nodes_list}])"
            except Exception:
                preview = "Circuit(...)"
            circuit_vars.append({"name": name, "type": tname, "preview": preview, "group": "Circuit"})
            continue
        if name in ("NETLIST", "NETLIST_SYM"):
            nlines = len([ln for ln in str(val).splitlines() if ln.strip()])
            circuit_vars.append(
                {"name": name, "type": "str", "preview": f"{nlines} netlist line(s)", "group": "Circuit"}
            )
            continue
        if name in builtin_helper_names:
            if name in ("s", "j", "omega", "t", "f", "pi"):
                env_vars.append({"name": name, "type": tname, "preview": str(val), "group": "Built-in"})
            elif name in ("show", "draw", "cct_z", "eval_at", "show_nodal"):
                sigs = {
                    "show": "show(label, expr) -> record expression in Output",
                    "draw": "draw(obj) / draw(title, obj) / obj.draw() -> render circuit SVG in Diagrams",
                    "cct_z": "cct_z(node1, node2=0, symbolic=False) -> port impedance",
                    "eval_at": "eval_at(label, expr, omega=... | f=..., unit='Z'|'H'|'V')",
                    "show_nodal": "show_nodal(circuit=cct) -> display all nodal equations",
                }
                env_vars.append(
                    {"name": name, "type": "helper", "preview": sigs[name], "group": "Built-in"}
                )
            continue
        if tname == "module":
            continue
        try:
            preview = str(val).replace("\n", " ")
        except Exception:
            preview = f"<{tname}>"
        if len(preview) > 120:
            preview = preview[:117] + "..."
        user_vars.append({"name": name, "type": tname, "preview": preview, "group": "Computed"})

    user_vars.sort(key=lambda r: r["name"])
    variables = user_vars + circuit_vars + env_vars

    summary_lines = [f"{rec['name']} = {rec['text']}" for rec in expressions]
    combined_latex = _build_aligned_latex(expressions)

    svg_out = ""
    svg_error = ""
    if ok and render_svg and combined_latex:
        svg_res = render_tex_to_svg(combined_latex, is_math=True, fg_hex=fg_hex)
        svg_out = svg_res.get("svg", "")
        if not svg_res.get("ok"):
            svg_error = svg_res.get("error", "")

    # Resolve any live on-canvas display blocks in the same pass
    display_updates: List[Dict[str, Any]] = []
    if display_targets:
        stdout_text = stdout_buf.getvalue().strip()
        for tgt in display_targets:
            card_id = str(tgt.get("id", ""))
            mode = str(tgt.get("mode", "")).strip().lower()
            filt = str(tgt.get("target", "")).strip()
            upd: Dict[str, Any] = {
                "id": card_id,
                "ok": False,
                "is_diagram": False,
                "summary_text": "",
                "latex": "",
                "svg": "",
                "error": "",
            }

            if not ok:
                upd["error"] = "Lcapy script error — see Output panel."
                display_updates.append(upd)
                continue

            if mode == "show":
                if not filt:
                    if expressions:
                        upd["ok"] = True
                        upd["summary_text"] = "\n".join(summary_lines)
                        upd["latex"] = combined_latex
                        upd["svg"] = svg_out
                        upd["error"] = svg_error
                    elif stdout_text:
                        upd["ok"] = True
                        upd["summary_text"] = stdout_text
                    else:
                        upd["error"] = "No show() output recorded. Call show('label', expr)."
                else:
                    tokens = [tok.strip() for tok in re.split(r"[\r\n,]+", filt) if tok.strip()]
                    matched_recs: List[Dict[str, str]] = []
                    for tok in tokens:
                        if tok.isdigit():
                            idx = int(tok) - 1
                            if 0 <= idx < len(expressions) and expressions[idx] not in matched_recs:
                                matched_recs.append(expressions[idx])
                        else:
                            low = tok.lower()
                            exact = [r for r in expressions if r["name"].lower() == low]
                            cands = exact or [r for r in expressions if low in r["name"].lower()]
                            for r in cands:
                                if r not in matched_recs:
                                    matched_recs.append(r)
                    if not matched_recs:
                        upd["error"] = f"No show() expression matched '{filt}'."
                    else:
                        sub_latex = _build_aligned_latex(matched_recs)
                        upd["ok"] = True
                        upd["summary_text"] = "\n".join(
                            f"{r['name']} = {r['text']}" for r in matched_recs
                        )
                        upd["latex"] = sub_latex
                        if render_svg and sub_latex:
                            sr = render_tex_to_svg(sub_latex, is_math=True, fg_hex=fg_hex)
                            upd["svg"] = sr.get("svg", "")
                            if not sr.get("ok"):
                                upd["error"] = sr.get("error", "")

            elif mode == "draw":
                upd["is_diagram"] = True
                chosen: Optional[Dict[str, Any]] = None
                if not filt:
                    if diagrams:
                        chosen = diagrams[0]
                else:
                    if filt.isdigit():
                        idx = int(filt) - 1
                        if 0 <= idx < len(diagrams):
                            chosen = diagrams[idx]
                    if chosen is None:
                        low = filt.lower()
                        for d in diagrams:
                            if d.get("title", "").lower() == low:
                                chosen = d
                                break
                    if chosen is None:
                        low = filt.lower()
                        for d in diagrams:
                            if low in d.get("title", "").lower():
                                chosen = d
                                break
                    if chosen is None:
                        try:
                            val = ns[filt] if filt in ns else eval(filt, ns)
                            if isinstance(val, (NetlistMixin, Network)) or hasattr(val, "elements"):
                                chosen = draw_lcapy_object(
                                    val,
                                    schematic=schematic,
                                    title=filt,
                                    fg_hex=fg_hex,
                                    orig_netlist_draw=orig_netlist_draw,
                                    orig_network_draw=orig_network_draw,
                                )
                        except Exception as exc:
                            upd["error"] = f"Diagram '{filt}' not found ({exc})."

                if chosen is not None:
                    upd["ok"] = bool(chosen.get("ok", False))
                    upd["summary_text"] = str(chosen.get("title", "Diagram"))
                    upd["latex"] = str(chosen.get("latex", ""))
                    upd["svg"] = str(chosen.get("svg", ""))
                    upd["error"] = str(chosen.get("error", ""))
                elif not upd["error"]:
                    upd["error"] = (
                        f"Diagram '{filt}' not found."
                        if filt
                        else "No draw() diagram recorded. Call draw(...) in a Lcapy box."
                    )

            elif mode == "variables":
                raw_vars = tgt.get("variables")
                var_lines: List[str] = []
                if isinstance(raw_vars, list):
                    var_lines = [str(v).strip() for v in raw_vars if str(v).strip()]
                elif isinstance(raw_vars, str):
                    var_lines = [
                        ln.strip()
                        for ln in raw_vars.splitlines()
                        if ln.strip() and not ln.strip().startswith("#")
                    ]

                if not var_lines:
                    var_lines = [v["name"] for v in user_vars if not callable(ns.get(v["name"]))]

                if not var_lines:
                    upd["error"] = "No variables found. Define variables in a Lcapy box or list them."
                    display_updates.append(upd)
                    continue

                parsed_specs: List[Tuple[str, str]] = []
                for ln in var_lines:
                    m_assign = re.match(r"^([^=<>!]+?)\s*=\s*(?!=)(.+)$", ln)
                    if m_assign:
                        parsed_specs.append((m_assign.group(1).strip(), m_assign.group(2).strip()))
                    else:
                        parsed_specs.append((ln, ln))

                if len(parsed_specs) == 1:
                    lbl_s, expr_s = parsed_specs[0]
                    try:
                        val = ns[expr_s] if expr_s in ns else eval(expr_s, ns)
                        if isinstance(val, (NetlistMixin, Network)):
                            dres = draw_lcapy_object(
                                val,
                                schematic=schematic,
                                title=lbl_s,
                                fg_hex=fg_hex,
                                orig_netlist_draw=orig_netlist_draw,
                                orig_network_draw=orig_network_draw,
                            )
                            upd["ok"] = bool(dres.get("ok", False))
                            upd["is_diagram"] = True
                            upd["summary_text"] = lbl_s
                            upd["latex"] = str(dres.get("latex", ""))
                            upd["svg"] = str(dres.get("svg", ""))
                            upd["error"] = str(dres.get("error", ""))
                            display_updates.append(upd)
                            continue
                    except Exception:
                        pass

                var_recs: List[Dict[str, str]] = []
                var_errs: List[str] = []
                for lbl_s, expr_s in parsed_specs:
                    try:
                        val = ns[expr_s] if expr_s in ns else eval(expr_s, ns)
                        if isinstance(val, (NetlistMixin, Network)):
                            if not raw_vars:
                                continue
                            nodes_txt = ", ".join(str(n) for n in getattr(val, "nodes", ()))
                            var_recs.append(
                                {
                                    "name": lbl_s,
                                    "text": f"Circuit(nodes=[{nodes_txt}])",
                                    "latex": rf"\text{{Circuit}}(\text{{{escape_latex_text(nodes_txt)}}})",
                                }
                            )
                        else:
                            var_recs.append(_value_to_record(lbl_s, val, sp))
                    except Exception as exc:
                        var_errs.append(f"{lbl_s}: {exc}")

                if var_recs:
                    var_latex = _build_aligned_latex(var_recs)
                    upd["ok"] = True
                    upd["summary_text"] = "\n".join(
                        f"{r['name']} = {r['text']}" for r in var_recs
                    )
                    upd["latex"] = var_latex
                    if render_svg and var_latex:
                        sr = render_tex_to_svg(var_latex, is_math=True, fg_hex=fg_hex)
                        upd["svg"] = sr.get("svg", "")
                        if not sr.get("ok"):
                            var_errs.append(str(sr.get("error", "")))
                if var_errs:
                    upd["error"] = "; ".join(var_errs)

            display_updates.append(upd)

    return {
        "ok": ok,
        "error": error,
        "stdout": stdout_buf.getvalue(),
        "stderr": stderr_buf.getvalue(),
        "expressions": expressions,
        "diagrams": diagrams,
        "variables": variables,
        "summary_text": "\n".join(summary_lines),
        "latex": combined_latex,
        "svg": svg_out,
        "svg_error": svg_error,
        "display_updates": display_updates,
    }
