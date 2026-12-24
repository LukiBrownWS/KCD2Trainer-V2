#!/usr/bin/env bash
# Builds the KCD:MP 0.54.0 / protocol 138 test package for a test through KcdMp_launcher.exe, and checks the
# server half of it headlessly on the real KcdMp.Server (no game client involved).
#
# Usage: scripts/prepare_054_test_package.sh <build dir> <KcdMp 0.54.0 Windows server folder> [--tables <game folder>]
#   <build dir>      a finished Release build (KCD2Trainer-V2.exe/.dll/-ItemGiver.exe are copied from it)
#   <server folder>  the unpacked KcdMp-server-0.54.0.zip, windows/ (copied; the original is not touched)
#   --tables <dir>   run the server's own tools/KcdMp.ExportTables.exe against YOUR copy of the game (read-only,
#                    does not start the game) so the item catalogue knows real items; without it the package
#                    allows unverified items (allow_unverified) and says so.
# Output: <build dir>/pkg-054/{trainer,server}, README-TEST.txt, SHA256SUMS.txt. Nothing is registered with the
# master list ([master] url = ""); the companion listens on 127.0.0.1 only.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$(cd "$1" && pwd)"
SRC="$(cd "$2" && pwd)"
GAME=""
[ "${3:-}" = "--tables" ] && GAME="${4:-}"
PKG="$BUILD/pkg-054"
GAME_PORT=7777 COMPANION_PORT=27880
rm -rf "$PKG"; mkdir -p "$PKG/trainer" "$PKG/server"
for f in KCD2Trainer-V2.exe KCD2Trainer-V2.dll KCD2Trainer-V2-ItemGiver.exe; do
  [ -f "$BUILD/$f" ] || { echo "FAIL: $BUILD/$f missing (build first)"; exit 1; }
  cp "$BUILD/$f" "$PKG/trainer/"
done
cp -r "$SRC"/. "$PKG/server"/
COMP="$ROOT/kcdmp-companion/kt_vitals"
for f in kt_freeroam.lua kt_vitals.lua kt_grant.lua; do cp "$COMP/$f" "$PKG/server/gamemodes/"; done

TABLES_LINE='# tables = ""  (not exported: item catalogue by GUID only)'
GRANT_UNVERIFIED='allow_unverified = true, '
if [ -n "$GAME" ]; then
  echo "exporting the game's tables from: $GAME"
  if (cd "$PKG/server" && ./tools/KcdMp.ExportTables.exe --game "$GAME" --no-meshes) >"$PKG/export-tables.log" 2>&1 \
     && [ -s "$PKG/server/data/combat/items.json" ]; then
    TABLES_LINE='tables = "data/combat/items.json"'
    GRANT_UNVERIFIED=''
    tail -3 "$PKG/export-tables.log"
  else
    echo "WARN: the tables export failed (see $PKG/export-tables.log); the package allows unverified items"
  fi
fi

# the companion's settings: the shipped ones, listening on this machine only
sed 's/bind = "0.0.0.0"/bind = "127.0.0.1"/' "$COMP/kt_settings.lua" > "$PKG/server/gamemodes/kt_settings.lua"
if [ -n "$GRANT_UNVERIFIED" ]; then
  sed -i 's/allow_unverified = false,/allow_unverified = true, /; s/deny_categories = { "Money" },/deny_categories = {},/' \
    "$PKG/server/gamemodes/kt_settings.lua"
fi

cat > "$PKG/server/server.toml" <<CFG
# KCD2Trainer-V2 test server for KCD:MP 0.54.0 (protocol 138). Local only: not listed anywhere.
[server]
name = "kt test 054"
port = $GAME_PORT
level = "klaster"
http_status = true
log_file = "server.log"
[gamemode]
script = "gamemodes/kt_freeroam.lua"
[client]
scripts = "gamemodes/freeroam/client"
[combat]
$TABLES_LINE
[master]
url = ""
CFG
printf '@echo off\r\ncd /d "%%~dp0"\r\nKcdMp.Server.exe\r\npause\r\n' > "$PKG/server/start-server.cmd"

# ---- headless check on the real server: a throw-away copy on other ports ------------------------------------
CHK="$BUILD/pkg-054-check"
rm -rf "$CHK"; cp -r "$PKG/server" "$CHK"
sed -i "s/^port = $GAME_PORT/port = 7794/" "$CHK/server.toml"
sed -i "s/port = $COMPANION_PORT/port = 27894/" "$CHK/gamemodes/kt_settings.lua"
(cd "$CHK" && exec ./KcdMp.Server.exe > console.txt 2>&1) &
for _ in $(seq 1 60); do grep -q "kt_vitals.*listening" "$CHK/console.txt" 2>/dev/null && break; sleep 0.5; done
STATUS="$(curl -s --max-time 5 http://127.0.0.1:7794/ || true)"
CAPS="$(curl -s --max-time 5 http://127.0.0.1:27894/kt/v1/capabilities || true)"
powershell.exe -NoProfile -Command "Get-Process KcdMp.Server -ErrorAction SilentlyContinue | Where-Object { \$_.Path -like '*pkg-054-check*' } | Stop-Process"
VERSION_LINE="$(grep -o 'KcdMp.Server [0-9.]* (protocol [0-9]*)' "$CHK/console.txt" | head -1)"
echo "server: ${VERSION_LINE:-unknown (no start line in the console)}"
FAIL=0
check() { if [ "$2" = ok ]; then echo "  ok   $1"; else echo "  FAIL $1"; FAIL=1; fi; }
echo "$STATUS" | grep -q '"version":"0.54.0"'   && check "status: version 0.54.0" ok || check "status: version 0.54.0" no
echo "$STATUS" | grep -q '"protocol":138'       && check "status: protocol 138" ok || check "status: protocol 138" no
echo "$STATUS" | grep -q '"gamemode":"freeroam"' && check "status: stock freeroam mode running" ok || check "status: stock freeroam mode running" no
grep -q "kt_vitals.*listening" "$CHK/console.txt" && check "log: kt_vitals listening" ok || check "log: kt_vitals listening" no
grep -q "kt_grant.*grants ON for everyone" "$CHK/console.txt" && check "log: kt_grant ON for everyone" ok || check "log: kt_grant ON for everyone" no
echo "$CAPS" | grep -q '"v":1' && check "companion answers /kt/v1/capabilities" ok || check "companion answers /kt/v1/capabilities" no
grep -qi "lua error\|stack traceback\|attempt to" "$CHK/console.txt" && check "log: no Lua errors" no || check "log: no Lua errors" ok
grep -E "kt_vitals|kt_grant|freeroam" "$CHK/console.txt" | head -6
cp "$CHK/console.txt" "$PKG/selfcheck-console.txt"; rm -rf "$CHK"

cat > "$PKG/README-TEST.txt" <<TXT
KCD2Trainer-V2 - pakiet testowy dla KCD:MP 0.54.0 (protocol 138)
Procedura krok po kroku: docs/MP_REAL_TEST_REPORT.md (repozytorium). Skrot:
 1. server\\start-server.cmd  (serwer na 127.0.0.1:$GAME_PORT, companion na 127.0.0.1:$COMPANION_PORT)
 2. KcdMp_launcher.exe -> Direct connect -> 127.0.0.1:$GAME_PORT
 3. gdy gra jest w swiecie: trainer\\KCD2Trainer-V2.exe, INSERT -> Multiplayer
Sumy kontrolne: SHA256SUMS.txt. Serwer: $VERSION_LINE
TXT
(cd "$PKG" && find . -type f \( -path './trainer/*' -o -path './server/gamemodes/*' -o -name 'server.toml' -o -name 'README-TEST.txt' \) \
   -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS.txt)
echo "package: $PKG"
[ $FAIL -eq 0 ] && echo "headless check: OK" || echo "headless check: FAILED"
exit $FAIL
