#include <serverweb/WsFrameParser.h>

#include <gtest/gtest.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

using namespace serverweb::ws;

namespace {

// Builds a single WebSocket frame. `fin` marks the last fragment of a
// message. `masked` XORs the payload with a fixed mask key and sets the
// MASK bit so server-side parsers that enforce the RFC 6455 §5.3 rule
// will accept it.
std::vector<char> MakeFrame(WsOpcode opcode, std::string_view payload,
                            bool fin = true, bool masked = false) {
    std::vector<char> frame;
    std::uint8_t b0 = static_cast<std::uint8_t>(opcode);
    if (fin) b0 |= 0x80;
    frame.push_back(static_cast<char>(b0));

    std::uint8_t b1 = masked ? 0x80 : 0x00;
    if (payload.size() < 126) {
        b1 |= static_cast<std::uint8_t>(payload.size());
        frame.push_back(static_cast<char>(b1));
    } else if (payload.size() <= 65535) {
        b1 |= 126;
        frame.push_back(static_cast<char>(b1));
        frame.push_back(static_cast<char>((payload.size() >> 8) & 0xFF));
        frame.push_back(static_cast<char>(payload.size() & 0xFF));
    } else {
        b1 |= 127;
        frame.push_back(static_cast<char>(b1));
        std::uint64_t len = payload.size();
        for (int i = 7; i >= 0; --i)
            frame.push_back(static_cast<char>((len >> (i * 8)) & 0xFF));
    }

    if (masked) {
        std::uint8_t mask[4] = {0x12, 0x34, 0x56, 0x78};
        frame.insert(frame.end(), mask, mask + 4);
        for (std::size_t i = 0; i < payload.size(); ++i)
            frame.push_back(static_cast<char>(payload[i] ^ mask[i % 4]));
    } else {
        frame.insert(frame.end(), payload.begin(), payload.end());
    }
    return frame;
}

struct CaptureFixture : public ::testing::Test {
    std::vector<std::pair<WsOpcode, std::vector<std::uint8_t>>> frames;
    std::string last_error;

    void Wire(WsFrameParser& parser) {
        parser.SetOnFrame([this](WsOpcode op, std::vector<std::uint8_t> payload) {
            frames.push_back({op, std::move(payload)});
        });
        parser.SetOnError([this](std::string_view reason) {
            last_error = std::string(reason);
        });
    }
};

} // namespace

// -- require_client_mask ------------------------------------------------

TEST_F(CaptureFixture, UnmaskedFrameRejectedWhenMaskRequired) {
    WsFrameParser parser(WsFrameParserOptions{.require_client_mask = true});
    Wire(parser);

    auto frame = MakeFrame(WsOpcode::kText, "hi", /*fin=*/true, /*masked=*/false);
    parser.Feed(frame.data(), frame.size());

    EXPECT_TRUE(parser.HasError());
    EXPECT_TRUE(frames.empty());
    EXPECT_FALSE(last_error.empty());
}

TEST_F(CaptureFixture, MaskedFrameAcceptedWhenMaskRequired) {
    WsFrameParser parser(WsFrameParserOptions{.require_client_mask = true});
    Wire(parser);

    auto frame = MakeFrame(WsOpcode::kText, "hi", true, /*masked=*/true);
    parser.Feed(frame.data(), frame.size());

    EXPECT_FALSE(parser.HasError());
    ASSERT_EQ(frames.size(), 1u);
    std::string msg(frames[0].second.begin(), frames[0].second.end());
    EXPECT_EQ(msg, "hi");
}

TEST_F(CaptureFixture, DefaultParserDoesNotRequireMask) {
    // Regression: existing call sites (ReverseProxy upstream parser,
    // test_ws_frame_parser.cpp's default fixture) pass unmasked frames
    // and must keep working.
    WsFrameParser parser;  // default options
    Wire(parser);

    auto frame = MakeFrame(WsOpcode::kText, "hi", true, false);
    parser.Feed(frame.data(), frame.size());

    EXPECT_FALSE(parser.HasError());
    ASSERT_EQ(frames.size(), 1u);
}

// -- max_frame_size -----------------------------------------------------

TEST_F(CaptureFixture, Frame16BitLengthOverLimitRejected) {
    // 200-byte payload uses the 16-bit length path (126..65535). Parser
    // cap is 64 bytes.
    WsFrameParser parser(WsFrameParserOptions{.max_frame_size = 64});
    Wire(parser);

    std::string payload(200, 'x');
    auto frame = MakeFrame(WsOpcode::kBinary, payload);
    parser.Feed(frame.data(), frame.size());

    EXPECT_TRUE(parser.HasError());
    EXPECT_TRUE(frames.empty());
}

TEST_F(CaptureFixture, Frame7BitLengthOverLimitRejected) {
    // 100-byte payload encodes length in the 7-bit field (< 126).
    WsFrameParser parser(WsFrameParserOptions{.max_frame_size = 32});
    Wire(parser);

    std::string payload(100, 'x');
    auto frame = MakeFrame(WsOpcode::kBinary, payload);
    parser.Feed(frame.data(), frame.size());

    EXPECT_TRUE(parser.HasError());
    EXPECT_TRUE(frames.empty());
}

// -- control frame shape (RFC 6455 §5.5) -------------------------------

TEST_F(CaptureFixture, ControlFramePayloadOver125Rejected) {
    WsFrameParser parser;
    Wire(parser);

    // A ping with >125 bytes is illegal per RFC. MakeFrame will use the
    // 16-bit length path, producing an ill-formed control frame.
    std::string payload(200, 'x');
    auto frame = MakeFrame(WsOpcode::kPing, payload);
    parser.Feed(frame.data(), frame.size());

    EXPECT_TRUE(parser.HasError());
    EXPECT_TRUE(frames.empty());
}

TEST_F(CaptureFixture, FragmentedControlFrameRejected) {
    WsFrameParser parser;
    Wire(parser);

    // FIN=0 on a control frame is illegal per RFC 6455 §5.5.
    auto frame = MakeFrame(WsOpcode::kPing, "ab", /*fin=*/false);
    parser.Feed(frame.data(), frame.size());

    EXPECT_TRUE(parser.HasError());
    EXPECT_TRUE(frames.empty());
}

// -- max_message_size across fragments ---------------------------------

TEST_F(CaptureFixture, FragmentedMessageExceedingTotalRejected) {
    // Each fragment is 60 bytes and fits under the per-frame cap (100),
    // but the accumulated message of three 60-byte fragments (180 bytes)
    // exceeds max_message_size (100).
    WsFrameParser parser(WsFrameParserOptions{
        .max_frame_size = 200,
        .max_message_size = 100,
    });
    Wire(parser);

    std::string chunk(60, 'x');
    auto f1 = MakeFrame(WsOpcode::kBinary,       chunk, /*fin=*/false);
    auto f2 = MakeFrame(WsOpcode::kContinuation, chunk, /*fin=*/false);
    auto f3 = MakeFrame(WsOpcode::kContinuation, chunk, /*fin=*/true);

    parser.Feed(f1.data(), f1.size());
    parser.Feed(f2.data(), f2.size());
    parser.Feed(f3.data(), f3.size());

    EXPECT_TRUE(parser.HasError());
    EXPECT_TRUE(frames.empty());
}
