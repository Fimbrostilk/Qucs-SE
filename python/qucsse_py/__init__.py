"""Companion Python library for Qucs-SE (schematics, NGSpice .raw, Lcapy, CircuiTikZ)."""

from .lcapy_bridge import (
    build_lcapy_script,
    render_tex_to_svg,
    run_lcapy_script,
    run_symbolic_analysis,
    to_circuitikz,
    to_lcapy_netlist,
)
from .notebook_kernel import NotebookKernel, SimDatasetProxy, generate_spice_netlist
from .raw_parser import RawDataset, RawPlot, load_raw
from .schematic import (
    ResolvedComponent,
    Schematic,
    SymbolLibrary,
    load_schematic,
    parse_si_value,
)

__all__ = [
    "NotebookKernel",
    "RawDataset",
    "RawPlot",
    "ResolvedComponent",
    "Schematic",
    "SimDatasetProxy",
    "SymbolLibrary",
    "build_lcapy_script",
    "generate_spice_netlist",
    "load_raw",
    "load_schematic",
    "parse_si_value",
    "render_tex_to_svg",
    "run_lcapy_script",
    "run_symbolic_analysis",
    "to_circuitikz",
    "to_lcapy_netlist",
]

__version__ = "0.4.0-dev"
