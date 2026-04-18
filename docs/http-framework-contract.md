# HTTP Framework Contract Notes

## Response Builder

- `HttpResponse::Json(...)` mutates the response builder only. It sets the body and `Content-Type: application/json`; it does not call `Send()` or mark the response sent.
- `HttpResponse::Redirect(url, status)` mutates the builder only. It sets the status, replaces any caller-set `Location` header, clears the body, and leaves send timing to the caller or framework auto-send.
- Caller-set framing headers win for ordinary responses. Statuses that must not include a body, currently 204 and 304, suppress both body bytes and `Content-Length`.
- `HttpResponse::SuppressBody()` omits body bytes while preserving the computed or caller-set `Content-Length`; the router applies this automatically for HEAD requests.

## Server Configuration

- `WebServerConfig` keeps listener identity at the top level: `host`, `port`, and `worker_count`.
- Ring settings live under `config.ring`: `queue_depth`, `buf_count`, `buf_size`, and `io_timeout`.
- Parser limits live under `config.parser`, using the same `HttpParserOptions` type as direct parser tests.
- Timeout settings live under `config.timeouts`: `inactivity` silently closes idle connections, while `request` sends `408 Request Timeout` when a partial HTTP request exceeds its total deadline.

## HTTP Method Semantics

- HEAD routes may be registered explicitly with `WebServer::Head()` or `RouteGroup::Head()`.
- If no explicit HEAD route exists, the router falls back to the matching GET route and suppresses the body while preserving the GET-equivalent `Content-Length`.
- Static files handle HEAD without reading the file body and advertise the file size through `Content-Length`.

## Request Body JSON

- `HttpRequest::Json<T>()` is a public nlohmann/json-backed helper.
- The helper returns `std::optional<T>`: invalid JSON, an empty body, or failed conversion returns `std::nullopt`.
- `HttpRequest::Json<>()` returns `std::optional<nlohmann::json>`.

## Request Body Parsing

- Fixed-length request bodies are accumulated into `HttpRequest::body` and remain subject to `HttpParserOptions::max_body_bytes`.
- Chunked request bodies are decoded by llhttp and accumulated into `HttpRequest::body`; oversized chunked bodies use the same body-size limit.
- Pipelined requests with bodies dispatch in stream order as long as each complete request remains within configured parser limits.

## Middleware Ordering

- Global middleware runs before group middleware.
- Nested groups inherit outer group middleware in registration order, then run their own middleware.
- The route handler runs after all `before` middleware callbacks and before their matching `after` callbacks unwind.
- A middleware may short-circuit by not calling `next()`.

## Async Handler Lifetime

- `RequestContext::Defer()` marks the response as sent to suppress framework auto-send. The handler becomes responsible for sending later.
- `request_id` and `remote_addr` are `std::string_view` values valid for synchronous dispatch only. Async callbacks that outlive dispatch must copy them by value.
- Async callbacks should not retain references to request-owned route params, query params, headers, or body unless they also own the request lifetime.
