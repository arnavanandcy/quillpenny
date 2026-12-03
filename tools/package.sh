#!/bin/sh
# Builds the portable package of one release for one operating system.
#   tools/package.sh <label> <binary> [output-dir]
# Example: tools/package.sh linux-x86_64 ./quillpenny-server dist
# Writes dist/quillpenny-<version>-<label>.tar.gz (.zip for Windows labels). Checksums are made by the release
# workflow over all packages (docs/RELEASING.md). Needs: sh, tar, and zip (or PowerShell) for Windows labels.
set -eu
[ $# -ge 2 ] || { echo "usage: $0 <label> <binary> [output-dir]" >&2; exit 2; }
label=$1; bin=$2; out=${3:-dist}
cd "$(dirname "$0")/.."
[ -f "$bin" ] || { echo "binary not found: $bin" >&2; exit 1; }
version=$(cat VERSION)
name="quillpenny-$version-$label"
stage="$out/$name"
rm -rf "$stage"
mkdir -p "$stage/data" "$stage/logs" "$stage/models" "$stage/runtime" "$stage/tools"
case "$label" in
  windows*) cp "$bin" "$stage/quillpenny-server.exe"; cp tools/release/START_QUILLPENNY.bat "$stage/" ;;
  macos*)   cp "$bin" "$stage/quillpenny-server"; chmod +x "$stage/quillpenny-server"
            cp tools/release/START_MAC.command "$stage/"; chmod +x "$stage/START_MAC.command" ;;
  *)        cp "$bin" "$stage/quillpenny-server"; chmod +x "$stage/quillpenny-server"
            cp START_LINUX.sh "$stage/"; chmod +x "$stage/START_LINUX.sh" ;;
esac
cp -R web samples docs "$stage/"
rm -f "$stage"/docs/*.png
cp tools/start_ai.ps1 tools/start_ai.sh tools/install_poppler.ps1 tools/install_llama_runtime.ps1 "$stage/tools/"
cp models/README.txt "$stage/models/"; cp runtime/README.txt "$stage/runtime/"
touch "$stage/data/.gitkeep" "$stage/logs/.gitkeep"
cp LICENSE THIRD_PARTY_NOTICES.md README.md CHANGELOG.md SECURITY.md VERSION "$stage/"
commit=$(git rev-parse --short HEAD 2>/dev/null || echo unknown)
printf 'Quillpenny %s (%s)\nbuilt from commit %s on %s\nSee docs/UPGRADING.md before replacing an older installation.\n' \
  "$version" "$label" "$commit" "$(date -u +%Y-%m-%d)" > "$stage/PACKAGE_INFO.txt"
case "$label" in
  windows*) (cd "$out" && rm -f "$name.zip" &&
             if command -v zip >/dev/null 2>&1; then zip -qr "$name.zip" "$name"
             else powershell -NoProfile -Command "Compress-Archive -Path '$name' -DestinationPath '$name.zip' -Force"; fi)
            echo "$out/$name.zip" ;;
  *)        (cd "$out" && tar -czf "$name.tar.gz" "$name"); echo "$out/$name.tar.gz" ;;
esac
rm -rf "$stage"
