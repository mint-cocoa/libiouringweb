# API Reference

This document describes the public package-facing surface of `liburingweb`.
It is intentionally framework-first; runnable app behavior lives in the
separate demo server guide at `docs/demo-server.md`.

## Header layout

Stable public headers are grouped under:

| Namespace bucket | Include prefix | Main contents |
| --- | --- | --- |
| core | `libiouring_server/core/...` | `IoRing`, `Listener`, `Session`, send/recv buffers, types |
| http | `libiouring_server/http/...` | `WebServer`, request/response, router, middleware, static files, SSE |
| ws | `libiouring_server/ws/...` | WebSocket handler, frames, parser, handshake |
| proxy | `libiouring_server/proxy/...` | reverse proxy, upstream pool/session, process executor |

The compatibility headers under `servercore/...` and `serverweb/...` still
exist, but new consumers should prefer `libiouring_server/...`.

## Core runtime

Primary types:

- `servercore::ring::IoRing`
- `servercore::io::Listener`
- `servercore::io::Session`
- `servercore::buffer::SendBuffer`
- `servercore::buffer::SendQueue`
- `servercore::buffer::RecvBuffer`

Configuration concepts exposed through `serverweb::WebServerConfig`:

- listener identity: `host`, `port`, `worker_count`
- ring tuning: queue depth, provided-buffer sizing, submit/CQE batching
- parser limits
- request and inactivity timeouts
- graceful shutdown timing
- session backpressure watermarks and limits

## HTTP server

Primary entrypoint:

- `serverweb::WebServer`

Primary request/response types:

- `serverweb::RequestContext`
- `serverweb::HttpRequest`
- `serverweb::HttpResponse`
- `serverweb::HttpStatus`

Routing:

- method registration with `Get`, `Post`, `Put`, `Delete`, `Head`
- `RouteGroup` for prefixed route trees
- static paths, named params, wildcard paths
- automatic 404 vs 405 behavior

Middleware:

- `server.Use(...)` registers global middleware
- global middleware runs before route dispatch, including unmatched paths
- route-group middleware can be layered on specific route trees

## Built-in middleware and helpers

Framework-level middleware:

- `serverweb::middleware::StaticFiles`
- `serverweb::middleware::Cors`
- `serverweb::middleware::Logger`

Optional auth helpers:

- `serverweb::auth::JwtCodec`
- `serverweb::middleware::CookieAuth`

These auth pieces are part of the package, but they are convenience helpers and
not the core framework identity.

## Streaming and realtime

SSE:

- `HttpResponse::StartStream`
- `HttpResponse::WriteChunk`
- `HttpResponse::EndStream`
- `serverweb::SseFrame(...)`

WebSocket:

- `serverweb::ws::WebSocketHandler`
- `serverweb::ws::WsFrame`
- `serverweb::ws::WsFrameParser`
- `serverweb::ws::WsHandshake`

## Reverse proxy

Reverse proxy support is part of the framework surface:

- `serverweb::middleware::ReverseProxy`
- `serverweb::UpstreamPool`
- `serverweb::UpstreamSession`

This lets consumers build simple edge, gateway, or proxying servers without
leaving the framework runtime.

## Related docs

- Getting started: `docs/getting-started.md`
- Framework guide: `docs/framework-guide.md`
- Demo server guide: `docs/demo-server.md`
- Runtime architecture: `docs/runtime-architecture.md`
- HTTP behavior contract: `docs/http-framework-contract.md`
