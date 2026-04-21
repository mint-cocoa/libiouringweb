#include "realtime_gateway_service.h"

int main() {
    RealtimeGatewayService service;
    service.Start();
    serverweb::WebServer::WaitForStopSignal(std::chrono::seconds(1));
    return 0;
}
