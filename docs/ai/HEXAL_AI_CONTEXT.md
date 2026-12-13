# HEXAL 3.0.0 — Contexte Canonique pour Agents IA (`HEXAL_AI_CONTEXT.md`)

> **Version du schéma** : `3.0.0`  
> **Version du compilateur** : `HEXAL 3.0.0 — The Intelligent Native Development Ecosystem`  
> Ce fichier est conçu pour permettre à tout agent IA (Claude, ChatGPT, Gemini, GitHub Copilot ou client MCP générique) d'écrire, analyser, compiler, tester et corriger du code HEXAL 3.0.0 sans entraînement préalable spécifique.

---

## 1. Identité et Architecture de HEXAL 3.0.0

- **Syntaxe française**, ergonomique, typage statique graduel avec inférence, gestion mémoire automatique par comptage de références (ARC).
- **Compilateur natif indépendant** : `Code .hex → Lexer → Parser → AST → Sema → HEXAL IR → Optimiseur IR (CSE, allocation elision, DCE) → Générateur x86-64 → Linker natif (Windows PE32+, Linux ELF64, macOS Mach-O 64)`.
- **Aucune transpilation C++** pour compiler les programmes HEXAL.
- **Double exécution cohérente** : VM rapide (`hexal fichier.hex`) et exécutable natif x86-64 autonome (`hexal compiler fichier.hex`).
- **Extensions modulaires dynamiques** :
  - Applications console : **0 DLL externe**.
  - GUI Qt 6 (Widgets + Quick/QML + SQLite + Multimédia) : `hexal_qt6.dll` / `libhexal_qt6.so` / `libhexal_qt6.dylib` (chargé uniquement à la demande).
  - Moteur 3D OpenGL : `hexal_3d.dll` / `libhexal_3d.so` / `libhexal_3d.dylib` (chargé uniquement si `importer graphique3d` est utilisé).

---

## 2. Grammaire Essentielle (Règles à Respecter)

```hexal
# Commentaire ligne unique
variable compteur: entier = 0
constante PI: decimal = 3.14159
affecter compteur = compteur + 1     # ou simplement : compteur = compteur + 1

si compteur > 0 alors
    afficher("Positif")
sinon si compteur == 0 alors
    afficher("Zéro")
sinon
    afficher("Négatif")
fin

pour i de 1 a 5 faire
    afficher(i)
fin

pour element dans [10, 20, 30] faire
    afficher(element)
fin

tantque compteur < 3 faire
    compteur += 1
fin

repeter 3 fois
    afficher("Bonjour")
fin

fonction additionner(a: entier, b: entier = 1) -> entier
    retourner a + b
fin

asynchrone fonction charger() -> texte
    retourner "prêt"
fin
variable r = attendre charger()

classe Compte
    prive solde: decimal = 0.0
    constructeur(initial: decimal)
        moi.solde = initial
    fin
    public fonction lire() -> decimal
        retourner moi.solde
    fin
fin

essayer
    variable x = 10 / 0
attraper e: ErreurDivisionZero
    afficher("Erreur :", e)
enfin
    afficher("Nettoyage")
fin
```

### Types Intégrés
`entier`, `decimal`, `nombre`, `texte`, `booleen`, `liste`, `dictionnaire`, `tuple`, `ensemble`, `nul`, `auto`, `optionnel<T>`.  
Booléens : `vrai`, `faux`. Opérateurs logiques : `et`, `ou`, `non`. Chaînes interpolées : `f"Bonjour {nom}"`.

---

## 3. Les 28 Modules de la Bibliothèque Standard

| Catégorie | Modules | Usage principal |
|---|---|---|
| Fondamentaux | `math`, `texte`, `json`, `xml`, `regex`, `temps` | Calculs, Unicode, JSON/XML 1.0, RegEx, dates/durées |
| Système & Fichiers | `fichiers`, `systeme`, `processus`, `concurrence`, `journal`, `compression`, `crypto`, `tests`, `ffi` | I/O, OS, processus, threads/canaux/pool, logs, RLE/GZIP, SHA-256/HMAC/CSPRNG, assertions, FFI |
| Réseau, Web & Sécurité | `reseau`, `serveur`, `auth` | HTTP/HTTPS (GET/POST/PUT/PATCH/DELETE/HEAD/OPTIONS, params, cookies, retries, timeout), WebSocket, TCP, UDP, DNS, serveur REST + middlewares + `:param`, JWT HS256, OAuth 2.0 PKCE S256 |
| Intelligence Artificielle | `ia` | `message`, `conversation`, `outil`, requêtes OpenAI/Gemini/Anthropic/Ollama, `analyser_flux_sse`, client stdio `mcp_appeler` |
| Graphique 2D & Médias | `interface`, `fenetres`, `notifications`, `presse_papiers`, `audio`, `images`, `graphique`, `base_de_donnees` | Qt 6 Widgets, Qt Quick/QML, layouts, thèmes, animations, SQLite 3, audio, graphiques 2D |
| 3D (modulaire optionnel) | `graphique3d` | Scène 3D OpenGL/Qt 6, caméra orbitale, lumières, cube/sphère/plan/cylindre, particules, chargeurs `.obj`/`.gltf`/`.glb`, rendu PNG (`capturer_image`) |

> **Conseil IA** : Ne jamais deviner une signature. Exécutez `hexal documentation --module <nom>` ou appelez l'outil MCP `hexal_inspect_function` / `hexal_get_documentation`.

---

## 4. Commandes CLI Machine-Readable (JSON versionné `3.0.0`)

```powershell
hexal diagnostic --format json
hexal analyser <fichier.hex> --format json
hexal ast <fichier.hex> --format json
hexal types <fichier.hex> --format json
hexal diagnostics <fichier.hex> --format json --langue fr
hexal documentation --format json
hexal documentation --module <nom> --format json
hexal securite analyser <cible> --format json
hexal dependances --format json
hexal corriger <fichier.hex>           # Aperçu uniquement (jamais d'écriture silencieuse)
hexal corriger <fichier.hex> --appliquer --oui
```

---

## 5. Serveur MCP Officiel (`hexal mcp`)

Démarrage : `hexal mcp --racine <dossier_projet> [--lecture-seule] [--sans-execution] [--timeout 15]`

### Les 10 Outils MCP Exposés
1. `hexal_project_inspect` — Inspecte `hexal.toml`, les fichiers `.hex` et les modules utilisés.
2. `hexal_compile` — Compile un fichier `.hex` en exécutable natif x86-64.
3. `hexal_run` — Exécute un fichier `.hex` (avec confinement dossier + timeout; bloqué si `--sans-execution`).
4. `hexal_test` — Exécute les tests HEXAL (bloqué si `--sans-execution`).
5. `hexal_analyze` — Analyse complète (AST, types, diagnostics, sécurité) en JSON.
6. `hexal_get_diagnostics` — Diagnostics structurés avec suggestions de correction (`fr`/`en`/`es`/`de`).
7. `hexal_get_documentation` — Documentation complète ou filtrée par module en JSON.
8. `hexal_list_modules` — Liste des 28 modules standard.
9. `hexal_inspect_function` — Inspecte la signature exacte d'une fonction standard ou locale.
10. `hexal_create_project` — Crée un projet HEXAL 3.0 (bloqué si `--lecture-seule`).

### Ressources MCP
- `hexal://modules` — Catalogue des 28 modules standard.
- `hexal://errors` — Catalogue des codes d'erreur (`E1001..E3103`, `W3101..W3103`).
- `hexal://context` — Résumé compact de la grammaire et des capacités HEXAL 3.0.0.

---

## 6. Codes de Diagnostic & Sécurité

- **Lexique** : `E1001` (chaîne non terminée), `E1002` (nombre invalide), `E1003` (caractère inconnu).
- **Syntaxe** : `E2001` (erreur de syntaxe).
- **Sémantique & Typage** : `E3001` (type inconnu), `E3003` (init incompatible), `E3004` (variable non déclarée), `E3005` (constante immuable), `E3006` (affectation incompatible), `E3007` (accès privé), `E3013` (hors boucle), `E3019` (interface incomplète), `E3020` (symbole absent du module), `E3021` (variable introuvable + suggestion orthographique), `E3029` (membre de module introuvable), `E3031` (fonction/classe introuvable), `E3032` (nombre d'arguments), `E3034` (type argument), `E3101` (import circulaire), `E3103` (module introuvable).
- **Avertissements qualité** : `W3101` (variable locale inutilisée), `W3102` (bloc `attraper` vide), `W3103` (appel `asynchrone` non attendu).
- **Sécurité statique (`hexal securite analyser`)** : `SEC001` (secret codé en dur), `SEC002` (injection de commande), `SEC003` (injection SQL), `SEC004` (HTTP non chiffré externe), `SEC005` (audit FFI natif), `SEC006` (traversée de chemin `..`), `SEC007` (exception avalée silencieusement).
