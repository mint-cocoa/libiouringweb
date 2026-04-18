#include <serverweb/UpstreamSession.h>

#include <servercore/ring/IoRing.h>

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <netinet/in.h>
#include <string>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {

// Minimal blocking TCP server that:
//   1. accepts one connection
//   2. reads the HTTP upgrade request (until \r\n\r\n)
//   3. sends a 101 response
//   4. sends `post_handshake_bytes` after the 101
//   5. closes
struct MockUpgradeServer {
    std::uint16_t port = 0;
    std::string post_handshake_bytes;
    std::thread th;
    int listen_fd = -1;

    void Start() {
        listen_fd = ::socket(AF_INET, SOCK_STREAM, 0);
        int opt = 1;
        ::setsockopt(listen_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = 0;
        ::bind(listen_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));

        socklen_t len = sizeof(addr);
        ::getsockname(listen_fd, reinterpret_cast<sockaddr*>(&addr), &len);
        port = ntohs(addr.sin_port);
        ::listen(listen_fd, 1);

        th = std::thread([this]() {
            int conn = ::accept(listen_fd, nullptr, nullptr);
            if (conn < 0) return;

            // Read until \r\n\r\n (the upgrade request)
            std::string req;
            char buf[1024];
            while (req.find("\r\n\r\n") == std::string::npos) {
                auto n = ::read(conn, buf, sizeof(buf));
                if (n <= 0) break;
                req.append(buf, n);
            }

            std::string resp =
                "HTTP/1.1 101 Switching Protocols\r\n"
                "Upgrade: websocket\r\n"
                "Connection: Upgrade\r\n\r\n";
            ::write(conn, resp.data(), resp.size());

            if (!post_handshake_bytes.empty()) {
                ::write(conn, post_handshake_bytes.data(), post_handshake_bytes.size());
            }

            ::shutdown(conn, SHUT_WR);
            ::close(conn);
        });
    }

    ~MockUpgradeServer() {
        if (th.joinable()) th.join();
        if (listen_fd >= 0) ::close(listen_fd);
    }
};

} // namespace

TEST(UpstreamSessionStreaming, ReceivesPostHandshakeBytes) {
    MockUpgradeServer server;
    server.post_handshake_bytes = "WS-PAYLOAD-CONTENT";
    server.Start();

    servercore::ring::IoRingConfig cfg;
    cfg.queue_depth = 64;
    cfg.buf_ring.buf_count = 32;
    cfg.buf_ring.buf_size = 4096;
    auto ring_r = servercore::ring::IoRing::Create(cfg);
    ASSERT_TRUE(ring_r);
    auto ring = std::move(*ring_r);
    servercore::ring::IoRing::SetCurrent(ring.get());
    servercore::buffer::BufferPool pool;

    auto sess = std::make_shared<serverweb::UpstreamSession>(*ring, pool);
    sess->Init();

    std::atomic<bool> got_response{false};
    std::string received_bytes;
    std::atomic<bool> closed{false};

    sess->SetOnStreamBytes([&received_bytes](std::string_view bytes) {
        received_bytes.append(bytes);
    });
    sess->SetOnStreamClose([&closed]() { closed = true; });

    std::string upgrade_req =
        "GET / HTTP/1.1\r\n"
        "Host: 127.0.0.1\r\n"
        "Upgrade: websocket\r\n"
        "Connection: Upgrade\r\n"
        "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
        "Sec-WebSocket-Version: 13\r\n\r\n";

    sess->Connect("127.0.0.1", server.port, upgrade_req,
        [&got_response](int status_code,
                        std::vector<std::pair<std::string, std::string>> /*hdrs*/,
                        std::vector<std::byte> /*body*/) {
            if (status_code == 101) got_response = true;
        },
        [](std::string err) {
            FAIL() << "unexpected error: " << err;
        });

    // Drive the ring for ~2s or until close.
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (std::chrono::steady_clock::now() < deadline && !closed) {
        ring->Dispatch(std::chrono::milliseconds(10));
        ring->ProcessPostedTasks();
    }

    EXPECT_TRUE(got_response);
    EXPECT_TRUE(closed);
    EXPECT_EQ(received_bytes, "WS-PAYLOAD-CONTENT");
}
