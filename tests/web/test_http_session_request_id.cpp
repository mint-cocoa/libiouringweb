#include <serverweb/HttpSession.h>

#include <gtest/gtest.h>

#include <string>
#include <unordered_set>

using serverweb::HttpSession;

// The IDs themselves are opaque to the framework — only uniqueness per
// worker thread and non-emptiness matter for log correlation. Format is
// allowed to change; the invariants here do not encode it.

TEST(HttpSessionRequestId, GeneratesNonEmptyId) {
    auto id = HttpSession::GenerateRequestId();
    EXPECT_FALSE(id.empty());
}

TEST(HttpSessionRequestId, SequentialCallsProduceDistinctIds) {
    // Covers the worst case for a log-correlation ID: two IDs generated
    // back-to-back from the same thread must not collide. 64 is arbitrary
    // but comfortably exceeds the monotonic counter's rollover distance.
    std::unordered_set<std::string> seen;
    for (int i = 0; i < 64; ++i) {
        auto id = HttpSession::GenerateRequestId();
        EXPECT_TRUE(seen.insert(id).second)
            << "duplicate request id at iteration " << i << ": " << id;
    }
}
