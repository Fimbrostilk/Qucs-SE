"""Stateful Jupyter-compatible execution kernel for Qucs-SE's native Qt Notebook."""

from __future__ import annotations

import ast
import base64
import contextlib
import copy
import io
import os
import re
import shutil
import subprocess
import sys
import tempfile
import traceback
import warnings
from pathlib import Path
from typing import Any, Callable, Dict, List, Optional, Sequence

from .lcapy_bridge import render_tex_to_svg, to_lcapy_netlist
from .raw_parser import RawDataset, RawPlot, load_raw
from .schematic import Schematic

StreamCallback = Callable[[str, str], None]

_PLACEHOLDER_RE = re.compile(r"\{([^}]+)\}")
_MODEL_DECL_RE = re.compile(r"^\s*\.(model|subckt)\s+(\S+)", re.IGNORECASE | re.MULTILINE)
_ANALYSIS_DIRECTIVE_RE = re.compile(
    r"^\s*\.(?:ac|tran|dc|op|noise|tf|pz|sens|disto|four|meas|measure|print|plot)\b",
    re.IGNORECASE,
)
_MEAS_LINE_RE = re.compile(
    r"^\s*([A-Za-z_][A-Za-z0-9_]*)\s*=\s*"
    r"([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?)(?:\s|$)"
)
_MEAS_IGNORED_KEYS = {
    "temper",
    "tnom",
    "total",
    "cpu",
    "step",
    "index",
    "no",
    "circuit",
    "date",
    "doing",
    "reference",
}


def strip_math_delimiters(latex_str: str) -> str:
    """Strip outer $$...$$ or $...$ math delimiters from a LaTeX expression."""
    clean = (latex_str or "").strip()
    if clean.startswith("$$") and clean.endswith("$$") and len(clean) >= 4:
        return clean[2:-2].strip()
    if clean.startswith("$") and clean.endswith("$") and len(clean) >= 2:
        return clean[1:-1].strip()
    return clean


def parse_ngspice_measurements(log_text: str) -> Dict[str, float]:
    """Extract numeric .meas results from NGSpice batch stdout/stderr output."""
    measurements: Dict[str, float] = {}
    if not log_text:
        return measurements
    for raw_line in log_text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith("*") or line.startswith("Error") or line.startswith("Warning"):
            continue
        m = _MEAS_LINE_RE.match(line)
        if not m:
            continue
        key = m.group(1)
        if key.lower() in _MEAS_IGNORED_KEYS:
            continue
        try:
            measurements[key] = float(m.group(2))
        except ValueError:
            continue
    return measurements


class SimDatasetProxy:
    """Ergonomic wrapper around a parsed NGSpice RawDataset for Notebook cells."""

    def __init__(
        self,
        dataset: RawDataset,
        log_output: str = "",
        measurements: Optional[Dict[str, float]] = None,
    ) -> None:
        self._dataset = dataset
        self.log = log_output
        self.measurements: Dict[str, float] = (
            dict(measurements) if measurements is not None else parse_ngspice_measurements(log_output)
        )

    @property
    def plots(self) -> List[RawPlot]:
        return self._dataset.plots

    @property
    def ac(self) -> Optional[RawPlot]:
        return self._dataset.ac

    @property
    def tran(self) -> Optional[RawPlot]:
        return self._dataset.tran

    @property
    def dc(self) -> Optional[RawPlot]:
        return self._dataset.dc

    @property
    def op(self) -> Optional[RawPlot]:
        return self._dataset.op

    @property
    def freq(self) -> Any:
        p = self.ac
        return p.x if p is not None else None

    @property
    def time(self) -> Any:
        p = self.tran
        return p.x if p is not None else None

    def __len__(self) -> int:
        return len(self._dataset)

    def __getitem__(self, key: int | str) -> RawPlot:
        return self._dataset[key]

    def __repr__(self) -> str:
        if not self.plots:
            return "SimDatasetProxy(empty)"
        summary = ", ".join(
            f"{p.plot_name} ({len(p.variable_names)} vars)" for p in self.plots
        )
        return f"SimDatasetProxy([{summary}])"


class _LazyLcapyProxy:
    """Defers importing Lcapy/SymPy until a notebook cell actually accesses cct / cct_sym."""

    def __init__(self, builder: Callable[[], Any]) -> None:
        object.__setattr__(self, "_builder", builder)
        object.__setattr__(self, "_target", None)

    def _resolve(self) -> Any:
        target = object.__getattribute__(self, "_target")
        if target is None:
            target = object.__getattribute__(self, "_builder")()
            object.__setattr__(self, "_target", target)
        return target

    def __getattr__(self, name: str) -> Any:
        return getattr(self._resolve(), name)

    def __getitem__(self, key: Any) -> Any:
        return self._resolve()[key]

    def __call__(self, *args: Any, **kwargs: Any) -> Any:
        return self._resolve()(*args, **kwargs)

    def __repr__(self) -> str:
        return repr(self._resolve())

    def __str__(self) -> str:
        return str(self._resolve())


def _find_ngspice_executable(override_path: str = "") -> Optional[str]:
    if override_path:
        p = Path(override_path)
        if p.is_file():
            return str(p)
        if p.is_dir():
            for name in ("ngspice_con.exe", "ngspice_con", "ngspice.exe", "ngspice"):
                cand = p / name
                if cand.is_file():
                    return str(cand)
    candidates = ["ngspice_con", "ngspice"] if os.name == "nt" else ["ngspice", "ngspice_con"]
    for name in candidates:
        found = shutil.which(name)
        if found:
            return found
    return None


def _apply_overrides_to_schematic_dict(
    schematic_dict: Dict[str, Any],
    overrides: Optional[Dict[str, Any]],
) -> Dict[str, Any]:
    cloned = copy.deepcopy(schematic_dict)
    if not overrides:
        return cloned
    comps = cloned.get("components") or []
    for raw_key, raw_val in overrides.items():
        key = str(raw_key).strip()
        if not key:
            continue
        if "." in key:
            desig, param_name = key.split(".", 1)
        else:
            desig, param_name = key, "value"
        val_str = str(raw_val)
        matched = False
        for comp in comps:
            if str(comp.get("designator", "")).strip().lower() == desig.lower():
                params = comp.setdefault("parameters", {})
                params[param_name] = val_str
                matched = True
        if not matched:
            warnings.warn(
                f"Component '{desig}' not found in active schematic (override ignored).",
                UserWarning,
                stacklevel=3,
            )
    return cloned


def _filter_non_analysis_spice_lines(code: str) -> List[str]:
    """Keep .model/.subckt/.param/.include/.lib/etc. lines while stripping analysis commands & .end."""
    kept: List[str] = []
    for ln in code.splitlines():
        st = ln.strip()
        if not st or st.lower() == ".end":
            continue
        if _ANALYSIS_DIRECTIVE_RE.match(st):
            continue
        kept.append(ln)
    return kept


def generate_spice_netlist(
    schematic_dict: Dict[str, Any],
    symbol_paths: Optional[Sequence[str | Path]] = None,
    overrides: Optional[Dict[str, Any]] = None,
    directives: Optional[Sequence[str] | str] = None,
) -> str:
    """Generate an NGSpice netlist directly from a Qucs-SE schematic dict + optional overrides."""
    modified = _apply_overrides_to_schematic_dict(schematic_dict, overrides)
    sch = Schematic.from_dict(modified, symbol_paths=symbol_paths)

    lines: List[str] = [f"* {sch.title} (generated by Qucs-SE Notebook)", ""]

    header_blocks: List[Dict[str, Any]] = []
    footer_blocks: List[Dict[str, Any]] = []
    for cb in sch.code_blocks:
        if not cb.get("enabled", True):
            continue
        kind = str(cb.get("kind", "spice_code")).strip().lower()
        if kind in ("equations", "lcapy_code"):
            continue
        placement = str(cb.get("placement", "footer")).strip().lower()
        if placement == "header":
            header_blocks.append(cb)
        else:
            footer_blocks.append(cb)
    header_blocks.sort(key=lambda b: int(b.get("order", 0)))
    footer_blocks.sort(key=lambda b: int(b.get("order", 0)))

    user_spice_parts: List[str] = list(sch.directives)
    for b in header_blocks + footer_blocks:
        user_spice_parts.append(str(b.get("code", "")))
    if isinstance(directives, str):
        user_spice_parts.append(directives)
    elif directives:
        user_spice_parts.extend(str(d) for d in directives)
    all_user_spice = "\n".join(user_spice_parts)

    user_defined_models = {
        f"{m.group(1).lower()}:{m.group(2).lower()}"
        for m in _MODEL_DECL_RE.finditer(all_user_spice)
    }

    def emit_blocks(blocks: List[Dict[str, Any]], strip_analyses: bool = False) -> None:
        for b in blocks:
            code = str(b.get("code", "")).strip()
            if not code:
                continue
            block_lines = (
                _filter_non_analysis_spice_lines(code)
                if strip_analyses
                else [ln for ln in code.splitlines() if ln.strip().lower() != ".end"]
            )
            if not block_lines:
                continue
            title = str(b.get("title", "")).strip()
            if title:
                lines.append(f"* [{title}]")
            lines.extend(block_lines)
            lines.append("")

    if header_blocks:
        emit_blocks(header_blocks, strip_analyses=(directives is not None))

    auto_models: List[str] = []
    seen_auto_models: set[str] = set()

    for comp in sch.components:
        sym = comp.symbol
        if not sym or comp.is_ground or comp.is_power_rail:
            continue
        spice_meta = sym.get("spice") or {}
        tpl = str(spice_meta.get("template") or spice_meta.get("lineTemplate") or "").strip()
        if not tpl:
            continue

        default_params = spice_meta.get("defaultParams") or {}

        def _subst(m: re.Match[str]) -> str:
            token = m.group(1).strip()
            if token == "designator":
                return comp.designator
            if token.startswith("pin:") or token.startswith("pin."):
                pname = token[4:].strip()
                return comp.pin_nets.get(pname, "NC")
            if token.startswith("param:") or token.startswith("param."):
                key = token[6:].strip()
                val = comp.parameters.get(key)
                if val is None or val == "":
                    val = default_params.get(key, "")
                return str(val)
            val = comp.parameters.get(token)
            if val is not None and val != "":
                return str(val)
            if token in default_params:
                return str(default_params[token])
            if token in comp.pin_nets:
                return comp.pin_nets[token]
            return ""

        line = _PLACEHOLDER_RE.sub(_subst, tpl).strip()
        if line:
            lines.append(line)

        for model_block in spice_meta.get("defaultModels") or []:
            mb_str = str(model_block).strip()
            if not mb_str or mb_str in seen_auto_models:
                continue
            mm = _MODEL_DECL_RE.search(mb_str)
            if mm:
                mkey = f"{mm.group(1).lower()}:{mm.group(2).lower()}"
                if mkey in user_defined_models or mkey in seen_auto_models:
                    continue
                seen_auto_models.add(mkey)
            seen_auto_models.add(mb_str)
            auto_models.append(mb_str)

    if auto_models:
        lines.append("")
        lines.append("* Built-in default models/subcircuits")
        lines.extend(auto_models)

    lines.append("")
    if directives is not None:
        # Preserve non-analysis definitions (.model/.subckt/.param/.include) from footer blocks
        if footer_blocks:
            emit_blocks(footer_blocks, strip_analyses=True)
        for d in sch.directives:
            kept = _filter_non_analysis_spice_lines(str(d))
            lines.extend(kept)
        if isinstance(directives, str):
            lines.extend(ln for ln in directives.splitlines() if ln.strip().lower() != ".end")
        else:
            lines.extend(
                str(d) for d in directives if str(d).strip() and str(d).strip().lower() != ".end"
            )
    else:
        if footer_blocks:
            emit_blocks(footer_blocks, strip_analyses=False)
        for d in sch.directives:
            st = str(d).strip()
            if st and st.lower() != ".end":
                lines.append(st)

    lines.append(".end")
    return "\n".join(lines) + "\n"


class _StreamingWriter(io.TextIOBase):
    """Captures stdout/stderr into a buffer while emitting real-time stream callbacks."""

    def __init__(self, name: str, callback: Optional[StreamCallback]) -> None:
        self._name = name
        self._callback = callback
        self._chunks: List[str] = []

    def write(self, s: str) -> int:
        if not s:
            return 0
        self._chunks.append(s)
        if self._callback is not None:
            self._callback(self._name, s)
        return len(s)

    def flush(self) -> None:
        return None

    def getvalue(self) -> str:
        return "".join(self._chunks)


class NotebookKernel:
    """Persistent notebook execution kernel with rich MIME outputs and live Qucs-SE bindings."""

    def __init__(self) -> None:
        self.execution_count: int = 0
        self.namespace: Dict[str, Any] = {}
        self._schematic_dict: Optional[Dict[str, Any]] = None
        self._symbol_paths: List[str] = []
        warnings.filterwarnings(
            "ignore",
            message=r"Removing voltage source .* across input nodes",
            category=UserWarning,
        )
        self._raw_path: str = ""
        self._ngspice_path: str = ""
        self._fg_hex: Optional[str] = None
        self._cell_outputs: List[Dict[str, Any]] = []
        self._cell_canvas_actions: List[Dict[str, Any]] = []
        self.reset()

    def reset(self) -> None:
        self.execution_count = 0
        self.namespace = {
            "__name__": "__qucsse_notebook__",
            "display": self._builtin_display,
            "show": self._builtin_show,
            "run_sim": self._builtin_run_sim,
            "get_param": self._builtin_get_param,
            "set_param": self._builtin_set_param,
            "push_display": self._builtin_push_display,
            "push_table": self._builtin_push_table,
            "push_plot": self._builtin_push_plot,
        }
        self._inject_context()

    def sync_context(
        self,
        schematic: Optional[Dict[str, Any]] = None,
        symbol_paths: Optional[Sequence[str]] = None,
        raw_path: Optional[str] = None,
        ngspice_path: Optional[str] = None,
        fg_hex: Optional[str] = None,
    ) -> None:
        if schematic is not None:
            self._schematic_dict = schematic
        if symbol_paths is not None:
            self._symbol_paths = [str(p) for p in symbol_paths if p]
        if raw_path is not None:
            self._raw_path = str(raw_path or "")
        if ngspice_path is not None:
            self._ngspice_path = str(ngspice_path or "")
        if fg_hex is not None:
            self._fg_hex = fg_hex or None
        self._inject_context()

    def cached_context_kwargs(self) -> Dict[str, Any]:
        return {
            "schematic": self._schematic_dict,
            "symbol_paths": list(self._symbol_paths),
            "raw_path": self._raw_path,
            "ngspice_path": self._ngspice_path,
            "fg_hex": self._fg_hex,
        }

    def _inject_context(self) -> None:
        sch_obj: Optional[Schematic] = None
        if self._schematic_dict:
            try:
                sch_obj = Schematic.from_dict(
                    self._schematic_dict, symbol_paths=self._symbol_paths
                )
            except Exception:
                sch_obj = None
        self.namespace["sch"] = sch_obj

        sim_obj: Optional[SimDatasetProxy] = None
        if self._raw_path and Path(self._raw_path).is_file():
            try:
                sim_obj = SimDatasetProxy(load_raw(self._raw_path))
            except Exception:
                sim_obj = None
        self.namespace["sim"] = sim_obj

        def _make_lcapy(symbolic: bool) -> Any:
            if sch_obj is None:
                raise RuntimeError("No active schematic is linked to this notebook.")
            import lcapy  # type: ignore

            exp = to_lcapy_netlist(sch_obj, symbolic=symbolic, include_hints=False)
            return lcapy.Circuit(exp["netlist"])

        self.namespace["cct"] = _LazyLcapyProxy(lambda: _make_lcapy(False))
        self.namespace["cct_sym"] = _LazyLcapyProxy(lambda: _make_lcapy(True))

    # -------------------------------------------------------------------------
    # Injected notebook helpers
    # -------------------------------------------------------------------------
    def _format_object_to_mime(self, obj: Any, render_svg: bool = True) -> Dict[str, str]:
        data: Dict[str, str] = {}
        try:
            data["text/plain"] = repr(obj)
        except Exception:
            data["text/plain"] = str(obj)

        # Matplotlib Figure object directly passed to display()
        if hasattr(obj, "savefig") and hasattr(obj, "get_axes"):
            buf = io.BytesIO()
            obj.savefig(buf, format="png", dpi=130, bbox_inches="tight")
            data["image/png"] = base64.b64encode(buf.getvalue()).decode("ascii")
            return data

        if hasattr(obj, "_repr_svg_") and callable(obj._repr_svg_):
            try:
                svg = obj._repr_svg_()
                if isinstance(svg, str) and svg.strip():
                    data["image/svg+xml"] = svg
            except Exception:
                pass

        if hasattr(obj, "_repr_png_") and callable(obj._repr_png_):
            try:
                png = obj._repr_png_()
                if isinstance(png, (bytes, bytearray)) and png:
                    data["image/png"] = base64.b64encode(bytes(png)).decode("ascii")
                elif isinstance(png, str) and png.strip():
                    data["image/png"] = png.strip()
            except Exception:
                pass

        if hasattr(obj, "_repr_html_") and callable(obj._repr_html_):
            try:
                html = obj._repr_html_()
                if isinstance(html, str) and html.strip():
                    data["text/html"] = html
            except Exception:
                pass

        latex_str = ""
        if hasattr(obj, "_repr_latex_") and callable(obj._repr_latex_):
            try:
                raw = obj._repr_latex_()
                if isinstance(raw, str) and raw.strip():
                    latex_str = raw.strip()
            except Exception:
                pass
        elif hasattr(obj, "latex") and callable(obj.latex):
            try:
                raw = obj.latex()
                if isinstance(raw, str) and raw.strip():
                    latex_str = raw.strip()
            except Exception:
                pass

        if latex_str:
            data["text/latex"] = latex_str
            if render_svg and "image/svg+xml" not in data:
                svg = self._render_math_svg(strip_math_delimiters(latex_str))
                if svg:
                    data["image/svg+xml"] = svg

        return data

    def _render_math_svg(self, latex_expr: str) -> str:
        """Render math LaTeX to SVG via TeX if available, else Matplotlib mathtext."""
        clean = (latex_expr or "").strip()
        if not clean:
            return ""
        svg_res = render_tex_to_svg(clean, is_math=True, fg_hex=self._fg_hex)
        if svg_res.get("ok") and svg_res.get("svg"):
            return str(svg_res["svg"])

        try:
            os.environ.setdefault("MPLBACKEND", "Agg")
            from matplotlib.figure import Figure

            expr_mt = clean.replace(r"\displaystyle", "").strip()
            expr_mt = expr_mt.replace(r"\text{", r"\mathrm{")
            fg = self._fg_hex if self._fg_hex and self._fg_hex.startswith("#") else "#e8eef7"
            fig = Figure(figsize=(0.1, 0.1), dpi=130)
            fig.patch.set_alpha(0.0)
            fig.text(0.0, 0.0, f"${expr_mt}$", fontsize=13, color=fg)
            buf = io.StringIO()
            fig.savefig(buf, format="svg", transparent=True, bbox_inches="tight", pad_inches=0.06)
            svg = buf.getvalue()
            return svg if "<svg" in svg else ""
        except Exception:
            return ""

    def _builtin_display(self, *objs: Any) -> None:
        for obj in objs:
            if obj is None:
                continue
            mime = self._format_object_to_mime(obj)
            self._cell_outputs.append(
                {
                    "output_type": "display_data",
                    "data": mime,
                    "metadata": {},
                }
            )

    def _builtin_show(self, label: str, expr: Any = None) -> None:
        if expr is None:
            self._builtin_display(label)
            return
        mime = self._format_object_to_mime(expr, render_svg=False)
        latex_expr = mime.get("text/latex", "")
        if latex_expr:
            clean = strip_math_delimiters(latex_expr)
            combined = f"{label} = {clean}"
            mime["text/latex"] = f"$${combined}$$"
            svg = self._render_math_svg(combined)
            if svg:
                mime["image/svg+xml"] = svg
        mime["text/plain"] = f"{label} = {mime.get('text/plain', str(expr))}"
        self._cell_outputs.append(
            {
                "output_type": "display_data",
                "data": mime,
                "metadata": {},
            }
        )

    def _builtin_run_sim(
        self,
        overrides: Optional[Dict[str, Any]] = None,
        directives: Optional[Sequence[str] | str] = None,
        ngspice_path: Optional[str] = None,
        timeout: float = 30.0,
    ) -> SimDatasetProxy:
        if not self._schematic_dict:
            raise RuntimeError("No active schematic is available for run_sim().")
        exe = _find_ngspice_executable(ngspice_path or self._ngspice_path)
        if not exe:
            raise FileNotFoundError(
                "NGSpice executable (ngspice_con / ngspice) was not found in PATH or Preferences."
            )
        netlist = generate_spice_netlist(
            self._schematic_dict,
            symbol_paths=self._symbol_paths,
            overrides=overrides,
            directives=directives,
        )
        with tempfile.TemporaryDirectory(prefix="qucsse_nb_sim_") as tmp:
            cir_path = Path(tmp) / "qucsse_nb.cir"
            raw_path = Path(tmp) / "qucsse_nb.raw"
            cir_path.write_text(netlist, encoding="utf-8")
            run_kwargs: Dict[str, Any] = {
                "cwd": tmp,
                "capture_output": True,
                "text": True,
                "encoding": "utf-8",
                "errors": "replace",
                "timeout": timeout,
            }
            if os.name == "nt":
                run_kwargs["creationflags"] = getattr(subprocess, "CREATE_NO_WINDOW", 0)
            proc = subprocess.run(
                [exe, "-b", "-r", str(raw_path), str(cir_path)],
                **run_kwargs,
            )
            log_text = (proc.stdout or "") + ("\n" + proc.stderr if proc.stderr else "")
            if proc.returncode != 0:
                raise RuntimeError(
                    f"NGSpice exited with code {proc.returncode}:\n{log_text.strip()}"
                )
            if not raw_path.is_file() or raw_path.stat().st_size == 0:
                raise RuntimeError(
                    "NGSpice finished without producing a .raw file (check .tran / .ac / .dc directives)."
                )
            ds = load_raw(raw_path)
            return SimDatasetProxy(ds, log_output=log_text)

    def _builtin_get_param(self, designator: str, param: str = "value") -> str:
        """Read a component parameter (default 'value') from the active schematic (case-insensitive)."""
        desig = str(designator).strip()
        if not desig:
            raise ValueError("designator must be non-empty.")
        sch_obj = self.namespace.get("sch")
        if sch_obj is None:
            raise RuntimeError("No active schematic is linked to this notebook.")
        comp = sch_obj.component_by_designator(desig)
        if comp is None:
            raise KeyError(f"Component '{desig}' not found in active schematic.")
        param_name = str(param or "value").strip()
        if param_name.lower() == "value":
            return comp.value
        for k, v in comp.parameters.items():
            if k.lower() == param_name.lower():
                return v
        if comp.symbol:
            defaults = comp.symbol.get("spice", {}).get("defaultParams", {})
            for k, v in defaults.items():
                if str(k).lower() == param_name.lower():
                    return str(v)
        return ""

    def _builtin_set_param(
        self, designator: str, value: Any, param: str = "value"
    ) -> None:
        desig = str(designator).strip()
        if not desig:
            raise ValueError("designator must be non-empty.")
        val_str = str(value)
        param_name = str(param or "value").strip()
        if self._schematic_dict:
            comps = self._schematic_dict.get("components") or []
            if not any(
                str(c.get("designator", "")).strip().lower() == desig.lower() for c in comps
            ):
                warnings.warn(
                    f"Component '{desig}' not found in active schematic.",
                    UserWarning,
                    stacklevel=2,
                )
        self._cell_canvas_actions.append(
            {
                "action": "set_param",
                "designator": desig,
                "param": param_name,
                "value": val_str,
            }
        )
        if self._schematic_dict:
            self._schematic_dict = _apply_overrides_to_schematic_dict(
                self._schematic_dict, {f"{desig}.{param_name}": val_str}
            )
            self._inject_context()

    def _builtin_push_display(
        self, title: str, value: Any, latex: Optional[str] = None
    ) -> None:
        summary = value if isinstance(value, str) else str(value)
        latex_str = latex or ""
        svg_str = ""
        if not latex_str:
            if not isinstance(value, str):
                mime = self._format_object_to_mime(value, render_svg=True)
                latex_str = mime.get("text/latex", "")
                svg_str = mime.get("image/svg+xml", "")
                summary = mime.get("text/plain", summary)
        else:
            svg_str = self._render_math_svg(strip_math_delimiters(latex_str))
        self._cell_canvas_actions.append(
            {
                "action": "push_display",
                "title": str(title or "Notebook Result"),
                "summary": summary,
                "latex": latex_str,
                "svg": svg_str,
            }
        )

    def _builtin_push_table(self, title: str, rows: Sequence[Any]) -> None:
        norm_rows: List[Dict[str, str]] = []
        for r in rows:
            if isinstance(r, dict):
                norm_rows.append(
                    {
                        "label": str(r.get("label", "")),
                        "expression": str(r.get("expression", r.get("value", ""))),
                        "unit": str(r.get("unit", "")),
                    }
                )
            elif isinstance(r, (list, tuple)) and len(r) >= 2:
                norm_rows.append(
                    {
                        "label": str(r[0]),
                        "expression": str(r[1]),
                        "unit": str(r[2]) if len(r) >= 3 else "",
                    }
                )
        self._cell_canvas_actions.append(
            {
                "action": "push_table",
                "title": str(title or "Notebook Table"),
                "rows": norm_rows,
            }
        )

    def _render_simple_svg_plot(
        self,
        title: str,
        x_values: Sequence[float],
        series: Dict[str, Sequence[float]],
        x_label: str = "",
        y_label: str = "",
        log_x: bool = False,
    ) -> str:
        import math
        from xml.sax.saxutils import escape

        xs = [float(v) for v in x_values]
        if len(xs) < 2 or not series:
            return ""
        tx = [math.log10(max(v, 1e-30)) for v in xs] if log_x else xs
        x_min, x_max = min(tx), max(tx)
        if x_max <= x_min:
            x_max = x_min + 1.0

        all_y: List[float] = []
        clean_series: Dict[str, List[float]] = {}
        for name, vals in series.items():
            ys = [float(v) for v in vals[: len(xs)]]
            if len(ys) >= 2:
                clean_series[str(name)] = ys
                all_y.extend(ys)
        if not all_y:
            return ""
        y_min, y_max = min(all_y), max(all_y)
        if y_max <= y_min:
            y_min -= 1.0
            y_max += 1.0
        pad_y = (y_max - y_min) * 0.08
        y_min -= pad_y
        y_max += pad_y

        w, h = 460.0, 260.0
        ml, mr, mt, mb = 74.0, 16.0, 28.0, 36.0
        pw, ph = w - ml - mr, h - mt - mb
        fg = self._fg_hex or "#eff0f1"
        palette = ["#3daee9", "#2ecc71", "#f39c12", "#e74c3c", "#9b59b6", "#1abc9c"]

        def map_x(val: float) -> float:
            return ml + ((val - x_min) / (x_max - x_min)) * pw

        def map_y(val: float) -> float:
            return mt + ph - ((val - y_min) / (y_max - y_min)) * ph

        parts = [
            f"<svg xmlns='http://www.w3.org/2000/svg' width='{int(w)}' height='{int(h)}' "
            f"viewBox='0 0 {int(w)} {int(h)}'>",
            f"<rect x='{ml}' y='{mt}' width='{pw}' height='{ph}' fill='none' "
            f"stroke='{fg}' stroke-opacity='0.35' stroke-width='1'/>",
        ]
        for i in range(5):
            frac = i / 4.0
            gx = ml + frac * pw
            gy = mt + ph - frac * ph
            parts.append(
                f"<line x1='{gx:.1f}' y1='{mt}' x2='{gx:.1f}' y2='{mt+ph}' "
                f"stroke='{fg}' stroke-opacity='0.14' stroke-width='1'/>"
            )
            parts.append(
                f"<line x1='{ml}' y1='{gy:.1f}' x2='{ml+pw}' y2='{gy:.1f}' "
                f"stroke='{fg}' stroke-opacity='0.14' stroke-width='1'/>"
            )
            yv = y_min + frac * (y_max - y_min)
            xv_raw = x_min + frac * (x_max - x_min)
            xv = (10.0 ** xv_raw) if log_x else xv_raw
            parts.append(
                f"<text x='{ml-5:.1f}' y='{gy+3:.1f}' fill='{fg}' font-size='9' "
                f"text-anchor='end' opacity='0.8'>{yv:.3g}</text>"
            )
            parts.append(
                f"<text x='{gx:.1f}' y='{mt+ph+13:.1f}' fill='{fg}' font-size='9' "
                f"text-anchor='middle' opacity='0.8'>{xv:.3g}</text>"
            )

        if title:
            parts.append(
                f"<text x='{ml+pw/2:.1f}' y='17' fill='{fg}' font-size='11' "
                f"font-weight='bold' text-anchor='middle'>{escape(title)}</text>"
            )
        if x_label:
            parts.append(
                f"<text x='{ml+pw/2:.1f}' y='{h-5:.1f}' fill='{fg}' font-size='9.5' "
                f"text-anchor='middle'>{escape(x_label)}</text>"
            )
        if y_label:
            parts.append(
                f"<text x='13' y='{mt+ph/2:.1f}' fill='{fg}' font-size='9.5' "
                f"text-anchor='middle' transform='rotate(-90 13 {mt+ph/2:.1f})'>{escape(y_label)}</text>"
            )

        for idx, (name, ys) in enumerate(clean_series.items()):
            col = palette[idx % len(palette)]
            pts = " ".join(f"{map_x(tx[i]):.1f},{map_y(ys[i]):.1f}" for i in range(len(ys)))
            parts.append(
                f"<polyline fill='none' stroke='{col}' stroke-width='1.8' points='{pts}'/>"
            )
            ly = mt + 13 + idx * 13
            parts.append(
                f"<line x1='{ml+pw-86:.1f}' y1='{ly-3:.1f}' x2='{ml+pw-74:.1f}' y2='{ly-3:.1f}' "
                f"stroke='{col}' stroke-width='2'/>"
            )
            parts.append(
                f"<text x='{ml+pw-70:.1f}' y='{ly:.1f}' fill='{fg}' font-size='9'>{escape(name)}</text>"
            )

        parts.append("</svg>")
        return "".join(parts)

    def _export_matplotlib_svg_themed(self, fig: Any) -> str:
        """Render a Matplotlib figure to SVG with dark-theme adaptation when active."""
        fg = self._fg_hex or ""
        is_dark_fg = False
        if fg.startswith("#") and len(fg) == 7:
            try:
                r, g, b = int(fg[1:3], 16), int(fg[3:5], 16), int(fg[5:7], 16)
                is_dark_fg = (0.299 * r + 0.587 * g + 0.114 * b) > 150
            except ValueError:
                is_dark_fg = False

        saved_state: List[Tuple[Any, Any]] = []
        try:
            if is_dark_fg:
                for ax in fig.get_axes():
                    saved_state.append((ax, ax.get_facecolor()))
                    ax.set_facecolor("none")
                    for spine in ax.spines.values():
                        spine.set_edgecolor(fg)
                    ax.tick_params(colors=fg, which="both")
                    ax.xaxis.label.set_color(fg)
                    ax.yaxis.label.set_color(fg)
                    ax.title.set_color(fg)
                    leg = ax.get_legend()
                    if leg is not None:
                        leg.get_frame().set_facecolor("none")
                        leg.get_frame().set_edgecolor(fg)
                        for txt in leg.get_texts():
                            txt.set_color(fg)
            buf = io.StringIO()
            fig.savefig(buf, format="svg", transparent=is_dark_fg, bbox_inches="tight")
            return buf.getvalue()
        finally:
            for ax, prev_fc in saved_state:
                try:
                    ax.set_facecolor(prev_fc)
                except Exception:
                    pass

    def _builtin_push_plot(
        self,
        title: str = "Notebook Plot",
        x_or_fig: Any = None,
        series: Optional[Dict[str, Sequence[float]]] = None,
        x_label: str = "",
        y_label: str = "",
        log_x: bool = False,
    ) -> None:
        svg_str = ""
        fig = None
        if hasattr(x_or_fig, "savefig") and hasattr(x_or_fig, "get_axes"):
            fig = x_or_fig
        elif x_or_fig is None and series is None:
            if "matplotlib.pyplot" in sys.modules:
                plt = sys.modules["matplotlib.pyplot"]
                if plt.get_fignums():
                    fig = plt.gcf()

        if fig is not None:
            svg_str = self._export_matplotlib_svg_themed(fig)
        elif x_or_fig is not None and isinstance(series, dict):
            svg_str = self._render_simple_svg_plot(
                title=str(title or "Notebook Plot"),
                x_values=x_or_fig,
                series=series,
                x_label=str(x_label),
                y_label=str(y_label),
                log_x=bool(log_x),
            )

        if not svg_str.strip():
            raise ValueError(
                "push_plot() produced an empty plot. Pass a Matplotlib Figure, create a plt "
                "figure first, or supply (x_values, {'label': y_values}) with >= 2 points."
            )

        self._cell_canvas_actions.append(
            {
                "action": "push_plot",
                "title": str(title or "Notebook Plot"),
                "svg": svg_str,
                "summary": f"Plot: {title}",
            }
        )

    # -------------------------------------------------------------------------
    # Cell execution with Matplotlib capture & last-expression evaluation
    # -------------------------------------------------------------------------
    def _capture_matplotlib_figures(self) -> None:
        if "matplotlib.pyplot" not in sys.modules:
            return
        plt = sys.modules["matplotlib.pyplot"]
        fignums = list(plt.get_fignums())
        for num in fignums:
            fig = plt.figure(num)
            buf = io.BytesIO()
            fig.savefig(buf, format="png", dpi=130, bbox_inches="tight")
            b64 = base64.b64encode(buf.getvalue()).decode("ascii")
            self._cell_outputs.append(
                {
                    "output_type": "display_data",
                    "data": {
                        "image/png": b64,
                        "text/plain": f"<Figure size {fig.get_size_inches()[0]:.1f}x{fig.get_size_inches()[1]:.1f}>",
                    },
                    "metadata": {},
                }
            )
            plt.close(fig)

    def exec_cell(
        self,
        code: str,
        stream_callback: Optional[StreamCallback] = None,
    ) -> Dict[str, Any]:
        self.execution_count += 1
        exec_num = self.execution_count
        self._cell_outputs = []
        self._cell_canvas_actions = []

        os.environ.setdefault("MPLBACKEND", "Agg")

        # Hook plt.show() BEFORE running the cell (even on the first cell that imports pyplot)
        if "matplotlib.pyplot" not in sys.modules and (
            "matplotlib" in code or "pyplot" in code
        ):
            try:
                import matplotlib.pyplot  # type: ignore # noqa: F401
            except Exception:
                pass

        prev_show = None
        if "matplotlib.pyplot" in sys.modules:
            plt = sys.modules["matplotlib.pyplot"]
            prev_show = plt.show
            plt.show = lambda *a, **kw: self._capture_matplotlib_figures()

        stdout_w = _StreamingWriter("stdout", stream_callback)
        stderr_w = _StreamingWriter("stderr", stream_callback)
        ok = True
        last_val: Any = None
        has_last_expr = False
        err_output: Optional[Dict[str, Any]] = None

        with contextlib.redirect_stdout(stdout_w), contextlib.redirect_stderr(stderr_w):
            try:
                tree = ast.parse(code, filename=f"<cell-{exec_num}>", mode="exec")
                last_expr_node = None
                if tree.body and isinstance(tree.body[-1], ast.Expr):
                    last_expr_node = tree.body.pop()
                    has_last_expr = True

                if tree.body:
                    exec(compile(tree, f"<cell-{exec_num}>", "exec"), self.namespace)

                if "matplotlib.pyplot" in sys.modules and prev_show is None:
                    plt = sys.modules["matplotlib.pyplot"]
                    prev_show = plt.show
                    plt.show = lambda *a, **kw: self._capture_matplotlib_figures()

                if last_expr_node is not None:
                    expr_mod = ast.Expression(body=last_expr_node.value)
                    ast.fix_missing_locations(expr_mod)
                    last_val = eval(
                        compile(expr_mod, f"<cell-{exec_num}>", "eval"), self.namespace
                    )
            except BaseException as exc:
                ok = False
                tb_lines = traceback.format_exception(type(exc), exc, exc.__traceback__)
                err_output = {
                    "output_type": "error",
                    "ename": type(exc).__name__,
                    "evalue": str(exc),
                    "traceback": [line.rstrip("\n") for line in tb_lines],
                }
            finally:
                try:
                    self._capture_matplotlib_figures()
                except Exception:
                    pass
                if prev_show is not None and "matplotlib.pyplot" in sys.modules:
                    sys.modules["matplotlib.pyplot"].show = prev_show

        final_outputs: List[Dict[str, Any]] = []
        out_text = stdout_w.getvalue()
        if out_text:
            final_outputs.append(
                {"output_type": "stream", "name": "stdout", "text": out_text}
            )
        err_text = stderr_w.getvalue()
        if err_text:
            final_outputs.append(
                {"output_type": "stream", "name": "stderr", "text": err_text}
            )

        final_outputs.extend(self._cell_outputs)

        if ok and has_last_expr and last_val is not None:
            mime = self._format_object_to_mime(last_val)
            final_outputs.append(
                {
                    "output_type": "execute_result",
                    "execution_count": exec_num,
                    "data": mime,
                    "metadata": {},
                }
            )

        if err_output is not None:
            final_outputs.append(err_output)

        return {
            "ok": ok,
            "execution_count": exec_num,
            "outputs": final_outputs,
            "canvas_actions": list(self._cell_canvas_actions),
        }
