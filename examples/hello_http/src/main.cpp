#include <libiouring_server/http/WebServer.h>

#include <chrono>
#include <cstdlib>
#include <string>

using serverweb::RequestContext;

namespace {

uint16_t ReadPort() {
    if (const char* raw = std::getenv("HELLO_HTTP_PORT")) {
        return static_cast<uint16_t>(std::stoi(raw));
    }
    return 8080;
}

}  // namespace

int main() {
    serverweb::WebServerConfig config;
    config.port = ReadPort();
    config.worker_count = 1;

    serverweb::WebServer server(config);
    serverweb::WebServer::InstallStopSignalHandlers();

    server.Get("/", [](RequestContext& ctx) {
        ctx.response.ContentType("text/plain")
            .Body("hello from libiouring_server").Send();
    });

    server.Get("/health", [](RequestContext& ctx) {
        ctx.response.ContentType("text/plain")
            .Body("ok").Send();
    });

    server.Start();
    serverweb::WebServer::WaitForStopSignal(std::chrono::seconds(1));
    server.Stop();
    return 0;
}
