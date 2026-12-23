#!/usr/bin/env bash
# Runs the native live tests against a real, private KcdMp.Server with the companion installed.
# Usage: ./scripts/live_companion.sh <build dir> <KcdMp server folder (server/windows of the SDK)>
# The server folder is copied; the original is not touched. Nothing is registered with the master list.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$(cd "$1" && pwd)"
RUN="$BUILD/live-server"
PORT=7793 VPORT=27893
rm -rf "$RUN"; mkdir -p "$RUN"
cp -r "$2"/. "$RUN"/
mkdir -p "$RUN/gamemodes"
cp "$ROOT"/kcdmp-companion/kt_vitals/kt_vitals.lua "$ROOT"/kcdmp-companion/kt_vitals/kt_grant.lua "$RUN/gamemodes/"
cp "$ROOT/tests/integration/live_gamemode.lua" "$RUN/gamemodes/"
cat > "$RUN/gamemodes/kt_settings.lua" <<CFG
return { port = $VPORT, bind = "127.0.0.1", rate_per_second = 50, burst = 100,
         grant = { enabled = true, who = "everyone", allow_unverified = true, deny_categories = {} } }
CFG
cat > "$RUN/server.toml" <<CFG
[server]
name = "kt live test"
port = $PORT
http_status = true
log_file = "live.log"
[gamemode]
script = "gamemodes/live_gamemode.lua"
[master]
url = ""
CFG
(cd "$RUN" && exec ./KcdMp.Server.exe > console.txt 2>&1) &
for _ in $(seq 1 60); do grep -q "virtual player linked" "$RUN/console.txt" 2>/dev/null && break; sleep 0.5; done
grep -E "kt_vitals|kt_grant|\[live\]" "$RUN/console.txt"
KT_LIVE_KCDMP_STATUS=127.0.0.1:$PORT KT_LIVE_KTVITALS_PORT=$VPORT KT_LIVE_LINK_CODE=7KTTEST234 "$BUILD/kt_v2_native_tests.exe" \
    | grep -E "  live|^\[FAIL|FAIL|tests,"
CODE=${PIPESTATUS[0]}
grep -E "\[kt_grant\]|serve error" "$RUN/console.txt"
# only our own copy of the server
powershell.exe -NoProfile -Command "Get-Process KcdMp.Server -ErrorAction SilentlyContinue | Where-Object { \$_.Path -like '*live-server*' } | Stop-Process"
exit $CODE
