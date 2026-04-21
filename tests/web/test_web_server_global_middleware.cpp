#include <serverweb/Middleware.h>
#include <serverweb/WebServer.h>

#include <gtest/gtest.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <string>
#include <thread>

using namespace std::chrono_literals;

namespace {

std::string ExchangeRequest(std::uint16_t port, std::string_view request) {
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return {};

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    ::inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    if (::connect(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        ::close(fd);
        return {};
    }

    std::string response;
    if (::send(fd, request.data(), request.size(), 0) < 0) {
        ::close(fd);
        return {};
    }

    char buf[2048];
    for (;;) {
        auto n = ::recv(fd, buf, sizeof(buf), 0);
        if (n <= 0) break;
        response.append(buf, static_cast<std::size_t>(n));
    }

    ::close(fd);
    return response;
}

class CountingMiddleware final : public serverweb::IMiddleware {
public:
    CountingMiddleware(std::atomic<int>& count, bool short_circuit)
        : count_(count), short_circuit_(short_circuit) {}

    void Process(serverweb::RequestContext& ctx, serverweb::NextFn next) override {
        count_.fetch_add(1, std::memory_order_relaxed);
        if (short_circuit_) {
            ctx.response.Status(serverweb::HttpStatus::kUnauthorized)
                .ContentType("text/plain")
                .Body("blocked by middleware")
                .Send();
            return;
        }
        next();
    }

private:
    std::atomic<int>& count_;
    bool short_circuit_;
};

} // namespace

TEST(WebServerGlobalMiddleware, UnmatchedPathStillPassesThroughMiddleware) {
    constexpr std::uint16_t kPort = 19882;

    serverweb::WebServerConfig config;
    config.port = kPort;
    config.worker_count = 1;
    config.ring.io_timeout = 1ms;

    std::atomic<int> count{0};
    serverweb::WebServer server(config);
    server.Use(std::make_shared<CountingMiddleware>(count, false));
    server.Start();
    std::this_thread::sleep_for(200ms);

    const auto response = ExchangeRequest(
        kPort,
        "GET /missing HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");

    server.Stop();

    EXPECT_EQ(count.load(std::memory_order_relaxed), 1);
    EXPECT_NE(response.find("404 Not Found"), std::string::npos);
}

TEST(WebServerGlobalMiddleware, ShortCircuitCanHandleUnmatchedPath) {
    constexpr std::uint16_t kPort = 19883;

    serverweb::WebServerConfig config;
    config.port = kPort;
    config.worker_count = 1;
    config.ring.io_timeout = 1ms;

    std::atomic<int> count{0};
    serverweb::WebServer server(config);
    server.Use(std::make_shared<CountingMiddleware>(count, true));
    server.Start();
    std::this_thread::sleep_for(200ms);

    const auto response = ExchangeRequest(
        kPort,
        "GET /missing HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");

    server.Stop();

    EXPECT_EQ(count.load(std::memory_order_relaxed), 1);
    EXPECT_NE(response.find("401 Unauthorized"), std::string::npos);
    EXPECT_NE(response.find("blocked by middleware"), std::string::npos);
}
