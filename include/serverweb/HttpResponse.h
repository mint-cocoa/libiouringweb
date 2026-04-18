#pragma once

#include <serverweb/HttpStatus.h>

#include <servercore/buffer/SendBuffer.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace serverweb {

class HttpSession;

// Fluent HTTP response builder.
// Two usage patterns:
//   1. Build(pool) -> returns SendBuffer, caller sends manually (legacy)
//   2. Session-bound: constructed with session+pool, call Send() directly
class HttpResponse {
public:
    // Unbound constructor (for Build() pattern)
    HttpResponse() = default;

    // Session-bound constructor (for Send() pattern)
    HttpResponse(HttpSession& session, servercore::buffer::BufferPool& pool);

    HttpResponse& Status(HttpStatus status) {
        status_ = status;
        return *this;
    }

    HttpResponse& Header(std::string name, std::string value) {
        headers_.push_back({std::move(name), std::move(value)});
        return *this;
    }

    bool HasHeader(std::string_view name) const;
    HttpResponse& RemoveHeader(std::string_view name);

    HttpResponse& ContentType(std::string_view type) {
        content_type_ = type;
        return *this;
    }

    HttpResponse& Body(std::string body) {
        body_ = std::move(body);
        return *this;
    }

    // Convenience: JSON response (sets Content-Type + body)
    HttpResponse& Json(std::string json_body) {
        content_type_ = "application/json";
        body_ = std::move(json_body);
        return *this;
    }

    HttpResponse& KeepAlive(bool keep) {
        keep_alive_ = keep;
        return *this;
    }

    // HEAD responses use the same headers a GET would have produced, but
    // omit the message body while preserving the computed Content-Length.
    HttpResponse& SuppressBody(bool suppress = true) {
        suppress_body_ = suppress;
        return *this;
    }

    HttpResponse& Redirect(std::string url, HttpStatus status = HttpStatus::kFound);

    // Serialize the response and allocate a SendBuffer.
    servercore::buffer::SendBufferRef Build(servercore::buffer::BufferPool& pool) const;

    // Send the response via the bound session.
    void Send();

    // 204 No Content shortcut
    static servercore::buffer::SendBufferRef NoContent(
        servercore::buffer::BufferPool& pool, bool keep_alive = true);

    // Getters
    HttpStatus StatusCode() const { return status_; }
    const std::string& GetBody() const { return body_; }
    bool IsSent() const { return sent_; }
    bool GetKeepAlive() const { return keep_alive_; }
    std::size_t LastBuiltBytes() const { return last_built_bytes_; }

    // Setter for middleware (e.g., compression)
    void SetBody(std::string body) { body_ = std::move(body); }

    void MarkSent() { sent_ = true; }

    // --- Streaming API (mutually exclusive with the buffered Send/Json path) ---
    // Sends 200 OK with chunked transfer encoding immediately. After this
    // call, only WriteChunk and EndStream produce wire effects: subsequent
    // Status/Json/Body/Header/Send calls become silent no-ops. If the handler
    // forgets to call EndStream(), the framework's auto-Send finalizes the
    // chunked stream with the terminator chunk, so the wire stays valid.
    HttpResponse& StartStream(std::string_view content_type);

    // Sends one HTTP chunked block. Synchronously enqueues an io_uring send
    // SQE on the bound session. Caller's worker thread blocks until the
    // submission is queued (not until completion).
    HttpResponse& WriteChunk(std::string_view chunk);

    // Sends the terminating "0\r\n\r\n" chunk. Marks the response as sent.
    void EndStream();

    // Pure encoding helpers (testable without a session).
    static std::string BuildStreamHeaders(std::string_view content_type);
    static std::string BuildChunkFrame(std::string_view chunk);
    static std::string BuildEndChunk();

private:
    struct HeaderPair {
        std::string name;
        std::string value;
    };

    HttpStatus status_ = HttpStatus::kOk;
    std::vector<HeaderPair> headers_;
    std::string content_type_;
    std::string body_;
    bool keep_alive_ = true;
    bool sent_ = false;
    bool streaming_ = false;
    bool suppress_body_ = false;
    mutable std::size_t last_built_bytes_ = 0;

    // Session-bound fields (nullable)
    HttpSession* session_ = nullptr;
    servercore::buffer::BufferPool* pool_ = nullptr;
};

} // namespace serverweb
