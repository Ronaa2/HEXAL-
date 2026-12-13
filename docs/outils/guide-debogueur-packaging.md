# Guide du débogueur DAP, VS Code, Packaging & Installateur (HEXAL 2.0.0)

HEXAL 2.0.0 fournit un environnement complet de développement, de débogage et de distribution.

---

## 1. Débogueur natif DAP (`hexal dap`)

HEXAL 2.0.0 embarque un serveur **Debug Adapter Protocol (DAP)** conforme au standard Visual Studio Code.

### Fonctionnalités prises en charge
- **Points d'arrêt par fichier et numéro de ligne** (`setBreakpoints`).
- **Exécution pas à pas** :
  - Continuer (`F5`)
  - Pas à pas principal / *Step Over* (`F10`)
  - Entrer dans une fonction / *Step Into* (`F11`)
  - Sortir d'une fonction / *Step Out* (`Shift+F11`)
  - Pause manuelle
- **Pile d'appels complète** (`stackTrace`) avec noms de fonctions, fichiers et lignes exactes.
- **Inspection des variables** (`scopes` / `variables`) : portée **Locales** (y compris variables capturées en fermeture) et portée **Globales**.
- **Évaluation en direct** (`evaluate`) dans la console de débogage ou au survol d'une variable.
- **Arrêt automatique sur exceptions non capturées** (`setExceptionBreakpoints` / `exceptionInfo`).

### Configuration `.vscode/launch.json`

```json
{
  "version": "0.2.0",
  "configurations": [
    {
      "type": "hexal",
      "request": "launch",
      "name": "Déboguer le fichier HEXAL courant",
      "program": "${file}",
      "stopOnEntry": false
    }
  ]
}
```

L'extension `vscode-hexal` 2.0.0 fournit aussi automatiquement cette configuration sans même avoir à créer `launch.json` : ouvrez n'importe quel `.hex`, placez un point d'arrêt et appuyez sur **`F5`**.

---

## 2. Extension Visual Studio Code 2.0.0 (`vscode-hexal`)

Installable directement via :
```powershell
code --install-extension vscode-hexal\hexal-language-2.0.0.vsix --force
```

Outils fournis dans VS Code :
- **Serveur LSP (`hexal lsp`)** : diagnostics temps réel, autocomplétion des 23 modules standard et méthodes widgets Qt 6, infobulles, aller à la définition (`F12`), références, renommage (`F2`), formatage (`Shift+Alt+F`).
- **Débogage DAP (`hexal dap`)** : débogage natif complet dans l'éditeur.
- **Aperçu graphique en direct** : commande `HEXAL : Aperçu graphique en direct (Qt 6)` — lance l'application Qt 6 du fichier actif et la redémarre automatiquement à chaque sauvegarde.
- **Générateur de projets** : commande `HEXAL : Nouveau projet (7 modèles)` pour créer un projet Console, Qt Widgets, Qt Quick, Bibliothèque, API, Serveur ou Multiplateforme.
- **Actions rapides** : lancer, vérifier, compiler, publier (`hexal publier`) et nettoyer (`hexal nettoyer`).

---

## 3. Générateur de projets (`hexal nouveau`)

```powershell
hexal nouveau MonApp --modele widgets
```

Modèles disponibles :
1. `console` — application en ligne de commande.
2. `widgets` — application graphique Qt 6 Widgets avec logique séparée (`src/vue.hex`, `src/logique.hex`).
3. `quick` — application Qt Quick / QML (`ressources/styles/vue.qml`).
4. `bibliotheque` — bibliothèque réutilisable (`src/index.hex`).
5. `api` — client HTTP/JSON asynchrone.
6. `serveur` — serveur HTTP natif multi-routes.
7. `multiplateforme` — projet structuré détectant l'OS et adaptant son comportement.

Arborescence générée :
```text
MonApp/
├── hexal.toml
├── src/
├── ressources/
│   ├── images/
│   ├── icones/
│   └── styles/
├── tests/
├── docs/
└── dist/
```

---

## 4. Packaging et distribution (`hexal publier`)

La commande `hexal publier` produit un dossier distribuable prêt à copier sur une autre machine :

```powershell
cd applications\hexal_calculator
hexal publier
```

Ce que fait `hexal publier` :
1. Lit `hexal.toml` et compile le point d'entrée en exécutable natif optimisé (`--release`) dans `dist/<nom>/<nom>.exe`.
2. Copie le dossier `ressources/` (images, icônes, fichiers `.qml`, styles) s'il existe.
3. Détecte automatiquement si le projet importe un module graphique/Qt (`interface`, `fenetres`, `notifications`, `graphique`, `images`, `audio`, `base_de_donnees`).
   - **Si console pure** : génère un `.exe` **100 % autonome sans aucune DLL**.
   - **Si graphique Qt 6** : copie `hexal_qt6.dll` et invoque **`windeployqt.exe`** (avec `--qmldir` si des `.qml` sont présents) pour empaqueter automatiquement les DLL Qt 6 et plugins nécessaires dans `dist/<nom>/` (option `--sans-qt` pour ignorer le déploiement Qt).
4. Génère un fichier `LISEZMOI_DISTRIBUTION.txt` documentant les fichiers distribués.

---

## 5. Installateur Windows (`HEXAL-2.0.0-Setup.exe`)

Compilé en Win32 natif (`/MT`, zéro dépendance) depuis `installer/hexal_setup.cpp` :
- **Interface graphique complète** : choix du dossier, `PATH` Utilisateur ou Système, option extension VS Code, barre de progression, détection d'installation existante.
- **Zéro doublon dans le `PATH`** : vérifie les entrées existantes avant ajout et diffuse `WM_SETTINGCHANGE`.
- **Réparation & désinstallation propre** : copie `desinstaller.exe` et enregistre la clé Windows `Uninstall\HEXAL`, retirant uniquement l'entrée `PATH` créée par HEXAL lors de la désinstallation.
- **Mode silencieux scriptable** : `--silencieux`, `--dossier <chemin>`, `--path-systeme`, `--reparer`, `--desinstaller`, `--vscode`.
