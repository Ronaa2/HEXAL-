# AGENTS.md — Règles officielles pour agents IA dans le dépôt HEXAL

Tout agent d'intelligence artificielle (Claude, ChatGPT, Gemini, Copilot, agents MCP ou CLI) intervenant sur ce dépôt **DOIT** respecter strictement les règles suivantes.

## 1. Lecture obligatoire avant toute modification

1. **Lire intégralement [`HEXAL_AI_CONTEXT.md`](HEXAL_AI_CONTEXT.md)** avant d'écrire la moindre ligne de code HEXAL ou de modifier une API.
2. Consulter `VERSION` pour la version active (`3.0.2`) et `CMakeLists.txt` pour la structure de compilation.
3. En cas de doute sur un module ou une fonction, interroger le compilateur lui-même :
   ```powershell
   hexal documentation --format json
   hexal documentation --module <nom>
   hexal documentation erreurs <CODE>
   ```

## 2. Interdiction absolue d'inventer

- **Ne jamais inventer** de mots-clés, de modules, de fonctions, de méthodes ni d'options CLI qui n'existent pas dans le code source (`src/sema/sema.cpp`, `src/runtime/`, `src/cli/main.cpp`).
- **Ne jamais traduire** les programmes HEXAL en C++ pour les compiler : le backend natif x86-64 indépendant doit rester 100 % autonome.
- **Ne jamais simuler** une fonctionnalité, un test, une couverture de code ou une signature numérique Authenticode.
- **Ne jamais contourner** Windows Defender, SmartScreen ou les contrôles de sécurité du système.

## 3. Rétrocompatibilité et qualité du code

- Préserver intégralement la compatibilité avec les programmes HEXAL 0.5, 1.0, 2.0 et 3.0.
- Respecter l'identité française du langage : tous les messages destinés à l'utilisateur (diagnostics, CLI, installateur, documentation) doivent être rédigés en français par défaut.
- Conserver les codes de diagnostic stables (`E1xxx..O3101`, `SEC001..SEC007`) et maintenir leurs fiches dans `src/common/diagnostic.cpp`.
- Conserver la portabilité multiplateforme : Windows x86-64 (MSVC), Linux x86-64 (GCC/Clang), macOS ARM64 (Apple Clang).
- Ne jamais exiger de droits administrateur pour l'installation utilisateur standard (`asInvoker`, `%LOCALAPPDATA%\Programs\HEXAL\`).

## 4. Synchronisation obligatoire de la documentation IA

Si tu ajoutes, renommes ou supprimes un module, une fonction standard, une commande CLI ou une syntaxe :
1. Mettre à jour `src/sema/sema.cpp` et `src/runtime/`.
2. Mettre à jour `HEXAL_AI_CONTEXT.md` **et** `docs/ai/HEXAL_AI_CONTEXT.md`.
3. Exécuter le validateur anti-dérive :
   ```powershell
   node tests/valider_ai_context.js
   ```

## 5. Compilation et validation obligatoires avant de conclure

Ne jamais déclarer une tâche terminée sans avoir **réellement** compilé et exécuté les tests :

```powershell
# 1. Compilation Release
cmake -S . -B build -A x64
cmake --build build --config Release --parallel

# 2. Suite CTest multiplateforme complète
ctest --test-dir build -C Release --output-on-failure

# 3. Certification des 31 modules standard + validation anti-dérive du contexte IA
hexal modules verifier
node tests/valider_ai_context.js

# 4. Analyse statique sur les fichiers HEXAL modifiés
hexal analyser <fichier.hex> --complet
```

En cas d'erreur de diagnostic, lire le message complet (code, cause, suggestion), corriger la cause racine et relancer les tests jusqu'à obtenir 100 % de réussite.
