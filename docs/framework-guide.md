# Framework Guide

This document is the short map of the public framework surface.

## Architecture

`ServerCore` provides the runtime pieces: `IoRing`, `Listener`, `Session`, pooled send buffers, and job/timer utilities. `ServerWeb` builds HTTP/1.1, routing, middleware, static files, reverse proxy, SSE, and WebSocket support on top of that runtime.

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

HTTP semantics and response framing rules are captured in `docs/http-framework-contract.md`.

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

Middleware runs before route handlers and can short-circuit requests or delegate onward.

Built-in pieces in the current package surface include:

- `CorsMiddleware`
- `LoggerMiddleware`
- `StaticFiles`
- auth middleware helpers

Typical usage:

```cpp
server.Use(std::make_shared<serverweb::middleware::StaticFiles>(opts));
```

## Static files

`serverweb::middleware::StaticFiles` serves a rooted directory with traversal protection, content type inference, cache headers, ETag/Last-Modified support, and small-file caching.

Use the `static_files` example for the smallest working setup.

## Reverse proxy

Reverse proxy support remains part of the package surface, but in this
standalone extraction it is documented as an advanced feature rather than a
baseline getting-started path.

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

Server-sent events are built with `StartStream`, `WriteChunk`, `EndStream`, and the `SseFrame(...)` helper.

Use the `sse` example for the minimal pattern.

## Performance

The project keeps repeatable benchmark scripts and recorded baselines under `docs/benchmarks/http-baseline/`.

Current performance work has focused on:

- response serialization copies
- request parsing reserve behavior
- static-file caching and large-file send path
- `io_uring` batching experiments

Use the benchmark README for the current methodology and caveats:

- `docs/benchmarks/http-baseline/README.md`

## Current examples

Consumer-baseline examples:

- `hello_http`
- `rest_json`
- `static_files`
- `sse`
- `websocket_echo`

Advanced/showcase examples:

- reverse proxy and higher-level app validation are intentionally left outside
  this standalone repository
