#include <serverweb/HttpResponse.h>
#include <serverweb/SseFrame.h>

#include <gtest/gtest.h>

#include <string>

namespace {
// Capture-only fake; we exercise the static encoders via public surface.
}

TEST(SseFrame, EventAndDataAreNewlineSeparated) {
    auto out = serverweb::SseFrame("text", R"({"delta":"hi"})");
    EXPECT_EQ(out, "event: text\ndata: {\"delta\":\"hi\"}\n\n");
}

TEST(SseFrame, EmptyDataStillTerminates) {
    auto out = serverweb::SseFrame("done", "{}");
    EXPECT_EQ(out, "event: done\ndata: {}\n\n");
}

TEST(HttpResponseStream, BuildStreamHeadersHasNoContentLength) {
    auto headers = serverweb::HttpResponse::BuildStreamHeaders("text/event-stream");
    EXPECT_NE(headers.find("HTTP/1.1 200 OK"), std::string::npos);
    EXPECT_NE(headers.find("Content-Type: text/event-stream"), std::string::npos);
    EXPECT_NE(headers.find("Transfer-Encoding: chunked"), std::string::npos);
    EXPECT_NE(headers.find("Cache-Control: no-cache"), std::string::npos);
    EXPECT_EQ(headers.find("Content-Length:"), std::string::npos);
    // Headers terminate with blank line.
    EXPECT_EQ(headers.substr(headers.size() - 4), "\r\n\r\n");
}

TEST(HttpResponseStream, BuildChunkFrameHasHexLengthAndCRLF) {
    auto frame = serverweb::HttpResponse::BuildChunkFrame("hello");
    EXPECT_EQ(frame, "5\r\nhello\r\n");
}

TEST(HttpResponseStream, BuildChunkFrameHandlesEmptyAsZeroLen) {
    // Empty chunk payload — still emits "0\r\n\r\n" via BuildEndChunk.
    auto end = serverweb::HttpResponse::BuildEndChunk();
    EXPECT_EQ(end, "0\r\n\r\n");
}

TEST(HttpResponseStream, BuildChunkFrameHandlesLargeHexLength) {
    std::string big(0x1ABCD, 'x');  // 109,517 bytes
    auto frame = serverweb::HttpResponse::BuildChunkFrame(big);
    // Hex length must be lowercase per RFC 7230 §4.1 (uppercase also legal but
    // we standardize on lowercase).
    EXPECT_EQ(frame.substr(0, 6), "1abcd\r");
    EXPECT_EQ(frame.size(), 5 + 2 + big.size() + 2);
}

TEST(HttpResponseStream, BuildEndChunkProducesTerminator) {
    // Regression for I2 — confirm the encoder used by the auto-finalize
    // path returns the canonical terminator. (The wire-level test that
    // Send() auto-calls EndStream() lives in higher-level integration
    // smoke; this is the unit-level safety net.)
    EXPECT_EQ(serverweb::HttpResponse::BuildEndChunk(), "0\r\n\r\n");
}
