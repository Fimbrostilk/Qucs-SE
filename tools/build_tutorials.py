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
    width: float | None = None,
    height: float | None = None,
) -> Dict[str, Any]:
    preamble = "\\usepackage{amsmath,amssymb}\n"
    if lang == "es":
        preamble += "\\usepackage[spanish, es-nodecimaldot, shorthands=off]{babel}\n"
    wrapped = f"\\begin{{minipage}}{{{width_cm}cm}}\n\\small\n{tex_body.strip()}\n\\end{{minipage}}"
    card: Dict[str, Any] = {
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
    if width is not None and height is not None:
        card["width"] = width
        card["height"] = height
    return card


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
    width: float | None = None,
    height: float | None = None,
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
    if width is not None and height is not None:
        card["width"] = width
        card["height"] = height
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
Este bloque fue escrito con \LaTeX{} y trae su SVG precompilado, por lo que puedes leer este tutorial sin tener \texttt{MiKTeX}, \texttt{TeX Live} ni \texttt{Python} instalados.\\[4pt]
\textbf{Filosofía KISS:} en la paleta solo necesitas \texttt{SPICE Code Block} (o \texttt{Lcapy Script}) y \texttt{Results Display}.\\[3pt]
\textbf{Atajos esenciales:}\\
$\bullet$ \texttt{W}: cable \quad $\bullet$ \texttt{G}: tierra (\texttt{Ground}) \quad $\bullet$ \texttt{L}: nodo\\
$\bullet$ \texttt{R} / \texttt{M}: rotar / espejo \quad $\bullet$ \texttt{K}: mover texto\\
$\bullet$ \texttt{P}: sonda \quad $\bullet$ \texttt{F5}: simular \quad $\bullet$ \texttt{Esc}: seleccionar"""
        if es
        else r"""\textbf{Welcome to Qucs-SE} (Qucs-S Evolution).\\
This card was typeset with \LaTeX{} and embeds its precompiled SVG, so you can read this guide right away without \texttt{MiKTeX}, \texttt{TeX Live}, or \texttt{Python} installed.\\[4pt]
\textbf{KISS workflow:} the Simulation palette keeps only \texttt{SPICE Code Block} (or \texttt{Lcapy Script}) and \texttt{Results Display}.\\[3pt]
\textbf{Essential shortcuts:}\\
$\bullet$ \texttt{W}: wire \quad $\bullet$ \texttt{G}: ground (\texttt{0}) \quad $\bullet$ \texttt{L}: net label\\
$\bullet$ \texttt{R} / \texttt{M}: rotate / mirror \quad $\bullet$ \texttt{K}: move label\\
$\bullet$ \texttt{P}: probe \quad $\bullet$ \texttt{F5}: simulate \quad $\bullet$ \texttt{Esc}: select"""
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
        r"""\textbf{Prueba rápida (Divisor de tensión):}\\
Con \textbf{NGSpice} seleccionado en la barra superior, presiona \texttt{F5}. La tensión esperada en el nodo \texttt{out} es:
\[
V_{\mathrm{out}} = V_1 \cdot \frac{R_2}{R_1 + R_2} = 10 \cdot \frac{1\,\mathrm{k}\Omega}{2\,\mathrm{k}\Omega} = 5\,\mathrm{V}
\]
Verifica el resultado en el bloque \texttt{Results Display} (arrastrable desde su esquina inferior derecha) o en \texttt{View $\rightarrow$ Output}."""
        if es
        else r"""\textbf{Quick Test (Voltage Divider):}\\
With \textbf{NGSpice} selected in the toolbar, press \texttt{F5}. The expected voltage at node \texttt{out} is:
\[
V_{\mathrm{out}} = V_1 \cdot \frac{R_2}{R_1 + R_2} = 10 \cdot \frac{1\,\mathrm{k}\Omega}{2\,\mathrm{k}\Omega} = 5\,\mathrm{V}
\]
Check the result in the resizable \texttt{Results Display} card or in \texttt{View $\rightarrow$ Output}."""
    )

    return {
        "schemaVersion": 1,
        "title": title,
        "gridStep": 20,
        "simulationEngine": "ngspice",
        "components": [
            make_comp("comp-v1", "V1", "circuitikz:vsource", -360, -200, "DC 10", 0, False, (-75, 10)),
            make_comp("comp-r1", "R1", "circuitikz:R", -300, -260, "1k", 0, False, (0, -15)),
            make_comp("comp-r2", "R2", "circuitikz:R", -240, -200, "1k", 90, False, (-7.4, 0)),
            make_comp("comp-g1", "GND1", "circuitikz:ground", -360, -140, "", 0, False, None, False, False),
            make_comp("comp-g2", "GND2", "circuitikz:ground", -240, -140, "", 0, False, None, False, False),
        ],
        "wires": [
            make_wire("w1", -360, -240, -360, -260),
            make_wire("w2", -360, -260, -340, -260),
            make_wire("w3", -260, -260, -240, -260),
            make_wire("w4", -240, -260, -240, -240),
            make_wire("w5", -360, -160, -360, -140),
            make_wire("w6", -240, -160, -240, -140),
        ],
        "labels": [
            make_label("lbl-in", "in", -360, -260, -24, -18),
            make_label("lbl-out", "out", -240, -260, 24, -18),
        ],
        "codeBlocks": [
            make_code_block(
                "code-op",
                "Operating Point" if not es else "Punto de Operación",
                "spice_code",
                ".op",
                -520,
                -80,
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
                    -80,
                    variables_text="v(out)\nv(in)",
                    complex_format="rect",
                    precision=4,
                ),
                "summaryText": "v(out) = 5 V\nv(in) = 10 V",
            },
            make_tex_card(
                "tex-welcome",
                "1. Bienvenida" if es else "1. Welcome",
                tex_welcome,
                20,
                -280,
                lang,
                9.8,
                width=560,
                height=280,
            ),
            make_tex_card(
                "tex-setup",
                "2. Configuración" if es else "2. Tool Setup",
                tex_setup,
                20,
                20,
                lang,
                9.8,
                width=560,
                height=260,
            ),
            make_tex_card(
                "tex-try",
                "3. Prueba rápida" if es else "3. Quick Test",
                tex_try,
                -560,
                40,
                lang,
                9.8,
                width=560,
                height=240,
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
        r"""\textbf{Flujo manual de simulación y gráficas:}\\
1. Presiona \texttt{F5} con \textbf{NGSpice}: la gráfica embebida se actualiza al instante (\texttt{Plot Workspace} es 100\% manual y no se abre solo).\\
2. Abre \texttt{View $\rightarrow$ Plot Workspace}, pulsa \texttt{+ Plot} (y \texttt{+ Pane} para apilar análisis con eje X independiente) y haz doble clic en cualquier vector (clic derecho para \texttt{dB}/\texttt{phase}).\\
3. Usa \texttt{+ Marker} para fijar marcadores persistentes (también arrastrables en gráficas embebidas) y \texttt{P} (\textbf{Probe}) para sondar nodos cuando haya una pestaña abierta."""
        if es
        else r"""\textbf{Manual simulation \& plotting workflow:}\\
1. Press \texttt{F5} with \textbf{NGSpice}: the embedded plot refreshes immediately (\texttt{Plot Workspace} stays 100\% manual and never auto-opens).\\
2. Open \texttt{View $\rightarrow$ Plot Workspace}, click \texttt{+ Plot} (and \texttt{+ Pane} to stack panes with independent X axes), then double-click any vector (right-click for \texttt{dB}/\texttt{phase}).\\
3. Use \texttt{+ Marker} for persistent curve callouts (also draggable on embedded plots) and \texttt{P} (\textbf{Probe}) to add nodes to an open plot tab."""
    )

    tran_figure = {
        "id": "fig-rc-tran-ac",
        "title": "Filtro RC — Transitorio y AC" if es else "RC Filter — Transient & AC",
        "sourcePlotName": "Transient Analysis",
        "plotType": "cartesian",
        "xExpression": "",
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
                "title": "Respuesta Transitoria (1 kHz)" if es else "Transient Response (1 kHz)",
                "sourcePlotName": "Transient Analysis",
                "xExpression": "",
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
            },
            {
                "title": "Respuesta en Frecuencia (AC)" if es else "Frequency Response (AC)",
                "sourcePlotName": "AC Analysis",
                "xExpression": "",
                "xAxis": {
                    "label": "frequency",
                    "unit": "Hz",
                    "logScale": True,
                    "autoRange": True,
                    "minVal": 10.0,
                    "maxVal": 100000.0,
                    "showMajorGrid": True,
                    "showMinorGrid": True,
                },
                "showLegend": True,
                "yAxis": {
                    "label": "Gain",
                    "unit": "dB",
                    "logScale": False,
                    "autoRange": True,
                    "minVal": -40.0,
                    "maxVal": 5.0,
                    "showMajorGrid": True,
                    "showMinorGrid": True,
                },
                "traces": [
                    {
                        "id": "tr-ac-db",
                        "expression": "dB(v(out))",
                        "label": "dB(v(out))",
                        "color": "#ff80ed99",
                        "lineWidth": 2.0,
                        "lineStyle": 0,
                        "markerStyle": 0,
                        "visible": True,
                    },
                ],
            },
        ],
        "markers": [
            {
                "id": "mk-fc",
                "paneIndex": 1,
                "traceIndex": 0,
                "xValue": 1591.55,
                "offsetX": -145.0,
                "offsetY": 43.0,
                "customLabel": "fc (-3 dB)",
            }
        ],
    }

    return {
        "schemaVersion": 1,
        "title": title,
        "gridStep": 20,
        "simulationEngine": "ngspice",
        "components": [
            make_comp("comp-v1", "V1", "circuitikz:vsource", -240, -40, "DC 0 AC 1 SIN(0 5 1k)", 0, False, (-130, 5)),
            make_comp("comp-r1", "R1", "circuitikz:R", -180, -100, "1k", 0, False, (0, -18)),
            make_comp("comp-c1", "C1", "circuitikz:C", -120, -40, "100n", 90, False, (-5.8, 0)),
            make_comp("comp-g1", "GND1", "circuitikz:ground", -240, 20, "", 0, False, None, False, False),
            make_comp("comp-g2", "GND2", "circuitikz:ground", -120, 20, "", 0, False, None, False, False),
        ],
        "wires": [
            make_wire("w1", -240, -80, -240, -100),
            make_wire("w2", -240, -100, -220, -100),
            make_wire("w3", -140, -100, -120, -100),
            make_wire("w4", -120, -100, -120, -80),
            make_wire("w5", -240, 0, -240, 20),
            make_wire("w6", -120, 0, -120, 20),
        ],
        "labels": [
            make_label("lbl-in", "in", -240, -100, -24, -18),
            make_label("lbl-out", "out", -120, -100, 24, -18),
        ],
        "codeBlocks": [
            make_code_block(
                "code-sim",
                "Simulaciones" if es else "Simulations",
                "spice_code",
                ".tran 5u 3m\n.ac dec 20 10 100k",
                -280,
                -240,
                0,
            )
        ],
        "embeddedPlots": [
            {
                "id": "eplot-tran",
                "x": 0,
                "y": -80,
                "width": 440.0,
                "height": 340.0,
                "figure": tran_figure,
            }
        ],
        "symbolicCards": [
            make_tex_card(
                "tex-theory",
                "Teoría — Filtro RC" if es else "Theory — RC Filter",
                tex_theory,
                0,
                -240,
                lang,
                10.0,
            ),
            make_tex_card(
                "tex-steps",
                "Pasos — Simular" if es else "Steps — Simulate",
                tex_steps,
                -340,
                80,
                lang,
                8.4,
                width=310,
                height=180,
            ),
        ],
    }


# =============================================================================
# Tutorial 03: NGSpice Calculations — Complex Impedance & .control Results
# =============================================================================
def build_tutorial_03(lang: str) -> Dict[str, Any]:
    es = lang == "es"
    title = (
        "03 — NGSpice: Cálculos e Impedancia"
        if es
        else "03 — NGSpice: Calculations & Impedance"
    )
    tex_theory = (
        r"""\textbf{Medición de Impedancia Compleja en AC ($f = 5\,\mathrm{kHz}$):}\\
La resistencia derivadora $R_3 = 100\,\Omega$ permite medir la corriente total del circuito a partir del nodo \texttt{ch2}:
\[
I_{\mathrm{tot}} = \frac{V_{\mathrm{ch2}}}{R_3}, \qquad Z_{\mathrm{eq}} = \frac{V_{\mathrm{ch1}} - V_{\mathrm{ch2}}}{I_{\mathrm{tot}}}
\]
Calcula las variables directamente en un bloque \textbf{SPICE Code} (\texttt{.control}/\texttt{let}/\texttt{print}) y muéstralas con \textbf{Results Display} (\texttt{Variables} o \texttt{Raw Output}) al presionar \texttt{F5}."""
        if es
        else r"""\textbf{AC Complex Impedance Measurement ($f = 5\,\mathrm{kHz}$):}\\
The shunt resistor $R_3 = 100\,\Omega$ senses total circuit current from node \texttt{ch2}:
\[
I_{\mathrm{tot}} = \frac{V_{\mathrm{ch2}}}{R_3}, \qquad Z_{\mathrm{eq}} = \frac{V_{\mathrm{ch1}} - V_{\mathrm{ch2}}}{I_{\mathrm{tot}}}
\]
Compute variables directly inside a native \textbf{SPICE Code} block (\texttt{.control}/\texttt{let}/\texttt{print}) and display them in \textbf{Results Display} (\texttt{Variables} or \texttt{Raw Output}) on \texttt{F5}."""
    )

    return {
        "schemaVersion": 1,
        "title": title,
        "gridStep": 20,
        "simulationEngine": "ngspice",
        "components": [
            make_comp("comp-v1", "V1", "circuitikz:vsource", -260, -120, "DC 0 AC 2.5 SIN(0 2.5 5k)", 0, False, (-145, 10)),
            make_comp("comp-r1", "R1", "circuitikz:R", -140, -160, "4.7k", 90, False, (-7.4, 0)),
            make_comp("comp-c1", "C1", "circuitikz:C", -140, -60, "0.1u", 90, False, (-0.8, 0)),
            make_comp("comp-r2", "R2", "circuitikz:R", -40, -160, "2.2k", 90, False, (-2.4, 0)),
            make_comp("comp-c2", "C2", "circuitikz:C", -40, -60, "0.01u", 90, False, (-0.8, 0)),
            make_comp("comp-r3", "R3", "circuitikz:R", -200, 0, "100", 0, False, (0, -18)),
            make_comp("comp-g1", "GND1", "circuitikz:ground", -260, 20, "", 0, False, None, False, False),
        ],
        "wires": [
            # Top rail from V1+ to R1 and R2
            make_wire("w1", -260, -160, -260, -220),
            make_wire("w2", -260, -220, -40, -220),
            make_wire("w3", -140, -220, -140, -200),
            make_wire("w4", -40, -220, -40, -200),
            # Series connections R1-C1 and R2-C2
            make_wire("w5", -140, -120, -140, -100),
            make_wire("w6", -40, -120, -40, -100),
            # Bottom rail joining C1, C2 -> ch2 -> R3 -> GND
            make_wire("w7", -140, -20, -140, 0),
            make_wire("w8", -40, -20, -40, 0),
            make_wire("w9", -160, 0, -40, 0),
            make_wire("w10", -260, -80, -260, 0),
            make_wire("w11", -260, 0, -240, 0),
            make_wire("w12", -260, 0, -260, 20),
        ],
        "labels": [
            make_label("lbl-ch1", "ch1", -260, -220, -24, -18),
            make_label("lbl-ch2", "ch2", -140, 0, 18, 22),
        ],
        "codeBlocks": [
            make_code_block(
                "code-sim",
                "Control NGSpice e Impedancia" if es else "NGSpice Control & Impedance",
                "spice_code",
                ".control\nac lin 1 5k 5k\nlet i_tot = v(ch2) / 100\nlet z_eq = (v(ch1) - v(ch2)) / i_tot\nprint i_tot z_eq\nwrite qucsse_sim.raw\n\nset appendwrite\ntran 1u 600u\nwrite qucsse_sim.raw\n.endc",
                60,
                -240,
                0,
            ),
        ],
        "symbolicCards": [
            {
                **make_live_card(
                    "live-imp",
                    "Impedancia a 5 kHz (F5)" if es else "Impedance @ 5 kHz (F5)",
                    "live_vars",
                    60,
                    20,
                    variables_text="i_tot\nz_eq",
                    complex_format="both",
                    precision=4,
                    width=340,
                    height=100,
                ),
                "summaryText": "i_tot = 1.024m ∠ 31.06°  (877.4u + j528.5u)\nz_eq = 2.356k ∠ -32.32°  (1.991k - j1.259k)",
            },
            {
                **make_live_card(
                    "live-raw-imp",
                    "Salida Cruda NGSpice (F5)" if es else "Raw NGSpice Output (F5)",
                    "live_raw",
                    60,
                    140,
                    target_filter="z_eq",
                    width=340,
                    height=80,
                ),
                "summaryText": "z_eq = 1.990816e+03,-1.25945e+03",
            },
            make_tex_card(
                "tex-imp",
                "Cálculos e Impedancia" if es else "Calculations & Impedance",
                tex_theory,
                -320,
                80,
                lang,
                9.2,
                width=340,
                height=160,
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
        "# cct usa los valores exactos; cct_sym usa símbolos (R1, L1, C1).\n"
        "# En View -> Netlist & Editor puedes ver el script completo.\n"
        "Z_sym = cct_sym.impedance('a1', 'b1')(s).simplify()\n"
        "Z_num = cct.impedance('a1', 'b1')(s).simplify()\n"
        "show('Z_sym(s)', Z_sym)\n"
        "show('Z_num(s)', Z_num)\n"
        "draw('s-Domain Model', cct_sym.s_model())"
        if es
        else "# cct uses exact values; cct_sym uses symbolic names (R1, L1, C1).\n"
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
2. Escribe consultas Python en un bloque \textbf{Lcapy Script} usando \texttt{cct} (valores exactos/fracciones) o \texttt{cct\_sym} (simbólico).\\
3. Coloca bloques \textbf{Results Display} en modo \texttt{Lcapy show()}, \texttt{Lcapy draw()} o \texttt{Raw Output}: se actualizan al presionar \texttt{F5} y se redimensionan desde la esquina inferior derecha.\\[4pt]
\textbf{Tip:} En \texttt{View $\rightarrow$ Output $\rightarrow$ Python Variables} puedes inspeccionar todas las variables del intérprete."""
        if es
        else r"""\textbf{Lcapy Symbolic Engine in Qucs-SE:}\\
1. Select \textbf{Lcapy (Symbolic)} in the toolbar engine selector.\\
2. Write Python queries inside a \textbf{Lcapy Script} block using \texttt{cct} (exact numeric/fraction values) or \texttt{cct\_sym} (purely symbolic).\\
3. Place \textbf{Results Display} cards in \texttt{Lcapy show()}, \texttt{Lcapy draw()}, or \texttt{Raw Output} mode: they refresh on \texttt{F5} and resize from the bottom-right grip.\\[4pt]
\textbf{Tip:} Inspect all live Python variables in \texttt{View $\rightarrow$ Output $\rightarrow$ Python Variables}."""
    )

    return {
        "schemaVersion": 1,
        "title": title,
        "gridStep": 20,
        "simulationEngine": "lcapy",
        "components": [
            make_comp("comp-r1", "R1", "circuitikz:R", -140, -100, "1k", 0, False, (0, -18)),
            make_comp("comp-l1", "L1", "circuitikz:L", -40, -100, "1m", 0, False, (0, -15)),
            make_comp("comp-c1", "C1", "circuitikz:C", 60, -100, "1m", 0, False, (0, -22)),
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
                    "cwd": tmp,
                    "capture_output": True,
                    "text": True,
                    "encoding": "utf-8",
                    "errors": "replace",
                    "timeout": 15,
                    "check": False,
                }
                if os.name == "nt":
                    run_kwargs["creationflags"] = getattr(subprocess, "CREATE_NO_WINDOW", 0)
                has_control = ".control" in netlist_text.lower()
                cmd = [ngspice, "-b", str(cir)] if has_control else [ngspice, "-b", "-r", str(raw), str(cir)]
                proc = subprocess.run(cmd, **run_kwargs)
                raw_candidates = [raw, Path(tmp) / "qucsse_sim.raw"]
                has_raw = any(p.exists() and p.stat().st_size > 0 for p in raw_candidates)
                if proc.returncode != 0 or not has_raw:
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
