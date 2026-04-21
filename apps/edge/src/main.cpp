#include <filesystem>
#include <fstream>
#include <sstream>

#include <libiouring_server/http/StaticFiles.h>
#include <libiouring_server/http/WebServer.h>
#include <libiouring_server/proxy/ReverseProxy.h>

#include <shared/TraceEvent.h>

#include <chrono>
#include <cstdlib>
#include <memory>
#include <string>

using serverweb::RequestContext;

namespace {

uint16_t ReadPort() {
    if (const char* raw = std::getenv("EDGE_PORT")) {
        return static_cast<uint16_t>(std::stoi(raw));
    }
    return 18080;
}

std::filesystem::path StaticRoot() {
    const auto current = std::filesystem::path(__FILE__).parent_path().parent_path();
    if (const char* raw = std::getenv("EDGE_PUBLIC_ROOT")) {
        return std::filesystem::path(raw);
    }
    return current / "public";
}

std::string ReadHost(const char* env) {
    if (const char* raw = std::getenv(env)) return std::string(raw);
    return {};
}

std::string ReadEventBusHost() {
    if (const char* raw = std::getenv("EVENT_BUS_HOST")) return raw;
    return "event_bus";
}

uint16_t ReadEventBusPort() {
    if (const char* raw = std::getenv("EVENT_BUS_PORT")) {
        return static_cast<uint16_t>(std::stoi(raw));
    }
    return 18084;
}

uint16_t ReadPortEnv(const char* env, uint16_t fallback) {
    if (const char* raw = std::getenv(env)) {
        return static_cast<uint16_t>(std::stoi(raw));
    }
    return fallback;
}

}  // namespace

class EdgeTraceMiddleware : public serverweb::IMiddleware {
public:
    explicit EdgeTraceMiddleware(demo::trace::TracePublisher publisher)
        : publisher_(std::move(publisher)) {}

    void Process(RequestContext& ctx, serverweb::NextFn next) override {
        next();
        publisher_.Publish(ctx.request, "edge", "ingress", "browser", "edge",
                          ctx.request.path, "REQUEST",
                          static_cast<int>(ctx.response.StatusCode()),
                          "proxied at edge");
    }

private:
    demo::trace::TracePublisher publisher_;
};

class RetiredTraceStreamMiddleware : public serverweb::IMiddleware {
public:
    void Process(RequestContext& ctx, serverweb::NextFn next) override {
        if (ctx.request.path == "/api/trace/stream") {
            ctx.response.Status(serverweb::HttpStatus::kGone)
                .Json(R"({"error":"SSE removed; use /api/events over HTTP or /ws for realtime delivery"})")
                .Send();
            return;
        }
        next();
    }
};

// Serves index.html for SPA client-side routes that have no static file.
// Must be registered AFTER StaticFiles and BEFORE ReverseProxy so that:
//   - Known static assets are served directly
//   - API/auth/ws paths are never intercepted
class SpaFallbackMiddleware : public serverweb::IMiddleware {
public:
    explicit SpaFallbackMiddleware(std::filesystem::path index_path)
        : index_path_(std::move(index_path)) {}

    void Process(RequestContext& ctx, serverweb::NextFn next) override {
        // Only intercept GET/HEAD for non-API paths
        if (ctx.request.method != serverweb::HttpMethod::kGet &&
            ctx.request.method != serverweb::HttpMethod::kHead) {
            next();
            return;
        }
        const std::string_view p = ctx.request.path;
        if (p.starts_with("/api/") || p.starts_with("/auth/") ||
            p == "/auth" || p.starts_with("/ws") || p == "/health") {
            next();
            return;
        }
        next();
        if (!ctx.response.IsSent()) {
            std::ifstream ifs(index_path_);
            if (ifs) {
                std::ostringstream ss;
                ss << ifs.rdbuf();
                ctx.response
                    .ContentType("text/html; charset=utf-8")
                    .Body(ss.str())
                    .Send();
            }
        }
    }

private:
    std::filesystem::path index_path_;
};

int main() {
    serverweb::WebServerConfig config;
    config.port = ReadPort();
    config.worker_count = 1;

    serverweb::WebServer server(config);
    serverweb::WebServer::InstallStopSignalHandlers();

    const auto identity_host = ReadHost("IDENTITY_HOST");
    const auto app_api_host = ReadHost("APP_API_HOST");
    const auto event_bus_host = ReadHost("EVENT_BUS_HOST");
    const auto realtime_host = ReadHost("REALTIME_GATEWAY_HOST");
    const auto identity_port = ReadPortEnv("IDENTITY_PORT", 18081);
    const auto app_api_port = ReadPortEnv("APP_API_PORT", 18082);
    const auto event_bus_port = ReadPortEnv("EVENT_BUS_PORT", 18084);
    const auto realtime_port = ReadPortEnv("REALTIME_GATEWAY_PORT", 18085);

    demo::trace::TracePublisher edge_publisher("edge", "network", "edge");
    edge_publisher.SetEventBus(ReadEventBusHost(), ReadEventBusPort());
    server.Use(std::make_shared<EdgeTraceMiddleware>(edge_publisher));
    server.Use(std::make_shared<RetiredTraceStreamMiddleware>());

    serverweb::middleware::StaticFilesOptions opts{
        .root = StaticRoot(),
        .prefix = "/",
        .index_files = {"index.html"},
    };
    server.Use(std::make_shared<serverweb::middleware::StaticFiles>(opts));
    server.Use(std::make_shared<SpaFallbackMiddleware>(StaticRoot() / "index.html"));

    auto reverse_proxy = std::make_shared<serverweb::middleware::ReverseProxy>(
        serverweb::middleware::ReverseProxyOptions{
            .routes = {
                { .host_pattern="*", .path_prefix="/auth/", .upstream_host=identity_host.empty() ? "identity" : identity_host, .upstream_port=identity_port },
                { .host_pattern="*", .path_prefix="/auth", .upstream_host=identity_host.empty() ? "identity" : identity_host, .upstream_port=identity_port },
                { .host_pattern="*", .path_prefix="/api/events", .upstream_host=event_bus_host.empty() ? "event_bus" : event_bus_host, .upstream_port=event_bus_port },
                { .host_pattern="*", .path_prefix="/api/connections", .upstream_host=realtime_host.empty() ? "realtime_gateway" : realtime_host, .upstream_port=realtime_port },
                { .host_pattern="*", .path_prefix="/api", .upstream_host=app_api_host.empty() ? "app_api" : app_api_host, .upstream_port=app_api_port },
                { .host_pattern="*", .path_prefix="/ws", .upstream_host=realtime_host.empty() ? "realtime_gateway" : realtime_host, .upstream_port=realtime_port },
            },
        });
    server.Use(reverse_proxy);

    const auto proxy_passthrough = [](serverweb::RequestContext&) {
        // Intentionally empty. All handling is done in reverse-proxy middleware.
    };

    // Register explicit API/auth/ws paths so middleware pipeline executes for
    // these routes (framework only applies middleware to matched routes).
    // Wildcards must include a name, e.g. `*path`, to be treated as "rest of path".
    server.Get("/auth/*path", proxy_passthrough);
    server.Post("/auth/*path", proxy_passthrough);
    server.Get("/api/trace/stream", [](RequestContext& ctx) {
        ctx.response.Status(serverweb::HttpStatus::kGone)
            .Json(R"({"error":"SSE removed; use /api/events over HTTP or /ws for realtime delivery"})")
            .Send();
    });
    server.Get("/api/*path", proxy_passthrough);
    server.Post("/api/*path", proxy_passthrough);
    server.Put("/api/*path", proxy_passthrough);
    server.Delete("/api/*path", proxy_passthrough);
    server.Get("/", proxy_passthrough);
    server.Get("/ws", proxy_passthrough);
    server.Get("/*path", proxy_passthrough);

    server.Get("/health", [](RequestContext& ctx) {
        ctx.response.Json(R"({"ok":true,"service":"edge"})").Send();
    });

    server.Start();
    serverweb::WebServer::WaitForStopSignal(std::chrono::seconds(1));
    server.Stop();
    return 0;
}
