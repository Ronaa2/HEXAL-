# Installing HEXAL 3.0.2

## Windows 10 / 11 (x64) — Standalone Installer

Run **`HEXAL-3.0.2-Setup.exe`** (no admin privileges required for user install):

```powershell
# Interactive GUI wizard
.\HEXAL-3.0.2-Setup.exe

# Silent user install (ideal for CI/automation)
Start-Process .\HEXAL-3.0.2-Setup.exe -ArgumentList "--silencieux" -Wait

# Verify installation (with English diagnostics)
hexal version --detail
hexal environnement
hexal diagnostic
hexal modules verifier
hexal verifier exemples\bonjour.hex --langue en

# Clean uninstall (removes only HEXAL-managed PATH/registry entries)
Start-Process "$env:LOCALAPPDATA\Programs\HEXAL\desinstaller.exe" -ArgumentList "--silencieux","--desinstaller" -Wait
```

## Linux (x64) & macOS (ARM64 / x64)

```bash
# Build locally from source (requires CMake + C++20 compiler; Qt 6 optional for GUI/3D)
./construire-linux.sh

# Build Linux .deb or .rpm packages
./packaging/linux/construire-deb.sh dist-deb
./packaging/linux/construire-rpm.sh dist-rpm

# Build macOS .dmg bundle
./packaging/macos/construire-dmg.sh dist-dmg
```

> **Platform validation status**: Windows 11 x64 is natively compiled, tested, and clean-environment verified locally. Linux x64 and macOS ARM64 builds, tests, and `.deb`/`.dmg` packaging are automated in `.github/workflows/ci.yml`.
