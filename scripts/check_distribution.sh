#!/usr/bin/env bash
# Fails if the loader exe or trainer DLL depend on a MinGW runtime DLL (libgcc_s_seh-1.dll,
# libstdc++-6.dll, libwinpthread-1.dll). Those exist only inside MSYS2/MinGW: on a stock Windows
# machine LoadLibrary/CreateProcess fails with "The code execution cannot proceed because
# <name>.dll was not found." This exact regression shipped once (Stage 1's first real-machine
# test); run this after every build so it cannot ship again silently.
set -euo pipefail
cd "$(dirname "$0")/.."

# KT_BUILD_DIR: another build folder (e.g. while a running game holds build\KCD2Trainer-V2.dll open).
BUILD_DIR="${1:-${KT_BUILD_DIR:-build}}"
EXE="$BUILD_DIR/KCD2Trainer-V2.exe"
DLL="$BUILD_DIR/KCD2Trainer-V2.dll"
GIVER="$BUILD_DIR/KCD2Trainer-V2-ItemGiver.exe"
# libssp/libatomic/libquadmath are not currently pulled in by anything this project links, but
# -static would already statically link them too if they ever were; listed here as well so the
# check still catches it if that ever stops being true.
FORBIDDEN='libgcc_s|libstdc\+\+|libwinpthread|libssp|libatomic|libquadmath'

fail=0
for bin in "$EXE" "$DLL" "$GIVER"; do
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
echo "check_distribution: OK ($EXE, $DLL and $GIVER have no MinGW runtime dependency)"
