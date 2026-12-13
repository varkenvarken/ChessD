#!/usr/bin/env python3
import argparse
import bisect
import csv
import os
import re
import subprocess
from collections import Counter, defaultdict, deque
from pathlib import Path


ROOT_FUNCTION = "run_search"
POSITIONS_PHASES = {"opening", "middlegame", "endgame"}


def positive_depth(value):
    try:
        depth = int(value)
    except ValueError as exc:
        raise argparse.ArgumentTypeError("depth must be an integer from 1 to 7") from exc
    if not 1 <= depth <= 7:
        raise argparse.ArgumentTypeError("depth must be an integer from 1 to 7")
    return depth


def read_positions(path):
    positions = []
    with path.open(encoding="utf-8") as file:
        for line_number, line in enumerate(file, start=1):
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            phase, separator, fen = line.partition("|")
            phase, fen = phase.strip(), fen.strip()
            if not separator or phase not in POSITIONS_PHASES or not fen:
                raise ValueError(
                    f"{path}:{line_number}: expected phase|FEN for "
                    "opening, middlegame, or endgame"
                )
            positions.append((phase, fen))
    if not positions:
        raise ValueError(f"{path}: no benchmark positions found")
    return positions


def send_command(engine, command):
    if engine.stdin is None:
        raise RuntimeError("engine stdin is unavailable")
    engine.stdin.write(command + "\n")
    engine.stdin.flush()


def read_line(engine):
    if engine.stdout is None:
        raise RuntimeError("engine stdout is unavailable")
    line = engine.stdout.readline()
    if not line:
        raise RuntimeError(f"engine exited unexpectedly (status {engine.poll()})")
    return line.strip()


def wait_for_response(engine, expected):
    while True:
        if read_line(engine) == expected:
            return


def run_searches(engine_path, positions, depth, counts_path):
    env = os.environ.copy()
    env["CHESSD_CALLGRAPH_COUNTS"] = str(counts_path)
    engine = subprocess.Popen(
        [str(engine_path)],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        text=True,
        bufsize=1,
        env=env,
    )
    try:
        send_command(engine, "uci")
        wait_for_response(engine, "uciok")
        send_command(engine, "isready")
        wait_for_response(engine, "readyok")

        for index, (_, fen) in enumerate(positions, start=1):
            send_command(engine, f"position fen {fen}")
            send_command(engine, f"go depth {depth}")
            while True:
                line = read_line(engine)
                if line.startswith("info string invalid"):
                    raise RuntimeError(f"engine rejected benchmark position: {line}")
                if line.startswith("bestmove "):
                    break
            print(f"Completed instrumented search {index}/{len(positions)}")

        send_command(engine, "quit")
        if engine.stdin is not None:
            engine.stdin.close()
        status = engine.wait(timeout=30)
        if status != 0:
            raise RuntimeError(f"instrumented engine exited with status {status}")
    finally:
        if engine.poll() is None:
            engine.terminate()
            try:
                engine.wait(timeout=5)
            except subprocess.TimeoutExpired:
                engine.kill()
                engine.wait()
        if engine.stdin is not None and not engine.stdin.closed:
            engine.stdin.close()
        if engine.stdout is not None:
            engine.stdout.close()


def read_raw_counts(path):
    counts = Counter()
    with path.open(newline="", encoding="utf-8") as file:
        reader = csv.DictReader(file)
        if reader.fieldnames != ["function", "call_site", "count"]:
            raise ValueError(f"{path}: unexpected call-count CSV header")
        for row in reader:
            try:
                function = int(row["function"], 16)
                call_site = int(row["call_site"], 16)
                count = int(row["count"])
            except (TypeError, ValueError) as exc:
                raise ValueError(f"{path}: malformed call-count row") from exc
            if function <= 0 or count <= 0:
                raise ValueError(f"{path}: invalid address or call count")
            counts[(function, call_site)] += count
    if not counts:
        raise ValueError(f"{path}: no function calls were recorded")
    return counts


def read_function_symbols(binary):
    result = subprocess.run(
        ["nm", "-n", "--defined-only", str(binary)],
        check=True,
        capture_output=True,
        text=True,
    )
    symbols = []
    for line in result.stdout.splitlines():
        fields = line.split(maxsplit=2)
        if len(fields) == 3:
            try:
                address = int(fields[0], 16)
            except ValueError:
                continue
            if fields[1] in {"T", "t", "W", "w"}:
                symbols.append((address, fields[2]))
    symbols.sort()
    if not symbols:
        raise ValueError(f"{binary}: nm found no function symbols")

    segments = subprocess.run(
        ["readelf", "-W", "-l", str(binary)],
        check=True,
        capture_output=True,
        text=True,
    )
    executable_ranges = []
    for line in segments.stdout.splitlines():
        fields = line.split()
        if len(fields) < 8 or fields[0] != "LOAD":
            continue
        flags = "".join(fields[6:-1])
        if "E" not in flags:
            continue
        start = int(fields[2], 16)
        size = int(fields[5], 16)
        executable_ranges.append((start, start + size))
    if not executable_ranges:
        raise ValueError(f"{binary}: readelf found no executable load segment")
    return symbols, executable_ranges


def is_executable_address(address, executable_ranges):
    return any(start <= address < end for start, end in executable_ranges)


def find_symbol(address, symbols, addresses, executable_ranges):
    if not is_executable_address(address, executable_ranges):
        return None
    index = bisect.bisect_right(addresses, address) - 1
    if index < 0:
        return None
    return symbols[index][1]


def aggregate_edges(raw_counts, symbol_table):
    symbols, executable_ranges = symbol_table
    addresses = [address for address, _ in symbols]
    edges = Counter()
    for (function, call_site), count in raw_counts.items():
        caller = find_symbol(call_site - 1, symbols, addresses, executable_ranges)
        callee = find_symbol(function, symbols, addresses, executable_ranges)
        if caller and callee:
            edges[(caller, callee)] += count
    return edges


def rooted_edges(edges, root):
    children = defaultdict(set)
    for caller, callee in edges:
        children[caller].add(callee)

    reachable = set()
    pending = deque([root])
    while pending:
        caller = pending.popleft()
        if caller in reachable:
            continue
        reachable.add(caller)
        pending.extend(children[caller] - reachable)

    return Counter({
        edge: count for edge, count in edges.items()
        if edge[0] in reachable and edge[1] in reachable
    })


def render_markdown(edges, depth, position_count):
    nodes = sorted({name for edge in edges for name in edge})
    ids = {name: f"f{index}" for index, name in enumerate(nodes)}
    lines = [
        "# Engine call graph",
        "",
        f"Generated from {position_count} benchmark positions at search depth "
        f"{depth}, using a separate GCC-instrumented build.",
        "",
        "Each edge is an exact count of entries into the callee from that "
        "instrumented caller, aggregated across call sites. Inlining and "
        "sibling-call optimization were disabled so function boundaries are "
        "countable. These counts describe the instrumented build and workload, "
        "not the optimized engine's runtime or performance.",
        "",
        "## Mermaid diagram",
        "",
        "```mermaid",
        "flowchart TD",
    ]
    for name in nodes:
        lines.append(f'    {ids[name]}["{name}"]')
    for (caller, callee), count in sorted(
        edges.items(), key=lambda item: (item[0][0], item[0][1])
    ):
        lines.append(
            f"    {ids[caller]} -->|{count:,}| {ids[callee]}"
        )
    lines.extend([
        "```",
        "",
        "## Call counts",
        "",
        "| Caller | Callee | Invocations |",
        "| --- | --- | ---: |",
    ])
    for (caller, callee), count in sorted(
        edges.items(), key=lambda item: (-item[1], item[0][0], item[0][1])
    ):
        lines.append(f"| `{caller}` | `{callee}` | {count:,} |")
    lines.append("")
    return "\n".join(lines)


def main():
    parser = argparse.ArgumentParser(
        description="Create an exact, instrumented engine call graph"
    )
    parser.add_argument("--engine", type=Path, required=True)
    parser.add_argument("--positions", type=Path, required=True)
    parser.add_argument("--depth", type=positive_depth, default=7)
    parser.add_argument("--counts", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()

    try:
        positions = read_positions(args.positions)
        args.counts.parent.mkdir(parents=True, exist_ok=True)
        run_searches(args.engine, positions, args.depth, args.counts)
        raw_counts = read_raw_counts(args.counts)
        symbols = read_function_symbols(args.engine)
        edges = rooted_edges(aggregate_edges(raw_counts, symbols), ROOT_FUNCTION)
        if not edges:
            raise ValueError(f"no instrumented call edges found below {ROOT_FUNCTION}")
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(
            render_markdown(edges, args.depth, len(positions)),
            encoding="utf-8",
        )
        print(f"Wrote exact call graph to {args.output}")
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as exc:
        parser.exit(1, f"callgraph: {exc}\n")


if __name__ == "__main__":
    main()
