"""TeX / LaTeX / CircuiTikZ to SVG renderer via latex/pdflatex + dvisvgm."""

from __future__ import annotations

import os
import re
import shutil
import subprocess
import tempfile
from pathlib import Path
from typing import Any, Dict, Optional


def wrap_standalone(circuitikz_body: str, fg_hex: Optional[str] = None) -> str:
    """Wrap a CircuiTikZ body inside a standalone dvisvgm LaTeX document."""
    color_pkg = "\\usepackage{xcolor}\n" if fg_hex else ""
    color_cmd = f"\\color[HTML]{{{fg_hex.lstrip('#')}}}\n" if fg_hex else ""
    return (
        "\\documentclass[dvisvgm,border=4pt]{standalone}\n"
        "\\usepackage{amsmath,amssymb}\n"
        f"{color_pkg}"
        "\\usepackage{circuitikz}\n"
        "\\begin{document}\n"
        f"{color_cmd}"
        f"{circuitikz_body}"
        "\\end{document}\n"
    )


def render_tex_to_svg(
    tex_body: str,
    is_math: bool = False,
    fg_hex: Optional[str] = None,
    timeout_sec: int = 15,
    mode: str = "",
    preamble: str = "",
) -> Dict[str, Any]:
    """Compile a CircuiTikZ, math, or auto-detected LaTeX snippet to SVG via latex + dvisvgm."""
    latex_bin = shutil.which("latex")
    pdflatex_bin = shutil.which("pdflatex")
    dvisvgm_bin = shutil.which("dvisvgm")

    if not (latex_bin or pdflatex_bin):
        return {
            "ok": False,
            "svg": "",
            "error": "TeX compiler ('latex' or 'pdflatex') not found in PATH.",
        }
    if not dvisvgm_bin:
        return {
            "ok": False,
            "svg": "",
            "error": "'dvisvgm' not found in PATH. Install TeX Live or MiKTeX dvisvgm for SVG preview.",
        }

    stripped = tex_body.strip()
    if not stripped:
        return {"ok": False, "svg": "", "error": "Empty TeX snippet."}

    extra_pre = preamble.strip()
    color_pkg = "\\usepackage{xcolor}\n" if fg_hex else ""
    color_cmd = f"\\color[HTML]{{{fg_hex.lstrip('#')}}}\n" if fg_hex else ""

    def _assemble_doc(doc_class: str, needs_circuitikz: bool, body_content: str) -> str:
        if extra_pre and "\\documentclass" in extra_pre:
            pre_block = extra_pre + "\n"
            if fg_hex and "xcolor" not in pre_block:
                pre_block += color_pkg
            if needs_circuitikz and "circuitikz" not in pre_block:
                pre_block += "\\usepackage{circuitikz}\n"
            return (
                f"{pre_block}"
                "\\begin{document}\n"
                f"{color_cmd}"
                f"{body_content}\n"
                "\\end{document}\n"
            )
        base_pkgs = "" if ("amsmath" in extra_pre) else "\\usepackage{amsmath,amssymb}\n"
        ck_pkg = (
            "\\usepackage{circuitikz}\n"
            if (needs_circuitikz and "circuitikz" not in extra_pre)
            else ""
        )
        col_pkg = color_pkg if (fg_hex and "xcolor" not in extra_pre) else ""
        user_pre = (extra_pre + "\n") if extra_pre else ""
        return (
            f"{doc_class}\n"
            f"{base_pkgs}"
            f"{col_pkg}"
            f"{ck_pkg}"
            f"{user_pre}"
            "\\begin{document}\n"
            f"{color_cmd}"
            f"{body_content}\n"
            "\\end{document}\n"
        )

    if "\\documentclass" in stripped:
        full_tex = stripped
    elif mode == "auto":
        if "\\begin{circuitikz}" in stripped or "\\begin{tikzpicture}" in stripped:
            full_tex = _assemble_doc(
                "\\documentclass[dvisvgm,border=4pt]{standalone}", True, stripped
            )
        elif (
            re.search(
                r"\\begin\{(?:align|gather|equation|multline|eqnarray|flalign)\*?\}", stripped
            )
            or "$" in stripped
            or "\\[" in stripped
            or "\\(" in stripped
        ):
            full_tex = _assemble_doc(
                "\\documentclass[dvisvgm,border=4pt,varwidth]{standalone}", False, stripped
            )
        else:
            math_inner = stripped
            if "\\\\" in math_inner and "\\begin{" not in math_inner:
                env = "aligned" if "&" in math_inner else "gathered"
                math_inner = f"\\begin{{{env}}}\n{math_inner}\n\\end{{{env}}}"
            full_tex = _assemble_doc(
                "\\documentclass[dvisvgm,border=4pt]{standalone}",
                False,
                f"$\\displaystyle {math_inner}$",
            )
    elif is_math:
        full_tex = _assemble_doc(
            "\\documentclass[dvisvgm,border=4pt]{standalone}",
            False,
            f"$\\displaystyle {stripped}$",
        )
    else:
        full_tex = _assemble_doc(
            "\\documentclass[dvisvgm,border=4pt]{standalone}", True, stripped
        )

    sub_kwargs: Dict[str, Any] = {
        "capture_output": True,
        "text": True,
        "encoding": "utf-8",
        "errors": "replace",
        "timeout": timeout_sec,
    }
    if os.name == "nt":
        sub_kwargs["creationflags"] = getattr(subprocess, "CREATE_NO_WINDOW", 0)

    with tempfile.TemporaryDirectory(prefix="qucsse_tex_") as tmp:
        tmp_path = Path(tmp)
        tex_file = tmp_path / "preview.tex"
        dvi_file = tmp_path / "preview.dvi"
        svg_file = tmp_path / "preview.svg"
        tex_file.write_text(full_tex, encoding="utf-8")

        if latex_bin:
            cmd = [latex_bin, "-interaction=nonstopmode", "-halt-on-error", "preview.tex"]
        else:
            cmd = [
                pdflatex_bin,  # type: ignore[list-item]
                "-output-format=dvi",
                "-interaction=nonstopmode",
                "-halt-on-error",
                "preview.tex",
            ]
        try:
            proc = subprocess.run(cmd, cwd=tmp, **sub_kwargs)
        except subprocess.TimeoutExpired:
            return {"ok": False, "svg": "", "error": "LaTeX compilation timed out."}

        if proc.returncode != 0 or not dvi_file.exists():
            err_lines = [
                ln for ln in (proc.stdout + "\n" + proc.stderr).splitlines() if ln.startswith("!")
            ]
            msg = "\n".join(err_lines[:6]) or (
                proc.stdout[-400:] if proc.stdout else proc.stderr[-400:]
            )
            return {"ok": False, "svg": "", "error": f"LaTeX error:\n{msg.strip()}"}

        try:
            dvi_proc = subprocess.run(
                [
                    dvisvgm_bin,
                    "--no-fonts",
                    "-n",
                    "--exact-bbox",
                    "-o",
                    "preview.svg",
                    "preview.dvi",
                ],
                cwd=tmp,
                **sub_kwargs,
            )
        except subprocess.TimeoutExpired:
            return {"ok": False, "svg": "", "error": "dvisvgm conversion timed out."}

        if dvi_proc.returncode != 0 or not svg_file.exists():
            return {
                "ok": False,
                "svg": "",
                "error": f"dvisvgm failed: {dvi_proc.stderr.strip() or dvi_proc.stdout.strip()}",
            }

        svg_text = svg_file.read_text(encoding="utf-8")
        if fg_hex:
            fg_norm = "#" + fg_hex.lstrip("#").lower()
            marker = f"<!-- qucsse-fg:{fg_norm} -->"
            if "</svg>" in svg_text:
                svg_text = svg_text.replace("</svg>", f"{marker}\n</svg>", 1)
            else:
                svg_text += f"\n{marker}\n"
        return {
            "ok": True,
            "svg": svg_text,
            "error": "",
        }
