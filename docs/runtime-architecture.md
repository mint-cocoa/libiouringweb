# Runtime Architecture

This document freezes the current io_uring runtime shape after Phase 6.
It is intentionally concrete: it describes what the code does today, what
is already hardened, and which remaining gaps belong to Phase 7.

## Worker Model

- `serverweb::WebServer` starts one `IoRing`, one `Listener`, one `BufferPool`,
  and one worker thread per configured worker.
- Each worker binds its own listening socket using `SO_REUSEPORT`, so kernel
  accept distribution happens before a `Session` exists.
- Accepted connections stay affinity-bound to the worker/ring that accepted
  them. There is no cross-worker handoff for HTTP sessions today.
- Cross-thread work uses `IoRing::RunOnRing()` / `Post()` and therefore pays
  an MPSC hop only when external threads need to inject work into a ring.

Implication:

- The common case is still "one connection lives on one ring for its entire
  lifetime".
- Backpressure and lifecycle bugs should therefore be reasoned about per
  worker, not as a global shared-state problem.

## Accept Path

- Listener sockets are created with `SOCK_NONBLOCK | SOCK_CLOEXEC`.
- Accepted sockets are forced nonblocking before session construction.
- Accepted sockets also get `TCP_NODELAY`.
- `PrepAcceptMultishot()` is the primary accept mechanism.
- When multishot accept ends without `IORING_CQE_F_MORE`, the listener
  re-registers accept immediately.

Current strengths:

- Accepted fd mode now matches the assumptions made by `sendmsg`, `sendfile`,
  and poll-driven retry paths.
- Session creation is still a single hop from `Listener::OnAccept()`.

Open gaps:

- There is no dedicated saturation test for sustained multishot accept churn.
- Graceful listener stop still means "stop accepting new sockets", not "drain
  active sessions and then stop".

## Recv Path

- HTTP sessions use multishot recv with provided buffers.
- Fast path parses directly from provided buffers.
- Slow path appends into `RecvBuffer` only when a request spans buffers.
- On `-ENOBUFS`, the session re-registers multishot recv.
- HTTP request timeouts are implemented at the protocol layer and are distinct
  from generic inactivity timeouts.

Current strengths:

- The recv path is zero-copy for the common case where one provided buffer
  contains a whole HTTP chunk that can be parsed in place.
- Parser hard limits and total request deadlines are already wired in.

Open gaps:

- There is no dedicated benchmark artifact that correlates provided-buffer
  pressure with `-ENOBUFS` frequency.
- Registered receive buffers are used, but fixed-file/fixed-socket schemes are
  not yet in play.

## Send Path

- Response bodies are enqueued via `SendQueue`.
- `Session::OnSend()` handles partial send completion by advancing iovecs and
  resubmitting only the unsent tail.
- `DisconnectAfterFlush()` now waits for queued send buffers and app-level async
  work rather than dropping tail data on close-after-response flows.
- Large uncached static files use a three-tier path:
  1. try `sendfile()` fast path;
  2. if the socket would block, arm `POLLOUT` and resume `sendfile()`;
  3. if `sendfile()` is unsupported for the situation, fall back to async
     `io_uring` file read -> socket send.

Current strengths:

- We now have a kernel-assisted fast path without losing correctness when the
  socket stops accepting writes.
- The fallback path is still non-blocking and ring-owned.

Open gaps:

- There is still no pure `splice()` / pipe-based path.
- Fixed-file or registered-socket optimizations have not been evaluated yet.
- Send batching is still "drain current queue, submit one sendmsg" rather than
  a more global SQE budgeting strategy.

## Backpressure Policy

Today:

- `SendQueue` has a hard max-pending capacity.
- Overflow increments metrics, fires the optional overflow callback, and
  disconnects the session.
- Sessions can now expose high/low watermark transitions in addition to the
  hard overflow limit.
- `WebServerConfig::backpressure` wires send-queue capacity, optional
  high/low watermarks, and an opt-in "disconnect slow client when high
  watermark is reached" policy into HTTP session construction.
- Listener-level backpressure can reject new sessions when a max-session policy
  is configured.
- `WebServerConfig::max_sessions_per_worker` now wires that listener policy into
  the public HTTP server surface, using per-worker live session counts.
- Reverse-proxy downstream writes already flow through the same `Session::Send`
  queue, so proxied HTTP responses inherit the same watermark / disconnect
  behavior as first-party responses.

Phase 7 read:

- The runtime now has a concrete per-session backpressure ladder:
  session-limit reject at accept time, watermark signalling during send queue
  growth, and hard disconnect on overflow or optional high-watermark breach.
- Upstream-side throttling for long-lived proxy streaming is still a future
  refinement, but the main downstream pressure path is no longer missing.

## Shutdown Model

Today:

- `WebServer::Stop()` runs in phases: stop listeners, ask active sessions to
  drain via `DisconnectAfterFlush()`, wait up to a configured drain timeout, and
  then force-close any stragglers before worker threads join.
- Listener stop is posted onto each worker ring before shutdown waiting begins.
- Session disconnect is CQE-driven and self-ownership is released only after
  in-flight I/O settles.
- Apps/examples/benchmarks share the same built-in SIGINT/SIGTERM stop latch.

Phase 7 read:

- Shutdown now has a concrete listener-stop, drain, timeout, and force-close
  shape, plus a shared stop-signal path for real entrypoints.

## Batching Notes

Current behavior is intentionally conservative:

- sends are batched at the session queue drain level
- CQEs are processed in batches already by `IoRing::Dispatch()`
- SQE submission can now be coalesced with `IoRingConfig::submit_batch_size`;
  deferred SQEs are flushed automatically at the start of the next `Dispatch()`
  cycle, so batching can be enabled without leaving work stranded indefinitely.
- `IoRingConfig::cqe_batch_budget` can now cap how many ready CQEs a single
  `Dispatch()` call drains before returning control to the worker loop; `0`
  keeps the previous "drain everything ready" behavior.

This is good for correctness and simplicity, but Phase 7 still needs to decide
whether a coarser submission policy improves throughput under contention.
The first short sweep in WSL2 pointed to `cqe_batch_budget=64` as a plausible
starting point, but a longer confirmation run did not preserve that advantage.
For now the runtime should still behave as if `0` is the practical default
until cleaner benchmark data says otherwise.

## Feasibility Notes

- `sendfile()` is now proven viable on the current accepted-socket model.
- `splice()` remains possible, but it is a larger design step because one side
  must be a pipe and that introduces additional lifecycle and buffering state.
- Fixed files / registered sockets are plausible Phase 7 experiments, but they
  should be justified by benchmark and perf data rather than adopted by taste.
- A more concrete feasibility read now lives in `docs/io-uring-feasibility.md`;
  the short version is that provided recv buffers are already the meaningful
  registered-buffer win, while fixed files/sockets only become attractive when
  descriptor lifetime is stable enough to avoid registration churn.

## Validation

- `scripts/run_runtime_sanitizers.sh` rebuilds targeted lifecycle suites under
  ASan, TSan, UBSan, or ASan+UBSan.
- `scripts/run_runtime_stress.sh` runs those same targeted lifecycle suites and,
  when `k6` is available, drives the existing load profiles against
  `http_benchmark_server`.
