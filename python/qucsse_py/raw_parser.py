"""Pure-Python parser for NGSpice binary and ASCII .raw simulation files."""

from __future__ import annotations

import re
import struct
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

try:
    import numpy as _np
except ImportError:  # pragma: no cover - optional dependency
    _np = None

_KIND_PATTERNS: Dict[str, re.Pattern[str]] = {
    "ac": re.compile(r"\bac\b", re.IGNORECASE),
    "tran": re.compile(r"\b(?:transient|tran)\b", re.IGNORECASE),
    "dc": re.compile(r"\bdc\b", re.IGNORECASE),
    "op": re.compile(r"\b(?:operating|op)\b", re.IGNORECASE),
}


@dataclass
class RawPlot:
    title: str
    plot_name: str
    flags: List[str]
    variable_names: List[str]
    variable_units: List[str]
    data: Dict[str, Any] = field(default_factory=dict)
    date: str = ""

    @property
    def is_complex(self) -> bool:
        return any(f.lower() == "complex" for f in self.flags)

    @property
    def x_name(self) -> str:
        return self.variable_names[0] if self.variable_names else ""

    @property
    def x(self) -> Any:
        return self.data.get(self.x_name)

    def __getitem__(self, key: str) -> Any:
        if key in self.data:
            return self.data[key]
        low = key.strip().lower()
        for name, vec in self.data.items():
            if name.lower() == low:
                return vec

        # SPICE raw vector alias resolution:
        # NGSpice may store node voltages as 'v(out)' or bare 'out',
        # and branch currents as 'i(v1)' or 'v1#branch'.
        aliases: List[str] = []
        if low.startswith("v(") and low.endswith(")"):
            inner = low[2:-1].strip()
            if inner:
                aliases.append(inner)
        elif low.startswith("i(") and low.endswith(")"):
            inner = low[2:-1].strip()
            if inner:
                aliases.append(f"{inner}#branch")
        elif low.endswith("#branch"):
            inner = low[: -len("#branch")].strip()
            if inner:
                aliases.append(f"i({inner})")
        else:
            aliases.append(f"v({low})")

        for alias in aliases:
            for name, vec in self.data.items():
                if name.lower() == alias:
                    return vec

        raise KeyError(key)

    def keys(self) -> List[str]:
        return list(self.variable_names)


@dataclass
class RawDataset:
    plots: List[RawPlot] = field(default_factory=list)

    def __len__(self) -> int:
        return len(self.plots)

    def __getitem__(self, index_or_name: int | str) -> RawPlot:
        if isinstance(index_or_name, int):
            return self.plots[index_or_name]
        needle = index_or_name.strip().lower()
        if needle in _KIND_PATTERNS:
            matched = self._find_kind(needle)
            if matched is not None:
                return matched
        for plot in self.plots:
            if needle in plot.plot_name.lower():
                return plot
        raise KeyError(index_or_name)

    @property
    def ac(self) -> Optional[RawPlot]:
        return self._find_kind("ac")

    @property
    def tran(self) -> Optional[RawPlot]:
        return self._find_kind("tran")

    @property
    def dc(self) -> Optional[RawPlot]:
        return self._find_kind("dc")

    @property
    def op(self) -> Optional[RawPlot]:
        return self._find_kind("op")

    def _find_kind(self, kind: str) -> Optional[RawPlot]:
        pattern = _KIND_PATTERNS.get(kind)
        for plot in self.plots:
            if pattern is not None:
                if pattern.search(plot.plot_name):
                    return plot
            elif kind in plot.plot_name.lower():
                return plot
        return None


def _parse_single_plot(raw_bytes: bytes, offset: int) -> Tuple[Optional[RawPlot], int]:
    n = len(raw_bytes)
    while offset < n and raw_bytes[offset : offset + 1] in (b"\r", b"\n", b" ", b"\t"):
        offset += 1
    if offset >= n:
        return None, n

    title = ""
    date = ""
    plot_name = ""
    flags: List[str] = []
    num_vars = 0
    num_points = 0
    var_names: List[str] = []
    var_units: List[str] = []
    in_vars = False
    mode = ""

    while offset < n:
        nl = raw_bytes.find(b"\n", offset)
        if nl < 0:
            line_bytes = raw_bytes[offset:]
            offset = n
        else:
            line_bytes = raw_bytes[offset:nl]
            offset = nl + 1

        line = line_bytes.decode("utf-8", errors="replace").rstrip("\r")
        stripped = line.strip()
        if not stripped:
            continue

        low = stripped.lower()
        if low == "binary:":
            mode = "binary"
            break
        if low == "values:":
            mode = "ascii"
            break

        if in_vars:
            parts = stripped.split()
            if len(parts) >= 2 and parts[0].isdigit():
                var_names.append(parts[1])
                var_units.append(parts[2] if len(parts) >= 3 else "")
                continue
            in_vars = False

        if low.startswith("title:"):
            title = stripped.split(":", 1)[1].strip()
        elif low.startswith("date:"):
            date = stripped.split(":", 1)[1].strip()
        elif low.startswith("plotname:"):
            plot_name = stripped.split(":", 1)[1].strip()
        elif low.startswith("flags:"):
            flags = stripped.split(":", 1)[1].strip().split()
        elif low.startswith("no. variables:"):
            num_vars = int(stripped.split(":", 1)[1].strip())
        elif low.startswith("no. points:"):
            num_points = int(stripped.split(":", 1)[1].strip())
        elif low.startswith("variables:"):
            in_vars = True

    if not mode or num_vars <= 0 or num_points < 0:
        return None, n

    is_complex = any(f.lower() == "complex" for f in flags)
    data: Dict[str, Any] = {}

    if mode == "binary":
        bytes_per_val = 16 if is_complex else 8
        total_bytes = num_points * num_vars * bytes_per_val
        payload = raw_bytes[offset : offset + total_bytes]
        if num_points > 0 and len(payload) < total_bytes:
            raise ValueError(
                f"Truncated binary .raw payload for '{plot_name}': "
                f"expected {total_bytes} bytes, got {len(payload)} bytes."
            )
        offset += len(payload)

        if _np is not None:
            dtype = _np.dtype("<c16" if is_complex else "<f8")
            arr = _np.frombuffer(payload, dtype=dtype)
            actual_pts = len(arr) // num_vars
            arr = arr[: actual_pts * num_vars].reshape((actual_pts, num_vars))
            for i, name in enumerate(var_names[:num_vars]):
                data[name] = arr[:, i].copy()
        else:
            cols: List[List[Any]] = [[] for _ in range(num_vars)]
            fmt = "<dd" if is_complex else "<d"
            pos = 0
            for _ in range(num_points):
                for v in range(num_vars):
                    if is_complex:
                        re_v, im_v = struct.unpack_from(fmt, payload, pos)
                        cols[v].append(complex(re_v, im_v))
                    else:
                        (re_v,) = struct.unpack_from(fmt, payload, pos)
                        cols[v].append(re_v)
                    pos += bytes_per_val
            for i, name in enumerate(var_names[:num_vars]):
                data[name] = cols[i]
    else:
        # ASCII Values:
        cols_ascii: List[List[Any]] = [[] for _ in range(num_vars)]
        pts_read = 0
        var_idx = 0
        while offset < n and pts_read < num_points:
            next_nl = raw_bytes.find(b"\n", offset)
            line_end = n if next_nl < 0 else next_nl
            line = raw_bytes[offset:line_end].decode("utf-8", errors="replace").strip()
            if line.lower().startswith("title:"):
                break
            offset = n if next_nl < 0 else next_nl + 1
            if not line:
                continue
            val_str = line
            if var_idx == 0:
                head_tail = line.split(None, 1)
                if len(head_tail) == 2 and head_tail[0].isdigit():
                    val_str = head_tail[1].strip()
            if is_complex and "," in val_str:
                re_s, im_s = val_str.split(",", 1)
                cols_ascii[var_idx].append(complex(float(re_s.strip()), float(im_s.strip())))
            else:
                cols_ascii[var_idx].append(float(val_str.split()[0]))
            var_idx += 1
            if var_idx >= num_vars:
                var_idx = 0
                pts_read += 1

        for i, name in enumerate(var_names[:num_vars]):
            if _np is not None:
                data[name] = _np.array(
                    cols_ascii[i], dtype=_np.complex128 if is_complex else _np.float64
                )
            else:
                data[name] = cols_ascii[i]

    plot = RawPlot(
        title=title,
        plot_name=plot_name,
        flags=flags,
        variable_names=var_names[:num_vars],
        variable_units=var_units[:num_vars],
        data=data,
        date=date,
    )
    return plot, offset


def load_raw(file_path: str | Path) -> RawDataset:
    """Load an NGSpice .raw file (binary or ASCII, multi-plot)."""
    raw_bytes = Path(file_path).expanduser().read_bytes()
    plots: List[RawPlot] = []
    offset = 0
    while offset < len(raw_bytes):
        plot, new_offset = _parse_single_plot(raw_bytes, offset)
        if plot is None or new_offset <= offset:
            break
        plots.append(plot)
        offset = new_offset
    return RawDataset(plots=plots)
