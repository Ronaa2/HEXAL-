# Guide d'Installation, de Réparation et de Désinstallation — HEXAL 3.0.2

Un utilisateur de HEXAL 3.0.2 **n'a besoin d'installer ni Visual Studio, ni MSVC, ni GCC, ni Clang, ni LLVM, ni Python, ni CMake, ni Qt** pour développer, compiler, exécuter et distribuer des applications HEXAL.

---

## 1. Windows 10 / 11 (x86-64) — Installateur Moderne Sans Droits Administrateur (Recommandé)

### Installation graphique (compte Windows utilisateur standard)
1. Téléchargez **`HEXAL-3.0.2-Setup.exe`** depuis `distribution/windows/` ou GitHub Releases (et vérifiez son empreinte `SHA-256` dans `SHA256SUMS.txt`).
2. Lancez **`HEXAL-3.0.2-Setup.exe`** : grâce à son manifeste Win32 `asInvoker`, **aucune élévation administrateur (UAC) n'est demandée**.
3. L'assistant moderne en 8 étapes (100 % en français) installe par défaut dans :
   - Programme : `%LOCALAPPDATA%\Programs\HEXAL\`
   - Données, cache et plugins utilisateur : `%LOCALAPPDATA%\HEXAL\`
4. Sélectionnez les composants optionnels souhaités (compilateur/runtime requis ; Qt 6, moteur 3D OpenGL, documentation, exemples et extension VS Code `3.0.2` activables/désactivables).
5. Seul le **PATH utilisateur** est mis à jour (sans doublon et en nettoyant automatiquement d'éventuelles anciennes entrées obsolètes `%LOCALAPPDATA%\HEXAL`).
6. **Ouvrez un nouveau terminal PowerShell normal** (les terminaux déjà ouverts conservent leur ancien environnement).

### Installation silencieuse, réparation et désinstallation

```powershell
# Installation utilisateur autonome complète (zéro droit administrateur)
Start-Process .\HEXAL-3.0.2-Setup.exe -ArgumentList "--silencieux" -Wait

# Installation personnalisée sans composants graphiques optionnels
Start-Process .\HEXAL-3.0.2-Setup.exe -ArgumentList "--silencieux","--dossier","$env:LOCALAPPDATA\Programs\HEXAL","--sans-qt","--sans-3d" -Wait

# Réparation ou mise à jour
Start-Process .\HEXAL-3.0.2-Setup.exe -ArgumentList "--silencieux","--reparer" -Wait

# Désinstallation propre (préserve les projets personnels et ne retire que le PATH ajouté par HEXAL)
Start-Process "$env:LOCALAPPDATA\Programs\HEXAL\desinstaller.exe" -ArgumentList "--silencieux","--desinstaller" -Wait
```

### Vérification immédiate dans un terminal PowerShell normal

```powershell
hexal version --detail
hexal environnement
hexal diagnostic
hexal nouveau MonProjet --modele console
cd MonProjet
hexal construire
hexal tester --couverture
hexal publier
```

### Résolution rapide des problèmes de `PATH` et PowerShell

- **Auditer votre environnement** : lancez `hexal environnement` (ou `hexal environnement --corriger` pour nettoyer automatiquement doublons et anciens chemins).
- **Exécuter un fichier `.hex`** : tapez toujours `hexal mon_programme.hex` (PowerShell n'exécute pas directement les fichiers `.hex`).
- **Jokers (`*`)** : HEXAL ne développe pas silencieusement `hexal *.hex` ; utilisez `Get-ChildItem *.hex | ForEach-Object { hexal $_.FullName }`.
- **Windows SmartScreen & Signature Authenticode** : consultez [`docs/securite/signature-smartscreen.md`](docs/securite/signature-smartscreen.md) pour vérifier le SHA-256 ou signer vos propres distributions avec un certificat officiel.

---

## 2. Linux (x86-64) — Packages `.deb`, `.rpm` ou Construction Locale

```bash
# Construire HEXAL 3.0.2 depuis les sources
./construire-linux.sh

# Produire et installer un paquet Debian/Ubuntu (.deb)
./packaging/linux/construire-deb.sh
sudo dpkg -i dist/hexal_3.0.2_amd64.deb

# Produire un paquet Fedora/RHEL (.rpm)
./packaging/linux/construire-rpm.sh
```

---

## 3. macOS (ARM64 / x86-64) — Image `.dmg` ou Construction Locale

```bash
brew install qt
QT_PREFIX="$(brew --prefix qt)"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_PREFIX"
cmake --build build --parallel
./packaging/macos/construire-dmg.sh
```

> **Transparence de signature** : sur macOS, la signature `codesign` n'est activée que lorsque `HEXAL_APPLE_SIGN_ID` est défini. Aucun paquet non signé n'est jamais présenté comme signé.
