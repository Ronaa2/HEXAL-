#!/usr/bin/env bash
# Construit un paquet officiel Debian/Ubuntu .deb pour HEXAL (Linux x86-64)
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
VER="$(tr -d '[:space:]' < "${ROOT_DIR}/VERSION")"
ARCH="$(dpkg --print-architecture 2>/dev/null || echo amd64)"
PKG_ROOT="${ROOT_DIR}/build/deb_pkg/hexal_${VER}_${ARCH}"
OUT_DEB="${ROOT_DIR}/dist/hexal_${VER}_${ARCH}.deb"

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
[ -f "${ROOT_DIR}/HEXAL_AI_CONTEXT.md" ] && cp -f "${ROOT_DIR}/HEXAL_AI_CONTEXT.md" "${PKG_ROOT}/usr/local/share/hexal/"
[ -f "${ROOT_DIR}/AGENTS.md" ] && cp -f "${ROOT_DIR}/AGENTS.md" "${PKG_ROOT}/usr/local/share/hexal/"

cat > "${PKG_ROOT}/DEBIAN/control" <<EOF
Package: hexal
Version: ${VER}
Section: devel
Priority: optional
Architecture: ${ARCH}
Maintainer: HEXAL Project <contact@hexal.dev>
Description: HEXAL ${VER} — The French Intelligent Programming Ecosystem
 Langage de programmation généraliste en français avec compilateur natif x86-64,
 moteur graphique Qt 6, moteur 3D OpenGL optionnel, LSP, DAP et serveur MCP.
EOF

dpkg-deb --build --root-owner-group "${PKG_ROOT}" "${OUT_DEB}"
sha256sum "${OUT_DEB}" > "${OUT_DEB}.sha256"
echo "Paquet DEB généré : ${OUT_DEB}"
