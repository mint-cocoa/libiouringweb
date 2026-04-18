#include <libiouring_server/http/WebServer.h>
#include <libiouring_server/ws/WebSocketHandler.h>

#include <chrono>
#include <cstdlib>
#include <memory>
#include <string_view>

namespace {

uint16_t ReadPort() {
    if (const char* raw = std::getenv("WEBSOCKET_ECHO_PORT")) {
        return static_cast<uint16_t>(std::stoi(raw));
    }
    return 8084;
}

class EchoHandler final : public serverweb::ws::WebSocketHandler {
public:
    void OnOpen(serverweb::HttpSession& session) override {
        session.SendText("connected");
    }

    void OnMessage(serverweb::HttpSession& session,
                   std::string_view data,
                   bool is_text) override {
        if (is_text) {
            session.SendText(data);
            return;
        }
        session.SendBinary(std::span<const std::uint8_t>(
            reinterpret_cast<const std::uint8_t*>(data.data()), data.size()));
    }
};

}  // namespace

int main() {
    serverweb::WebServerConfig config;
    config.port = ReadPort();
    config.worker_count = 1;

    serverweb::WebServer server(config);
    serverweb::WebServer::InstallStopSignalHandlers();

    server.Get("/health", [](serverweb::RequestContext& ctx) {
        ctx.response.ContentType("text/plain").Body("ok").Send();
    });

    server.WebSocket("/ws", std::make_shared<EchoHandler>());

    server.Start();
    serverweb::WebServer::WaitForStopSignal(std::chrono::seconds(1));
    server.Stop();
    return 0;
}
