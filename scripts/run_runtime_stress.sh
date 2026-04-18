#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${BUILD_DIR:-"$ROOT_DIR/build"}"
PORT="${PORT:-18080}"
PROFILE="${PROFILE:-03_stress.js}"
BASE_URL="${BASE_URL:-http://127.0.0.1:${PORT}}"
SERVER_LOG="${SERVER_LOG:-/tmp/libiouring-runtime-stress.log}"
STATIC_ROOT="${STATIC_ROOT:-"${TMPDIR:-/tmp}/libiouring-runtime-stress-static"}"
TEST_REGEX="${TEST_REGEX:-test_session_lifecycle|test_http_server_timeouts|test_static_files|test_timeout}"

prepare_static_root() {
  mkdir -p "$STATIC_ROOT"
  head -c 1024 </dev/zero >"$STATIC_ROOT/1kb.bin"
  head -c 65536 </dev/zero >"$STATIC_ROOT/64kb.bin"
  head -c 1048576 </dev/zero >"$STATIC_ROOT/1mb.bin"
}

wait_for_server() {
  for _ in $(seq 1 100); do
    if curl -fsS "$BASE_URL/health" >/dev/null 2>&1; then
      return 0
    fi
    sleep 0.1
  done
  echo "server did not become ready at $BASE_URL" >&2
  return 1
}

cleanup() {
  if [[ -n "${SERVER_PID:-}" ]]; then
    kill "$SERVER_PID" >/dev/null 2>&1 || true
    wait "$SERVER_PID" >/dev/null 2>&1 || true
  fi
}
trap cleanup EXIT

cmake --build "$BUILD_DIR" --target http_benchmark_server -j"$(nproc)"
ctest --test-dir "$BUILD_DIR" --output-on-failure -R "$TEST_REGEX"

prepare_static_root

BENCH_PORT="$PORT" \
BENCH_WORKERS="${BENCH_WORKERS:-4}" \
BENCH_STATIC_ROOT="$STATIC_ROOT" \
"$BUILD_DIR/bin/http_benchmark_server" >"$SERVER_LOG" 2>&1 &
SERVER_PID=$!
wait_for_server

if command -v k6 >/dev/null 2>&1; then
  BASE_URL="$BASE_URL" k6 run "$ROOT_DIR/tests/load/$PROFILE"
else
  echo "k6 not installed; lifecycle test suites ran, benchmark server smoke-started at $BASE_URL"
fi
