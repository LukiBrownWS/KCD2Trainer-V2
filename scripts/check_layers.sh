#!/usr/bin/env bash
# Layer check (docs/ARCHITECTURE.md): every `#include "..."` in src/ may point only to the same layer or
# one it is allowed to depend on. Known violations still being removed are listed, one per line
# ("from-file -> included-file"), in scripts/layer_exceptions.txt; that list may only shrink: a new
# violation fails, and so does a listed one that no longer exists.
#
#   A core       src/core, src/config, src/features, src/contracts
#   B ui         src/render (menu, panels, overlay, renderer host), the item browser's view models
#   C providers  native game data: src/engine (PE/AOB/RTTI/gEnv/tick hook), src/pak, the item catalogue
#   D lua        the optional Lua provider: script channel and everything that runs client Lua
#   E mp         KCD:MP integration: src/net, src/data (session, status, companion)
#   Z app        composition: src/dll, src/loader, src/injector, src/tools - may use everything
set -euo pipefail
cd "$(dirname "$0")/.."

layer_of() {
    local f=$1
    case "$f" in
        src/dll/*|src/loader/*|src/injector/*|src/tools/*) echo Z ;;
        src/core/*|src/config/*|src/features/*|src/contracts/*) echo A ;;
        src/net/*|src/data/*) echo E ;;
        src/engine/script_channel.hpp|src/engine/player_state*|src/engine/player_features*|src/engine/buffs*) echo D ;;
        src/engine/sp_*|src/engine/esp_scan*|src/engine/game_engine*) echo D ;;
        src/engine/*|src/pak/*) echo C ;;
        src/items/item_browser_model*|src/items/item_grant_form*|src/items/inventory_view*) echo B ;;
        src/items/*) echo C ;;
        src/render/*) echo B ;;
        *) echo "?" ;;
    esac
}

allowed() {  # from-layer to-layer
    case "$1$2" in
        Z?|AA|BA|BB|CA|CC|DA|DC|DD|EA|EE) return 0 ;;
        *) return 1 ;;
    esac
}

exceptions=scripts/layer_exceptions.txt
found=$(mktemp)
trap 'rm -f "$found"' EXIT
status=0
while IFS= read -r file; do
    from=$(layer_of "$file")
    if [ "$from" = "?" ]; then
        echo "check_layers: $file has no layer - add it to scripts/check_layers.sh" >&2
        status=1
        continue
    fi
    while IFS= read -r inc; do
        [ -f "src/$inc" ] || continue  # third-party (stb_image.h, imgui) or system
        to=$(layer_of "src/$inc")
        allowed "$from" "$to" || echo "$file -> src/$inc" >>"$found"
    done < <(sed -n 's/^[[:space:]]*#[[:space:]]*include[[:space:]]*"\([^"]*\)".*/\1/p' "$file")
done < <(find src -type f \( -name '*.cpp' -o -name '*.hpp' \) | sort)

sort -u -o "$found" "$found"
listed=$(mktemp)
trap 'rm -f "$found" "$listed"' EXIT
grep -v '^[[:space:]]*\(#\|$\)' "$exceptions" | sort -u >"$listed" || true

# The list may only shrink: lower this cap whenever an exception is removed, never raise it.
max_exceptions=10
count=$(wc -l <"$listed" | tr -d ' ')
if [ "$count" -gt "$max_exceptions" ]; then
    echo "check_layers: $exceptions has $count entries, more than the $max_exceptions allowed - fix the include instead" >&2
    status=1
fi

new=$(comm -23 "$found" "$listed")
stale=$(comm -13 "$found" "$listed")
if [ -n "$new" ]; then
    echo "check_layers: include across layers (see docs/ARCHITECTURE.md):" >&2
    echo "$new" | sed 's/^/  /' >&2
    status=1
fi
if [ -n "$stale" ]; then
    echo "check_layers: fixed - remove from $exceptions:" >&2
    echo "$stale" | sed 's/^/  /' >&2
    status=1
fi
if [ $status -eq 0 ]; then
    echo "check_layers: OK ($(wc -l <"$listed" | tr -d ' ') known exception(s) left)"
fi
exit $status
