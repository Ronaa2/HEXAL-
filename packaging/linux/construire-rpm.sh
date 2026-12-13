#!/usr/bin/env bash
# Construit un paquet RPM pour Fedora / RHEL / openSUSE (Linux x86-64)
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/../.." && pwd)"
TOP="${ROOT_DIR}/build/rpmbuild"
mkdir -p "${TOP}"/{BUILD,RPMS,SOURCES,SPECS,SRPMS} "${ROOT_DIR}/dist"

cp -f "${ROOT_DIR}/build/hexal" "${TOP}/SOURCES/hexal"
[ -f "${ROOT_DIR}/build/libhexal_qt6.so" ] && cp -f "${ROOT_DIR}/build/libhexal_qt6.so" "${TOP}/SOURCES/"
[ -f "${ROOT_DIR}/build/libhexal_3d.so" ]  && cp -f "${ROOT_DIR}/build/libhexal_3d.so"  "${TOP}/SOURCES/"
cp -f "${ROOT_DIR}/packaging/linux/hexal.spec" "${TOP}/SPECS/"

rpmbuild --define "_topdir ${TOP}" -bb "${TOP}/SPECS/hexal.spec"
find "${TOP}/RPMS" -name '*.rpm' -exec cp -f {} "${ROOT_DIR}/dist/" \;
echo "Paquet RPM généré dans ${ROOT_DIR}/dist/"
