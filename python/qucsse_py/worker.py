"""Persistent line-delimited JSON-RPC worker for Qucs-SE's C++ PythonBridge."""

from __future__ import annotations

import contextlib
import importlib.metadata
import importlib.util
import io
import json
import queue
import shutil
import sys
import threading
from typing import Any, Callable, Dict, Optional

from .jupyter_adapter import JupyterKernelAdapter, list_available_kernels
from .lcapy_bridge import (
    build_lcapy_script,
    render_tex_to_svg,
    run_lcapy_script,
    run_symbolic_analysis,
    to_circuitikz,
    to_lcapy_netlist,
)
from .notebook_kernel import NotebookKernel
from .schematic import Schematic


def _pkg_version(module_name: str, dist_name: str | None = None) -> str | None:
    """Fast metadata-only package check (no eager imports; ~75x faster than __import__)."""
    try:
        spec = importlib.util.find_spec(module_name)
    except (ValueError, ModuleNotFoundError):
        return None
    if spec is None:
        return None
    try:
        return importlib.metadata.version(dist_name or module_name)
    except importlib.metadata.PackageNotFoundError:
        return "installed"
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
        "ipykernel": _pkg_version("ipykernel"),
        "jupyter_client": _pkg_version("jupyter_client"),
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
    """Stateful JSON-RPC server hosting the persistent Phase 4B Notebook kernel."""

    def __init__(
        self,
        event_emitter: Optional[Callable[[Dict[str, Any]], None]] = None,
    ) -> None:
        self.kernel = NotebookKernel()
        self._event_emitter = event_emitter
        self._kernel_mode: str = "builtin"
        self._jupyter: Optional[JupyterKernelAdapter] = None
        self._jupyter_lock = threading.Lock()

    def shutdown(self) -> None:
        with self._jupyter_lock:
            if self._jupyter is not None:
                self._jupyter.shutdown()
                self._jupyter = None

    def interrupt_active(self) -> Dict[str, Any]:
        """Thread-safe immediate interrupt for an active Jupyter ipykernel."""
        with self._jupyter_lock:
            jup = self._jupyter
            mode = self._kernel_mode
        if mode.startswith("jupyter:") and jup is not None:
            return {"ok": True, "interrupted": jup.interrupt()}
        return {"ok": True, "interrupted": False}

    def _handle_list_kernels(self, _params: Dict[str, Any]) -> Dict[str, Any]:
        return {
            "active": self._kernel_mode,
            "kernels": list_available_kernels(),
        }

    def _handle_set_kernel_mode(self, params: Dict[str, Any]) -> Dict[str, Any]:
        target = str(params.get("kernel_id", "builtin")).strip() or "builtin"
        if target == "builtin":
            self.shutdown()
            self._kernel_mode = "builtin"
            return {"ok": True, "active": self._kernel_mode}

        if target.startswith("jupyter:"):
            spec_name = target.split(":", 1)[1].strip() or "python3"
            with self._jupyter_lock:
                if self._jupyter is not None and self._jupyter.kernel_name != spec_name:
                    self._jupyter.shutdown()
                    self._jupyter = None
                if self._jupyter is None:
                    self._jupyter = JupyterKernelAdapter(kernel_name=spec_name)
                jup = self._jupyter
            # Carry cached schematic/raw/ngspice/fg_hex context over to ipykernel
            jup.sync_context(**self.kernel.cached_context_kwargs())
            jup.start(spec_name)
            self._kernel_mode = f"jupyter:{spec_name}"
            return {"ok": True, "active": self._kernel_mode}

        raise ValueError(f"Unsupported kernel_id: {target}")

    def _handle_interrupt_kernel(self, _params: Dict[str, Any]) -> Dict[str, Any]:
        return self.interrupt_active()

    def _handle_sync_context(self, params: Dict[str, Any]) -> Dict[str, Any]:
        kwargs = {
            "schematic": params.get("schematic")
            if isinstance(params.get("schematic"), dict)
            else None,
            "symbol_paths": params.get("symbol_paths"),
            "raw_path": params.get("raw_path"),
            "ngspice_path": params.get("ngspice_path"),
            "fg_hex": params.get("fg_hex"),
        }
        self.kernel.sync_context(**kwargs)
        with self._jupyter_lock:
            jup = self._jupyter
        if jup is not None:
            jup.sync_context(**kwargs)
        return {"ok": True}

    def _handle_reset_kernel(self, params: Dict[str, Any]) -> Dict[str, Any]:
        has_ctx = any(
            k in params
            for k in ("schematic", "symbol_paths", "raw_path", "ngspice_path", "fg_hex")
        )
        with self._jupyter_lock:
            jup = self._jupyter
        if self._kernel_mode.startswith("jupyter:") and jup is not None:
            if has_ctx:
                self._handle_sync_context(params)
            jup.restart()
            return {
                "ok": True,
                "execution_count": jup.execution_count,
                "active": self._kernel_mode,
            }
        self.kernel.reset()
        if has_ctx:
            self._handle_sync_context(params)
        return {
            "ok": True,
            "execution_count": self.kernel.execution_count,
            "active": self._kernel_mode,
        }

    def _handle_exec_cell(self, params: Dict[str, Any], req_id: int = 0) -> Dict[str, Any]:
        if any(
            k in params
            for k in ("schematic", "symbol_paths", "raw_path", "ngspice_path", "fg_hex")
        ):
            self._handle_sync_context(params)
        code = str(params.get("code", ""))

        def on_stream(stream_name: str, text: str) -> None:
            if self._event_emitter is not None:
                self._event_emitter(
                    {
                        "id": req_id,
                        "event": "stream",
                        "payload": {"name": stream_name, "text": text},
                    }
                )

        with self._jupyter_lock:
            jup = self._jupyter
        if self._kernel_mode.startswith("jupyter:") and jup is not None:
            return jup.exec_cell(code, stream_callback=on_stream)
        return self.kernel.exec_cell(code, stream_callback=on_stream)

    def dispatch(self, method: str, params: Dict[str, Any], req_id: int = 0) -> Dict[str, Any]:
        if method == "exec_cell":
            return self._handle_exec_cell(params, req_id=req_id)

        handlers = {
            "ping": _handle_ping,
            "inspect_schematic": _handle_inspect_schematic,
            "export_lcapy": _handle_export_lcapy,
            "export_lcapy_script": _handle_export_lcapy_script,
            "run_lcapy_script": _handle_run_lcapy_script,
            "export_circuitikz": _handle_export_circuitikz,
            "render_svg": _handle_render_svg,
            "symbolic_analysis": _handle_symbolic_analysis,
            "sync_context": self._handle_sync_context,
            "reset_kernel": self._handle_reset_kernel,
            "list_kernels": self._handle_list_kernels,
            "set_kernel_mode": self._handle_set_kernel_mode,
            "interrupt_kernel": self._handle_interrupt_kernel,
        }
        fn = handlers.get(method)
        if fn is None:
            raise ValueError(f"Unknown RPC method: {method}")
        # Capture stray stdout from third-party libraries so JSON framing stays intact
        captured_out = io.StringIO()
        with contextlib.redirect_stdout(captured_out):
            return fn(params)


def main() -> int:
    if hasattr(sys.stdin, "reconfigure"):
        sys.stdin.reconfigure(encoding="utf-8")
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
    real_stdout = sys.stdout
    stdout_lock = threading.Lock()

    def write_json(obj: Dict[str, Any]) -> None:
        line = json.dumps(obj) + "\n"
        with stdout_lock:
            real_stdout.write(line)
            real_stdout.flush()

    server = WorkerServer(event_emitter=write_json)
    req_queue: "queue.Queue[Optional[Dict[str, Any]]]" = queue.Queue()

    def stdin_reader() -> None:
        try:
            for raw_line in sys.stdin:
                line = raw_line.strip()
                if not line:
                    continue
                try:
                    req = json.loads(line)
                except Exception as exc:
                    write_json({"id": 0, "ok": False, "error": f"Invalid JSON: {exc}"})
                    continue

                method = str(req.get("method", ""))
                req_id = req.get("id", 0)
                # Handle interrupt_kernel out-of-band immediately so blocked exec_cell can be interrupted
                if method == "interrupt_kernel":
                    try:
                        res = server.interrupt_active()
                        write_json({"id": req_id, "ok": True, "result": res})
                    except Exception as exc:
                        write_json({"id": req_id, "ok": False, "error": str(exc)})
                    continue
                req_queue.put(req)
        finally:
            req_queue.put(None)

    reader = threading.Thread(target=stdin_reader, name="qucsse-stdin-reader", daemon=True)
    reader.start()

    try:
        while True:
            req = req_queue.get()
            if req is None:
                break
            req_id = req.get("id", 0)
            method = str(req.get("method", ""))
            params = req.get("params") or {}
            if method == "shutdown":
                server.shutdown()
                write_json({"id": req_id, "ok": True, "result": {}})
                return 0
            try:
                result = server.dispatch(method, params, req_id=req_id)
                write_json({"id": req_id, "ok": True, "result": result})
            except Exception as exc:
                write_json({"id": req_id, "ok": False, "error": str(exc)})
    finally:
        server.shutdown()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
