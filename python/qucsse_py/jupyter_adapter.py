"""Optional Jupyter ipykernel (ZMQ) adapter using jupyter_client when installed."""

from __future__ import annotations

import hashlib
import json
import os
import queue
import re
import tempfile
import time
from pathlib import Path
from typing import Any, Callable, Dict, List, Optional, Sequence

from .notebook_kernel import NotebookKernel, strip_math_delimiters

StreamCallback = Callable[[str, str], None]

_ANSI_ESCAPE_RE = re.compile(
    r"\x1b(?:\[[0-9;?]*[ -/]*[@-~]|\][^\x07\x1b]*(?:\x07|\x1b\\))"
)


def _strip_ansi(text: str) -> str:
    return _ANSI_ESCAPE_RE.sub("", text) if "\x1b" in text else text


def is_jupyter_client_available() -> bool:
    try:
        import jupyter_client  # noqa: F401

        return True
    except Exception:
        return False


def list_available_kernels() -> List[Dict[str, Any]]:
    kernels: List[Dict[str, Any]] = [
        {
            "id": "builtin",
            "display_name": "Qucs-SE Python (qucsse_py)",
            "kind": "builtin",
            "available": True,
        }
    ]
    try:
        from jupyter_client.kernelspec import KernelSpecManager  # type: ignore

        ksm = KernelSpecManager()
        specs = ksm.get_all_specs()
        for name, info in sorted(specs.items()):
            spec = info.get("spec") or {}
            disp = str(spec.get("display_name") or name)
            lang = str(spec.get("language") or "")
            if lang and lang.lower() != "python":
                continue
            kernels.append(
                {
                    "id": f"jupyter:{name}",
                    "display_name": f"Jupyter: {disp}",
                    "kind": "ipykernel",
                    "spec": name,
                    "available": True,
                }
            )
    except Exception:
        pass
    return kernels


class JupyterKernelAdapter:
    """Bridges Qucs-SE Notebook cells to a real Jupyter ipykernel over ZMQ."""

    def __init__(self, kernel_name: str = "python3") -> None:
        self.kernel_name = kernel_name
        self.execution_count = 0
        self._km: Any = None
        self._kc: Any = None
        self._tmp_dir: Optional[tempfile.TemporaryDirectory[str]] = None
        self._context: Dict[str, Any] = {}
        self._last_ctx_hash: str = ""
        self._bootstrapped = False
        self._math_renderer = NotebookKernel()

    def is_running(self) -> bool:
        return self._km is not None and self._km.is_alive()

    def start(self, kernel_name: Optional[str] = None) -> None:
        if kernel_name:
            self.kernel_name = kernel_name
        if self.is_running():
            return
        from jupyter_client import KernelManager  # type: ignore

        self._tmp_dir = tempfile.TemporaryDirectory(prefix="qucsse_jup_")
        self._km = KernelManager(kernel_name=self.kernel_name)
        env = os.environ.copy()
        env["PYTHONUTF8"] = "1"
        pkg_root = str(Path(__file__).resolve().parent.parent)
        existing_pp = env.get("PYTHONPATH", "")
        env["PYTHONPATH"] = (
            f"{pkg_root}{os.pathsep}{existing_pp}" if existing_pp else pkg_root
        )
        self._km.start_kernel(env=env)
        self._kc = self._km.client()
        self._kc.start_channels()
        self._kc.wait_for_ready(timeout=20)
        self._bootstrapped = False
        self._last_ctx_hash = ""
        self.execution_count = 0
        self._sync_into_kernel()

    def sync_context(
        self,
        schematic: Optional[Dict[str, Any]] = None,
        symbol_paths: Optional[Sequence[str]] = None,
        raw_path: Optional[str] = None,
        ngspice_path: Optional[str] = None,
        fg_hex: Optional[str] = None,
    ) -> None:
        if schematic is not None:
            self._context["schematic"] = schematic
        if symbol_paths is not None:
            self._context["symbol_paths"] = [str(p) for p in symbol_paths if p]
        if raw_path is not None:
            self._context["raw_path"] = str(raw_path or "")
        if ngspice_path is not None:
            self._context["ngspice_path"] = str(ngspice_path or "")
        if fg_hex is not None:
            self._context["fg_hex"] = fg_hex or ""
            self._math_renderer.sync_context(fg_hex=fg_hex)
        if self.is_running():
            self._sync_into_kernel()

    def _actions_file(self) -> Path:
        assert self._tmp_dir is not None
        return Path(self._tmp_dir.name) / "canvas_actions.json"

    def _context_file(self) -> Path:
        assert self._tmp_dir is not None
        return Path(self._tmp_dir.name) / "context.json"

    def _sync_into_kernel(self) -> None:
        if not self.is_running() or self._tmp_dir is None:
            return
        ctx_json = json.dumps(self._context, sort_keys=True)
        ctx_hash = hashlib.sha256(ctx_json.encode("utf-8")).hexdigest()
        if self._bootstrapped and ctx_hash == self._last_ctx_hash:
            return

        ctx_path = self._context_file()
        act_path = self._actions_file()
        ctx_path.write_text(ctx_json, encoding="utf-8")
        if act_path.exists():
            act_path.unlink(missing_ok=True)

        if not self._bootstrapped:
            code = f"""
import json as _q_json
from pathlib import Path as _q_Path
from qucsse_py.notebook_kernel import (
    NotebookKernel as _q_NotebookKernel,
    strip_math_delimiters as _q_strip_math,
)

if '_qucsse_bridge_kernel' not in globals():
    _qucsse_bridge_kernel = _q_NotebookKernel()

def _q_refresh_bindings():
    global sch, sim, cct, cct_sym
    _q_ctx = _q_json.loads(_q_Path({str(ctx_path)!r}).read_text(encoding='utf-8'))
    _qucsse_bridge_kernel.sync_context(
        schematic=_q_ctx.get('schematic'),
        symbol_paths=_q_ctx.get('symbol_paths'),
        raw_path=_q_ctx.get('raw_path'),
        ngspice_path=_q_ctx.get('ngspice_path'),
        fg_hex=_q_ctx.get('fg_hex'),
    )
    _qucsse_bridge_kernel._cell_canvas_actions = []
    sch = _qucsse_bridge_kernel.namespace.get('sch')
    sim = _qucsse_bridge_kernel.namespace.get('sim')
    cct = _qucsse_bridge_kernel.namespace.get('cct')
    cct_sym = _qucsse_bridge_kernel.namespace.get('cct_sym')

_q_refresh_bindings()
run_sim = _qucsse_bridge_kernel.namespace['run_sim']
get_param = _qucsse_bridge_kernel.namespace['get_param']

def _q_flush_actions():
    _p = _q_Path({str(act_path)!r})
    _existing = []
    if _p.is_file():
        try:
            _existing = _q_json.loads(_p.read_text(encoding='utf-8'))
        except Exception:
            _existing = []
    _existing.extend(_qucsse_bridge_kernel._cell_canvas_actions)
    _qucsse_bridge_kernel._cell_canvas_actions.clear()
    _p.write_text(_q_json.dumps(_existing), encoding='utf-8')

def set_param(designator, value, param='value'):
    global sch, cct, cct_sym
    _qucsse_bridge_kernel._builtin_set_param(designator, value, param)
    sch = _qucsse_bridge_kernel.namespace.get('sch')
    cct = _qucsse_bridge_kernel.namespace.get('cct')
    cct_sym = _qucsse_bridge_kernel.namespace.get('cct_sym')
    _q_flush_actions()

def push_display(title, value, latex=None):
    _qucsse_bridge_kernel._builtin_push_display(title, value, latex)
    _q_flush_actions()

def push_table(title, rows):
    _qucsse_bridge_kernel._builtin_push_table(title, rows)
    _q_flush_actions()

def push_plot(*args, **kwargs):
    _qucsse_bridge_kernel._builtin_push_plot(*args, **kwargs)
    _q_flush_actions()

def show(label, expr=None):
    try:
        from IPython.display import display as _ip_disp
        if expr is None:
            _ip_disp(label)
            return
        mime = _qucsse_bridge_kernel._format_object_to_mime(expr, render_svg=False)
        bundle = dict(mime)
        bundle['text/plain'] = f"{{label}} = {{mime.get('text/plain', str(expr))}}"
        lx = mime.get('text/latex', '')
        if lx:
            clean = _q_strip_math(lx)
            combined = f"{{label}} = {{clean}}"
            bundle['text/latex'] = f"$${{combined}}$$"
            if 'image/svg+xml' not in bundle:
                svg = _qucsse_bridge_kernel._render_math_svg(combined)
                if svg:
                    bundle['image/svg+xml'] = svg
        _ip_disp(bundle, raw=True)
    except Exception:
        print(f"{{label}} = {{expr}}")

try:
    import os as _q_os
    import warnings as _q_warnings
    _q_warnings.filterwarnings(
        'ignore',
        message=r'Removing voltage source .* across input nodes',
        category=UserWarning,
    )
    if _q_os.environ.get('MPLBACKEND', '').lower() == 'agg':
        _q_os.environ.pop('MPLBACKEND', None)
    _q_ip = get_ipython()
    if _q_ip is not None:
        _q_ip.run_line_magic('matplotlib', 'inline')
except Exception:
    pass
"""
        else:
            code = "_q_refresh_bindings()\n"

        boot_id = self._kc.execute(code, silent=True, store_history=False)
        self._drain_until_idle(parent_msg_id=boot_id, timeout=15.0)
        self._wait_shell_reply(boot_id, timeout=10.0)
        self._bootstrapped = True
        self._last_ctx_hash = ctx_hash

    def _wait_shell_reply(
        self, parent_msg_id: str, timeout: float = 10.0
    ) -> Dict[str, Any]:
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if not self.is_running():
                return {}
            try:
                reply = self._kc.get_shell_msg(timeout=0.25)
            except queue.Empty:
                continue
            if reply.get("parent_header", {}).get("msg_id") == parent_msg_id:
                return reply.get("content") or {}
        return {}

    def _enrich_latex_svg(self, data: Dict[str, Any]) -> Dict[str, Any]:
        """Render text/latex outputs to SVG when no raster/vector image is already attached."""
        if (
            "text/latex" in data
            and "image/svg+xml" not in data
            and "image/png" not in data
        ):
            raw_lx = str(data.get("text/latex") or "")
            clean = strip_math_delimiters(raw_lx)
            if clean:
                svg = self._math_renderer._render_math_svg(clean)
                if svg:
                    data["image/svg+xml"] = svg
        return data

    def _drain_until_idle(
        self,
        parent_msg_id: Optional[str] = None,
        stream_callback: Optional[StreamCallback] = None,
        timeout: float = 120.0,
    ) -> List[Dict[str, Any]]:
        outputs: List[Dict[str, Any]] = []
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            if not self.is_running():
                outputs.append(
                    {
                        "output_type": "error",
                        "ename": "KernelDied",
                        "evalue": "Jupyter ipykernel terminated unexpectedly.",
                        "traceback": ["Jupyter ipykernel terminated unexpectedly."],
                    }
                )
                break
            try:
                msg = self._kc.get_iopub_msg(timeout=0.25)
            except queue.Empty:
                continue
            if parent_msg_id and msg.get("parent_header", {}).get("msg_id") != parent_msg_id:
                continue
            mtype = msg.get("msg_type", "")
            content = msg.get("content") or {}
            if mtype == "status" and content.get("execution_state") == "idle":
                break
            if mtype == "stream":
                name = str(content.get("name", "stdout"))
                text = _strip_ansi(str(content.get("text", "")))
                if stream_callback is not None:
                    stream_callback(name, text)
                if (
                    outputs
                    and outputs[-1].get("output_type") == "stream"
                    and outputs[-1].get("name") == name
                ):
                    outputs[-1]["text"] += text
                else:
                    outputs.append({"output_type": "stream", "name": name, "text": text})
            elif mtype in ("display_data", "execute_result"):
                mime_data = self._enrich_latex_svg(dict(content.get("data") or {}))
                item: Dict[str, Any] = {
                    "output_type": mtype,
                    "data": mime_data,
                    "metadata": dict(content.get("metadata") or {}),
                }
                if mtype == "execute_result":
                    item["execution_count"] = content.get("execution_count", self.execution_count)
                outputs.append(item)
            elif mtype == "error":
                outputs.append(
                    {
                        "output_type": "error",
                        "ename": _strip_ansi(str(content.get("ename", "Error"))),
                        "evalue": _strip_ansi(str(content.get("evalue", ""))),
                        "traceback": [_strip_ansi(str(t)) for t in (content.get("traceback") or [])],
                    }
                )
        return outputs

    def exec_cell(
        self,
        code: str,
        stream_callback: Optional[StreamCallback] = None,
    ) -> Dict[str, Any]:
        if not self.is_running():
            self.start()
        elif not self._bootstrapped:
            self._sync_into_kernel()

        act_path = self._actions_file()
        if act_path.exists():
            act_path.unlink(missing_ok=True)

        msg_id = self._kc.execute(code, silent=False, store_history=True)
        outputs = self._drain_until_idle(parent_msg_id=msg_id, stream_callback=stream_callback)

        ok = not any(o.get("output_type") == "error" for o in outputs)
        rcontent = self._wait_shell_reply(msg_id, timeout=10.0)
        if "execution_count" in rcontent and isinstance(rcontent["execution_count"], int):
            self.execution_count = rcontent["execution_count"]
        else:
            self.execution_count += 1
        if rcontent and rcontent.get("status") != "ok":
            ok = False

        canvas_actions: List[Dict[str, Any]] = []
        if act_path.is_file():
            try:
                loaded = json.loads(act_path.read_text(encoding="utf-8"))
                if isinstance(loaded, list):
                    canvas_actions = loaded
            except Exception:
                pass

        return {
            "ok": ok,
            "execution_count": self.execution_count,
            "outputs": outputs,
            "canvas_actions": canvas_actions,
        }

    def interrupt(self) -> bool:
        if self.is_running():
            self._km.interrupt_kernel()
            return True
        return False

    def restart(self) -> None:
        if self.is_running():
            self._km.restart_kernel(now=True)
            self._kc.wait_for_ready(timeout=20)
            self.execution_count = 0
            self._bootstrapped = False
            self._last_ctx_hash = ""
            self._sync_into_kernel()
        else:
            self.start()

    def shutdown(self) -> None:
        if self._kc is not None:
            try:
                self._kc.stop_channels()
            except Exception:
                pass
            self._kc = None
        if self._km is not None:
            try:
                self._km.shutdown_kernel(now=True)
            except Exception:
                pass
            self._km = None
        if self._tmp_dir is not None:
            try:
                self._tmp_dir.cleanup()
            except Exception:
                pass
            self._tmp_dir = None
        self._bootstrapped = False
        self._last_ctx_hash = ""
