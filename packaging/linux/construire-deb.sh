#!/usr/bin/env bash
# Construit un paquet officiel Debian/Ubuntu .deb + archive portable .tar.gz pour HEXAL (Linux x86-64)
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
VER="$(tr -d '[:space:]' < "${ROOT_DIR}/VERSION")"
ARCH="$(dpkg --print-architecture 2>/dev/null || echo amd64)"
PKG_ROOT="${ROOT_DIR}/build/deb_pkg/hexal_${VER}_${ARCH}"
OUT_DEB="${ROOT_DIR}/dist/hexal_${VER}_${ARCH}.deb"
PORT_STAGE="${ROOT_DIR}/build/portable_linux/hexal-${VER}-linux-${ARCH}"
OUT_TAR="${ROOT_DIR}/dist/HEXAL-${VER}-linux-${ARCH}-portable.tar.gz"

rm -rf "${PKG_ROOT}" "${PORT_STAGE}"
mkdir -p "${ROOT_DIR}/dist" "${PKG_ROOT}/DEBIAN" "${PKG_ROOT}/usr/local/bin" "${PKG_ROOT}/usr/local/lib/hexal" "${PKG_ROOT}/usr/local/share/hexal"

if [ ! -f "${ROOT_DIR}/build/hexal" ]; then
  echo "Compilez d'abord HEXAL via ./construire-linux.sh" >&2
  exit 1
fi

cp -f "${ROOT_DIR}/build/hexal" "${PKG_ROOT}/usr/local/bin/hexal"
chmod 755 "${PKG_ROOT}/usr/local/bin/hexal"
[ -f "${ROOT_DIR}/build/libhexal_qt6.so" ] && cp -f "${ROOT_DIR}/build/libhexal_qt6.so" "${PKG_ROOT}/usr/local/lib/hexal/"
[ -f "${ROOT_DIR}/build/libhexal_3d.so" ]  && cp -f "${ROOT_DIR}/build/libhexal_3d.so"  "${PKG_ROOT}/usr/local/lib/hexal/"
cp -rf "${ROOT_DIR}/docs" "${ROOT_DIR}/exemples" "${ROOT_DIR}/applications" "${PKG_ROOT}/usr/local/share/hexal/"
[ -d "${ROOT_DIR}/tests/modules" ] && mkdir -p "${PKG_ROOT}/usr/local/share/hexal/tests" && cp -rf "${ROOT_DIR}/tests/modules" "${PKG_ROOT}/usr/local/share/hexal/tests/"
for f in LICENSE VERSION README.md CHANGELOG.md HEXAL_AI_CONTEXT.md HEXAL_MODULES_AUDIT.md HEXAL_MODULES_REPORT.json AGENTS.md; do
  [ -f "${ROOT_DIR}/${f}" ] && cp -f "${ROOT_DIR}/${f}" "${PKG_ROOT}/usr/local/share/hexal/"
done

# Real runtime dependencies for clean Debian/Ubuntu (supports both Ubuntu 24.04 t64 and Debian 12 / Ubuntu 22.04)
cat > "${PKG_ROOT}/DEBIAN/control" <<EOF
Package: hexal
Version: ${VER}
Section: devel
Priority: optional
Architecture: ${ARCH}
Maintainer: Projet HEXAL <contact@hexal.dev>
Depends: libc6, libstdc++6, libgcc-s1, libgl1, libqt6core6t64 | libqt6core6, libqt6gui6t64 | libqt6gui6, libqt6widgets6t64 | libqt6widgets6, libqt6qml6, libqt6quick6, libqt6quickwidgets6, libqt6sql6t64 | libqt6sql6, libqt6sql6-sqlite, libqt6multimedia6, libqt6opengl6t64 | libqt6opengl6, libqt6openglwidgets6t64 | libqt6openglwidgets6, qml6-module-qtquick, qml6-module-qtquick-controls, qml6-module-qtquick-layouts, qml6-module-qtquick-window
Recommends: libqt6svg6
Description: HEXAL ${VER} — Langage de programmation généraliste en français
 Langage de programmation généraliste en français avec compilateur natif x86-64,
 31 modules standard certifiés, moteur graphique Qt 6, moteur 3D OpenGL optionnel,
 LSP, DAP et serveur MCP officiel.
EOF

cat > "${PKG_ROOT}/DEBIAN/postinst" <<'EOF'
#!/usr/bin/env bash
set -e
if [ -x /sbin/ldconfig ]; then /sbin/ldconfig || true; fi
EOF
chmod 755 "${PKG_ROOT}/DEBIAN/postinst"

dpkg-deb --build --root-owner-group "${PKG_ROOT}" "${OUT_DEB}"
sha256sum "${OUT_DEB}" > "${OUT_DEB}.sha256"
echo "Paquet DEB généré : ${OUT_DEB}"

# Also produce portable Linux archive (.tar.gz)
mkdir -p "${PORT_STAGE}/lib"
cp -f "${ROOT_DIR}/build/hexal" "${PORT_STAGE}/hexal"
chmod 755 "${PORT_STAGE}/hexal"
[ -f "${ROOT_DIR}/build/libhexal_qt6.so" ] && cp -f "${ROOT_DIR}/build/libhexal_qt6.so" "${PORT_STAGE}/libhexal_qt6.so"
[ -f "${ROOT_DIR}/build/libhexal_3d.so" ]  && cp -f "${ROOT_DIR}/build/libhexal_3d.so"  "${PORT_STAGE}/libhexal_3d.so"
cp -rf "${ROOT_DIR}/docs" "${ROOT_DIR}/exemples" "${ROOT_DIR}/applications" "${PORT_STAGE}/"
[ -d "${ROOT_DIR}/tests/modules" ] && mkdir -p "${PORT_STAGE}/tests" && cp -rf "${ROOT_DIR}/tests/modules" "${PORT_STAGE}/tests/"
for f in LICENSE VERSION README.md CHANGELOG.md HEXAL_AI_CONTEXT.md HEXAL_MODULES_AUDIT.md HEXAL_MODULES_REPORT.json AGENTS.md; do
  [ -f "${ROOT_DIR}/${f}" ] && cp -f "${ROOT_DIR}/${f}" "${PORT_STAGE}/"
done
tar -czf "${OUT_TAR}" -C "$(dirname "${PORT_STAGE}")" "$(basename "${PORT_STAGE}")"
sha256sum "${OUT_TAR}" > "${OUT_TAR}.sha256"
echo "Archive portable Linux générée : ${OUT_TAR}"
