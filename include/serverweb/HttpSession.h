#pragma once

#include <serverweb/HttpParser.h>
#include <serverweb/WsFrameParser.h>
#include <serverweb/WsFrame.h>
#include <serverweb/WebSocketHandler.h>

#include <servercore/buffer/RecvBuffer.h>
#include <servercore/buffer/SendBuffer.h>
#include <servercore/io/Session.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace serverweb {

class Router;
struct RequestContext;
using RequestDispatcher = std::function<void(RequestContext&)>;

class HttpSession : public servercore::io::Session {
public:
    HttpSession(int fd, servercore::ring::IoRing& ring,
                servercore::buffer::BufferPool& pool,
                RequestDispatcher dispatcher,
                std::uint32_t send_queue_max_pending = 4096,
                HttpParserOptions parser_options = {},
                std::chrono::milliseconds request_timeout = {});

    void SendResponse(servercore::buffer::SendBufferRef buf);
    bool SendFile(int fd, std::uint64_t size);

    // Per-request opaque identifier for log correlation. The format is
    // not part of the public contract — handlers should treat it as a
    // string token. Uniqueness is guaranteed within a process run.
    static std::string GenerateRequestId();

    // WebSocket API (valid after upgrade)
    void UpgradeToWebSocket(std::shared_ptr<ws::WebSocketHandler> handler);
    void SendText(std::string_view message);
    void SendBinary(std::span<const std::uint8_t> data);
    void SendPing(std::span<const std::uint8_t> payload = {});
    void WsClose(std::uint16_t code = 1000, std::string_view reason = "");
    bool IsWebSocket() const { return mode_ == Mode::WebSocket; }

protected:
    void OnRecv(std::span<const std::byte> data) final;
    void OnRead(servercore::ring::ReadEvent& ev, std::int32_t result) final;
    void OnPoll(servercore::ring::PollEvent& ev, std::int32_t result) final;
    void OnDisconnected() final;
    void OnSocketDrained() final;
    bool HasPendingAppWork() const final;
    bool OnTimeoutTick(std::chrono::steady_clock::time_point now) final;

private:
    enum class Mode { Http, WebSocket };

    void HandleHttpRecv(const std::byte* data, std::uint32_t len);
    void HandleWsRecv(const std::byte* data, std::uint32_t len);
    bool StartFileSendNow();
    bool TrySendFileKernelFastPath();
    bool ArmFileSendPoll();
    bool StartNextFileRead();
    void FinishFileSend();
    bool HandleRequest(HttpRequest& request);
    bool StartOrFailRequestDeadline();
    bool FailRequestDeadlineIfExpired(std::chrono::steady_clock::time_point now);
    void SendRequestTimeoutResponse();
    servercore::buffer::SendBufferRef BuildWsFrame(
        ws::WsOpcode opcode, std::span<const std::uint8_t> payload);

    RequestDispatcher dispatcher_;
    HttpParser parser_;
    servercore::buffer::RecvBuffer recv_buf_;
    std::chrono::steady_clock::time_point last_activity_;
    std::chrono::milliseconds request_timeout_{0};
    std::chrono::steady_clock::time_point request_started_at_{};
    bool request_in_progress_ = false;

    struct FileSendState {
        int fd = -1;
        std::uint64_t offset = 0;
        std::uint64_t remaining = 0;
        servercore::buffer::SendBufferRef read_buf;
        servercore::ring::ReadEvent read_ev;
        servercore::ring::PollEvent poll_ev;
        bool waiting_for_socket_drain = false;
        bool poll_armed = false;
        bool kernel_fast_path_enabled = true;
        bool active = false;
    } file_send_;

    // WebSocket state
    Mode mode_ = Mode::Http;
    // Server-side parser: RFC 6455 §5.3 requires every client→server
    // frame to be masked. Unmasked frames are rejected and the session
    // is torn down.
    ws::WsFrameParser ws_parser_{ws::WsFrameParserOptions{.require_client_mask = true}};
    std::shared_ptr<ws::WebSocketHandler> ws_handler_;
};

} // namespace serverweb
