# Journal des modifications — HEXAL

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
