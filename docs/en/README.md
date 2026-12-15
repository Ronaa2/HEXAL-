# HEXAL 3.0.3 — English Overview

> French is the default primary language of HEXAL (syntax, CLI, diagnostics, and full documentation). This concise guide helps international developers get started quickly and switch diagnostic output to English (`--langue en`).

## What is HEXAL?

**HEXAL 3.0.3** (*The French Intelligent Programming Ecosystem*) is a general-purpose programming language featuring:
- A clean French syntax with Python-like ergonomics (`variable`, `fonction`, `si/alors/sinon/fin`, `selon/cas`, `classe`, `avec ... comme ... faire ... fin`).
- An **independent native x86-64 compiler** (Windows PE, Linux ELF, macOS Mach-O) that generates machine code directly without C++, MSVC, GCC, Clang, LLVM, or Python at user runtime.
- **31 standard library modules**: core (`math`, `texte`, `fichiers`, `systeme`, `json`, `xml`, `regex`, `crypto`, `compression`, `journal`, `temps`, `processus`, `tests`), networking & web (`reseau`, `serveur`, `auth`), databases (`base_de_donnees` SQLite), concurrency & events (`concurrence`, `evenements`), desktop GUI & 3D (`interface` Qt 6 Widgets/QML, `fenetres`, `notifications`, `presse_papiers`, `audio`, `images`, `graphique`, `graphique3d`), config & serialization (`configuration` TOML/JSON, `serialisation` HXB1+CRC32), FFI, and AI (`ia`).
- **AI-Native tooling**: official MCP server (`hexal mcp`), LSP (`hexal lsp`), DAP (`hexal dap`), machine-readable AST/types/diagnostics JSON exports, and verified `HEXAL_AI_CONTEXT.md`.

## Quick Start

### Windows (No Administrator Rights Required)
Run `HEXAL-3.0.3-Setup.exe` — installs into `%LOCALAPPDATA%\Programs\HEXAL\` and updates only your user `PATH`.

### Linux / macOS
Build from source with `./construire-linux.sh` or `./construire-macos.sh` (or install the `.deb` / `.dmg` package from GitHub Releases).

### Enable English Diagnostics
```bash
hexal verifier program.hex --langue en
# Or set permanently:
export HEXAL_LANG=en
```

### Example (`hello.hex`)
```hexal
fonction diviser(a: entier, b: entier) -> Resultat<entier, texte>
    si b == 0 alors
        retourner Echec("Division by zero")
    fin
    retourner Succes(a // b)
fin

selon diviser(42, 6)
    cas Succes(v)
        afficher("Result:", v)
    cas Echec(err)
        afficher("Error:", err)
fin
```

Run directly or compile to a standalone native binary:
```bash
hexal hello.hex
hexal compiler hello.hex -o hello
```

For the complete, CI-verified reference of all 31 modules and syntax rules, see [`HEXAL_AI_CONTEXT.md`](../../HEXAL_AI_CONTEXT.md).
