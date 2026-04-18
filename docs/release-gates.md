# Release Gates

This document is the lightweight release-facing companion to the roadmap for
the standalone framework repository.

## Current phase position

- framework/library extraction: complete enough for local builds
- reverse proxy production hardening: in progress
- release automation and benchmark expansion: in progress

## Release gate interpretation

### v0.1

Focus: local framework usability.

Expected shape:

- package-facing examples build and run
- routing, middleware, static files, and WebSocket echo are stable
- correctness tests and baseline benchmarks exist
- README and getting-started docs are enough for local consumer use

### v0.2

Focus: operational behavior.

Expected shape:

- stronger proxy streaming path
- better large-file serving behavior
- graceful shutdown and backpressure policy treated as product behavior
- another round of measured performance work

### v0.3

Focus: release-grade package contract.

Expected shape:

- install/export/package story stays stable
- public include shape and namespace policy are no longer moving targets
- CI or smoke automation covers package and benchmark basics

## Current assessment

- The project is in a reasonable position to target a local-consumer `v0.1`.
- `v0.2` and `v0.3` still depend on proxy/ops hardening and release automation.
