#!/bin/bash
# Make the disk image to share: AU, VST3 and AAX, signed and notarized by Apple.
#
#   ./release.sh --login     once: save the Apple notarization login in the keychain
#   ./release.sh             sign, make the disk image, notarize it, check it
#   ./release.sh --no-notarize   everything except sending it to Apple
#
# Run ./build.sh first. The AAX is signed by ./sign-aax.sh (iLok key plugged in).
# Override with environment variables: SIGN_ID, TEAM_ID, NOTARY_PROFILE, BUILD.
set -euo pipefail
cd "$(dirname "$0")"

NAME="DeepFilter Denoise"
SIGN_ID="${SIGN_ID:-Developer ID Application: Keith Tunney (AXQ6DQD7GY)}"
TEAM_ID="${TEAM_ID:-AXQ6DQD7GY}"
PROFILE="${NOTARY_PROFILE:-deepfilter-notary}"
export BUILD="${BUILD:-$HOME/Library/Caches/deepfilter-denoise-build}"
ART="$BUILD/DeepFilterDenoise_artefacts/Release"
OUT="$BUILD/release"
MIN_MACOS=11.0

die() { echo "Error: $*" >&2; exit 1; }

NOTARIZE=1
case "${1:-}" in
  "") ;;
  --no-notarize) NOTARIZE=0 ;;
  --login)
    [ -t 0 ] || die "run --login in a Terminal window, so it can ask for the password"
    printf 'Apple ID email of your developer account: '
    read -r APPLE_ID
    # notarytool asks for the app-specific password itself, checks it and keeps it in the keychain
    exec xcrun notarytool store-credentials "$PROFILE" --apple-id "$APPLE_ID" --team-id "$TEAM_ID" ;;
  -h|--help) sed -n '2,9s/^# \{0,1\}//p' "$0"; exit 0 ;;
  *) die "unknown option: $1 (try --help)" ;;
esac

if [ "$NOTARIZE" = 1 ]; then
  xcrun notarytool history --keychain-profile "$PROFILE" >/dev/null 2>&1 \
    || die "no working Apple notarization login: run ./release.sh --login (or check the internet connection)"
fi
# the disk image names the exact source it was built from (the licence asks for it), so that has to be on GitHub
[ -z "$(git status --porcelain)" ] || die "commit your changes first"
COMMIT="$(git rev-parse HEAD)"
git fetch -q origin && git merge-base --is-ancestor "$COMMIT" origin/main || die "push to GitHub first"
SOURCE_URL="https://github.com/katfish61/deepfilter-plugin/tree/$COMMIT"
VERSION="$(defaults read "$ART/AU/$NAME.component/Contents/Info" CFBundleShortVersionString)" || die "run ./build.sh first"

echo "== Signing the AAX"
./sign-aax.sh

STAGE="$OUT/stage"
rm -rf "$STAGE"
mkdir -p "$STAGE"
ditto "$ART/AU/$NAME.component"               "$STAGE/$NAME.component"
ditto "$ART/VST3/$NAME.vst3"                  "$STAGE/$NAME.vst3"
ditto "$BUILD/aax-signed/$NAME.aaxplugin"     "$STAGE/$NAME.aaxplugin"

echo "== Signing the AU and VST3"
for p in "$STAGE/$NAME.component" "$STAGE/$NAME.vst3"; do
  codesign --force --options runtime --timestamp --sign "$SIGN_ID" "$p"
done

echo "== Checking all three"
for p in "$STAGE/$NAME".*; do
  codesign --verify --strict --all-architectures "$p" || die "bad signature: $p"
  INFO="$(codesign -dvv "$p" 2>&1)"
  grep -q "flags=.*runtime" <<<"$INFO" || die "no hardened runtime: $p"
  grep -q "^Timestamp="     <<<"$INFO" || die "no secure timestamp: $p"
  for a in arm64 x86_64; do
    v="$(otool -arch "$a" -l "$p/Contents/MacOS/$NAME" | awk '/LC_BUILD_VERSION/{b=1} /LC_VERSION_MIN_MACOSX/{m=1} b&&$1=="minos"{print $2;exit} m&&$1=="version"{print $2;exit}')"
    [ "$v" = "$MIN_MACOS" ] || die "$a needs macOS '$v', expected $MIN_MACOS: $p"
  done
  echo "ok: ${p##*/}"
done

cat > "$STAGE/Install.txt" <<TXT
DeepFilter Denoise $VERSION
Speech noise reduction for macOS $MIN_MACOS or later, Apple silicon and Intel.

Quit your audio app, then copy the version you need into its folder. In Finder, choose Go > Go to Folder
and paste the path.

Pro Tools (AAX):    DeepFilter Denoise.aaxplugin
                    /Library/Application Support/Avid/Audio/Plug-Ins
Logic etc. (AU):    DeepFilter Denoise.component
                    /Library/Audio/Plug-Ins/Components
Other apps (VST3):  DeepFilter Denoise.vst3
                    /Library/Audio/Plug-Ins/VST3

macOS may ask for your password. Then open your audio app again.

This is free software under the GNU Affero General Public License, version 3 (see Licence.txt), with no warranty.
You may use, share and change it under those terms. Source code for this version:
$SOURCE_URL
TXT
cp LICENSE "$STAGE/Licence.txt"
{ echo "DeepFilter Denoise uses DeepFilterNet by Hendrik Schroeter and contributors (MIT licence, below)"
  echo "and the JUCE framework (juce.com, AGPLv3), with Avid's AAX SDK and Steinberg's VST 3 SDK (GPLv3)."
  echo "The Rust libraries it uses are listed in rust/dfwrap/Cargo.lock in the source."; echo; cat third_party/DeepFilterNet/LICENSE-MIT; } > "$STAGE/Third-party notices.txt"

DMG="$OUT/DeepFilter-Denoise-$VERSION.dmg"
echo "== Making $DMG"
rm -f "$DMG"
hdiutil create -quiet -volname "$NAME $VERSION" -srcfolder "$STAGE" -fs HFS+ -format UDZO "$DMG"
codesign --force --timestamp --sign "$SIGN_ID" "$DMG"
codesign --verify --strict "$DMG"
[ "$NOTARIZE" = 1 ] || { echo "Not notarized (--no-notarize): $DMG"; exit 0; }

echo "== Notarizing (Apple usually takes a few minutes)"
LOG="$OUT/notary.json"
xcrun notarytool submit "$DMG" --keychain-profile "$PROFILE" --wait --timeout 30m --output-format json > "$LOG" || true
cat "$LOG"; echo
ID="$(plutil -extract id raw -o - "$LOG" 2>/dev/null || true)"
if [ "$(plutil -extract status raw -o - "$LOG" 2>/dev/null || true)" != "Accepted" ]; then
  [ -z "$ID" ] || xcrun notarytool log "$ID" --keychain-profile "$PROFILE" || true
  die "Apple hasn't accepted it (see above)"
fi
xcrun stapler staple "$DMG"
xcrun stapler validate "$DMG"
spctl --assess --type open --context context:primary-signature --verbose=2 "$DMG"
echo "Ready to share: $DMG"
