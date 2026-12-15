#!/usr/bin/env bash
set -euo pipefail
EXTROOT="${HOME}/.vscode/extensions"
DEST="${EXTROOT}/hexal-project.hexal-language-3.0.2"
mkdir -p "${EXTROOT}"
rm -rf "${EXTROOT}"/hexal-project.hexal-language-*
mkdir -p "${DEST}"
cp -r "$(dirname "$0")"/* "${DEST}/"
echo "Extension HEXAL 3.0.2 installée dans : ${DEST}"
echo "Redémarrez Visual Studio Code."
