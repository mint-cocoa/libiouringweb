# Dependency Visibility Audit

## Goal

Keep the installable framework package small, predictable, and explicit about which third-party dependencies are part of the public build contract.

## Public package dependencies

These remain part of the exported package contract because consumers need them when linking framework targets:

- `liburing` via `PkgConfig::URING`
- `Threads`
- `OpenSSL::Crypto` for `ServerWeb`
- `libpq` only when `BUILD_STORAGE=ON`

The generated package config resolves those through `find_dependency(...)` or `pkg_check_modules(...)`.

## Embedded/exported dependencies

These are built and installed as part of the package export set rather than resolved as external dependencies:

- `spdlog`
- `llhttp`

That keeps the smoke-consumer path simple and avoids forcing downstream users to locate matching copies separately.

## Header-only dependencies installed with the package

- `nlohmann_json`

`ServerWeb` exposes JSON helpers in public headers, so the package installs the upstream `nlohmann/` headers and exposes them through the installed include tree.

## Internal-only or app-only dependencies

These should not be pulled into the framework package by default:

- `hiredis`: only used by `apps/api`, now fetched in `apps/api/CMakeLists.txt`
- `Protobuf`: only required by selected examples, no longer discovered from the root package build
- `googletest`: test-only
- `glm`: example-only today, not part of the framework package contract
- `Tracy`: optional profiling support, not enabled in the default package surface
- `libcurl`: app-only (`apps/api`, `apps/editor`)

## Current policy

1. Root `CMakeLists.txt` may fetch dependencies required to build exported framework targets.
2. App-specific dependencies belong in `apps/.../CMakeLists.txt`.
3. Example-only dependencies belong in the relevant example subdirectory.
4. Test-only dependencies stay behind `SERVERCORE_BUILD_TESTS`.

## Follow-up items

- Revisit whether `spdlog` and `llhttp` should remain exported or switch to `find_dependency(...)` once release packaging expectations are clearer.
- Audit examples so Phase 8 sample apps use the new `libiouring_server/...` include tree by default.
- Decide whether `ServerStorage` should remain in the default install/export set or move behind a more explicit package component.
