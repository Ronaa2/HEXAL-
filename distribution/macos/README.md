# Distribution macOS ARM64 — HEXAL 3.1.0

L'image disque macOS (`HEXAL-3.1.0-macos-arm64.dmg` et `.sha256`) est compilée et validée sur un vrai runner Apple Silicon ARM64 dans [`.github/workflows/ci.yml`](../../.github/workflows/ci.yml) et publiée automatiquement sur GitHub Releases via [`.github/workflows/release.yml`](../../.github/workflows/release.yml).

## Construction locale sur macOS

```bash
brew install qt
QT_PREFIX="$(brew --prefix qt)"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_PREFIX"
cmake --build build --parallel
./packaging/macos/construire-dmg.sh
```
