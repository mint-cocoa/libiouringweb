#include <serverweb/HttpResponse.h>
#include <serverweb/HttpSession.h>

#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>
#include <string_view>

namespace serverweb {

// RFC 7231 Date header: "Sun, 06 Nov 1994 08:49:37 GMT"
static void AppendDateHeader(std::string& out) {
    out += "Date: ";
    std::time_t now = std::time(nullptr);
    char buf[32];
    std::strftime(buf, sizeof(buf), "%a, %d %b %Y %H:%M:%S GMT", std::gmtime(&now));
    out += buf;
    out += "\r\n";
}

// RFC 7230 §3.2 — header field names are case-insensitive.
static bool HeaderNameEquals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        char ca = a[i];
        char cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = static_cast<char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = static_cast<char>(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

static bool StatusMustNotHaveBody(HttpStatus status) {
    return status == HttpStatus::kNoContent ||
           status == HttpStatus::kNotModified;
}

HttpResponse::HttpResponse(HttpSession& session, servercore::buffer::BufferPool& pool)
    : session_(&session)
    , pool_(&pool) {}

bool HttpResponse::HasHeader(std::string_view name) const {
    if (HeaderNameEquals(name, "Content-Type") && !content_type_.empty()) {
        return true;
    }
    for (const auto& h : headers_) {
        if (HeaderNameEquals(h.name, name)) return true;
    }
    return false;
}

HttpResponse& HttpResponse::RemoveHeader(std::string_view name) {
    if (HeaderNameEquals(name, "Content-Type")) {
        content_type_.clear();
    }
    for (auto it = headers_.begin(); it != headers_.end();) {
        if (HeaderNameEquals(it->name, name)) {
            it = headers_.erase(it);
        } else {
            ++it;
        }
    }
    return *this;
}

HttpResponse& HttpResponse::Redirect(std::string url, HttpStatus status) {
    status_ = status;
    body_.clear();
    RemoveHeader("Location");
    Header("Location", std::move(url));
    return *this;
}

servercore::buffer::SendBufferRef HttpResponse::Build(servercore::buffer::BufferPool& pool) const {
    std::string headers;
    headers.reserve(256);
    const bool status_no_body = StatusMustNotHaveBody(status_);
    const bool no_body = status_no_body || suppress_body_;

    // Status line
    headers += "HTTP/1.1 ";
    headers += std::to_string(static_cast<int>(status_));
    headers += ' ';
    headers += HttpStatusToString(status_);
    headers += "\r\n";

    // Scan custom headers once so an explicit caller-set value suppresses
    // the corresponding auto-generated line. Without this, a caller that
    // legitimately needs to override a framing header (HEAD response with
    // the file's advertised Content-Length, a Server banner, Connection
    // close from a middleware, etc.) produces a duplicate line on the
    // wire. RFC 7230 §3.2: header names are case-insensitive.
    bool caller_has_server = false;
    bool caller_has_date = false;
    bool caller_has_content_type = false;
    bool caller_has_content_length = false;
    bool caller_has_connection = false;
    for (const auto& h : headers_) {
        if      (HeaderNameEquals(h.name, "Server"))         caller_has_server         = true;
        else if (HeaderNameEquals(h.name, "Date"))           caller_has_date           = true;
        else if (HeaderNameEquals(h.name, "Content-Type"))   caller_has_content_type   = true;
        else if (HeaderNameEquals(h.name, "Content-Length")) caller_has_content_length = true;
        else if (HeaderNameEquals(h.name, "Connection"))     caller_has_connection     = true;
    }

    if (!caller_has_server) {
        headers += "Server: serverweb\r\n";
    }
    if (!caller_has_date) {
        AppendDateHeader(headers);
    }
    if (!caller_has_content_type && !content_type_.empty()) {
        headers += "Content-Type: ";
        headers += content_type_;
        headers += "\r\n";
    }
    if (!caller_has_content_length && !status_no_body) {
        headers += "Content-Length: ";
        headers += std::to_string(body_.size());
        headers += "\r\n";
    }
    if (!caller_has_connection) {
        headers += "Connection: ";
        headers += keep_alive_ ? "keep-alive" : "close";
        headers += "\r\n";
    }

    // Custom headers (including any explicit override of the above).
    for (auto& h : headers_) {
        if (status_no_body && HeaderNameEquals(h.name, "Content-Length")) {
            continue;
        }
        headers += h.name;
        headers += ": ";
        headers += h.value;
        headers += "\r\n";
    }

    // End of headers
    headers += "\r\n";

    const auto total_size = headers.size() + (no_body ? 0 : body_.size());

    // Allocate SendBuffer and copy
    auto result = pool.Allocate(static_cast<std::uint32_t>(total_size));
    if (!result) return nullptr;
    auto buf = std::move(*result);
    last_built_bytes_ = total_size;

    auto writable = buf->Writable();
    auto* out = writable.data();
    std::memcpy(out, headers.data(), headers.size());
    if (!no_body) {
        std::memcpy(out + headers.size(), body_.data(), body_.size());
    }
    buf->Commit(static_cast<std::uint32_t>(total_size));

    return buf;
}

void HttpResponse::Send() {
    if (sent_) return;
    if (streaming_) {
        // Caller forgot EndStream() — auto-flush the terminator chunk so the
        // chunked transfer encoding is well-formed (otherwise a keep-alive
        // connection's next response would get glued onto an unfinished
        // chunked stream).
        EndStream();
        return;
    }
    sent_ = true;

    if (!session_ || !pool_) return;

    auto buf = Build(*pool_);
    if (buf) session_->SendResponse(buf);
}

servercore::buffer::SendBufferRef HttpResponse::NoContent(
    servercore::buffer::BufferPool& pool, bool keep_alive) {
    return HttpResponse()
        .Status(HttpStatus::kNoContent)
        .KeepAlive(keep_alive)
        .Build(pool);
}

std::string HttpResponse::BuildStreamHeaders(std::string_view content_type) {
    std::string out;
    out.reserve(160);
    out += "HTTP/1.1 200 OK\r\n";
    out += "Server: serverweb\r\n";
    AppendDateHeader(out);
    out += "Content-Type: ";
    out.append(content_type);
    out += "\r\n";
    out += "Cache-Control: no-cache\r\n";
    out += "Transfer-Encoding: chunked\r\n";
    out += "Connection: keep-alive\r\n";
    out += "\r\n";
    return out;
}

std::string HttpResponse::BuildChunkFrame(std::string_view chunk) {
    std::string out;
    out.reserve(chunk.size() + 12);
    char hex[16];
    int n = std::snprintf(hex, sizeof(hex), "%zx", chunk.size());
    out.append(hex, static_cast<std::size_t>(n));
    out += "\r\n";
    out.append(chunk);
    out += "\r\n";
    return out;
}

std::string HttpResponse::BuildEndChunk() {
    return std::string("0\r\n\r\n");
}

namespace {

// Allocates a SendBuffer holding `bytes` and pushes it via the session.
bool SendRaw(HttpSession* session, servercore::buffer::BufferPool* pool,
             std::string_view bytes) {
    if (!session || !pool) return false;
    auto result = pool->Allocate(static_cast<std::uint32_t>(bytes.size()));
    if (!result) return false;
    auto buf = std::move(*result);
    auto writable = buf->Writable();
    std::memcpy(writable.data(), bytes.data(), bytes.size());
    buf->Commit(static_cast<std::uint32_t>(bytes.size()));
    session->SendResponse(std::move(buf));
    return true;
}

} // namespace

HttpResponse& HttpResponse::StartStream(std::string_view content_type) {
    if (sent_ || streaming_) return *this;
    streaming_ = true;
    auto headers = BuildStreamHeaders(content_type);
    SendRaw(session_, pool_, headers);
    return *this;
}

HttpResponse& HttpResponse::WriteChunk(std::string_view chunk) {
    if (!streaming_ || sent_) return *this;
    if (chunk.empty()) return *this;
    auto frame = BuildChunkFrame(chunk);
    SendRaw(session_, pool_, frame);
    return *this;
}

void HttpResponse::EndStream() {
    if (!streaming_ || sent_) return;
    SendRaw(session_, pool_, BuildEndChunk());
    sent_ = true;
}

} // namespace serverweb
