# liburingweb

`liburingweb` is a standalone extraction of the `ServerCore` + `ServerWeb`
framework/library portion of the original monorepo.

The package surface remains aimed at library consumers first:

- installable CMake package with exported targets
- public headers under `libiouring_server/{core,http,ws,proxy}/...`
- HTTP routing, middleware, static files, SSE, WebSocket, and reverse proxy support
- runtime hardening and benchmark notes carried over from the source project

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

## Start here

- Getting started: `docs/getting-started.md`
- API reference: `docs/api-reference.md`
- Framework guide: `docs/framework-guide.md`
- Runtime architecture: `docs/runtime-architecture.md`
- HTTP contract: `docs/http-framework-contract.md`
- Benchmarks: `docs/benchmarks/http-baseline/README.md`

## Package-facing examples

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

## Status

- framework extraction complete enough to build as a standalone repo
- reverse proxy production hardening remains in progress
- benchmark and release-gate work remain in progress
