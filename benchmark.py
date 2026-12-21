import csv
import subprocess
from pathlib import Path


ROOT = Path(__file__).resolve().parent
PROGRAM = ROOT / "main"
BENCHMARK_DIR = ROOT / "cache_benchmarks_student"
OUTPUT = ROOT / "benchmark_results.csv"
FORMAL_CONFIGS = (
    BENCHMARK_DIR / "configs" / "formal_16KiB_4way.org",
    BENCHMARK_DIR / "configs" / "formal_256KiB_8way.org",
    BENCHMARK_DIR / "configs" / "formal_4KiB_4way.org",
    BENCHMARK_DIR / "configs" / "formal_64KiB_8way.org",
)
POLICIES = ("FIFO", "LRU", "NRU")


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
        [PROGRAM, "--config", config, "--policy", policy, trace_path], text=True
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


def main():
    with (BENCHMARK_DIR / "manifest.csv").open(newline="") as file:
        traces = list(csv.DictReader(file))

    sanity_traces = [trace for trace in traces if trace["group"] == "sanity"]
    formal_traces = [trace for trace in traces if trace["group"] == "formal"]
    # if len(sanity_traces) != 3 or len(formal_traces) != 10:
        # raise ValueError("Expected 3 sanity traces and 10 formal benchmarks")

    # Sanity check
    results = []
    sanity_config = BENCHMARK_DIR / "configs" / "sanity_cache.org"
    expected = read_sanity_results(BENCHMARK_DIR / "sanity" / "expected_results.txt")
    
    for trace in sanity_traces:
        for policy in POLICIES:
            row = run_cache(sanity_config, trace, policy)
            actual = (row["accesses"], row["hits"], row["misses"])
            reference = expected[trace["id"], policy]
            if actual != reference:
                raise ValueError(f"Sanity check failed for {trace['id']}, {policy}: "
                                 f"expected {reference}, got {actual}")
            results.append(row)
    print(f"Sanity checks passed ({len(results)} runs)", flush=True)

 
    if not FORMAL_CONFIGS:
        raise ValueError("No formal cache configurations found")
    
    for config in FORMAL_CONFIGS:
        for trace in formal_traces:
            for policy in POLICIES:
                results.append(run_cache(config, trace, policy))
        print(f"{config.name}: completed {len(formal_traces) * len(POLICIES)} runs", flush=True)

    # Publish results only after all experiments and sanity checks succeed.
    with OUTPUT.open("w", newline="") as file:
        writer = csv.DictWriter(file, fieldnames=list(results[0]))
        writer.writeheader()
        writer.writerows(results)
    print(f"Saved {len(results)} results to {OUTPUT}")


if __name__ == "__main__":
    main()
