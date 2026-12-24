"""Qucs-SE schematic (.qse.json) and symbol (.sym.json) loader with netlist connectivity."""

from __future__ import annotations

import json
import math
import os
import re
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, Iterable, List, Optional, Sequence, Tuple


def _normalize_rotation(rotation_deg: int) -> int:
    r = int(rotation_deg) % 360
    if r < 0:
        r += 360
    return ((r + 45) // 90 * 90) % 360


def transform_symbol_point(
    local_x: float,
    local_y: float,
    origin_x: float,
    origin_y: float,
    rotation_deg: int,
    mirror_x: bool,
) -> Tuple[float, float]:
    """Exact mirror of C++ qucsse::core::transformSymbolPoint."""
    x = -local_x if mirror_x else local_x
    y = local_y
    rot = _normalize_rotation(rotation_deg)
    if rot == 90:
        rx, ry = -y, x
    elif rot == 180:
        rx, ry = -x, -y
    elif rot == 270:
        rx, ry = y, -x
    else:
        rx, ry = x, y
    return (origin_x + rx, origin_y + ry)


def _to_grid_point(x: float, y: float) -> Tuple[int, int]:
    return (int(round(x)), int(round(y)))


def _point_on_segment(
    p: Tuple[int, int], a: Tuple[int, int], b: Tuple[int, int]
) -> bool:
    cross = (b[0] - a[0]) * (p[1] - a[1]) - (b[1] - a[1]) * (p[0] - a[0])
    if cross != 0:
        return False
    return (
        min(a[0], b[0]) <= p[0] <= max(a[0], b[0])
        and min(a[1], b[1]) <= p[1] <= max(a[1], b[1])
    )


def _is_ground_label(name: str) -> bool:
    return name == "0" or name.lower() == "gnd"


_SI_SUFFIXES: Dict[str, float] = {
    "t": 1e12,
    "g": 1e9,
    "meg": 1e6,
    "k": 1e3,
    "m": 1e-3,
    "u": 1e-6,
    "µ": 1e-6,
    "μ": 1e-6,
    "n": 1e-9,
    "p": 1e-12,
    "f": 1e-15,
}

_SI_NUM_RE = re.compile(
    r"^\s*([+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?)\s*(meg|[tgkmunpfµμ])?[a-zA-ZΩ]*\s*$",
    re.IGNORECASE,
)

_EMBEDDED_SI_RE = re.compile(
    r"(?<![A-Za-z0-9_])(\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?(meg|[tgkmunpfµμ])(?![A-Za-z0-9_])",
    re.IGNORECASE,
)

_SAFE_MATH_FUNCS: Dict[str, Any] = {
    "pi": math.pi,
    "PI": math.pi,
    "e": math.e,
    "sqrt": math.sqrt,
    "sin": math.sin,
    "cos": math.cos,
    "tan": math.tan,
    "exp": math.exp,
    "log": math.log,
    "ln": math.log,
    "abs": abs,
}


def strip_spice_braces(text: str) -> str:
    """Strip balanced outer SPICE parameter braces '{...}' if present."""
    txt = (text or "").strip()
    while len(txt) >= 2 and txt[0] == "{" and txt[-1] == "}":
        depth = 0
        wraps_all = True
        for i, ch in enumerate(txt):
            if ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
                if depth == 0 and i < len(txt) - 1:
                    wraps_all = False
                    break
        if wraps_all and depth == 0:
            txt = txt[1:-1].strip()
        else:
            break
    return txt


def expand_si_in_expr(text: str) -> str:
    """Expand SPICE SI suffixes inside a math expression (e.g. '1/(2*5k)' -> '1/(2*5000)')."""
    cleaned = strip_spice_braces(text)

    def _repl(m: re.Match[str]) -> str:
        full = m.group(0)
        val = parse_si_number(full)
        if val is None:
            return full
        if abs(val) >= 1e-3 and abs(val) < 1e9 and abs(val - round(val)) < 1e-12:
            return str(int(round(val)))
        return f"{val:.12g}"

    return _EMBEDDED_SI_RE.sub(_repl, cleaned)


def parse_si_number(text: str) -> Optional[float]:
    """Parse a single SPICE-style scalar value (e.g. '4.7k', '100n', '1Meg') to float."""
    if not text:
        return None
    m = _SI_NUM_RE.match(text.strip())
    if not m:
        return None
    base = float(m.group(1))
    suffix = m.group(2)
    if suffix:
        scale = _SI_SUFFIXES.get(suffix.lower())
        if scale is None:
            return None
        return base * scale
    return base


def parse_si_value(text: str) -> Optional[float]:
    """Parse a SPICE value, fraction, or pure numeric math expression (e.g. '{1/8}', '1/4', '4.7k')."""
    cleaned = strip_spice_braces(text)
    if not cleaned:
        return None
    direct = parse_si_number(cleaned)
    if direct is not None:
        return direct
    # Try safe pure-numeric expression evaluation (fractions, sqrt, pi, SI prefixes)
    expanded = expand_si_in_expr(cleaned).replace("^", "**")
    if not re.fullmatch(r"[\d\s.+\-*/()eEA-Za-z_,]+", expanded):
        return None
    # Reject SPICE multi-token source directives like 'DC 0 AC 1'
    if re.search(r"\b(dc|ac|pulse|pwl|sffm|am|noise)\b", expanded, re.IGNORECASE):
        return None
    try:
        val = eval(expanded, {"__builtins__": {}}, _SAFE_MATH_FUNCS)
        if isinstance(val, (int, float)) and math.isfinite(float(val)):
            return float(val)
    except Exception:
        return None
    return None


def format_lcapy_value_expr(text: str) -> Optional[str]:
    """Format a component value for Lcapy netlists, preserving exact fractions and functions."""
    cleaned = strip_spice_braces(text)
    if not cleaned:
        return None
    # Plain SI scalar like '4.7k', '100n', '2'
    scalar = parse_si_number(cleaned)
    if scalar is not None:
        if scalar == 0.0:
            return "0"
        if abs(scalar) >= 1e-3 and abs(scalar) < 1e9 and abs(scalar - round(scalar)) < 1e-12:
            return str(int(round(scalar)))
        return f"{scalar:.12g}"

    # Reject multi-token SPICE directives (handled separately for sources)
    if re.search(r"\b(dc|ac|pulse|pwl|sffm)\b", cleaned, re.IGNORECASE):
        return None

    # Exact fraction, radical, symbolic scaling, or time-domain function: wrap in { ... }
    expanded = expand_si_in_expr(cleaned).replace("^", "**")
    if re.fullmatch(r"[\d\s.+\-*/()A-Za-z_,]+", expanded):
        return f"{{{expanded}}}"
    return None


class _UnionFind:
    def __init__(self, n: int) -> None:
        self.parent = list(range(n))

    def find(self, x: int) -> int:
        while self.parent[x] != x:
            self.parent[x] = self.parent[self.parent[x]]
            x = self.parent[x]
        return x

    def unite(self, a: int, b: int) -> None:
        ra, rb = self.find(a), self.find(b)
        if ra != rb:
            self.parent[rb] = ra


class SymbolLibrary:
    """Loads Qucs-SE .sym.json definitions from standard, user, and project paths."""

    def __init__(self) -> None:
        self._symbols: Dict[str, Dict[str, Any]] = {}

    @staticmethod
    def default_search_paths() -> List[Path]:
        paths: List[Path] = []
        # 1. Repository / installed symbols relative to this package
        pkg_root = Path(__file__).resolve().parent.parent.parent
        repo_symbols = pkg_root / "symbols"
        if repo_symbols.is_dir():
            paths.append(repo_symbols)
        # 2. Installed share/qucs-se/symbols relative to share/qucs-se/python
        share_symbols = Path(__file__).resolve().parent.parent.parent / "symbols"
        if share_symbols.is_dir() and share_symbols not in paths:
            paths.append(share_symbols)
        # 3. User symbols directory (~/.local/share/qucs-se/symbols or %APPDATA%/Qucs-SE/symbols)
        try:
            home_dir = Path.home()
        except RuntimeError:
            home_dir = None
        if os.environ.get("XDG_DATA_HOME"):
            user_symbols = Path(os.environ["XDG_DATA_HOME"]) / "qucs-se" / "symbols"
            if user_symbols.is_dir():
                paths.append(user_symbols)
        elif home_dir is not None:
            user_symbols = home_dir / ".local" / "share" / "qucs-se" / "symbols"
            if user_symbols.is_dir():
                paths.append(user_symbols)
        if os.environ.get("APPDATA"):
            win_symbols = Path(os.environ["APPDATA"]) / "Qucs-SE" / "symbols"
            if win_symbols.is_dir() and win_symbols not in paths:
                paths.append(win_symbols)
        return paths

    def load_directory(self, directory: Path) -> int:
        if not directory.is_dir():
            return 0
        loaded = 0
        for sym_file in sorted(directory.rglob("*.sym.json")):
            try:
                data = json.loads(sym_file.read_text(encoding="utf-8"))
                sym_id = str(data.get("id", "")).strip()
                if sym_id:
                    self._symbols[sym_id] = data
                    loaded += 1
            except (OSError, json.JSONDecodeError):
                continue
        return loaded

    def load_paths(self, extra_paths: Optional[Sequence[str | Path]] = None) -> int:
        total = 0
        seen: set[Path] = set()
        for p in self.default_search_paths():
            rp = p.resolve()
            if rp not in seen:
                seen.add(rp)
                total += self.load_directory(rp)
        if extra_paths:
            for raw in extra_paths:
                if not raw:
                    continue
                p = Path(raw).expanduser()
                if p.is_dir():
                    rp = p.resolve()
                    if rp not in seen:
                        seen.add(rp)
                        total += self.load_directory(rp)
        return total

    def find(self, symbol_id: str) -> Optional[Dict[str, Any]]:
        return self._symbols.get(symbol_id)

    def __len__(self) -> int:
        return len(self._symbols)


@dataclass
class ResolvedComponent:
    id: str
    symbol_id: str
    designator: str
    x: float
    y: float
    rotation: int
    mirror_x: bool
    parameters: Dict[str, str]
    pin_nets: Dict[str, str]
    pin_coords: Dict[str, Tuple[float, float]]
    symbol: Optional[Dict[str, Any]] = None
    show_designator: bool = True
    show_value: bool = True
    comment: str = ""
    text_offset: Optional[Tuple[float, float]] = None

    @property
    def is_ground(self) -> bool:
        return bool(self.symbol and self.symbol.get("isGround", False))

    @property
    def is_power_rail(self) -> bool:
        return bool(self.symbol and self.symbol.get("isPowerRail", False))

    @property
    def value(self) -> str:
        val = self.parameters.get("value", "")
        if not val and self.symbol:
            val = str(self.symbol.get("spice", {}).get("defaultParams", {}).get("value", ""))
        return val

    @property
    def circuitikz_element(self) -> str:
        if not self.symbol:
            return ""
        return str(self.symbol.get("circuitikz", {}).get("element", "")).strip()

    @property
    def lcapy_prefix(self) -> str:
        if not self.symbol:
            return ""
        return str(self.symbol.get("circuitikz", {}).get("lcapyPrefix", "")).strip()

    @property
    def pin_order(self) -> List[str]:
        if not self.symbol:
            return list(self.pin_nets.keys())
        return [str(p.get("name", "")) for p in self.symbol.get("pins", [])]


@dataclass
class WireSegment:
    id: str
    x1: float
    y1: float
    x2: float
    y2: float
    net: str = ""


@dataclass
class NetLabel:
    id: str
    name: str
    x: float
    y: float
    net: str = ""
    text_offset: Optional[Tuple[float, float]] = None


@dataclass
class Schematic:
    title: str
    grid_step: int = 20
    components: List[ResolvedComponent] = field(default_factory=list)
    wires: List[WireSegment] = field(default_factory=list)
    labels: List[NetLabel] = field(default_factory=list)
    code_blocks: List[Dict[str, Any]] = field(default_factory=list)
    directives: List[str] = field(default_factory=list)
    nets: List[str] = field(default_factory=list)
    warnings: List[str] = field(default_factory=list)
    file_path: Optional[str] = None

    @classmethod
    def from_file(
        cls,
        file_path: str | Path,
        symbol_paths: Optional[Sequence[str | Path]] = None,
    ) -> "Schematic":
        path = Path(file_path).expanduser().resolve()
        data = json.loads(path.read_text(encoding="utf-8"))
        extra: List[str | Path] = list(symbol_paths or [])
        local_symbols = path.parent / "symbols"
        if local_symbols.is_dir():
            extra.append(local_symbols)
        sch = cls.from_dict(data, symbol_paths=extra)
        sch.file_path = str(path)
        return sch

    @classmethod
    def from_dict(
        cls,
        data: Dict[str, Any],
        symbol_paths: Optional[Sequence[str | Path]] = None,
        library: Optional[SymbolLibrary] = None,
    ) -> "Schematic":
        if library is None:
            library = SymbolLibrary()
            library.load_paths(symbol_paths)

        title = str(data.get("title", "Untitled Circuit"))
        grid_step = int(data.get("gridStep", 20))
        warnings: List[str] = []

        # 1. Intern unique grid points (mirrors NetlistGenerator::generate)
        point_index: Dict[Tuple[int, int], int] = {}
        points: List[Tuple[int, int]] = []

        def intern_point(gp: Tuple[int, int]) -> int:
            idx = point_index.get(gp)
            if idx is not None:
                return idx
            idx = len(points)
            point_index[gp] = idx
            points.append(gp)
            return idx

        wire_entries: List[Tuple[WireSegment, int, int, Tuple[int, int], Tuple[int, int]]] = []
        for raw_w in data.get("wires", []):
            x1 = float(raw_w.get("x1", 0.0))
            y1 = float(raw_w.get("y1", 0.0))
            x2 = float(raw_w.get("x2", 0.0))
            y2 = float(raw_w.get("y2", 0.0))
            pa = _to_grid_point(x1, y1)
            pb = _to_grid_point(x2, y2)
            ia = intern_point(pa)
            ib = intern_point(pb)
            seg = WireSegment(
                id=str(raw_w.get("id", "")),
                x1=x1,
                y1=y1,
                x2=x2,
                y2=y2,
            )
            wire_entries.append((seg, ia, ib, pa, pb))

        pin_refs: List[Tuple[int, str, int]] = []  # (comp_idx, pin_name, point_idx)
        ground_points: set[int] = set()
        label_refs: List[Tuple[Optional[int], str, int, bool]] = []  # (lbl_idx, name, pidx, synth)

        components: List[ResolvedComponent] = []
        for raw_c in data.get("components", []):
            cid = str(raw_c.get("id", ""))
            sid = str(raw_c.get("symbolId", ""))
            des = str(raw_c.get("designator", ""))
            cx = float(raw_c.get("x", 0.0))
            cy = float(raw_c.get("y", 0.0))
            rot = int(raw_c.get("rotation", 0))
            mirror_x = bool(raw_c.get("mirrorX", False))
            params = {str(k): str(v) for k, v in (raw_c.get("parameters") or {}).items()}
            text_off_raw = raw_c.get("textOffset")
            text_off = (
                (float(text_off_raw.get("x", 0.0)), float(text_off_raw.get("y", 0.0)))
                if isinstance(text_off_raw, dict)
                else None
            )

            sym = library.find(sid)
            pin_coords: Dict[str, Tuple[float, float]] = {}
            comp_idx = len(components)
            comp = ResolvedComponent(
                id=cid,
                symbol_id=sid,
                designator=des,
                x=cx,
                y=cy,
                rotation=rot,
                mirror_x=mirror_x,
                parameters=params,
                pin_nets={},
                pin_coords=pin_coords,
                symbol=sym,
                show_designator=bool(raw_c.get("showDesignator", True)),
                show_value=bool(raw_c.get("showValue", True)),
                comment=str(raw_c.get("comment", "")),
                text_offset=text_off,
            )
            components.append(comp)

            if sym is None:
                warnings.append(f"Unknown symbol '{sid}' for component '{des}'.")
                continue

            is_ground = bool(sym.get("isGround", False))
            is_power_rail = bool(sym.get("isPowerRail", False))
            rail_net = ""
            if is_power_rail:
                rail_net = (
                    params.get("net", "").strip()
                    or params.get("value", "").strip()
                    or str(sym.get("defaultNetName", "")).strip()
                    or des.strip()
                )

            for pin in sym.get("pins", []):
                pname = str(pin.get("name", ""))
                px, py = transform_symbol_point(
                    float(pin.get("x", 0.0)),
                    float(pin.get("y", 0.0)),
                    cx,
                    cy,
                    rot,
                    mirror_x,
                )
                pin_coords[pname] = (px, py)
                pidx = intern_point(_to_grid_point(px, py))
                pin_refs.append((comp_idx, pname, pidx))
                if is_ground:
                    ground_points.add(pidx)
                elif is_power_rail and rail_net:
                    if _is_ground_label(rail_net):
                        ground_points.add(pidx)
                    else:
                        label_refs.append((None, rail_net, pidx, True))

        labels: List[NetLabel] = []
        for raw_l in data.get("labels", []):
            name = str(raw_l.get("name", "")).strip()
            lx = float(raw_l.get("x", 0.0))
            ly = float(raw_l.get("y", 0.0))
            to_raw = raw_l.get("textOffset")
            t_off = (
                (float(to_raw.get("x", 0.0)), float(to_raw.get("y", 0.0)))
                if isinstance(to_raw, dict)
                else None
            )
            lbl = NetLabel(
                id=str(raw_l.get("id", "")),
                name=name,
                x=lx,
                y=ly,
                text_offset=t_off,
            )
            lidx = len(labels)
            labels.append(lbl)
            if not name:
                continue
            pidx = intern_point(_to_grid_point(lx, ly))
            label_refs.append((lidx, name, pidx, False))
            if _is_ground_label(name):
                ground_points.add(pidx)

        # 2. Union wire endpoints & T-junctions
        uf = _UnionFind(len(points))
        for _seg, ia, ib, pa, pb in wire_entries:
            uf.unite(ia, ib)
            for i, pt in enumerate(points):
                if i != ia and i != ib and _point_on_segment(pt, pa, pb):
                    uf.unite(ia, i)

        # 3. Unite ground roots and matching net labels
        first_ground_root: Optional[int] = None
        for gp in ground_points:
            if first_ground_root is None:
                first_ground_root = uf.find(gp)
            else:
                uf.unite(first_ground_root, gp)

        label_name_to_root: Dict[str, int] = {}
        for _lidx, name, pidx, _synth in label_refs:
            if _is_ground_label(name):
                continue
            if name not in label_name_to_root:
                label_name_to_root[name] = uf.find(pidx)
            else:
                uf.unite(label_name_to_root[name], pidx)

        # 4. Assign deterministic net names
        root_min_point: Dict[int, Tuple[int, int]] = {}
        root_labels: Dict[int, set[str]] = {}
        ground_roots: set[int] = set()

        for i, pt in enumerate(points):
            r = uf.find(i)
            key_pt = (pt[1], pt[0])  # matches GridPoint::operator< (y first, then x)
            cur = root_min_point.get(r)
            if cur is None or key_pt < cur:
                root_min_point[r] = key_pt

        for gp in ground_points:
            ground_roots.add(uf.find(gp))

        for _lidx, name, pidx, _synth in label_refs:
            r = uf.find(pidx)
            if _is_ground_label(name):
                ground_roots.add(r)
            else:
                root_labels.setdefault(r, set()).add(name)

        root_to_net: Dict[int, str] = {}
        unnamed_roots: List[Tuple[Tuple[int, int], int]] = []
        for r, min_pt in root_min_point.items():
            if r in ground_roots:
                root_to_net[r] = "0"
                continue
            lbls = root_labels.get(r)
            if lbls:
                sorted_lbls = sorted(lbls)
                if len(sorted_lbls) > 1:
                    warnings.append(
                        f"Multiple net labels shorted together: {', '.join(sorted_lbls)}"
                    )
                root_to_net[r] = sorted_lbls[0]
            else:
                unnamed_roots.append((min_pt, r))

        unnamed_roots.sort(key=lambda item: item[0])
        for auto_idx, (_pt, r) in enumerate(unnamed_roots, start=1):
            root_to_net[r] = f"N{auto_idx:03d}"

        for comp_idx, pname, pidx in pin_refs:
            components[comp_idx].pin_nets[pname] = root_to_net.get(uf.find(pidx), "NC")

        wires: List[WireSegment] = []
        for seg, ia, _ib, _pa, _pb in wire_entries:
            seg.net = root_to_net.get(uf.find(ia), "NC")
            wires.append(seg)

        for lidx, _name, pidx, synth in label_refs:
            if not synth and lidx is not None:
                labels[lidx].net = root_to_net.get(uf.find(pidx), "NC")

        # Collect sorted unique nets (user-named first, then N00x, then 0)
        all_nets_set = set(root_to_net.values())
        named_nets = sorted(
            n for n in all_nets_set if n != "0" and not re.match(r"^N\d{3,}$", n)
        )
        auto_nets = sorted(n for n in all_nets_set if re.match(r"^N\d{3,}$", n))
        nets = named_nets + auto_nets + (["0"] if "0" in all_nets_set else [])

        return cls(
            title=title,
            grid_step=grid_step,
            components=components,
            wires=wires,
            labels=labels,
            code_blocks=list(data.get("codeBlocks", [])),
            directives=[str(d) for d in data.get("directives", [])],
            nets=nets,
            warnings=warnings,
        )

    def component_by_designator(self, designator: str) -> Optional[ResolvedComponent]:
        for c in self.components:
            if c.designator == designator:
                return c
        return None


def load_schematic(
    file_path: str | Path,
    symbol_paths: Optional[Sequence[str | Path]] = None,
) -> Schematic:
    """Load a Qucs-SE .qse.json schematic and resolve all nets."""
    return Schematic.from_file(file_path, symbol_paths=symbol_paths)
