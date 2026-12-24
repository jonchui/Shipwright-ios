#!/bin/bash
# Make a double-clickable "Ship of Harkinian.app" on this Mac from the oracle build.
# Run scripts/build-oracle.sh and scripts/extract-oot-o2r.sh first.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SRC="$ROOT/oracle/build-cmake"
APP="/Applications/Ship of Harkinian.app"
HOME_DATA="$HOME/Library/Application Support/com.shipofharkinian.soh"

[[ -x "$SRC/soh/soh-macos" ]] || { echo "FATAL: no soh-macos — run scripts/build-oracle.sh" >&2; exit 1; }
[[ -f "$ROOT/oracle/shiphome/oot.o2r" ]] || { echo "FATAL: no oot.o2r — run scripts/extract-oot-o2r.sh" >&2; exit 1; }

# A running copy keeps its files busy: quit it before replacing the bundle.
if pgrep -f "$APP/Contents/MacOS/soh" >/dev/null; then
    echo "quitting the running Ship of Harkinian..."
    pkill -f "$APP/Contents/MacOS/soh" || true
    sleep 2
fi

rm -rf "$APP"
[[ ! -e "$APP" ]] || { echo "FATAL: could not remove $APP" >&2; exit 1; }
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources" "$HOME_DATA/Save"

cp "$SRC/soh/soh-macos" "$APP/Contents/MacOS/soh"
chmod +x "$APP/Contents/MacOS/soh"
cp "$SRC/macosx/Info.plist" "$APP/Contents/Info.plist"
cp "$SRC/macosx/soh.icns" "$APP/Contents/Resources/soh.icns"
cp "$SRC/soh/soh.o2r" "$ROOT/oracle/shiphome/oot.o2r" "$SRC/gamecontrollerdb.txt" "$APP/Contents/Resources/"
# The game refuses to start without the extractor's assets/ tree beside the binary.
cp -R "$SRC/soh/assets" "$APP/Contents/Resources/assets"
printf 'APPL????' > "$APP/Contents/PkgInfo"

# The Info.plist ships SHIP_HOME with a literal "~", which the game does not expand on launch
# from Finder: point it at the real folder. Saves and mods live here.
plutil -replace LSEnvironment.SHIP_HOME -string "$HOME_DATA" "$APP/Contents/Info.plist"

cp "$SRC/soh/soh.o2r" "$ROOT/oracle/shiphome/oot.o2r" "$SRC/gamecontrollerdb.txt" "$HOME_DATA/"
if [ -f "$SRC/soh/Save/global.sav" ] && [ ! -f "$HOME_DATA/Save/global.sav" ]; then
    cp "$SRC/soh/Save/global.sav" "$HOME_DATA/Save/"
fi
if [ -f "$SRC/soh/shipofharkinian.json" ] && [ ! -f "$HOME_DATA/shipofharkinian.json" ]; then
    cp "$SRC/soh/shipofharkinian.json" "$HOME_DATA/"
fi

codesign --force --deep --sign - "$APP"
echo "built: $APP (launch: open \"$APP\")"
