# HEXAL 3.0.3 — Fiabilisation intégrale & Écosystème Natif Français

**HEXAL 3.0.3** est un langage de programmation généraliste moderne à syntaxe française, conçu pour offrir une expérience fiable, prévisible et 100 % testée aux développeurs humains comme aux agents d'intelligence artificielle.

- **Compilateur natif indépendant x86-64** : génère directement des exécutables Windows PE, Linux ELF et macOS Mach-O sans produire de C++ ni exiger MSVC, GCC, Clang, LLVM, Python ou CMake chez l'utilisateur final.
- **31 modules standard certifiés (`hexal modules verifier`)** : chaque module dispose de sa suite de tests réels exécutés (chargement, fonctions, méthodes, cas limites, erreurs, zéro fuite ARC) et génère automatiquement [`HEXAL_MODULES_AUDIT.md`](HEXAL_MODULES_AUDIT.md) + `HEXAL_MODULES_REPORT.json`.
- **Source unique de version (`3.0.3`)** : compilateur, runtime, bibliothèque standard, `hexal_qt6`, `hexal_3d`, CLI, LSP, DAP, MCP, installateur Windows, packages et extension VS Code dérivent automatiquement du fichier `VERSION`.
- **Installateur Windows moderne sans droits administrateur** (`distribution/windows/HEXAL-3.0.3-Setup.exe`) : assistant 8 écrans sombre/indigo aux couleurs HEXAL, manifeste `asInvoker` (zéro UAC requis), installation par défaut dans `%LOCALAPPDATA%\Programs\HEXAL\`, gestion propre du PATH utilisateur (sans doublons, nettoyage ciblé), composants optionnels (Qt 6, 3D, Documentation, Exemples, VS Code), réparation et désinstallation préservant les projets personnels.
- **Fiabilisation 3.0.3** :
  - Séparation d'espaces de noms `importer texte` / `texte(...)` + méthode universelle `.vers_texte()` (VM et natif x86-64).
  - Analyse sémantique renforcée : `E3037` (appel d'un module ou valeur non appelable), `E3038` (membre/méthode inconnu), vérification d'arité des modules (`E3032`), fonctions locales récursives et `: auto = nul`.
  - Exécution sécurisée sans shell : `processus.executer_args(exe, args, [options])` (`CreateProcessW` / `execvp`, timeout, annulation).
  - **ARC + Collecteur de cycles Bacon-Rajan** (`systeme.collecter_cycles()`) et libération garantie des callbacks Qt 6/3D : **0 objet ARC résiduel** même après exceptions non interceptées.
  - **Moteur 3D OpenGL refondu + Viewport 3D intégré Qt 6** (`interface.viewport_3d(scene)`, `scene.widget()`, `graphique3d.creer_scene_reference()`, VAO/VBO/EBO, shaders 3 niveaux, textures GPU, grille/axes, repli logiciel Z-buffer garanti — zéro écran noir).
- **100 % en français & 50 diagnostics détaillés** : messages d'erreur pédagogiques (`CODE CONCERNÉ`, `CAUSE`, `CORRECTION POSSIBLE`, `SOLUTION`, `hexal documentation erreurs <CODE>`), suggestions sensibles aux accents, sortie JSON machine-readable (`--format json`) et mode multilingue optionnel (`--langue en|es|de`).
- **Référence officielle anti-dérive pour IA** : [`HEXAL_AI_CONTEXT.md`](HEXAL_AI_CONTEXT.md) (40 sections, 31 modules, catalogues complets des méthodes d'instance vérifiées, exemples exécutés par CI) + [`AGENTS.md`](AGENTS.md) + serveur MCP officiel `hexal mcp` (10 outils, 3 ressources).
- **Fonctionnalités avancées incluses** :
  1. **Pattern matching avancé** (`selon` / `cas` avec déstructuration de variantes/tuples, joker `_`, gardes `si`, contrôle d'exhaustivité `W3104`).
  2. **Types natifs `Resultat<T, E>` et `Option<T>`** (`Succes`, `Echec`, `Quelque`, `Aucun`, `.deballer()`, `.deballer_ou()`, `.transformer()`, `.et_puis()`).
  3. **Asynchrone avancé** (`async`/`await`, `concurrence.avec_delai`, `selectionner`, `jeton_annulation`, `tache_courante_annulee`, `ordonnanceur_infos`).
  4. **Canaux bornés et non bornés** (`concurrence.creer_canal(capacite)` avec contre-pression, `.essayer_envoyer`, `.recevoir_delai`, `.fermer`).
  5. **Système d'événements natif** (module `evenements` : bus typé thread-safe, `abonner_une_fois`, isolation d'erreurs, historique).
  6. **Macros contrôlées de compilation** (`macro nom(x) => expr` et macros de bloc, expansion hygiénique, limites `E2015`/`E2016`/`E2017`).
  7. **Tests natifs & couverture réelle** (`tester "..." ... verifier ... fin` + `hexal tester --couverture` mesurée sur les lignes réellement exécutées).
  8. **Gestion mémoire & ressources RAII** (`avec expr comme r faire ... fin`, avertissement `W3105`, statistiques ARC en direct `systeme.stats_memoire()` et `hexal lancer --diagnostic-memoire`).
  9. **Configuration typée** (module `configuration` : TOML, JSON, profils dev/prod, surcharges ENV, validation de schémas).
  10. **Générateur automatique de documentation** (`hexal documentation generer` produisant Markdown + HTML).
  11. **Architecture officielle de plugins utilisateur** (`hexal plugin creer|installer|lister|inspecter|supprimer`, `plugin.toml`, ABI, SHA-256).
  12. **Rechargement à chaud contrôlé** (`hexal surveiller <app.hex>` + Qt 6 `QFileSystemWatcher` pour QML et feuilles QSS).
  13. **Sérialisation avancée** (module `serialisation` : JSON, TOML, format binaire versionné **HXB1** avec contrôle d'intégrité **CRC32**).
  14. **Générateur de clients API OpenAPI 3.0 / 3.1** (`hexal api generer spec.yaml|json --sortie client.hex`).
  15. **Analyse statique avancée** (`hexal analyser --complet` : code mort `W3106`, imports inutilisés `W3107`, ressources `W3105`, concurrence `W3108`, perf boucle `O3101`, sécurité `SEC001..SEC007`).
- **31 modules standard réels** et **100 % rétrocompatible** avec HEXAL 0.5, 1.0, 2.0 et 3.0.

---

## Démarrage rapide

```powershell
# Vérifier l'installation, les 31 modules et le PATH
hexal version --detail
hexal modules verifier
hexal environnement
hexal diagnostic

# Exécuter directement un programme HEXAL
hexal exemples/bonjour.hex

# Lancer les tests natifs avec mesure réelle de couverture
hexal tester exemples/tutoriels/33_macros_tests_couverture.hex --couverture

# Créer, compiler et distribuer un projet
hexal nouveau MonApp --modele widgets
cd MonApp
hexal construire
hexal publier
```

### Aperçu de HEXAL 3.0.3

```hexal
macro carre(x) => (x) * (x)

fonction diviser(a: entier, b: entier) -> Resultat<entier, texte>
    si b == 0 alors
        retourner Echec("Division par zéro")
    fin
    retourner Succes(a // b)
fin

selon diviser(100, 4)
    cas Succes(v) si v > 10
        afficher("Résultat élevé :", v, "| carré :", carre(v))
    cas Succes(v)
        afficher("Résultat :", v)
    cas Echec(err)
        afficher("Erreur :", err)
fin

tester "Division et macro"
    verifier diviser(20, 4).deballer() == 5
    verifier carre(7) == 49
fin
```

---

## Documentation complète

- **Intelligence Artificielle & Agents** :
  - [**`HEXAL_AI_CONTEXT.md`**](HEXAL_AI_CONTEXT.md) — Référence canonique officielle (40 sections, validée par CI)
  - [**`AGENTS.md`**](AGENTS.md) — Règles de développement pour agents IA
  - [Guide du serveur MCP officiel (`hexal mcp`)](docs/ai/MCP_GUIDE.md)
  - [Intégrations Claude, Gemini, Copilot et ChatGPT](docs/ai/INTEGRATIONS_IA.md)
- **Français (langue principale)** :
  - [Guide d'installation sans administrateur, réparation & désinstallation](INSTALLATION.md)
  - [Confiance Windows, Defender, SmartScreen et Signature Authenticode](docs/securite/signature-smartscreen.md)
  - [Glossaire officiel français de HEXAL](docs/glossaire.md)
  - [Index de la documentation](docs/index.md)
  - [35 tutoriels progressifs exécutables](exemples/tutoriels/)
  - [Catalogue complet des erreurs et suggestions](docs/erreurs/catalogue-erreurs.md) (`hexal documentation erreurs`)
  - [Guide Réseau, API REST, JWT/OAuth2 et XML](docs/reseau/guide-api-rest-auth.md)
  - [Guide Moteur 3D OpenGL (`graphique3d`)](docs/graphique/guide-3d.md)
  - [Guide Sécurité & Distribution](docs/securite/guide-securite.md)
  - [Journal des modifications (`CHANGELOG.md`)](CHANGELOG.md)
- **English Documentation (optional)** :
  - [English Overview](docs/en/README.md) · [Installation](docs/en/INSTALL.md) · [Language Guide](docs/en/LANGUAGE_GUIDE.md) · [AI & MCP](docs/en/AI_AND_MCP.md)
- **Projet & Distribution** :
  - [Distribution officielle (`distribution/`)](distribution/README.md)
  - [Licence officielle MIT (`LICENSE`)](LICENSE)
  - [Guide de contribution](CONTRIBUER.md)


## Application : HEXAL Explorer 3D

Le dépôt inclut un gestionnaire de fichiers natif complet construit avec HEXAL 3.0.3, Qt 6 et le **Viewport 3D intégré** (`interface.viewport_3d`) :
- [Présentation, installation et validation](applications/hexal_file_explorer/README.md)
- [Manifeste de l'application](applications/hexal_file_explorer/hexal.toml)
- [Code source HEXAL](applications/hexal_file_explorer/src/principal.hex)

L'application propose navigation, recherche récursive (noms et contenu), copie récursive de dossiers, corbeille réversible avec restauration, inspecteur, aperçu texte, export CSV, vue spatiale 3D intégrée et aperçu de modèles OBJ/glTF/GLB.
