# Demo Server

`demo_server` is a separate consumer application built on top of
`liburingweb`. It is intentionally kept outside the framework core so the
library stays focused on reusable web-server functionality.

## What it shows

- static file serving
- JWT cookie login flow
- in-memory workspace/document/message API
- workspace-scoped WebSocket updates
- a small browser UI served by the same process

## Build

```bash
cmake -S . -B build-demo \
  -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_DEMO_APPS=ON \
  -DLIBURINGWEB_BUILD_TESTS=OFF
cmake --build build-demo --target demo_server -j$(nproc)
```

## Run

```bash
./build-demo/bin/demo_server
```

Default port: `18080`

Environment variables:

- `DEMO_SERVER_PORT`
- `DEMO_SERVER_PUBLIC_ROOT`
- `JWT_SECRET`

## Demo credentials

- `username`: `demo`
- `password`: `password`

## Main routes

- `GET /health`
- `POST /auth/login`
- `GET /auth/me`
- `POST /auth/logout`
- `GET /api/workspaces`
- `POST /api/workspaces`
- `GET /api/workspaces/:id`
- `GET /api/workspaces/:id/documents`
- `POST /api/workspaces/:id/documents`
- `GET /api/workspaces/:id/messages`
- `POST /api/workspaces/:id/messages`
- `GET /api/connections`
- `GET /ws/workspaces/:id`

## Legacy stack

The older multi-service demo stack is preserved under `legacy/demo-stack/`.
It is no longer the active application layout for the repository.
