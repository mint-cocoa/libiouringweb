#include <libiouring_server/http/StaticFiles.h>
#include <libiouring_server/http/WebServer.h>

#include <filesystem>
#include <chrono>
#include <cstdlib>
#include <memory>
#include <string>

using serverweb::RequestContext;

namespace {

uint16_t ReadPort() {
    if (const char* raw = std::getenv("STATIC_FILES_PORT")) {
        return static_cast<uint16_t>(std::stoi(raw));
    }
    return 8082;
}

std::filesystem::path DefaultRoot() {
    return std::filesystem::path(__FILE__).parent_path().parent_path() / "public";
}

std::filesystem::path ReadRoot() {
    if (const char* raw = std::getenv("STATIC_FILES_ROOT")) {
        return std::filesystem::path(raw);
    }
    return DefaultRoot();
}

}  // namespace

int main() {
    serverweb::WebServerConfig config;
    config.port = ReadPort();
    config.worker_count = 1;

    const auto root = ReadRoot();

    serverweb::WebServer server(config);
    serverweb::WebServer::InstallStopSignalHandlers();

    serverweb::middleware::StaticFilesOptions opts;
    opts.root = root;
    opts.prefix = "/";
    opts.index_files = {"index.html"};
    server.Use(std::make_shared<serverweb::middleware::StaticFiles>(opts));

    server.Get("/health", [root](RequestContext& ctx) {
        ctx.response.Json(
            std::string("{\"ok\":true,\"root\":\"") +
            root.string() + "\"}").Send();
    });

    server.Start();
    serverweb::WebServer::WaitForStopSignal(std::chrono::seconds(1));
    server.Stop();
    return 0;
}
