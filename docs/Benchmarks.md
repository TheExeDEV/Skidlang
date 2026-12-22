# Benchmarks

The same program is written in [SkidLang](../benchmarks/Benchmark.skid), [C++](../benchmarks/Benchmark.cpp) and [Rust](../benchmarks/Benchmark.rs). Times are in milliseconds, lower is better. Every number is the best of three runs.

| Test | SkidLang 0.0.1 | C++ (GCC 13) | Rust 1.97 |
| --- | ---: | ---: | ---: |
| Five-body simulation | 215 | 287 | 288 |
| Primes up to 50 million | 369 | 332 | 335 |
| Matrix multiplication, 600 x 600 | 76 | 68 | 103 |
| Heap trees | 406 | 467 | 554 |
| Sorting 5 million numbers | 230 | 549 | 225 |
| Map with number keys | 260 | 632 | 502 |
| Map with text keys | 453 | 351 | 833 |
| Virtual calls | 172 | 232 | 279 |

## Conditions

- Measured on 2026-12-21 on an Intel Xeon at 2.10 GHz, as Windows programs under Wine on Linux. Results on Windows will differ, mostly in the tests that allocate memory.
- SkidLang: `skid build --release`, with index checks on.
- C++: `-O3 -march=x86-64-v2 -std=c++20 -static`, standard containers.
- Rust: `-C opt-level=3 -C target-cpu=x86-64-v2 -C codegen-units=1`, standard containers, `sort_unstable`.
- The maps use different designs and hash functions. Rust protects its maps against chosen keys, SkidLang and C++ do not.
