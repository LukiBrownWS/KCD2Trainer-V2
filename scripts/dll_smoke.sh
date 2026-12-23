#!/usr/bin/env bash
# Loads the built trainer DLL into a D3D12 stand-in host (not the game) and checks its log.
# Needs a GPU and a desktop session. Usage: ./scripts/dll_smoke.sh <build dir>
set -u
BUILD="$(cd "$1" && pwd)"
FAILED=0

run() { # name, host args...
    local name="$1"; shift
    local data="$BUILD/smoke/$name"
    rm -rf "$data"; mkdir -p "$data"
    KT_APPDATA="$(cygpath -w "$data")" timeout 60 "$BUILD/trainer_host.exe" "$(cygpath -w "$BUILD/KCD2Trainer-V2.dll")" "$@" \
        > "$data/host.txt" 2>&1
    local code=$?
    LOG="$data/logs/trainer.log"
    [ $code -eq 0 ] || { echo "FAIL $name: host exit $code"; cat "$data/host.txt"; FAILED=1; }
}
expect() { # name, pattern
    if grep -qE "$2" "$LOG" 2>/dev/null; then echo "  ok $1: $2"; else echo "FAIL $1: no line matches: $2"; FAILED=1; fi
}

healthy() { # name: nothing broke after the overlay came up
    if grep -qE -e '-> Error' -e 'exception stopped' "$LOG"; then echo "FAIL $1: errors in the trainer log"; FAILED=1; fi
}

run early 8
expect early 'Dx12Renderer: status .* -> Active'
run late 8 --late
expect late 'Dx12Renderer: status .* -> Active'
run late_mp 12 --mp-module "$(cygpath -w "$BUILD/smoke-fixtures/KcdMp_client.dll")" 5
expect late_mp 'session: single-player'
expect late_mp 'session: switched to multiplayer'
expect late_mp 'mp: worker started'

run resize 8 --resize
healthy resize
expect resize 'Dx12Renderer: status .* -> Active'
run resize1 8 --resize1
healthy resize1
expect resize1 'Dx12Renderer: drawing on the queue given to ResizeBuffers1'
expect resize1 'Dx12Renderer: status .* -> Active'

run unload 10 --unload   # the trainer pins itself: an ejector cannot unmap code its hooks and threads use
if grep -q "module still loaded: yes" "$BUILD/smoke/unload/host.txt"; then echo "  ok unload: the module stays loaded"; else echo "FAIL unload: the module was unmapped"; FAILED=1; fi
healthy unload

[ $FAILED -eq 0 ] && echo "DLL SMOKE PASSED" || echo "DLL SMOKE FAILED"
exit $FAILED
