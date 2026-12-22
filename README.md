# Cache Simulator

## Compile and run

Compile with `make` or directly with g++ (C++11).

```sh
make
# Or
g++ -std=c++11 -O2 main.cpp -o main
```

Run the simulator with a trace file, optionally specifying a cache configuration and replacement policy.

```sh
./main cache_benchmarks_student/sanity/S01_sanity_basic.trace
./main -c cache_benchmarks_student/configs/sanity_cache.org -p LRU --verbose cache_benchmarks_student/sanity/S02_sanity_policy_diff.trace
./main --help
```

The default configuration uses 32-bit addresses, 4-byte blocks, 4 sets, and 2-way associativity with FIFO. The `-p` option also accepts `LRU` and `NRU`, and `--verbose` displays individual cache accesses.

## Automated benchmarks

`benchmark.py` checks all nine sanity test combinations, then evaluates FIFO, LRU, and NRU across the ten official benchmarks and four cache configurations. It displays progress and writes all 129 results to `benchmark_results.csv`.

With Python 3.6 or later and the `cache_benchmarks_student` directory in the project root, run either command below. The second assumes the simulator has already been compiled.

```sh
make benchmark
```
OR
```sh
python3 benchmark.py
```
