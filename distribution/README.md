# Distribution officielle — HEXAL 3.0.3

Ce répertoire centralise les artefacts de distribution multiplateformes de **HEXAL 3.0.3 — Fiabilisation intégrale & Écosystème Natif Français** ainsi que leurs empreintes d'intégrité cryptographiques **SHA-256**.

## Plateformes

- **[`windows/`](windows/)** :
  - `HEXAL-3.0.3-Setup.exe` — Installateur moderne 8 étapes autonome Windows x86-64 (sans droits administrateur, manifeste `asInvoker`, embarque compilateur natif, runtime, Qt 6, moteur 3D OpenGL + Viewport intégré, 35 tutoriels, `HEXAL_AI_CONTEXT.md`, `AGENTS.md` et extension VS Code `3.0.3`).
  - `SHA256SUMS.txt` — Empreinte SHA-256 vérifiable par `Get-FileHash`.
- **[`linux/`](linux/)** :
  - Paquets `.deb` (Debian/Ubuntu) et `.rpm` (Fedora/RHEL) construits automatiquement sur `ubuntu-latest` par GitHub Actions (`.github/workflows/ci.yml` et `.github/workflows/release.yml`) ou localement via `./packaging/linux/construire-deb.sh`.
- **[`macos/`](macos/)** :
  - Image disque `.dmg` (Apple Silicon ARM64) construite automatiquement sur `macos-latest` par GitHub Actions ou localement via `./packaging/macos/construire-dmg.sh`.

## Vérification d'intégrité et confiance Windows

```powershell
# Vérifier l'empreinte SHA-256 sous Windows
Get-FileHash .\distribution\windows\HEXAL-3.0.3-Setup.exe -Algorithm SHA256
Get-Content .\distribution\windows\SHA256SUMS.txt
```

Pour la signature Authenticode et la transparence SmartScreen, consultez [`docs/securite/signature-smartscreen.md`](../docs/securite/signature-smartscreen.md).
