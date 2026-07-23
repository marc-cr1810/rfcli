#!/usr/bin/env bash
#
# End-to-end test for the diagnostic `check` commands.
#
# Regression guard: the per-check result lines must appear in text mode even
# when stdout is NOT an interactive colour terminal (piped / redirected), which
# is exactly the CI / logging case. They were previously gated on isatty() and
# silently vanished when the output was redirected.
#
# Usage: check_output.sh <path-to-mock-rfcli-binary>

set -euo pipefail

BIN="${1:?usage: check_output.sh <path-to-rfcli>}"

if [[ ! -x "$BIN" ]]; then
  echo "FAIL: '$BIN' is not an executable binary" >&2
  exit 1
fi

fail() { echo "FAIL: $1" >&2; exit 1; }

# Redirect stdout to a file so the process sees a non-TTY, non-colour stdout --
# the condition under which the check lines used to disappear.
run() { "$BIN" "$@" >"$out" 2>/dev/null || true; }

out="$(mktemp)"
trap 'rm -f "$out"' EXIT

# 1. `dc check` in text mode must show the driver PASS line and per-tile lines.
run dc check
grep -q "\[PASS\] RFDC" "$out"                 || fail "dc check: missing '[PASS] RFDC' line (text lines suppressed?)"
grep -q "\[INFO\] RFDC .*ADC Tile 0" "$out"     || fail "dc check: missing per-tile detail line"
grep -q "Diagnostic Summary:" "$out"            || fail "dc check: missing summary line"

# 2. Full `check` must show the clock and system sections' individual lines.
run check
grep -q "\[WARN\] Clock" "$out"                 || fail "check: missing '[WARN] Clock' line"
grep -q "xrfclk Driver Init" "$out"             || fail "check: missing clock driver-init line"

# 3. JSON mode must emit JSON only -- no bracketed text status lines.
run --json dc check
grep -q '"checks"' "$out"                       || fail "json dc check: missing checks array"
if grep -q "\[PASS\]" "$out"; then
  fail "json dc check: text status lines leaked into JSON output"
fi

echo "check-output integration test: OK"
