#!/usr/bin/env bash
# Builds the server operator's package: <out>/kcdmp-companion-kt_vitals-<version>.zip with the Lua
# files, README, CHANGELOG, the host example and SHA256SUMS.txt. Usage: scripts/package_companion.sh [out_dir]
set -euo pipefail
cd "$(dirname "$0")/.."
OUT="${1:-build}"
VERSION="$(grep -o 'VERSION = "[0-9.]*"' kcdmp-companion/kt_vitals/kt_vitals.lua | head -1 | grep -o '[0-9.]*')"
NAME="kcdmp-companion-kt_vitals-${VERSION}"
STAGE="$OUT/$NAME"
rm -rf "$STAGE" "$OUT/$NAME.zip"
mkdir -p "$STAGE"
for f in kt_vitals.lua kt_grant.lua kt_settings.lua kt_host_example.lua kt_freeroam.lua README.md CHANGELOG.md; do
  cp "kcdmp-companion/kt_vitals/$f" "$STAGE/"
done
( cd "$STAGE" && sha256sum kt_vitals.lua kt_grant.lua kt_settings.lua kt_host_example.lua kt_freeroam.lua README.md CHANGELOG.md > SHA256SUMS.txt )
# Windows' own bsdtar writes zip archives (-a picks the format from the .zip suffix).
TAR=/c/Windows/System32/tar.exe
( cd "$OUT" && "$TAR" -a -c -f "$NAME.zip" "$NAME" )
echo "package: $OUT/$NAME.zip"
sha256sum "$OUT/$NAME.zip"
