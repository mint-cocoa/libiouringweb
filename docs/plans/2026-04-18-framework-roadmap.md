# libiouring-server Framework Roadmap

**Goal:** libiouring-server를 C++20/23 기반 io_uring 중심 HTTP 프레임워크로 만든다. HTTP/1.1, routing, middleware, static files, reverse proxy, WebSocket을 안정적인 public API로 제공하고, correctness test와 benchmark로 검증한다.

**Current status:** Phase 8 public package shape is complete as of 2026-04-18, and Phase 9 showcase apps and release gates are now in progress. The package installs with exported CMake targets, public `libiouring_server/...` forwarding headers exist, dependency visibility has been trimmed, the consumer-style examples (`hello_http`, `rest_json`, `static_files`, `sse`, `websocket_echo`) build from the source tree, and the README/docs now teach the framework as a library. Current local correctness baseline: targeted `ctest` suites remain green after backpressure watermark coverage, CQE/SQE runtime benchmarking, and graceful shutdown/runtime validation updates. Current benchmark baseline: `docs/benchmarks/http-baseline/phase6-sendfile-20260418T052223Z/summary.md`.

---

## Operating Rules

- Correctness work wins over API sugar and performance work.
- Public API additions must include tests that lock down semantics.
- Performance work starts from measured baselines, not intuition.
- App/demo work is allowed only when it validates framework behavior.
- Every phase exit requires green `ctest` and an updated plan entry.

---

## Code Review Snapshot

Reviewed against the current tree while rewriting this plan.

### Findings to Fix

- [x] `HttpParser::OnMessageComplete` treats `on_request_ == false` as `kBadRequest`. `HttpSession::HandleRequest` returns `false` for normal close-after-response paths, so `Connection: close` can poison parser state and drive the session through the parse-error path.
- [x] `HttpResponse::Build` still serializes bodies for statuses that must not include a body, especially 204 and 304.
- [x] `HttpRequest::QueryParam` exposes undecoded raw query pairs and has no documented duplicate-key policy.
- [x] Cookie parsing already exists inside `CookieAuth`; Phase 2 should promote/reuse it instead of adding a parallel parser.
- [x] Handler exception to 500 already exists in `Router::Dispatch`; remaining work is regression coverage, not first implementation.

### Current Strengths

- Static file containment, partial send resume, request-size limits, inactivity watchdog, reverse-proxy header sanitization, response framing override, and WebSocket bounds are already covered by Phase 1 work.
- `RequestContext` already exposes `remote_addr` and `request_id`.
- Route groups and middleware ordering have an implementation; the missing piece is documentation and tests that lock the contract.

---

## Phase Overview

| # | Phase | Status | Purpose |
|---|---|---|---|
| 0 | Baseline Freeze | Done | Separate app/demo churn from framework work |
| 1 | Correctness Hardening | Done | Remove known protocol/safety bugs before expanding API |
| 2 | Framework API Contract | Done | Make request/response/router APIs pleasant and specified |
| 3 | HTTP Correctness Completion | Done | Close remaining HTTP semantics and timeout gaps |
| 4 | Reverse Proxy Production Path | Pending | Move proxy from buffered demo path to resilient streaming path |
| 5 | Benchmark Baseline | In progress | Establish repeatable numbers and profiling artifacts |
| 6 | Allocation and Buffer Optimization | Done | Optimize measured hot paths only |
| 7 | io_uring Runtime Hardening | Done | Improve batching, backpressure, shutdown, worker model |
| 8 | Public Package Shape | Done | Make the project consumable as a library |
| 9 | Showcase Apps and Release Gates | In progress | Keep apps as framework validation and define release bars |

---

## Phase 0 - Baseline Freeze - Done

**Intent:** 앱 데모 변경과 프레임워크 코어 변경을 분리한다.

- [x] `app-demo/quarto-platform` branch에 앱/배포 변경 커밋
- [x] `core/hardening` branch를 master에서 분기
- [x] `.gitignore` local-only artifacts 정리

**Exit:** framework hardening work가 독립 브랜치에서 진행 가능.

---

## Phase 1 - Correctness Hardening - Done

**Intent:** 빠르기 전에 깨지지 않는 HTTP/WS/session 기반을 만든다.

- [x] StaticFiles path containment separator-boundary check - `0ab86cc`
- [x] Session partial-write handling with iovec advance and resubmit - `6ba2049`
- [x] HttpParser URL/header/body limits with typed errors - `d1b49a4`
- [x] Inbound inactivity watchdog via io_uring TIMEOUT - `6e6b682`, `e7b742e`
- [x] ReverseProxy hop-by-hop/framing header sanitization - `ad553bc`
- [x] HttpResponse caller-set framing header override - `c3d06c8`
- [x] WsFrameParser size/protocol bounds and client mask enforcement - `dc06f41`
- [x] Phase merge - `901ac8a`

**Exit:** local test baseline is green. Current observed baseline: 49/49.

**Carried follow-ups:**

- [ ] SO_SNDBUF loopback integration test that actually triggers partial-send resume.
- [ ] Full request deadline, not only byte-level inactivity.
- [ ] Streaming reverse proxy for chunked/large upstream bodies.

---

## Phase 2 - Framework API Contract - Done

**Intent:** 현재 동작하는 HTTP layer를 애플리케이션 작성자가 믿고 쓰는 API로 만든다.

Target shape:

```cpp
server.Get("/users/:id", [&](RequestContext& ctx) {
    auto id = ctx.request.Param<int>("id", 0);
    auto token = ctx.request.Cookie("session");
    spdlog::info("[{}] /users/{} from {}",
                 ctx.request_id, id, ctx.remote_addr);
    if (!token) {
        ctx.response.Redirect("/login");
        return;
    }
    ctx.response.Json(LookupUser(id).ToJson());
});
```

### 2A - Immediate Review Fixes

- [x] Fix parser callback semantics: normal request-dispatch stop must not become `kBadRequest`.
- [x] Add regression coverage for `Connection: close` / non-keep-alive request handling.
- [x] Add 204/304 no-body response policy and tests.
- [x] Update `ctest` count and roadmap status when fixed.

### 2B - Request Helpers

- [x] Expose `remote_addr` and `request_id` on `RequestContext` - `3fa14ab`
- [x] Add typed `Param<T>(name, default)` and `QueryParam<T>(name, default)`.
- [x] Add optional-return variants where default values would hide parse failure.
- [x] Define query semantics: raw values, no percent-decoding, `+` remains literal, first duplicate key wins.
- [x] Promote cookie helper to `HttpRequest::Cookie(name)` by reusing or extracting `CookieAuth::ExtractCookie`.
- [ ] Add `Cookies()` only if a real caller needs multi-cookie enumeration.

### 2C - JSON Boundary

- [x] Decide public dependency policy for nlohmann/json.
- [x] If nlohmann is public, link/export it as a public dependency and add `request.Json<T>()` tests.
- [x] If nlohmann stays private, expose a non-template body parse helper or keep JSON helpers in examples/apps. N/A: nlohmann is public.
- [x] Keep JSON serialization/deserialization integration beyond basic helper out of Phase 2.

### 2D - Response Builder

- [x] Add `Redirect(url, status = 302)` with `Location` and empty-body behavior.
- [x] Add `HasHeader`, `RemoveHeader`, and clear header override semantics.
- [x] Preserve caller-wins framing behavior while enforcing no-body statuses.
- [x] Document whether `Json()` sends immediately or only mutates the builder; keep current builder style unless deliberately changed.

### 2E - Router and Middleware Contract

- [x] Add tests for handler exception to 500; implementation already exists.
- [x] Document and test middleware ordering: global, group, nested group, route handler.
- [x] Document async `ctx.Defer()` ownership and copy-by-value requirements for `request_id` / `remote_addr`.
- [x] Add one example that compiles the target Phase 2 API.

**Exit:** target sample compiles, request/response semantics are tested, middleware ordering is documented, `ctest` green.

---

## Phase 3 - HTTP Correctness Completion

**Intent:** 프레임워크 API를 공개하기 전에 HTTP edge semantics를 닫는다.

- [x] Full request deadline: header/body must complete within configured total time.
- [x] Timeout response policy: request deadline may send 408; generic idle close may remain silent.
- [x] Parser options exposed through `WebServerConfig`.
- [x] Split `WebServerConfig` into nested `HttpParserOptions`, `TimeoutOptions`, and `RingOptions`.
- [x] HEAD behavior audit across static files, routes, and proxy paths.
- [x] Request body behavior audit: chunked request body, oversized body, and pipelined body cases.
- [x] Access-log hooks or structured logging fields for request id, remote addr, status, bytes, duration.

**Exit:** HTTP correctness tests cover close, timeout, no-body statuses, HEAD, limits, and representative pipelining.

---

## Phase 4 - Reverse Proxy Production Path

**Intent:** buffered proxy를 실전 프록시로 발전시킨다.

- [ ] Streaming response path from upstream to client.
- [ ] Chunked upstream body handling.
- [ ] Backpressure between upstream and downstream send queues.
- [ ] Proxy timeouts: connect, response-header, idle, total.
- [ ] WebSocket proxy close handshake, ping/pong parity, frame-size limits, upstream disconnect handling.
- [ ] Integration test: Quarto preview HTML plus large assets.
- [ ] Integration test: slow upstream and slow downstream behavior.

**Exit:** reverse proxy suite covers large bodies, chunked bodies, timeouts, WebSocket relay, and disconnects.

---

## Phase 5 - Benchmark Baseline

**Intent:** 빠르다는 주장을 숫자로 고정한다.

### Scenarios

- [x] Plaintext: `GET /plaintext`
- [x] JSON: `GET /json`
- [x] Static files: 1KB, 64KB, 1MB
- [x] Echo POST: `POST /echo`
- [ ] Reverse proxy: plaintext and 64KB static
- [ ] WebSocket echo: small text, binary, many clients

### Tooling

- [x] Add repeatable benchmark scripts under `benchmarks/`.
- [x] Add repeated-run benchmark reporting so single noisy runs do not drive optimization decisions.
- [x] Record environment: CPU, kernel, compiler, build type, worker count, queue depth.
- [ ] Capture RPS, p50/p90/p99 latency, CPU, memory, allocations, syscalls, context switches, failures. RPS, latency, transfer, and failures are captured; CPU/memory/alloc/syscall/context-switch capture remains.
- [ ] Compare against nginx, uWebSockets, Drogon, and Fastify as reference.
- [x] Add flamegraph/perf capture instructions.

**Exit:** benchmark markdown files and a summary table exist before optimization begins.

---

## Phase 6 - Allocation and Buffer Optimization

**Intent:** Phase 5에서 보인 병목만 제거한다.

- [x] Response serialization: reduce temporary string assembly, pre-size buffers, optimize common responses.
- [x] Request parsing: early `Content-Length` reserve and over-limit fast-fail landed; deeper zero-copy header/body work remains future work.
- [x] Query/param extraction: avoid hot-path allocations after API semantics are locked where semantics are already fixed (`QueryParam`, route split pre-reserve).
- [x] Send buffer lifecycle: queue pressure/overflow observability landed via `SendQueue` stats, and close-after-response now drains queued sends before disconnect; deeper pool-reuse/benchmark correlation remains future work.
- [x] Static file fast path: small-file cache with before/after benchmark data.
- [x] Static file fast path: large-file sendfile path with `POLLOUT` resume plus async read -> send fallback landed; splice/fixed-file follow-ups belong to Phase 7 runtime work.
- [x] Static file fast path: cheaper validation/metadata path with cache-backed canonical resolution reuse.
- [x] Route lookup profiling: low-risk allocation reductions landed for radix tree split/match setup; deeper profiling still belongs to future benchmark passes.

**Exit:** each optimization has before/after benchmark data and no correctness regression. Met locally with `phase6-sendfile-20260418T052223Z` and green targeted correctness suites.

---

## Phase 7 - io_uring Runtime Hardening

**Intent:** 이 프로젝트의 정체성인 io_uring runtime을 production shape로 다듬는다.

- [x] Accept/recv/send path review: current runtime behavior and open gaps are documented in `docs/runtime-architecture.md`.
- [x] CQE batching and SQE submission batching. `IoRingConfig::submit_batch_size` now allows conservative SQE submit coalescing with automatic flush on `Dispatch()`, benchmark sweep tooling exists, and the current practical defaults are "keep `submit_batch_size=1` until a cleaner environment confirms the `4` candidate" plus "keep `cqe_batch_budget=0` because longer confirmation did not preserve the early `64` win".
- [x] Registered buffers and fixed files/sockets feasibility. Current codebase
  assessment is documented in `docs/io-uring-feasibility.md`: provided recv
  buffers already cover the main registered-buffer win, while fixed files /
  sockets should wait for a cleaner lifetime model or hotter fd reuse.
- [x] Worker model document: one ring per worker, connection affinity, cross-thread dispatch, MPSC cost.
- [x] Backpressure policy: send high/low watermark, slow-client disconnect, proxy pressure propagation. Listener-level `max_sessions_per_worker` gating is wired through `WebServerConfig`, session watermarks/high-watermark disconnect policy are implemented, and proxied HTTP downstream writes inherit the same send-queue pressure path.
- [x] Graceful shutdown: listener stop, active session drain, timeout, force close, signal handling. `WebServer::Stop()` now stops listeners first, drains active sessions, escalates to forced disconnect on timeout, and shares a built-in SIGINT/SIGTERM stop latch for apps/examples.
- [x] Sanitizer and stress profiles for lifecycle bugs. `scripts/run_runtime_sanitizers.sh` and `scripts/run_runtime_stress.sh` now provide repeatable runtime validation entrypoints.

**Exit:** runtime architecture docs, shutdown/backpressure tests, and benchmark comparison.

---

## Phase 8 - Public Package Shape

**Intent:** 외부 사용자가 clone 후 라이브러리로 쓸 수 있게 만든다.

- [x] Include layout: `include/libiouring_server/{core,http,ws,proxy}/...`. Forwarding headers now expose the public package surface without breaking the legacy `servercore` / `serverweb` tree.
- [x] Namespace migration plan from `servercore` / `serverweb` to stable public namespaces. `docs/public-namespace-plan.md` defines the 0.x policy: stabilize includes first, add alias namespaces later, and avoid a forced source-breaking rename during packaging.
- [x] CMake install target, exported package config, version header. `cmake --install` now emits a `libiouring_server` package config/export set plus `libiouring_server/version.h`, and a smoke consumer can `find_package(libiouring_server)` and link `libiouring_server::ServerWeb`.
- [x] Dependency visibility audit: public vs private FetchContent dependencies. `docs/dependency-visibility-audit.md` now records the package contract, and root CMake no longer pulls in app-only `hiredis` or example-only `Protobuf`.
- [x] Examples: `hello_http`, `rest_json`, `static_files`, `websocket_echo`, `sse`. All five now build as public-include consumer examples. The existing `examples/ReverseProxy` stays available as an advanced/showcase sample instead of a Phase 8 consumer-baseline requirement.
- [x] Docs: getting started, architecture, HTTP, routing, middleware, static files, proxy, WebSocket, performance. `docs/getting-started.md` and `docs/framework-guide.md` now provide the package-facing entrypoint and topic map, while deeper runtime and benchmark documents remain linked.
- [x] README rewritten as framework documentation rather than app-platform history.

**Exit:** fresh clone can build, run examples, and consume the library through CMake.

---

## Phase 9 - Showcase Apps and Release Gates

**Intent:** Quarto platform apps remain as realistic validation, not product sprawl.

### Showcase Roles

- [ ] `apps/proxy`: reverse proxy, static files, SPA fallback, subdomain routing.
- [ ] `apps/api`: REST, auth, JSON, cookie/session behavior.
- [ ] `apps/editor`: WebSocket, long-running process, reverse proxy, SSE/streaming.
- [ ] `apps/deploy`: Docker/Kubernetes smoke validation.

### Release Gates

#### v0.1

- [ ] Stable routing, middleware, static files, basic reverse proxy, WebSocket echo.
- [ ] Request limits, inactivity timeout, partial write handling, no-body response policy.
- [ ] Correctness tests and basic benchmark summary.
- [ ] README and examples sufficient for local use.

#### v0.2

- [ ] Streaming reverse proxy.
- [ ] Large-file static serving improvements.
- [ ] Graceful shutdown and backpressure policy.
- [ ] Profile-driven performance improvements.
- [ ] Expanded docs.

#### v0.3

- [ ] CMake package/install support.
- [ ] Stable public API namespace/include shape.
- [ ] External example apps.
- [ ] CI benchmark smoke.
- [ ] Production hardening checklist.

**Exit:** release tags only after the matching gate checklist is complete.

---

## Living Follow-ups

- [ ] SO_SNDBUF partial-send loopback integration test from `6ba2049`.
- [ ] Total request deadline from `e7b742e`.
- [ ] Streaming reverse proxy and chunked upstream handling from `ad553bc`.
- [x] Parser normal-stop semantics discovered during 2026-04-18 review.
- [x] 204/304 no-body enforcement discovered during 2026-04-18 review.

---

## Update Policy

- When a task lands, update the checkbox and add the commit hash.
- New follow-ups should first be written in commit messages under `Follow-up:`, then copied here.
- Do not start optimization phases without a benchmark artifact.
- Do not mark a phase complete without green tests and updated docs.
