# qucsse-py — Companion Python Package for Qucs-SE

`qucsse_py` is the MIT-licensed Python bridge bundled with **Qucs-SE**. It provides:

- **Schematic loader (`qucsse_py.schematic`)**: Parses `.qse.json` schematics and `.sym.json` libraries with the exact same net-connectivity rules as Qucs-SE's C++ `NetlistGenerator`.
- **NGSpice `.raw` reader (`qucsse_py.raw_parser`)**: Reads binary and ASCII NGSpice `.raw` datasets (real and complex, multi-plot) into NumPy arrays (or pure-Python lists if NumPy is not installed).
- **Lcapy & CircuiTikZ bridge (`qucsse_py.lcapy_bridge`)**:
  - Generates clean **Lcapy** netlists and ready-to-run symbolic analysis Python scripts.
  - Runs live symbolic circuit analysis via **Lcapy** ($Z(s)$, $Z(j\omega)$, $H(s)$, $V(s)$, Thévenin, Norton, nodal equations).
  - Exports geometry-faithful **LaTeX / CircuiTikZ** diagrams directly from Qucs-SE schematic coordinates (works even without Lcapy installed).
  - Compiles LaTeX / CircuiTikZ snippets to crisp SVG previews via `latex`/`pdflatex` + `dvisvgm`.
- **JSON-RPC Worker (`qucsse_py.worker`)**: Persistent stdin/stdout worker invoked by Qucs-SE's C++ `PythonBridge` using any user-selected Python interpreter or virtualenv.

## Editable Installation (Optional)

Qucs-SE loads `python/` directly via `PYTHONPATH`, so no installation is required for in-app use. To import `qucsse_py` from external scripts or Jupyter notebooks:

```bash
pip install -e ./python
# With full symbolic & plotting stack:
pip install -e "./python[lcapy,notebook]"
```
