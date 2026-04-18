#include <libiouring_server/http/SseFrame.h>
#include <libiouring_server/http/WebServer.h>

#include <chrono>
#include <cstdlib>
#include <string>

using serverweb::RequestContext;

namespace {

uint16_t ReadPort() {
    if (const char* raw = std::getenv("SSE_PORT")) {
        return static_cast<uint16_t>(std::stoi(raw));
    }
    return 8083;
}

}  // namespace

int main() {
    serverweb::WebServerConfig config;
    config.port = ReadPort();
    config.worker_count = 1;

    serverweb::WebServer server(config);
    serverweb::WebServer::InstallStopSignalHandlers();

    server.Get("/events", [](RequestContext& ctx) {
        ctx.response.StartStream("text/event-stream");
        ctx.response.WriteChunk(serverweb::SseFrame("message", "{\"step\":1,\"text\":\"hello\"}"));
        ctx.response.WriteChunk(serverweb::SseFrame("message", "{\"step\":2,\"text\":\"from libiouring_server\"}"));
        ctx.response.WriteChunk(serverweb::SseFrame("done", "{\"ok\":true}"));
        ctx.response.EndStream();
    });

    server.Get("/health", [](RequestContext& ctx) {
        ctx.response.ContentType("text/plain").Body("ok").Send();
    });

    server.Start();
    serverweb::WebServer::WaitForStopSignal(std::chrono::seconds(1));
    server.Stop();
    return 0;
}
