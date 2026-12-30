"""Automated unit tests for python/qucsse_py (schematic, raw_parser, lcapy_bridge, worker)."""

from __future__ import annotations

import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent
PYTHON_DIR = REPO_ROOT / "python"
if str(PYTHON_DIR) not in sys.path:
    sys.path.insert(0, str(PYTHON_DIR))

from qucsse_py import (  # noqa: E402
    NotebookKernel,
    generate_spice_netlist,
    load_raw,
    load_schematic,
    parse_si_value,
    run_symbolic_analysis,
    to_circuitikz,
    to_lcapy_netlist,
)
from qucsse_py.jupyter_adapter import _strip_ansi  # noqa: E402
from qucsse_py.notebook_kernel import parse_ngspice_measurements  # noqa: E402

try:
    import lcapy  # type: ignore # noqa: F401

    HAS_LCAPY = True
except ImportError:
    HAS_LCAPY = False

HAS_LATEX = bool((shutil.which("latex") or shutil.which("pdflatex")) and shutil.which("dvisvgm"))


class TestQucsSePythonPackage(unittest.TestCase):
    def test_si_value_parsing(self) -> None:
        self.assertAlmostEqual(parse_si_value("4.7k") or 0.0, 4700.0)
        self.assertAlmostEqual(parse_si_value("100n") or 0.0, 1e-7)
        self.assertAlmostEqual(parse_si_value("1Meg") or 0.0, 1e6)
        self.assertAlmostEqual(parse_si_value("1M") or 0.0, 1e-3)
        self.assertAlmostEqual(parse_si_value("1m") or 0.0, 1e-3)
        self.assertAlmostEqual(parse_si_value("2.2u") or 0.0, 2.2e-6)
        self.assertAlmostEqual(parse_si_value("10µF") or 0.0, 10e-6)
        self.assertAlmostEqual(parse_si_value("{1/8}") or 0.0, 0.125)
        self.assertAlmostEqual(parse_si_value("1/4") or 0.0, 0.25)
        self.assertAlmostEqual(parse_si_value("2*pi*500") or 0.0, 3141.592653589793)
        self.assertIsNone(parse_si_value("DC 0 AC 1"))
        self.assertIsNone(parse_si_value("2x"))
        self.assertIsNone(parse_si_value("1s"))
        self.assertIsNone(parse_si_value("100mil"))
        self.assertIsNone(parse_si_value("__import__('os').system('echo x')"))

    def test_load_starter_rc_schematic_and_nets(self) -> None:
        sch = load_schematic(REPO_ROOT / "examples" / "circuit.qse.json")
        self.assertEqual(sch.nets, ["in", "out", "0"])
        r1 = sch.component_by_designator("R1")
        self.assertIsNotNone(r1)
        assert r1 is not None
        self.assertEqual(r1.pin_nets["1"], "in")
        self.assertEqual(r1.pin_nets["2"], "out")

    def test_lcapy_netlist_symbolic_and_numeric(self) -> None:
        sch = load_schematic(REPO_ROOT / "examples" / "circuit.qse.json")
        sym_out = to_lcapy_netlist(sch, symbolic=True, include_hints=True)
        self.assertIn("V1 in 0; down", sym_out["netlist"])
        self.assertIn("R1 in out; right", sym_out["netlist"])
        self.assertIn("C1 out 0; down", sym_out["netlist"])
        self.assertIn("from lcapy import Circuit", sym_out["python_script"])

        num_out = to_lcapy_netlist(sch, symbolic=False, include_hints=False)
        self.assertIn("R1 in out 1000", num_out["netlist"])
        self.assertIn("C1 out 0 1e-09", num_out["netlist"])
        self.assertIn("L1 out 0 0.001", num_out["netlist"])

    def test_exact_coordinate_circuitikz_export(self) -> None:
        sch = load_schematic(REPO_ROOT / "examples" / "circuit.qse.json")
        ck = to_circuitikz(sch, symbolic=False, standalone=False)
        self.assertIn(r"\begin{circuitikz}", ck["latex"])
        self.assertIn(r"to[R, l={$R_{1}$}, a={$1\,\mathrm{k\Omega}$}]", ck["latex"])
        self.assertIn(r"node[ground]", ck["latex"])
        self.assertIn(r"\texttt{out}", ck["latex"])
        self.assertIn(r"\documentclass[dvisvgm,border=4pt]{standalone}", ck["standalone_latex"])

    def test_binary_raw_parser(self) -> None:
        header = (
            "Title: Test Raw\n"
            "Date: Today\n"
            "Plotname: Transient Analysis\n"
            "Flags: real\n"
            "No. Variables: 2\n"
            "No. Points: 3\n"
            "Variables:\n"
            "\t0\ttime\ttime\n"
            "\t1\tv(out)\tvoltage\n"
            "Binary:\n"
        ).encode("utf-8")
        payload = struct.pack("<6d", 0.0, 0.0, 1e-3, 2.5, 2e-3, 5.0)
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "test.raw"
            p.write_bytes(header + payload)
            ds = load_raw(p)
            self.assertEqual(len(ds), 1)
            plot = ds.tran
            self.assertIsNotNone(plot)
            assert plot is not None
            self.assertEqual(len(plot["v(out)"]), 3)
            self.assertAlmostEqual(float(plot["v(out)"][1]), 2.5)

    def test_worker_json_rpc_roundtrip(self) -> None:
        requests = (
            json.dumps({"id": 1, "method": "ping", "params": {}})
            + "\n"
            + json.dumps(
                {
                    "id": 2,
                    "method": "export_circuitikz",
                    "params": {
                        "schematic_path": str(REPO_ROOT / "examples" / "circuit.qse.json"),
                        "symbolic": True,
                    },
                }
            )
            + "\n"
            + json.dumps({"id": 3, "method": "shutdown", "params": {}})
            + "\n"
        )
        env = os.environ.copy()
        env["PYTHONPATH"] = str(PYTHON_DIR)
        env["PYTHONUTF8"] = "1"
        proc = subprocess.run(
            [sys.executable, "-u", "-m", "qucsse_py.worker"],
            input=requests,
            capture_output=True,
            text=True,
            env=env,
            timeout=10,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        lines = [json.loads(ln) for ln in proc.stdout.splitlines() if ln.strip()]
        self.assertEqual(len(lines), 3)
        self.assertTrue(lines[0]["ok"])
        self.assertIn("python_version", lines[0]["result"])
        self.assertTrue(lines[1]["ok"])
        self.assertIn(r"\begin{circuitikz}", lines[1]["result"]["latex"])
        self.assertTrue(lines[2]["ok"])

    @unittest.skipUnless(HAS_LCAPY, "lcapy not installed in test python interpreter")
    def test_lcapy_symbolic_transfer_and_impedance(self) -> None:
        sch = load_schematic(REPO_ROOT / "examples" / "circuit.qse.json")
        tr = run_symbolic_analysis(
            sch,
            analysis_type="transfer",
            node_pos="out",
            node_neg="0",
            in_pos="in",
            in_neg="0",
            symbolic=True,
        )
        self.assertTrue(tr["ok"], tr.get("error"))
        self.assertIn("C1*L1*R1*s**2 + L1*s + R1", tr["summary_text"])

        imp = run_symbolic_analysis(
            sch,
            analysis_type="impedance",
            node_pos="in",
            node_neg="0",
            symbolic=True,
            remove_port_sources=True,
            omega_value="1k",
            omega_unit="Hz",
        )
        self.assertTrue(imp["ok"], imp.get("error"))
        self.assertIn("R1", imp["summary_text"])
        self.assertIn("C1", imp["summary_text"])
        self.assertIn("Ω", imp["summary_text"])
        self.assertIn("∠", imp["summary_text"])

    @unittest.skipUnless(HAS_LCAPY, "lcapy not installed in test python interpreter")
    def test_exact_fractions_and_math_functions_in_lcapy(self) -> None:
        from qucsse_py.schematic import Schematic

        doc = {
            "title": "Fractions",
            "components": [
                {"id": "c1", "designator": "R1", "symbolId": "circuitikz:R", "x": 0, "y": 0, "rotation": 0, "mirrorX": False, "parameters": {"value": "2"}},
                {"id": "c2", "designator": "C1", "symbolId": "circuitikz:C", "x": 80, "y": 40, "rotation": 90, "mirrorX": False, "parameters": {"value": "{1/8}"}},
                {"id": "c3", "designator": "C2", "symbolId": "circuitikz:C", "x": 160, "y": 40, "rotation": 90, "mirrorX": False, "parameters": {"value": "1/4"}},
                {"id": "g1", "designator": "GND1", "symbolId": "circuitikz:ground", "x": 80, "y": 80, "rotation": 0, "mirrorX": False, "parameters": {}},
            ],
            "wires": [
                {"id": "w1", "x1": 40, "y1": 0, "x2": 160, "y2": 0},
                {"id": "w2", "x1": 80, "y1": 80, "x2": 160, "y2": 80},
            ],
            "labels": [{"id": "l1", "name": "a", "x": -40, "y": 0}],
        }
        sch = Schematic.from_dict(doc)
        res = run_symbolic_analysis(
            sch,
            analysis_type="impedance",
            node_pos="a",
            node_neg="0",
            symbolic=False,
            omega_value="4",
            omega_unit="rad/s",
        )
        self.assertTrue(res["ok"], res.get("error"))
        self.assertEqual(res["warnings"], [])
        self.assertIn("2 - 2*j/3", res["summary_text"])
        ck = to_circuitikz(sch, symbolic=False)
        self.assertIn(r"\frac{1}{8}", ck["latex"])

    @unittest.skipUnless(HAS_LCAPY, "lcapy not installed in test python interpreter")
    def test_kiss_lcapy_script_box_execution_and_variables(self) -> None:
        from qucsse_py import build_lcapy_script, run_lcapy_script

        sch = load_schematic(REPO_ROOT / "examples" / "circuit.qse.json")
        sch.code_blocks.append(
            {
                "title": "Transfer H(s)",
                "kind": "lcapy_code",
                "enabled": True,
                "order": 0,
                "code": (
                    "H = cct_sym.transfer('in', 0, 'out', 0)\n"
                    "show('H(s)', H(s).simplify())\n"
                    "eval_at('H', H, f='1k', unit='H')\n"
                ),
            }
        )
        built = build_lcapy_script(sch)
        self.assertIn("cct = Circuit(NETLIST)", built["script"])
        self.assertIn("cct_sym = Circuit(NETLIST_SYM)", built["script"])
        self.assertIn("H = cct_sym.transfer", built["script"])

        run = run_lcapy_script(built["script"], schematic=sch, render_svg=False)
        self.assertTrue(run["ok"], run.get("error"))
        self.assertIn("C1*L1*R1*s**2 + L1*s + R1", run["summary_text"])
        self.assertIn("dB", run["summary_text"])
        var_names = {v["name"] for v in run["variables"]}
        self.assertIn("H", var_names)
        self.assertIn("cct", var_names)
        self.assertIn("cct_sym", var_names)
        self.assertIn("draw", var_names)

    @unittest.skipUnless(HAS_LCAPY and HAS_LATEX, "lcapy and latex+dvisvgm required")
    def test_lcapy_draw_s_model_kill_and_thevenin(self) -> None:
        from qucsse_py import build_lcapy_script, run_lcapy_script

        sch = load_schematic(REPO_ROOT / "examples" / "circuit.qse.json")
        sch.code_blocks.append(
            {
                "title": "Diagrams",
                "kind": "lcapy_code",
                "enabled": True,
                "order": 0,
                "code": (
                    "draw('s-Domain Model', cct_sym.s_model())\n"
                    "cct_sym.kill().draw()\n"
                    "cct_sym.thevenin('out', 0).draw()\n"
                ),
            }
        )
        built = build_lcapy_script(sch)
        run = run_lcapy_script(built["script"], schematic=sch, fg_hex="#e6e6e6", render_svg=True)
        self.assertTrue(run["ok"], run.get("error"))
        self.assertEqual(len(run["diagrams"]), 3)
        sm_diag = run["diagrams"][0]
        self.assertEqual(sm_diag["title"], "s-Domain Model")
        self.assertIn("to[generic", sm_diag["latex"])
        self.assertIn("V_{1}(s)", sm_diag["latex"])
        self.assertIn(r"\frac{1}{C_{1} s}", sm_diag["latex"])
        for diag in run["diagrams"]:
            self.assertTrue(diag["ok"], diag.get("error"))
            self.assertIn("<svg", diag["svg"])

    @unittest.skipUnless(HAS_LCAPY and HAS_LATEX, "lcapy and latex+dvisvgm required")
    def test_lcapy_live_display_targets_and_auto_tex_svg(self) -> None:
        from qucsse_py import build_lcapy_script, run_lcapy_script
        from qucsse_py.lcapy_bridge import render_tex_to_svg

        sch = load_schematic(REPO_ROOT / "examples" / "circuit.qse.json")
        sch.code_blocks.append(
            {
                "title": "Analysis",
                "kind": "lcapy_code",
                "enabled": True,
                "order": 0,
                "code": (
                    "H = cct_sym.transfer('in', 0, 'out', 0)(s).simplify()\n"
                    "sm = cct_sym.s_model()\n"
                    "show('H(s)', H)\n"
                    "draw('s-Domain Model', sm)\n"
                ),
            }
        )
        built = build_lcapy_script(sch)
        run = run_lcapy_script(
            built["script"],
            schematic=sch,
            fg_hex="#e6e6e6",
            render_svg=True,
            display_targets=[
                {"id": "c-show", "mode": "show", "target": ""},
                {"id": "c-draw", "mode": "draw", "target": "s-Domain Model"},
                {"id": "c-vars", "mode": "variables", "variables": ["H"]},
                {"id": "c-var-diag", "mode": "variables", "variables": ["sm"]},
            ],
        )
        self.assertTrue(run["ok"], run.get("error"))
        updates = {u["id"]: u for u in run["display_updates"]}
        self.assertTrue(updates["c-show"]["ok"])
        self.assertIn("<svg", updates["c-show"]["svg"])
        self.assertTrue(updates["c-draw"]["ok"])
        self.assertTrue(updates["c-draw"]["is_diagram"])
        self.assertIn("<svg", updates["c-draw"]["svg"])
        self.assertTrue(updates["c-vars"]["ok"])
        self.assertIn(r"\frac", updates["c-vars"]["latex"])
        self.assertIn("<svg", updates["c-vars"]["svg"])
        self.assertTrue(updates["c-var-diag"]["ok"])
        self.assertTrue(updates["c-var-diag"]["is_diagram"])
        self.assertIn("<svg", updates["c-var-diag"]["svg"])

        tex_math = render_tex_to_svg(
            r"Z(\jw) = R + \frac{1}{\jw C} \\ |Z| = \sqrt{R^2 + (\omega C)^{-2}}",
            fg_hex="#e6e6e6",
            mode="auto",
            preamble="\\usepackage{amsmath,amssymb}\n\\newcommand{\\jw}{\\mathrm{j}\\omega}",
        )
        self.assertTrue(tex_math["ok"], tex_math.get("error"))
        self.assertIn("<svg", tex_math["svg"])

    def test_schematic_indexing_raw_dc_vs_ac_and_truncation(self) -> None:
        sch = load_schematic(REPO_ROOT / "examples" / "circuit.qse.json")
        self.assertIn("r1", sch)
        self.assertEqual(sch["r1"].value, "1k")
        with self.assertRaises(KeyError):
            _ = sch["NO_SUCH_PART"]

        # RawParser: 'DC transfer characteristic' must NOT match ds.ac; ASCII complex spacing works
        ascii_raw = (
            "Title: Multi\n"
            "Date: Tue Dec 29 2026\n"
            "Plotname: DC transfer characteristic\n"
            "Flags: real\n"
            "No. Variables: 2\n"
            "No. Points: 1\n"
            "Variables:\n"
            "\t0\tv-sweep\tvoltage\n"
            "\t1\tv(out)\tvoltage\n"
            "Values:\n"
            "0\t1.0\n"
            "\t0.5\n"
            "Title: Multi\n"
            "Plotname: AC Analysis\n"
            "Flags: complex\n"
            "No. Variables: 2\n"
            "No. Points: 1\n"
            "Variables:\n"
            "\t0\tfrequency\tfrequency\n"
            "\t1\tv(out)\tvoltage\n"
            "Values:\n"
            "0\t1000.0, 0.0\n"
            "\t0.5, -0.5\n"
        ).encode("utf-8")
        with tempfile.TemporaryDirectory() as tmp:
            p = Path(tmp) / "multi.raw"
            p.write_bytes(ascii_raw)
            ds = load_raw(p)
            self.assertIsNotNone(ds.dc)
            self.assertIsNotNone(ds.ac)
            assert ds.dc is not None and ds.ac is not None
            self.assertEqual(ds.dc.plot_name, "DC transfer characteristic")
            self.assertEqual(ds.dc.date, "Tue Dec 29 2026")
            self.assertEqual(ds.ac.plot_name, "AC Analysis")
            self.assertAlmostEqual(complex(ds.ac["v(out)"][0]).imag, -0.5)

            # Truncated binary raw raises ValueError
            trunc_hdr = (
                "Title: Trunc\n"
                "Plotname: Transient Analysis\n"
                "Flags: real\n"
                "No. Variables: 2\n"
                "No. Points: 5\n"
                "Variables:\n\t0\ttime\ttime\n\t1\tv(out)\tvoltage\n"
                "Binary:\n"
            ).encode("utf-8")
            trunc_p = Path(tmp) / "trunc.raw"
            trunc_p.write_bytes(trunc_hdr + struct.pack("<2d", 0.0, 1.0))
            with self.assertRaises(ValueError):
                load_raw(trunc_p)

    def test_notebook_kernel_ergonomics_directives_and_meas(self) -> None:
        sch_data = json.loads((REPO_ROOT / "examples" / "circuit.qse.json").read_text(encoding="utf-8"))
        # Add footer .model alongside .tran, then override directives: .model must survive!
        sch_data["codeBlocks"] = [
            {
                "id": "cb1",
                "title": "Sim & Model",
                "kind": "spice_code",
                "enabled": True,
                "placement": "footer",
                "order": 0,
                "code": ".model MYMOD D(IS=1e-14)\n.tran 5u 2m",
            }
        ]
        net = generate_spice_netlist(sch_data, directives=".ac dec 10 10 10k")
        self.assertIn(".model MYMOD D(IS=1e-14)", net)
        self.assertIn(".ac dec 10 10 10k", net)
        self.assertNotIn(".tran 5u 2m", net)
        self.assertEqual(net.lower().count(".end"), 1)

        # NotebookKernel get_param / set_param / partial sync_context preservation
        nk = NotebookKernel()
        nk.sync_context(schematic=sch_data, raw_path="/tmp/keep.raw", ngspice_path="/usr/bin/ng")
        nk.sync_context(fg_hex="#ffffff")
        self.assertEqual(nk.cached_context_kwargs()["raw_path"], "/tmp/keep.raw")
        self.assertEqual(nk.cached_context_kwargs()["ngspice_path"], "/usr/bin/ng")

        r = nk.exec_cell("val = get_param('r1')\nset_param('R1', '2.2k')\n(val, get_param('R1'))")
        self.assertTrue(r["ok"])
        self.assertIn("('1k', '2.2k')", r["outputs"][-1]["data"]["text/plain"])

        # .meas log parsing and ANSI stripping
        meas = parse_ngspice_measurements(
            "Measurements for AC Analysis\n"
            "fc_hz = 1.59155e+03 targ= 1.59e3\n"
            "gain_dc = -0.002\n"
            "Total analysis time = 0.01\n"
        )
        self.assertAlmostEqual(meas["fc_hz"], 1591.55)
        self.assertAlmostEqual(meas["gain_dc"], -0.002)
        self.assertEqual(_strip_ansi("\x1b[31mKeyError\x1b[0m"), "KeyError")

    def test_worker_fast_ping_and_interrupt_rpc(self) -> None:
        from qucsse_py.worker import _handle_ping

        t0 = time.perf_counter()
        info = _handle_ping({})
        elapsed = time.perf_counter() - t0
        self.assertLess(elapsed, 1.5)
        self.assertIn("packages", info)

        requests = (
            json.dumps({"id": 1, "method": "interrupt_kernel", "params": {}})
            + "\n"
            + json.dumps({"id": 2, "method": "shutdown", "params": {}})
            + "\n"
        )
        env = os.environ.copy()
        env["PYTHONPATH"] = str(PYTHON_DIR)
        env["PYTHONUTF8"] = "1"
        proc = subprocess.run(
            [sys.executable, "-u", "-m", "qucsse_py.worker"],
            input=requests,
            capture_output=True,
            text=True,
            env=env,
            timeout=10,
            check=False,
        )
        self.assertEqual(proc.returncode, 0, proc.stderr)
        lines = [json.loads(ln) for ln in proc.stdout.splitlines() if ln.strip()]
        self.assertEqual(len(lines), 2)
        self.assertTrue(lines[0]["ok"])
        self.assertTrue(lines[1]["ok"])


if __name__ == "__main__":
    unittest.main()
