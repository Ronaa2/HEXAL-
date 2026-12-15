# Journal des modifications — HEXAL

## 3.0.3 — 15 décembre 2026 — Corrections critiques (Packaging Qt 6, Installateur Windows, Versions & Publication)

### Packaging autonome Qt 6 (Windows vierge, Linux & macOS)
- **Élimination des faux positifs sur la machine de compilation** : `src/runtime/hx_extensions.cpp` ne bascule plus vers `C:\Qt\6.8.3\msvc2022_64\bin`, `HEXAL_HOME` ni `PATH` lorsqu'un dossier `qt/` autonome existe (ou sous `HEXAL_STRICT_ISOLATED=1`), utilise `SetDefaultDllDirectories` / `AddDllDirectory` / `LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR`, et force `QT_PLUGIN_PATH` + `QML_IMPORT_PATH` sur le dossier embarqué.
- **Isolation Qt Core & QML** : génération automatique de `qt.conf` à côté de `hexal.exe` et dans `hexal publier`, liaison explicite de `QCoreApplication::setLibraryPaths` et `QQmlEngine::setImportPathList`, déploiement complet des plugins QML (`QtQuick`, `QtQuick.Controls`, `QtQuick.Layouts`, `QtQuick.Window`, `Qt6ShaderTools`), `opengl32sw.dll`, `d3dcompiler_47.dll`, redistribuables VC++ complets et suppression des pilotes SQL externes inutilisés (`qsqlpsql`/`qsqlmimer`/`qsqlodbc`).
- **Audit PE automatique à la construction** dans `packaging/windows/construire-installateur-autonome.ps1` + vérification d'isolation stricte (module par module en mémoire) dans `tests/test_installer_non_admin.ps1` garantissant 0 DLL chargée depuis `C:\Qt\` ou le dépôt de compilation.
- **Linux & macOS** : ajout des dépendances réelles `Depends:` (`t64`/Debian 12) + `postinst` dans `construire-deb.sh` et `Requires:` dans `hexal.spec`, recherche `/usr/local/lib/hexal` dans `hx_extensions.cpp`, intégration de `macdeployqt` + `qt.conf` + rpaths `@executable_path/../Frameworks` dans `construire-dmg.sh`.

### Refonte complète de l'installateur Windows (`HEXAL-3.0.3-Setup.exe`)
- Réécriture complète de l'interface Win32 dans `installer/hexal_setup.cpp` : **Per-Monitor V2 DPI-aware**, zone client ajustée (`960×620` DIPs via `AdjustWindowRectEx`), rendu **double-buffered** sans scintillement, **boutons, cases à cocher et cartes radio 100 % owner-drawn** (suppression définitive du texte noir illisible ComCtl32 sur fond sombre et de tous les chevauchements entre boutons et texte).
- Vérification visuelle et interactive automatisée des 8 écrans (`--capture-ecrans`).

### Résolution définitive des conflits d'anciennes versions et terminaux
- **Placement prioritaire en tête du PATH utilisateur** (`addPathEntry`) + neutralisation automatique des anciens binaires conflictuels dans `%LOCALAPPDATA%\HEXAL` (en préservant intégralement `plugins/`, `paquets/`, `cache/` et les projets personnels).
- **Nettoyage de tous les anciens dossiers du Menu Démarrer** (`HEXAL 3.0.0`, `HEXAL 3.1.0`, `HEXAL 3.0.2`, etc.) au profit d'un raccourci unique `HEXAL\Terminal HEXAL.lnk` lançant dynamiquement le `hexal.exe` installé (`version --detail`, `$env:HEXAL_HOME` et `$env:PATH` à jour).
- Harmonisation de `hexal environnement --corriger` et du terminal intégré VS Code (`vscode-hexal/extension.js`).

### Publication & Licence officielle
- Ajout de la licence officielle **MIT** ([`LICENSE`](LICENSE)).
- Ajout des archives portables Windows (`.zip`), Linux (`.tar.gz`), macOS (`.tar.gz`) et de l'extension VS Code `hexal-language-3.0.3.vsix` aux GitHub Releases.

---

## 3.0.2 — 15 décembre 2026 — Fiabilisation intégrale du langage et de son écosystème

### Source unique de versionnement (`VERSION = 3.0.2`)
- Injection automatique de `VERSION` via CMake (`src/common/hx_version.hpp.in`, `installer/hexal_cli.rc.in`, `installer/hexal_setup.rc.in`) dans l'intégralité du compilateur, runtime, bibliothèque standard, extensions `hexal_qt6` / `hexal_3d`, CLI, LSP, DAP, MCP, exports JSON IA, scripts de packaging (`.deb`, `.rpm`, `.dmg`, Windows Setup) et extension VS Code `3.0.2`.

### Certification automatisée des 31 modules standard
- Nouvelle commande **`hexal modules verifier [--rapport-md ...] [--rapport-json ...]`** et `hexal modules rapport`.
- Ajout de **31 suites de tests réels** (`tests/modules/test_<module>.hex`) validant chargement, fonctions, méthodes d'instance, cas limites, exceptions et absence de fuite mémoire ARC pour chacun des 31 modules, avec génération automatique de la matrice de fiabilité [`HEXAL_MODULES_AUDIT.md`](HEXAL_MODULES_AUDIT.md) + `HEXAL_MODULES_REPORT.json`.

### Résolution d'espaces de noms, Analyse sémantique renforcée & Processus sécurisés
- **Résolution définitive de la collision `importer texte` vs `texte(...)`** : séparation architecturale de l'espace de noms des modules dans `Sema` et `IRBuilder` (VM et backend natif x86-64) + ajout de la méthode universelle **`.vers_texte()`** sur toutes les valeurs HEXAL.
- **Analyse sémantique statique étendue (50 diagnostics officiels)** : détection avant exécution des appels sur valeurs/modules non appelables (**`E3037`**), des membres/méthodes inexistants sur classes, structures, interfaces, collections, `Resultat`/`Option`, `Erreur` et primitifs (**`E3038`**), de l'arité des fonctions de modules (**`E3032`**), prise en charge de `: auto = nul`, des champs initialisés via `moi.champ` et des fonctions locales récursives auto-capturées.
- **Exécution sécurisée sans shell** : ajout de **`processus.executer_args(executable, args, [options])`** (`CreateProcessW` avec échappement argv Windows / `fork`+`execvp`+`poll` POSIX, séparation stdout/stderr, `dossier`, `env`, `timeout_ms`, `jeton` d'annulation, tests anti-injection shell).
- Harmonisation du module `temps` (11 fonctions alignées runtime/sema, support de `temps.formater(fmt)` et `temps.formater(ts, fmt)`).

### Mémoire ARC, Déroulement d'exceptions & Collecteur de cycles
- Implémentation d'un **collecteur de cycles Bacon-Rajan** (`hx_collect_cycles`, exposé via `systeme.collecter_cycles()`) et suivi intrusif des conteneurs ARC.
- Registre thread-safe des callbacks Qt 6 et 3D libérés automatiquement à l'arrêt du runtime, brisant tous les cycles widget ↔ fermeture même après une exception non interceptée avant `interface.lancer()`.
- Validation automatisée (`tests/test_memoire_arc.js`) : **0 objet ARC résiduel** sur 8 scénarios (exceptions interceptées et non interceptées, pile profonde, fermetures récursives, cycles multi-types, charge de 4 500 objets, Qt + exception, bus d'événements).

### Refonte du moteur 3D OpenGL & Viewport 3D intégré Qt 6
- Refonte de `src/qt3d/hexal_3d.cpp` : VAO/VBO/EBO GPU réels, sélection de shaders à 3 niveaux (`330 core` / `300 es` / `1.20`), textures GPU (`QOpenGLTexture`), éclairage Blinn-Phong, grille + axes XYZ, support HiDPI et repli logiciel Z-buffer garanti dans `paintGL()` (**zéro écran noir**).
- Nouveau **Viewport 3D intégré directement dans les layouts Qt 6** (`interface.viewport_3d(scene)` / `scene.widget()`) via le pont C-ABI `HX_EXT_WIDGET_MAGIC`, et scène de référence prête à l'emploi `graphique3d.creer_scene_reference()`.
- Validation automatisée (`tests/test_3d_rendu.js`) en mode headless (`offscreen`) **et** sur GPU OpenGL matériel réel (pixels non noirs vérifiés, 0 objet ARC résiduel).

### HEXAL Explorer 3D, Francisation CI & Documentation zéro dérive
- Fusion de la PR #1 (`feature/hexal-explorer-3d`) et mise à niveau de **`applications/hexal_file_explorer`** : copie récursive de dossiers, recherche récursive (noms + contenu), corbeille réversible avec restauration, Viewport 3D intégré dans un onglet central Qt 6 et `--auto-test` 100 % isolé en dossier temporaire.
- Ajout du test CI de francisation intégrale (`tests/test_francisation_ci.js`) et complétion du catalogue exhaustif des méthodes d'instance vérifiées dans `HEXAL_AI_CONTEXT.md`.

---

## 3.1.0 — 14 décembre 2026 — The French Intelligent Programming Ecosystem

### Installateur Windows moderne sans droits administrateur & Confiance Windows
- **Refonte complète de `HEXAL-3.1.0-Setup.exe`** (`installer/hexal_setup.cpp`, `hexal_setup.rc`, `hexal.ico`, `asInvoker.manifest`) : assistant moderne 8 étapes aux couleurs HEXAL (sombre/indigo, coins arrondis, barre de progression, cases de sélection de composants Qt 6 / 3D / Docs / Exemples / VS Code, 100 % en français).
- **Zéro droit administrateur requis par défaut** : manifeste Win32 `asInvoker` intégré sur `hexal.exe` et `HEXAL-3.1.0-Setup.exe`, installation standard dans `%LOCALAPPDATA%\Programs\HEXAL\`, données et plugins utilisateur dans `%LOCALAPPDATA%\HEXAL\`, mise à jour exclusive du PATH utilisateur avec dédoublonnage et nettoyage ciblé des anciens chemins.
- Nouvelle commande **`hexal environnement [--corriger] [--format json]`** pour auditer et réparer les conflits de PATH.
- Architecture de confiance transparente : métadonnées `VERSIONINFO 3.1.0.0`, script de signature Authenticode + horodatage RFC 3161 (`packaging/windows/signer-authenticode.ps1`), `SHA256SUMS.txt`, guide honnête `docs/securite/signature-smartscreen.md` et workflow GitHub Releases `.github/workflows/release.yml`.

### Francisation intégrale & 48 diagnostics pédagogiques détaillés
- Extension du catalogue officiel à **48 codes** (`E1001..E3103`, `W3101..W3108`, `O3101`) avec titres, causes, suggestions sensibles aux accents, solutions et fiches consultables via `hexal documentation erreurs [CODE]`.
- Validation automatisée de **70 scénarios de diagnostics distincts** en français humain et JSON (`tests/test_50_diagnostics.js`).
- Ajout du glossaire officiel français (`docs/glossaire.md`) et conservation d'une documentation anglaise synthétique (`docs/en/README.md`).

### Référence IA canonique anti-dérive
- Création de **`HEXAL_AI_CONTEXT.md`** (40 sections complètes couvrant les 31 modules et la syntaxe complète) et **`AGENTS.md`** à la racine du dépôt (synchronisés avec `docs/ai/HEXAL_AI_CONTEXT.md` et le serveur MCP `hexal://context`).
- Ajout du validateur CI **`tests/valider_ai_context.js`** vérifiant la version, la correspondance exacte de chaque module/fonction contre `hexal documentation --format json` et l'exécution réelle des exemples embarqués.

### 15 nouvelles fonctionnalités majeures du langage et de l'écosystème (31 modules standard)
1. **Pattern matching avancé** (`selon` / `cas` : déstructuration de variantes et tuples, joker `_`, gardes `si`, contrôle d'exhaustivité `W3104`).
2. **Types natifs `Resultat<T, E>` et `Option<T>`** (`Succes`, `Echec`, `Quelque`, `Aucun`, `.est_succes()`, `.deballer()`, `.deballer_ou()`, `.transformer()`, `.et_puis()`, rétrocompatible avec les énumérations utilisateur).
3. **Asynchrone avancé** : alias `async`/`await`, `concurrence.avec_delai`, `concurrence.selectionner`, `concurrence.jeton_annulation`, `concurrence.tache_courante_annulee`, `concurrence.ordonnanceur_infos`.
4. **Canaux bornés & non bornés** : `concurrence.creer_canal(capacite)` avec contre-pression, `.envoyer()`, `.essayer_envoyer()`, `.recevoir()`, `.recevoir_delai()`, `.essayer_recevoir()`, `.fermer()`.
5. **Module `evenements`** : bus d'événements typé thread-safe (`creer_bus`, `bus_global`, `.declarer`, `.abonner`, `.abonner_une_fois`, `.desabonner`, `.emettre` avec isolation des erreurs, `.historique`).
6. **Macros contrôlées de compilation** (`macro nom(x) => expr` et macros de bloc, expansion hygiénique `MacroExpander`, profondeur max 32 `E2015`, vérification arité `E2016`, protection `E2017`).
7. **Tests natifs & couverture réelle** : `tester "nom" ... verifier cond [, msg] ... fin` et `hexal tester --couverture` mesurant les lignes réellement exécutées par la VM (`SET_LINE`).
8. **Mémoire & ressources déterministes (RAII)** : `avec expr comme r faire ... fin` (`__fermer_ressource` garanti en sortie normale et exception), détection statique `W3105`, compteurs ARC en temps réel `systeme.stats_memoire()` et `hexal lancer --diagnostic-memoire`.
9. **Module `configuration`** : analyseur/sérialiseur TOML complet, JSON, profils (`[profils.<nom>]`, `HEXAL_ENV`), surcharges ENV (`prefixe_env`), valeurs par défaut et validation de schéma (`ErreurConfiguration`).
10. **Générateur automatique de documentation** : `hexal documentation generer [source] [--sortie dir]` générant un site Markdown et HTML complet.
11. **Architecture officielle de plugins** : `hexal plugin creer|installer|lister|inspecter|supprimer` (`plugin.toml`, vérification ABI, empreinte SHA-256, installation sans droits admin, résolution transparente par `importer`).
12. **Rechargement à chaud contrôlé** : `hexal surveiller <app.hex> [--cycles N]` + Qt 6 `QFileSystemWatcher` (`vue.activer_rechargement_chaud()`, `vue.recharger()`, `interface.surveiller_style()`).
13. **Module `serialisation`** : JSON, TOML, format binaire versionné **`HXB1`** avec somme de contrôle **CRC32** et validation de plage de versions (`ErreurSerialisation`).
14. **Générateur de clients API OpenAPI 3.0 / 3.1** : `hexal api generer <spec.yaml|json> [--sortie client.hex]` générant un client HEXAL typé utilisant `Resultat`.
15. **Analyse statique avancée** (`hexal analyser --complet`) : code mort `W3106`, imports inutilisés `W3107`, ressources non fermées `W3105`, risques concurrence `W3108`, concaténation en boucle `O3101`, sécurité `SEC001..SEC007`.
- **5 nouveaux tutoriels exécutables** (`31` à `35`, total **35 tutoriels** VM + natif x86-64) et extension VS Code **`3.1.0`** (`hexal-language-3.1.0.vsix`).

---

## 3.0.0 — 13 décembre 2026 — The Intelligent Native Development Ecosystem

### Système de diagnostics multilingues exceptionnels & corrections automatiques
- Refonte complète du moteur de diagnostics (`src/common/diagnostic.hpp` / `diagnostic.cpp`) : 5 niveaux de gravité (`Erreur`, `Avertissement`, `Information`, `Conseil`, `Optimisation`), catalogue structuré complet (`E1001..E3103`, `W3101..W3103`), explications pédagogiques détaillées, actions recommandées, extraits de code soulignés et liens de documentation.
- Support natif de **4 langues** : français par défaut (`fr`), anglais (`en`), espagnol (`es`) et allemand (`de`) via `--langue` ou `HEXAL_LANG` (codes d'erreur invariables).
- Suggestions orthographiques intelligentes par distance de Levenshtein UTF-8 insensible aux accents (`resultat` → `résultat`) sur les variables, fonctions, types et membres de modules, + détection des variables locales inutilisées (`W3101`), blocs `attraper` vides (`W3102`) et appels `asynchrone` non attendus (`W3103`).
- Nouvelle commande `hexal corriger <fichier.hex>` avec aperçu diff obligatoire avant application (`--appliquer` / `--oui`), sans jamais modifier silencieusement le code.

### Architecture AI-Native & Serveur MCP Officiel (`hexal mcp`)
- Exports machine-readable versionnés (`schema_version: "3.0.0"`) : `hexal analyser`, `hexal ast`, `hexal types`, `hexal diagnostics`, `hexal documentation` (`--format json`).
- Serveur officiel **Model Context Protocol (MCP `2024-11-05`)** intégré dans `hexal mcp` : 10 outils (`hexal_project_inspect`, `hexal_compile`, `hexal_run`, `hexal_test`, `hexal_analyze`, `hexal_get_diagnostics`, `hexal_get_documentation`, `hexal_list_modules`, `hexal_inspect_function`, `hexal_create_project`) + 3 ressources (`hexal://modules`, `hexal://errors`, `hexal://context`), avec contrôles stricts de sécurité (`--racine`, `--lecture-seule`, `--sans-execution`, `--timeout`).
- Documentation dédiée aux agents IA (`docs/ai/HEXAL_AI_CONTEXT.md`, `MCP_GUIDE.md`, `INTEGRATIONS_IA.md`, schémas JSON).

### Réseau 3.0, API REST, Sécurité Auth, XML & IA (28 modules standard)
- Enrichissement de `reseau` : verbes `patch`, `head`, `options`, options nommées (`params`, `cookies`, `entetes`, `json`, `formulaire`, `multipart`, `timeout_ms`, `retries`, `lever_erreur`), propriétés ergonomiques `reponse.succes`, `reponse.erreur`, `reponse.json()`, `reponse.texte()`, et primitives bas niveau `tcp_connecter`, `tcp_ecouter`, `udp_creer`, `resoudre_dns`.
- Nouveau module **`serveur`** : framework API REST natif avec routes dynamiques `:param`, paramètres de requête, analyse JSON automatique (`req["donnees"]`), middlewares (`app.utiliser`), gestionnaire d'erreurs global, réponses `reponse_json`/`reponse_texte`/`reponse_erreur`.
- Nouveau module **`auth`** : JWT HS256 (RFC 7519) (`jwt_creer`, `jwt_verifier`, `jwt_decoder`), OAuth 2.0 PKCE S256 (RFC 7636) (`pkce_generer`, `oauth2_url_autorisation`), gestion sécurisée des secrets (`secret_env`, `masquer_secret`).
- Nouveau module **`xml`** : analyseur XML 1.0 à descente récursive, sérialiseur indenté, `chercher` et `chercher_tout`.
- Nouveau module **`ia`** : conversations structurées, schémas d'outils, constructeurs et appelants HTTP OpenAI/Gemini/Anthropic/Ollama, analyseur streaming SSE (`analyser_flux_sse`) et client stdio MCP (`mcp_appeler`).

### Moteur 3D OpenGL modulaire optionnel (`graphique3d` / `hexal_3d.dll`)
- Nouveau plugin dynamique `hexal_3d.dll` (`libhexal_3d.so` / `.dylib`) chargé **uniquement** lorsque `importer graphique3d` est utilisé (zéro surcoût pour les apps console et 2D).
- Scènes 3D accélérées OpenGL (`QOpenGLWidget` + shaders GLSL Blinn-Phong) + moteur logiciel Z-buffer pour capture PNG hors écran garantie (`capturer_image`), primitives (`cube`, `sphere`, `plan`, `cylindre`), chargeurs natifs **Wavefront `.obj`** et **glTF 2.0 (`.gltf`/`.glb`)**, lumières, matériaux/textures, particules, caméra orbitale et animations.
- Nouvelle application de démonstration **`HEXAL 3D Studio`** (`applications/hexal_3d_studio/`).

### Optimiseur IR 3.0, Cache Incrémental, Sécurité & Distribution Autonome
- Optimiseur IR 3.0 (`src/ir/ir_opt.cpp`) : élimination de sous-expressions communes par bloc de base (CSE), élimination d'allocations pures inutilisées et boucle DCE à point fixe + suite de benchmarks reproductibles (`benchmarks/`).
- Analyseur statique de sécurité **`hexal securite analyser`** (`SEC001..SEC007`) et gestionnaire de paquets avec empreintes SHA-256 (`hexal.lock`, `hexal dependances`, `hexal supprimer`).
- Cache incrémental SHA-256 (`.hexal_cache/`), commande `hexal diagnostic`, empaquetage intelligent `hexal publier` (`--format dossier|zip`, `--certificat`), manifeste `manifeste_distribution.json` et `hexal verifier-integrite`.
- **Installateur Windows 100 % autonome `HEXAL-3.0.0-Setup.exe`** (charge embarquée auto-extractible incluant `hexal.exe`, `hexal_qt6.dll`, `hexal_3d.dll`, runtime Qt 6 complet, documentation et VS Code 3.0.0 VSIX), plus scripts `.deb`/`.rpm` Linux et `.dmg` macOS et CI multiplateforme.
- Documentation complète bilingue **français + anglais** et **30 tutoriels progressifs exécutables**.

---

## 2.0.0 — 13 décembre 2026

### Système graphique Qt 6 complet (Qt Widgets + Qt Quick/QML)
- **Nouvelle architecture d'extension graphique native pluggable** via une ABI C pure (`src/runtime/hx_gui_abi.h`, version ABI `200`) : `hexal_qt6.dll` (`libhexal_qt6.so` / `.dylib`) est chargée dynamiquement uniquement si le programme importe un module graphique/média/SQL, préservant des exécutables console 100 % autonomes sans DLL.
- **Nouveau module `interface` (Qt 6 Widgets + Qt Quick/QML)** :
  - Fenêtres principales (`creer_fenetre`), secondaires et modales (`creer_fenetre_secondaire`).
  - 20+ widgets natifs : `texte`, `bouton`, `champ_texte`, `zone_texte`, `case_a_cocher`, `bouton_radio`, `liste_deroulante`, `onglets`, `barre_menus`, `barre_outils`, `menu`, `tableau`, `liste`, `arborescence`, `image`, `separateur`, `barre_progression`, `slider`, `selecteur_date`, `compteur`.
  - Système de mise en page complet : `colonne`, `ligne`, `grille` (`ajouter_grille`), `conteneur`, `carte`, `zone_defilement`, `pile_vues`, `separateur_redimensionnable`, marges, espacements, étirement.
  - Design system intégré : thèmes `sombre`, `clair` et personnalisés par dictionnaire, ombres, opacité, coins arrondis, feuilles de style QSS.
  - Moteur d'animations natif (`QPropertyAnimation`/`QVariantAnimation`) : `animer(...)`, 7 courbes d'accélération, séquences (`animer_sequence`) et groupes parallèles (`animer_parallele`).
  - **Qt Quick / QML** : `creer_vue_qml`, `widget_qml`, pont bidirectionnel `HexalQmlBridge` (`definir_propriete`, `obtenir_propriete`, `connecter_signal`, `appeler_qml`).
  - Boîtes de dialogue natives (`message`, `confirmer`, `saisir_texte`, `choisir_fichier`, `enregistrer_fichier`, `choisir_dossier`, `choisir_couleur`), raccourcis clavier (`raccourci`), glisser-déposer, accessibilité, minuteurs et exécution thread-safe sur le thread UI (`interface.executer_sur_ui`).
- **Arrêt propre garanti du runtime Qt 6** via `hx_extension_shutdown()` appelé avant la fin du processus (`hx_runtime_shutdown()`), évitant toute corruption lors du déchargement DLL.

### 10 nouveaux modules standard & intégration OS approfondie (23 modules au total)
- Nouveaux modules : `fenetres`, `notifications`, `presse_papiers` (texte & images, avec repli Win32 console), `audio` (Qt Multimedia + bip système), `images` (`QImage`/`QPainter`), `graphique` (canvas 2D + graphiques barres, courbes, camembert + export PNG), `base_de_donnees` (SQLite 3 réel via `Qt6::Sql QSQLITE` avec requêtes préparées et transactions), `temps` (`chronometre`, `utc`, `monotone_ms`, `formater`), `processus` (`executer`, `lancer`, `pid_courant`, `terminer`), `ffi` (chargement dynamique de bibliothèques C et extensions HEXAL).
- Enrichissement des modules existants :
  - `systeme` : `infos_materiel`, `utilisateur`, `repertoires`, `pid`, `permissions`, `definir_permissions`.
  - `fichiers` : `metadonnees`, `lire_octets`, `ecrire_octets`, `surveiller` (observateur temps réel), `lire_async`, `ecrire_async`.
  - `reseau` : `get_async`, `post_async`, `telecharger`, client **WebSocket RFC 6455** (`ws_connecter`, `ws_envoyer`, `ws_recevoir`, `ws_fermer`).
  - `concurrence` : `attendre_delai`, `annuler`, `est_annulee`, `est_terminee`, `pool_lancer`.

### Évolutions du langage, du compilateur et des performances
- Ajout des fonctions asynchrones natives (`asynchrone fonction ... fin`) et de l'opérateur `attendre expr`.
- Ajout de `IROp::MAKE_KWARGS` (support universel des arguments nommés dans la VM et le code machine natif x86-64 pour toutes les fonctions, méthodes et API Qt).
- Résolution contextuelle du mot-clé `interface` : `interface Nom ... fin` (déclaration POO) coexiste sans conflit avec `importer interface` / `interface.lancer()`.
- Amélioration du parser sur la désambiguïsation ternaire `a si cond sinon b` à l'intérieur des appels multilignes contenant des fermetures blocs.
- Optimisations IR supplémentaires (`--release` / niveau 2) : simplification `x*0`/`0+x`/`1*x`, fusion peephole `NON + SAUT_SI_FAUX/VRAI`, propagation de copies locales, inlining contrôlé des fonctions feuilles.
- Conservation intégrale du backend natif x86-64 indépendant (0 génération C++).

### Débogueur DAP, Extension VS Code 2.0.0, CLI, Packaging & Installateur
- Nouveau serveur **DAP** (`hexal dap`) : points d'arrêt, pas à pas, inspection des variables locales/globales, pile d'appels, évaluation d'expressions, arrêt sur exceptions.
- Extension VS Code **2.0.0** (`vscode-hexal/hexal-language-2.0.0.vsix`) avec débogage intégré, aperçu graphique en direct, assistant de 7 modèles de projets et LSP enrichi.
- CLI modernisée : exécution directe `hexal main.hex`, 7 modèles de projets (`console`, `widgets`, `quick`, `bibliotheque`, `api`, `serveur`, `multiplateforme`), packager `hexal publier` (avec déploiement Qt `windeployqt`), `hexal nettoyer`, `hexal mettre-a-jour`.
- Nouvel installateur natif Windows **`HEXAL-2.0.0-Setup.exe`** (interface Win32 + mode silencieux, `PATH` sans doublons, réparation, désinstallation propre).
- 4 applications graphiques réelles de démonstration (`HEXAL Calculator`, `HEXAL Notes`, `HEXAL Dashboard`, `HEXAL File Explorer`) et 26 tutoriels progressifs exécutables.

### Compatibilité 1.0.0 → 2.0.0
- 100 % rétrocompatible avec HEXAL 1.0.0 et HEXAL 0.5.0 : l'intégralité des tests de régression 1.0.0 passe sans modification.

---

## 1.0.0 — 13 décembre 2026

### Backend natif indépendant (rupture architecturale majeure)
- **Suppression totale du générateur C++ et de toute dépendance à MSVC/GCC/Clang/LLVM lors de la compilation des programmes HEXAL.**
- Création de la représentation intermédiaire **HEXAL IR**, optimiseur IR, encodeur et générateur de code machine x86-64 propriétaire, éditeur de liens Windows PE32+ autonome, émetteurs Linux ELF64 et macOS Mach-O 64, VM IR partageant le runtime ARC.
- Système de types statique/inféré complet, POO (`classe`, `herite`, `interface`, `structure`, `enumeration`), exceptions typées, 12 modules standard, manifeste `hexal.toml`, serveur LSP natif et extension VS Code 1.0.0.

## 0.5.0 — 13 décembre 2026
- Ajout des annotations de types et de l'analyseur statique initial.

## 0.4.0
- Première génération de programmes natifs via C++ généré.
