# io_uring Feature Feasibility

Date: 2026-04-18

This note captures which Phase 7 runtime experiments are realistic in the
current codebase, and which ones would add more churn than value right now.

## Current Baseline

What already exists:

- Per-worker `IoRing` instances own a provided-buffer ring for socket recv, and
  both `Session` and `UpstreamSession` already consume CQEs through
  `IOSQE_BUFFER_SELECT`.
- Large static-file serving already uses a hybrid path:
  `sendfile()` first, then async `IORING_OP_READ -> send` fallback.
- Send-side buffers come from `BufferPool` / `SendBufferChunk`, which recycles
  large heap-backed chunks and exposes request-sized slices.

That means the project already gets most of the low-risk recv-side benefit from
io_uring-specific buffer management. The next experiments have to justify their
added lifecycle complexity.

## Registered Buffers

### Recv path

Status: mostly already covered by provided buffers.

Why:

- `RingBuffer` registers one provided-buffer ring per worker and keeps it live
  for the ring lifetime.
- `PrepRecv()` / `PrepRecvMultishot()` already route recv completions into that
  pool, and the fast path parses directly from the provided buffer before it is
  returned.

Read: a second "registered recv buffer" project would be redundant unless the
goal changes from provided buffers to something like fixed user buffers for a
different opcode mix.

### Send / file-read path

Status: possible, but not a good default next step.

Why it is awkward today:

- `SendBuffer` slices come from chunk objects that are reused, but the system
  does not keep a small fixed set of forever-registered send slabs.
- `HttpSession` large-file fallback reads into writable space from a
  `SendBuffer`, then queues that same memory for socket send. That works well
  for the current pool, but fixed-buffer registration would either:
  1. require registering many chunk regions up front, or
  2. introduce per-chunk register/unregister churn that is likely to erase the
     intended gain.

Read: registered buffers make more sense only if we first create a dedicated,
long-lived read/send slab pool whose addresses stay stable for the worker
thread lifetime.

## Fixed Files / Fixed Sockets

### Listen sockets

Status: feasible, but small upside.

Why:

- Listener sockets are stable per worker and exist for the full server
  lifetime.
- That makes them the cleanest possible fixed-fd candidate.

Why not first:

- Accept cost is not where the recent benchmarks showed the most leverage.
- Converting only the listen socket would be easy, but the expected payoff is
  smaller than the work still pending in benchmark cleanliness and runtime
  observability.

### Accepted client sockets

Status: poor fit right now.

Why:

- Accepted sockets are highly dynamic and short-lived.
- Registering every client fd into a fixed-file table would add per-connection
  churn and new failure modes around disconnect, reuse, and slot ownership.

Read: this is only attractive if the runtime later adopts a broader
"direct-descriptor" model and proves that registration churn is amortized.

### Upstream proxy sockets

Status: maybe later, if pooling becomes longer-lived.

Why:

- Upstream connections are more stable than client sockets in principle.
- But the current `UpstreamSession` still creates and closes a normal socket
  per connect path, with no fixed-slot lifecycle.

Read: fixed upstream sockets become more interesting only after the upstream
pool grows into a clearly long-lived transport pool rather than request-scoped
sessions.

### Static file descriptors

Status: potentially interesting, but only with fd caching.

Why:

- A fixed-file table is only compelling when the same file descriptors are
  reused.
- The current static middleware caches metadata and small bodies, but not a
  persistent fd table for hot large files.

Read: if we later add hot-file fd caching for large static assets, that would
be the first moment when fixed-file registration becomes worth measuring.

## Practical Order

Recommended order from here:

1. Keep `cqe_batch_budget=0` as the practical default.
2. Keep `submit_batch_size=4` as the only active batching candidate still worth
   longer confirmation.
3. Do not start fixed-buffer or fixed-file implementation work yet.
4. If Phase 7 needs one more runtime experiment after cleaner benchmarks, start
   with listen-socket fixed-fd registration or a hot-static-file fd cache,
   because those have the cleanest ownership model.

## Bottom Line

- Provided recv buffers are already the project's real registered-buffer win.
- General fixed buffers are not blocked, but the current send/file-read memory
  model is not shaped for them yet.
- Fixed files/sockets are only worth implementing where descriptor lifetime is
  stable enough to avoid registration churn.
- The next smart move is still better benchmark confidence, not another low-
  level feature flag by default.
