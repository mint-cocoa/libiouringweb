# Public Namespace Migration Plan

## Goal

Ship a stable public package surface under `libiouring_server/...` without forcing an immediate source-breaking namespace rename inside the framework.

## Current state

- Includes are historically rooted at `servercore/...`, `serverweb/...`, and `serverstorage/...`.
- Public symbols live in implementation-first namespaces such as `servercore` and `serverweb`.
- External consumers can now include the package through `libiouring_server/{core,http,ws,proxy}/...` forwarding headers.

## Phase 8 policy

For the Phase 8 packaging milestone, the include path becomes the stable public contract. Namespaces remain unchanged for now.

That means:

1. New examples and docs should prefer `#include <libiouring_server/...>`.
2. Existing `servercore/...` and `serverweb/...` includes remain supported through the 0.x line.
3. Public code samples may still refer to `servercore::` and `serverweb::` types until alias namespaces exist.

## Migration path

### Step 1: stable include path

Completed in Phase 8.

- Add forwarding headers under `include/libiouring_server/{core,http,ws,proxy}/...`.
- Keep the old include layout installed to avoid breaking current users.

### Step 2: public namespace aliases

Target: late Phase 8 or Phase 9.

- Introduce public aliases such as `libiouring_server::http`, `libiouring_server::core`, `libiouring_server::ws`, and `libiouring_server::proxy`.
- Alias the existing implementation namespaces rather than moving every definition immediately.
- Update docs and examples to prefer the aliased namespaces once they exist.

### Step 3: deprecation window

Target: first tagged release after aliases land.

- Mark direct `servercore::` / `serverweb::` usage in docs as legacy.
- Keep the old namespaces source-compatible during the deprecation window.
- Avoid warning spam in headers until the public aliases are broadly documented and tested.

### Step 4: optional deep rename

Target: post-`v0.x`, only if the churn is worth it.

- Consider renaming implementation namespaces only after package consumers are fully on the public include path and alias namespaces.
- Treat this as cleanup, not as a prerequisite for release.

## Non-goals for now

- No forced source break for current internal apps.
- No header move that would invalidate existing include paths.
- No namespace rewrite across the whole tree during packaging work.

## Acceptance criteria

- External users can build against `find_package(libiouring_server)` and only use `libiouring_server/...` include paths.
- Framework docs and examples stop teaching the legacy include layout by default.
- Namespace alias adoption can happen incrementally without blocking releases.
