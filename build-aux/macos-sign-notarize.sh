#!/bin/bash
# Re-sign a CI-built plugin pkg with Developer ID, notarize, staple, verify.
# Runs on the signing Mac. Holds no secrets: the keychain password is read
# from a file, the notary API key from its .p8 path, and nothing is echoed.
#
# usage: macos-sign-notarize.sh <unsigned.pkg> <outdir>
# env:   SIGN_KEYCHAIN       keychain holding the Developer ID identities
#        SIGN_KEYCHAIN_PWFILE file containing that keychain's password
#        APP_IDENTITY        "Developer ID Application: NAME (TEAMID)"
#        INSTALLER_IDENTITY  "Developer ID Installer: NAME (TEAMID)"
#        NOTARY_KEY_ID / NOTARY_ISSUER / NOTARY_P8   App Store Connect API key
#        PKG_ID              component package identifier (bundle id)
#        DRY_RUN=1           ad-hoc sign, unsigned pkg, no notarization (checks the
#                            unpack/rebuild steps before certificates exist)
set -euo pipefail
IN="$1"; OUT="$2"
DRY_RUN="${DRY_RUN:-0}"
: "${PKG_ID:?}"
if [ "$DRY_RUN" != 1 ]; then
  : "${SIGN_KEYCHAIN:?}" "${SIGN_KEYCHAIN_PWFILE:?}" "${APP_IDENTITY:?}" "${INSTALLER_IDENTITY:?}"
  : "${NOTARY_KEY_ID:?}" "${NOTARY_ISSUER:?}" "${NOTARY_P8:?}"
fi

NAME=$(basename "$IN" .pkg)
WORK=$(mktemp -d "${TMPDIR:-/tmp}/sign.XXXXXX")
trap 'rm -rf "$WORK"' EXIT
mkdir -p "$OUT"

[ "$DRY_RUN" = 1 ] || security unlock-keychain -p "$(cat "$SIGN_KEYCHAIN_PWFILE")" "$SIGN_KEYCHAIN"

# 1. unpack the CI pkg
pkgutil --expand-full "$IN" "$WORK/x"
COMP=$(find "$WORK/x" -maxdepth 1 -name '*.pkg' -type d | head -1)
ROOT="$WORK/root"
mkdir -p "$ROOT"
ditto "$COMP/Payload" "$ROOT"
PLUGIN=$(find "$ROOT" -name '*.plugin' -type d -maxdepth 6 | head -1)
VERSION=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleShortVersionString' "$PLUGIN/Contents/Info.plist")

# 2. sign the plugin bundle (hardened runtime, secure timestamp)
if [ "$DRY_RUN" = 1 ]; then
  codesign --force --sign - --options runtime "$PLUGIN"
else
  codesign --force --keychain "$SIGN_KEYCHAIN" --sign "$APP_IDENTITY" \
    --options runtime --timestamp "$PLUGIN"
fi
codesign --verify --deep --strict --verbose=2 "$PLUGIN"

# 3. rebuild component + product pkg, signed with Developer ID Installer
pkgbuild --identifier "$PKG_ID" --version "$VERSION" --root "$ROOT" "$WORK/component.pkg"
sed -E "s|<pkg-ref id=\"[^\"]*\"|<pkg-ref id=\"$PKG_ID\"|g; s|#[^<]*\.pkg</pkg-ref>|#component.pkg</pkg-ref>|" \
  "$WORK/x/Distribution" > "$WORK/Distribution"
if [ "$DRY_RUN" = 1 ]; then
  productbuild --distribution "$WORK/Distribution" --package-path "$WORK" "$OUT/$NAME.pkg"
  pkgutil --expand "$OUT/$NAME.pkg" "$WORK/check"
  grep -o 'identifier="[^"]*"' "$WORK/check/component.pkg/PackageInfo"
  grep -o '<pkg-ref id="[^"]*"' "$WORK/check/Distribution" | sort -u
  echo "DRY_RUN: stopping before notarization"
  exit 0
fi
productbuild --distribution "$WORK/Distribution" --package-path "$WORK" \
  --keychain "$SIGN_KEYCHAIN" --sign "$INSTALLER_IDENTITY" --timestamp "$OUT/$NAME.pkg"
pkgutil --check-signature "$OUT/$NAME.pkg"

# 4. notarize (waits for the verdict), staple, verify
xcrun notarytool submit "$OUT/$NAME.pkg" --key "$NOTARY_P8" --key-id "$NOTARY_KEY_ID" \
  --issuer "$NOTARY_ISSUER" --wait --output-format json | tee "$OUT/$NAME.notary.json"
xcrun stapler staple "$OUT/$NAME.pkg"
xcrun stapler validate "$OUT/$NAME.pkg"
spctl --assess --type install --verbose=4 "$OUT/$NAME.pkg"

# 5. keep the signed bundle too (zip for notarization of the bare bundle if needed)
ditto -c -k --keepParent "$PLUGIN" "$OUT/$NAME-plugin.zip"
shasum -a 256 "$OUT/$NAME.pkg" "$OUT/$NAME-plugin.zip"
