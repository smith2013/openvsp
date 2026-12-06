#!/usr/bin/env sh
set -eu
ROOT="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
OUT="${TMPDIR:-/tmp}/openvsp-ring-test"
cc -std=c11 -Wall -Wextra -Werror \
  -I"$ROOT/tests/stubs" -I"$ROOT/driver" \
  "$ROOT/tests/ring_buffer_test.c" -o "$OUT"
"$OUT"
rm -f "$OUT"
