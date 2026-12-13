# HEXAL 3.0.0 — The Intelligent Native Development Ecosystem (English Documentation)

**HEXAL 3.0.0** is a modern, general-purpose compiled programming language with French syntax, designed for both human developers and seamless collaboration with AI coding agents.

## Key Capabilities

- **True Independent Native x86-64 Compiler**: Compiles `.hex` source through `Lexer → Parser → AST → Sema → HEXAL IR → IR Optimizer (CSE, allocation elision, DCE) → Native x86-64 Codegen → Native Linker` (Windows PE32+, Linux ELF64, macOS Mach-O 64). **Zero C++ transpilation.**
- **Zero External Toolchain for End Users**: The standalone Windows installer (`HEXAL-3.0.0-Setup.exe`) bundles `hexal.exe`, `hexal_qt6.dll`, `hexal_3d.dll`, Qt 6 runtime DLLs/plugins, docs, examples, and VS Code extension 3.0.0 — no Visual Studio, MSVC, GCC, Clang, LLVM, Python, CMake, or Qt SDK required.
- **Multilingual Pedagogical Diagnostics (`fr` default, `en`, `es`, `de`)**: Switch via `--langue en` or `HEXAL_LANG=en`. Same stable error codes (`E1001..E3103`, `W3101..W3103`), UTF-8 Levenshtein typo suggestions, and safe diff-preview auto-fixer (`hexal corriger`).
- **AI-Native & Official MCP Server (`hexal mcp`)**: Versioned JSON exports (`analyser`, `ast`, `types`, `diagnostics`, `documentation`), 10 MCP tools + 3 resources with strict root confinement (`--racine`), `--lecture-seule`, and `--sans-execution`.
- **28 Real Standard Library Modules**: HTTP/HTTPS/WebSocket/TCP/UDP/DNS (`reseau`), native REST framework (`serveur`), JWT HS256 & OAuth 2.0 PKCE S256 (`auth`), XML 1.0 (`xml`), AI connectors & SSE (`ia`), Qt 6 Widgets + Quick/QML (`interface`), SQLite 3 (`base_de_donnees`), and **modular optional 3D OpenGL engine (`graphique3d`)**.
- **Built-in Security & Progressive Packaging**: Static analyzer (`hexal securite analyser`, `SEC001..SEC007`), SHA-256 package lock (`hexal.lock`), and smart `hexal publier` with `manifeste_distribution.json` SHA-256 integrity verification.

## English Guides

- [Installation & Uninstallation](INSTALL.md)
- [Language & Standard Library Quick Guide](LANGUAGE_GUIDE.md)
- [AI-Native Exports & Official MCP Server](AI_AND_MCP.md)
- [Canonical AI Context (`docs/ai/HEXAL_AI_CONTEXT.md`)](../ai/HEXAL_AI_CONTEXT.md)
- [Full French Documentation](../index.md)
