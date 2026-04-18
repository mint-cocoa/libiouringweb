#include <serverweb/ReverseProxy.h>
#include <serverweb/HttpMethod.h>
#include <serverweb/HttpRequest.h>
#include <serverweb/HttpResponse.h>
#include <serverweb/HttpSession.h>
#include <serverweb/HttpStatus.h>
#include <serverweb/Router.h>
#include <serverweb/WsHandshake.h>
#include <serverweb/ws/WsFrameBuilder.h>

#include <servercore/ring/IoRing.h>

#include <spdlog/spdlog.h>

#include <memory>
#include <string>

namespace serverweb::middleware {

ReverseProxy::ReverseProxy(ReverseProxyOptions opts)
    : opts_(std::move(opts)),
      pool_(std::make_shared<UpstreamPool>(opts_.max_idle_connections,
                                           opts_.connect_timeout)) {}

void ReverseProxy::Process(RequestContext& ctx, NextFn next) {
    // Extract hostname from Host header (strip port if present)
    auto host_header = ctx.request.GetHeader("Host");
    auto colon = host_header.find(':');
    auto host = host_header.substr(0, colon);

    const auto* route = FindRoute(host, ctx.request.path);
    if (!route) {
        next();
        return;
    }

    // WebSocket upgrade detection
    auto upgrade = ctx.request.GetHeader("Upgrade");
    if (upgrade == "websocket") {
        HandleWebSocketProxy(ctx, *route);
        return;
    }

    ctx.Defer();

    auto* ring = servercore::ring::IoRing::Current();
    if (!ring) {
        ctx.SendError(HttpStatus::kInternalServerError, "No IoRing available");
        return;
    }

    UpstreamTarget target{route->upstream_host, route->upstream_port};
    std::string raw_request = SerializeRequest(ctx.request, *route);

    // Capture session as shared_ptr and pool as raw pointer.
    // RequestContext is stack-local and will be destroyed after Process() returns,
    // so we must not capture ctx by reference.
    auto session_ptr = std::static_pointer_cast<HttpSession>(ctx.session.shared_from_this());
    auto* pool_ptr = &ctx.pool;
    const bool suppress_body = ctx.request.method == HttpMethod::kHead;

    pool_->Forward(
        *ring, ctx.pool, target, std::move(raw_request),
        [session_ptr, pool_ptr, suppress_body](
            int status_code,
            std::vector<std::pair<std::string, std::string>> headers,
            std::vector<std::byte> body) {
            HttpResponse response(*session_ptr, *pool_ptr);
            response.Status(static_cast<HttpStatus>(status_code));
            for (auto& [name, value] : headers) {
                if (IsHopByHopOrFramingHeader(name)) continue;
                response.Header(std::move(name), std::move(value));
            }
            if (suppress_body) response.SuppressBody();
            response.Body(std::string(reinterpret_cast<const char*>(body.data()), body.size()));
            response.Send();
        },
        [session_ptr, pool_ptr, suppress_body](std::string error) {
            HttpResponse response(*session_ptr, *pool_ptr);
            response.Status(HttpStatus::kBadGateway)
                .Body("Bad Gateway: " + error);
            if (suppress_body) response.SuppressBody();
            response.Send();
        });
}

bool ReverseProxy::IsHopByHopOrFramingHeader(std::string_view name) {
    static constexpr std::string_view kStripped[] = {
        // RFC 7230 §6.1 hop-by-hop headers
        "connection",
        "keep-alive",
        "proxy-authenticate",
        "proxy-authorization",
        "te",
        "trailer",
        "transfer-encoding",
        "upgrade",
        // Framing / server-identifying headers HttpResponse::Build writes
        // itself — forwarding the upstream copy would duplicate the line.
        "content-length",
        "date",
        "server",
    };
    for (auto target : kStripped) {
        if (name.size() != target.size()) continue;
        bool match = true;
        for (std::size_t i = 0; i < name.size(); ++i) {
            char c = name[i];
            if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            if (c != target[i]) { match = false; break; }
        }
        if (match) return true;
    }
    return false;
}

const ProxyRoute* ReverseProxy::FindRoute(std::string_view host, std::string_view path) const {
    for (const auto& route : opts_.routes) {
        // Host matching: "*" matches any host
        if (route.host_pattern != "*" && route.host_pattern != host) {
            continue;
        }
        // Path prefix matching
        if (path.starts_with(route.path_prefix)) {
            return &route;
        }
    }
    return nullptr;
}

// Optionally strip the route's path_prefix from path for upstream forwarding.
// Only applied when route.strip_prefix == true.
// e.g. strip_prefix=true, prefix="/preview/", path="/preview/foo" → upstream sees "/foo"
//      strip_prefix=false, prefix="/api/",     path="/api/foo"     → upstream sees "/api/foo"
static std::string RewritePath(std::string_view path, const ProxyRoute& route) {
    if (route.strip_prefix &&
        !route.path_prefix.empty() && route.path_prefix != "/" &&
        path.starts_with(route.path_prefix)) {
        // prefix has a trailing slash, e.g. "/preview/"
        // Remaining after stripping: "foo" or ""
        auto rest = path.substr(route.path_prefix.size());
        std::string rewritten = "/";
        rewritten.append(rest);
        return rewritten;
    }
    return std::string(path);
}

std::string ReverseProxy::SerializeRequest(const HttpRequest& request,
                                           const ProxyRoute& route) const {
    std::string result;
    result.reserve(512);

    const std::string upstream_path = RewritePath(request.path, route);

    // Request line
    result.append(HttpMethodToString(request.method));
    result.append(" ");
    result.append(upstream_path);
    if (!request.query.empty()) {
        result.append("?");
        result.append(request.query);
    }
    result.append(" HTTP/1.1\r\n");

    // Host header for upstream
    result.append("Host: ");
    result.append(route.upstream_host);
    result.append(":");
    result.append(std::to_string(route.upstream_port));
    result.append("\r\n");

    // Forward original headers except Host
    for (const auto& header : request.headers()) {
        // Skip Host — we set our own above
        if (header.name.size() == 4) {
            bool is_host = (header.name[0] == 'H' || header.name[0] == 'h') &&
                           (header.name[1] == 'o' || header.name[1] == 'O') &&
                           (header.name[2] == 's' || header.name[2] == 'S') &&
                           (header.name[3] == 't' || header.name[3] == 'T');
            if (is_host) continue;
        }
        result.append(header.name);
        result.append(": ");
        result.append(header.value);
        result.append("\r\n");
    }

    // Add proxy headers
    result.append("X-Forwarded-For: client\r\n");
    result.append("Connection: close\r\n");

    // End of headers
    result.append("\r\n");

    // Body
    if (!request.body.empty()) {
        result.append(request.body);
    }

    return result;
}

void ReverseProxy::HandleWebSocketProxy(RequestContext& ctx, const ProxyRoute& route) {
    auto* ring = servercore::ring::IoRing::Current();
    if (!ring) {
        ctx.SendError(HttpStatus::kInternalServerError, "No IoRing available");
        return;
    }

    // Validate the client's upgrade request and send HTTP 101 to the client
    // before switching to WebSocket mode. (This mirrors what WebServer::WebSocket
    // does for first-party WS endpoints.)
    if (!ws::WsHandshake::ValidateUpgrade(ctx.request)) {
        ctx.response.Status(HttpStatus::kBadRequest)
            .Body("WebSocket upgrade required").Send();
        return;
    }
    auto key = ctx.request.GetHeader("Sec-WebSocket-Key");
    auto accept = ws::WsHandshake::ComputeAcceptKey(key);
    auto handshake_buf = ws::WsHandshake::BuildUpgradeResponse(accept, ctx.pool);
    ctx.session.SendResponse(std::move(handshake_buf));
    ctx.response.MarkSent();

    UpstreamTarget target{route.upstream_host, route.upstream_port};
    const std::string upstream_path = RewritePath(ctx.request.path, route);
    auto handler = std::make_shared<WsProxyHandler>(*ring, ctx.pool, target, ctx.request,
                                                    upstream_path);
    ctx.session.UpgradeToWebSocket(handler);
}

// ---------------------------------------------------------------------------
// WsProxyHandler
// ---------------------------------------------------------------------------

WsProxyHandler::WsProxyHandler(servercore::ring::IoRing& ring,
                                servercore::buffer::BufferPool& pool,
                                const UpstreamTarget& target,
                                const HttpRequest& original_request,
                                std::string_view upstream_path)
    : ring_(ring), pool_(pool), target_(target) {
    // Build the upgrade request to forward to upstream
    upgrade_request_.reserve(512);

    // Request line — use the rewritten (prefix-stripped) path
    upgrade_request_.append("GET ");
    upgrade_request_.append(upstream_path.empty() ? "/" : upstream_path);
    if (!original_request.query.empty()) {
        upgrade_request_.append("?");
        upgrade_request_.append(original_request.query);
    }
    upgrade_request_.append(" HTTP/1.1\r\n");

    // Host header pointing to upstream
    upgrade_request_.append("Host: ");
    upgrade_request_.append(target_.host);
    upgrade_request_.append(":");
    upgrade_request_.append(std::to_string(target_.port));
    upgrade_request_.append("\r\n");

    // Forward WebSocket-specific headers
    static constexpr std::string_view kWsHeaders[] = {
        "Upgrade",
        "Connection",
        "Sec-WebSocket-Key",
        "Sec-WebSocket-Version",
        "Sec-WebSocket-Protocol",
        "Sec-WebSocket-Extensions",
        "Origin",
    };
    for (const auto& name : kWsHeaders) {
        auto val = original_request.GetHeader(name);
        if (!val.empty()) {
            upgrade_request_.append(name);
            upgrade_request_.append(": ");
            upgrade_request_.append(val);
            upgrade_request_.append("\r\n");
        }
    }

    upgrade_request_.append("\r\n");
}

void WsProxyHandler::OnOpen(HttpSession& client_session) {
    spdlog::debug("[WsProxy] Client connected, connecting to upstream {}:{}",
                  target_.host, target_.port);

    upstream_ = std::make_shared<UpstreamSession>(ring_, pool_);
    upstream_->Init();

    auto session_ptr = std::static_pointer_cast<HttpSession>(
        client_session.shared_from_this());
    client_session_ = session_ptr;

    // Install the upstream→client relay parser. Each completed WS frame
    // gets re-framed (unmasked) and sent to the client.
    upstream_parser_.SetOnFrame(
        [weak = client_session_](ws::WsOpcode op, std::vector<std::uint8_t> payload) {
            auto sp = weak.lock();
            if (!sp) return;
            switch (op) {
                case ws::WsOpcode::kText: {
                    std::string_view sv(reinterpret_cast<const char*>(payload.data()),
                                       payload.size());
                    sp->SendText(sv);
                    break;
                }
                case ws::WsOpcode::kBinary: {
                    sp->SendBinary(std::span<const std::uint8_t>(payload.data(),
                                                                  payload.size()));
                    break;
                }
                case ws::WsOpcode::kClose: {
                    std::uint16_t code = 1000;
                    std::string_view reason;
                    if (payload.size() >= 2) {
                        code = static_cast<std::uint16_t>((payload[0] << 8) | payload[1]);
                        if (payload.size() > 2) {
                            reason = std::string_view(
                                reinterpret_cast<const char*>(payload.data() + 2),
                                payload.size() - 2);
                        }
                    }
                    sp->WsClose(code, reason);
                    break;
                }
                case ws::WsOpcode::kPing:
                    // Respond to upstream pings with a pong to the client.
                    // HttpSession::SendPing sends a Ping opcode; there is no public
                    // SendPong. RFC 6455 allows proxies to silently drop pings from
                    // upstream — log and skip for now (TODO: add SendPong to HttpSession).
                    spdlog::debug("[WsProxy] upstream ping received, dropping (no SendPong API)");
                    break;
                case ws::WsOpcode::kPong:   /* no-op */ break;
                case ws::WsOpcode::kContinuation: /* parser reassembles */ break;
            }
        });
    upstream_parser_.SetOnError(
        [weak = client_session_](std::string_view reason) {
            spdlog::warn("[WsProxy] upstream frame parse error: {}", reason);
            if (auto sp = weak.lock()) sp->WsClose(1002, "upstream protocol error");
        });

    upstream_->SetOnStreamBytes(
        [this](std::string_view bytes) {
            upstream_parser_.Feed(bytes.data(), bytes.size());
        });
    upstream_->SetOnStreamClose(
        [weak = client_session_]() {
            if (auto sp = weak.lock()) sp->WsClose(1001, "upstream closed");
        });

    upstream_->Connect(
        target_.host, target_.port, std::move(upgrade_request_),
        [](int status_code,
           std::vector<std::pair<std::string, std::string>> /*headers*/,
           std::vector<std::byte> /*body*/) {
            spdlog::debug("[WsProxy] Upstream handshake response status {}", status_code);
        },
        [weak = client_session_](std::string error) {
            spdlog::warn("[WsProxy] Upstream connect error: {}", error);
            if (auto sp = weak.lock()) sp->WsClose(1014, "upstream error");
        });
}

void WsProxyHandler::OnMessage(HttpSession& /*client_session*/,
                                std::string_view data, bool is_text) {
    if (!upstream_ || !upstream_->IsStreaming()) {
        spdlog::debug("[WsProxy] dropping client frame ({} bytes); upstream not ready",
                      data.size());
        return;
    }
    auto opcode = is_text ? ws::WsOpcode::kText : ws::WsOpcode::kBinary;
    auto frame = ws::BuildFrame(opcode, data, /*masked=*/true);
    std::string_view sv(reinterpret_cast<const char*>(frame.data()), frame.size());
    if (!upstream_->SendRaw(sv)) {
        spdlog::warn("[WsProxy] SendRaw failed; closing client");
        if (auto sp = client_session_.lock()) sp->WsClose(1011, "proxy send failed");
    }
}

void WsProxyHandler::OnClose(HttpSession& /*client_session*/,
                              uint16_t code, std::string_view reason) {
    spdlog::debug("[WsProxy] Client closed: code={} reason={}", code, reason);

    if (upstream_ && upstream_->IsStreaming()) {
        // Send a Close frame to upstream before tearing down.
        std::string close_payload;
        close_payload.reserve(2 + reason.size());
        close_payload.push_back(static_cast<char>((code >> 8) & 0xFF));
        close_payload.push_back(static_cast<char>(code & 0xFF));
        close_payload.append(reason);

        auto frame = ws::BuildFrame(ws::WsOpcode::kClose, close_payload, /*masked=*/true);
        upstream_->SendRaw(std::string_view(
            reinterpret_cast<const char*>(frame.data()), frame.size()));
    }

    if (upstream_) {
        upstream_->Close();
        upstream_.reset();
    }
}

} // namespace serverweb::middleware
