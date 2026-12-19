#!/usr/bin/env bash
# Fails if the loader exe or trainer DLL depend on a MinGW runtime DLL (libgcc_s_seh-1.dll,
# libstdc++-6.dll, libwinpthread-1.dll). Those exist only inside MSYS2/MinGW: on a stock Windows
# machine LoadLibrary/CreateProcess fails with "The code execution cannot proceed because
# <name>.dll was not found." This exact regression shipped once (Stage 1's first real-machine
# test); run this after every build so it cannot ship again silently.
set -euo pipefail
cd "$(dirname "$0")/.."

EXE="build/KCD2Trainer-V2.exe"
DLL="build/KCD2Trainer-V2.dll"
FORBIDDEN='libgcc_s|libstdc\+\+|libwinpthread'

fail=0
for bin in "$EXE" "$DLL"; do
    if [ ! -f "$bin" ]; then
        echo "check_distribution: $bin does not exist (build it first)" >&2
        fail=1
        continue
    fi
    hits="$(objdump -p "$bin" | grep -iE "DLL Name: .*($FORBIDDEN)" || true)"
    if [ -n "$hits" ]; then
        echo "check_distribution: $bin depends on a MinGW runtime DLL not present on a stock Windows install:" >&2
        echo "$hits" >&2
        fail=1
    fi
done

if [ "$fail" -ne 0 ]; then
    echo "check_distribution: FAILED" >&2
    exit 1
fi
echo "check_distribution: OK ($EXE and $DLL have no MinGW runtime dependency)"
