#include <serverweb/HttpRequest.h>

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

using namespace serverweb;

TEST(HttpRequestTypedParams, ConvertsRouteParams) {
    HttpRequest req;
    req.SetParams({
        {"id", "42"},
        {"negative", "-7"},
        {"enabled", "true"},
        {"ratio", "2.5"},
        {"name", "alice"},
    });

    EXPECT_EQ(req.Param<int>("id", 0), 42);
    EXPECT_EQ(req.Param<std::int64_t>("negative", 0), -7);
    EXPECT_TRUE(req.Param<bool>("enabled", false));
    EXPECT_DOUBLE_EQ(req.Param<double>("ratio", 0.0), 2.5);
    EXPECT_EQ(req.Param<std::string>("name", "fallback"), "alice");
    EXPECT_EQ(req.Param<std::string_view>("name", "fallback"), "alice");
}

TEST(HttpRequestTypedParams, OptionalRouteParamsExposeMissingAndParseFailure) {
    HttpRequest req;
    req.SetParams({
        {"id", "42x"},
        {"enabled", "yes"},
    });

    EXPECT_FALSE(req.ParamAs<int>("id").has_value());
    EXPECT_FALSE(req.ParamAs<bool>("enabled").has_value());
    EXPECT_FALSE(req.ParamAs<int>("missing").has_value());
    EXPECT_EQ(req.Param<int>("id", 9), 9);
}

TEST(HttpRequestTypedParams, ConvertsQueryParamsUsingRawFirstValue) {
    HttpRequest req;
    req.query = "count=42&enabled=1&name=alice&count=99&plus=a+b&encoded=a%20b&empty=";

    EXPECT_EQ(req.QueryParam<int>("count", 0), 42);
    EXPECT_TRUE(req.QueryParam<bool>("enabled", false));
    EXPECT_EQ(req.QueryParam<std::string>("name", "fallback"), "alice");

    // Current query semantics are intentionally raw and first-value wins.
    EXPECT_EQ(req.QueryParam("count"), "42");
    EXPECT_EQ(req.QueryParam("plus"), "a+b");
    EXPECT_EQ(req.QueryParam("encoded"), "a%20b");
    EXPECT_EQ(req.QueryParam("empty"), "");
}

TEST(HttpRequestTypedParams, OptionalQueryParamsExposeMissingAndParseFailure) {
    HttpRequest req;
    req.query = "count=42x&enabled=false&empty=";

    EXPECT_FALSE(req.QueryParamAs<int>("count").has_value());
    EXPECT_FALSE(req.QueryParamAs<int>("missing").has_value());
    EXPECT_FALSE(req.QueryParamAs<int>("empty").has_value());
    EXPECT_FALSE(req.QueryParam<bool>("enabled", true));
    EXPECT_EQ(req.QueryParam<int>("count", 7), 7);
}

TEST(HttpRequestCookies, ExtractsCookieFromHeader) {
    HttpRequest req;
    req.AddHeader("Cookie", "token=abc123; other=xyz");

    auto token = req.Cookie("token");
    ASSERT_TRUE(token.has_value());
    EXPECT_EQ(*token, "abc123");
}

TEST(HttpRequestCookies, ReturnsNulloptForMissingCookie) {
    HttpRequest req;
    req.AddHeader("Cookie", "other=xyz");

    EXPECT_FALSE(req.Cookie("token").has_value());
}

TEST(HttpRequestCookies, ReturnsNulloptWhenHeaderMissing) {
    HttpRequest req;

    EXPECT_FALSE(req.Cookie("token").has_value());
}

TEST(HttpRequestJson, ParsesJsonObject) {
    HttpRequest req;
    req.body = R"({"name":"ada","count":42})";

    auto json = req.Json<>();

    ASSERT_TRUE(json.has_value());
    EXPECT_EQ((*json)["name"], "ada");
    EXPECT_EQ((*json)["count"], 42);
}

TEST(HttpRequestJson, ConvertsJsonToTypedValue) {
    HttpRequest req;
    req.body = R"({"name":"ada"})";

    auto map = req.Json<std::map<std::string, std::string>>();

    ASSERT_TRUE(map.has_value());
    EXPECT_EQ((*map)["name"], "ada");
}

TEST(HttpRequestJson, ReturnsNulloptForInvalidOrEmptyBody) {
    HttpRequest invalid;
    invalid.body = R"({"unterminated":)";
    EXPECT_FALSE(invalid.Json<>().has_value());

    HttpRequest empty;
    EXPECT_FALSE(empty.Json<>().has_value());
}
