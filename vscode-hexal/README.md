# Extension Visual Studio Code — HEXAL 1.0.0

L'extension officielle **HEXAL** transforme Visual Studio Code en un véritable IDE pour HEXAL 1.0.0 grâce au serveur de langage natif `hexal lsp` intégré dans `hexal.exe`.

## Fonctionnalités

- **Coloration syntaxique complète** : mots-clés français, types, génériques, f-strings `f"..."`, chaînes multilignes `"""..."""`, nombres hex/binaires, opérateurs, erreurs.
- **Serveur de langage LSP temps réel** (`hexal lsp`, zéro dépendance npm) :
  - Diagnostics d'erreurs syntaxiques et de types en temps réel pendant la saisie.
  - Autocomplétion intelligente (mots-clés, types, symboles locaux, membres de modules standard après `math.`, attributs/méthodes de classes après `obj.`).
  - Infobulles (`Hover`) affichant les types inférés et la documentation.
  - Aller à la définition (`F12`), y compris vers les modules locaux importés.
  - Recherche de toutes les références (`Shift+F12`).
  - Renommage de symboles (`F2`).
  - Plan du document (`Outline`) : fonctions, classes, structures, interfaces, énumérations, variables.
  - Formatage automatique (`Shift+Alt+F`).
- **20+ snippets** (`programme`, `variable`, `constante`, `si`, `sinonsi`, `pour`, `selon`, `fonction`, `lambda`, `classe`, `structure`, `interface`, `enumeration`, `essayer`, `importer`, `test`...).
- **Commandes intégrées** : lancer, lancer dans le terminal intégré, vérifier, compiler en exécutable natif autonome (aucun Visual Studio requis !), construire un projet `hexal.toml`, créer un nouveau projet, lancer les tests, inspecter HEXAL IR & assembleur x86-64.

## Installation rapide

### Windows
Exécutez `installer-extension.bat`, puis redémarrez Visual Studio Code.

### Linux / macOS
Exécutez `bash installer-extension.sh`, puis redémarrez Visual Studio Code.

### Configuration
1. Ouvrez un fichier `.hex`.
2. Si `hexal.exe` n'est pas dans le `PATH` ni à la racine du workspace, exécutez `Ctrl+Shift+P` → `HEXAL : choisir hexal.exe`.
