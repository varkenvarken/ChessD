import importlib.util
import tempfile
import unittest
from collections import Counter
from pathlib import Path


SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "run_callgraph.py"
SPEC = importlib.util.spec_from_file_location("run_callgraph", SCRIPT)
CALLGRAPH = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(CALLGRAPH)


class CallgraphTests(unittest.TestCase):
    def test_depth_is_limited_to_seven(self):
        self.assertEqual(CALLGRAPH.positive_depth("7"), 7)
        with self.assertRaises(CALLGRAPH.argparse.ArgumentTypeError):
            CALLGRAPH.positive_depth("8")

    def test_raw_counts_and_symbol_resolution(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "counts.csv"
            path.write_text(
                "function,call_site,count\n"
                "200,110,5\n"
                "300,210,3\n",
                encoding="utf-8",
            )
            raw = CALLGRAPH.read_raw_counts(path)

        symbol_table = (
            [(0x100, "run_search"), (0x200, "search_position"),
             (0x300, "negamax")],
            [(0x100, 0x400)],
        )
        edges = CALLGRAPH.aggregate_edges(raw, symbol_table)
        self.assertEqual(edges[("run_search", "search_position")], 5)
        self.assertEqual(edges[("search_position", "negamax")], 3)

    def test_graph_is_trimmed_to_root_and_contains_invocation_table(self):
        edges = Counter({
            ("run_search", "search_position"): 10,
            ("search_position", "negamax"): 8,
            ("negamax", "negamax"): 4,
            ("unrelated", "helper"): 99,
        })
        rooted = CALLGRAPH.rooted_edges(edges, "run_search")
        document = CALLGRAPH.render_markdown(rooted, 7, 32)

        self.assertNotIn("unrelated", document)
        self.assertIn("```mermaid", document)
        self.assertIn("| Caller | Callee | Invocations |", document)
        self.assertIn("| `run_search` | `search_position` | 10 |", document)


if __name__ == "__main__":
    unittest.main()
