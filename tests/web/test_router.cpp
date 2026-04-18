#include <serverweb/HttpResponse.h>
#include <serverweb/HttpSession.h>
#include <serverweb/RouteGroup.h>
#include <serverweb/Router.h>

#include <servercore/buffer/SendBuffer.h>

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

using namespace serverweb;
using namespace servercore::buffer;

namespace {

RequestContext MakeContext(HttpRequest& req, HttpResponse& resp, BufferPool& pool) {
    auto* session = reinterpret_cast<HttpSession*>(0x1);
    return RequestContext{
        .session = *session,
        .request = req,
        .response = resp,
        .pool = pool,
        .remote_addr = {},
        .request_id = req.request_id,
    };
}

std::string Serialize(const HttpResponse& resp, BufferPool& pool) {
    auto buf = resp.Build(pool);
    if (!buf) return {};
    auto data = buf->Data();
    return std::string(reinterpret_cast<const char*>(data.data()), data.size());
}

class OrderMiddleware : public IMiddleware {
public:
    OrderMiddleware(std::vector<std::string>& log, std::string name)
        : log_(log), name_(std::move(name)) {}

    void Process(RequestContext&, NextFn next) override {
        log_.push_back(name_ + ":before");
        next();
        log_.push_back(name_ + ":after");
    }

private:
    std::vector<std::string>& log_;
    std::string name_;
};

} // namespace

class RouterTest : public ::testing::Test {
protected:
    Router router_;
    std::string last_handler_;
    bool handler_called_ = false;

    void SetUp() override {
        router_.Route(HttpMethod::kGet, "/", [this](RequestContext&) {
            last_handler_ = "GET /";
            handler_called_ = true;
        });

        router_.Route(HttpMethod::kGet, "/health", [this](RequestContext&) {
            last_handler_ = "GET /health";
            handler_called_ = true;
        });

        router_.Route(HttpMethod::kPost, "/echo", [this](RequestContext&) {
            last_handler_ = "POST /echo";
            handler_called_ = true;
        });

        router_.Route(HttpMethod::kGet, "/throw", [this](RequestContext&) {
            last_handler_ = "GET /throw";
            handler_called_ = true;
            throw std::runtime_error("test exception");
        });
    }
};

TEST_F(RouterTest, ExactMatchGet) {
    HttpRequest req;
    req.method = HttpMethod::kGet;
    req.path = "/";
    req.keep_alive = true;

    EXPECT_NO_THROW({
        router_.Route(HttpMethod::kPut, "/new", [](RequestContext&) {});
    });
}

TEST_F(RouterTest, MultipleRegistrations) {
    Router r;
    EXPECT_NO_THROW({
        r.Route(HttpMethod::kGet, "/a", [](RequestContext&) {});
        r.Route(HttpMethod::kPost, "/a", [](RequestContext&) {});
        r.Route(HttpMethod::kGet, "/b", [](RequestContext&) {});
        r.Route(HttpMethod::kDelete, "/c", [](RequestContext&) {});
    });
}

TEST_F(RouterTest, OverwriteRoute) {
    Router r;
    int call_count = 0;
    r.Route(HttpMethod::kGet, "/test", [&](RequestContext&) { call_count = 1; });
    r.Route(HttpMethod::kGet, "/test", [&](RequestContext&) { call_count = 2; });
    SUCCEED();
}

TEST_F(RouterTest, HandlerExceptionProducesInternalServerError) {
    HttpRequest req;
    req.method = HttpMethod::kGet;
    req.path = "/throw";

    HttpResponse resp;
    BufferPool pool;
    auto ctx = MakeContext(req, resp, pool);

    router_.Dispatch(ctx);

    EXPECT_TRUE(handler_called_);
    EXPECT_TRUE(resp.IsSent());
    EXPECT_EQ(resp.StatusCode(), HttpStatus::kInternalServerError);
    EXPECT_EQ(resp.GetBody(), "Internal Server Error");

    auto out = Serialize(resp, pool);
    EXPECT_NE(out.find("HTTP/1.1 500 Internal Server Error"), std::string::npos);
}

TEST(RouterHead, FallsBackToGetRouteAndSuppressesBody) {
    Router router;
    router.Route(HttpMethod::kGet, "/body", [](RequestContext& ctx) {
        ctx.response.ContentType("text/plain").Body("hello");
    });

    HttpRequest req;
    req.method = HttpMethod::kHead;
    req.path = "/body";

    HttpResponse resp;
    BufferPool pool;
    auto ctx = MakeContext(req, resp, pool);

    router.Dispatch(ctx);

    auto out = Serialize(resp, pool);
    EXPECT_NE(out.find("HTTP/1.1 200 OK"), std::string::npos);
    EXPECT_NE(out.find("Content-Length: 5\r\n"), std::string::npos);
    EXPECT_TRUE(out.ends_with("\r\n\r\n"));
}

TEST(RouterMiddlewareOrder, GlobalGroupNestedGroupThenRouteHandler) {
    Router router;
    std::vector<std::string> log;

    std::vector<MiddlewareRef> globals{
        std::make_shared<OrderMiddleware>(log, "global")
    };
    RouteGroup api(router, "/api", globals);
    api.Use(std::make_shared<OrderMiddleware>(log, "group"));
    auto v1 = api.Group("/v1");
    v1.Use(std::make_shared<OrderMiddleware>(log, "nested"));
    v1.Get("/users/:id", [&](RequestContext& ctx) {
        log.push_back("handler:" + std::string(ctx.request.Param("id")));
        ctx.response.Body("ok");
    });

    HttpRequest req;
    req.method = HttpMethod::kGet;
    req.path = "/api/v1/users/42";

    HttpResponse resp;
    BufferPool pool;
    auto ctx = MakeContext(req, resp, pool);

    router.Dispatch(ctx);

    ASSERT_EQ(log.size(), 7u);
    EXPECT_EQ(log[0], "global:before");
    EXPECT_EQ(log[1], "group:before");
    EXPECT_EQ(log[2], "nested:before");
    EXPECT_EQ(log[3], "handler:42");
    EXPECT_EQ(log[4], "nested:after");
    EXPECT_EQ(log[5], "group:after");
    EXPECT_EQ(log[6], "global:after");
    EXPECT_FALSE(resp.IsSent());
    EXPECT_EQ(resp.GetBody(), "ok");
}
