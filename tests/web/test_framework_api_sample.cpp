#include <serverweb/WebServer.h>

#include <gtest/gtest.h>

#include <chrono>
#include <string>

using namespace serverweb;

namespace {

struct UserJson {
    std::string ToJson() const {
        return R"({"id":42,"name":"Ada"})";
    }
};

UserJson LookupUser(int) {
    return {};
}

} // namespace

TEST(FrameworkApiSample, TargetPhase2SampleCompiles) {
    WebServerConfig config;
    config.port = 0;
    config.worker_count = 1;
    config.parser.max_body_bytes = 1024 * 1024;
    config.timeouts.request = std::chrono::milliseconds{5000};
    config.ring.io_timeout = std::chrono::milliseconds{1};
    WebServer server(config);

    server.Get("/users/:id", [&](RequestContext& ctx) {
        auto id = ctx.request.Param<int>("id", 0);
        auto token = ctx.request.Cookie("session");
        if (!token) {
            ctx.response.Redirect("/login");
            return;
        }
        ctx.response.Json(LookupUser(id).ToJson());
    });

    SUCCEED();
}
