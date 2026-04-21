#pragma once

#include <libiouring_server/http/WebServer.h>
#include <libiouring_server/ws/WebSocketHandler.h>
#include <shared/TraceEvent.h>

#include <mutex>
#include <string>
#include <vector>

class RealtimeGatewayService {
public:
    class Handler : public serverweb::ws::WebSocketHandler {
    public:
        explicit Handler(RealtimeGatewayService& owner);
        void OnOpen(serverweb::HttpSession& session) override;
        void OnMessage(serverweb::HttpSession& session,
                       std::string_view data, bool is_text) override;
        void OnClose(serverweb::HttpSession& session,
                     std::uint16_t code, std::string_view reason) override;

    private:
        RealtimeGatewayService& owner_;
    };

    RealtimeGatewayService();
    void Start();
    void Broadcast(const std::string& payload);
    void RegisterClient(std::shared_ptr<serverweb::HttpSession> session);
    void UnregisterClient(std::shared_ptr<serverweb::HttpSession> session);
    int Clients() const;

private:
    void RegisterRoutes();

    uint16_t port_ = 18085;
    demo::trace::TracePublisher publisher_;
    serverweb::WebServer server_;
    mutable std::mutex clients_mu_;
    std::vector<std::weak_ptr<serverweb::HttpSession>> clients_;
};
