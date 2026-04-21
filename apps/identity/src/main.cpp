#include <shared/TraceEvent.h>

#include <serverweb/JwtCodec.h>
#include <serverweb/CookieAuthMiddleware.h>
#include <libiouring_server/http/WebServer.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <optional>
#include <string>

using json = nlohmann::json;
using serverweb::HttpStatus;
using serverweb::RequestContext;

namespace {

uint16_t ReadPort() {
    if (const char* raw = std::getenv("IDENTITY_PORT")) {
        return static_cast<uint16_t>(std::stoi(raw));
    }
    return 18081;
}

std::string ReadJwtSecret() {
    if (const char* raw = std::getenv("JWT_SECRET")) {
        return raw;
    }
    return "demo-shared-secret";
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

std::string BuildCookieValue(const std::string& token) {
    return "token=" + token + "; Path=/; HttpOnly; SameSite=Lax";
}

std::string BuildJsonError(const std::string& message) {
    return json({{"error", message}}).dump();
}

}  // namespace

int main() {
    serverweb::WebServerConfig config;
    config.port = ReadPort();
    config.worker_count = 1;

    serverweb::WebServer server(config);
    serverweb::WebServer::InstallStopSignalHandlers();

    demo::trace::TracePublisher publisher("identity", "access", "identity");
    publisher.SetEventBus(ReadEventBusHost(), ReadEventBusPort());

    const std::string secret = ReadJwtSecret();
    serverweb::auth::JwtCodec jwt(secret);

    const std::string demo_user_id = "user-1";
    const std::string demo_user_name = "Demo User";
    const std::string demo_password = "password";

    server.Get("/health", [](RequestContext& ctx) {
        ctx.response.Json(R"({"ok":true,"service":"identity"})").Send();
    });

    server.Post("/auth/login", [&publisher, &jwt, demo_user_id,
                               demo_user_name, demo_password](RequestContext& ctx) {
        const auto payload = json::parse(ctx.request.body, nullptr, false);
        const auto username = payload.value("username", std::string{});
        const auto password = payload.value("password", std::string{});

        if (username.empty() || password.empty()) {
            publisher.Publish(ctx.request, "auth", "bad_request", "browser", "identity",
                             ctx.request.path, "POST", static_cast<int>(HttpStatus::kBadRequest),
                             "missing credentials");
            ctx.response.Status(HttpStatus::kBadRequest).Json(BuildJsonError("missing credentials")).Send();
            return;
        }

        if (username != "demo" || password != demo_password) {
            publisher.Publish(ctx.request, "auth", "login_failed", "browser", "identity",
                             ctx.request.path, "POST", static_cast<int>(HttpStatus::kUnauthorized),
                             "invalid credentials");
            ctx.response.Status(HttpStatus::kUnauthorized)
                .Json(BuildJsonError("invalid credentials"))
                .Send();
            return;
        }

        const auto now = std::chrono::duration_cast<std::chrono::seconds>(
                             std::chrono::system_clock::now().time_since_epoch())
                             .count();
        const auto exp = now + 3600;
        const std::string token = jwt.Encode({.sub = demo_user_id, .iat = now, .exp = exp});
        const std::string body = json(
            {{"id", demo_user_id}, {"name", demo_user_name}, {"email", "demo@example.com"}})
                                     .dump();

        publisher.Publish(ctx.request, "auth", "login_success", "edge", "identity", ctx.request.path,
                         "POST", static_cast<int>(HttpStatus::kOk), "issued jwt");
        ctx.response.Status(HttpStatus::kOk)
            .Header("Set-Cookie", BuildCookieValue(token))
            .Json(body)
            .Send();
    });

    server.Get("/auth/me", [&publisher, &jwt, &demo_user_id, &demo_user_name](RequestContext& ctx) {
        const auto cookie = ctx.request.GetHeader("Cookie");
        auto maybe_token = serverweb::middleware::CookieAuth::ExtractCookie(cookie, "token");
        if (!maybe_token.has_value()) {
            publisher.Publish(ctx.request, "auth", "auth_missing_cookie", "edge", "identity",
                             ctx.request.path, "GET", static_cast<int>(HttpStatus::kUnauthorized),
                             "no token");
            ctx.response.Status(HttpStatus::kUnauthorized).Json(BuildJsonError("not authenticated")).Send();
            return;
        }

        const auto claims = jwt.Decode(*maybe_token);
        if (!claims.has_value()) {
            publisher.Publish(ctx.request, "auth", "auth_invalid", "edge", "identity",
                             ctx.request.path, "GET", static_cast<int>(HttpStatus::kUnauthorized),
                             "invalid token");
            ctx.response.Status(HttpStatus::kUnauthorized).Json(BuildJsonError("invalid token")).Send();
            return;
        }

        std::string display_name = demo_user_name;
        if (claims->sub == demo_user_id) {
            display_name = demo_user_name;
        }

        publisher.Publish(ctx.request, "auth", "auth_ok", "edge", "identity",
                         ctx.request.path, "GET", static_cast<int>(HttpStatus::kOk),
                         "authenticated");
        ctx.response.Status(HttpStatus::kOk)
            .Json(json({{"id", claims->sub}, {"name", display_name}, {"email", "demo@example.com"}})
                     .dump())
            .Send();
    });

    server.Post("/auth/logout", [](RequestContext& ctx) {
        ctx.response.Status(HttpStatus::kNoContent)
            .Header("Set-Cookie", "token=; Path=/; Max-Age=0")
            .Send();
    });

    server.Start();
    serverweb::WebServer::WaitForStopSignal(std::chrono::seconds(1));
    server.Stop();
    return 0;
}
