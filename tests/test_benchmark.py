import csv
import subprocess
import sys
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
CSV_HEADER = [
    "timestamp",
    "commit hash",
    "depth",
    "nps opening",
    "nps middlegame",
    "nps endgame",
    "nps average",
]


def main():
    positions_file = ROOT / "scripts" / "benchmark_positions.fen"
    expected_positions = sum(
        1
        for line in positions_file.read_text(encoding="utf-8").splitlines()
        if line.strip() and not line.lstrip().startswith("#")
    )
    with tempfile.TemporaryDirectory() as temp_dir:
        csv_path = Path(temp_dir) / "benchmarks.csv"
        result = subprocess.run(
            [
                sys.executable,
                str(ROOT / "scripts" / "run_benchmark.py"),
                "--engine",
                str(ROOT / "build" / "chessd"),
                "--positions",
                str(positions_file),
                "--csv",
                str(csv_path),
                "--depth",
                "1",
            ],
            cwd=ROOT,
            capture_output=True,
            text=True,
            timeout=60,
        )
        if result.returncode != 0:
            raise AssertionError(f"benchmark failed:\n{result.stdout}{result.stderr}")
        if result.stdout.count(" nps=") != expected_positions:
            raise AssertionError("benchmark did not report every configured position")

        with csv_path.open(newline="", encoding="utf-8") as file:
            rows = list(csv.reader(file))
        if len(rows) != 2 or rows[0] != CSV_HEADER:
            raise AssertionError("benchmark CSV header or row count is incorrect")
        if len(rows[1]) != len(CSV_HEADER) or rows[1][2] != "1":
            raise AssertionError("benchmark CSV row has the wrong shape or depth")
        if any(int(value) < 0 for value in rows[1][3:]):
            raise AssertionError("benchmark NPS values must be non-negative integers")
        print(f"benchmark test passed for {expected_positions} positions")


if __name__ == "__main__":
    main()
