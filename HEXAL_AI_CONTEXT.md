# HEXAL_AI_CONTEXT.md — Référence officielle pour agents IA

> **Version exacte** : `3.0.3` (« Fiabilisation intégrale du langage et de son écosystème »)
> **Source de vérité** : générée et vérifiée automatiquement contre `hexal documentation --format json`, `hexal modules verifier` et la suite CI `tests/valider_ai_context.js`.
> **Règle absolue pour tout agent IA** : n'invente JAMAIS de mot-clé, de module, de fonction ni de méthode d'instance qui ne figure pas dans ce document ou dans `hexal documentation --format json`. Vérifie toujours ton code avec `hexal verifier` / `hexal analyser --complet`.

---

## 1. Présentation de HEXAL

HEXAL est un langage de programmation généraliste à syntaxe française, doté :
- d'une machine virtuelle IR rapide (`hexal fichier.hex`),
- d'un compilateur natif **x86-64 indépendant** produisant des exécutables Windows PE, Linux ELF et macOS Mach-O **sans générer de C++ ni appeler MSVC/GCC/Clang/LLVM/Python**,
- d'une gestion mémoire automatique par comptage de références atomique (**ARC**) avec **collecteur de cycles Bacon-Rajan** (`systeme.collecter_cycles()`), nettoyage garanti des callbacks Qt 6/3D et gestion déterministe RAII (`avec ... comme ... faire ... fin`),
- d'une bibliothèque standard de **31 modules certifiés** (vérifiables à tout moment via `hexal modules verifier` — console, réseau, HTTP/REST, WebSocket, SQLite, Qt 6 Widgets & QML, moteur 3D OpenGL VAO/VBO + Viewport 3D intégré Qt 6, événements, configuration TOML/JSON, sérialisation HXB1 + CRC32, cryptographie, concurrence),
- d'un écosystème complet pour humains et agents IA : diagnostics français détaillés (`E1xxx..O3101`), **LSP**, **DAP**, **MCP**, générateur de documentation, gestionnaire de plugins, générateur OpenAPI et rechargement à chaud contrôlé.

## 2. Version exacte

- Version unique (`VERSION`, compilateur, runtime, stdlib, Qt 6, 3D, CLI, LSP, DAP, MCP, installateur, VS Code) : **`3.0.3`**
- ABI des extensions natives : **`v200`**
- Nombre de modules standard officiels (calculé automatiquement depuis le runtime) : **`31`**
- Catalogue de diagnostics officiels : **50 codes** (`E1001..E1003`, `E2001..E2010`, `E2015..E2017`, `E3001..E3038`, `E3101..E3103`, `W3101..W3108`, `O3101`) + **7 règles sécurité** (`SEC001..SEC007`)

## 3. Installation

### Windows 10/11 (x86-64) — Sans droits administrateur par défaut
- Exécuter `HEXAL-3.0.3-Setup.exe` (manifeste `asInvoker`, aucune élévation UAC requise).
- Dossier d'installation utilisateur par défaut : `%LOCALAPPDATA%\Programs\HEXAL\`.
- Données, cache et plugins utilisateur : `%LOCALAPPDATA%\HEXAL\`.
- Ajoute automatiquement `%LOCALAPPDATA%\Programs\HEXAL` au **PATH utilisateur** (jamais le PATH système par défaut).
- Mode silencieux : `HEXAL-3.0.3-Setup.exe --silencieux [--dossier <chemin>] [--sans-qt] [--sans-3d] [--sans-docs] [--sans-exemples] [--sans-vscode]`
- Réparation / désinstallation : `--reparer` / `--desinstaller` (préserve les projets personnels et les entrées PATH tierces).
- Après installation, ouvrir un **nouveau** terminal PowerShell normal et vérifier avec `hexal version --detail`, `hexal environnement` et `hexal diagnostic`.

### Linux (x86-64)
- Paquet Debian/Ubuntu : `sudo dpkg -i hexal_3.0.3_amd64.deb`
- Paquet RPM (Fedora/RHEL) : `sudo rpm -i hexal-3.0.3-*.rpm`
- Ou compilation source : `./construire-linux.sh`

### macOS (ARM64 / x86-64)
- Image disque : `HEXAL-3.0.3-macos-arm64.dmg`
- Ou compilation source : `./construire-macos.sh`

## 4. Commandes CLI officielles

| Commande | Rôle |
|---|---|
| `hexal <fichier.hex> [args...]` | Exécute directement un programme HEXAL |
| `hexal lancer <fichier.hex> [--diagnostic-memoire]` | Exécute via la VM IR (avec rapport mémoire ARC optionnel) |
| `hexal verifier <fichier.hex> [--langue fr\|en\|es\|de]` | Vérification lexicale, syntaxique, macros et typage statique (`E3037`, `E3038`, arité, etc.) |
| `hexal compiler <fichier.hex> [-o sortie] [--release\|--debug] [--cible windows\|linux\|macos] [--sans-cache]` | Compile en exécutable natif x86-64 indépendant |
| `hexal construire` | Construit le projet défini dans `hexal.toml` |
| `hexal publier [--cible ...] [--format dossier\|zip]` | Empaquete une application distribuable avec `manifeste_distribution.json` et SHA-256 |
| `hexal verifier-distribution <dossier>` | Vérifie l'intégrité SHA-256 d'un dossier publié |
| `hexal nouveau <nom> [--modele console\|widgets\|quick\|3d\|serveur\|api\|bibliotheque]` | Crée un projet exécutable prêt à l'emploi |
| `hexal tester [fichier_ou_dossier] [--couverture]` | Exécute les tests (fichiers et blocs `tester "..."`) avec couverture réelle ligne par ligne |
| `hexal modules verifier [--dossier <dir>] [--format json\|texte] [--rapport-md <f>] [--rapport-json <f>]` | Exécute les tests réels des 31 modules standard et produit la matrice de fiabilité officielle |
| `hexal modules rapport [--format json\|texte]` | Inventaire réel des modules enregistrés et de leurs états |
| `hexal analyser <fichier.hex> [--complet] [--format json]` | Analyse statique complète (AST, types, code mort, ressources, concurrence, perf, sécurité) |
| `hexal diagnostics <fichier.hex> [--format json] [--langue fr\|en\|es\|de]` | Exporte les diagnostics structurés |
| `hexal corriger <fichier.hex> [--appliquer]` | Prévisualise ou applique les corrections automatiques sûres |
| `hexal ast <fichier.hex>` / `hexal types <fichier.hex>` | Exporte l'AST ou la table des types en JSON |
| `hexal documentation [--format json] [--module <nom>]` | Exporte la référence exacte des 31 modules |
| `hexal documentation generer [source] [--sortie dossier]` | Génère une documentation Markdown + HTML depuis les commentaires `#` / `##` |
| `hexal documentation erreurs [CODE]` | Affiche le catalogue ou la fiche détaillée d'un code d'erreur |
| `hexal plugin creer\|installer\|lister\|inspecter\|supprimer` | Gestionnaire de plugins utilisateur (`plugin.toml`, ABI, SHA-256) |
| `hexal api generer <spec.yaml\|json> [--sortie client.hex]` | Génère un client HEXAL typé depuis OpenAPI 3.0 / 3.1 |
| `hexal surveiller <fichier.hex> [--cycles N]` | Rechargement à chaud contrôlé sur modification de fichier |
| `hexal formater <fichier.hex> [--ecrire]` | Formate le code source HEXAL |
| `hexal securite analyser [cible] [--format json]` | Audit de sécurité (`SEC001..SEC007`) |
| `hexal environnement [--corriger] [--format json]` | Audite le PATH, détecte conflits/doublons et propose une correction |
| `hexal diagnostic` | Vérifie compilateur, runtime, Qt 6, 3D, PATH et outils |
| `hexal version [--detail]` | Affiche la version unique (`3.0.3`) et les composants chargés |
| `hexal lsp` / `hexal dap` / `hexal mcp [--racine dir] [--lecture-seule] [--sans-execution]` | Serveurs IDE et IA |
| `hexal installer <paquet>` / `hexal nettoyer` / `hexal aide` | Gestion des paquets, cache et aide |

> **Note PowerShell** : on exécute un fichier avec `hexal programme.hex` (et non `programme.hex`). Les jokers `*` ne sont pas développés automatiquement par HEXAL et renvoient un diagnostic explicite `E1002`.

## 5. Syntaxe complète

- Les blocs s'ouvrent par un mot-clé dédié (`alors`, `faire`, `fonction`, `classe`, `structure`, `interface`, `enumeration`, `selon`, `essayer`, `tester`, `macro`) et se ferment **toujours** par **`fin`**.
- Les instructions sont séparées par des retours à la ligne (ou `;`).
- Commentaires : `# commentaire` ; commentaires de documentation : `## documentation` (supporte `@exemple`).
- Chaînes formatées : `f"Bonjour {nom}, 2+2={2 + 2}"`, chaînes multilignes : `"""..."""`.
- Opérateurs arithmétiques : `+`, `-`, `*`, `/`, `//` (division entière), `%`, `**` (puissance).
- Comparaisons : `==`, `!=`, `<`, `<=`, `>`, `>=`, `dans`, `pas dans`.
- Logiques : `et`, `ou`, `non` (et `!`).
- Coalescence nulle : `a ?? b`.
- Affectations composées : `=`, `+=`, `-=`, `*=`, `/=`, `//=`, `%=`, `**=`.

## 6. Variables

```hexal
variable nom = "Aaron"
variable age: entier = 20
variable (x, y) = (10, 20)
variable dyn: auto = nul
dyn = "peut changer de type"
age += 1
```

## 7. Constantes

Les constantes sont vérifiées immuables à la compilation (`E3005` en cas de réaffectation) :

```hexal
constante VERSION_APP: texte = "3.0.3"
constante MAX_ESSAIS: entier = 3
```

## 8. Types (y compris `Resultat<T, E>`, `Option<T>` et `.vers_texte()`)

Types intégrés :
- Primitifs : `entier` (64 bits signé), `decimal` (IEEE-754 64 bits), `nombre` (entier ou decimal), `texte` (UTF-8), `booleen` (`vrai` / `faux`), `nul`, `auto`, `tout`.
- Collections : `liste`, `liste<T>`, `dictionnaire`, `dictionnaire<K, V>`, `tuple`, `ensemble`.
- Optionnels et erreurs explicites :
  - `T?` (type optionnel nullable)
  - **`Resultat<T, E>`** : variantes natives `Succes(valeur)` et `Echec(erreur)`
  - **`Option<T>`** : variantes natives `Quelque(valeur)` et `Aucun`
- Alias de types : `type Identifiant = entier`.
- Conversions explicites : `entier(x)`, `decimal(x)`, `nombre(x)`, `texte(x)`, `booleen(x)`, `liste(x)`, `tuple(x)`, `ensemble(x)`.
- **Méthode universelle `.vers_texte()`** (HEXAL 3.0.3) : disponible sur **toutes** les valeurs (`entier`, `decimal`, `booleen`, `texte`, `nul`, collections, objets, handles).
- **Séparation d'espaces de noms `importer texte` vs `texte(...)`** (HEXAL 3.0.3) : importer le module `texte` ne masque **jamais** la fonction native `texte(x)` ; `texte.majuscules("abc")` résout le module, `texte(42)` résout la fonction de conversion, et une variable locale `variable texte = "ok"` reste autorisée en parallèle (en VM comme en compilation native x86-64).

Méthodes disponibles sur `Resultat<T, E>` et `Option<T>` :
- `.est_succes()`, `.est_echec()`, `.est_quelque()`, `.est_aucun()`
- `.deballer()` (lève `ErreurDeballage` sur `Echec`/`Aucun`), `.deballer_ou(defaut)`, `.deballer_erreur()`
- `.transformer(fn)` (map sur `Succes`/`Quelque`), `.et_puis(fn)` (flatMap/chaînage)
- `.variante()`, `.valeur()`, `.erreur()`, `.vers_texte()`

## 9. Fonctions et Macros contrôlées

- Déclaration : `fonction nom(a: entier, b: entier = 10) -> entier ... fin`
- Paramètres nommés : `f(b = 3, a = 1)`
- Fonctions anonymes, fermetures & **fonctions locales récursives** : `fonction(x) retourner x * 2 fin` (une `fonction` déclarée dans une autre fonction capture automatiquement sa propre cellule et peut s'appeler récursivement).
- **Macros contrôlées** :
  - Macro d'expression : `macro carre(x) => (x) * (x)`
  - Macro de bloc : `macro inc2(cible) ... fin`
  - Expansion hygiénique à la compilation, arité vérifiée (`E2016`), profondeur limitée à 32 (`E2015`), protection bloc-comme-expression (`E2017`).

## 10. Conditions et Pattern Matching (`selon` / `cas`)

- Conditions : `si cond alors ... sinonsi cond2 alors ... sinon ... fin`
- **Pattern Matching avancé** :
  - Valeurs littérales, motifs multiples (`cas 1, 2, 3`), joker (`cas _`),
  - Déstructuration de variantes (`cas Succes(v)`, `cas Echec(msg)`, `cas Quelque(x)`, `cas Aucun`, `cas Forme.Cercle(r)`),
  - Déstructuration de tuples (`cas (x, y)`, `cas (x, _)`),
  - Gardes conditionnelles (`cas Succes(v) si v > 10`),
  - Branche par défaut (`sinon` ou `defaut`),
  - Vérification d'exhaustivité statique (`W3104` si une variante de `Resultat`, `Option` ou d'une énumération manque).

## 11. Boucles

- Parcours de collection : `pour x dans collection faire ... fin` ou `pour chaque x dans collection faire ... fin`
- Boucle compteur : `pour i de 0 a 10 faire ... fin` ou `pour i de 0 a 10 pas 2 faire ... fin` (borne `de a` inclusive : `pour i de 1 a 5 faire` produit `1, 2, 3, 4, 5`).
- Conditionnelle : `tantque cond faire ... fin`
- Répétition fixe : `repeter 5 fois ... fin`
- Contrôle : `arreter` (sortie), `continuer` (itération suivante).

## 12. Exceptions, Mémoire ARC et Gestion déterministe (`avec`)

- Gestion des exceptions : `essayer ... attraper [err[: TypeErreur]] ... enfin ... fin` et `lever "message"` ou `lever ErreurValeur("détail")`.
- Hiérarchie native d'erreurs : `Erreur`, `ErreurType`, `ErreurValeur`, `ErreurIndice`, `ErreurCle`, `ErreurDivisionZero`, `ErreurFichier`, `ErreurReseau`, `ErreurSysteme`, `ErreurFormat`, `ErreurAssertion`, `ErreurAttribut`, `ErreurDeballage`, `ErreurConfiguration`, `ErreurSerialisation`, `ErreurDelai`, `ErreurEtat`.
- Attributs sur un objet erreur intercepté : `.type`, `.message`, `.fichier`, `.ligne`, `.trace`, `.vers_texte()`.
- **Mémoire ARC + Collecteur de cycles (HEXAL 3.0.3)** :
  - Libération déterministe lors du déroulement des exceptions (interceptées ou non), y compris les fermetures et callbacks Qt 6/3D.
  - Collecteur de cycles Bacon-Rajan exécuté automatiquement à la fermeture du runtime et déclenchable à la demande via `systeme.collecter_cycles() -> entier`.
  - Statistiques ARC en direct : `systeme.stats_memoire()` et `hexal lancer --diagnostic-memoire`.
- **Gestion déterministe RAII** :
  ```hexal
  avec ressource comme r faire
      # r.fermer() est garanti d'être appelé même en cas d'exception
  fin
  ```

## 13. Classes

- Syntaxe : `classe Nom [herite Parent] [implemente I1, I2] ... fin`
- Attributs : `[prive|public] [variable|attribut] nom: Type [= defaut]` (les champs assignés dans `constructeur` via `moi.champ = ...` sont également reconnus statiquement).
- Constructeur : `constructeur(...) ... fin`
- Méthodes : `[prive|public] [async|asynchrone] fonction nom(...) -> Type ... fin`
- Instance courante : `moi`, classe parente : `super`.

## 14. Structures et Énumérations

- `structure Point` : champs typés + méthodes optionnelles, constructeur automatique par champs.
- `enumeration Forme` : variantes simples (`Point`) ou avec données associées (`Cercle(rayon)`, `Rectangle(largeur, hauteur)`), utilisées directement dans `selon`.

## 15. Interfaces

- `interface Parlable` avec signatures de méthodes vérifiées statiquement (`E3019` si une classe `implemente` sans définir toutes les méthodes).

## 16. Modules et Plugins

- **31 modules standard** intégrés directement dans le runtime (certifiés par `hexal modules verifier`, matrice générée dans `HEXAL_MODULES_AUDIT.md`).
- Modules locaux : fichiers `.hex` dans le même dossier ou `src/`.
- **Plugins officiels** : dossiers contenant `plugin.toml` et `plugin.hex`, installés dans l'espace utilisateur (`%LOCALAPPDATA%\HEXAL\plugins`, `~/.hexal/plugins`, `HEXAL_PLUGINS_DIR` ou `plugins_hexal/`) sans droits administrateur.

## 17. Imports

- `importer math` (accès `math.racine(16)`)
- `importer math comme m` (alias local — appeler `m(...)` est détecté statiquement par `E3037`)
- `depuis math importer racine, PI` (import sélectif)
- `importer texte` coexiste sans collision avec la conversion native `texte(x)`

## 18. Collections

- **Liste** : `[1, 2, 3]` — méthodes : `.longueur()`, `.ajouter(x)`, `.inserer(i, x)`, `.retirer(i)`, `.depiler()`, `.supprimer(x)`, `.contient(x)`, `.indice(x)`, `.trier([cmp])`, `.inverser()`, `.copier()`, `.vider()`, `.joindre([sep])`, `.filtrer(fn)`, `.transformer(fn)`, `.reduire(fn, init)`, `.vers_texte()`, slicing `l[1:3]`.
- **Dictionnaire** : `{"cle": "val"}` — méthodes : `.longueur()`, `.cles()`, `.valeurs()`, `.paires()`, `.obtenir(k, [defaut])`, `.contient(k)`, `.supprimer(k)`, `.fusionner(d)`, `.copier()`, `.vider()`, `.vers_texte()`.
- **Tuple** : `(1, "a")` — méthodes : `.longueur()`, `.contient(x)`, `.vers_texte()` (immuable, indexable et déstructurable).
- **Ensemble** : `#{1, 2, 3}` — méthodes : `.longueur()`, `.ajouter(x)`, `.retirer(x)` / `.supprimer(x)`, `.contient(x)`, `.union(e)`, `.intersection(e)`, `.difference(e)`, `.vider()`, `.vers_texte()`.
- **Chaîne (`texte`)** : indexation, slicing `s[0:4]`, concaténation `+`, méthodes d'instance `.longueur()`, `.majuscules()`, `.minuscules()`, `.nettoyer()`, `.nettoyer_gauche()`, `.nettoyer_droite()`, `.contient(sous)`, `.commence_par(p)`, `.finit_par(p)`, `.trouver(sous)`, `.remplacer(a, b)`, `.decouper([sep])`, `.joindre(liste)`, `.caracteres()`, `.inverser()`, `.est_numerique()`, `.formater(...)`, `.vers_texte()`, plus les 18 fonctions du module `texte`.

## 19. Programmation asynchrone

- Déclaration : `asynchrone fonction f(...)` ou `async fonction f(...)` (renvoie une tâche native).
- Attente : `attendre tache` ou `await tache`.
- Fonctions du module `concurrence` :
  - `concurrence.avec_delai(tache_ou_fn, ms)` -> renvoie `Resultat<T, texte>` (`Succes(v)` ou `Echec("Délai...")`)
  - `concurrence.attendre_delai(tache, ms)` -> renvoie la valeur ou `nul`
  - `concurrence.selectionner(liste_taches, [delai_ms])` -> renvoie `{"indice": i, "valeur": v}`
  - `concurrence.jeton_annulation()` -> méthodes `.annuler([raison])`, `.est_annule()`, `.raison()`, `.verifier()`
  - `concurrence.tache_courante_annulee()` -> `booleen`
  - `concurrence.ordonnanceur_infos()` -> `{"taches_lancees", "taches_actives", "taches_terminees", "taches_annulees"}`

## 20. Concurrence, Canaux et Événements

- Module **`concurrence`** (22 fonctions) : `lancer`, `attendre`, `attendre_tout`, `creer_verrou`, `verrouiller`, `deverrouiller`, `creer_canal`, `envoyer`, `recevoir`, `recevoir_delai`, `fermer_canal`, `est_canal_ferme`, `attendre_delai`, `avec_delai`, `selectionner`, `jeton_annulation`, `tache_courante_annulee`, `ordonnanceur_infos`, `annuler`, `est_annulee`, `est_terminee`, `pool_lancer`.
  - Méthodes d'instance sur **`Canal`** (`variable c = concurrence.creer_canal([capacite])`) : `.envoyer(v)`, `.essayer_envoyer(v)`, `.recevoir()`, `.recevoir_delai(ms)` (renvoie `Option`), `.essayer_recevoir()` (renvoie `Option`), `.fermer()`, `.est_ferme()`, `.taille()`, `.capacite()`, `.est_vide()`.
  - Méthodes d'instance sur **`JetonAnnulation`** (`variable j = concurrence.jeton_annulation()`) : `.annuler([raison])`, `.est_annule()`, `.raison()`, `.verifier()`.
- Module **`evenements`** (2 fonctions) : `creer_bus()`, `bus_global()`.
  - Méthodes d'instance sur **`BusEvenements`** : `.declarer(nom, [schema])`, `.abonner(nom, fn) -> entier`, `.abonner_une_fois(nom, fn) -> entier`, `.desabonner(id) -> booleen`, `.emettre(nom, [donnees]) -> {"emis": entier, "erreurs": liste}`, `.nombre_abonnes([nom]) -> entier`, `.historique([nom]) -> liste`, `.vider([nom])`.

## 21. Fichiers, Configuration et Sérialisation

- Module **`fichiers`** (25 fonctions) : `lire`, `lire_lignes`, `ecrire`, `ajouter`, `existe`, `est_fichier`, `est_dossier`, `supprimer`, `creer_dossier`, `supprimer_dossier`, `lister`, `copier`, `deplacer`, `taille`, `joindre_chemin`, `nom_fichier`, `dossier_parent`, `extension`, `chemin_absolu`, `metadonnees`, `lire_octets`, `ecrire_octets`, `surveiller`, `lire_async`, `ecrire_async`.
- Module **`configuration`** (4 fonctions) : `analyser_toml`, `serialiser_toml`, `charger`, `valider`. Supporte TOML, JSON, profils `[profils.<nom>]` (`HEXAL_ENV`), surcharges ENV (`prefixe_env`), valeurs par défaut et validation de schéma typé (`ErreurConfiguration`).
- Module **`serialisation`** (7 fonctions) : `vers_json`, `depuis_json`, `vers_toml`, `depuis_toml`, `encoder_binaire`, `decoder_binaire`, `valider_schema`. Format binaire versionné **`HXB1`** avec contrôle d'intégrité **CRC32**.
- Module **`json`** (4 fonctions) : `analyser`, `serialiser`, `lire_fichier`, `ecrire_fichier`.
- Module **`compression`** (5 fonctions) : `compresser`, `decompresser`, `crc32`, `compresser_fichier`, `decompresser_fichier`.

## 22. Réseau (TCP, UDP, DNS, WebSocket)

- Module **`reseau`** (24 fonctions) : `get`, `post`, `put`, `patch`, `supprimer`, `head`, `options`, `requete`, `get_async`, `post_async`, `telecharger`, `ws_connecter`, `ws_envoyer`, `ws_recevoir`, `ws_fermer`, `tcp_connecter`, `tcp_ecouter`, `udp_creer`, `resoudre_dns`, `creer_serveur_http`, `port_serveur`, `servir_une_requete`, `fermer_serveur`, `ecouter_http`.

## 23. Client HTTP

Chaque fonction HTTP (`reseau.get`, `reseau.post`, `reseau.put`, `reseau.patch`, `reseau.supprimer`, `reseau.head`, `reseau.options`, `reseau.requete`) renvoie un **dictionnaire** :
- `rep["statut"]` (`entier`), `rep["ok"]` (`booleen`), `rep["succes"]` (`booleen`), `rep["erreur"]` (`texte`), `rep["corps"]` (`texte`), `rep["entetes"]` (`dictionnaire`).
- Pour décoder du JSON : `json.analyser(rep["corps"])`.

## 24. Serveurs HTTP et API REST

- Module **`serveur`** (4 fonctions) : `creer`, `reponse_json`, `reponse_texte`, `reponse_erreur`.
- Méthodes d'instance sur **`ServeurHTTP`** (`variable app = serveur.creer()`) :
  - Routes : `.route(chemin, methode, fn)`, `.get(chemin, fn)`, `.post(chemin, fn)`, `.put(chemin, fn)`, `.patch(chemin, fn)`, `.supprimer(chemin, fn)` (alias `.delete`), `.routes() -> liste`.
  - Middlewares & erreurs : `.utiliser(fn)` (reçoit `req`, retourne `nul` pour continuer ou un dictionnaire réponse pour court-circuiter), `.gestionnaire_erreur(fn)`.
  - Cycle de vie : `.ecouter(port)` (persistant jusqu'à `Ctrl+C` ou `.arreter()`), `.lancer(port, [max_requetes])`, `.servir_une()`, `.port() -> entier`, `.journaliser(actif)`, `.fermer()` / `.arreter()`.
- Pour les tests automatisés, utiliser `port = 0` (port dynamique attribué par l'OS) et lire `app.port()`.

## 25. Bases de données (SQLite)

- Module **`base_de_donnees`** (2 fonctions) : `ouvrir(chemin_ou_memoire)`, `pilotes()`.
- Méthodes d'instance sur **`BaseSQLite`** (`variable bd = base_de_donnees.ouvrir(":memory:")`) :
  - `.executer(sql, [params]) -> entier` (lignes affectées)
  - `.requete(sql, [params]) -> liste<dictionnaire>`
  - `.debut_transaction() -> booleen`, `.valider() -> booleen`, `.annuler() -> booleen`
  - `.tables() -> liste<texte>`
  - `.fermer() -> booleen` (compatible `avec ... comme bd faire ... fin`).
- Toujours utiliser des requêtes paramétrées (`?`) pour éviter `SEC003`.

## 26. Interfaces graphiques (Qt 6 Widgets, QML & Catalogue complet des méthodes d'instance)

- Module **`interface`** (**58 fonctions**) : `version_qt`, `creer_fenetre`, `creer_fenetre_secondaire`, `lancer`, `quitter`, `traiter_evenements`, `executer_sur_ui`, `minuteur`, `differe`, `definir_theme`, `definir_style`, `surveiller_style`, `texte`, `bouton`, `champ_texte`, `zone_texte`, `case_a_cocher`, `bouton_radio`, `liste_deroulante`, `onglets`, `barre_outils`, `barre_menus`, `menu`, `tableau`, `liste`, `arborescence`, `image`, `separateur`, `barre_progression`, `slider`, `curseur`, `selecteur_date`, `compteur`, `colonne`, `layout_vertical`, `ligne`, `layout_horizontal`, `grille`, `layout_grille`, `conteneur`, `panneau`, `carte`, `zone_defilement`, `pile_vues`, `separateur_redimensionnable`, `dialogue_info`, `dialogue_avertissement`, `dialogue_erreur`, `dialogue_confirmation`, `dialogue_fichier_ouvrir`, `dialogue_fichier_enregistrer`, `dialogue_dossier`, `dialogue_texte`, `animer_sequence`, `animer_parallele`, `creer_vue_qml`, `widget_qml`, **`viewport_3d`**.

### Catalogue exact des méthodes d'instance `interface` (vérifiées dans `src/qt/qt_widgets_anim.cpp`)
- **Communes à tous les widgets et fenêtres (`Fenetre`, `Widget`)** :
  - Visibilité & géométrie : `.afficher()`, `.cacher()`, `.fermer()`, `.executer_modal()`, `.definir_titre(t)`, `.obtenir_titre()`, `.redimensionner(w, h)`, `.definir_taille_min(w, h)`, `.definir_taille_max(w, h)`, `.definir_taille_fixe(w, h)`, `.definir_actif(b)`, `.definir_visible(b)`, `.focus()`.
  - Style & accessibilité : `.definir_infobulle(t)`, `.definir_style(qss)`, `.definir_theme(nom)`, `.definir_police(famille, taille, [gras])`, `.definir_opacite(0.0..1.0)`, `.definir_ombre([flou, dx, dy, couleur])`, `.definir_coins(rayon)`, `.definir_accessibilite(nom, desc)`.
  - Interactions & animations : `.animer(propriete, valeur, duree, [courbe])`, `.raccourci(sequence, fn)`, `.activer_glisser_deposer(fn)`, `.quand_ferme(fn)`.
- **Fenêtre principale (`creer_fenetre`)** : `.ajouter(w, [stretch])`, `.barre_menus()`, `.ajouter_barre_outils([titre_ou_tb])`, `.definir_statut(msg)`.
- **Conteneurs & mises en page (`colonne`, `ligne`, `grille`, `conteneur`, `panneau`, `carte`, `zone_defilement`, `separateur_redimensionnable`)** : `.ajouter(w, [stretch])`, `.ajouter_grille(w, ligne, col, [spanL, spanC])`, `.ajouter_etirement([facteur])`, `.definir_marges(g, [h, d, b])`, `.definir_espacement(px)`.
- **Navigation (`pile_vues`, `onglets`)** :
  - `pile_vues` : `.ajouter_page(w)`, `.changer_page(idx)`, `.page_courante()`.
  - `onglets` : `.ajouter_onglet(w, titre)`, `.fermer_onglet(idx)`, `.onglet_courant()`, `.definir_onglet(idx)`, `.definir_titre_onglet(idx, titre)`, `.nombre_onglets()`, `.quand_change(fn)`.
- **Menus & barre d'outils (`barre_menus`, `menu`, `barre_outils`)** : `.ajouter_menu(titre)`, `.ajouter_action(texte, fn, [raccourci])`, `.ajouter_separateur()`.
- **Texte & boutons (`texte`, `bouton`)** : `.definir_texte(t)`, `.obtenir_texte()`, `.definir_alignement(a)`, `.definir_image(chemin)`, `.quand_clique(fn)`, `.cliquer()`.
- **Saisie (`champ_texte`, `zone_texte`)** : `.definir_texte(t)`, `.obtenir_texte()`, `.definir_placeholder(t)`, `.definir_mot_de_passe(b)`, `.definir_lecture_seule(b)`, `.quand_change(fn)`, `.quand_valide(fn)`, `.chercher(motif)`, `.ajouter_ligne(t)`, `.vider()`.
- **Contrôles numériques & choix (`case_a_cocher`, `bouton_radio`, `barre_progression`, `slider`, `curseur`, `compteur`, `selecteur_date`)** : `.definir_valeur(v)`, `.obtenir_valeur()`, `.definir_plage(min, max)`, `.quand_change(fn)`.
  - Note : `interface.barre_progression(valeur, min, max)` accepte la valeur initiale en argument 0.
- **Listes déroulantes & listes (`liste_deroulante`, `liste`)** : `.ajouter_element(t)`, `.definir_elements(lst)` (déroulante), `.vider()`, `.nombre_elements()`, `.selection()`, `.indice_selection()`, `.definir_selection(idx)`, `.quand_change(fn)`, `.quand_selectionne(fn)`, `.quand_double_clique(fn)` (liste).
- **Tableaux (`tableau`)** : `.definir_colonnes(lst)`, `.ajouter_ligne(lst)`, `.definir_cellule(l, c, t)`, `.obtenir_cellule(l, c)`, `.vider()`, `.nombre_lignes()`, `.ligne_selectionnee()`, `.selectionner_ligne(l)`, `.quand_selectionne(fn)`, `.quand_double_clique(fn)`.
- **Arborescences (`arborescence`)** : `.definir_entete(t)`, `.ajouter_noeud(texte, [enfants])`, `.vider()`, `.quand_selectionne(fn)`, `.quand_double_clique(fn)`.
- **Qt Quick / QML (`creer_vue_qml`, `widget_qml`)** : `.definir_propriete(cle, val)`, `.obtenir_propriete(cle)`, `.connecter_signal(nom, fn)`, `.emettre_test(nom, [val])`, `.appeler_qml(fn, [args])`, `.est_pret()`, `.recharger()`, `.activer_rechargement_chaud([actif])`, `.afficher()`, `.cacher()`, `.fermer()`, `.definir_titre(t)`, `.redimensionner(w, h)`.
- **Minuteur (`minuteur`)** : `.demarrer([ms])`, `.arreter()` / `.stopper()`, `.est_actif()`, `.definir_intervalle(ms)`.
- **Animation (`animer`, `animer_sequence`, `animer_parallele`)** : `.demarrer()` / `.lancer()`, `.pauser()`, `.reprendre()`, `.stopper()` / `.arreter()`, `.en_cours()`, `.duree()`, `.quand_termine(fn)`.
- **Viewport 3D intégré (`interface.viewport_3d(scene, [w_min, h_min])`)** : renvoie un widget Qt 6 intégrable directement dans n'importe quel layout (`colonne`, `ligne`, `onglets`, `separateur_redimensionnable`).

### Modules graphiques et multimédias complémentaires
- **`fenetres`** (13) : `minimiser`, `maximiser`, `restaurer`, `plein_ecran`, `normal`, `definir_opacite`, `definir_titre`, `definir_icone`, `definir_sans_bordure`, `centrer`, `focus`, `taille_ecran`, `liste_ecrans`.
- **`notifications`** (2) : `envoyer`, `est_disponible`.
- **`presse_papiers`** (5) : `copier`, `lire`, `vider`, `contient_texte`, `copier_image`.
- **`audio`** (3) : `bip`, `jouer_son`, `creer_lecteur`.
  - Méthodes **`LecteurAudio`** : `.charger(chemin)`, `.jouer()`/`.demarrer()`, `.pauser()`, `.arreter()`/`.stopper()`, `.definir_volume(0..100)`, `.volume()`, `.position()`, `.duree()`, `.en_lecture()`.
- **`images`** (10) : `creer`, `charger`, `sauvegarder`, `largeur`, `hauteur`, `redimensionner`, `rogner`, `pivoter`, `niveaux_gris`, `inverser_couleurs`.
  - Méthodes **`Image`** : `.largeur()`, `.hauteur()`, `.sauvegarder(chemin)`, `.redimensionner(w, h)`, `.rogner(x, y, w, h)`, `.pivoter(deg)`, `.niveaux_gris()`, `.inverser_couleurs()`, `.pixel(x, y)`, `.definir_pixel(x, y, col)`, `.dessiner_rect(x, y, w, h, col)`, `.dessiner_cercle(cx, cy, r, col)`, `.dessiner_texte(x, y, txt, col, [taille])`.
- **`graphique`** (4) : `creer_canvas`, `graphique_barres`, `graphique_ligne`, `graphique_camembert`.
  - Méthodes **`Canvas2D`** : `.effacer(col)`, `.rectangle(x, y, w, h, col)`, `.cercle(cx, cy, r, col)`, `.ligne(x1, y1, x2, y2, col, [ep])`, `.texte(x, y, txt, col, [taille])`, `.exporter_png(chemin)`, `.mettre_a_jour_barres(...)`, `.mettre_a_jour_ligne(...)`, `.mettre_a_jour_camembert(...)`.
- Mode sans écran (CI/tests) : définir `QT_QPA_PLATFORM=offscreen`.

## 27. Animations et rechargement à chaud UI

- Méthode `.animer(propriete=..., valeur=..., duree=..., courbe=...)` sur les widgets Qt 6.
- Groupes : `interface.animer_sequence(...)`, `interface.animer_parallele(...)`.
- **Rechargement à chaud Qt 6** : `vue_qml.activer_rechargement_chaud()`, `vue_qml.recharger()`, `interface.surveiller_style(chemin_qss)` (via `QFileSystemWatcher`).

## 28. Moteur 3D modulaire (`graphique3d`) & Viewport 3D intégré Qt 6

- Module **`graphique3d`** (**4 fonctions**) : `version_moteur()`, `creer_scene(...)`, **`creer_scene_reference(...)`**, `vecteur3(x, y, z)`.
- Chargé dynamiquement (`hexal_3d.dll` / `libhexal_3d.so` / `libhexal_3d.dylib`) uniquement lorsque le programme importe `graphique3d` — zéro surcharge sur les applications console.
- Architecture de rendu 3.0.3 (zéro écran noir garanti) :
  - VAO + VBO + EBO OpenGL réels, sélection de shader à 3 niveaux (`#version 330 core` -> `#version 300 es` -> GLSL 1.20), textures GPU (`QOpenGLTexture`), éclairage Blinn-Phong + spéculaire, grille au sol + axes XYZ RGB, prise en charge HiDPI (`devicePixelRatioF()`).
  - Repli logiciel Z-buffer automatique via `QPainter` dans `paintGL()` si le contexte GPU OpenGL est indisponible (offscreen / CI / pilote minimal).

### Catalogue exact des méthodes d'instance `graphique3d` (vérifiées dans `src/qt3d/hexal_3d.cpp`)
- **`Scene3D`** (`graphique3d.creer_scene(...)` ou `graphique3d.creer_scene_reference(...)`) :
  - Construction : `.creer_camera(pos, cible, fov)`, `.obtenir_camera()`, `.creer_lumiere(type, pos, couleur, intensite)`, `.creer_cube(taille, couleur)`, `.creer_sphere(rayon, segments, couleur)`, `.creer_plan(largeur, profondeur, couleur)`, `.creer_cylindre(rayon, hauteur, segments, couleur)`, `.charger_modele(chemin_obj_gltf_glb)`, `.creer_particules(nombre, couleur, vitesse)`.
  - Gestion de scène : `.ajouter(elem)`, `.supprimer(elem)`, `.vider()`, `.afficher_grille(actif)`, `.afficher_axes(actif)`, `.definir_fond(couleur)`, `.activer_controles_orbite(actif)`.
  - Intégration Qt 6 : `.widget([w_min, h_min])` / `.viewport([w_min, h_min])` (ou `interface.viewport_3d(scene)`), `.redimensionner(w, h)`, `.actualiser()`.
  - Boucle, événements & diagnostic : `.quand_mise_a_jour(fn)`, `.quand_touche(fn)`, `.avancer(dt)`, `.differe(ms, fn)`, `.capturer_image(chemin_png) -> booleen`, `.statistiques() -> dictionnaire`, `.diagnostic_rendu() -> dictionnaire`, `.afficher()`, `.fermer()`, `.lancer()`.
- **`Viewport3D`** (`scene.widget()` ou `interface.viewport_3d(scene)`) : `.definir_taille_min(w, h)`, `.definir_visible(b)`, `.actualiser()`, `.capturer_image(chemin)`, `.largeur()`, `.hauteur()`.
- **`Objet3D`** : `.definir_position(x, y, z)`, `.obtenir_position()`, `.definir_rotation(rx, ry, rz)`, `.definir_echelle(x, [y, z])`, `.animer_rotation(vx, vy, vz)`, `.definir_couleur(col)`, `.definir_texture(chemin)`, `.definir_texture_damier(c1, c2, [taille])`, `.definir_materiau(brillance, metallique)`, `.definir_visible(b)`, `.nombre_triangles()`.
- **`Camera3D`** : `.definir_position(x, y, z)`, `.regarder(x, y, z)`, `.orbiter(yaw, pitch)`, `.zoomer(delta)`, `.definir_fov(fov)`.
- **`Lumiere3D`** : `.definir_position(x, y, z)`, `.definir_couleur(col)`, `.definir_intensite(i)`.
- **`Particules3D`** : `.definir_position(x, y, z)`, `.definir_couleur(col)`, `.nombre()`.

## 29. API, Authentification, XML, IA, Processus, Temps, FFI et Système

- **Générateur OpenAPI 3.0/3.1** : `hexal api generer spec.yaml --sortie client.hex` génère une classe client typée dont chaque opération renvoie `Resultat<auto, texte>`.
- **`auth`** (7) : `jwt_creer`, `jwt_verifier`, `jwt_decoder`, `pkce_generer`, `oauth2_url_autorisation`, `secret_env`, `masquer_secret`.
- **`xml`** (4) : `analyser`, `serialiser`, `chercher`, `chercher_tout`.
- **`ia`** (11) : `message`, `conversation`, `outil`, `construire_requete_openai`, `construire_requete_gemini`, `construire_requete_anthropic`, `appeler_openai`, `appeler_gemini`, `appeler_ollama`, `analyser_flux_sse`, `mcp_appeler`.
  - Méthodes **`ConversationIA`** (`ia.conversation()`) : `.ajouter(role, contenu)`, `.utilisateur(txt)`, `.assistant(txt)`, `.effacer()`, `.longueur()`, `.messages()`.
- **`math`** (36) : `PI`, `E`, `TAU`, `INFINI`, `racine`, `puissance`, `abs`, `arrondi`, `plancher`, `plafond`, `tronquer`, `sin`, `cos`, `tan`, `asin`, `acos`, `atan`, `atan2`, `log`, `log10`, `log2`, `exp`, `min`, `max`, `borner`, `pgcd`, `ppcm`, `est_nan`, `est_infini`, `graine`, `aleatoire`, `aleatoire_entier`, `aleatoire_choix`, `melanger`, `degres`, `radians`.
- **`texte`** (18) : `majuscules`, `minuscules`, `titre`, `nettoyer`, `rechercher`, `remplacer`, `decouper`, `joindre`, `contient`, `commence_par`, `finit_par`, `inverser`, `repeter`, `remplir_gauche`, `remplir_droite`, `code_unicode`, `depuis_unicode`, `formater`.
- **`regex`** (6) : `correspond`, `chercher`, `trouver_tout`, `groupes`, `remplacer`, `decouper`.
- **`crypto`** (10) : `sha256`, `sha512`, `hmac_sha256`, `jeton_aleatoire`, `uuid4`, `base64_encoder`, `base64_decoder`, `hex_encoder`, `hex_decoder`, `comparer_constant`.
- **`journal`** (6) : `configurer`, `deboguer`, `info`, `avertir`, `erreur`, `critique`.
- **`systeme`** (**21**) : `arguments`, `env`, `definir_env`, `os`, `architecture`, `dossier_courant`, `changer_dossier`, `quitter`, `dormir`, `horodatage`, `horodatage_ms`, `date_heure`, `executer`, `infos_materiel`, `utilisateur`, `repertoires`, `pid`, `permissions`, `definir_permissions`, `stats_memoire`, **`collecter_cycles`**.
- **`temps`** (**11**) : `maintenant` (ISO-8601 `texte`), `utc` (`dictionnaire`), `composants`, `horodatage`, `horodatage_ms`, `monotone_ms`, `formater` (accepte `(format)` ou `(horodatage, format)`), `ajouter_jours`, `difference_secondes`, `dormir`, `chronometre`.
  - Méthodes **`Chronometre`** (`temps.chronometre()`) : `.ecoule_ms()`, `.ecoule_s()`, `.reinitialiser()`.
- **`processus`** (**5**) : `executer`, **`executer_args`**, `lancer`, `pid_courant`, `terminer`.
  - **`processus.executer_args(executable, args, [options])`** (HEXAL 3.0.3, sécurisé sans shell) : exécute directement `CreateProcessW` (Windows) ou `fork`+`execvp` (POSIX) sans aucun interpréteur shell ; options supportées : `{"dossier": "...", "env": {...}, "timeout_ms": 5000, "jeton": jeton_annulation}` ; renvoie `{"code": entier, "sortie": texte, "erreur": texte, "succes": booleen, "expire": booleen, "annule": booleen}`.
  - Méthodes **`Processus`** (`processus.lancer(...)`) : `.pid()`, `.est_en_cours()`, `.attendre()`, `.terminer()`.
- **`ffi`** (3) : `charger`, `charger_extension`, `version_abi`.
  - Méthodes **`BibFFI`** (`ffi.charger(...)`) : `.contient(symbole)`, `.appeler_i64(symbole, args)`, `.appeler_f64(symbole, args)`, `.fermer()`.

## 30. Serveur MCP officiel (`hexal mcp`)

- Protocole JSON-RPC 2.0 sur `stdio`, version serveur `3.0.3`.
- **10 outils** : `hexal_project_inspect`, `hexal_compile`, `hexal_run`, `hexal_test`, `hexal_analyze`, `hexal_get_diagnostics`, `hexal_get_documentation`, `hexal_list_modules`, `hexal_inspect_function`, `hexal_create_project`.
- **3 ressources** : `hexal://context` (sert ce fichier `HEXAL_AI_CONTEXT.md`), `hexal://modules`, `hexal://errors`.
- **Sécurité** : confinement par `--racine <dossier>` (bloque toute traversée `../`), `--lecture-seule`, `--sans-execution`.

## 31. Serveur LSP et Extension VS Code (`hexal lsp`)

- Extension officielle `vscode-hexal/hexal-language-3.0.3.vsix` : coloration syntaxique, autocomplétion, survol, aller à la définition, références, renommage, formatage, diagnostics temps réel et aperçu Qt 6.

## 32. Débogueur DAP (`hexal dap`)

- Points d'arrêt par ligne, pas à pas (step in / over / out), pile d'appels, inspection des variables locales et évaluation d'expressions directement dans VS Code.

## 33. Gestion des erreurs et Diagnostics

- **50 codes stables** (`E1001..E1003`, `E2001..E2010`, `E2015..E2017`, `E3001..E3038`, `E3101..E3103`, `W3101..W3108`, `O3101`), en français par défaut (`--langue fr|en|es|de`).
- Contrôles statiques renforcés en 3.0.3 : `E3037` (appel d'un module, alias, constante ou valeur non appelable), `E3038` (membre ou méthode introuvable sur classe, structure, interface, collection, `Resultat`/`Option`, `Erreur` ou type primitif), vérification d'arité des appels de modules (`E3032`).
- Format humain pédagogique : code, titre, fichier/ligne/colonne, `CODE CONCERNÉ`, `CAUSE`, `CORRECTION POSSIBLE` (suggestion Levenshtein sensible aux accents), `SOLUTION`, `DOCUMENTATION : hexal documentation erreurs <CODE>`.
- Format machine JSON : `hexal diagnostics fichier.hex --format json` (`schema_version: "3.0.3"`).
- Corrections automatiques prévisualisées : `hexal corriger fichier.hex [--appliquer]`.

## 34. Tests natifs, Certification des modules et Couverture réelle

- Blocs natifs dans le langage :
  ```hexal
  tester "addition"
      verifier 2 + 3 == 5, "la somme doit valoir 5"
  fin
  ```
- Module **`tests`** (4 fonctions) : `affirmer`, `affirmer_egal`, `affirmer_different`, `affirmer_erreur`.
- Certification des 31 modules : `hexal modules verifier` exécute les 31 suites réelles (`tests/modules/test_<module>.hex`) et génère la matrice officielle `HEXAL_MODULES_AUDIT.md` + `HEXAL_MODULES_REPORT.json`.
- Mesure de couverture **réelle** par instrumentation des instructions `SET_LINE` de la VM : `hexal tester <cible> --couverture`.

## 35. Compilation native et Performances

- Chaîne : `Source HEXAL -> Lexer -> Parser -> MacroExpander -> AST -> Sema -> HEXAL IR -> Optimiseur IR (pliage constantes, inlining, CSE, élimination allocations/code mort) -> Codegen x86-64 -> Linker PE/ELF/Mach-O`.
- Cache incrémental intégré (désactivable par `--sans-cache`).
- Aucune dépendance à C++, MSVC, GCC, Clang, LLVM ni Python pour compiler ou exécuter les programmes HEXAL.

## 36. Packaging (`hexal publier`)

- Génère un dossier autonome ou une archive `.zip` contenant uniquement les bibliothèques réellement importées (console légère vs Qt 6 vs Qt 6 + 3D), plus `manifeste_distribution.json` avec l'empreinte **SHA-256** de chaque fichier.

## 37. Distribution et Sécurité Windows

- Arborescence officielle : `distribution/windows/HEXAL-3.0.3-Setup.exe` + `SHA256SUMS.txt`, `distribution/linux/`, `distribution/macos/`.
- Signature Authenticode + horodatage RFC 3161 disponibles via `packaging/windows/signer-authenticode.ps1` dès qu'un certificat réel est fourni (voir `docs/securite/signature-smartscreen.md`). Aucun contournement de Windows Defender ou SmartScreen n'est utilisé.

## 38. Bonnes pratiques

1. Préférer `Resultat<T, E>` et `Option<T>` + `selon` exhaustif pour les cas d'échec attendus.
2. Envelopper les ressources (`base_de_donnees`, sockets, fichiers) dans `avec ... comme r faire ... fin`.
3. Préférer `processus.executer_args(exe, [args...])` à `processus.executer(cmd)` pour éliminer tout risque d'injection shell.
4. Ne jamais coder de secrets en dur (`SEC001`) : utiliser `auth.secret_env("MA_CLE")` ou `configuration.charger(..., {"prefixe_env": "APP_"})`.
5. Utiliser des requêtes SQL paramétrées (`SEC003`) et `morceaux.joindre("")` hors boucle (`O3101`).
6. Exécuter `hexal analyser mon_fichier.hex --complet`, `hexal modules verifier` et `hexal tester --couverture` avant de livrer.

## 39. Limites connues (honnêtes)

- Les cibles natives ARM64 (macOS Apple Silicon) exécutent les programmes via la VM IR intégrée (l'émetteur binaire natif direct cible x86-64 PE/ELF/Mach-O).
- Le client HTTP natif sous Linux/macOS supporte HTTP direct sur sockets POSIX (HTTPS natif utilise WinHTTP sous Windows).
- Les binaires Windows distribués sans certificat Authenticode commercial peuvent déclencher un avertissement SmartScreen jusqu'à signature officielle et établissement de réputation.
- Le rechargement à chaud `hexal surveiller` relance proprement le script console ou recharge dynamiquement QML/QSS sous Qt 6 (il ne patche pas à chaud un binaire x86-64 compilé).
- Les environnements CI sans GPU physique (mode `QT_QPA_PLATFORM=offscreen`) valident le moteur 3D via le rendu logiciel Z-buffer ; le pipeline GPU OpenGL 3.3 Core est validé sur machine disposant d'un pilote OpenGL matériel.

## 40. Exemples complets exécutables (vérifiés par CI)

### Exemple 40.1 — Programme console, types, `Resultat`, `Option` et pattern matching
<!-- executer -->
```hexal
fonction diviser(a: entier, b: entier) -> Resultat<entier, texte>
    si b == 0 alors
        retourner Echec("Division par zéro")
    fin
    retourner Succes(a // b)
fin

fonction premier_positif(vals: liste) -> Option<entier>
    pour chaque v dans vals faire
        si v > 0 alors
            retourner Quelque(v)
        fin
    fin
    retourner Aucun
fin

selon diviser(42, 6)
    cas Succes(q) si q > 5
        afficher("Quotient élevé :", q)
    cas Succes(q)
        afficher("Quotient :", q)
    cas Echec(err)
        afficher("Erreur :", err)
fin

afficher("Premier positif :", premier_positif([-3, 0, 9]).deballer_ou(0))
```

### Exemple 40.2 — Coexistence module `texte`, conversion `texte(...)` et `.vers_texte()`
<!-- executer -->
```hexal
importer texte

variable n: entier = 302
variable via_fn: texte = texte(n)
variable via_methode: texte = n.vers_texte()
variable maj: texte = texte.majuscules("hexal-" + via_fn)
afficher(maj, "|", via_methode)
```

### Exemple 40.3 — Calculatrice avec macros et tests natifs
<!-- executer -->
```hexal
macro carre(x) => (x) * (x)

fonction calculer(op: texte, a: decimal, b: decimal) -> Resultat<decimal, texte>
    selon op
        cas "+"
            retourner Succes(a + b)
        cas "-"
            retourner Succes(a - b)
        cas "*"
            retourner Succes(a * b)
        cas "/"
            si b == 0.0 alors
                retourner Echec("Division par zéro")
            fin
            retourner Succes(a / b)
        sinon
            retourner Echec("Opérateur inconnu : " + op)
    fin
fin

afficher("7^2 =", carre(7), "| 15 / 3 =", calculer("/", 15.0, 3.0).deballer())
```

### Exemple 40.4 — Événements, Configuration TOML et Sérialisation binaire HXB1
<!-- executer -->
```hexal
importer evenements
importer configuration
importer serialisation

variable bus = evenements.creer_bus()
bus.declarer("commande", {"id": "entier", "total": "decimal"})
bus.abonner("commande", fonction(ev)
    afficher("Commande reçue #", ev["id"])
fin)
bus.emettre("commande", {"id": 101, "total": 49.9})

variable cfg = configuration.analyser_toml("nom = \"Demo\"\nport = 8080\n")
variable hxb = serialisation.encoder_binaire(cfg, 1)
variable relu = serialisation.decoder_binaire(hxb, 1, 2)
afficher("Relu HXB1 v", relu["version"], ":", relu["valeur"]["nom"])
```

### Exemple 40.5 — Base de données SQLite avec RAII (`avec`)
<!-- executer -->
```hexal
importer base_de_donnees

avec base_de_donnees.ouvrir(":memory:") comme bd faire
    bd.executer("CREATE TABLE taches (id INTEGER PRIMARY KEY, titre TEXT)")
    bd.executer("INSERT INTO taches (titre) VALUES (?)", ["Découvrir HEXAL 3.0.3"])
    variable lignes = bd.requete("SELECT titre FROM taches")
    afficher("Tâches en base :", longueur(lignes))
fin
```

### Exemple 40.6 — Gestionnaire de fichiers temporaires et exécution sécurisée sans shell
<!-- executer -->
```hexal
importer fichiers
importer systeme
importer processus

variable chemin = fichiers.joindre_chemin(systeme.repertoires()["temporaire"], "hexal_ai_ctx_demo.txt")
fichiers.ecrire(chemin, "Bonjour HEXAL 3.0.3")
afficher("Lu :", fichiers.lire(chemin))
fichiers.supprimer(chemin)

variable r: auto = nul
si systeme.os() == "windows" alors
    r = processus.executer_args("cmd.exe", ["/c", "echo", "HEXAL-3.0.3"])
sinon
    r = processus.executer_args("echo", ["HEXAL-3.0.3"])
fin
afficher("Processus sécurisé succes =", r["succes"], "code =", r["code"])
```

### Exemple 40.7 — Concurrence `async` / `await`, canaux bornés et annulation
<!-- executer -->
```hexal
importer concurrence
importer systeme

async fonction calculer_double(x: entier) -> entier
    systeme.dormir(5)
    retourner x * 2
fin

variable t = calculer_double(21)
variable res = concurrence.avec_delai(t, 1000)
afficher("Async :", res.deballer())

variable canal = concurrence.creer_canal(2)
canal.envoyer("message-1")
afficher("Canal :", canal.recevoir())
canal.fermer()
```

### Exemple 40.8 — Serveur HTTP REST et client HTTP (testable sur port dynamique)
<!-- verifier -->
```hexal
importer serveur
importer reseau
importer json

variable app = serveur.creer()
app.get("/statut", fonction(req)
    retourner serveur.reponse_json({"service": "HEXAL", "version": "3.0.3"})
fin)
afficher("Serveur prêt (app.ecouter(8080) pour démarrer)")
```

### Exemple 40.9 — Application graphique Qt 6 avec Viewport 3D intégré
<!-- verifier -->
```hexal
importer interface
importer graphique3d

variable fen = interface.creer_fenetre(titre = "HEXAL 3.0.3 Studio", largeur = 900, hauteur = 560, theme = "sombre")
variable scene = graphique3d.creer_scene_reference(titre = "Viewport", largeur = 640, hauteur = 420)
variable vp = interface.viewport_3d(scene, 480, 320)
variable lbl = interface.texte("Viewport 3D intégré dans Qt 6")
variable btn = interface.bouton("Actualiser")
btn.quand_clique(fonction()
    scene.avancer(0.05)
    vp.actualiser()
fin)
fen.ajouter(lbl)
fen.ajouter(vp, 1)
fen.ajouter(btn)
```

### Exemple 40.10 — Gestion des erreurs (`essayer` / `attraper` / `enfin`) et collecte ARC
<!-- executer -->
```hexal
importer systeme

variable etat = "initial"
essayer
    variable x = 10 // 0
    afficher(x)
attraper err: ErreurDivisionZero
    etat = "intercepte"
    afficher("Division protégée :", err)
enfin
    afficher("Nettoyage garanti, etat =", etat, "| cycles =", systeme.collecter_cycles())
fin
```
