#include <serverweb/HttpSession.h>
#include <serverweb/HttpResponse.h>
#include <serverweb/Router.h>
#include <servercore/ring/IoRing.h>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <cstring>
#include <poll.h>
#include <sys/sendfile.h>
#include <unistd.h>

namespace serverweb {

std::string HttpSession::GenerateRequestId() {
    // Per-worker monotonic counter. Each io_uring worker owns its own
    // thread, so thread_local gives us lock-free uniqueness without a
    // global atomic. Format is opaque to callers — a prefix + 13 hex
    // digits is compact enough to tail-grep logs and survives >10^15
    // requests on one thread before rolling.
    thread_local std::uint64_t counter = 0;
    ++counter;
    char buf[24];
    int n = std::snprintf(buf, sizeof(buf), "req-%013llx",
                          static_cast<unsigned long long>(counter));
    return std::string(buf, n > 0 ? static_cast<std::size_t>(n) : 0);
}

namespace {

constexpr std::uint32_t kFileReadChunkSize = 256 * 1024;

// Maps a parser failure cause to the HTTP status/body pair sent back to the
// client. The connection is always closed (KeepAlive=false) after a parse
// error — we have no reliable way to re-sync the stream.
struct ParseErrorResponse {
    HttpStatus status;
    std::string_view body;
};

ParseErrorResponse MapParseError(HttpParseStatus s) {
    switch (s) {
        case HttpParseStatus::kUrlTooLong:
            return {HttpStatus::kUriTooLong, "URI Too Long"};
        case HttpParseStatus::kHeadersTooLarge:
            return {HttpStatus::kRequestHeaderFieldsTooLarge,
                    "Request Header Fields Too Large"};
        case HttpParseStatus::kBodyTooLarge:
            return {HttpStatus::kPayloadTooLarge, "Payload Too Large"};
        case HttpParseStatus::kBadRequest:
        case HttpParseStatus::kOk:  // defensive — shouldn't reach here
            break;
    }
    return {HttpStatus::kBadRequest, "Bad Request"};
}

} // namespace

HttpSession::HttpSession(int fd, servercore::ring::IoRing& ring,
                         servercore::buffer::BufferPool& pool,
                         RequestDispatcher dispatcher,
                         std::uint32_t send_queue_max_pending,
                         HttpParserOptions parser_options,
                         std::chrono::milliseconds request_timeout)
    : Session(fd, ring, pool, send_queue_max_pending)
    , dispatcher_(std::move(dispatcher))
    , parser_(parser_options)
    , request_timeout_(request_timeout) {
    if (request_timeout_.count() > 0)
        SetTimeoutCheckInterval(request_timeout_ / 4);

    parser_.SetOnRequest([this](HttpRequest& req) -> bool {
        return HandleRequest(req);
    });
}

void HttpSession::SendResponse(servercore::buffer::SendBufferRef buf) {
    Send(std::move(buf));
}

bool HttpSession::SendFile(int fd, std::uint64_t size) {
    if (fd < 0 || file_send_.active) {
        if (fd >= 0) ::close(fd);
        return false;
    }

    file_send_.fd = fd;
    file_send_.offset = 0;
    file_send_.remaining = size;
    file_send_.read_buf.reset();
    file_send_.waiting_for_socket_drain = false;
    file_send_.poll_armed = false;
    file_send_.kernel_fast_path_enabled = true;
    file_send_.active = true;
    file_send_.read_ev.SetOwner(
        std::static_pointer_cast<HttpSession>(shared_from_this()));
    file_send_.poll_ev.SetOwner(
        std::static_pointer_cast<HttpSession>(shared_from_this()));

    if (size == 0) {
        FinishFileSend();
        return true;
    }

    if (HasPendingSocketWrites()) {
        file_send_.waiting_for_socket_drain = true;
        return true;
    }

    if (!StartFileSendNow()) {
        FinishFileSend();
        return false;
    }
    return true;
}

void HttpSession::OnRecv(std::span<const std::byte> data) {
    last_activity_ = std::chrono::steady_clock::now();

    auto* ptr = data.data();
    auto len = static_cast<std::uint32_t>(data.size());

    if (mode_ == Mode::Http)
        HandleHttpRecv(ptr, len);
    else
        HandleWsRecv(ptr, len);
}

void HttpSession::OnRead(servercore::ring::ReadEvent& /*ev*/,
                         std::int32_t result) {
    if (!file_send_.active) return;
    EndAppIo();

    if (result <= 0) {
        if (result < 0) {
            spdlog::error("HttpSession[fd={}]: file read error res={}", Fd(), result);
        }
        FinishFileSend();
        Disconnect();
        return;
    }

    auto read_size = static_cast<std::uint32_t>(result);
    file_send_.read_buf->Commit(read_size);
    file_send_.offset += read_size;
    file_send_.remaining -= read_size;
    Send(std::move(file_send_.read_buf));

    if (file_send_.remaining == 0) {
        FinishFileSend();
        MaybeDisconnectAfterFlush();
        return;
    }

    if (!StartNextFileRead()) {
        FinishFileSend();
        Disconnect();
    }
}

void HttpSession::OnDisconnected() {
    FinishFileSend();
}

void HttpSession::OnSocketDrained() {
    if (!file_send_.active || !file_send_.waiting_for_socket_drain) return;

    file_send_.waiting_for_socket_drain = false;
    if (!StartFileSendNow()) {
        FinishFileSend();
        Disconnect();
    }
}

void HttpSession::OnPoll(servercore::ring::PollEvent& /*ev*/,
                         std::int32_t result) {
    if (!file_send_.active || !file_send_.poll_armed) return;
    file_send_.poll_armed = false;
    EndAppIo();

    if (result < 0) {
        spdlog::error("HttpSession[fd={}]: file send poll error res={}", Fd(), result);
        FinishFileSend();
        Disconnect();
        return;
    }

    if (TrySendFileKernelFastPath()) {
        if (!file_send_.active) {
            MaybeDisconnectAfterFlush();
        }
        return;
    }

    if (!file_send_.active) return;
    if (!StartNextFileRead()) {
        FinishFileSend();
        Disconnect();
    }
}

bool HttpSession::HasPendingAppWork() const {
    return file_send_.active;
}

bool HttpSession::StartFileSendNow() {
    if (!file_send_.active || file_send_.remaining == 0) return true;

    if (TrySendFileKernelFastPath()) {
        if (!file_send_.active) {
            MaybeDisconnectAfterFlush();
        }
        return true;
    }

    return StartNextFileRead();
}

void HttpSession::HandleHttpRecv(const std::byte* data, std::uint32_t len) {
    if (StartOrFailRequestDeadline()) return;

    if (recv_buf_.IsEmpty()) {
        auto* chars = reinterpret_cast<const char*>(data);
        std::uint32_t consumed = parser_.Feed(chars, len);

        if (parser_.HasError()) {
            auto err = MapParseError(parser_.Status());
            auto buf = HttpResponse()
                .Status(err.status)
                .ContentType("text/plain")
                .Body(std::string(err.body))
                .KeepAlive(false)
                .Build(Pool());
            if (buf) Send(std::move(buf));
            Disconnect();
            return;
        }

        if (consumed < len) {
            if (!recv_buf_.Append(std::span<const std::byte>(data + consumed, len - consumed)).has_value()) {
                spdlog::error("HttpSession[fd={}]: recv buffer overflow", Fd());
                Disconnect();
                return;
            }
        }
    } else {
        if (!recv_buf_.Append(std::span<const std::byte>(data, len)).has_value()) {
            spdlog::error("HttpSession[fd={}]: recv buffer overflow", Fd());
            Disconnect();
            return;
        }

        auto region = recv_buf_.ReadRegion();
        auto* chars = reinterpret_cast<const char*>(region.data());
        auto region_len = static_cast<std::uint32_t>(region.size());

        std::uint32_t consumed = parser_.Feed(chars, region_len);

        if (parser_.HasError()) {
            auto err = MapParseError(parser_.Status());
            auto buf = HttpResponse()
                .Status(err.status)
                .ContentType("text/plain")
                .Body(std::string(err.body))
                .KeepAlive(false)
                .Build(Pool());
            if (buf) Send(std::move(buf));
            Disconnect();
            return;
        }

        recv_buf_.OnRead(consumed);
        if (recv_buf_.ShouldCompact())
            recv_buf_.Compact();
    }
}

bool HttpSession::OnTimeoutTick(std::chrono::steady_clock::time_point now) {
    if (mode_ != Mode::Http) return false;
    return FailRequestDeadlineIfExpired(now);
}

void HttpSession::HandleWsRecv(const std::byte* data, std::uint32_t len) {
    auto* chars = reinterpret_cast<const char*>(data);

    if (recv_buf_.IsEmpty()) {
        ws_parser_.Feed(chars, len);
    } else {
        if (!recv_buf_.Append(std::span<const std::byte>(data, len)).has_value()) {
            Disconnect();
            return;
        }
        auto region = recv_buf_.ReadRegion();
        auto consumed = ws_parser_.Feed(
            reinterpret_cast<const char*>(region.data()), region.size());
        recv_buf_.OnRead(static_cast<std::uint32_t>(consumed));
        if (recv_buf_.ShouldCompact()) recv_buf_.Compact();
    }

    if (ws_parser_.HasError()) Disconnect();
}

bool HttpSession::TrySendFileKernelFastPath() {
    if (!file_send_.active || file_send_.remaining == 0) return true;
    if (!file_send_.kernel_fast_path_enabled) return false;

    constexpr std::size_t kMaxKernelSendPerAttempt = 1 * 1024 * 1024;
    std::size_t budget = static_cast<std::size_t>(
        std::min<std::uint64_t>(file_send_.remaining, kMaxKernelSendPerAttempt));

    while (budget > 0 && file_send_.remaining > 0) {
        off_t offset = static_cast<off_t>(file_send_.offset);
        const auto chunk = static_cast<std::size_t>(
            std::min<std::uint64_t>(file_send_.remaining, budget));
        auto sent = ::sendfile(Fd(), file_send_.fd, &offset, chunk);
        if (sent > 0) {
            file_send_.offset += static_cast<std::uint64_t>(sent);
            file_send_.remaining -= static_cast<std::uint64_t>(sent);
            budget -= static_cast<std::size_t>(sent);
            continue;
        }

        if (sent == 0) {
            FinishFileSend();
            return true;
        }

        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return ArmFileSendPoll();
        }

        if (errno == EINVAL || errno == ENOSYS) {
            file_send_.kernel_fast_path_enabled = false;
            return false;
        }

        spdlog::error("HttpSession[fd={}]: sendfile failed errno={}", Fd(), errno);
        FinishFileSend();
        Disconnect();
        return true;
    }

    if (file_send_.remaining == 0) {
        FinishFileSend();
        return true;
    }

    return false;
}

bool HttpSession::ArmFileSendPoll() {
    if (!file_send_.active || file_send_.poll_armed) return false;
    if (!Ring().PrepPollAdd(file_send_.poll_ev, Fd(), POLLOUT)) {
        spdlog::error("HttpSession[fd={}]: PrepPollAdd failed for file send", Fd());
        return false;
    }
    file_send_.poll_armed = true;
    BeginAppIo();
    Ring().Submit();
    return true;
}

bool HttpSession::StartNextFileRead() {
    if (!file_send_.active || file_send_.remaining == 0) return false;

    const auto chunk_size = static_cast<std::uint32_t>(
        std::min<std::uint64_t>(file_send_.remaining, kFileReadChunkSize));
    auto result = Pool().Allocate(chunk_size);
    if (!result) {
        spdlog::error("HttpSession[fd={}]: file read buffer allocation failed", Fd());
        return false;
    }

    file_send_.read_buf = std::move(*result);
    auto writable = file_send_.read_buf->Writable();
    if (writable.size() < chunk_size) {
        return false;
    }

    if (!Ring().PrepRead(file_send_.read_ev, file_send_.fd, writable.data(),
                         chunk_size, file_send_.offset)) {
        spdlog::error("HttpSession[fd={}]: PrepRead failed for file send", Fd());
        file_send_.read_buf.reset();
        return false;
    }
    BeginAppIo();
    Ring().Submit();
    return true;
}

void HttpSession::FinishFileSend() {
    if (file_send_.fd >= 0) {
        ::close(file_send_.fd);
    }
    file_send_.fd = -1;
    file_send_.offset = 0;
    file_send_.remaining = 0;
    file_send_.read_buf.reset();
    file_send_.waiting_for_socket_drain = false;
    file_send_.poll_armed = false;
    file_send_.kernel_fast_path_enabled = true;
    file_send_.active = false;
}

bool HttpSession::HandleRequest(HttpRequest& request) {
    request_in_progress_ = false;
    request.request_id = GenerateRequestId();
    const auto started_at = std::chrono::steady_clock::now();

    HttpResponse response(*this, Pool());
    response.KeepAlive(request.keep_alive);
    RequestContext ctx{
        .session = *this,
        .request = request,
        .response = response,
        .pool = Pool(),
        .remote_addr = RemoteAddr(),
        .request_id = request.request_id,
    };
    dispatcher_(ctx);

    if (!response.IsSent()) response.Send();

    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - started_at);
    spdlog::info("HttpSession: request_id={} remote={} method={} path={} status={} bytes={} duration_ms={}",
                 request.request_id,
                 ctx.remote_addr.empty() ? "-" : std::string(ctx.remote_addr),
                 HttpMethodToString(request.method),
                 request.path,
                 static_cast<int>(response.StatusCode()),
                 response.LastBuiltBytes(),
                 elapsed.count());

    if (!request.keep_alive) {
        DisconnectAfterFlush();
        return false;
    }

    return true;
}

bool HttpSession::StartOrFailRequestDeadline() {
    if (request_timeout_.count() == 0 || mode_ != Mode::Http)
        return false;

    auto now = std::chrono::steady_clock::now();
    if (request_in_progress_)
        return FailRequestDeadlineIfExpired(now);

    request_in_progress_ = true;
    request_started_at_ = now;
    return false;
}

bool HttpSession::FailRequestDeadlineIfExpired(std::chrono::steady_clock::time_point now) {
    if (request_timeout_.count() == 0 || !request_in_progress_)
        return false;

    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        now - request_started_at_);
    if (elapsed < request_timeout_)
        return false;

    spdlog::warn("HttpSession[fd={}]: [DISC:REQUEST_TIMEOUT] elapsed={}ms timeout={}ms",
                 Fd(), elapsed.count(), request_timeout_.count());
    SendRequestTimeoutResponse();
    Disconnect();
    return true;
}

void HttpSession::SendRequestTimeoutResponse() {
    auto buf = HttpResponse()
        .Status(HttpStatus::kRequestTimeout)
        .ContentType("text/plain")
        .Body("Request Timeout")
        .KeepAlive(false)
        .Build(Pool());
    if (buf) Send(std::move(buf));
}

void HttpSession::UpgradeToWebSocket(std::shared_ptr<ws::WebSocketHandler> handler) {
    mode_ = Mode::WebSocket;
    ws_handler_ = std::move(handler);

    ws_parser_.SetOnFrame([this](ws::WsOpcode opcode,
                                  std::vector<std::uint8_t> payload) {
        switch (opcode) {
        case ws::WsOpcode::kText:
        case ws::WsOpcode::kBinary: {
            bool is_text = (opcode == ws::WsOpcode::kText);
            std::string_view sv(reinterpret_cast<const char*>(payload.data()),
                                 payload.size());
            ws_handler_->OnMessage(*this, sv, is_text);
            break;
        }
        case ws::WsOpcode::kPing: {
            auto buf = BuildWsFrame(ws::WsOpcode::kPong,
                std::span<const std::uint8_t>(payload));
            if (buf) Send(std::move(buf));
            break;
        }
        case ws::WsOpcode::kPong:
            break;  // ignore
        case ws::WsOpcode::kClose: {
            std::uint16_t code = 1000;
            std::string_view reason;
            if (payload.size() >= 2) {
                code = (static_cast<std::uint16_t>(payload[0]) << 8) | payload[1];
                if (payload.size() > 2)
                    reason = std::string_view(
                        reinterpret_cast<const char*>(payload.data() + 2),
                        payload.size() - 2);
            }
            ws_handler_->OnClose(*this, code, reason);
            auto buf = BuildWsFrame(ws::WsOpcode::kClose,
                std::span<const std::uint8_t>(payload));
            if (buf) Send(std::move(buf));
            Disconnect();
            break;
        }
        default:
            break;
        }
    });

    ws_handler_->OnOpen(*this);
}

servercore::buffer::SendBufferRef HttpSession::BuildWsFrame(
    ws::WsOpcode opcode, std::span<const std::uint8_t> payload) {
    std::size_t header_size = 2;
    if (payload.size() >= 126 && payload.size() <= 65535)
        header_size += 2;
    else if (payload.size() > 65535)
        header_size += 8;

    auto total = static_cast<std::uint32_t>(header_size + payload.size());
    auto result = Pool().Allocate(total);
    if (!result) return nullptr;
    auto buf = std::move(*result);

    auto writable = buf->Writable();
    auto* p = reinterpret_cast<std::uint8_t*>(writable.data());

    p[0] = 0x80 | static_cast<std::uint8_t>(opcode);

    if (payload.size() < 126) {
        p[1] = static_cast<std::uint8_t>(payload.size());
    } else if (payload.size() <= 65535) {
        p[1] = 126;
        p[2] = static_cast<std::uint8_t>((payload.size() >> 8) & 0xFF);
        p[3] = static_cast<std::uint8_t>(payload.size() & 0xFF);
    } else {
        p[1] = 127;
        for (int i = 0; i < 8; ++i)
            p[2 + i] = static_cast<std::uint8_t>(
                (payload.size() >> (56 - 8 * i)) & 0xFF);
    }

    if (!payload.empty())
        std::memcpy(p + header_size, payload.data(), payload.size());

    buf->Commit(total);
    return buf;
}

void HttpSession::SendText(std::string_view message) {
    auto payload = std::span<const std::uint8_t>(
        reinterpret_cast<const std::uint8_t*>(message.data()), message.size());
    auto buf = BuildWsFrame(ws::WsOpcode::kText, payload);
    if (buf) Send(std::move(buf));
}

void HttpSession::SendBinary(std::span<const std::uint8_t> data) {
    auto buf = BuildWsFrame(ws::WsOpcode::kBinary, data);
    if (buf) Send(std::move(buf));
}

void HttpSession::SendPing(std::span<const std::uint8_t> payload) {
    auto buf = BuildWsFrame(ws::WsOpcode::kPing, payload);
    if (buf) Send(std::move(buf));
}

void HttpSession::WsClose(std::uint16_t code, std::string_view reason) {
    std::vector<std::uint8_t> payload;
    payload.push_back(static_cast<std::uint8_t>((code >> 8) & 0xFF));
    payload.push_back(static_cast<std::uint8_t>(code & 0xFF));
    payload.insert(payload.end(), reason.begin(), reason.end());
    auto buf = BuildWsFrame(ws::WsOpcode::kClose,
                             std::span<const std::uint8_t>(payload));
    if (buf) Send(std::move(buf));
}

} // namespace serverweb
