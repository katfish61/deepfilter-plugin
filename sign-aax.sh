#!/bin/bash
# Sign the AAX with PACE's wraptool, so regular Pro Tools loads it (signing only: no copy protection).
#
#   ./sign-aax.sh --login              once: save the iLok password in the keychain (wraptool's own entry)
#   ./sign-aax.sh --guid <GUID>        sign; the wrap config GUID from PACE Central is remembered for next time
#   ./sign-aax.sh                      sign again after a rebuild
#   ./sign-aax.sh --install            sign, then put it in the Pro Tools plug-ins folder (quit Pro Tools first)
#
# Needs the Fusion tools and an iLok key with the PACE signing licence plugged in.
# Override with environment variables: PACE_ACCOUNT, SIGN_ID, BUILD.
set -euo pipefail
cd "$(dirname "$0")"

NAME="DeepFilter Denoise.aaxplugin"
ACCOUNT="${PACE_ACCOUNT:-katfish}"
SIGN_ID="${SIGN_ID:-Developer ID Application: Keith Tunney (AXQ6DQD7GY)}"
BUILD="${BUILD:-$HOME/Library/Caches/deepfilter-denoise-build}"
WRAPTOOL="/Applications/PACEAntiPiracy/Eden/Fusion/Current/bin/wraptool"
PLUGINS="/Library/Application Support/Avid/Audio/Plug-Ins"
GUID_FILE=".pace-wcguid"      # not in git
SRC="$BUILD/aax-unsigned/$NAME"
OUT="$BUILD/aax-signed/$NAME"

die() { echo "Error: $*" >&2; exit 1; }
usage() { sed -n '2,11s/^# \{0,1\}//p' "$0"; }

LOGIN=0 INSTALL=0 GUID=""
while [ $# -gt 0 ]; do
  case "$1" in
    --login)   LOGIN=1 ;;
    --install) INSTALL=1 ;;
    --guid)    [ $# -ge 2 ] || die "--guid needs the GUID after it"; GUID="$2"; shift ;;
    -h|--help) usage; exit 0 ;;
    *)         die "unknown option: $1 (try --help)" ;;
  esac
  shift
done

[ -x "$WRAPTOOL" ] || die "wraptool not found: install the Fusion tools from PACE Central"

if [ "$LOGIN" = 1 ]; then
  [ -t 0 ] || die "run --login in a Terminal window, so it can ask for the password"
  printf 'iLok password for %s (not shown): ' "$ACCOUNT"
  IFS= read -rs PW; echo
  [ -n "$PW" ] || die "no password entered"
  # wraptool only takes the password as an argument; it then keeps it in the keychain
  "$WRAPTOOL" sync --account "$ACCOUNT" --password "$PW" || die "login failed: check the password and account"
  unset PW
  echo "Password saved in the keychain. Now run: ./sign-aax.sh --guid <GUID>"
  exit 0
fi

[ -n "$GUID" ] || { [ -f "$GUID_FILE" ] && GUID="$(tr -d '[:space:]' < "$GUID_FILE")"; } || true
[ -n "$GUID" ] || die "no wrap config GUID yet: ./sign-aax.sh --guid <GUID>  (from PACE Central)"
[[ "$GUID" =~ ^[0-9A-Fa-f]{8}(-[0-9A-Fa-f]{4}){3}-[0-9A-Fa-f]{12}$ ]] || die "that doesn't look like a GUID: $GUID"
[ -d "$SRC" ] || die "no unsigned AAX at $SRC: run ./build.sh first"
security find-identity -v -p codesigning | grep -qF "\"$SIGN_ID\"" || die "certificate not in the keychain: $SIGN_ID"
if [ "$INSTALL" = 1 ] && { pgrep -x "Pro Tools" || pgrep -x "Pro Tools Developer"; } >/dev/null; then
  die "quit Pro Tools first, then run this again"
fi

# sign a fresh copy, so the unsigned build stays as it was (--dsigharden: the hardened runtime Apple wants for notarizing)
rm -rf "$OUT"
mkdir -p "$(dirname "$OUT")"
ditto "$SRC" "$OUT"
"$WRAPTOOL" sign --verbose --dsigharden --account "$ACCOUNT" --signid "$SIGN_ID" --wcguid "$GUID" --in "$OUT" \
  || { rm -rf "$OUT"; die "signing failed (first time? run ./sign-aax.sh --login)"; }

echo "Checking the signatures..."
"$WRAPTOOL" verify --verbose --in "$OUT" || die "PACE signature check failed"
codesign --verify --strict --all-architectures --verbose=2 "$OUT" || die "Apple signature check failed"
echo "$GUID" > "$GUID_FILE"
echo "Signed: $OUT"

if [ "$INSTALL" = 1 ]; then
  if [ -e "$PLUGINS/$NAME" ]; then
    OLD="$BUILD/aax-replaced/$(date +%Y%m%d-%H%M%S)"
    mkdir -p "$OLD"
    mv "$PLUGINS/$NAME" "$OLD/"
    echo "Previous version moved to: $OLD"
  fi
  ditto "$OUT" "$PLUGINS/$NAME"
  "$WRAPTOOL" verify --in "$PLUGINS/$NAME" || die "the installed copy failed the PACE check"
  echo "Installed in the Pro Tools plug-ins folder. Open Pro Tools to use it."
fi
