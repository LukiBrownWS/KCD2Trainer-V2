#!/usr/bin/env bash
# Link check for the layer libraries (docs/ARCHITECTURE.md): asks CMake for the target graph of a
# configured build directory and fails when a layer links, directly or through another library, a
# layer above it. A (kt_core) and B (kt_ui_model, kt_v2_render) must never reach the Lua provider
# (kt_lua), the native game providers (kt_providers), KCD:MP/the companion (kt_mp) or WinHTTP.
#
#   scripts/check_targets.sh <build-dir>
set -euo pipefail
dir=${1:?usage: check_targets.sh <build-dir>}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
(cd "$dir" && cmake --graphviz="$work/targets.dot" . >/dev/null)

# Edges as "from to", from the comments CMake writes after each edge: "node0" -> "node1"  // a -> b
sed -n 's|.*// *\([^ ]*\) *-> *\([^ ]*\).*|\1 \2|p' "$work/targets.dot" | sort -u >"$work/edges"

reach() {  # every target $1 links, transitively
    local seen=" $1 " queue=("$1") t n
    while [ ${#queue[@]} -gt 0 ]; do
        t=${queue[0]}
        queue=("${queue[@]:1}")
        while read -r n; do
            case "$seen" in *" $n "*) continue ;; esac
            seen="$seen$n "
            queue+=("$n")
            echo "$n"
        done < <(awk -v t="$t" '$1 == t { print $2 }' "$work/edges")
    done
}

status=0
check() {  # target, forbidden targets...
    local target=$1
    shift
    if ! grep -q "^$target " "$work/edges" && ! grep -q " $target\$" "$work/edges"; then
        echo "check_targets: $target is not in the build graph" >&2
        status=1
        return
    fi
    local links
    links=$(reach "$target" | sort -u | tr '\n' ' ')
    for bad in "$@"; do
        case " $links " in *" $bad "*)
            echo "check_targets: $target links $bad (links: $links)" >&2
            status=1 ;;
        esac
    done
    echo "  $target -> ${links:-(nothing)}"
}

upper="kt_ui_model kt_v2_render kt_providers kt_lua kt_mp kt_app winhttp bcrypt"
echo "check_targets: link lists ($dir)"
check kt_core $upper
check kt_ui_model kt_v2_render kt_providers kt_lua kt_mp kt_app winhttp bcrypt
if grep -q ' kt_v2_render$\|^kt_v2_render ' "$work/edges"; then
    check kt_v2_render kt_providers kt_lua kt_mp kt_app winhttp bcrypt
fi
check kt_providers kt_ui_model kt_v2_render kt_lua kt_mp kt_app winhttp bcrypt
check kt_lua kt_ui_model kt_v2_render kt_mp kt_app winhttp bcrypt
check kt_mp kt_ui_model kt_v2_render kt_providers kt_lua kt_app
[ $status -eq 0 ] && echo "check_targets: OK"
exit $status
