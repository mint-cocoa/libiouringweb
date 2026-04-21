# Legacy Demo Stack

This directory preserves the older multi-service demo stack that used:

- `edge`
- `identity`
- `app_api`
- `state_store`
- `event_bus`
- `realtime_gateway`

It is kept for historical reference and for any local work that still depends
on the previous layout. The active application tree now lives under
`apps/demo_server`, while the framework itself remains under `include/`,
`src/`, `tests/`, and `examples/`.
