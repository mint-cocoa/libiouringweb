#include <serverweb/ws/WsFrameBuilder.h>
#include <serverweb/WsFrameParser.h>

#include <gtest/gtest.h>

#include <string>
#include <vector>

using serverweb::ws::BuildFrame;
using serverweb::ws::WsFrameParser;
using serverweb::ws::WsOpcode;

namespace {

// Helper: feed bytes through a WsFrameParser and capture the first complete frame.
struct ParsedFrame {
    WsOpcode opcode;
    std::vector<std::uint8_t> payload;
    bool got = false;
};

ParsedFrame ParseOne(const std::vector<std::uint8_t>& bytes) {
    ParsedFrame out;
    WsFrameParser p;
    p.SetOnFrame([&](WsOpcode op, std::vector<std::uint8_t> pl) {
        if (out.got) return;  // ignore extras
        out.opcode = op;
        out.payload = std::move(pl);
        out.got = true;
    });
    p.SetOnError([](std::string_view) { /* test will detect via got=false */ });
    p.Feed(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    return out;
}

} // namespace

TEST(WsFrameBuilder, UnmaskedTextRoundtripsThroughParser) {
    auto bytes = BuildFrame(WsOpcode::kText, "hello", /*masked=*/false);
    EXPECT_FALSE(bytes.empty());
    EXPECT_EQ(bytes[0], 0x81);  // FIN=1 + opcode=text(1)
    EXPECT_EQ(bytes[1] & 0x80, 0);  // MASK bit clear

    auto parsed = ParseOne(bytes);
    ASSERT_TRUE(parsed.got);
    EXPECT_EQ(parsed.opcode, WsOpcode::kText);
    EXPECT_EQ(std::string(parsed.payload.begin(), parsed.payload.end()), "hello");
}

TEST(WsFrameBuilder, MaskedTextRoundtripsThroughParser) {
    auto bytes = BuildFrame(WsOpcode::kText, "hello", /*masked=*/true);
    EXPECT_EQ(bytes[0], 0x81);
    EXPECT_NE(bytes[1] & 0x80, 0);  // MASK bit set

    auto parsed = ParseOne(bytes);
    ASSERT_TRUE(parsed.got);
    EXPECT_EQ(parsed.opcode, WsOpcode::kText);
    // After unmasking, payload must be the original.
    EXPECT_EQ(std::string(parsed.payload.begin(), parsed.payload.end()), "hello");
}

TEST(WsFrameBuilder, MaskedFramesUseRandomKeys) {
    auto a = BuildFrame(WsOpcode::kBinary, "AAAAAA", true);
    auto b = BuildFrame(WsOpcode::kBinary, "AAAAAA", true);

    // Headers (bytes 0..1) identical, key+payload bytes 2..9 should differ
    // with overwhelming probability across two random key generations.
    bool any_diff = false;
    for (std::size_t i = 2; i < a.size() && i < b.size(); ++i) {
        if (a[i] != b[i]) { any_diff = true; break; }
    }
    EXPECT_TRUE(any_diff);
}

TEST(WsFrameBuilder, ExtendedPayloadLength16) {
    std::string body(200, 'x');  // 200 > 125 -> 16-bit ext length
    auto bytes = BuildFrame(WsOpcode::kBinary, body, false);
    EXPECT_EQ(bytes[1] & 0x7f, 126);  // length indicator
    auto parsed = ParseOne(bytes);
    ASSERT_TRUE(parsed.got);
    EXPECT_EQ(parsed.payload.size(), 200u);
}

TEST(WsFrameBuilder, ExtendedPayloadLength64) {
    std::string body(70000, 'y');  // > 65535 -> 64-bit ext length
    auto bytes = BuildFrame(WsOpcode::kBinary, body, false);
    EXPECT_EQ(bytes[1] & 0x7f, 127);
    auto parsed = ParseOne(bytes);
    ASSERT_TRUE(parsed.got);
    EXPECT_EQ(parsed.payload.size(), 70000u);
}

TEST(WsFrameBuilder, ControlOpcodesPreserved) {
    auto ping = BuildFrame(WsOpcode::kPing, "p", false);
    auto pong = BuildFrame(WsOpcode::kPong, "p", false);
    auto close = BuildFrame(WsOpcode::kClose, std::string{'\x03', '\xe8', 'b', 'y', 'e'}, false);

    EXPECT_EQ(ping[0] & 0x0f, 0x9);
    EXPECT_EQ(pong[0] & 0x0f, 0xa);
    EXPECT_EQ(close[0] & 0x0f, 0x8);

    EXPECT_EQ(ParseOne(ping).opcode, WsOpcode::kPing);
    EXPECT_EQ(ParseOne(pong).opcode, WsOpcode::kPong);
    EXPECT_EQ(ParseOne(close).opcode, WsOpcode::kClose);
}

TEST(WsFrameBuilder, EmptyPayload) {
    auto bytes = BuildFrame(WsOpcode::kPing, "", false);
    EXPECT_EQ(bytes.size(), 2u);  // header only
    EXPECT_EQ(bytes[1] & 0x7f, 0);
    auto parsed = ParseOne(bytes);
    ASSERT_TRUE(parsed.got);
    EXPECT_TRUE(parsed.payload.empty());
}
