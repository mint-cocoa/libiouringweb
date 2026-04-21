# Framework Guide

This document is the short map of the public framework surface.

## Architecture

`ServerCore` provides the runtime pieces: `IoRing`, `Listener`, `Session`,
pooled send buffers, and job/timer utilities. `ServerWeb` builds HTTP/1.1,
routing, middleware, static files, reverse proxy, SSE, and WebSocket support
on top of that runtime.

Optional helpers such as JWT and cookie-based auth stay in the framework, but
they are convenience modules rather than the core product identity.

For the deeper runtime model, see `docs/runtime-architecture.md`.

## HTTP

The main entry point is `serverweb::WebServer` plus `serverweb::RequestContext`.

- register routes with `Get`, `Post`, `Put`, `Delete`, `Head`
- write responses through `ctx.response`
- use `ctx.SendJson(...)` or `ctx.SendError(...)` from deferred callbacks

Example:

```cpp
server.Get("/health", [](serverweb::RequestContext& ctx) {
    ctx.response.Json(R"({"ok":true})").Send();
});
```

HTTP semantics and response framing rules are captured in
`docs/http-framework-contract.md`.

## Routing

The router supports:

- static paths: `/health`
- params: `/notes/:id`
- wildcard paths: `/assets/*path`
- method-aware 404 vs 405 behavior

Route groups let you share prefixes and middleware:

```cpp
auto api = server.Group("/api");
api.Get("/notes", handler);
```

## Middleware

Middleware runs before route handlers and can short-circuit requests or
delegate onward. Global middleware is applied before route dispatch, including
unmatched paths, so server-style middleware such as static files, fallback, and
reverse proxy can work without passthrough routes.

Built-in pieces in the current package surface include:

- `CorsMiddleware`
- `LoggerMiddleware`
- `StaticFiles`
- auth helper middleware

Typical usage:

```cpp
server.Use(std::make_shared<serverweb::middleware::StaticFiles>(opts));
```

## Static files

`serverweb::middleware::StaticFiles` serves a rooted directory with traversal
protection, content type inference, cache headers, ETag/Last-Modified support,
and small-file caching.

Use the `static_files` example for the smallest working setup.

## Reverse proxy

Reverse proxy support is part of the first-class framework surface. It shares
the same runtime, session, timeout, and backpressure behavior as first-party
HTTP handlers, which makes it suitable for programmable edge or gateway-style
consumers built on top of the library.

## WebSocket

Register a WebSocket endpoint with `server.WebSocket("/ws", handler)`.

Handlers derive from `serverweb::ws::WebSocketHandler`:

```cpp
class EchoHandler final : public serverweb::ws::WebSocketHandler {
public:
    void OnMessage(serverweb::HttpSession& session,
                   std::string_view data,
                   bool is_text) override {
        if (is_text) session.SendText(data);
    }
};
```

Use the `websocket_echo` example as the package-facing starting point.

## SSE

Server-sent events are built with `StartStream`, `WriteChunk`, `EndStream`, and
the `SseFrame(...)` helper.

Use the `sse` example for the minimal pattern.

## Demo server

The repository also includes a separate `demo_server` app under `apps/` that
consumes the framework as a mini web app. It is intentionally outside the core
package surface so the framework stays free of product-specific domain logic.

## Performance

The project keeps repeatable benchmark scripts and recorded baselines under
`docs/benchmarks/http-baseline/`.

Current performance work has focused on:

- response serialization copies
- request parsing reserve behavior
- static-file caching and large-file send path
- `io_uring` batching experiments

Use the benchmark README for the current methodology and caveats:

- `docs/benchmarks/http-baseline/README.md`
