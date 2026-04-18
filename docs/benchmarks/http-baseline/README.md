# HTTP Baseline Benchmarks

This directory stores repeatable `wrk` runs for the framework HTTP baseline.

## Run

```bash
DURATION=15s WARMUP_DURATION=3s THREADS=4 CONNECTIONS=128 WORKERS=4 REPEATS=3 \
  benchmarks/run_http_baseline.sh
```

To test submit coalescing:

```bash
REPEATS=2 DURATION=5s WARMUP_DURATION=1s BATCH_SIZES="1 2 4 8" \
  benchmarks/run_http_batch_sweep.sh
```

To compare CQE dispatch budgets:

```bash
REPEATS=2 DURATION=5s WARMUP_DURATION=1s CQE_BUDGETS="0 64 128 256" \
  benchmarks/run_http_cqe_budget_sweep.sh
```

To isolate residual tail-timeout behavior per scenario:

```bash
RING_SUBMIT_BATCH_SIZE=4 DURATION=15s \
  benchmarks/run_http_tail_diagnostic.sh
```

The script builds `http_benchmark_server`, generates temporary static payloads,
starts a fresh server for each scenario, and writes a timestamped result folder
under this directory. Summary rows report the median across repeated runs, and
the markdown file also includes a per-run breakdown for each scenario.
`RING_SUBMIT_BATCH_SIZE` is forwarded into the benchmark server so the same
baseline flow can compare SQE submit batching settings.
`RING_CQE_BATCH_BUDGET` is also forwarded so the same baseline flow can test
whether draining only part of the ready CQE queue changes throughput or tail
latency behavior.
The tail diagnostic runner keeps scenarios isolated, captures `wrk` output, and
stores `ss` / `perf stat` snapshots when those tools are available.

## Scenarios

- `GET /plaintext`
- `GET /json`
- `GET /static/1kb.bin`
- `GET /static/64kb.bin`
- `GET /static/1mb.bin`
- `POST /echo`

## Latest Local Baseline

Latest run: `phase6-sendfile-20260418T052223Z`

| Scenario | Method | Requests/sec | Avg Latency | p50 | p90 | p99 | Transfer/sec | Failures |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| plaintext | GET | 637755.80 | 189.77us | 172.00us | 282.00us | 478.00us | 96.10MB | 0 |
| json | GET | 650633.55 | 188.18us | 172.00us | 283.50us | 483.50us | 110.44MB | 0 |
| static-1kb | GET | 420631.92 | 355.38us | 263.50us | 470.50us | 2.40ms | 489.00MB | 0 |
| static-64kb | GET | 12883.32 | 1.66ms | 1.67ms | 2.48ms | 3.80ms | 807.62MB | 0 |
| static-1mb | GET | 54174.32 | 1.74ms | 1.70ms | 2.61ms | 3.50ms | 52.91GB | 0 |
| echo-post | POST | 588936.98 | 213.59us | 191.50us | 316.00us | 653.50us | 123.00MB | 0 |

Environment and raw `wrk` output are in `phase6-sendfile-20260418T052223Z/summary.md` and
`phase6-sendfile-20260418T052223Z/raw/`.

## Notes

- The run was taken inside WSL2 on Linux `6.6.87.2-microsoft-standard-WSL2`.
- Per-request access logging is disabled in the benchmark server to avoid
  measuring log I/O instead of HTTP handling.
- After adding the small-file cache and large-file kernel-assisted fast path,
  `static-1kb`, `static-64kb`, and `static-1mb` all improved materially with
  zero failures in the latest repeated run.
- The latest repeated run did not reproduce the earlier intermittent JSON
  timeout, so the dynamic path looks stable under this baseline configuration.
- Warmup and measurement use separate server processes to avoid keep-alive or
  large-send state from contaminating the measured interval.
- Submit-batch sweep (`submit-batch-eval-20260418T0550Z`) improved small dynamic
  scenarios at `submit_batch_size=2/4`, but both values regressed large static
  transfer correctness (`static-1mb` write/read socket errors). For now the safe
  default remains `submit_batch_size=1` until the large-file send path is made
  batching-aware.
- After making large-file streaming wait for header/socket drain, the follow-up
  sweep (`submit-batch-eval-fixed-20260418T0550Z`) no longer reproduced the
  `static-1mb` failures, and `submit_batch_size=4` became the strongest current
  candidate: `plaintext 846,995 req/s`, `json 833,757 req/s`, `static-1mb 55,237 req/s`,
  `echo-post 737,504 req/s`, all with zero recorded failures in the 2x5s run.
  The framework default was still left at `1` pending a longer confirmation run.
- Longer confirmation (`submit-batch-confirm-20260418T0600Z`, 3x15s, batch sizes
  `1` vs `4`) kept `submit_batch_size=4` ahead on throughput (`plaintext 828,887 req/s`,
  `json 819,826 req/s`, `static-1mb 56,102 req/s`, `echo-post 741,484 req/s`),
  but both configurations still showed intermittent `wrk` timeouts in this WSL2
  environment. That means `4` remains the best performance candidate, but we
  still want one more pass on the residual tail-timeout issue before promoting
  it to the framework default.
- Tail-timeout diagnostics are now scripted through
  `benchmarks/run_http_tail_diagnostic.sh` so isolated long runs can capture
  per-scenario `wrk`, `ss`, and optional `perf stat` artifacts without relying
  on ad hoc manual commands.
- An isolated 10s comparison with that runner still showed mixed timeout
  behavior across batch sizes: `submit_batch_size=1` timed out on
  `plaintext_keepalive`, while `submit_batch_size=4` timed out on
  `static-1mb keep-alive`. That keeps `4` in the "best performance candidate"
  bucket, but not yet at "promote to default".
- An initial CQE budget evaluation (`cqe-budget-eval-20260418T0740Z`, 2x5s,
  submit batch size `1`) suggests a small positive effect from a moderate cap:
  `cqe_batch_budget=64` beat `0` on `plaintext`, `json`, `static-1kb`, and
  `echo-post`, while `128` slipped back. That is enough to keep `64` as the
  first CQE-budget candidate, but it still needs a longer confirmation run
  before we treat it as a real default contender.
- Longer confirmation (`cqe-budget-confirm-20260418T0750Z`, 3x15s, budgets
  `0` vs `64`) did **not** keep that early win. `64` was slightly better on
  `echo-post` and `static-1mb`, essentially flat on `static-1kb`, but lost on
  `plaintext` and `json`. Intermittent `wrk` timeout noise also remained in
  both configurations. So for now `cqe_batch_budget=0` stays the practical
  default, and `64` drops back to "interesting experiment" rather than
  "promote soon".

## Perf Capture

For CPU profiles:

```bash
BENCH_PORT=18080 BENCH_WORKERS=4 BENCH_STATIC_ROOT=/tmp/libiouring-static \
  build/bin/http_benchmark_server &
SERVER_PID=$!
perf record -F 99 -g -p "$SERVER_PID" -- sleep 30
perf report
kill "$SERVER_PID"
```

For syscall/context-switch sampling:

```bash
perf stat -p "$SERVER_PID" -e cycles,instructions,context-switches,cpu-migrations,syscalls:sys_enter_sendmsg,syscalls:sys_enter_recvfrom -- sleep 30
```
