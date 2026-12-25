#!/usr/bin/env bash
# Probes the REAL KCD:MP server API the companion depends on, on a real KcdMp.Server with no player connected
# (nothing stubbed - unlike scripts/live_companion.sh, whose player and inventory are stand-ins), and checks that
# the companion's real code path refuses a request from an address no player has.
# Usage: scripts/probe_054_api.sh <build dir> <KcdMp 0.54.0 Windows server folder>
# The server folder is copied to <build dir>/probe-server; the original is not touched. Nothing is registered
# with the master list ([master] url = ""); only 127.0.0.1 is bound. Only our own copy of the server is stopped.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$(cd "$1" && pwd)"
SRC="$(cd "$2" && pwd)"
RUN="$BUILD/probe-server"
PORT=7795 CPORT=27895 CODE=7KTTEST234
rm -rf "$RUN"; cp -r "$SRC" "$RUN"; mkdir -p "$RUN/gamemodes"
cp "$ROOT"/kcdmp-companion/kt_vitals/kt_vitals.lua "$ROOT"/kcdmp-companion/kt_vitals/kt_grant.lua "$RUN/gamemodes/"
cp "$ROOT/tests/integration/real_api_probe.lua" "$RUN/gamemodes/"
cat > "$RUN/gamemodes/kt_settings.lua" <<CFG
return { port = $CPORT, bind = "127.0.0.1", rate_per_second = 50, burst = 100,
         grant = { enabled = true, who = "everyone", allow_address_link = true, allow_unverified = true, deny_categories = {} } }
CFG
cat > "$RUN/server.toml" <<CFG
[server]
name = "kt api probe"
port = $PORT
http_status = true
log_file = "probe.log"
[gamemode]
script = "gamemodes/real_api_probe.lua"
[master]
url = ""
CFG
(cd "$RUN" && exec ./KcdMp.Server.exe > console.txt 2>&1) &
for _ in $(seq 1 60); do grep -q "\[probe\] done" "$RUN/console.txt" 2>/dev/null && break; sleep 0.5; done
sleep 1
VITALS="$(curl -s --max-time 5 -w ' HTTP %{http_code}' -H "X-KT-Link: $CODE" http://127.0.0.1:$CPORT/kt/v1/vitals || true)"
powershell.exe -NoProfile -Command "Get-Process KcdMp.Server -ErrorAction SilentlyContinue | Where-Object { \$_.Path -like '*probe-server*' } | Stop-Process"
echo "server: $(grep -o 'KcdMp.Server [0-9.]* (protocol [0-9]*)' "$RUN/console.txt" | head -1)"
grep "\[probe\]" "$RUN/console.txt" | sed 's/^.*\[probe\]/  [probe]/'
echo "  companion GET /kt/v1/vitals (no player at 127.0.0.1): $VITALS"
FAIL=0
expect() { if grep -q -F "$1" "$RUN/console.txt"; then echo "  ok   $1"; else echo "  FAIL $1"; FAIL=1; fi; }
expect "[probe] GetPlayers() -> table(0)"
# KcdMp.d.lua documents "" for a pid that is not connected; the real 0.54.0 server answers nil (observed 2026-12-24).
# Either is fine for the companion (type-checked in ip_of); anything else is not.
if grep -q -F "[probe] GetPlayerIP(0) -> nil(nil)" "$RUN/console.txt" || grep -q -F "[probe] GetPlayerIP(0) -> string()" "$RUN/console.txt"; then
  echo "  ok   [probe] GetPlayerIP(0) -> nil or \"\""
else echo "  FAIL [probe] GetPlayerIP(0) -> nil or \"\""; FAIL=1; fi
expect "[probe] IsPlayerConnected(0) -> boolean(false)"
expect "[probe] GivePlayerItem(0, class, 1) -> boolean(false)"
expect "[probe] GetServerTime() -> number("
grep -qi "lua error\|stack traceback\|attempt to" "$RUN/console.txt" && { echo "  FAIL Lua errors in the log"; FAIL=1; } || echo "  ok   no Lua errors"
case "$VITALS" in *no_player_at_address*"HTTP 403") echo "  ok   companion refuses with 403 no_player_at_address";;
  *) echo "  FAIL companion answer"; FAIL=1;; esac
[ $FAIL -eq 0 ] && echo "real API probe: OK" || echo "real API probe: FAILED"
exit $FAIL
