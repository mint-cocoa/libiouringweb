# liburingweb

`liburingweb` is an `io_uring`-based C++ web server library and lightweight web
framework.

The repository is organized around the framework package first:

- installable CMake package with exported targets
- public headers under `libiouring_server/{core,http,ws,proxy}/...`
- HTTP routing, middleware, static files, SSE, WebSocket, and reverse proxy
- optional auth helpers such as JWT and cookie middleware
- runtime hardening notes and focused benchmark artifacts

## Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```

Install locally:

```bash
cmake --install build --prefix /tmp/libiouring-install
```

## Consume with CMake

```cmake
find_package(libiouring_server CONFIG REQUIRED)
add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE libiouring_server::ServerWeb)
```

Public headers are available under:

- `#include <libiouring_server/core/...>`
- `#include <libiouring_server/http/...>`
- `#include <libiouring_server/ws/...>`
- `#include <libiouring_server/proxy/...>`

## Start Here

- Getting started: `docs/getting-started.md`
- API reference: `docs/api-reference.md`
- Framework guide: `docs/framework-guide.md`
- Demo server guide: `docs/demo-server.md`
- Runtime architecture: `docs/runtime-architecture.md`
- HTTP contract: `docs/http-framework-contract.md`
- Benchmarks: `docs/benchmarks/http-baseline/README.md`

## Package-Facing Examples

- `hello_http`
- `rest_json`
- `static_files`
- `sse`
- `websocket_echo`

Build them with:

```bash
cmake -S . -B build-examples \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_EXAMPLES=ON \
  -DLIBURINGWEB_BUILD_TESTS=OFF
cmake --build build-examples --target hello_http rest_json static_files sse websocket_echo -j$(nproc)
```

## Demo Server

The repository also ships a separate `demo_server` application that consumes the
framework as a small web app: static files, JWT cookie auth, in-memory
workspace/document/message APIs, and workspace-scoped WebSocket updates.

Build it with:

```bash
cmake -S . -B build-demo \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_DEMO_APPS=ON \
  -DLIBURINGWEB_BUILD_TESTS=OFF
cmake --build build-demo --target demo_server -j$(nproc)
```

## Legacy Demo Stack

The older multi-service demo stack is preserved under `legacy/demo-stack/`.
It is no longer the active app layout for the framework.

## Status

- standalone framework packaging is the primary product surface
- reverse proxy remains a first-class framework feature
- benchmark and release-gate work remain in progress
