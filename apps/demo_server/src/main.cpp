#include "auth_service.h"
#include "domain_store.h"
#include "realtime_hub.h"

#include <libiouring_server/http/CookieAuthMiddleware.h>
#include <libiouring_server/http/HttpMethod.h>
#include <libiouring_server/http/HttpStatus.h>
#include <libiouring_server/http/StaticFiles.h>
#include <libiouring_server/http/WebServer.h>
#include <libiouring_server/ws/WebSocketHandler.h>
#include <libiouring_server/ws/WsHandshake.h>

#include <nlohmann/json.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

using json = nlohmann::json;
using serverweb::HttpStatus;
using serverweb::RequestContext;

namespace {

std::uint16_t ReadPort() {
    if (const char* raw = std::getenv("DEMO_SERVER_PORT")) {
        return static_cast<std::uint16_t>(std::stoi(raw));
    }
    return 18080;
}

std::string ReadJwtSecret() {
    if (const char* raw = std::getenv("JWT_SECRET")) {
        return raw;
    }
    return "demo-shared-secret";
}

std::filesystem::path PublicRoot() {
    const auto current = std::filesystem::path(__FILE__).parent_path().parent_path();
    if (const char* raw = std::getenv("DEMO_SERVER_PUBLIC_ROOT")) {
        return std::filesystem::path(raw);
    }
    return current / "public";
}

std::string BuildJsonError(std::string_view message) {
    return json({{"error", message}}).dump();
}

void SendJsonError(RequestContext& ctx, HttpStatus status, std::string_view message) {
    ctx.response.Status(status).Json(BuildJsonError(message)).Send();
}

std::optional<json> ParseJsonBody(RequestContext& ctx) {
    auto parsed = json::parse(ctx.request.body, nullptr, false);
    if (!parsed.is_object()) {
        return std::nullopt;
    }
    return parsed;
}

class SpaFallbackMiddleware final : public serverweb::IMiddleware {
public:
    explicit SpaFallbackMiddleware(std::filesystem::path index_path)
        : index_path_(std::move(index_path)) {}

    void Process(RequestContext& ctx, serverweb::NextFn next) override {
        if (ctx.request.method != serverweb::HttpMethod::kGet &&
            ctx.request.method != serverweb::HttpMethod::kHead) {
            next();
            return;
        }

        const std::string_view path = ctx.request.path;
        if (path.starts_with("/api/") || path.starts_with("/auth/") ||
            path.starts_with("/ws/") || path == "/health") {
            next();
            return;
        }
        if (path.find('.') != std::string_view::npos) {
            next();
            return;
        }

        std::ifstream file(index_path_);
        if (!file) {
            next();
            return;
        }

        std::ostringstream content;
        content << file.rdbuf();
        ctx.response
            .ContentType("text/html; charset=utf-8")
            .Body(content.str())
            .Send();
    }

private:
    std::filesystem::path index_path_;
};

class WorkspaceSocketHandler final : public serverweb::ws::WebSocketHandler {
public:
    explicit WorkspaceSocketHandler(std::shared_ptr<demo_server::IRealtimeHub> hub)
        : hub_(std::move(hub)) {}

    void OnMessage(serverweb::HttpSession&, std::string_view, bool) override {
        // The demo keeps writes on the HTTP API so the socket stays a pure
        // server-push channel.
    }

    void OnClose(serverweb::HttpSession& session,
                 std::uint16_t,
                 std::string_view) override {
        hub_->Unregister(session);
    }

private:
    std::shared_ptr<demo_server::IRealtimeHub> hub_;
};

} // namespace

int main() {
    const auto jwt_secret = ReadJwtSecret();
    auto auth_service = std::make_shared<demo_server::DemoAuthService>(jwt_secret);
    auto repository = std::make_shared<demo_server::InMemoryWorkspaceRepository>();
    auto realtime_hub = std::make_shared<demo_server::InMemoryRealtimeHub>();
    auto ws_handler = std::make_shared<WorkspaceSocketHandler>(realtime_hub);

    serverweb::WebServerConfig config;
    config.port = ReadPort();
    config.worker_count = 1;

    serverweb::WebServer server(config);
    serverweb::WebServer::InstallStopSignalHandlers();

    const auto public_root = PublicRoot();
    server.Use(std::make_shared<serverweb::middleware::StaticFiles>(
        serverweb::middleware::StaticFilesOptions{
            .root = public_root,
            .prefix = "/",
            .index_files = {"index.html"},
        }));
    server.Use(std::make_shared<SpaFallbackMiddleware>(public_root / "index.html"));

    server.Get("/health", [](RequestContext& ctx) {
        ctx.response.Json(R"({"ok":true,"service":"demo_server"})").Send();
    });

    server.Post("/auth/login", [auth_service](RequestContext& ctx) {
        auto payload = ParseJsonBody(ctx);
        if (!payload.has_value()) {
            SendJsonError(ctx, HttpStatus::kBadRequest, "invalid json");
            return;
        }

        const auto username = payload->value("username", std::string{});
        const auto password = payload->value("password", std::string{});
        if (username.empty() || password.empty()) {
            SendJsonError(ctx, HttpStatus::kBadRequest, "missing credentials");
            return;
        }

        auto token = auth_service->Login(username, password);
        if (!token.has_value()) {
            SendJsonError(ctx, HttpStatus::kUnauthorized, "invalid credentials");
            return;
        }

        ctx.response
            .Header("Set-Cookie", demo_server::BuildSessionCookie(*token))
            .Json(demo_server::ToJson(auth_service->DefaultUser()).dump())
            .Send();
    });

    server.Get("/auth/me", [auth_service](RequestContext& ctx) {
        auto user = auth_service->Authenticate(ctx.request);
        if (!user.has_value()) {
            SendJsonError(ctx, HttpStatus::kUnauthorized, "not authenticated");
            return;
        }

        ctx.response.Json(demo_server::ToJson(*user).dump()).Send();
    });

    server.Post("/auth/logout", [](RequestContext& ctx) {
        ctx.response
            .Status(HttpStatus::kNoContent)
            .Header("Set-Cookie", demo_server::BuildExpiredSessionCookie())
            .Send();
    });

    auto api = server.Group("/api");
    api.Use(std::make_shared<serverweb::middleware::CookieAuth>(
        serverweb::middleware::CookieAuthOptions{
            .jwt_secret = jwt_secret,
            .cookie_name = "token",
        }));

    api.Get("/workspaces", [repository](RequestContext& ctx) {
        json out = json::array();
        for (const auto& workspace : repository->ListWorkspaces()) {
            out.push_back(demo_server::ToSummaryJson(workspace));
        }
        ctx.response.Json(out.dump()).Send();
    });

    api.Post("/workspaces", [repository](RequestContext& ctx) {
        auto payload = ParseJsonBody(ctx);
        if (!payload.has_value()) {
            SendJsonError(ctx, HttpStatus::kBadRequest, "invalid json");
            return;
        }

        const auto name = payload->value("name", std::string{});
        const auto description = payload->value("description", std::string{});
        if (name.empty()) {
            SendJsonError(ctx, HttpStatus::kBadRequest, "name required");
            return;
        }

        const auto workspace = repository->CreateWorkspace(name, description);
        ctx.response
            .Status(HttpStatus::kCreated)
            .Json(demo_server::ToSummaryJson(workspace).dump())
            .Send();
    });

    api.Get("/workspaces/:id", [repository](RequestContext& ctx) {
        const auto workspace_id = ctx.request.ParamAs<int>("id").value_or(-1);
        auto workspace = repository->GetWorkspace(workspace_id);
        if (!workspace.has_value()) {
            SendJsonError(ctx, HttpStatus::kNotFound, "workspace not found");
            return;
        }
        ctx.response.Json(demo_server::ToDetailJson(*workspace).dump()).Send();
    });

    api.Get("/workspaces/:id/documents", [repository](RequestContext& ctx) {
        const auto workspace_id = ctx.request.ParamAs<int>("id").value_or(-1);
        auto workspace = repository->GetWorkspace(workspace_id);
        if (!workspace.has_value()) {
            SendJsonError(ctx, HttpStatus::kNotFound, "workspace not found");
            return;
        }

        json out = json::array();
        for (const auto& document : workspace->documents) {
            out.push_back(demo_server::ToJson(document));
        }
        ctx.response.Json(out.dump()).Send();
    });

    api.Post("/workspaces/:id/documents", [repository, realtime_hub](RequestContext& ctx) {
        const auto workspace_id = ctx.request.ParamAs<int>("id").value_or(-1);
        auto payload = ParseJsonBody(ctx);
        if (workspace_id < 0 || !payload.has_value()) {
            SendJsonError(ctx, HttpStatus::kBadRequest, "invalid request");
            return;
        }

        const auto title = payload->value("title", std::string{});
        const auto body = payload->value("body", std::string{});
        if (title.empty()) {
            SendJsonError(ctx, HttpStatus::kBadRequest, "title required");
            return;
        }

        auto document = repository->AddDocument(workspace_id, title, body);
        if (!document.has_value()) {
            SendJsonError(ctx, HttpStatus::kNotFound, "workspace not found");
            return;
        }

        json event = {
            {"type", "document_created"},
            {"workspace_id", workspace_id},
            {"request_id", ctx.request.request_id},
            {"timestamp_ms", demo_server::NowMs()},
            {"payload", demo_server::ToJson(*document)},
        };
        realtime_hub->Broadcast(workspace_id, event.dump());

        ctx.response
            .Status(HttpStatus::kCreated)
            .Json(demo_server::ToJson(*document).dump())
            .Send();
    });

    api.Get("/workspaces/:id/messages", [repository](RequestContext& ctx) {
        const auto workspace_id = ctx.request.ParamAs<int>("id").value_or(-1);
        auto workspace = repository->GetWorkspace(workspace_id);
        if (!workspace.has_value()) {
            SendJsonError(ctx, HttpStatus::kNotFound, "workspace not found");
            return;
        }

        json out = json::array();
        for (const auto& message : workspace->messages) {
            out.push_back(demo_server::ToJson(message));
        }
        ctx.response.Json(out.dump()).Send();
    });

    api.Post("/workspaces/:id/messages", [repository, realtime_hub](RequestContext& ctx) {
        const auto workspace_id = ctx.request.ParamAs<int>("id").value_or(-1);
        auto payload = ParseJsonBody(ctx);
        if (workspace_id < 0 || !payload.has_value()) {
            SendJsonError(ctx, HttpStatus::kBadRequest, "invalid request");
            return;
        }

        const auto text = payload->value("text", std::string{});
        if (text.empty()) {
            SendJsonError(ctx, HttpStatus::kBadRequest, "text required");
            return;
        }

        auto message = repository->AddMessage(
            workspace_id,
            ctx.request.authenticated_user_id.empty()
                ? "unknown"
                : ctx.request.authenticated_user_id,
            text);
        if (!message.has_value()) {
            SendJsonError(ctx, HttpStatus::kNotFound, "workspace not found");
            return;
        }

        json event = {
            {"type", "message_created"},
            {"workspace_id", workspace_id},
            {"request_id", ctx.request.request_id},
            {"timestamp_ms", demo_server::NowMs()},
            {"payload", demo_server::ToJson(*message)},
        };
        realtime_hub->Broadcast(workspace_id, event.dump());

        ctx.response
            .Status(HttpStatus::kCreated)
            .Json(demo_server::ToJson(*message).dump())
            .Send();
    });

    api.Get("/connections", [realtime_hub](RequestContext& ctx) {
        ctx.response.Json(json({
            {"connections", realtime_hub->Connections()},
        }).dump()).Send();
    });

    server.Get("/ws/workspaces/:id", [auth_service, repository, realtime_hub, ws_handler](RequestContext& ctx) {
        const auto workspace_id = ctx.request.ParamAs<int>("id").value_or(-1);
        if (workspace_id < 0 || !repository->GetWorkspace(workspace_id).has_value()) {
            SendJsonError(ctx, HttpStatus::kNotFound, "workspace not found");
            return;
        }
        if (!serverweb::ws::WsHandshake::ValidateUpgrade(ctx.request)) {
            SendJsonError(ctx, HttpStatus::kBadRequest, "websocket upgrade required");
            return;
        }

        auto user = auth_service->Authenticate(ctx.request);
        if (!user.has_value()) {
            SendJsonError(ctx, HttpStatus::kUnauthorized, "not authenticated");
            return;
        }

        const auto accept_key = serverweb::ws::WsHandshake::ComputeAcceptKey(
            ctx.request.GetHeader("Sec-WebSocket-Key"));
        auto upgrade = serverweb::ws::WsHandshake::BuildUpgradeResponse(accept_key, ctx.pool);
        auto session = std::static_pointer_cast<serverweb::HttpSession>(
            ctx.session.shared_from_this());
        realtime_hub->Register(static_cast<std::uint64_t>(workspace_id), session);

        ctx.session.SendResponse(std::move(upgrade));
        ctx.response.MarkSent();
        ctx.session.UpgradeToWebSocket(ws_handler);

        json connected = {
            {"type", "connected"},
            {"workspace_id", workspace_id},
            {"request_id", ctx.request.request_id},
            {"timestamp_ms", demo_server::NowMs()},
            {"payload", {
                {"user", demo_server::ToJson(*user)},
            }},
        };
        session->SendText(connected.dump());
    });

    server.Start();
    serverweb::WebServer::WaitForStopSignal(std::chrono::seconds(1));
    server.Stop();
    return 0;
}
