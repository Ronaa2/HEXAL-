#!/usr/bin/env bash
# Construit un bundle macOS .app autonome (Qt 6 intégré via macdeployqt), une image .dmg
# et une archive portable .tar.gz pour HEXAL.
# Signe et notarise uniquement si HEXAL_APPLE_SIGN_ID est défini.
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
VER="$(tr -d '[:space:]' < "${ROOT_DIR}/VERSION")"
ARCH="$(uname -m)"
STAGE="${ROOT_DIR}/build/dmg_stage"
QML_SCAN="${ROOT_DIR}/build/macos_qml_scan"
APP="${STAGE}/HEXAL.app"
OUT_DMG="${ROOT_DIR}/dist/HEXAL-${VER}-macos-${ARCH}.dmg"
OUT_TAR="${ROOT_DIR}/dist/HEXAL-${VER}-macos-${ARCH}-portable.tar.gz"

rm -rf "${STAGE}" "${QML_SCAN}"
mkdir -p "${APP}/Contents/MacOS" "${APP}/Contents/Resources" "${APP}/Contents/Frameworks" "${QML_SCAN}" "${ROOT_DIR}/dist"

cp -f "${ROOT_DIR}/build/hexal" "${APP}/Contents/MacOS/hexal"
chmod 755 "${APP}/Contents/MacOS/hexal"
[ -f "${ROOT_DIR}/build/libhexal_qt6.dylib" ] && cp -f "${ROOT_DIR}/build/libhexal_qt6.dylib" "${APP}/Contents/MacOS/"
[ -f "${ROOT_DIR}/build/libhexal_3d.dylib" ]  && cp -f "${ROOT_DIR}/build/libhexal_3d.dylib"  "${APP}/Contents/MacOS/"
cp -rf "${ROOT_DIR}/docs" "${ROOT_DIR}/exemples" "${ROOT_DIR}/applications" "${APP}/Contents/Resources/"
[ -d "${ROOT_DIR}/tests/modules" ] && mkdir -p "${APP}/Contents/Resources/tests" && cp -rf "${ROOT_DIR}/tests/modules" "${APP}/Contents/Resources/tests/"
for f in LICENSE VERSION README.md CHANGELOG.md HEXAL_AI_CONTEXT.md HEXAL_MODULES_AUDIT.md HEXAL_MODULES_REPORT.json AGENTS.md; do
  [ -f "${ROOT_DIR}/${f}" ] && cp -f "${ROOT_DIR}/${f}" "${APP}/Contents/Resources/"
done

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

# Deploy self-contained Qt 6 frameworks, plugins (cocoa, offscreen, sqlite) and QML imports inside HEXAL.app
QT_PREFIX="${QT_PREFIX:-$(brew --prefix qt 2>/dev/null || true)}"
MACDEPLOYQT=""
if [ -n "${QT_PREFIX}" ] && [ -x "${QT_PREFIX}/bin/macdeployqt" ]; then
  MACDEPLOYQT="${QT_PREFIX}/bin/macdeployqt"
elif command -v macdeployqt >/dev/null 2>&1; then
  MACDEPLOYQT="$(command -v macdeployqt)"
fi

if [ -n "${MACDEPLOYQT}" ]; then
  echo "Déploiement autonome Qt 6 via ${MACDEPLOYQT}..."
  cat > "${QML_SCAN}/hexal_qml_manifest.qml" <<'QMLEOF'
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import QtQuick.Window
Window {
    ColumnLayout {
        Label { text: "HEXAL" }
        Button { text: "OK" }
    }
}
QMLEOF
  DEPLOY_ARGS=("${APP}" "-qmldir=${QML_SCAN}")
  [ -f "${APP}/Contents/MacOS/libhexal_qt6.dylib" ] && DEPLOY_ARGS+=("-executable=${APP}/Contents/MacOS/libhexal_qt6.dylib")
  [ -f "${APP}/Contents/MacOS/libhexal_3d.dylib" ]  && DEPLOY_ARGS+=("-executable=${APP}/Contents/MacOS/libhexal_3d.dylib")
  "${MACDEPLOYQT}" "${DEPLOY_ARGS[@]}" || true

  # Ensure offscreen plugin + sqlite plugin are bundled
  if [ -n "${QT_PREFIX}" ]; then
    QT_PLUG_SRC="${QT_PREFIX}/share/qt/plugins"
    [ ! -d "${QT_PLUG_SRC}" ] && QT_PLUG_SRC="${QT_PREFIX}/plugins"
    if [ -f "${QT_PLUG_SRC}/platforms/libqoffscreen.dylib" ]; then
      mkdir -p "${APP}/Contents/PlugIns/platforms"
      cp -f "${QT_PLUG_SRC}/platforms/libqoffscreen.dylib" "${APP}/Contents/PlugIns/platforms/"
    fi
    if [ -f "${QT_PLUG_SRC}/sqldrivers/libqsqlite.dylib" ]; then
      mkdir -p "${APP}/Contents/PlugIns/sqldrivers"
      cp -f "${QT_PLUG_SRC}/sqldrivers/libqsqlite.dylib" "${APP}/Contents/PlugIns/sqldrivers/"
    fi
  fi

  cat > "${APP}/Contents/Resources/qt.conf" <<'QCEOF'
[Paths]
Plugins = PlugIns
Imports = Resources/qml
Qml2Imports = Resources/qml
QCEOF

  # Ensure @executable_path/../Frameworks and @loader_path/../Frameworks rpaths exist
  for bin in "${APP}/Contents/MacOS/hexal" "${APP}/Contents/MacOS/libhexal_qt6.dylib" "${APP}/Contents/MacOS/libhexal_3d.dylib"; do
    if [ -f "${bin}" ]; then
      install_name_tool -add_rpath "@executable_path/../Frameworks" "${bin}" 2>/dev/null || true
      install_name_tool -add_rpath "@loader_path/../Frameworks" "${bin}" 2>/dev/null || true
      echo "Vérification otool -L pour $(basename "${bin}") :"
      otool -L "${bin}" | head -n 20
    fi
  done
else
  echo "Avertissement : macdeployqt introuvable, bundle généré sans frameworks Qt embarqués." >&2
fi

if [ -n "${HEXAL_APPLE_SIGN_ID:-}" ]; then
  codesign --deep --force --options runtime --sign "${HEXAL_APPLE_SIGN_ID}" "${APP}"
else
  # Ad-hoc sign so Apple Silicon macOS executes modified Mach-O binaries cleanly
  codesign --deep --force --sign - "${APP}" 2>/dev/null || true
fi

# Verify bundled binary runs directly from inside HEXAL.app!
QT_QPA_PLATFORM=offscreen "${APP}/Contents/MacOS/hexal" version --detail

hdiutil create -volname "HEXAL ${VER}" -srcfolder "${STAGE}" -ov -format UDZO "${OUT_DMG}"
shasum -a 256 "${OUT_DMG}" > "${OUT_DMG}.sha256"
echo "Image DMG générée : ${OUT_DMG}"

# Also produce portable macOS archive (.tar.gz) containing the complete self-contained HEXAL.app
tar -czf "${OUT_TAR}" -C "${STAGE}" "HEXAL.app"
shasum -a 256 "${OUT_TAR}" > "${OUT_TAR}.sha256"
echo "Archive portable macOS générée : ${OUT_TAR}"
rm -rf "${QML_SCAN}"
