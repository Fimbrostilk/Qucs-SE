"""Persistent line-delimited JSON-RPC worker for Qucs-SE's C++ PythonBridge."""

from __future__ import annotations

import contextlib
import importlib.metadata
import io
import json
import shutil
import sys
import traceback
from typing import Any, Dict

from .lcapy_bridge import (
    build_lcapy_script,
    render_tex_to_svg,
    run_lcapy_script,
    run_symbolic_analysis,
    to_circuitikz,
    to_lcapy_netlist,
)
from .schematic import Schematic


def _pkg_version(module_name: str, dist_name: str | None = None) -> str | None:
    try:
        __import__(module_name)
    except Exception:
        return None
    try:
        return importlib.metadata.version(dist_name or module_name)
    except Exception:
        return "installed"


def _handle_ping(_params: Dict[str, Any]) -> Dict[str, Any]:
    pkgs = {
        "lcapy": _pkg_version("lcapy"),
        "sympy": _pkg_version("sympy"),
        "numpy": _pkg_version("numpy"),
        "scipy": _pkg_version("scipy"),
        "matplotlib": _pkg_version("matplotlib"),
        "nbformat": _pkg_version("nbformat"),
    }
    return {
        "python_version": sys.version.split()[0],
        "executable": sys.executable,
        "packages": pkgs,
        "has_latex": bool(shutil.which("latex") or shutil.which("pdflatex")),
        "has_dvisvgm": bool(shutil.which("dvisvgm")),
    }


def _load_schematic_from_params(params: Dict[str, Any]) -> Schematic:
    symbol_paths = params.get("symbol_paths") or []
    if "schematic" in params and isinstance(params["schematic"], dict):
        return Schematic.from_dict(params["schematic"], symbol_paths=symbol_paths)
    if "schematic_path" in params and params["schematic_path"]:
        return Schematic.from_file(params["schematic_path"], symbol_paths=symbol_paths)
    raise ValueError("Missing 'schematic' dict or 'schematic_path' in request parameters.")


def _handle_inspect_schematic(params: Dict[str, Any]) -> Dict[str, Any]:
    sch = _load_schematic_from_params(params)
    return {
        "title": sch.title,
        "nets": sch.nets,
        "component_count": len(sch.components),
        "warnings": sch.warnings,
    }


def _handle_export_lcapy(params: Dict[str, Any]) -> Dict[str, Any]:
    sch = _load_schematic_from_params(params)
    return to_lcapy_netlist(
        sch,
        symbolic=bool(params.get("symbolic", True)),
        include_hints=bool(params.get("include_hints", True)),
    )


def _handle_export_lcapy_script(params: Dict[str, Any]) -> Dict[str, Any]:
    sch = _load_schematic_from_params(params)
    return build_lcapy_script(sch)


def _handle_run_lcapy_script(params: Dict[str, Any]) -> Dict[str, Any]:
    sch = None
    if params.get("schematic") or params.get("schematic_path"):
        try:
            sch = _load_schematic_from_params(params)
        except Exception:
            sch = None
    return run_lcapy_script(
        script_code=str(params.get("script", "")),
        schematic=sch,
        fg_hex=params.get("fg_hex") or None,
        render_svg=bool(params.get("render_svg", True)),
        display_targets=params.get("display_targets") or None,
    )


def _handle_export_circuitikz(params: Dict[str, Any]) -> Dict[str, Any]:
    sch = _load_schematic_from_params(params)
    return to_circuitikz(
        sch,
        symbolic=bool(params.get("symbolic", False)),
        standalone=bool(params.get("standalone", False)),
        units_per_cm=float(params.get("units_per_cm", 40.0)),
    )


def _handle_render_svg(params: Dict[str, Any]) -> Dict[str, Any]:
    return render_tex_to_svg(
        tex_body=str(params.get("tex", "")),
        is_math=bool(params.get("is_math", False)),
        fg_hex=params.get("fg_hex") or None,
        mode=str(params.get("mode", "")),
        preamble=str(params.get("preamble", "")),
    )


def _handle_symbolic_analysis(params: Dict[str, Any]) -> Dict[str, Any]:
    sch = _load_schematic_from_params(params)
    res = run_symbolic_analysis(
        sch,
        analysis_type=str(params.get("analysis_type", "impedance")),
        node_pos=str(params.get("node_pos", "")),
        node_neg=str(params.get("node_neg", "0")),
        in_pos=str(params.get("in_pos", "")),
        in_neg=str(params.get("in_neg", "0")),
        symbolic=bool(params.get("symbolic", True)),
        domain=str(params.get("domain", "s")),
        remove_port_sources=bool(params.get("remove_port_sources", True)),
        omega_value=str(params.get("omega_value", "")),
        omega_unit=str(params.get("omega_unit", "rad/s")),
    )
    if res.get("ok") and params.get("render_svg") and res.get("latex"):
        svg_res = render_tex_to_svg(
            res["latex"], is_math=True, fg_hex=params.get("fg_hex") or None
        )
        res["svg"] = svg_res.get("svg", "")
        if not svg_res.get("ok"):
            res["svg_error"] = svg_res.get("error", "")
    return res


class WorkerServer:
    """Stateful JSON-RPC server (also hosts the persistent namespace for Phase 4B Notebook)."""

    def __init__(self) -> None:
        self.namespace: Dict[str, Any] = {"__name__": "__qucsse_notebook__"}

    def _handle_exec_code(self, params: Dict[str, Any]) -> Dict[str, Any]:
        code = str(params.get("code", ""))
        stdout_buf = io.StringIO()
        stderr_buf = io.StringIO()
        ok = True
        error = ""
        with contextlib.redirect_stdout(stdout_buf), contextlib.redirect_stderr(stderr_buf):
            try:
                exec(compile(code, "<qucsse-cell>", "exec"), self.namespace)
            except Exception:
                ok = False
                error = traceback.format_exc()
        return {
            "ok": ok,
            "stdout": stdout_buf.getvalue(),
            "stderr": stderr_buf.getvalue(),
            "error": error,
        }

    def dispatch(self, method: str, params: Dict[str, Any]) -> Dict[str, Any]:
        handlers = {
            "ping": _handle_ping,
            "inspect_schematic": _handle_inspect_schematic,
            "export_lcapy": _handle_export_lcapy,
            "export_lcapy_script": _handle_export_lcapy_script,
            "run_lcapy_script": _handle_run_lcapy_script,
            "export_circuitikz": _handle_export_circuitikz,
            "render_svg": _handle_render_svg,
            "symbolic_analysis": _handle_symbolic_analysis,
            "exec_code": self._handle_exec_code,
        }
        fn = handlers.get(method)
        if fn is None:
            raise ValueError(f"Unknown RPC method: {method}")
        # Capture stray stdout from third-party libraries (e.g. Lcapy warnings) so JSON framing stays intact
        captured_out = io.StringIO()
        with contextlib.redirect_stdout(captured_out):
            return fn(params)


def main() -> int:
    if hasattr(sys.stdin, "reconfigure"):
        sys.stdin.reconfigure(encoding="utf-8")
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    server = WorkerServer()
    real_stdout = sys.stdout
    for raw_line in sys.stdin:
        line = raw_line.strip()
        if not line:
            continue
        req_id = 0
        try:
            req = json.loads(line)
            req_id = req.get("id", 0)
            method = str(req.get("method", ""))
            params = req.get("params") or {}
            if method == "shutdown":
                resp = {"id": req_id, "ok": True, "result": {}}
                real_stdout.write(json.dumps(resp) + "\n")
                real_stdout.flush()
                return 0
            result = server.dispatch(method, params)
            resp = {"id": req_id, "ok": True, "result": result}
        except Exception as exc:
            resp = {"id": req_id, "ok": False, "error": str(exc)}
        real_stdout.write(json.dumps(resp) + "\n")
        real_stdout.flush()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
