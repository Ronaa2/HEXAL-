# Architecture du Compilateur, Backend Natif x86-64 et Runtime Qt 6 — HEXAL 2.0.0

Ce document décrit en détail l'architecture interne de HEXAL 2.0.0 pour les développeurs et contributeurs.

---

## 1. Pipeline de compilation complet

```text
  Source (.hex)
       │
       ▼
  [1] Lexer UTF-8 (src/lexer/lexer.cpp)
       │  Tokens + positions exactes (fichier, ligne, colonne UTF-8)
       ▼
  [2] Parser récursif descendant (src/parser/parser.cpp)
       │  AST typé (src/parser/ast.hpp)
       ▼
  [3] Résolveur de modules (src/sema/modules.cpp)
       │  Graphe topologique des dépendances (.hex locaux + paquets_hexal/) + détection de cycles
       ▼
  [4] Analyseur sémantique & vérificateur de types (src/sema/sema.cpp)
       │  Vérification statique, inférence, table de symboles/références (réutilisée par LSP)
       ▼
  [5] Abaissement vers HEXAL IR (src/ir/ir_builder.cpp)
       │  Instructions 3-adresses à registres virtuels, cellules de capture, blocs essayer/attraper
       ▼
  [6] Optimiseur HEXAL IR (src/ir/ir_opt.cpp)
       │  Repliement de constantes, simplifications algébriques, sauts constants, DCE, code mort
       ▼
  ┌────┴───────────────────────────────────────────┐
  │                                                │
  ▼ (`hexal lancer`)                               ▼ (`hexal compiler` / `hexal construire`)
  VM HEXAL IR (src/ir/ir_vm.cpp)                   Générateur natif x86-64 (src/backend/x86_64_codegen.cpp)
  Exécution directe via HxRuntimeAPI               Encodeur x86-64 propriétaire (src/backend/x86_64_asm.cpp)
                                                          │
                                                          ├──► Linker PE32+ Windows (pe_linker.cpp) → .exe autonome
                                                          ├──► Émetteur ELF64 Linux (elf_emitter.cpp) → .elf
                                                          └──► Émetteur Mach-O 64 macOS (macho_emitter.cpp) → .macho
```

---

## 2. Représentation intermédiaire HEXAL IR

HEXAL IR (`src/ir/ir.hpp`) est une IR à registres virtuels (`r0..rN-1`) organisée en fonctions (`IRFunc`) et étiquettes (`L0..LM-1`) avec une table de chaînes internées (`IRModule::strings`) et des emplacements globaux numérotés (`0..globalCount-1`).

### Catégories d'instructions IR
- **Constantes et copies** : `CONST_NUL`, `CONST_BOOL`, `CONST_INT`, `CONST_FLOAT`, `CONST_STR`, `MOV`.
- **Portées et fermetures** : `LOAD_ARG`, `ARG_COUNT`, `LOAD_GLOBAL`, `STORE_GLOBAL`, `LOAD_CAPTURE`, `STORE_CAPTURE`, `MAKE_CELL`, `CELL_GET`, `CELL_SET`.
- **Opérations** : `ADD`, `SUB`, `MUL`, `DIV`, `FLOORDIV`, `MOD`, `POW`, `NEG`, `NOT`, `EQ`, `NEQ`, `LT`, `LE`, `GT`, `GE`, `OP_IN`.
- **Collections & chaînes** : `MAKE_LIST`, `MAKE_DICT`, `MAKE_KWARGS`, `MAKE_TUPLE`, `MAKE_SET`, `FORMAT_STR`, `INDEX_GET`, `INDEX_SET`, `SLICE_GET`, `ITER_BEGIN`, `ITER_ITEM`.
- **Appels & POO** : `MAKE_CLOSURE`, `CALL_DIRECT`, `CALL_VAL`, `CALL_BUILTIN`, `CALL_METHOD`, `CALL_SUPER`, `ATTR_GET`, `ATTR_SET`, `REG_CLASS`, `REG_METHOD`, `REG_FIELD`, `MAKE_ENUM`, `LOAD_STDLIB`.
- **Contrôle & exceptions** : `LABEL`, `JMP`, `JMP_IF_FALSE`, `JMP_IF_TRUE`, `RET`, `SET_LINE`, `TRY_ENTER`, `TRY_LEAVE`, `THROW`, `CATCH_CHECK`, `GET_EXC`, `CLEAR_EXC`, `RESTORE_EXC`.

### Passes d'optimisation (`src/ir/ir_opt.cpp`)
1. **Repliement de constantes** dans chaque bloc de base (`2 + 3 * 4 → 14`, comparaisons et négations constantes).
2. **Simplifications algébriques** (`x + 0 → x`, `0 + x → x`, `x - 0 → x`, `x * 1 → x`, `1 * x → x`, `x * 0 → 0`), **fusion peephole** (`NOT + JMP_IF_FALSE/TRUE`), et **simplification de branchements constants**.
3. **Propagation de copies locales** (`MOV`) intra-bloc.
4. **Élimination des sauts redondants**, suppression du code inaccessible et **élimination de code mort (DCE)**.
5. **Inlining contrôlé des fonctions feuilles** (niveau ≥ 2 / `--release`) pour les petites fonctions sans captures, récursion ni blocs `essayer`.

---

## 3. Encodeur et générateur de code machine x86-64 propriétaire

### Encodeur machine (`src/backend/x86_64_asm.cpp`)
Encode directement les octets x86-64 (préfixes `REX.W/R/X/B`, `ModR/M`, octet `SIB` obligatoire pour `RSP`/`R12`, adressage `RIP-relative` pour les constantes `.hxdata` et les pointeurs de fonctions `.hxtext`, branchements `rel32` avec résolution de labels locaux et relocations inter-sections).

### Convention d'appel unifiée (`HxCompiledFn`)
Toute fonction HEXAL compilée suit la signature C ABI standard :
```c
typedef void (*HxCompiledFn)(
    HxRuntimeAPI* rt,      // Win64: RCX (sauvé dans RBX) | SysV: RDI
    const HxVal*  args,    // Win64: RDX (sauvé dans R14) | SysV: RSI
    HxVal*        ret_out, // Win64: R8  (sauvé dans R12) | SysV: RDX
    HxClosure*    env,     // Win64: R9  (sauvé dans R13) | SysV: RCX
    int64_t       argc     // Win64: [rbp+48] (R15)       | SysV: R8
);
```
Cette conformité ABI stricte permet aux fonctions natives du runtime (`liste.filtrer`, `liste.trier`, `concurrence.lancer`, `reseau.servir_une_requete`) d'invoquer directement des fonctions et fermetures HEXAL compilées en code machine comme de simples pointeurs de fonction C.

### Fast-paths natifs inline et sécurité de pile
- Les opérations arithmétiques (`ADD`, `SUB`, `MUL`), les comparaisons (`EQ`, `NEQ`, `LT`, `LE`, `GT`, `GE`), les branchements booléens (`JMP_IF_FALSE`/`JMP_IF_TRUE`) et les copies de valeurs non-tas exécutent un **fast-path 100 % natif en instructions CPU** sans aucun appel au runtime lorsque les opérandes sont des entiers ou booléens.
- Alignement strict de la pile sur 16 octets garanti avant chaque `call`.
- Sondage automatique des pages de garde Windows par tranches de 4096 octets lorsque le cadre de pile dépasse une page.

---

## 4. Éditeur de liens natif PE32+ et multi-plateforme

### Windows PE32+ (`src/backend/pe_linker.cpp`)
Lors de la construction du compilateur HEXAL lui-même, CMake compile `hexal_rt_base` (`src/runtime/hx_rt_main.cpp` + `hexal_rt_lib`, **sans aucun lexer/parser/AST/interpréteur/LSP**) et l'embarque en tableau d'octets `HX_RT_BASE_PE` via `tools/bin2cpp.cpp`.

Lorsque l'utilisateur exécute `hexal compiler mon_prog.hex -o mon_prog.exe` :
1. `pe_linker` charge l'image PE32+ de base en mémoire et vérifie les en-têtes `MZ`, `PE\0\0` et PE32+ (`0x020B`).
2. Il ajoute deux nouvelles sections PE réelles :
   - **`.hxtext`** (`0x60000020` : `CNT_CODE | MEM_EXECUTE | MEM_READ`) contenant le code machine x86-64 fraîchement généré.
   - **`.hxdata`** (`0x40000040` : `CNT_INITIALIZED_DATA | MEM_READ`) contenant les chaînes UTF-8 et métadonnées.
3. Il résout toutes les relocations `RIP-relative` (`CodeToRodataRel32`) à partir des RVA réelles assignées — garantissant la compatibilité complète avec **ASLR** (`DYNAMICBASE`) sans aucune table de relocations de base supplémentaire.
4. Il localise `g_hx_entry_desc` via sa signature 128 bits (`HX_ENTRY_MAGIC_1`, `HX_ENTRY_MAGIC_2`) et y écrit `entry_rva`, `rodata_rva` et `global_count`.
5. Il nettoie le répertoire Debug, met à jour `NumberOfSections`, `SizeOfImage`, `SizeOfCode`, `SizeOfInitializedData`, calcule le **checksum PE** et écrit l'exécutable final autonome.

### Linux ELF64 et macOS Mach-O 64
- `src/backend/elf_emitter.cpp` génère des binaires ELF64 x86-64 valides (`\x7fELF`, `EM_X86_64`, segments `PT_LOAD` `RX`/`R`, sections `.hxtext`, `.hxdata`, `.shstrtab`, ABI System V AMD64).
- `src/backend/macho_emitter.cpp` génère des binaires Mach-O 64 x86-64 valides (`0xFEEDFACF`, `LC_SEGMENT_64` `__TEXT,__hxtext` et `__DATA_CONST,__hxdata`).

---

## 5. Runtime HEXAL et stratégie mémoire (ARC)

- **Représentation uniforme `HxVal` (16 octets)** : `kind` (32 bits), `flags` (32 bits : `0` immédiat, `1` objet tas compté), `union { int64_t i; double f; HxObjHeader* obj; }`.
- **Comptage automatique de références déterministe (ARC)** :
  - Chaque objet tas possède un `std::atomic<int64_t> refcount` thread-safe.
  - Chaque fonction compilée exécute en épilogue (en sortie normale **et** lors du déroulement d'exception) une boucle compacte de libération sur tous ses registres virtuels dont `flags != 0`.
  - Aucune pause « Stop-The-World » de ramasse-miettes, libération déterministe des ressources (fichiers, sockets, verrous).
- **Exceptions sans coût sur le chemin normal** :
  - L'octet `has_exception` à l'offset `0` de `HxRuntimeAPI` (pointé par `RBX`) est testé par une seule instruction (`cmp byte ptr [rbx], 0; jne handler`).
  - La pile de blocs `TRY_ENTER`/`TRY_LEAVE` est résolue statiquement à la génération de code : zéro allocation de trame d'exception à l'exécution.
  - Chaque thread créé via `concurrence.lancer` reçoit sa propre copie de `HxRuntimeAPI` avec son propre `HxThreadCtx` (pile d'appels et exception active isolées par fil d'exécution).

---

## 6. Architecture d'extension Qt 6 (`HxHostAPI`) et Débogueur DAP

### Isolation ABI C entre runtime console (`/MT`) et plugin Qt 6 (`/MD`)
- Sous Windows, `hexal.exe` et `hexal_rt_base` sont compilés en CRT statique `/MT` afin que tout exécutable console généré soit **100 % autonome sans DLL**.
- Le moteur graphique Qt 6 (`src/qt/`) est compilé en bibliothèque dynamique séparée **`hexal_qt6.dll`** (`/MD`, alignée sur les binaires officiels Qt 6.8.3) communiquant exclusivement via l'ABI C stable **`HxHostAPI`** (`src/runtime/hx_gui_abi.h`, `HX_EXT_ABI_VERSION = 200`).
- Lors d'un `importer interface` (ou `fenetres`, `notifications`, `graphique`, `images`, `audio`, `base_de_donnees`), `hx_extensions.cpp` résout `hexal_qt6.dll`, configure `PATH`, `QT_PLUGIN_PATH` et `QML2_IMPORT_PATH` au niveau noyau Windows (`SetEnvironmentVariableW`) et invoque `hx_extension_get_module`.
- **Arrêt garanti sans crash** : `hx_runtime_shutdown()` libère les globales utilisateur puis appelle explicitement `hx_extension_shutdown()` (qui ferme les fenêtres Qt, détruit `QSystemTrayIcon` et détruit `QApplication` avant la sortie de `main()` et avant `DLL_PROCESS_DETACH`).
- **Sécurité des threads** : tout handle `QtWidget` vérifie le cycle de vie via `QPointer<>`, et `interface.executer_sur_ui()` utilise `QMetaObject::invokeMethod(..., Qt::QueuedConnection)` pour transférer les callbacks sur le thread graphique principal.

### Serveur DAP (`src/debug/dap_server.cpp`)
- Duplique le descripteur `stdout` vers un canal protocole dédié afin que les `afficher()` du programme débogué soient redirigés proprement en événements DAP `output` sans jamais corrompre le flux JSON-RPC.
- S'appuie sur `VMDebugHook` dans `IRVirtualMachine` ainsi que sur les tables de noms de registres (`IRFunc::regNames`, `regIsCell`) et globales (`IRModule::globalNames`) pour offrir points d'arrêt, pas à pas, pile d'appels, inspection des variables et évaluation en direct.

---

## 7. Étude d'auto-hébergement (Bootstrapping)

L'architecture modulaire de HEXAL 2.0.0 prépare directement un compilateur auto-hébergé (réécrit en HEXAL) en 4 étapes progressives :
1. **Étape 1 (prête dès 1.0.0)** : écrire le **Lexer** et le **Formateur** en HEXAL grâce au support complet des chaînes UTF-8, listes, structures, énumérations et fichiers.
2. **Étape 2** : porter le **Parser** et l'**AST** en HEXAL à l'aide des classes, héritage, interfaces et dictionnaires.
3. **Étape 3** : porter l'**Analyseur sémantique** et le générateur **HEXAL IR** en HEXAL (exportant l'IR sérialisée ou directement les octets x86-64 via des tableaux d'octets).
4. **Étape 4** : porter `x86_64_asm` et `pe_linker` en HEXAL (écriture binaire brute dans `fichiers`) pour obtenir un compilateur HEXAL capable de se compiler lui-même (test de point fixe stage-1 === stage-2).
