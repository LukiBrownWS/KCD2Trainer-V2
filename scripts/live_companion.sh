#!/usr/bin/env bash
# Runs the native live tests against a real, private KcdMp.Server with the companion installed.
# Usage: ./scripts/live_companion.sh <build dir> <KcdMp server folder (server/windows of the SDK)> [code|address]
#   code: the virtual player types /kt_link (compatibility path of older trainers).
#   address (default): NO chat command - the virtual player is linked by its IP address (127.0.0.1), is not an
#   admin, and the shipped grant settings (enabled, who = "everyone", allow_address_link) apply.
# The server folder is copied; the original is not touched. Nothing is registered with the master list.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$(cd "$1" && pwd)"
MODE="${3:-address}"
RUN="$BUILD/live-server"
PORT=7793 VPORT=27893
rm -rf "$RUN"; mkdir -p "$RUN"
cp -r "$2"/. "$RUN"/
mkdir -p "$RUN/gamemodes"
cp "$ROOT"/kcdmp-companion/kt_vitals/kt_vitals.lua "$ROOT"/kcdmp-companion/kt_vitals/kt_grant.lua "$RUN/gamemodes/"
cp "$ROOT/tests/integration/live_gamemode.lua" "$RUN/gamemodes/"
echo "return \"$MODE\"" > "$RUN/gamemodes/live_mode.lua"
# allow_unverified/deny_categories: the private test server has no item catalogue (tables export)
if [ "$MODE" = address ]; then
  GRANT='enabled = true, who = "everyone", allow_address_link = true, allow_unverified = true, deny_categories = {}'
  WAIT="linked: by address only"
  ENV="KT_LIVE_ADDRESS_LINK=1"
  # tests that must run and pass in this mode: without --require a skipped one would go unnoticed
  REQUIRE="live_kcdmp_status_endpoint_parses_when_requested live_address_linked_ordinary_player_grant_when_requested"
else
  GRANT='enabled = true, who = "everyone", allow_unverified = true, deny_categories = {}'
  WAIT="virtual player linked"
  ENV="KT_LIVE_LINK_CODE=7KTTEST234"
  REQUIRE="live_kcdmp_status_endpoint_parses_when_requested live_poller_end_to_end_when_requested
           live_item_grant_service_against_a_real_companion_when_requested
           live_linked_player_vitals_and_confirmed_grant_when_requested"
fi
cat > "$RUN/gamemodes/kt_settings.lua" <<CFG
return { port = $VPORT, bind = "127.0.0.1", rate_per_second = 50, burst = 100,
         grant = { $GRANT } }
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
for _ in $(seq 1 60); do grep -q "$WAIT" "$RUN/console.txt" 2>/dev/null && break; sleep 0.5; done
grep -E "kt_vitals|kt_grant|\[live\]" "$RUN/console.txt"
env KT_LIVE_KCDMP_STATUS=127.0.0.1:$PORT KT_LIVE_KTVITALS_PORT=$VPORT $ENV "$BUILD/kt_v2_native_tests.exe" \
    $(printf -- '--require %s ' $REQUIRE) | grep -E "^  live|FAIL|^\[PASS\] live_| tests: "
CODE=${PIPESTATUS[0]}
grep -E "\[kt_grant\]|\[live\] to player|serve error" "$RUN/console.txt"
# only our own copy of the server
powershell.exe -NoProfile -Command "Get-Process KcdMp.Server -ErrorAction SilentlyContinue | Where-Object { \$_.Path -like '*live-server*' } | Stop-Process"
exit $CODE
