import csv
import subprocess
import sys
from itertools import product
from pathlib import Path


ROOT = Path(__file__).resolve().parent
PROGRAM = ROOT / "main"
BENCHMARK_DIR = ROOT / "cache_benchmarks_student"
CONFIG_DIR = BENCHMARK_DIR / "configs"
OUTPUT = ROOT / "benchmark_results.csv"
FORMAL_CONFIGS = (
    CONFIG_DIR / "formal_16KiB_4way.org",
    CONFIG_DIR / "formal_256KiB_8way.org",
    CONFIG_DIR / "formal_4KiB_4way.org",
    CONFIG_DIR / "formal_64KiB_8way.org",
)
POLICIES = ("FIFO", "LRU", "NRU")
PROGRESS_WIDTH = 30


def read_sanity_results(path):
    expected = {}
    for line in path.read_text().splitlines():
        fields = line.split()
        if len(fields) == 5 and fields[1] in POLICIES:
            benchmark, policy, accesses, hits, misses = fields
            expected[benchmark, policy] = (int(accesses), int(hits), int(misses))
    return expected


def run_cache(config, trace, policy):
    trace_path = BENCHMARK_DIR / trace["path"]
    output = subprocess.check_output(
        [str(PROGRAM), "--config", str(config), "--policy", policy, str(trace_path)],
        universal_newlines=True
    )
    summary = {}
    for line in output.splitlines():
        if ":" in line:
            key, value = line.split(":", 1)
            summary[key.strip()] = value.strip()

    accesses = int(summary["Total accesses"])
    hits = int(summary["Hits"])
    misses = int(summary["Misses"])
    cost = int(summary["Cost"])
    if (summary["Policy"] != policy or accesses != int(trace["access_count"])
            or hits + misses != accesses or cost != misses):
        raise ValueError(f"Invalid statistics for {trace['id']}, {policy}, {config.name}")

    return {
        "group": trace["group"],
        "benchmark": trace["id"],
        "trace": trace["path"],
        "config": config.name,
        "policy": policy,
        "address_bits": int(summary["Address bits"]),
        "block_size_bytes": int(summary["Block size"].split()[0]),
        "sets": int(summary["Sets"]),
        "associativity": int(summary["Associativity"]),
        "cache_size_bytes": int(summary["Cache size"].split()[0]),
        "accesses": accesses,
        "hits": hits,
        "misses": misses,
        "hit_rate_percent": float(summary["Hit rate"].rstrip("%")),
        "miss_rate_percent": float(summary["Miss rate"].rstrip("%")),
        "cost": cost,
    }


def show_progress(completed, total, status):
    filled = PROGRESS_WIDTH * completed // total if total else PROGRESS_WIDTH
    bar = "#" * filled + "-" * (PROGRESS_WIDTH - filled)
    end = "\r" if sys.stdout.isatty() and completed < total else "\n"
    print(f"[{bar}] {completed:2}/{total}  {status:<40}", end=end, flush=True)


def main():
    with (BENCHMARK_DIR / "manifest.csv").open(newline="") as file:
        traces = list(csv.DictReader(file))

    sanity_traces = [trace for trace in traces if trace["group"] == "sanity"]
    formal_traces = [trace for trace in traces if trace["group"] == "formal"]

    results = []
    sanity_config = CONFIG_DIR / "sanity_cache.org"
    expected = read_sanity_results(BENCHMARK_DIR / "sanity" / "expected_results.txt")

    # Sanity test
    for trace, policy in product(sanity_traces, POLICIES):
        row = run_cache(sanity_config, trace, policy)
        actual = (row["accesses"], row["hits"], row["misses"])
        reference = expected[trace["id"], policy]
        if actual != reference:
            raise ValueError(
                f"Sanity check failed for {trace['id']}, {policy}: "
                f"expected {reference}, got {actual}"
            )
        results.append(row)
    print(f"Sanity checks passed ({len(results)} runs)", flush=True)

    # Benchmark
    total_runs = len(formal_traces) * len(POLICIES)
    for config in FORMAL_CONFIGS:
        print(config.name, flush=True)
        for completed, (trace, policy) in enumerate(product(formal_traces, POLICIES)):
            status = f"{Path(trace['path']).name} | {policy}"
            show_progress(completed, total_runs, status)
            results.append(run_cache(config, trace, policy))
        show_progress(total_runs, total_runs, "Completed")

    # Output results to a csv file.
    with OUTPUT.open("w", newline="") as file:
        writer = csv.DictWriter(file, fieldnames=results[0].keys())
        writer.writeheader()
        writer.writerows(results)
    print(f"Saved {len(results)} results to {OUTPUT}")


if __name__ == "__main__":
    main()
