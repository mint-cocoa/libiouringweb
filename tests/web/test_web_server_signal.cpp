#include <serverweb/WebServer.h>

#include <gtest/gtest.h>

#include <chrono>
#include <thread>

using namespace std::chrono_literals;

TEST(WebServerSignal, RequestStopUnblocksWaiters) {
    serverweb::WebServer::ResetStopRequestedForTests();

    bool returned = false;
    std::thread waiter([&] {
        serverweb::WebServer::WaitForStopSignal(10ms);
        returned = true;
    });

    std::this_thread::sleep_for(30ms);
    EXPECT_FALSE(returned);

    serverweb::WebServer::RequestStop();
    waiter.join();

    EXPECT_TRUE(returned);
    EXPECT_TRUE(serverweb::WebServer::StopRequested());

    serverweb::WebServer::ResetStopRequestedForTests();
}
