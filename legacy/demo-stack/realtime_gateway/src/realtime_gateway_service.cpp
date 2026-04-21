#include "realtime_gateway_service.h"

#include <shared/TraceEvent.h>

#include <serverweb/HttpResponse.h>
#include <serverweb/HttpSession.h>
#include <libiouring_server/http/WebServer.h>

#include <chrono>
#include <cstdlib>
#include <algorithm>
#include <exception>
#include <memory>
#include <string>

using serverweb::HttpStatus;
using serverweb::RequestContext;

namespace {

std::uint16_t ReadPort() {
    if (const char* raw = std::getenv("REALTIME_GATEWAY_PORT")) {
        return static_cast<std::uint16_t>(std::stoi(raw));
    }
    return 18085;
}

std::string ReadEventBusHost() {
    if (const char* raw = std::getenv("EVENT_BUS_HOST")) return raw;
    return "event_bus";
}

std::uint16_t ReadEventBusPort() {
    if (const char* raw = std::getenv("EVENT_BUS_PORT")) {
        return static_cast<std::uint16_t>(std::stoi(raw));
    }
    return 18084;
}

}  // namespace

RealtimeGatewayService::Handler::Handler(RealtimeGatewayService& owner)
    : owner_(owner) {}

void RealtimeGatewayService::Handler::OnOpen(serverweb::HttpSession& session) {
    owner_.RegisterClient(std::static_pointer_cast<serverweb::HttpSession>(session.shared_from_this()));
}

void RealtimeGatewayService::Handler::OnMessage(serverweb::HttpSession&, std::string_view data, bool is_text) {
    // Client-originated pushes are not yet handled in v1.
    (void)is_text;
    (void)data;
}

void RealtimeGatewayService::Handler::OnClose(serverweb::HttpSession& session,
                                        std::uint16_t, std::string_view) {
    owner_.UnregisterClient(std::static_pointer_cast<serverweb::HttpSession>(session.shared_from_this()));
}

RealtimeGatewayService::RealtimeGatewayService()
    : port_(ReadPort()),
      publisher_("realtime_gateway", "realtime", "gateway"),
      server_({
            .port = port_,
            .worker_count = 1,
      }) {
    publisher_.SetEventBus(ReadEventBusHost(), ReadEventBusPort());
}

void RealtimeGatewayService::RegisterClient(std::shared_ptr<serverweb::HttpSession> session) {
    std::lock_guard<std::mutex> lock(clients_mu_);
    clients_.erase(
        std::remove_if(clients_.begin(), clients_.end(),
                       [](const std::weak_ptr<serverweb::HttpSession>& client) {
                           return client.expired();
                       }),
        clients_.end());
    clients_.push_back(std::move(session));
}

void RealtimeGatewayService::UnregisterClient(std::shared_ptr<serverweb::HttpSession> session) {
    std::lock_guard<std::mutex> lock(clients_mu_);
    clients_.erase(
        std::remove_if(clients_.begin(), clients_.end(),
                       [&](const std::weak_ptr<serverweb::HttpSession>& client) {
                           auto live = client.lock();
                           if (!live) return true;
                           return live == session;
                       }),
        clients_.end());
}

int RealtimeGatewayService::Clients() const {
    std::lock_guard lock(clients_mu_);
    return static_cast<int>(clients_.size());
}

void RealtimeGatewayService::Broadcast(const std::string& payload) {
    std::lock_guard<std::mutex> lock(clients_mu_);
    for (auto it = clients_.begin(); it != clients_.end();) {
        auto client = it->lock();
        if (!client) {
            it = clients_.erase(it);
            continue;
        }
        try {
            client->SendText(payload);
        } catch (const std::exception&) {
            it = clients_.erase(it);
            continue;
        }
        ++it;
    }
}

void RealtimeGatewayService::RegisterRoutes() {
    server_.Get("/health", [](RequestContext& ctx) {
        ctx.response.Json(R"({"ok":true,"service":"realtime_gateway"})").Send();
    });

    server_.WebSocket("/ws", std::make_shared<RealtimeGatewayService::Handler>(*this));

    server_.Get("/api/connections", [this](RequestContext& ctx) {
        ctx.response.Json(std::string("{\"connections\":") + std::to_string(Clients()) + "}").Send();
    });

    server_.Post("/api/broadcast", [this](RequestContext& ctx) {
        auto payload = ctx.request.body;
        if (payload.empty()) {
            ctx.response.Status(HttpStatus::kBadRequest)
                .Json(R"({"error":"payload required"})").Send();
            return;
        }
        Broadcast(payload);
        publisher_.Publish(ctx.request, "realtime", "broadcast", "app_api", "realtime_gateway",
                         ctx.request.path, "POST", static_cast<int>(HttpStatus::kOk),
                         "broadcast message");
        ctx.response.Json(R"({"ok":true})").Send();
    });
}

void RealtimeGatewayService::Start() {
    RegisterRoutes();
    server_.Start();
}
