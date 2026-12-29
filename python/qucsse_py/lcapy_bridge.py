"""Compatibility facade re-exporting Lcapy, CircuiTikZ, and TeX rendering APIs."""

from __future__ import annotations

from .circuitikz_export import (
    coord_fmt as _coord_fmt,
    escape_latex_text as _escape_latex_text,
    format_designator_latex as _format_designator_latex,
    format_value_latex as _format_value_latex,
    render_derived_lcapy_circuit_to_tikz as _render_derived_lcapy_circuit_to_tikz,
    to_circuitikz,
)
from .lcapy_symbolic import (
    build_lcapy_script,
    draw_lcapy_object,
    run_lcapy_script,
    run_symbolic_analysis,
    to_lcapy_netlist,
)
from .tex_renderer import render_tex_to_svg, wrap_standalone as _wrap_standalone

__all__ = [
    "build_lcapy_script",
    "draw_lcapy_object",
    "render_tex_to_svg",
    "run_lcapy_script",
    "run_symbolic_analysis",
    "to_circuitikz",
    "to_lcapy_netlist",
]
