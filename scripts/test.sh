#!/usr/bin/env bash
# Configures, builds and runs KCD2Trainer-V2's native test suite from a clean build directory.
# Run from the repo root: ./scripts/test.sh
set -euo pipefail
cd "$(dirname "$0")/.."

# MSYS2/MinGW g++ needs a real, writable TMP/TEMP (GetTempPath falls back to C:\Windows, which is
# not writable, when neither is set); -j1 avoids many compiler processes racing for it at once,
# which intermittently fails as "Cannot create temporary file in C:\WINDOWS\: Permission denied".
if [ -z "${TMP:-}" ] || [ -z "${TEMP:-}" ]; then
  # Fall back to the user's real AppData\Local\Temp. Querying it (%LOCALAPPDATA%, cmd.exe, etc.) has
  # proven unreliable in this environment; USERPROFILE is the one variable observed to survive.
  fallback="${USERPROFILE:-C:\\Users\\$(whoami)}\\AppData\\Local\\Temp"
  export TMP="${TMP:-$fallback}"
  export TEMP="${TEMP:-$fallback}"
fi

# --build-dir <dir> (or KT_BUILD_DIR): build somewhere else than build/ - needed while a running game
# has the trainer DLL from build/ loaded (the linker cannot overwrite a DLL that is in use). The
# argument form exists because an environment variable does not reach this script when the
# shebang's bash comes from a different MSYS runtime than the caller's shell.
# --no-smoke: the same as KT_NO_SMOKE=1, for the same reason (the variable does not always arrive).
BUILD_DIR="${KT_BUILD_DIR:-build}"
NO_SMOKE="${KT_NO_SMOKE:-}"
while [ $# -gt 0 ]; do
  case "$1" in
    --build-dir) BUILD_DIR="${2:?--build-dir needs a directory}"; shift 2 ;;
    --no-smoke) NO_SMOKE=1; shift ;;
    *) echo "test.sh: unknown argument $1"; exit 2 ;;
  esac
done
# Layers A-E (docs/ARCHITECTURE.md): no include may point up or sideways across them.
./scripts/check_layers.sh

cmake -S . -B "$BUILD_DIR" -G Ninja
# The layer libraries link only downwards; A and B never reach Lua, the providers or KCD:MP.
./scripts/check_targets.sh "$BUILD_DIR"
# One retry: a freshly linked DLL is sometimes briefly locked by an on-access scanner ("cannot open
# output file ...: Permission denied"). A real compile/link error fails the second run too.
if ! ninja -C "$BUILD_DIR" -j1; then
  echo "test.sh: build failed once - retrying (transient file lock?)"
  sleep 2
  ninja -C "$BUILD_DIR" -j1
fi
case "$BUILD_DIR" in /*|?:*) TESTS="$BUILD_DIR/kt_v2_native_tests.exe" ;; *) TESTS="./$BUILD_DIR/kt_v2_native_tests.exe" ;; esac
# What this run did not verify; printed again at the end, so a skip is never read as a pass.
SKIPPED=()
collect_skips() {  # <label> <log>
  local line
  while IFS= read -r line; do SKIPPED+=("$1: ${line#\[SKIP\] }"); done \
    < <(tr -d '\r' < "$2" | grep '^\[SKIP\]' || true)
}
NATIVE_LOG="$BUILD_DIR/native-tests.log"
KT_DUMP_SP_GRANT="$BUILD_DIR" "$TESTS" | tee "$NATIVE_LOG"
NATIVE_SUMMARY="$(tr -d '\r' < "$NATIVE_LOG" | grep -E '^[0-9]+ tests: ' | tail -1)"
collect_skips native "$NATIVE_LOG"

# Stage 2B MP: the kt_vitals server companion's pure-Lua tests (mocked KCD:MP API). Needs a Lua 5.4
# interpreter: `lua` on PATH or KT_LUA=<path>. Missing interpreter = a loud FAIL, not a silent skip.
LUA_BIN="${KT_LUA:-$(command -v lua || true)}"
if [ -z "$LUA_BIN" ] && [ -x "/c/Users/$(whoami)/AppData/Local/Programs/Lua/bin/lua" ]; then
  LUA_BIN="/c/Users/$(whoami)/AppData/Local/Programs/Lua/bin/lua"
fi
if [ -z "$LUA_BIN" ]; then
  echo "FAIL: no Lua interpreter for tests/lua (set KT_LUA)"; exit 1
fi
"$LUA_BIN" tests/lua/test_kt_vitals.lua
"$LUA_BIN" tests/lua/test_kt_grant.lua
"$LUA_BIN" tests/lua/test_kt_freeroam.lua
"$LUA_BIN" tests/lua/test_companion_integration.lua
# Contract of the companion with the KCD:MP 0.54.0 server API (snapshot of the used signatures; compared with
# the official KcdMp.d.lua too when the file is there - KT_SDK_DEFS overrides the default download folder).
KT_SDK_DEFS="${KT_SDK_DEFS:-/c/Users/$(whoami)/Downloads/kcdmp-054-docs/KcdMp.d.lua}" \
  "$LUA_BIN" tests/lua/test_sdk_contract.lua | tee "$BUILD_DIR/sdk-contract.log"
collect_skips lua "$BUILD_DIR/sdk-contract.log"
"$LUA_BIN" tests/lua/test_sp_grant.lua "$BUILD_DIR"
"$LUA_BIN" tests/lua/test_player_features.lua "$BUILD_DIR"
"$LUA_BIN" tests/lua/test_sp_features.lua "$BUILD_DIR"
"$LUA_BIN" tests/lua/test_esp.lua "$BUILD_DIR"

./scripts/check_distribution.sh "$BUILD_DIR"

# The real DLL in a D3D12 stand-in host: early and late injection, KCD:MP's module arriving later.
# Needs a GPU and a desktop session; KT_NO_SMOKE=1 / --no-smoke skips it, loudly.
if [ "$NO_SMOKE" = "1" ]; then
  SKIPPED+=("DLL smoke test (KT_NO_SMOKE=1 / --no-smoke)")
else
  ./scripts/dll_smoke.sh "$BUILD_DIR"
fi

echo
echo "native: $NATIVE_SUMMARY"
if [ ${#SKIPPED[@]} -gt 0 ]; then
  echo "NOT VERIFIED BY THIS RUN (${#SKIPPED[@]} skipped):"
  printf '  %s\n' "${SKIPPED[@]}"
  echo "ALL TEST SUITES THAT RAN PASSED"
else
  echo "ALL TEST SUITES PASSED"
fi
