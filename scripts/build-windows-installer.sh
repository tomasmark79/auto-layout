#!/usr/bin/env bash
set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
APP_VERSION="${APP_VERSION:-$(tr -d '[:space:]' < "$PROJECT_ROOT/VERSION")}"
EXE_PATH="$PROJECT_ROOT/build/builddir-windows-release/auto-layout.exe"
PKG_ROOT="$PROJECT_ROOT/build/package-windows-installer"
STAGE_DIR="$PKG_ROOT/stage"
OUT_FILE="$PROJECT_ROOT/build/AutoLayout-${APP_VERSION}-Setup.exe"

if [[ ! -f "$EXE_PATH" ]]; then
  echo "Error: Windows binary not found at $EXE_PATH" >&2
  echo "Run 'make cross-windows' inside 'nix develop ./nix#windows' first." >&2
  exit 1
fi

rm -rf "$STAGE_DIR"
mkdir -p "$STAGE_DIR/assets"

cp "$EXE_PATH" "$STAGE_DIR/auto-layout.exe"
cp -R "$PROJECT_ROOT/assets/." "$STAGE_DIR/assets/"
rm -f "$STAGE_DIR/assets/index.html"

if [[ -n "${AUTO_LAYOUT_DICT_DIR:-}" && -d "$AUTO_LAYOUT_DICT_DIR" ]]; then
  rm -rf "$STAGE_DIR/assets/dicts"
  mkdir -p "$STAGE_DIR/assets/dicts"
  cp -R "$AUTO_LAYOUT_DICT_DIR/." "$STAGE_DIR/assets/dicts/"
else
  echo "Warning: AUTO_LAYOUT_DICT_DIR is not set; installer will not include full Hunspell dicts." >&2
fi

if ! command -v makensis >/dev/null 2>&1; then
  echo "Error: makensis not found. Enter 'nix develop ./nix#windows' first." >&2
  exit 1
fi

rm -f "$PROJECT_ROOT"/build/AutoLayout-*-Setup.exe

makensis \
  "-DAPP_VERSION=$APP_VERSION" \
  "-DSTAGE_DIR=$STAGE_DIR" \
  "-DOUT_FILE=$OUT_FILE" \
  "$PROJECT_ROOT/packaging/windows/installer.nsi"

echo "Windows installer created: $OUT_FILE"
ls -lh "$OUT_FILE"
