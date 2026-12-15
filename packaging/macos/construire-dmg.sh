#!/usr/bin/env bash
# Construit un bundle macOS .app et une image disque .dmg pour HEXAL
# Signe et notarise uniquement si HEXAL_APPLE_SIGN_ID est défini.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
VER="$(tr -d '[:space:]' < "${ROOT_DIR}/VERSION")"
ARCH="$(uname -m)"
STAGE="${ROOT_DIR}/build/dmg_stage"
APP="${STAGE}/HEXAL.app"
OUT_DMG="${ROOT_DIR}/dist/HEXAL-${VER}-macos-${ARCH}.dmg"

rm -rf "${STAGE}"
mkdir -p "${APP}/Contents/MacOS" "${APP}/Contents/Resources" "${ROOT_DIR}/dist"

cp -f "${ROOT_DIR}/build/hexal" "${APP}/Contents/MacOS/hexal"
chmod 755 "${APP}/Contents/MacOS/hexal"
[ -f "${ROOT_DIR}/build/libhexal_qt6.dylib" ] && cp -f "${ROOT_DIR}/build/libhexal_qt6.dylib" "${APP}/Contents/MacOS/"
[ -f "${ROOT_DIR}/build/libhexal_3d.dylib" ]  && cp -f "${ROOT_DIR}/build/libhexal_3d.dylib"  "${APP}/Contents/MacOS/"
cp -rf "${ROOT_DIR}/docs" "${ROOT_DIR}/exemples" "${ROOT_DIR}/applications" "${APP}/Contents/Resources/"
[ -f "${ROOT_DIR}/HEXAL_AI_CONTEXT.md" ] && cp -f "${ROOT_DIR}/HEXAL_AI_CONTEXT.md" "${APP}/Contents/Resources/"
[ -f "${ROOT_DIR}/AGENTS.md" ] && cp -f "${ROOT_DIR}/AGENTS.md" "${APP}/Contents/Resources/"

cat > "${APP}/Contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleName</key><string>HEXAL</string>
  <key>CFBundleIdentifier</key><string>dev.hexal.ecosystem</string>
  <key>CFBundleVersion</key><string>${VER}</string>
  <key>CFBundleShortVersionString</key><string>${VER}</string>
  <key>CFBundleExecutable</key><string>hexal</string>
</dict></plist>
EOF

if [ -n "${HEXAL_APPLE_SIGN_ID:-}" ]; then
  codesign --deep --force --options runtime --sign "${HEXAL_APPLE_SIGN_ID}" "${APP}"
fi

hdiutil create -volname "HEXAL ${VER}" -srcfolder "${STAGE}" -ov -format UDZO "${OUT_DMG}"
shasum -a 256 "${OUT_DMG}" > "${OUT_DMG}.sha256"
echo "Image DMG générée : ${OUT_DMG}"
