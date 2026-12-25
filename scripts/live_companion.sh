#!/usr/bin/env bash
# Runs the native live tests against a real, private KcdMp.Server with the companion installed.
# Usage: ./scripts/live_companion.sh <build dir> <KcdMp server folder (server/windows of the SDK)> [code|address|shipped] [items.json]
#   code: the virtual player types /kt_link (compatibility path of older trainers).
#   address (default): NO chat command - the virtual player is linked by its IP address (127.0.0.1), is not an
#   admin, and the shipped grant settings (enabled, who = "everyone", allow_address_link) apply.
#   shipped: the operator's package as it ships (kt_settings.lua, only port and bind changed) with the game's item
#   catalogue: [items.json], or KT_LIVE_ITEMS - data/combat/items.json as tools/KcdMp.ExportTables.exe writes it
#   (scripts/prepare_054_test_package.sh leaves one in <build>/pkg-054/server/data/combat).
# The server folder is copied; the original is not touched. Nothing is registered with the master list.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$(cd "$1" && pwd)"
MODE="${3:-address}"
ITEMS="${4:-${KT_LIVE_ITEMS:-}}"
case "$MODE" in
  code|address) ;;
  shipped) [ -s "$ITEMS" ] || { echo "live_companion: shipped mode needs the item catalogue (items.json)"; exit 2; } ;;
  *) echo "live_companion: unknown mode $MODE"; exit 2 ;;
esac
RUN="$BUILD/live-server"
PORT=7793 VPORT=27893
rm -rf "$RUN"; mkdir -p "$RUN"
cp -r "$2"/. "$RUN"/
mkdir -p "$RUN/gamemodes"
cp "$ROOT"/kcdmp-companion/kt_vitals/kt_vitals.lua "$ROOT"/kcdmp-companion/kt_vitals/kt_grant.lua "$RUN/gamemodes/"
cp "$ROOT/tests/integration/live_gamemode.lua" "$RUN/gamemodes/"
PLAYER_MODE=address; [ "$MODE" = code ] && PLAYER_MODE=code
echo "return \"$PLAYER_MODE\"" > "$RUN/gamemodes/live_mode.lua"
# allow_unverified/deny_categories: the private test server has no item catalogue (tables export)
if [ "$MODE" = address ]; then
  GRANT='enabled = true, who = "everyone", allow_address_link = true, allow_unverified = true, deny_categories = {}'
  WAIT="linked: by address only"
  ENV="KT_LIVE_ADDRESS_LINK=1"
  # tests that must run and pass in this mode: without --require a skipped one would go unnoticed
  REQUIRE="live_kcdmp_status_endpoint_parses_when_requested live_address_linked_ordinary_player_grant_when_requested"
elif [ "$MODE" = shipped ]; then
  WAIT="linked: by address only"
  ENV="KT_LIVE_SHIPPED_POLICY=1"
  REQUIRE="live_kcdmp_status_endpoint_parses_when_requested live_shipped_policy_and_catalogue_when_requested"
else
  GRANT='enabled = true, who = "everyone", allow_unverified = true, deny_categories = {}'
  WAIT="virtual player linked"
  ENV="KT_LIVE_LINK_CODE=7KTTEST234"
  REQUIRE="live_kcdmp_status_endpoint_parses_when_requested live_poller_end_to_end_when_requested
           live_item_grant_service_against_a_real_companion_when_requested
           live_linked_player_vitals_and_confirmed_grant_when_requested"
fi
TABLES=""
if [ "$MODE" = shipped ]; then
  sed -e "s/port = 27880/port = $VPORT/" -e 's/bind = "0.0.0.0"/bind = "127.0.0.1"/' \
      "$ROOT/kcdmp-companion/kt_vitals/kt_settings.lua" > "$RUN/gamemodes/kt_settings.lua"
  mkdir -p "$RUN/data/combat"; cp "$ITEMS" "$RUN/data/combat/items.json"
  TABLES='tables = "data/combat/items.json"'
else
cat > "$RUN/gamemodes/kt_settings.lua" <<CFG
return { port = $VPORT, bind = "127.0.0.1", rate_per_second = 50, burst = 100,
         grant = { $GRANT } }
CFG
fi
cat > "$RUN/server.toml" <<CFG
[server]
name = "kt live test"
port = $PORT
http_status = true
log_file = "live.log"
[gamemode]
script = "gamemodes/live_gamemode.lua"
[combat]
$TABLES
[master]
url = ""
CFG
(cd "$RUN" && exec ./KcdMp.Server.exe > console.txt 2>&1) &
for _ in $(seq 1 60); do grep -q "$WAIT" "$RUN/console.txt" 2>/dev/null && break; sleep 0.5; done
grep -E "kt_vitals|kt_grant|\[live\]" "$RUN/console.txt"
env KT_LIVE_KCDMP_STATUS=127.0.0.1:$PORT KT_LIVE_KTVITALS_PORT=$VPORT $ENV "$BUILD/kt_v2_native_tests.exe" \
    $(printf -- '--require %s ' $REQUIRE) | grep -E "^  live|FAIL|^\[PASS\] live_| tests: "
CODE=${PIPESTATUS[0]}
grep -E "\[kt_grant\]|\[live\] to player|serve error" "$RUN/console.txt"
# only our own copy of the server
powershell.exe -NoProfile -Command "Get-Process KcdMp.Server -ErrorAction SilentlyContinue | Where-Object { \$_.Path -like '*live-server*' } | Stop-Process"
exit $CODE
