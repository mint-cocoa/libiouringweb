# Getting Started

This guide is for consumers who want to build the standalone framework package
and start with the public package surface.

## Requirements

- Linux with `io_uring` support
- CMake 3.16+
- GCC 13+ or Clang 17+
- System packages:
  - `liburing-dev`
  - `libssl-dev`

## Build the package

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```

To install the package locally:

```bash
cmake --install build --prefix /tmp/libiouring-install
```

## Consume from another CMake project

```cmake
cmake_minimum_required(VERSION 3.16)
project(my_app LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)

find_package(libiouring_server CONFIG REQUIRED)

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE libiouring_server::ServerWeb)
```

Example consumer source:

```cpp
#include <libiouring_server/http/WebServer.h>

int main() {
    serverweb::WebServerConfig config;
    config.port = 8080;
    config.worker_count = 1;

    serverweb::WebServer server(config);
    server.Get("/", [](serverweb::RequestContext& ctx) {
        ctx.response.ContentType("text/plain").Body("hello").Send();
    });

    server.Start();
    serverweb::WebServer::WaitForStopSignal();
    server.Stop();
    return 0;
}
```

## Public include layout

The stable package-facing headers live under:

- `libiouring_server/core/...`
- `libiouring_server/http/...`
- `libiouring_server/ws/...`
- `libiouring_server/proxy/...`

The older `servercore/...` and `serverweb/...` includes still exist for
compatibility, but new consumer code should prefer `libiouring_server/...`.

## First examples to try

- `hello_http`
- `rest_json`
- `static_files`
- `sse`
- `websocket_echo`

Build them from the source tree with:

```bash
cmake -S . -B build-examples \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_EXAMPLES=ON \
  -DLIBURINGWEB_BUILD_TESTS=OFF
cmake --build build-examples --target hello_http rest_json static_files sse websocket_echo -j$(nproc)
```

## Where to go next

- Demo API reference: `docs/api-reference.md`
- Architecture and runtime notes: `docs/runtime-architecture.md`
- API and behavior contract: `docs/http-framework-contract.md`
- Framework guide: `docs/framework-guide.md`
- Benchmarks: `docs/benchmarks/http-baseline/README.md`
