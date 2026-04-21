#include <shared/HttpClient.h>
#include <shared/TraceEvent.h>

#include <serverweb/CookieAuthMiddleware.h>
#include <libiouring_server/http/WebServer.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <string>

using json = nlohmann::json;
using serverweb::HttpStatus;
using serverweb::RequestContext;

namespace {

uint16_t ReadPort() {
    if (const char* raw = std::getenv("APP_API_PORT")) {
        return static_cast<uint16_t>(std::stoi(raw));
    }
    return 18082;
}

std::string ReadStateHost() {
    if (const char* raw = std::getenv("STATE_STORE_HOST")) return raw;
    return "state_store";
}

uint16_t ReadStatePort() {
    if (const char* raw = std::getenv("STATE_STORE_PORT")) {
        return static_cast<uint16_t>(std::stoi(raw));
    }
    return 18083;
}

std::string ReadRealtimeHost() {
    if (const char* raw = std::getenv("REALTIME_GATEWAY_HOST")) return raw;
    return "realtime_gateway";
}

uint16_t ReadRealtimePort() {
    if (const char* raw = std::getenv("REALTIME_GATEWAY_PORT")) {
        return static_cast<uint16_t>(std::stoi(raw));
    }
    return 18085;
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

std::string ReadJwtSecret() {
    if (const char* raw = std::getenv("JWT_SECRET")) return raw;
    return "demo-shared-secret";
}

std::vector<std::pair<std::string, std::string>> BuildForwardedHeaders(
    const serverweb::HttpRequest& req, const std::string& request_id) {
    std::vector<std::pair<std::string, std::string>> headers = {
        {"X-Request-Id", request_id},
    };
    auto cookie = req.GetHeader("Cookie");
    if (!cookie.empty()) {
        headers.push_back({"Cookie", std::string(cookie)});
    }
    return headers;
}

int AsStatus(int status, HttpStatus fallback) {
    return status != 0 ? status : static_cast<int>(fallback);
}

HttpStatus ToHttpStatus(int status, HttpStatus fallback) {
    switch (status) {
        case 200: return HttpStatus::kOk;
        case 201: return HttpStatus::kCreated;
        case 400: return HttpStatus::kBadRequest;
        case 401: return HttpStatus::kUnauthorized;
        case 403: return HttpStatus::kForbidden;
        case 404: return HttpStatus::kNotFound;
        case 410: return HttpStatus::kGone;
        case 500: return HttpStatus::kInternalServerError;
        case 502: return HttpStatus::kBadGateway;
        case 503: return HttpStatus::kServiceUnavailable;
        default: return fallback;
    }
}

}  // namespace

int main() {
    serverweb::WebServerConfig config;
    config.port = ReadPort();
    config.worker_count = 1;

    serverweb::WebServer server(config);
    serverweb::WebServer::InstallStopSignalHandlers();

    demo::trace::TracePublisher publisher("app_api", "api", "app_api");
    publisher.SetEventBus(ReadEventBusHost(), ReadEventBusPort());

    const std::string state_host = ReadStateHost();
    const std::uint16_t state_port = ReadStatePort();
    const std::string realtime_host = ReadRealtimeHost();
    const std::uint16_t realtime_port = ReadRealtimePort();

    serverweb::middleware::CookieAuthOptions auth_opts{
        .jwt_secret = ReadJwtSecret(),
        .cookie_name = "token",
        .exclude_paths = {"/auth", "/health"},
    };
    server.Use(std::make_shared<serverweb::middleware::CookieAuth>(std::move(auth_opts)));

    server.Get("/health", [](RequestContext& ctx) {
        ctx.response.Json(R"({"ok":true,"service":"app_api"})").Send();
    });

    server.Get("/api/workspaces", [state_host, state_port, &publisher](RequestContext& ctx) {
        const std::string request_id = ctx.request.request_id;
        const auto resp = demo::HttpClient::Get(state_host, state_port, "/state/workspaces",
                                         {{"X-Request-Id", request_id}});
        if (resp.status < 200 || resp.status >= 300) {
            publisher.Publish(ctx.request, "api", "workspaces_error", "app_api", "state_store",
                             "/api/workspaces", "GET",
                             AsStatus(resp.status, HttpStatus::kBadGateway),
                             "state_store unavailable");
            ctx.response.Status(HttpStatus::kBadGateway).Json(R"({"error":"state store unavailable"})").Send();
            return;
        }
        publisher.Publish(ctx.request, "api", "workspaces", "app_api", "state_store",
                         "/api/workspaces", "GET", static_cast<int>(resp.status),
                         "list workspaces");
        ctx.response.Status(HttpStatus::kOk).Body(resp.body).ContentType("application/json").Send();
    });

    server.Get("/api/workspaces/:id", [state_host, state_port, &publisher](RequestContext& ctx) {
        const auto ws_id = ctx.request.ParamAs<int>("id").value_or(-1);
        const auto path = "/state/workspaces/" + std::to_string(ws_id);
        const auto request_id = ctx.request.request_id;
        const auto resp = demo::HttpClient::Get(state_host, state_port, path,
                                         {{"X-Request-Id", request_id}});
        if (resp.status != static_cast<int>(HttpStatus::kOk)) {
            publisher.Publish(ctx.request, "api", "workspace_missing", "app_api", "state_store",
                             "/api/workspaces/{id}", "GET",
                             AsStatus(resp.status, HttpStatus::kNotFound),
                             "workspace not found");
            ctx.response.Status(HttpStatus::kNotFound).Json(R"({"error":"not found"})").Send();
            return;
        }
        publisher.Publish(ctx.request, "api", "workspace", "app_api", "state_store",
                         "/api/workspaces/{id}", "GET", static_cast<int>(resp.status),
                         "workspace details");
        ctx.response.Status(HttpStatus::kOk).Body(resp.body).ContentType("application/json").Send();
    });

    server.Post("/api/workspaces", [state_host, state_port, &publisher](RequestContext& ctx) {
        auto payload = json::parse(ctx.request.body, nullptr, false);
        if (!payload.is_object()) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"invalid json"})").Send();
            return;
        }
        const auto name = payload.value("name", std::string{});
        if (name.empty()) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"name required"})").Send();
            return;
        }
        const auto request_id = ctx.request.request_id;
        const auto resp = demo::HttpClient::Post(
            state_host, state_port, "/state/workspaces", payload.dump(),
            BuildForwardedHeaders(ctx.request, request_id));
        if (resp.status != static_cast<int>(HttpStatus::kCreated)) {
            publisher.Publish(ctx.request, "api", "workspace_create_failed", "app_api", "state_store",
                             "/api/workspaces", "POST",
                             AsStatus(resp.status, HttpStatus::kBadGateway),
                             "workspace create failed");
            ctx.response.Status(ToHttpStatus(resp.status, HttpStatus::kBadGateway))
                .Body(resp.body.empty() ? R"({"error":"workspace create failed"})" : resp.body)
                .ContentType("application/json")
                .Send();
            return;
        }
        publisher.Publish(ctx.request, "api", "workspace_created", "app_api", "state_store",
                         "/api/workspaces", "POST", static_cast<int>(resp.status),
                         "workspace created");
        ctx.response.Status(HttpStatus::kCreated).Body(resp.body).ContentType("application/json").Send();
    });

    server.Delete("/api/workspaces/:id", [state_host, state_port, &publisher](RequestContext& ctx) {
        const auto ws_id = ctx.request.ParamAs<int>("id").value_or(-1);
        if (ws_id < 0) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"invalid workspace id"})").Send();
            return;
        }
        const auto request_id = ctx.request.request_id;
        const auto resp = demo::HttpClient::Delete(
            state_host, state_port, "/state/workspaces/" + std::to_string(ws_id),
            BuildForwardedHeaders(ctx.request, request_id));
        if (resp.status != static_cast<int>(HttpStatus::kOk)) {
            publisher.Publish(ctx.request, "api", "workspace_delete_failed", "app_api", "state_store",
                             "/api/workspaces/{id}", "DELETE",
                             AsStatus(resp.status, HttpStatus::kBadGateway),
                             "workspace delete failed");
            ctx.response.Status(ToHttpStatus(resp.status, HttpStatus::kBadGateway))
                .Body(resp.body.empty() ? R"({"error":"workspace delete failed"})" : resp.body)
                .ContentType("application/json")
                .Send();
            return;
        }
        publisher.Publish(ctx.request, "api", "workspace_deleted", "app_api", "state_store",
                         "/api/workspaces/{id}", "DELETE", static_cast<int>(resp.status),
                         "workspace deleted");
        ctx.response.Status(HttpStatus::kOk).Body(resp.body).ContentType("application/json").Send();
    });

    server.Get("/api/documents/:id", [state_host, state_port, &publisher](RequestContext& ctx) {
        const auto doc_id = ctx.request.ParamAs<int>("id").value_or(-1);
        if (doc_id < 0) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"invalid document id"})").Send();
            return;
        }
        const auto request_id = ctx.request.request_id;
        const auto resp = demo::HttpClient::Get(state_host, state_port,
                                         "/state/documents/" + std::to_string(doc_id),
                                         {{"X-Request-Id", request_id}});
        if (resp.status != static_cast<int>(HttpStatus::kOk)) {
            publisher.Publish(ctx.request, "api", "document_missing", "app_api", "state_store",
                             "/api/documents/{id}", "GET",
                             AsStatus(resp.status, HttpStatus::kNotFound),
                             "document not found");
            ctx.response.Status(HttpStatus::kNotFound).Json(R"({"error":"document not found"})").Send();
            return;
        }
        publisher.Publish(ctx.request, "api", "document", "app_api", "state_store",
                         "/api/documents/{id}", "GET", static_cast<int>(resp.status),
                         "document detail");
        ctx.response.Status(HttpStatus::kOk).Body(resp.body).ContentType("application/json").Send();
    });

    server.Get("/api/documents", [state_host, state_port, &publisher](RequestContext& ctx) {
        const auto request_id = ctx.request.request_id;
        const auto resp = demo::HttpClient::Get(state_host, state_port, "/state/documents",
                                         {{"X-Request-Id", request_id}});
        if (resp.status < 200 || resp.status >= 300) {
            publisher.Publish(ctx.request, "api", "documents_error", "app_api", "state_store",
                             "/api/documents", "GET", static_cast<int>(resp.status),
                             "documents listing failed");
            ctx.response.Status(HttpStatus::kBadGateway).Json(R"({"error":"state store unavailable"})").Send();
            return;
        }
        publisher.Publish(ctx.request, "api", "documents", "app_api", "state_store",
                         "/api/documents", "GET", static_cast<int>(resp.status),
                         "list documents");
        ctx.response.Status(HttpStatus::kOk).Body(resp.body).ContentType("application/json").Send();
    });

    server.Post("/api/workspaces/:id/documents", [state_host, state_port, &publisher](RequestContext& ctx) {
        const auto ws_id = ctx.request.ParamAs<int>("id").value_or(-1);
        auto payload = json::parse(ctx.request.body, nullptr, false);
        if (ws_id < 0 || !payload.is_object()) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"invalid request"})").Send();
            return;
        }
        if (payload.value("title", std::string{}).empty()) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"title required"})").Send();
            return;
        }
        const auto request_id = ctx.request.request_id;
        const auto resp = demo::HttpClient::Post(
            state_host, state_port, "/state/workspaces/" + std::to_string(ws_id) + "/documents",
            payload.dump(), BuildForwardedHeaders(ctx.request, request_id));
        if (resp.status != static_cast<int>(HttpStatus::kCreated)) {
            publisher.Publish(ctx.request, "api", "document_create_failed", "app_api", "state_store",
                             "/api/workspaces/{id}/documents", "POST",
                             AsStatus(resp.status, HttpStatus::kBadGateway),
                             "document create failed");
            ctx.response.Status(ToHttpStatus(resp.status, HttpStatus::kBadGateway))
                .Body(resp.body.empty() ? R"({"error":"document create failed"})" : resp.body)
                .ContentType("application/json")
                .Send();
            return;
        }
        publisher.Publish(ctx.request, "api", "document_created", "app_api", "state_store",
                         "/api/workspaces/{id}/documents", "POST", static_cast<int>(resp.status),
                         "document created");
        ctx.response.Status(HttpStatus::kCreated).Body(resp.body).ContentType("application/json").Send();
    });

    server.Post("/api/workspaces/:id/files", [state_host, state_port, &publisher](RequestContext& ctx) {
        const auto ws_id = ctx.request.ParamAs<int>("id").value_or(-1);
        auto payload = json::parse(ctx.request.body, nullptr, false);
        if (ws_id < 0 || !payload.is_object()) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"invalid request"})").Send();
            return;
        }
        if (payload.value("name", std::string{}).empty()) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"name required"})").Send();
            return;
        }
        const auto request_id = ctx.request.request_id;
        const auto resp = demo::HttpClient::Post(
            state_host, state_port, "/state/workspaces/" + std::to_string(ws_id) + "/files",
            payload.dump(), BuildForwardedHeaders(ctx.request, request_id));
        if (resp.status != static_cast<int>(HttpStatus::kCreated)) {
            publisher.Publish(ctx.request, "api", "file_create_failed", "app_api", "state_store",
                             "/api/workspaces/{id}/files", "POST",
                             AsStatus(resp.status, HttpStatus::kBadGateway),
                             "file create failed");
            ctx.response.Status(ToHttpStatus(resp.status, HttpStatus::kBadGateway))
                .Body(resp.body.empty() ? R"({"error":"file create failed"})" : resp.body)
                .ContentType("application/json")
                .Send();
            return;
        }
        publisher.Publish(ctx.request, "api", "file_created", "app_api", "state_store",
                         "/api/workspaces/{id}/files", "POST", static_cast<int>(resp.status),
                         "file created");
        ctx.response.Status(HttpStatus::kCreated).Body(resp.body).ContentType("application/json").Send();
    });

    server.Post("/api/messages", [state_host, state_port, realtime_host, realtime_port,
                                 &publisher](RequestContext& ctx) {
        auto payload = json::parse(ctx.request.body, nullptr, false);
        if (!payload.is_object()) {
            ctx.response.Status(HttpStatus::kBadRequest).Json(R"({"error":"invalid json"})").Send();
            return;
        }
        if (!payload.contains("workspace_id") || !payload.contains("document_id") ||
            !payload.contains("message")) {
            ctx.response.Status(HttpStatus::kBadRequest)
                .Json(R"({"error":"workspace_id, document_id, message required"})")
                .Send();
            return;
        }

        const auto request_id = ctx.request.request_id;
        auto outbound_msg = payload;
        outbound_msg["request_id"] = request_id;
        outbound_msg["service"] = "app_api";
        outbound_msg["from"] = ctx.request.authenticated_user_id.empty() ? "browser" : "app_api";
        outbound_msg["ts"] = demo::trace::NowMs();

        auto saved = demo::HttpClient::Post(state_host, state_port, "/state/messages",
                                     json({{"body", outbound_msg.dump()}}).dump(),
                                     BuildForwardedHeaders(ctx.request, request_id));
        if (saved.status < 200 || saved.status >= 300) {
            publisher.Publish(ctx.request, "api", "message_store_failed", "app_api", "state_store",
                             "/api/messages", "POST",
                             AsStatus(saved.status, HttpStatus::kBadGateway),
                             "message persist failed");
            ctx.response.Status(HttpStatus::kBadGateway)
                .Json(R"({"error":"state store unavailable"})")
                .Send();
            return;
        }

        auto broadcast = demo::HttpClient::Post(realtime_host, realtime_port, "/api/broadcast",
                                         outbound_msg.dump(),
                                         BuildForwardedHeaders(ctx.request, request_id));
        if (broadcast.status < 200 || broadcast.status >= 300) {
            publisher.Publish(ctx.request, "api", "realtime_broadcast_failed", "app_api",
                             "realtime_gateway", "/api/messages", "POST",
                             AsStatus(broadcast.status, HttpStatus::kBadGateway),
                             "broadcast failed");
            ctx.response.Status(HttpStatus::kBadGateway).Json(R"({"error":"realtime unavailable"})").Send();
            return;
        }

        publisher.Publish(ctx.request, "api", "message_posted", "app_api", "realtime_gateway",
                         "/api/messages", "POST", static_cast<int>(HttpStatus::kCreated),
                         "message broadcast");
        ctx.response.Status(HttpStatus::kCreated).Body(outbound_msg.dump())
            .ContentType("application/json")
            .Send();
    });

    server.Start();
    serverweb::WebServer::WaitForStopSignal(std::chrono::seconds(1));
    server.Stop();
    return 0;
}
