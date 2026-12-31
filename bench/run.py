"""Run event loop benchmarks in turn and compare the engines (see README.md)."""

import argparse
import json
import statistics
import subprocess
from collections import defaultdict
from pathlib import Path

# Values below this are rounding, not a difference.
SMALL = 0.02


def check_engine(binary: Path, engine: str) -> None:
    """The linked code must be the engine that the program says it has."""
    names = subprocess.run(
        ["nm", binary], capture_output=True, text=True, check=True
    ).stdout
    # A stripped program has no names and proves nothing.
    if "W3comW3rsmW4exec" not in names:
        raise ValueError(f"{binary} has no symbols, so its engine is unknown")
    if ("5boost4asio" in names) != (engine == "asio"):
        raise ValueError(f"{binary} does not contain the {engine} engine")


def run_once(binary: Path, only: str) -> dict:
    command = [binary, "--benchmark_format=json", f"--benchmark_filter={only}"]
    done = subprocess.run(command, stdout=subprocess.PIPE, text=True, check=True)
    report = json.loads(done.stdout)
    for row in report["benchmarks"]:
        if row.get("error_occurred"):
            raise ValueError(f"{binary}: {row['name']}: {row['error_message']}")
    if not report["benchmarks"]:
        raise ValueError(f"{binary}: no case matches {only}")
    # Saved runs may be published.
    for private in ("host_name", "executable"):
        report["context"].pop(private, None)
    return report


def middle_half(values: list[float]) -> tuple[float, float, float]:
    if len(values) < 2:
        return values[0], values[0], values[0]
    low, middle, high = statistics.quantiles(values, n=4, method="inclusive")
    return low, middle, high


def number(value: float) -> str:
    return f"{value:.2f}" if value < 10 else f"{value:,.0f}"


def table(reports: list[dict]) -> list[str]:
    seen: dict = defaultdict(lambda: defaultdict(list))
    for report in reports:
        context = report["context"]
        for row in report["benchmarks"]:
            case = row["name"].split("/iterations:")[0]
            for metric in report["metrics"]:
                if metric in row:
                    key = (case, metric, context["compiler"])
                    seen[key][context["engine"]].append(row[metric])
    lines = [
        "| Case | Metric | Compiler | Asio | Native | Native − Asio |",
        "|---|---|---|---:|---:|---:|",
    ]
    for (case, metric, compiler), engines in seen.items():
        if engines.keys() != {"asio", "native"}:
            continue
        cells, spans = [], []
        for engine in ("asio", "native"):
            low, middle, high = middle_half(engines[engine])
            spans.append((low, middle, high))
            cells.append(
                number(middle)
                if high - low < SMALL
                else f"{number(middle)} ({number(low)} to {number(high)})"
            )
        (a_low, a, a_high), (n_low, n, n_high) = spans
        if abs(n - a) < SMALL:
            verdict = "same"
        elif n_low <= a_high and a_low <= n_high:
            verdict = "within the spread"
        else:
            verdict = f"{(n - a) / a:+.0%}" if a else f"{n - a:+.2f}"
        lines.append(
            f"| {case} | {metric} | {compiler} | {cells[0]} | {cells[1]} | {verdict} |"
        )
    return lines


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("binaries", nargs="*", type=Path)
    parser.add_argument("--rounds", type=int, default=10)
    parser.add_argument("--filter", default=".")
    parser.add_argument("--save", type=Path, help="append each run as one JSON line")
    parser.add_argument("--load", type=Path, nargs="*", default=[], help="saved runs")
    args = parser.parse_args()

    reports = [
        json.loads(line) for path in args.load for line in path.read_text().splitlines()
    ]
    for turn in range(args.rounds if args.binaries else 0):
        # Neither engine always runs first.
        order = args.binaries if turn % 2 == 0 else args.binaries[::-1]
        for binary in order:
            report = run_once(binary, args.filter)
            if turn == 0:
                check_engine(binary, report["context"]["engine"])
            skip = {"iterations", "real_time", "cpu_time", "repetition_index"}
            report["metrics"] = sorted(
                {
                    key
                    for row in report["benchmarks"]
                    for key, value in row.items()
                    if isinstance(value, float) and key not in skip
                }
            )
            reports.append(report)
            if args.save:
                with args.save.open("a") as out:
                    out.write(json.dumps(report) + "\n")
    # Host names are not saved. Processors and caches tell most machines apart.
    machines = {
        json.dumps([report["context"][key] for key in ("num_cpus", "caches")])
        for report in reports
    }
    if len(machines) > 1:
        raise SystemExit("the runs come from different machines, load them separately")
    loads = [report["context"]["load_avg"][0] for report in reports]
    print(f"{len(reports)} runs, load {min(loads):.1f} to {max(loads):.1f}\n")
    print("\n".join(table(reports)))


if __name__ == "__main__":
    main()
