# Guide d'Installation, de Réparation et de Désinstallation — HEXAL 3.0.0

Un utilisateur de HEXAL 3.0.0 **n'a besoin d'installer ni Visual Studio, ni MSVC, ni GCC, ni Clang, ni LLVM, ni Python, ni CMake, ni Qt** pour développer, compiler, exécuter et distribuer des applications HEXAL.

---

## 1. Windows 10 / 11 (x86-64) — Installateur Autonome Officiel (Recommandé)

### Installation graphique
1. Lancez **`HEXAL-3.0.0-Setup.exe`** (aucun droit administrateur requis pour une installation utilisateur dans `%LOCALAPPDATA%\HEXAL`).
2. Choisissez vos options :
   - Ajout automatique au `PATH` (utilisateur ou système, sans doublons).
   - Association des fichiers `.hex`.
   - Raccourci dans le menu Démarrer.
   - Installation automatique de l'extension VS Code (`hexal-language-3.0.0.vsix`).
3. Cliquez sur **Installer**.

### Installation silencieuse (déploiement automatisé / CI)

```powershell
# Installation utilisateur autonome complète
Start-Process .\HEXAL-3.0.0-Setup.exe -ArgumentList "--silencieux" -Wait

# Installation dans un dossier spécifique + extension VS Code
Start-Process .\HEXAL-3.0.0-Setup.exe -ArgumentList "--silencieux","--dossier","C:\Outils\HEXAL","--vscode" -Wait

# Réparation ou mise à jour depuis HEXAL 2.0.0
Start-Process .\HEXAL-3.0.0-Setup.exe -ArgumentList "--silencieux","--reparer" -Wait

# Désinstallation propre (retire uniquement les entrées PATH créées par HEXAL)
Start-Process "$env:LOCALAPPDATA\HEXAL\desinstaller.exe" -ArgumentList "--silencieux","--desinstaller" -Wait
```

### Vérification immédiate après installation

Ouvrez un nouveau terminal PowerShell et lancez :

```powershell
hexal version --detail
hexal diagnostic
where.exe hexal
hexal nouveau MonProjet --modele widgets
cd MonProjet
hexal construire
hexal tester
hexal publier
```

### Utilisation sous PowerShell et détection d'une ancienne installation

- **Exécuter un programme HEXAL** : tapez toujours `hexal mon_programme.hex` (ne tapez pas `mon_programme.hex` seul : PowerShell n'exécute pas les fichiers source directement).
- **Jokers (`*`, `?`)** : HEXAL ne développe pas silencieusement les jokers dans `hexal fichier.hex*`. Pour exécuter plusieurs fichiers selon un motif, utilisez `hexal executer "*.hex"` ou une boucle PowerShell (`Get-ChildItem *.hex | ForEach-Object { hexal $_.FullName }`).
- **Détecter une ancienne version dans le `PATH`** : exécutez `where.exe hexal` et `hexal version --detail`. Si une ancienne installation (ex. HEXAL 1.0/2.0 dans `%LOCALAPPDATA%\HEXAL`) apparaît avant HEXAL 3.0.0, désinstallez-la ou relancez `HEXAL-3.0.0-Setup.exe` pour la mettre à jour proprement.

---

## 2. Linux (x86-64) — Packages `.deb`, `.rpm` ou Construction Locale

Des scripts d'empaquetage officiels sont fournis dans `packaging/linux/` :

```bash
# Construire HEXAL 3.0.0 (avec Qt 6 et 3D si installés)
./construire-linux.sh

# Produire un paquet Debian/Ubuntu (.deb)
./packaging/linux/construire-deb.sh dist-deb
sudo dpkg -i dist-deb/hexal_3.0.0_amd64.deb

# Produire un paquet Fedora/RHEL (.rpm)
./packaging/linux/construire-rpm.sh dist-rpm
```

> **Note de validation honnête** : la compilation et la génération `.deb` sur Linux x64 sont configurées dans la CI GitHub Actions (`.github/workflows/ci.yml`). Sur cette machine de développement Windows, la validation native exécutée directement porte sur Windows 11 x64.

---

## 3. macOS (ARM64 / x86-64) — Package `.dmg` ou Construction Locale

```bash
brew install qt
QT_PREFIX="$(brew --prefix qt)"
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_PREFIX"
cmake --build build --parallel
./packaging/macos/construire-dmg.sh dist-dmg
```

> **Signature & notarisation** : si un certificat Apple Developer ID est disponible, signez `HEXAL.app` et le `.dmg` avec `codesign` / `notarytool`. Aucun package non signé n'est jamais déclaré signé.

---

## 4. Extension Visual Studio Code (v3.0.0)

```powershell
code --install-extension vscode-hexal\hexal-language-3.0.0.vsix --force
```

Fonctionnalités intégrées : LSP temps réel, débogueur DAP, coloration des 28 modules, diagnostics multilingues (`hexal.langueDiagnostics`), commandes `HEXAL : diagnostic de l'environnement`, `HEXAL : analyse de sécurité statique`, `HEXAL : proposer des corrections automatiques`.

---

## 5. Compilation du compilateur HEXAL depuis les sources (Contributeurs uniquement)

Pour contribuer au compilateur lui-même (écrit en C++20) :
- Windows : `.\construire-windows.bat` puis `.\packaging\windows\construire-installateur-autonome.ps1`
- Linux / macOS : `./construire-linux.sh`
