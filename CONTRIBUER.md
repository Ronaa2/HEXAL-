# Contribuer à HEXAL 2.0.0

Merci de votre intérêt pour **HEXAL** ! Ce guide présente l'architecture modulaire de HEXAL 2.0.0, les règles d'ingénierie à respecter et la procédure de compilation et de test.

## 1. Organisation du code source

| Dossier | Responsabilité |
| --- | --- |
| `src/common/` | Diagnostics (`E1xxx`..`E3xxx`), positions source et utilitaires UTF-8 |
| `src/lexer/` | Jetons (`token.hpp`) et analyseur lexical UTF-8 (`lexer.cpp`) |
| `src/parser/` | AST (`ast.hpp`), analyseur syntaxique (`parser.cpp`), formateur canonique (`formatter.cpp`) |
| `src/sema/` | Système de types (`types.hpp`), modules/manifeste/7 modèles de projets (`modules.cpp`), analyse sémantique (`sema.cpp`) |
| `src/ir/` | HEXAL IR (`ir.hpp`), abaissement AST→IR (`ir_builder.cpp`), optimiseur avec inlining (`ir_opt.cpp`), VM IR + hooks debug (`ir_vm.cpp`) |
| `src/backend/` | Encodeur x86-64 (`x86_64_asm.cpp`), générateur de code natif (`x86_64_codegen.cpp`), linker PE32+ (`pe_linker.cpp`), émetteurs ELF64 & Mach-O 64 |
| `src/runtime/` | ABI C runtime (`hx_runtime.h`), ABI plugin d'extension (`hx_gui_abi.h`), cœur ARC (`hx_core.cpp`), stdlib (`hx_stdlib_core.cpp`, `hx_stdlib_net.cpp`), extensions & FFI (`hx_extensions.cpp`), point d'entrée autonome (`hx_rt_main.cpp`) |
| `src/qt/` | Moteur graphique Qt 6 compilé en `hexal_qt6.dll` (`qt_common.hpp`, `qt_widgets_anim.cpp`, `qt_media_db.cpp`) |
| `src/lsp/` | Serveur de langage LSP JSON-RPC (`lsp_server.cpp`) |
| `src/debug/` | Serveur débogueur DAP JSON-RPC (`dap_server.cpp`) |
| `src/cli/` | Interface CLI, packager `publier`, raccourci `hexal fichier.hex` (`main.cpp`) |
| `installer/` | Installateur & désinstallateur natif Windows (`hexal_setup.cpp`) |
| `vscode-hexal/` | Extension VS Code 2.0.0 (LSP + DAP + aperçu graphique + `.vsix`) |
| `applications/` | 4 applications graphiques réelles de référence (Calculator, Notes, Dashboard, File Explorer) |

## 2. Règles strictes d'ingénierie

1. **Indépendance native absolue** : ne jamais générer de code C++ ni invoquer un compilateur C++ externe pour compiler un programme HEXAL.
2. **Isolation du runtime console vs Qt 6** : `hexal_rt_base` (`/MT` sous Windows) ne doit **jamais** se lier statiquement à Qt 6 afin que les exécutables console restent 100 % autonomes. Toute intégration Qt passe par l'ABI C `HxHostAPI` (`src/runtime/hx_gui_abi.h`) dans `hexal_qt6.dll`.
3. **Sécurité des threads Qt** : ne jamais manipuler un `QWidget` ou `QQuickItem` depuis un thread secondaire ; utiliser `QMetaObject::invokeMethod(..., Qt::QueuedConnection)` (exposé en HEXAL via `interface.executer_sur_ui`).
4. **Cycle de vie Qt propre** : tout objet Qt alloué globalement doit être libéré explicitement dans `hx_extension_shutdown()` avant `DLL_PROCESS_DETACH`.
5. **Parité VM / Natif x86-64** : toute nouvelle instruction IR ou fonction standard doit fonctionner à l'identique dans `hexal lancer` et `hexal compiler`.
6. **Aucune fonctionnalité factice** : ne documentez et n'annoncez que des fonctionnalités compilées et réellement testées.

## 3. Ajouter un nouveau module ou une extension native

- **Module runtime standard** : ajoutez le constructeur dans `src/runtime/hx_stdlib_core.cpp`, `hx_stdlib_net.cpp` ou `hx_extensions.cpp`, puis déclarez ses signatures dans `src/sema/sema.cpp` et son nom dans `ModuleResolver::modulesStandards()` (`src/sema/modules.cpp`).
- **Extension externe sans recompiler HEXAL** : créez une bibliothèque partagée exportant :
  ```c
  int hx_extension_get_module(const HxHostAPI* host, HxRuntimeAPI* rt, const char* mod_name, HxVal* out_mod);
  ```
  et chargez-la depuis HEXAL avec `ffi.charger_extension("mon_plugin.dll", "mon_module")`.

## 4. Checklist avant soumission

```powershell
# 1. Reconstruire HEXAL 2.0.0 (compilateur, runtime, hexal_qt6.dll, installateur, tests C++)
.\construire-windows.bat

# 2. Exécuter l'intégralité de la suite de validation Windows
powershell -NoProfile -ExecutionPolicy Bypass -File .\tester-windows.ps1

# 3. Reconstruire le package VSIX si vscode-hexal/ a été modifié
node vscode-hexal\construire-vsix.js
```
