#!/usr/bin/env python3
"""Generate, precompile offline SVGs, and verify all bilingual Qucs-SE mini-tutorials.

Run from the repository root with a Python environment that has `lcapy` and `sympy`,
plus `latex` / `dvisvgm` and `ngspice` in PATH:

    /path/to/.venv/bin/python tools/build_tutorials.py
"""

from __future__ import annotations

import base64
import hashlib
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import zlib
from pathlib import Path
from typing import Any, Dict, Tuple

REPO_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_ROOT / "python"))

from qucsse_py.lcapy_bridge import (  # noqa: E402
    build_lcapy_script,
    render_tex_to_svg,
    run_lcapy_script,
)
from qucsse_py.notebook_kernel import generate_spice_netlist  # noqa: E402
from qucsse_py.schematic import Schematic  # noqa: E402

DEFAULT_FG_HEX = "#e6e6e6"


def qcompress_b64(svg_text: str) -> str:
    """Compress UTF-8 text identically to Qt's qCompress(data, 9).toBase64()."""
    raw = svg_text.encode("utf-8")
    compressed = struct.pack(">I", len(raw)) + zlib.compress(raw, 9)
    return base64.b64encode(compressed).decode("ascii")


def card_source_hash(card: Dict[str, Any]) -> str:
    """Match C++ qucsse::core::SymbolicCardInstance::computeSourceHash() byte-for-byte."""
    h = hashlib.sha256()
    atype = str(card.get("analysisType", "impedance"))
    if atype == "tex_block":
        h.update(b"tex_block\x00")
        h.update(str(card.get("texCode", "")).encode("utf-8"))
        h.update(b"\x00")
        adv = bool(card.get("texAdvancedMode", False))
        h.update(b"1\x00" if adv else b"0\x00")
        if adv:
            h.update(str(card.get("texPreamble", "")).encode("utf-8"))
    else:
        h.update(atype.encode("utf-8"))
        h.update(b"\x00")
        h.update(str(card.get("latex", "")).encode("utf-8"))
    return h.hexdigest()


def make_comp(
    cid: str,
    designator: str,
    symbol_id: str,
    x: float,
    y: float,
    value: str = "",
    rotation: int = 0,
    mirror_x: bool = False,
    text_offset: Tuple[float, float] | None = None,
    show_designator: bool = True,
    show_value: bool = True,
) -> Dict[str, Any]:
    obj: Dict[str, Any] = {
        "id": cid,
        "designator": designator,
        "symbolId": symbol_id,
        "x": x,
        "y": y,
        "rotation": rotation,
        "mirrorX": mirror_x,
        "parameters": {"value": value} if value else {},
    }
    if text_offset is not None:
        obj["textOffset"] = {"x": text_offset[0], "y": text_offset[1]}
    if not show_designator:
        obj["showDesignator"] = False
    if not show_value:
        obj["showValue"] = False
    return obj


def make_wire(wid: str, x1: float, y1: float, x2: float, y2: float) -> Dict[str, Any]:
    return {"id": wid, "x1": x1, "y1": y1, "x2": x2, "y2": y2}


def make_label(
    lid: str, name: str, x: float, y: float, ox: float = 14.0, oy: float = -14.0
) -> Dict[str, Any]:
    return {"id": lid, "name": name, "x": x, "y": y, "textOffset": {"x": ox, "y": oy}}


def make_code_block(
    bid: str,
    title: str,
    kind: str,
    code: str,
    x: float,
    y: float,
    order: int = 0,
    placement: str = "footer",
) -> Dict[str, Any]:
    return {
        "id": bid,
        "title": title,
        "kind": kind,
        "code": code,
        "x": x,
        "y": y,
        "showCode": True,
        "enabled": True,
        "placement": placement,
        "order": order,
    }


def make_tex_card(
    cid: str,
    title: str,
    tex_body: str,
    x: float,
    y: float,
    lang: str,
    width_cm: float = 9.4,
) -> Dict[str, Any]:
    preamble = (
        "\\usepackage{amsmath,amssymb}\n"
        "\\usepackage[T1]{fontenc}\n"
        "\\usepackage[utf8]{inputenc}\n"
    )
    if lang == "es":
        preamble += "\\usepackage[spanish, es-nodecimaldot, shorthands=off]{babel}\n"
    wrapped = f"\\begin{{minipage}}{{{width_cm}cm}}\n\\small\n{tex_body.strip()}\n\\end{{minipage}}"
    return {
        "id": cid,
        "title": title,
        "analysisType": "tex_block",
        "symbolicValues": True,
        "removePortSources": True,
        "nodeNeg": "0",
        "inNeg": "0",
        "summaryText": "",
        "texCode": wrapped,
        "texAdvancedMode": True,
        "texPreamble": preamble,
        "showFrame": True,
        "x": x,
        "y": y,
    }


def make_live_card(
    cid: str,
    title: str,
    analysis_type: str,
    x: float,
    y: float,
    target_filter: str = "",
    variables_text: str = "",
    complex_format: str = "both",
    precision: int = 4,
) -> Dict[str, Any]:
    card: Dict[str, Any] = {
        "id": cid,
        "title": title,
        "analysisType": analysis_type,
        "symbolicValues": True,
        "removePortSources": True,
        "nodeNeg": "0",
        "inNeg": "0",
        "summaryText": "",
        "showFrame": True,
        "x": x,
        "y": y,
    }
    if target_filter:
        card["targetFilter"] = target_filter
    if variables_text:
        card["variablesText"] = variables_text
    if analysis_type == "live_vars":
        card["complexFormat"] = complex_format
        card["precision"] = precision
    return card


# =============================================================================
# Tutorial 01: Welcome & Initial Setup
# =============================================================================
def build_tutorial_01(lang: str) -> Dict[str, Any]:
    es = lang == "es"
    title = (
        "01 — Bienvenida y Configuración"
        if es
        else "01 — Welcome & Initial Setup"
    )
    tex_welcome = (
        r"""\textbf{Bienvenido a Qucs-SE} (Qucs-S Evolution).\\
Este bloque fue escrito con \LaTeX{} y trae su SVG precompilado, por lo que puedes leer este tutorial incluso sin tener \texttt{MiKTeX}, \texttt{TeX Live} ni \texttt{Python} instalados.\\[4pt]
\textbf{Atajos esenciales:}\\
$\bullet$ \texttt{W}: dibujar cable \quad $\bullet$ \texttt{L}: etiqueta de nodo\\
$\bullet$ \texttt{R} / \texttt{M}: rotar / espejo \quad $\bullet$ \texttt{K}: mover texto\\
$\bullet$ \texttt{F5}: ejecutar el simulador activo \quad $\bullet$ \texttt{Esc}: volver a Select"""
        if es
        else r"""\textbf{Welcome to Qucs-SE} (Qucs-S Evolution).\\
This card was typeset with \LaTeX{} and embeds its precompiled SVG, so you can read this guide right away without \texttt{MiKTeX}, \texttt{TeX Live}, or \texttt{Python} installed.\\[4pt]
\textbf{Essential shortcuts:}\\
$\bullet$ \texttt{W}: draw wire \quad $\bullet$ \texttt{L}: net label\\
$\bullet$ \texttt{R} / \texttt{M}: rotate / mirror \quad $\bullet$ \texttt{K}: move label\\
$\bullet$ \texttt{F5}: run active simulator \quad $\bullet$ \texttt{Esc}: Select mode"""
    )

    tex_setup = (
        r"""\textbf{Configuración de herramientas} (\texttt{Edit $\rightarrow$ Preferences $\rightarrow$ Simulators}):\\[3pt]
1. \textbf{NGSpice}: instala NGSpice; en Windows selecciona \texttt{ngspice\_con.exe} si no está en el \texttt{PATH}.\\
2. \textbf{Python + Lcapy}: instala Python 3 y ejecuta \texttt{pip install lcapy sympy} (en Linux usa un \texttt{.venv}); luego elige el binario de Python en Preferencias.\\
3. \textbf{LaTeX (opcional)}: instala \texttt{MiKTeX} (Windows) o \texttt{TeX Live} (Linux) solo si deseas editar bloques \texttt{TeX} o renderizar fórmulas vivas de Lcapy."""
        if es
        else r"""\textbf{Tool Setup} (\texttt{Edit $\rightarrow$ Preferences $\rightarrow$ Simulators}):\\[3pt]
1. \textbf{NGSpice}: install NGSpice; on Windows browse to \texttt{ngspice\_con.exe} if it is not in \texttt{PATH}.\\
2. \textbf{Python + Lcapy}: install Python 3 and run \texttt{pip install lcapy sympy} (use a \texttt{.venv} on Linux), then select the Python binary in Preferences.\\
3. \textbf{LaTeX (optional)}: install \texttt{MiKTeX} (Windows) or \texttt{TeX Live} (Linux) only when editing \texttt{TeX} blocks or rendering live Lcapy SVGs."""
    )

    tex_try = (
        r"""\textbf{Prueba rápida (Divisor de voltaje):}\\
Con \textbf{NGSpice} seleccionado en la barra superior, presiona \texttt{F5}. El voltaje esperado en el nodo \texttt{out} es:
\[
V_{\mathrm{out}} = V_1 \cdot \frac{R_2}{R_1 + R_2} = 10 \cdot \frac{1\,\mathrm{k}\Omega}{2\,\mathrm{k}\Omega} = 5\,\mathrm{V}
\]
Verifica el resultado en la tarjeta \texttt{Live Variables} o en \texttt{View $\rightarrow$ Output}."""
        if es
        else r"""\textbf{Quick Test (Voltage Divider):}\\
With \textbf{NGSpice} selected in the toolbar, press \texttt{F5}. The expected voltage at node \texttt{out} is:
\[
V_{\mathrm{out}} = V_1 \cdot \frac{R_2}{R_1 + R_2} = 10 \cdot \frac{1\,\mathrm{k}\Omega}{2\,\mathrm{k}\Omega} = 5\,\mathrm{V}
\]
Check the result in the \texttt{Live Variables} card or in \texttt{View $\rightarrow$ Output}."""
    )

    return {
        "schemaVersion": 1,
        "title": title,
        "gridStep": 20,
        "simulationEngine": "ngspice",
        "components": [
            make_comp("comp-v1", "V1", "circuitikz:vsource", -80, -20, "DC 10", 0, False, (-85, 0)),
            make_comp("comp-r1", "R1", "circuitikz:R", -20, -80, "1k", 0, False, (0, -15)),
            make_comp("comp-r2", "R2", "circuitikz:R", 40, -20, "1k", 90, False, (-7.4, 0)),
            make_comp("comp-g1", "GND1", "circuitikz:ground", -80, 40, "", 0, False, None, False, False),
            make_comp("comp-g2", "GND2", "circuitikz:ground", 40, 40, "", 0, False, None, False, False),
        ],
        "wires": [
            make_wire("w1", -80, -60, -80, -80),
            make_wire("w2", -80, -80, -60, -80),
            make_wire("w3", 20, -80, 40, -80),
            make_wire("w4", 40, -80, 40, -60),
            make_wire("w5", -80, 20, -80, 40),
            make_wire("w6", 40, 20, 40, 40),
        ],
        "labels": [
            make_label("lbl-in", "in", -80, -80, -24, -18),
            make_label("lbl-out", "out", 40, -80, 24, -18),
        ],
        "codeBlocks": [
            make_code_block(
                "code-op",
                "Operating Point" if not es else "Punto de Operación",
                "spice_code",
                ".op",
                -280,
                120,
                0,
            )
        ],
        "symbolicCards": [
            {
                **make_live_card(
                    "live-div",
                    "Voltajes (F5)" if es else "Voltages (F5)",
                    "live_vars",
                    -280,
                    200,
                    variables_text="V_in = op.v(in)\nV_out = op.v(out)",
                    complex_format="rect",
                    precision=4,
                ),
                "summaryText": "V_in = 10 V\nV_out = 5 V",
            },
            make_tex_card(
                "tex-welcome",
                "1. Bienvenida" if es else "1. Welcome",
                tex_welcome,
                180,
                -280,
                lang,
                9.8,
            ),
            make_tex_card(
                "tex-setup",
                "2. Configuración" if es else "2. Tool Setup",
                tex_setup,
                180,
                -100,
                lang,
                9.8,
            ),
            make_tex_card(
                "tex-try",
                "3. Prueba rápida" if es else "3. Quick Test",
                tex_try,
                180,
                100,
                lang,
                9.8,
            ),
        ],
    }


# =============================================================================
# Tutorial 02: NGSpice Basic — RC Low-Pass Filter (.tran, .ac, Embedded Plot, Probe)
# =============================================================================
def build_tutorial_02(lang: str) -> Dict[str, Any]:
    es = lang == "es"
    title = (
        "02 — NGSpice: Filtro Pasa-Bajas RC"
        if es
        else "02 — NGSpice: RC Low-Pass Filter"
    )
    tex_theory = (
        r"""\textbf{Filtro Pasa-Bajas RC de 1er Orden:}\\
Con $R_1 = 1\,\mathrm{k}\Omega$ y $C_1 = 100\,\mathrm{nF}$, la frecuencia de corte a $-3\,\mathrm{dB}$ es:
\[
f_c = \frac{1}{2\pi R_1 C_1} = \frac{1}{2\pi (10^3)(10^{-7})} \approx 1.592\,\mathrm{kHz}
\]
La fuente $V_1$ excita el circuito simultáneamente con una senoidal de $1\,\mathrm{kHz}$ para \texttt{.tran} y amplitud $\mathrm{AC}=1$ para el barrido en frecuencia \texttt{.ac}."""
        if es
        else r"""\textbf{First-Order RC Low-Pass Filter:}\\
With $R_1 = 1\,\mathrm{k}\Omega$ and $C_1 = 100\,\mathrm{nF}$, the $-3\,\mathrm{dB}$ cutoff frequency is:
\[
f_c = \frac{1}{2\pi R_1 C_1} = \frac{1}{2\pi (10^3)(10^{-7})} \approx 1.592\,\mathrm{kHz}
\]
Source $V_1$ drives both a $1\,\mathrm{kHz}$ sine wave for \texttt{.tran} and an $\mathrm{AC}=1$ phasor for the \texttt{.ac} frequency sweep."""
    )

    tex_steps = (
        r"""\textbf{Cómo simular y graficar:}\\
1. Presiona \texttt{F5} con el motor \textbf{NGSpice}: la gráfica embebida en el esquemático se actualizará al instante y se abrirá \texttt{Plot Workspace}.\\
2. Presiona \texttt{P} (modo \textbf{Probe}) y haz clic en el nodo \texttt{out} o sobre \texttt{R1} para graficar $v(\mathrm{out})$ o $i(R_1)$.\\
3. Haz doble clic en la gráfica embebida para editarla, añadir un diagrama de Bode (\texttt{.ac}) o exportarla a SVG/PNG."""
        if es
        else r"""\textbf{How to simulate and plot:}\\
1. Press \texttt{F5} with \textbf{NGSpice} selected: the embedded plot updates immediately and \texttt{Plot Workspace} opens.\\
2. Press \texttt{P} (\textbf{Probe} mode) and click node \texttt{out} or \texttt{R1} to plot $v(\mathrm{out})$ or $i(R_1)$ interactively.\\
3. Double-click the embedded plot to edit traces, create a Bode plot from \texttt{.ac}, or export SVG/PNG."""
    )

    tran_figure = {
        "id": "fig-rc-tran",
        "title": "Respuesta Transitoria (1 kHz)" if es else "Transient Response (1 kHz)",
        "sourcePlotName": "Transient Analysis",
        "plotType": "cartesian",
        "xExpression": "time",
        "xAxis": {
            "label": "time",
            "unit": "s",
            "logScale": False,
            "autoRange": True,
            "minVal": 0.0,
            "maxVal": 1.0,
            "showMajorGrid": True,
            "showMinorGrid": True,
        },
        "themePreset": "system",
        "isBodeCoupled": False,
        "smithZ0": 50.0,
        "smithInputIsImpedance": False,
        "panes": [
            {
                "title": "",
                "showLegend": True,
                "yAxis": {
                    "label": "Voltage",
                    "unit": "V",
                    "logScale": False,
                    "autoRange": True,
                    "minVal": 0.0,
                    "maxVal": 1.0,
                    "showMajorGrid": True,
                    "showMinorGrid": True,
                },
                "traces": [
                    {
                        "id": "tr-vin",
                        "expression": "v(in)",
                        "label": "v(in)",
                        "color": "#ff38bdf8",
                        "lineWidth": 2.0,
                        "lineStyle": 0,
                        "markerStyle": 0,
                        "visible": True,
                    },
                    {
                        "id": "tr-vout",
                        "expression": "v(out)",
                        "label": "v(out)",
                        "color": "#fff59e0b",
                        "lineWidth": 2.0,
                        "lineStyle": 0,
                        "markerStyle": 0,
                        "visible": True,
                    },
                ],
            }
        ],
    }

    return {
        "schemaVersion": 1,
        "title": title,
        "gridStep": 20,
        "simulationEngine": "ngspice",
        "components": [
            make_comp("comp-v1", "V1", "circuitikz:vsource", -100, -20, "DC 0 AC 1 SIN(0 5 1k)", 0, False, (-130, 5)),
            make_comp("comp-r1", "R1", "circuitikz:R", -40, -80, "1k", 0, False, (0, -18)),
            make_comp("comp-c1", "C1", "circuitikz:C", 20, -20, "100n", 90, False, (-5.8, 0)),
            make_comp("comp-g1", "GND1", "circuitikz:ground", -100, 40, "", 0, False, None, False, False),
            make_comp("comp-g2", "GND2", "circuitikz:ground", 20, 40, "", 0, False, None, False, False),
        ],
        "wires": [
            make_wire("w1", -100, -60, -100, -80),
            make_wire("w2", -100, -80, -80, -80),
            make_wire("w3", 0, -80, 20, -80),
            make_wire("w4", 20, -80, 20, -60),
            make_wire("w5", -100, 20, -100, 40),
            make_wire("w6", 20, 20, 20, 40),
        ],
        "labels": [
            make_label("lbl-in", "in", -100, -80, -24, -18),
            make_label("lbl-out", "out", 20, -80, 24, -18),
        ],
        "codeBlocks": [
            make_code_block(
                "code-sim",
                "Simulaciones" if es else "Simulations",
                "spice_code",
                ".tran 5u 3m\n.ac dec 20 10 100k",
                -140,
                120,
                0,
            )
        ],
        "embeddedPlots": [
            {
                "id": "eplot-tran",
                "x": 160,
                "y": -40,
                "width": 400.0,
                "height": 250.0,
                "figure": tran_figure,
            }
        ],
        "symbolicCards": [
            make_tex_card(
                "tex-theory",
                "Teoría — Filtro RC" if es else "Theory — RC Filter",
                tex_theory,
                160,
                -200,
                lang,
                10.0,
            ),
            make_tex_card(
                "tex-steps",
                "Pasos — Simular" if es else "Steps — Simulate",
                tex_steps,
                -200,
                220,
                lang,
                8.4,
            ),
        ],
    }


# =============================================================================
# Tutorial 03: NGSpice Calculations — Complex Impedance, Equations & Results Table
# =============================================================================
def build_tutorial_03(lang: str) -> Dict[str, Any]:
    es = lang == "es"
    title = (
        "03 — NGSpice: Cálculos e Impedancia"
        if es
        else "03 — NGSpice: Equations & Impedance"
    )
    tex_theory = (
        r"""\textbf{Medición de Impedancia Compleja en AC ($f = 5\,\mathrm{kHz}$):}\\
La resistencia derivadora $R_3 = 100\,\Omega$ permite medir la corriente total del circuito a partir del nodo \texttt{ch2}:
\[
I_{\mathrm{tot}} = \frac{V_{\mathrm{ch2}}}{R_3}, \qquad Z_{\mathrm{eq}} = \frac{V_{\mathrm{ch1}} - V_{\mathrm{ch2}}}{I_{\mathrm{tot}}}
\]
Usa un bloque \textbf{Equations (\texttt{fx})} para definir fórmulas post-simulación y muéstralas automáticamente en \textbf{Results Table (\texttt{$\Sigma$})} o en \textbf{Live Variables} al presionar \texttt{F5}."""
        if es
        else r"""\textbf{AC Complex Impedance Measurement ($f = 5\,\mathrm{kHz}$):}\\
The shunt resistor $R_3 = 100\,\Omega$ senses total circuit current from node \texttt{ch2}:
\[
I_{\mathrm{tot}} = \frac{V_{\mathrm{ch2}}}{R_3}, \qquad Z_{\mathrm{eq}} = \frac{V_{\mathrm{ch1}} - V_{\mathrm{ch2}}}{I_{\mathrm{tot}}}
\]
Use an \textbf{Equations (\texttt{fx})} block to define post-simulation math and display complex results in polar/rectangular form via \textbf{Results Table (\texttt{$\Sigma$})} or \textbf{Live Variables} on \texttt{F5}."""
    )

    return {
        "schemaVersion": 1,
        "title": title,
        "gridStep": 20,
        "simulationEngine": "ngspice",
        "components": [
            make_comp("comp-v1", "V1", "circuitikz:vsource", -160, -20, "DC 0 AC 2.5 SIN(0 2.5 5k)", 0, False, (-145, 10)),
            make_comp("comp-r1", "R1", "circuitikz:R", -40, -60, "4.7k", 90, False, (-7.4, 0)),
            make_comp("comp-c1", "C1", "circuitikz:C", -40, 40, "0.1u", 90, False, (-0.8, 0)),
            make_comp("comp-r2", "R2", "circuitikz:R", 60, -60, "2.2k", 90, False, (-2.4, 0)),
            make_comp("comp-c2", "C2", "circuitikz:C", 60, 40, "0.01u", 90, False, (-0.8, 0)),
            make_comp("comp-r3", "R3", "circuitikz:R", -100, 100, "100", 0, False, (0, -18)),
            make_comp("comp-g1", "GND1", "circuitikz:ground", -160, 120, "", 0, False, None, False, False),
        ],
        "wires": [
            # Top rail from V1+ to R1 and R2
            make_wire("w1", -160, -60, -160, -120),
            make_wire("w2", -160, -120, 60, -120),
            make_wire("w3", -40, -120, -40, -100),
            make_wire("w4", 60, -120, 60, -100),
            # Series connections R1-C1 and R2-C2
            make_wire("w5", -40, -20, -40, 0),
            make_wire("w6", 60, -20, 60, 0),
            # Bottom rail joining C1, C2 -> ch2 -> R3 -> GND
            make_wire("w7", -40, 80, -40, 100),
            make_wire("w8", 60, 80, 60, 100),
            make_wire("w9", -60, 100, 60, 100),
            make_wire("w10", -160, 20, -160, 100),
            make_wire("w11", -160, 100, -140, 100),
            make_wire("w12", -160, 100, -160, 120),
        ],
        "labels": [
            make_label("lbl-ch1", "ch1", -160, -120, -24, -18),
            make_label("lbl-ch2", "ch2", -40, 100, 18, 22),
        ],
        "codeBlocks": [
            make_code_block(
                "code-sim",
                "Análisis AC" if es else "AC Analysis",
                "spice_code",
                ".ac lin 1 5k 5k\n.tran 1u 600u",
                160,
                -140,
                0,
            ),
            make_code_block(
                "code-eq",
                "Ecuaciones" if es else "Equations",
                "equations",
                "I_tot = ac.v(ch2) / 100\nZ_eq = (ac.v(ch1) - ac.v(ch2)) / I_tot",
                160,
                -40,
                1,
            ),
        ],
        "resultTables": [
            {
                "id": "table-imp",
                "title": "Impedancia a 5 kHz (F5)" if es else "Impedance @ 5 kHz (F5)",
                "x": 160,
                "y": 80,
                "width": 360.0,
                "height": 140.0,
                "defaultAnalysis": "ac",
                "complexFormat": "both",
                "precision": 4,
                "maxSweepRows": 8,
                "rows": [
                    {"label": "I_tot", "expression": "I_tot", "unit": "A"},
                    {"label": "Z_eq", "expression": "Z_eq", "unit": "Ω"},
                ],
            }
        ],
        "symbolicCards": [
            {
                **make_live_card(
                    "live-imp",
                    "Live Variables (F5)",
                    "live_vars",
                    160,
                    240,
                    variables_text="Z_eq = (ac.v(ch1) - ac.v(ch2)) / (ac.v(ch2) / 100)",
                    complex_format="both",
                    precision=4,
                ),
                "summaryText": "Z_eq = 2.356k ∠ -32.32°  (1.991k - j1.259k)",
            },
            make_tex_card(
                "tex-imp",
                "Cálculos e Impedancia" if es else "Equations & Impedance",
                tex_theory,
                -240,
                200,
                lang,
                9.2,
            ),
        ],
    }


# =============================================================================
# Tutorial 04: Lcapy Symbolic — Impedance & Diagrams (inspired by user's draft)
# =============================================================================
def build_tutorial_04(lang: str) -> Dict[str, Any]:
    es = lang == "es"
    title = (
        "04 — Lcapy: Impedancia y Diagramas"
        if es
        else "04 — Lcapy: Impedance & Diagrams"
    )
    script = (
        "# cct usa los valores exactos; cct_sym usa símbolos (R1, R2, C1).\n"
        "# En View -> Netlist & Editor puedes ver el script completo.\n"
        "Z_sym = cct_sym.impedance('a1', 'b1')(s).simplify()\n"
        "Z_num = cct.impedance('a1', 'b1')(s).simplify()\n"
        "show('Z_sym(s)', Z_sym)\n"
        "show('Z_num(s)', Z_num)\n"
        "draw('s-Domain Model', cct_sym.s_model())"
        if es
        else "# cct uses exact values; cct_sym uses symbolic names (R1, R2, C1).\n"
        "# Open View -> Netlist & Editor to inspect the generated script.\n"
        "Z_sym = cct_sym.impedance('a1', 'b1')(s).simplify()\n"
        "Z_num = cct.impedance('a1', 'b1')(s).simplify()\n"
        "show('Z_sym(s)', Z_sym)\n"
        "show('Z_num(s)', Z_num)\n"
        "draw('s-Domain Model', cct_sym.s_model())"
    )

    tex_guide = (
        r"""\textbf{Motor Simbólico Lcapy en Qucs-SE:}\\
1. Selecciona \textbf{Lcapy (Symbolic)} en el selector de simulador de la barra superior.\\
2. Escribe consultas Python en un bloque \textbf{Lcapy Script} usando \texttt{cct} (valores numéricos/fracciones) o \texttt{cct\_sym} (puramente simbólico).\\
3. Los bloques \textbf{Live Output} (\texttt{show()}) y \textbf{Live Diagram} (\texttt{draw()}) se actualizan solos sobre el esquemático cada vez que presionas \texttt{F5}.\\[4pt]
\textbf{Tip:} En \texttt{View $\rightarrow$ Output $\rightarrow$ Python Variables} puedes inspeccionar todas las variables creadas por el intérprete."""
        if es
        else r"""\textbf{Lcapy Symbolic Engine in Qucs-SE:}\\
1. Select \textbf{Lcapy (Symbolic)} in the toolbar engine selector.\\
2. Write Python queries inside a \textbf{Lcapy Script} block using \texttt{cct} (exact numeric/fraction values) or \texttt{cct\_sym} (purely symbolic).\\
3. \textbf{Live Output} (\texttt{show()}) and \textbf{Live Diagram} (\texttt{draw()}) cards refresh automatically on the canvas every time you press \texttt{F5}.\\[4pt]
\textbf{Tip:} Inspect all live Python variables in \texttt{View $\rightarrow$ Output $\rightarrow$ Python Variables}."""
    )

    return {
        "schemaVersion": 1,
        "title": title,
        "gridStep": 20,
        "simulationEngine": "lcapy",
        "components": [
            make_comp("comp-r1", "R1", "circuitikz:R", -140, -100, "1k", 0, False, (0, -18)),
            make_comp("comp-r2", "R2", "circuitikz:R", -40, -100, "2.5k", 0, False, (0, -18)),
            make_comp("comp-c1", "C1", "circuitikz:C", 60, -100, "1u", 0, False, (0, -22)),
        ],
        "wires": [
            make_wire("w1", -200, -100, -180, -100),
            make_wire("w2", -100, -100, -80, -100),
            make_wire("w3", 0, -100, 20, -100),
            make_wire("w4", 100, -100, 120, -100),
        ],
        "labels": [
            make_label("lbl-a1", "a1", -200, -100, -24, 0),
            make_label("lbl-b1", "b1", 120, -100, 24, 0),
        ],
        "codeBlocks": [
            make_code_block("code-lcapy", "Lcapy Script", "lcapy_code", script, -400, -20, 0)
        ],
        "symbolicCards": [
            make_live_card(
                "live-show",
                "Salida Simbólica (F5)" if es else "Symbolic Output (F5)",
                "live_show",
                -400,
                160,
            ),
            make_live_card(
                "live-draw",
                "Modelo en s (F5)" if es else "s-Domain Model (F5)",
                "live_draw",
                -220,
                -300,
                target_filter="s-Domain Model",
            ),
            make_tex_card(
                "tex-guide",
                "Guía — Lcapy" if es else "Guide — Lcapy",
                tex_guide,
                100,
                -20,
                lang,
                9.6,
            ),
        ],
    }


# =============================================================================
# Tutorial 05: Lcapy Advanced — H(s), Exact Fractions, eval_at(omega) & Thevenin
# =============================================================================
def build_tutorial_05(lang: str) -> Dict[str, Any]:
    es = lang == "es"
    title = (
        "05 — Lcapy: Transferencia H(s) y Thévenin"
        if es
        else "05 — Lcapy: Transfer H(s) & Thevenin"
    )
    script = (
        "# Qucs-SE acepta fracciones exactas como {1/8} en valores de componentes.\n"
        "H_sym = cct_sym.transfer('in', 0, 'out', 0)\n"
        "show('H(s)', H_sym(s).simplify())\n"
        "show('H(jω)', H_sym(j * omega).simplify())\n"
        "eval_at('H', cct.transfer('in', 0, 'out', 0), omega=4, unit='H')\n"
        "\n"
        "th = cct_sym.thevenin('out', 0)\n"
        "draw('Thevenin', th)"
        if es
        else "# Qucs-SE supports exact fractions such as {1/8} in component values.\n"
        "H_sym = cct_sym.transfer('in', 0, 'out', 0)\n"
        "show('H(s)', H_sym(s).simplify())\n"
        "show('H(jω)', H_sym(j * omega).simplify())\n"
        "eval_at('H', cct.transfer('in', 0, 'out', 0), omega=4, unit='H')\n"
        "\n"
        "th = cct_sym.thevenin('out', 0)\n"
        "draw('Thevenin', th)"
    )

    tex_adv = (
        r"""\textbf{Fracciones exactas, $H(s)$ y Equivalente de Thévenin:}\\
Observa que $C_1 = \{1/8\}\,\mathrm{F}$ y $R_1 = 2\,\Omega$ permiten trabajar con aritmética racional exacta en SymPy/Lcapy:\\
$\bullet$ \texttt{cct\_sym.transfer('in', 0, 'out', 0)} obtiene $H(s)$ y $H(j\omega)$.\\
$\bullet$ \texttt{eval\_at('H', ..., omega=4, unit='H')} evalúa la expresión exacta y su forma polar/rectangular + $\mathrm{dB}$.\\
$\bullet$ \texttt{cct\_sym.thevenin('out', 0)} calcula y dibuja el circuito equivalente de Thévenin directamente en el esquemático."""
        if es
        else r"""\textbf{Exact Fractions, $H(s)$ \& Thevenin Equivalent:}\\
Notice $C_1 = \{1/8\}\,\mathrm{F}$ and $R_1 = 2\,\Omega$ enable exact rational arithmetic in SymPy/Lcapy:\\
$\bullet$ \texttt{cct\_sym.transfer('in', 0, 'out', 0)} computes $H(s)$ and $H(j\omega)$.\\
$\bullet$ \texttt{eval\_at('H', ..., omega=4, unit='H')} evaluates exact, rectangular, polar, and $\mathrm{dB}$ values.\\
$\bullet$ \texttt{cct\_sym.thevenin('out', 0)} computes and draws the symbolic Thevenin equivalent directly on the schematic."""
    )

    return {
        "schemaVersion": 1,
        "title": title,
        "gridStep": 20,
        "simulationEngine": "lcapy",
        "components": [
            make_comp("comp-v1", "V1", "circuitikz:vsource", -100, -20, "DC 0 AC 1", 0, False, (-85, 0)),
            make_comp("comp-r1", "R1", "circuitikz:R", -40, -80, "2", 0, False, (0, -18)),
            make_comp("comp-c1", "C1", "circuitikz:C", 20, -20, "{1/8}", 90, False, (-0.8, 0)),
            make_comp("comp-g1", "GND1", "circuitikz:ground", -100, 40, "", 0, False, None, False, False),
            make_comp("comp-g2", "GND2", "circuitikz:ground", 20, 40, "", 0, False, None, False, False),
        ],
        "wires": [
            make_wire("w1", -100, -60, -100, -80),
            make_wire("w2", -100, -80, -80, -80),
            make_wire("w3", 0, -80, 20, -80),
            make_wire("w4", 20, -80, 20, -60),
            make_wire("w5", -100, 20, -100, 40),
            make_wire("w6", 20, 20, 20, 40),
        ],
        "labels": [
            make_label("lbl-in", "in", -100, -80, -24, -18),
            make_label("lbl-out", "out", 20, -80, 24, -18),
        ],
        "codeBlocks": [
            make_code_block("code-lcapy", "Lcapy Script", "lcapy_code", script, -460, 120, 0)
        ],
        "symbolicCards": [
            make_live_card(
                "live-h",
                "Función de Transferencia (F5)" if es else "Transfer Function (F5)",
                "live_show",
                140,
                -220,
            ),
            make_live_card(
                "live-th",
                "Equivalente de Thévenin (F5)" if es else "Thevenin Equivalent (F5)",
                "live_draw",
                140,
                -80,
                target_filter="Thevenin",
            ),
            make_tex_card(
                "tex-adv",
                "Análisis Simbólico" if es else "Symbolic Analysis",
                tex_adv,
                140,
                60,
                lang,
                9.8,
            ),
        ],
    }


def precompile_and_verify_tutorial(doc: Dict[str, Any], out_path: Path) -> None:
    """Compile all TeX & Lcapy cards into cachedSvgZ + cachedSvgHash, and verify simulation."""
    sch = Schematic.from_dict(doc)
    if sch.warnings:
        print(f"  [WARN] {out_path.name}: schematic warnings: {sch.warnings}")

    # 1. Precompile all TeX blocks
    for card in doc.get("symbolicCards", []):
        if card.get("analysisType") == "tex_block":
            res = render_tex_to_svg(
                card["texCode"],
                fg_hex=DEFAULT_FG_HEX,
                mode="auto",
                preamble=card.get("texPreamble", "") if card.get("texAdvancedMode") else "",
            )
            if not res.get("ok") or not res.get("svg"):
                raise RuntimeError(
                    f"TeX compilation failed for {out_path.name} / {card['id']}: {res.get('error')}"
                )
            card["cachedSvgZ"] = qcompress_b64(res["svg"])
            card["cachedSvgHash"] = card_source_hash(card)

    # 2. If Lcapy tutorial, run Lcapy script and populate all live cards + cachedSvgZ!
    engine = doc.get("simulationEngine", "ngspice")
    if engine == "lcapy":
        built = build_lcapy_script(sch)
        targets = []
        for card in doc.get("symbolicCards", []):
            atype = card.get("analysisType", "")
            if atype == "live_show":
                targets.append({"id": card["id"], "mode": "show", "target": card.get("targetFilter", "")})
            elif atype == "live_draw":
                targets.append({"id": card["id"], "mode": "draw", "target": card.get("targetFilter", "")})
            elif atype == "live_vars":
                targets.append({"id": card["id"], "mode": "variables", "variables": card.get("variablesText", "")})

        run = run_lcapy_script(
            built["script"],
            schematic=sch,
            fg_hex=DEFAULT_FG_HEX,
            render_svg=True,
            display_targets=targets,
        )
        if not run.get("ok"):
            raise RuntimeError(f"Lcapy failed for {out_path.name}: {run.get('error')}")
        updates = {u["id"]: u for u in run.get("display_updates", [])}
        for card in doc.get("symbolicCards", []):
            cid = card["id"]
            if cid in updates:
                u = updates[cid]
                if not u.get("ok") or not u.get("svg"):
                    raise RuntimeError(
                        f"Lcapy live card '{cid}' failed in {out_path.name}: {u.get('error')}"
                    )
                card["summaryText"] = u.get("summary_text", "")
                card["latex"] = u.get("latex", "")
                card["cachedSvgZ"] = qcompress_b64(u["svg"])
                card["cachedSvgHash"] = card_source_hash(card)
    else:
        # Verify NGSpice executes the netlist cleanly when ngspice is available
        ngspice = (
            shutil.which("ngspice_con") or shutil.which("ngspice")
            if os.name == "nt"
            else shutil.which("ngspice") or shutil.which("ngspice_con")
        )
        if ngspice:
            netlist_text = generate_spice_netlist(doc)
            with tempfile.TemporaryDirectory(prefix="qucsse_tut_ng_") as tmp:
                cir = Path(tmp) / "test.cir"
                raw = Path(tmp) / "test.raw"
                cir.write_text(netlist_text, encoding="utf-8")
                run_kwargs: Dict[str, Any] = {
                    "capture_output": True,
                    "text": True,
                    "encoding": "utf-8",
                    "errors": "replace",
                    "timeout": 15,
                    "check": False,
                }
                if os.name == "nt":
                    run_kwargs["creationflags"] = getattr(subprocess, "CREATE_NO_WINDOW", 0)
                proc = subprocess.run([ngspice, "-b", "-r", str(raw), str(cir)], **run_kwargs)
                if proc.returncode != 0 or not raw.exists() or raw.stat().st_size == 0:
                    raise RuntimeError(
                        f"NGSpice verification failed for {out_path.name}:\n{proc.stdout}\n{proc.stderr}"
                    )

    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(doc, indent=4, ensure_ascii=False) + "\n", encoding="utf-8")
    size_kb = out_path.stat().st_size / 1024.0
    print(f"  [OK] {out_path.relative_to(REPO_ROOT)} ({size_kb:.1f} KB, engine={engine})")


def main() -> int:
    builders = [
        ("01_welcome_setup.qse.json", build_tutorial_01),
        ("02_ngspice_rc_filter.qse.json", build_tutorial_02),
        ("03_ngspice_impedance_calc.qse.json", build_tutorial_03),
        ("04_lcapy_impedance_diagrams.qse.json", build_tutorial_04),
        ("05_lcapy_transfer_thevenin.qse.json", build_tutorial_05),
    ]

    langs = ("en",) if "--en-only" in sys.argv else ("es", "en")
    for lang in langs:
        print(f"Building {lang.upper()} tutorials...")
        for fname, fn in builders:
            doc = fn(lang)
            out_path = REPO_ROOT / "examples" / "tutorials" / lang / fname
            precompile_and_verify_tutorial(doc, out_path)

    print("Tutorials built and verified successfully!")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
