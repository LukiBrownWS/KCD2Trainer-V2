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

cmake -S . -B build -G Ninja
ninja -C build -j1
./build/kt_v2_native_tests.exe

./scripts/check_distribution.sh

echo "ALL TEST SUITES PASSED"
