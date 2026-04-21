#include <serverweb/StaticFiles.h>
#include <serverweb/WebServer.h>

#include <gtest/gtest.h>

#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <thread>

namespace fs = std::filesystem;
using serverweb::middleware::StaticFiles;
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
    response.reserve(2048);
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

std::string ResponseBody(const std::string& response) {
    auto pos = response.find("\r\n\r\n");
    if (pos == std::string::npos) return {};
    return response.substr(pos + 4);
}

} // namespace

TEST(StaticFilesContainment, ExactRootMatches) {
    EXPECT_TRUE(StaticFiles::IsContainedWithin("/var/www/spa", "/var/www/spa"));
}

TEST(StaticFilesContainment, DirectChildContained) {
    EXPECT_TRUE(StaticFiles::IsContainedWithin(
        "/var/www/spa/index.html", "/var/www/spa"));
}

TEST(StaticFilesContainment, DeepChildContained) {
    EXPECT_TRUE(StaticFiles::IsContainedWithin(
        "/var/www/spa/assets/css/main.css", "/var/www/spa"));
}

// Regression: the prior implementation compared `resolved` against `root`
// with a raw string prefix match, so "/var/www/spa_private/x" was accepted
// because "/var/www/spa" is a prefix of "/var/www/spa_private".
TEST(StaticFilesContainment, SiblingPrefixRejected) {
    EXPECT_FALSE(StaticFiles::IsContainedWithin(
        "/var/www/spa_private/secret.conf", "/var/www/spa"));
}

TEST(StaticFilesContainment, TrailingDigitSiblingRejected) {
    EXPECT_FALSE(StaticFiles::IsContainedWithin(
        "/var/www/spa2/secret", "/var/www/spa"));
}

TEST(StaticFilesContainment, UnrelatedPathRejected) {
    EXPECT_FALSE(StaticFiles::IsContainedWithin(
        "/etc/passwd", "/var/www/spa"));
}

TEST(StaticFilesContainment, AncestorOfRootRejected) {
    // /var/www is shorter than root — not contained.
    EXPECT_FALSE(StaticFiles::IsContainedWithin(
        "/var/www", "/var/www/spa"));
}

TEST(StaticFilesContainment, FilesystemRootContainsAny) {
    EXPECT_TRUE(StaticFiles::IsContainedWithin("/anywhere", "/"));
    EXPECT_TRUE(StaticFiles::IsContainedWithin("/", "/"));
}

// The primary attack: a symlink inside the root pointing at a prefix-sharing
// sibling outside the root. canonical() follows the symlink to the real
// target (.../site_private/secret.txt), which a naive prefix-match would
// accept because ".../site" is a prefix of ".../site_private". The
// containment check must reject it.
TEST(StaticFilesContainment, SymlinkEscapeToPrefixSiblingRejected) {
    auto tmp = fs::temp_directory_path() /
               ("libio_static_containment_" + std::to_string(::getpid()));
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp / "site", ec);
    ASSERT_FALSE(ec) << ec.message();
    fs::create_directories(tmp / "site_private", ec);
    ASSERT_FALSE(ec) << ec.message();

    std::ofstream(tmp / "site" / "inside.txt") << "ok\n";
    std::ofstream(tmp / "site_private" / "secret.txt") << "secret\n";

    fs::create_symlink("../site_private", tmp / "site" / "escape", ec);
    ASSERT_FALSE(ec) << ec.message();

    auto site_root = fs::canonical(tmp / "site", ec);
    ASSERT_FALSE(ec) << ec.message();
    auto escaped = fs::canonical(tmp / "site" / "escape" / "secret.txt", ec);
    ASSERT_FALSE(ec) << ec.message();
    auto inside = fs::canonical(tmp / "site" / "inside.txt", ec);
    ASSERT_FALSE(ec) << ec.message();

    EXPECT_FALSE(StaticFiles::IsContainedWithin(escaped, site_root));
    EXPECT_TRUE(StaticFiles::IsContainedWithin(inside, site_root));

    fs::remove_all(tmp, ec);
}

TEST(StaticFilesIntegration, CachedSmallFileRefreshesAfterModification) {
    constexpr std::uint16_t kPort = 19878;

    auto tmp = fs::temp_directory_path() /
               ("libio_static_cache_refresh_" + std::to_string(::getpid()));
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);
    ASSERT_FALSE(ec) << ec.message();

    {
        std::ofstream(tmp / "asset.txt") << "alpha";
    }

    serverweb::WebServerConfig config;
    config.port = kPort;
    config.worker_count = 1;
    config.ring.io_timeout = 1ms;
    config.ring.submit_batch_size = 4;

    serverweb::WebServer server(config);
    server.Use(std::make_shared<StaticFiles>(
        serverweb::middleware::StaticFilesOptions{
            .root = tmp,
            .prefix = "/static",
        }));
    server.Get("/static/*path", [](serverweb::RequestContext&) {});
    server.Start();
    std::this_thread::sleep_for(200ms);

    const std::string request =
        "GET /static/asset.txt HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n\r\n";
    auto first = ExchangeRequest(kPort, request);
    ASSERT_NE(first.find("200 OK"), std::string::npos);
    EXPECT_EQ(ResponseBody(first), "alpha");

    {
        std::ofstream(tmp / "asset.txt", std::ios::trunc) << "beta-beta";
    }

    auto second = ExchangeRequest(kPort, request);
    server.Stop();
    fs::remove_all(tmp, ec);

    ASSERT_NE(second.find("200 OK"), std::string::npos);
    EXPECT_EQ(ResponseBody(second), "beta-beta");
}

TEST(StaticFilesIntegration, ServesWithoutRouteRegistration) {
    constexpr std::uint16_t kPort = 19884;

    auto tmp = fs::temp_directory_path() /
               ("libio_static_no_route_" + std::to_string(::getpid()));
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);
    ASSERT_FALSE(ec) << ec.message();

    {
        std::ofstream(tmp / "asset.txt") << "served-without-route";
    }

    serverweb::WebServerConfig config;
    config.port = kPort;
    config.worker_count = 1;
    config.ring.io_timeout = 1ms;

    serverweb::WebServer server(config);
    server.Use(std::make_shared<StaticFiles>(
        serverweb::middleware::StaticFilesOptions{
            .root = tmp,
            .prefix = "/static",
        }));
    server.Start();
    std::this_thread::sleep_for(200ms);

    const auto response = ExchangeRequest(
        kPort,
        "GET /static/asset.txt HTTP/1.1\r\nHost: localhost\r\nConnection: close\r\n\r\n");

    server.Stop();
    fs::remove_all(tmp, ec);

    ASSERT_NE(response.find("200 OK"), std::string::npos);
    EXPECT_EQ(ResponseBody(response), "served-without-route");
}

TEST(StaticFilesIntegration, HeadReturnsLengthWithoutBody) {
    constexpr std::uint16_t kPort = 19879;

    auto tmp = fs::temp_directory_path() /
               ("libio_static_head_" + std::to_string(::getpid()));
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);
    ASSERT_FALSE(ec) << ec.message();

    {
        std::ofstream(tmp / "head.txt") << "12345678";
    }

    serverweb::WebServerConfig config;
    config.port = kPort;
    config.worker_count = 1;
    config.ring.io_timeout = 1ms;
    config.ring.submit_batch_size = 4;

    serverweb::WebServer server(config);
    server.Use(std::make_shared<StaticFiles>(
        serverweb::middleware::StaticFilesOptions{
            .root = tmp,
            .prefix = "/static",
        }));
    server.Get("/static/*path", [](serverweb::RequestContext&) {});
    server.Start();
    std::this_thread::sleep_for(200ms);

    const std::string request =
        "HEAD /static/head.txt HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n\r\n";
    auto response = ExchangeRequest(kPort, request);
    server.Stop();
    fs::remove_all(tmp, ec);

    ASSERT_NE(response.find("200 OK"), std::string::npos);
    EXPECT_NE(response.find("Content-Length: 8"), std::string::npos);
    EXPECT_EQ(ResponseBody(response), "");
}

TEST(StaticFilesIntegration, MetadataOnlyCacheRefreshesAfterModification) {
    constexpr std::uint16_t kPort = 19880;

    auto tmp = fs::temp_directory_path() /
               ("libio_static_metadata_refresh_" + std::to_string(::getpid()));
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);
    ASSERT_FALSE(ec) << ec.message();

    {
        std::ofstream(tmp / "large.txt") << "first-version";
    }

    serverweb::WebServerConfig config;
    config.port = kPort;
    config.worker_count = 1;
    config.ring.io_timeout = 1ms;

    serverweb::WebServer server(config);
    server.Use(std::make_shared<StaticFiles>(
        serverweb::middleware::StaticFilesOptions{
            .root = tmp,
            .prefix = "/static",
            .cache_max_file_size = 1,
        }));
    server.Get("/static/*path", [](serverweb::RequestContext&) {});
    server.Start();
    std::this_thread::sleep_for(200ms);

    const std::string request =
        "GET /static/large.txt HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n\r\n";
    auto first = ExchangeRequest(kPort, request);
    ASSERT_NE(first.find("200 OK"), std::string::npos);
    EXPECT_EQ(ResponseBody(first), "first-version");

    std::this_thread::sleep_for(1s);
    {
        std::ofstream(tmp / "large.txt", std::ios::trunc) << "second-version";
    }

    auto second = ExchangeRequest(kPort, request);
    server.Stop();
    fs::remove_all(tmp, ec);

    ASSERT_NE(second.find("200 OK"), std::string::npos);
    EXPECT_EQ(ResponseBody(second), "second-version");
}

TEST(StaticFilesIntegration, LargeFileStreamsWithAdvertisedContentLength) {
    constexpr std::uint16_t kPort = 19881;
    constexpr std::size_t kSize = 300 * 1024;

    auto tmp = fs::temp_directory_path() /
               ("libio_static_large_stream_" + std::to_string(::getpid()));
    std::error_code ec;
    fs::remove_all(tmp, ec);
    fs::create_directories(tmp, ec);
    ASSERT_FALSE(ec) << ec.message();

    const std::string expected(kSize, 'z');
    {
        std::ofstream(tmp / "large.bin", std::ios::binary) << expected;
    }

    serverweb::WebServerConfig config;
    config.port = kPort;
    config.worker_count = 1;
    config.ring.io_timeout = 1ms;
    config.ring.submit_batch_size = 4;

    serverweb::WebServer server(config);
    server.Use(std::make_shared<StaticFiles>(
        serverweb::middleware::StaticFilesOptions{
            .root = tmp,
            .prefix = "/static",
            .cache_max_file_size = 1024,
        }));
    server.Get("/static/*path", [](serverweb::RequestContext&) {});
    server.Start();
    std::this_thread::sleep_for(200ms);

    const std::string request =
        "GET /static/large.bin HTTP/1.1\r\n"
        "Host: localhost\r\n"
        "Connection: close\r\n\r\n";
    auto response = ExchangeRequest(kPort, request);
    server.Stop();
    fs::remove_all(tmp, ec);

    ASSERT_NE(response.find("200 OK"), std::string::npos);
    EXPECT_NE(response.find("Content-Length: 307200"), std::string::npos);
    EXPECT_EQ(ResponseBody(response), expected);
}
