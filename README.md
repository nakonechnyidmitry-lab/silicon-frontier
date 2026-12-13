# silicon-frontier

Pushing chip logic past the 2026 frontier: formally verified LUT-6 (`K <= 6`) combinational netlists for the [EPFL Combinational Benchmark Suite](https://github.com/lsils/benchmarks) (commit `82d8cc69`).

**Author:** Dmitry Nakonechnyi (Faculty of Computational Mathematics and Cybernetics, Lomonosov Moscow State University)

## Results

Checked with Berkeley ABC 1.01 (`read_blif <file>; &get -m; &ps` and `print_stats`). All files preserve exact upstream `.model`, `.inputs`, and `.outputs` names and order, with zero latches and max fan-in 6.

| Circuit | Track | LUTs / levels (`&ps`) | `print_stats` | Published 2026 | Open PR ref (#90) | Verification |
| --- | --- | ---: | ---: | ---: | --- | --- |
| `max` | depth | 1,504 / **5** | 1,504 / 5 | 1,006 / 6 | 804 / 6 (#109) | `abc cec` (4.09 s) |
| `sin` | depth | 407,993 / **9** | 407,995 / 9 | 666,529 / 10 | 706,569 / 9 (#110) | Exhaustive 2^24 x 25 (34.25 s, 0 err) |
| `voter` | depth | 1,190 / **10** | 1,191 / 10 | 1,325 / 11 | 1,197 / 11 (#89, stock-ABC) | `abc cec` (27.40 s) |
| `multiplier` | depth | 6,583 / **24** | 6,584 / 24 | 6,381 / 25 | 5,280 / 25 (#91, stock-ABC) | `abc cec` (11.32 s) |
| `voter` | size | **1,039** / 15 | 1,039 / 15 | 1,145 / 33 | 1,046 / 16 (#109, stock-ABC) | `abc cec` (11.62 s) |
| `div` | size | **3,059** / 1,089 | 3,123 / 1,089 | 3,082 / 1,528 | 3,081 / 1,344 (#58, stock-ABC) | `abc cec` (14.04 s) |
| `sqrt` | size | **2,946** / 1,084 | 2,946 / 1,084 | 2,958 / 1,440 | 2,957 / 1,307 (#58, stock-ABC) | `abc cec` (16.57 s) |

`max` (depth), `voter` (size/depth), and `sin` (depth) were built from scratch against the upstream `.aig`/`.blif` files. `multiplier`, `div`, and `sqrt` started from the published 2026 `best_results` files via local SAT/ABC window resynthesis. No open-PR or third-party competitor netlists were used.

## Verify

```bash
git clone https://github.com/lsils/benchmarks /tmp/epfl-benchmarks
./verify.sh /tmp/epfl-benchmarks /path/to/abc
```

`verify.sh` checks `SHA256SUMS.txt`, validates BLIF structure/DAG/ports, runs `abc cec` on the 6 stock-ABC circuits, and builds/runs `verifiers/sin_2p24/` to check all 419,430,400 output bits of `circuits/sin_depth.blif` against `arithmetic/sin.aig`.

## License

MIT (`LICENSE`).
