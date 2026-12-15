// ============================================================================
// HEXAL — Installateur & Assistant de maintenance natif Windows (Refonte 3.0.3)
//   • Interface DPI-aware (PerMonitorV2), double-buffered, 0 chevauchement
//   • Contrôles entièrement owner-drawn (boutons, cases à cocher, cartes radio)
//     pour un rendu moderne et lisible sur thème sombre Windows 10/11
//   • 100 % en français, zéro dépendance DLL externe (/MT), manifeste asInvoker
//   • Installation standard sans droits administrateur : %LOCALAPPDATA%\Programs\HEXAL\
//   • Nettoyage automatique des anciennes installations conflictuelles (%LOCALAPPDATA%\HEXAL,
//     anciens raccourcis Menu Démarrer HEXAL 3.0.0/3.1.0/etc.) en préservant les projets perso
//   • Gestion sûre du PATH utilisateur (prioritaire en tête, sans doublon, retrait ciblé)
//   • Auto-vérification de la version exacte de hexal.exe après extraction
// ============================================================================

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shlwapi.h>

#include "common/hx_version.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <functional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr wchar_t HEXAL_VER_W[] = HEXAL_VERSION_WIDE;
constexpr wchar_t UNINSTALL_REG_SUBKEY[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\HEXAL";
constexpr char PAYLOAD_MAGIC[8] = {'H', 'X', '3', 'Z', 'I', 'P', '0', '0'};

// Palette HEXAL (Contraste WCAG AA vérifié sur fond sombre)
constexpr COLORREF COL_BG        = RGB(13, 19, 36);    // #0D1324
constexpr COLORREF COL_SIDEBAR   = RGB(9, 14, 27);     // #090E1B
constexpr COLORREF COL_CARD      = RGB(26, 36, 56);    // #1A2438
constexpr COLORREF COL_CARD_HI   = RGB(32, 45, 70);    // #202D46
constexpr COLORREF COL_BORDER    = RGB(52, 68, 96);    // #344460
constexpr COLORREF COL_ACCENT    = RGB(79, 70, 229);   // #4F46E5 Indigo
constexpr COLORREF COL_ACCENT_HI = RGB(109, 102, 245); // #6D66F5 Indigo clair
constexpr COLORREF COL_CYAN      = RGB(34, 211, 238);  // #22D3EE Cyan lisible
constexpr COLORREF COL_GREEN     = RGB(52, 211, 153);  // #34D399 Émeraude
constexpr COLORREF COL_DANGER    = RGB(220, 38, 38);   // #DC2626
constexpr COLORREF COL_DANGER_HI = RGB(185, 28, 28);   // #B91C1C
constexpr COLORREF COL_TEXT      = RGB(244, 247, 252); // #F4F7FC
constexpr COLORREF COL_MUTED     = RGB(165, 180, 203); // #A5B4CB
constexpr COLORREF COL_DISABLED  = RGB(118, 134, 158); // #76869E
constexpr COLORREF COL_INPUT_BG  = RGB(15, 23, 42);    // #0F172A

constexpr UINT WM_APP_PROGRESS = WM_APP + 10;
constexpr UINT WM_APP_DONE     = WM_APP + 11;

enum CtrlId {
    IDC_BTN_BACK = 201,
    IDC_BTN_NEXT = 202,
    IDC_BTN_CANCEL = 203,
    IDC_BTN_MAINT_REPAIR = 204,
    IDC_BTN_MAINT_UNINST = 205,
    IDC_RAD_USER = 210,
    IDC_RAD_SYSTEM = 211,
    IDC_EDIT_DIR = 220,
    IDC_BTN_BROWSE = 221,
    IDC_CHK_CORE = 230,
    IDC_CHK_QT = 231,
    IDC_CHK_3D = 232,
    IDC_CHK_DOCS = 233,
    IDC_CHK_EXAMPLES = 234,
    IDC_CHK_VSCODE = 235,
    IDC_CHK_PATH = 236,
    IDC_CHK_ASSOC = 237,
    IDC_CHK_SHORTCUT = 238,
    IDC_CHK_OPEN_TERM = 240
};

struct SetupConfig {
    fs::path sourceDir;
    fs::path installDir;
    bool systemScope = false; // false = Utilisateur (sans admin, recommandé), true = Système (admin)
    bool compQt = true;
    bool comp3D = true;
    bool compDocs = true;
    bool compExamples = true;
    bool compVsCode = true;
    bool modifyPath = true;
    bool registerAssoc = true;
    bool createShortcut = true;
    bool openTerminalOnFinish = false;
    bool silent = false;
    bool repair = false;
    bool uninstall = false;
    bool skipRegistry = false;
    fs::path captureDir; // Hidden QA flag: --capture-ecrans <dir>
};

// ============================================================================
// Utilitaires système & Registre
// ============================================================================

std::wstring toLowerW(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}

std::wstring normalizePathEntry(std::wstring s) {
    while (!s.empty() && (s.front() == L' ' || s.front() == L'"')) s.erase(s.begin());
    while (!s.empty() && (s.back() == L' ' || s.back() == L'"')) s.pop_back();
    std::replace(s.begin(), s.end(), L'/', L'\\');
    while (s.size() > 3 && s.back() == L'\\') s.pop_back();
    return s;
}

std::vector<std::wstring> splitPathList(const std::wstring& raw) {
    std::vector<std::wstring> out;
    size_t start = 0;
    while (start <= raw.size()) {
        size_t semi = raw.find(L';', start);
        std::wstring part = (semi == std::wstring::npos) ? raw.substr(start) : raw.substr(start, semi - start);
        if (!part.empty()) out.push_back(part);
        if (semi == std::wstring::npos) break;
        start = semi + 1;
    }
    return out;
}

std::wstring joinPathList(const std::vector<std::wstring>& parts) {
    std::wstring res;
    for (size_t i = 0; i < parts.size(); ++i) {
        if (i) res += L";";
        res += parts[i];
    }
    return res;
}

fs::path getSelfExePath() {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return fs::path(buf);
}

fs::path defaultUserInstallDir() {
    wchar_t buf[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH) > 0) {
        return fs::path(buf) / L"Programs" / L"HEXAL";
    }
    return fs::path(L"C:\\HEXAL");
}

fs::path defaultUserDataDir() {
    wchar_t buf[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH) > 0) {
        return fs::path(buf) / L"HEXAL";
    }
    return fs::path(L"C:\\HEXAL_Data");
}

fs::path defaultSystemInstallDir() {
    wchar_t buf[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"ProgramFiles", buf, MAX_PATH) > 0) {
        return fs::path(buf) / L"HEXAL";
    }
    return fs::path(L"C:\\Program Files\\HEXAL");
}

void broadcastEnvChange() {
    DWORD_PTR res = 0;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0,
                        reinterpret_cast<LPARAM>(L"Environment"),
                        SMTO_ABORTIFHUNG, 1500, &res);
}

bool readRegString(HKEY root, const wchar_t* subkey, const wchar_t* valueName, std::wstring& out) {
    HKEY hk = nullptr;
    if (RegOpenKeyExW(root, subkey, 0, KEY_READ, &hk) != ERROR_SUCCESS) return false;
    DWORD type = 0, bytes = 0;
    LONG rc = RegQueryValueExW(hk, valueName, nullptr, &type, nullptr, &bytes);
    if (rc != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || bytes < sizeof(wchar_t)) {
        RegCloseKey(hk);
        return false;
    }
    std::wstring buf(bytes / sizeof(wchar_t), L'\0');
    rc = RegQueryValueExW(hk, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(buf.data()), &bytes);
    RegCloseKey(hk);
    if (rc != ERROR_SUCCESS) return false;
    while (!buf.empty() && buf.back() == L'\0') buf.pop_back();
    out = std::move(buf);
    return true;
}

bool writeRegString(HKEY root, const wchar_t* subkey, const wchar_t* valueName, const std::wstring& val, DWORD type = REG_SZ) {
    HKEY hk = nullptr;
    if (RegCreateKeyExW(root, subkey, 0, nullptr, 0, KEY_WRITE, nullptr, &hk, nullptr) != ERROR_SUCCESS) return false;
    DWORD bytes = static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t));
    LONG rc = RegSetValueExW(hk, valueName, 0, type, reinterpret_cast<const BYTE*>(val.c_str()), bytes);
    RegCloseKey(hk);
    return rc == ERROR_SUCCESS;
}

void deleteRegValue(HKEY root, const wchar_t* subkey, const wchar_t* valueName) {
    HKEY hk = nullptr;
    if (RegOpenKeyExW(root, subkey, 0, KEY_SET_VALUE, &hk) == ERROR_SUCCESS) {
        RegDeleteValueW(hk, valueName);
        RegCloseKey(hk);
    }
}

// Place `entry` AT THE FRONT of User (HKCU) or System (HKLM) PATH so this version always takes priority!
// Deduplicates and cleans stale legacy %LOCALAPPDATA%\HEXAL entries.
bool addPathEntry(bool systemScope, const std::wstring& entry, bool& wasAdded, std::wstring& err) {
    wasAdded = false;
    HKEY root = systemScope ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
    const wchar_t* subkey = systemScope
        ? L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"
        : L"Environment";
    std::wstring cleanEntry = normalizePathEntry(entry);
    std::wstring normTarget = toLowerW(cleanEntry);
    std::wstring normLegacy = toLowerW(normalizePathEntry(defaultUserDataDir().wstring()));

    std::wstring curPath;
    readRegString(root, subkey, L"Path", curPath);
    auto parts = splitPathList(curPath);

    bool alreadyPresent = false;
    for (const auto& p : parts) {
        if (toLowerW(normalizePathEntry(p)) == normTarget) {
            alreadyPresent = true;
            break;
        }
    }

    std::vector<std::wstring> nextParts;
    nextParts.push_back(cleanEntry);
    for (const auto& p : parts) {
        std::wstring np = toLowerW(normalizePathEntry(p));
        if (np.empty() || np == normTarget) continue;
        if (!systemScope && np == normLegacy && normLegacy != normTarget) continue;
        nextParts.push_back(p);
    }

    if (!alreadyPresent) wasAdded = true;
    std::wstring nextPath = joinPathList(nextParts);
    if (nextPath == curPath) return true;

    if (!writeRegString(root, subkey, L"Path", nextPath, REG_EXPAND_SZ)) {
        err = systemScope
            ? L"Droits administrateur requis pour modifier le PATH système. Choisissez l'installation utilisateur."
            : L"Impossible de mettre à jour la variable PATH utilisateur.";
        return false;
    }
    broadcastEnvChange();
    return true;
}

bool removePathEntry(bool systemScope, const std::wstring& entry) {
    if (entry.empty()) return true;
    HKEY root = systemScope ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
    const wchar_t* subkey = systemScope
        ? L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"
        : L"Environment";
    std::wstring normTarget = toLowerW(normalizePathEntry(entry));
    std::wstring curPath;
    if (!readRegString(root, subkey, L"Path", curPath)) return true;
    auto parts = splitPathList(curPath);
    std::vector<std::wstring> kept;
    bool removed = false;
    for (const auto& p : parts) {
        if (toLowerW(normalizePathEntry(p)) == normTarget) {
            removed = true;
            continue;
        }
        kept.push_back(p);
    }
    if (!removed) return true;
    bool ok = writeRegString(root, subkey, L"Path", joinPathList(kept), REG_EXPAND_SZ);
    if (ok) broadcastEnvChange();
    return ok;
}

void copyDirSafe(const fs::path& src, const fs::path& dst) {
    std::error_code ec;
    if (!fs::is_directory(src, ec)) return;
    fs::create_directories(dst, ec);
    for (const auto& e : fs::recursive_directory_iterator(src, ec)) {
        auto rel = fs::relative(e.path(), src, ec);
        if (rel.empty()) continue;
        std::wstring first = rel.begin()->wstring();
        if (first == L"dist" || first == L"build" || first == L".git") continue;
        fs::path target = dst / rel;
        if (e.is_directory()) fs::create_directories(target, ec);
        else if (e.is_regular_file()) {
            fs::create_directories(target.parent_path(), ec);
            fs::copy_file(e.path(), target, fs::copy_options::overwrite_existing, ec);
        }
    }
}

std::string wToU8(const std::wstring& w) {
    int sz = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(sz), '\0');
    if (sz > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), sz, nullptr, nullptr);
    return s;
}

std::wstring u8ToW(const std::string& s) {
    int sz = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(sz), L'\0');
    if (sz > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), sz);
    return w;
}

void saveInstallManifest(const fs::path& dir, const SetupConfig& cfg, const std::wstring& addedPathEntry, bool addedNow) {
    std::ofstream f(dir / L"hexal_install.ini", std::ios::binary | std::ios::trunc);
    f << "version=" HEXAL_VERSION_STR "\n";
    f << "scope=" << (cfg.systemScope ? "system" : "user") << "\n";
    f << "path_added=" << (addedNow ? "1" : "0") << "\n";
    f << "path_entry=" << wToU8(addedPathEntry) << "\n";
    f << "comp_qt=" << (cfg.compQt ? "1" : "0") << "\n";
    f << "comp_3d=" << (cfg.comp3D ? "1" : "0") << "\n";
    f << "comp_docs=" << (cfg.compDocs ? "1" : "0") << "\n";
    f << "comp_examples=" << (cfg.compExamples ? "1" : "0") << "\n";
    f << "comp_vscode=" << (cfg.compVsCode ? "1" : "0") << "\n";
    f << "assoc=" << (cfg.registerAssoc ? "1" : "0") << "\n";
}

bool loadInstallManifest(const fs::path& dir, bool& systemScope, std::wstring& pathEntry, bool& pathAdded) {
    std::ifstream f(dir / L"hexal_install.ini", std::ios::binary);
    if (!f) return false;
    std::string line;
    while (std::getline(f, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (k == "scope") systemScope = (v == "system");
        else if (k == "path_added") pathAdded = (v == "1");
        else if (k == "path_entry") pathEntry = u8ToW(v);
    }
    return true;
}

bool detectEmbeddedPayload(const fs::path& exePath, uint64_t& outOffset, uint64_t& outSize) {
    std::ifstream f(exePath, std::ios::binary | std::ios::ate);
    if (!f) return false;
    auto total = f.tellg();
    if (total < 24) return false;
    f.seekg(total - static_cast<std::streamoff>(24));
    char magic[8]{};
    uint64_t off = 0, sz = 0;
    f.read(magic, 8);
    f.read(reinterpret_cast<char*>(&off), 8);
    f.read(reinterpret_cast<char*>(&sz), 8);
    if (std::memcmp(magic, PAYLOAD_MAGIC, 8) != 0) return false;
    if (off + sz + 24 != static_cast<uint64_t>(total)) return false;
    outOffset = off;
    outSize = sz;
    return true;
}

bool runCommandHidden(const std::wstring& cmdLine, DWORD timeoutMs = 180000) {
    STARTUPINFOW si{}; si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring mut = cmdLine;
    if (!CreateProcessW(nullptr, mut.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    WaitForSingleObject(pi.hProcess, timeoutMs);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

void stageAwayLockedBinaries(const fs::path& dstDir) {
    std::error_code ec;
    static const wchar_t* CORE_BINS[] = {L"hexal.exe", L"hexal_qt6.dll", L"hexal_3d.dll"};
    for (const wchar_t* name : CORE_BINS) {
        fs::path target = dstDir / name;
        fs::path oldPath = dstDir / (std::wstring(name) + L".ancien");
        DeleteFileW(oldPath.c_str());
        if (fs::is_regular_file(target, ec)) {
            if (!DeleteFileW(target.c_str())) {
                if (!MoveFileExW(target.c_str(), oldPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                    fs::path uniqOld = dstDir / (std::wstring(name) + L".ancien." + std::to_wstring(GetCurrentProcessId()));
                    MoveFileExW(target.c_str(), uniqOld.c_str(), MOVEFILE_REPLACE_EXISTING);
                }
            }
        }
    }
}

// Neutralizes legacy HEXAL 2.0/3.0 binaries left in %LOCALAPPDATA%\HEXAL
// WITHOUT ever touching plugins/, paquets/, cache/ or user projects!
bool neutralizeLegacyUserDir(const fs::path& targetInstallDir) {
    std::error_code ec;
    fs::path legacyDir = defaultUserDataDir();
    if (toLowerW(normalizePathEntry(legacyDir.wstring())) == toLowerW(normalizePathEntry(targetInstallDir.wstring()))) {
        return false;
    }
    if (!fs::is_directory(legacyDir, ec)) return false;

    bool cleaned = false;
    static const wchar_t* LEGACY_FILES[] = {
        L"hexal.exe", L"hexal_qt6.dll", L"hexal_3d.dll", L"desinstaller.exe",
        L"hexal.exe.ancien", L"hexal_qt6.dll.ancien", L"hexal_3d.dll.ancien",
        L"VERSION", L"hexal_install.ini", L"qt.conf",
        L"README.md", L"INSTALLATION.md", L"CHANGELOG.md", L"MIGRATION_2_VERS_3.md",
        L"CONTRIBUER.md", L"HEXAL_AI_CONTEXT.md", L"AGENTS.md", L"LICENSE"
    };
    static const wchar_t* LEGACY_DIRS[] = {
        L"qt", L"docs", L"exemples", L"applications", L"benchmarks", L"vscode-hexal", L"tests"
    };
    for (const wchar_t* f : LEGACY_FILES) {
        fs::path p = legacyDir / f;
        if (fs::is_regular_file(p, ec)) {
            cleaned = true;
            if (!DeleteFileW(p.c_str())) {
                MoveFileExW(p.c_str(), (p.wstring() + L".ancien").c_str(), MOVEFILE_REPLACE_EXISTING);
            }
        }
    }
    for (const wchar_t* d : LEGACY_DIRS) {
        fs::path p = legacyDir / d;
        if (fs::is_directory(p, ec)) {
            cleaned = true;
            fs::remove_all(p, ec);
        }
    }
    // Opportunistically clean legacy %LOCALAPPDATA%\HEXAL from HKLM if writable (never fails if non-admin!)
    std::wstring normLeg = toLowerW(normalizePathEntry(legacyDir.wstring()));
    std::wstring hklmHome;
    if (readRegString(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", L"HEXAL_HOME", hklmHome)) {
        if (toLowerW(normalizePathEntry(hklmHome)) == normLeg) {
            deleteRegValue(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment", L"HEXAL_HOME");
            broadcastEnvChange();
        }
    }
    removePathEntry(true, legacyDir.wstring());
    return cleaned;
}

bool verifyInstalledVersion(const fs::path& hexalExe, std::wstring& observedOut) {
    SECURITY_ATTRIBUTES sa{};
    sa.nLength = sizeof(sa);
    sa.bInheritHandle = TRUE;
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return false;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = wr;
    si.hStdError = wr;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"\"" + hexalExe.wstring() + L"\" version";
    BOOL started = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(wr);
    if (!started) {
        CloseHandle(rd);
        return false;
    }
    std::string out;
    char buf[512];
    DWORD got = 0;
    while (ReadFile(rd, buf, sizeof(buf), &got, nullptr) && got > 0) {
        out.append(buf, got);
    }
    WaitForSingleObject(pi.hProcess, 10000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    CloseHandle(rd);
    while (!out.empty() && (out.back() == '\r' || out.back() == '\n')) out.pop_back();
    observedOut = u8ToW(out);
    return code == 0 && out.find(HEXAL_VERSION_STR) != std::string::npos;
}

bool extractEmbeddedPayload(const fs::path& exePath, uint64_t off, uint64_t sz, const fs::path& dstDir) {
    stageAwayLockedBinaries(dstDir);
    wchar_t tmpDir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmpDir);
    fs::path tmpZip = fs::path(tmpDir) / (L"hexal_payload_" + std::to_wstring(GetCurrentProcessId()) + L".zip");
    {
        std::ifstream in(exePath, std::ios::binary);
        std::ofstream out(tmpZip, std::ios::binary | std::ios::trunc);
        if (!in || !out) return false;
        in.seekg(static_cast<std::streamoff>(off));
        std::vector<char> buf(65536);
        uint64_t rem = sz;
        while (rem > 0) {
            size_t chunk = static_cast<size_t>(std::min<uint64_t>(rem, buf.size()));
            in.read(buf.data(), static_cast<std::streamsize>(chunk));
            std::streamsize got = in.gcount();
            if (got <= 0) break;
            out.write(buf.data(), got);
            rem -= static_cast<uint64_t>(got);
        }
    }
    wchar_t sysDir[MAX_PATH]{};
    GetSystemDirectoryW(sysDir, MAX_PATH);
    fs::path tarExe = fs::path(sysDir) / L"tar.exe";
    fs::path psExe = fs::path(sysDir) / L"WindowsPowerShell" / L"v1.0" / L"powershell.exe";
    std::error_code ec;
    bool ok = false;
    if (fs::is_regular_file(tarExe, ec)) {
        ok = runCommandHidden(L"\"" + tarExe.wstring() + L"\" -xf \"" + tmpZip.wstring() + L"\" -C \"" + dstDir.wstring() + L"\"");
    }
    if (!ok) {
        std::wstring ps = fs::is_regular_file(psExe, ec) ? (L"\"" + psExe.wstring() + L"\"") : L"powershell";
        ok = runCommandHidden(ps + L" -NoProfile -WindowStyle Hidden -Command \"Expand-Archive -Path '" +
                              tmpZip.wstring() + L"' -DestinationPath '" + dstDir.wstring() + L"' -Force\"");
    }
    fs::remove(tmpZip, ec);
    return ok;
}

bool copyUninstallerStub(const fs::path& selfExe, const fs::path& uninstExe) {
    uint64_t off = 0, sz = 0;
    std::error_code ec;
    if (!detectEmbeddedPayload(selfExe, off, sz)) {
        fs::copy_file(selfExe, uninstExe, fs::copy_options::overwrite_existing, ec);
        return !ec;
    }
    std::ifstream in(selfExe, std::ios::binary);
    std::ofstream out(uninstExe, std::ios::binary | std::ios::trunc);
    if (!in || !out) return false;
    std::vector<char> buf(65536);
    uint64_t rem = off;
    while (rem > 0) {
        size_t chunk = static_cast<size_t>(std::min<uint64_t>(rem, buf.size()));
        in.read(buf.data(), static_cast<std::streamsize>(chunk));
        std::streamsize got = in.gcount();
        if (got <= 0) break;
        out.write(buf.data(), got);
        rem -= static_cast<uint64_t>(got);
    }
    return true;
}

void registerHexFileAssociation(const fs::path& installDir) {
    std::wstring exe = (installDir / L"hexal.exe").wstring();
    std::wstring icon = exe + L",0";
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\.hex", L"", L"HEXAL.SourceFile");
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\.hex", L"Content Type", L"text/plain");
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile", L"", L"Programme source HEXAL");
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile\\DefaultIcon", L"", icon);
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile\\shell\\open", L"", L"Exécuter avec HEXAL " HEXAL_VERSION_WIDE);
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile\\shell\\open\\command", L"",
                   L"\"" + exe + L"\" \"%1\" %*");
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile\\shell\\run", L"", L"Lancer dans un terminal HEXAL");
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile\\shell\\run\\command", L"",
                   L"powershell.exe -NoExit -Command \"& '" + exe + L"' '%1'\"");
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.ProjectManifest", L"", L"Manifeste de projet HEXAL");
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.ProjectManifest\\DefaultIcon", L"", icon);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

void unregisterHexFileAssociation() {
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\.hex");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.ProjectManifest");
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

fs::path getStartMenuProgramsRoot() {
    wchar_t buf[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAMS, nullptr, 0, buf))) {
        return fs::path(buf);
    }
    return {};
}

// Cleans ALL previous versioned Start Menu folders ("HEXAL 2.0.0", "HEXAL 3.0.0", "HEXAL 3.1.0", "HEXAL 3.0.2", "HEXAL")
void cleanAllHexalStartMenuFolders() {
    fs::path progRoot = getStartMenuProgramsRoot();
    if (progRoot.empty()) return;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(progRoot, ec)) {
        if (!entry.is_directory(ec)) continue;
        std::wstring name = toLowerW(entry.path().filename().wstring());
        if (name == L"hexal" || name.rfind(L"hexal ", 0) == 0) {
            fs::remove_all(entry.path(), ec);
        }
    }
}

void createStartMenuShortcut(const fs::path& installDir) {
    cleanAllHexalStartMenuFolders();
    fs::path progRoot = getStartMenuProgramsRoot();
    if (progRoot.empty()) return;
    fs::path smDir = progRoot / L"HEXAL";
    std::error_code ec;
    fs::create_directories(smDir, ec);
    IShellLinkW* psl = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&psl)))) {
        psl->SetPath(L"powershell.exe");
        // Dynamically executes the exact installed hexal.exe — NEVER displays a hardcoded stale version!
        std::wstring args = L"-NoExit -Command \"$env:PATH = '" + installDir.wstring() +
                            L";' + $env:PATH; $env:HEXAL_HOME = '" + installDir.wstring() +
                            L"'; & '" + (installDir / L"hexal.exe").wstring() +
                            L"' version --detail\"";
        psl->SetArguments(args.c_str());
        psl->SetWorkingDirectory(installDir.wstring().c_str());
        psl->SetIconLocation((installDir / L"hexal.exe").wstring().c_str(), 0);
        psl->SetDescription(L"Terminal PowerShell officiel HEXAL " HEXAL_VERSION_WIDE);
        IPersistFile* ppf = nullptr;
        if (SUCCEEDED(psl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&ppf)))) {
            ppf->Save((smDir / L"Terminal HEXAL.lnk").wstring().c_str(), TRUE);
            ppf->Release();
        }
        psl->Release();
    }
}

fs::path findSourceDir() {
    fs::path selfDir = getSelfExePath().parent_path();
    std::error_code ec;
    if (fs::is_regular_file(selfDir / L"hexal.exe", ec)) return selfDir;
    if (fs::is_regular_file(selfDir.parent_path().parent_path() / L"hexal.exe", ec))
        return selfDir.parent_path().parent_path();
    if (fs::is_regular_file(fs::current_path() / L"hexal.exe", ec)) return fs::current_path();
    return selfDir;
}

using ProgressCb = std::function<void(int pct, const std::wstring& msg)>;

bool performInstall(const SetupConfig& cfg, std::wstring& report, std::wstring* verifiedVerOut = nullptr, const ProgressCb& cb = nullptr) {
    auto step = [&](int pct, const std::wstring& msg) { if (cb) cb(pct, msg); };

    fs::path selfExe = getSelfExePath();
    fs::path src = cfg.sourceDir.empty() ? findSourceDir() : cfg.sourceDir;
    fs::path dst = cfg.installDir;
    std::error_code ec;

    uint64_t payOff = 0, paySz = 0;
    bool hasEmbedded = detectEmbeddedPayload(selfExe, payOff, paySz);
    if (!hasEmbedded && !fs::is_regular_file(src / L"hexal.exe", ec)) {
        report = L"Fichier hexal.exe introuvable dans : " + src.wstring();
        return false;
    }

    step(8, L"Préparation du dossier d'installation...");
    fs::create_directories(dst, ec);
    if (ec) {
        report = L"Impossible de créer le dossier : " + dst.wstring() + L" (vérifiez les droits d'écriture).";
        return false;
    }
    if (!cfg.skipRegistry) {
        fs::path uData = defaultUserDataDir();
        fs::create_directories(uData / L"plugins", ec);
        fs::create_directories(uData / L"paquets", ec);
        if (neutralizeLegacyUserDir(dst)) {
            step(14, L"Anciens binaires conflictuels nettoyés (projets, plugins et paquets préservés).");
        }
    }

    if (hasEmbedded) {
        step(25, L"Extraction autonome de HEXAL " HEXAL_VERSION_WIDE L" et du runtime Qt 6...");
        if (!extractEmbeddedPayload(selfExe, payOff, paySz, dst) || !fs::is_regular_file(dst / L"hexal.exe", ec)) {
            report = L"Échec de l'extraction de l'archive embarquée HEXAL " HEXAL_VERSION_WIDE L".";
            return false;
        }
        step(55, L"Application de votre sélection de composants...");
        if (!cfg.compQt) {
            fs::remove(dst / L"hexal_qt6.dll", ec);
            if (!cfg.comp3D) {
                fs::remove_all(dst / L"qt", ec);
                fs::remove(dst / L"qt.conf", ec);
            }
        }
        if (!cfg.comp3D) fs::remove(dst / L"hexal_3d.dll", ec);
        if (!cfg.compDocs) fs::remove_all(dst / L"docs", ec);
        if (!cfg.compExamples) {
            fs::remove_all(dst / L"exemples", ec);
            fs::remove_all(dst / L"applications", ec);
            fs::remove_all(dst / L"benchmarks", ec);
        }
        if (!cfg.compVsCode) fs::remove_all(dst / L"vscode-hexal", ec);
    } else {
        stageAwayLockedBinaries(dst);
        step(20, L"Copie du compilateur natif, du runtime et de la CLI...");
        fs::copy_file(src / L"hexal.exe", dst / L"hexal.exe", fs::copy_options::overwrite_existing, ec);
        if (ec) { report = L"Échec de copie de hexal.exe."; return false; }

        if (cfg.compQt && fs::is_regular_file(src / L"hexal_qt6.dll", ec)) {
            step(35, L"Copie de l'extension graphique Qt 6...");
            fs::copy_file(src / L"hexal_qt6.dll", dst / L"hexal_qt6.dll", fs::copy_options::overwrite_existing, ec);
        }
        if (cfg.comp3D && fs::is_regular_file(src / L"hexal_3d.dll", ec)) {
            step(45, L"Copie du moteur 3D OpenGL...");
            fs::copy_file(src / L"hexal_3d.dll", dst / L"hexal_3d.dll", fs::copy_options::overwrite_existing, ec);
        }
        if ((cfg.compQt || cfg.comp3D) && fs::is_directory(src / L"qt", ec)) {
            step(52, L"Copie du runtime Qt 6 embarqué...");
            copyDirSafe(src / L"qt", dst / L"qt");
            if (fs::is_regular_file(src / L"qt.conf", ec))
                fs::copy_file(src / L"qt.conf", dst / L"qt.conf", fs::copy_options::overwrite_existing, ec);
        }
        if (cfg.compDocs) {
            step(60, L"Copie de la documentation, de la licence et du contexte IA...");
            if (fs::is_directory(src / L"docs", ec)) copyDirSafe(src / L"docs", dst / L"docs");
            for (const wchar_t* f : {L"LICENSE", L"README.md", L"INSTALLATION.md", L"CHANGELOG.md", L"HEXAL_AI_CONTEXT.md", L"HEXAL_MODULES_AUDIT.md", L"HEXAL_MODULES_REPORT.json", L"AGENTS.md", L"VERSION"}) {
                if (fs::is_regular_file(src / f, ec)) fs::copy_file(src / f, dst / f, fs::copy_options::overwrite_existing, ec);
            }
        }
        if (cfg.compExamples) {
            step(68, L"Copie des exemples, tutoriels et applications...");
            for (const wchar_t* sub : {L"exemples", L"applications", L"benchmarks"}) {
                if (fs::is_directory(src / sub, ec)) copyDirSafe(src / sub, dst / sub);
            }
        }
        if (cfg.compVsCode && fs::is_directory(src / L"vscode-hexal", ec)) {
            copyDirSafe(src / L"vscode-hexal", dst / L"vscode-hexal");
        }
    }

    step(70, L"Vérification de la version installée de hexal.exe...");
    std::wstring verObs;
    if (!verifyInstalledVersion(dst / L"hexal.exe", verObs)) {
        report = L"Le fichier hexal.exe installé ne correspond pas à la version " HEXAL_VERSION_WIDE
                 L" (reçu : " + verObs + L"). Fermez les processus HEXAL actifs et relancez l'installateur.";
        return false;
    }
    if (verifiedVerOut) *verifiedVerOut = verObs;

    step(76, L"Création de l'assistant de maintenance et désinstallation...");
    fs::path uninstExe = dst / L"desinstaller.exe";
    if (toLowerW(selfExe.wstring()) != toLowerW(uninstExe.wstring())) {
        copyUninstallerStub(selfExe, uninstExe);
    }

    bool prevScope = cfg.systemScope;
    std::wstring prevEntry;
    bool prevAdded = false;
    loadInstallManifest(dst, prevScope, prevEntry, prevAdded);

    bool pathAddedNow = prevAdded;
    std::wstring pathEntry = dst.wstring();
    if (cfg.modifyPath && !cfg.skipRegistry) {
        step(82, cfg.systemScope ? L"Mise à jour prioritaire du PATH système..." : L"Mise à jour prioritaire du PATH utilisateur (sans admin)...");
        std::wstring perr;
        bool added = false;
        if (!addPathEntry(cfg.systemScope, dst.wstring(), added, perr)) {
            report = perr;
            return false;
        }
        pathAddedNow = pathAddedNow || added;
    }

    if (!cfg.skipRegistry) {
        HKEY envRoot = cfg.systemScope ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
        const wchar_t* envSub = cfg.systemScope
            ? L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"
            : L"Environment";
        writeRegString(envRoot, envSub, L"HEXAL_HOME", dst.wstring());
        broadcastEnvChange();

        step(88, L"Enregistrement dans Windows (Applications installées)...");
        HKEY unRoot = cfg.systemScope ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
        writeRegString(unRoot, UNINSTALL_REG_SUBKEY, L"DisplayName", L"HEXAL " HEXAL_VERSION_WIDE L" — Écosystème de développement français");
        writeRegString(unRoot, UNINSTALL_REG_SUBKEY, L"DisplayVersion", HEXAL_VER_W);
        writeRegString(unRoot, UNINSTALL_REG_SUBKEY, L"Publisher", L"Projet HEXAL");
        writeRegString(unRoot, UNINSTALL_REG_SUBKEY, L"InstallLocation", dst.wstring());
        writeRegString(unRoot, UNINSTALL_REG_SUBKEY, L"UninstallString", L"\"" + uninstExe.wstring() + L"\" --desinstaller");
        writeRegString(unRoot, UNINSTALL_REG_SUBKEY, L"ModifyPath", L"\"" + uninstExe.wstring() + L"\"");
        writeRegString(unRoot, UNINSTALL_REG_SUBKEY, L"DisplayIcon", (dst / L"hexal.exe").wstring() + L",0");
    }

    saveInstallManifest(dst, cfg, pathEntry, pathAddedNow);

    if (cfg.registerAssoc && !cfg.skipRegistry) {
        step(91, L"Association des fichiers .hex et hexal.toml...");
        registerHexFileAssociation(dst);
    }
    if (cfg.createShortcut && !cfg.skipRegistry) {
        step(94, L"Mise à jour du raccourci « Terminal HEXAL » (Menu Démarrer)...");
        createStartMenuShortcut(dst);
    }
    if (cfg.compVsCode && !cfg.skipRegistry) {
        fs::path vsix = dst / L"vscode-hexal" / (L"hexal-language-" + std::wstring(HEXAL_VER_W) + L".vsix");
        if (fs::is_regular_file(vsix, ec)) {
            step(97, L"Installation de l'extension Visual Studio Code...");
            runCommandHidden(L"cmd.exe /c code --install-extension \"" + vsix.wstring() + L"\" --force", 30000);
        }
    }

    step(100, L"HEXAL " HEXAL_VERSION_WIDE L" a été installé et vérifié avec succès !");
    report = L"HEXAL " HEXAL_VERSION_WIDE L" installé dans : " + dst.wstring();
    return true;
}

bool performUninstall(const SetupConfig& cfg, std::wstring& report, const ProgressCb& cb = nullptr) {
    auto step = [&](int pct, const std::wstring& msg) { if (cb) cb(pct, msg); };

    fs::path dst = cfg.installDir;
    if (dst.empty()) {
        std::wstring regLoc;
        if (readRegString(HKEY_CURRENT_USER, UNINSTALL_REG_SUBKEY, L"InstallLocation", regLoc) ||
            readRegString(HKEY_LOCAL_MACHINE, UNINSTALL_REG_SUBKEY, L"InstallLocation", regLoc)) {
            dst = fs::path(regLoc);
        } else {
            dst = getSelfExePath().parent_path();
        }
    }

    bool systemScope = cfg.systemScope;
    std::wstring pathEntry;
    bool pathAdded = false;
    loadInstallManifest(dst, systemScope, pathEntry, pathAdded);

    step(25, L"Retrait ciblé de l'entrée PATH créée par HEXAL...");
    if (pathAdded && !pathEntry.empty() && !cfg.skipRegistry) {
        removePathEntry(systemScope, pathEntry);
    }

    if (!cfg.skipRegistry) {
        step(50, L"Suppression des clés de registre, associations et raccourcis...");
        HKEY envRoot = systemScope ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
        const wchar_t* envSub = systemScope
            ? L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"
            : L"Environment";
        std::wstring curHome;
        if (readRegString(envRoot, envSub, L"HEXAL_HOME", curHome) &&
            toLowerW(normalizePathEntry(curHome)) == toLowerW(normalizePathEntry(dst.wstring()))) {
            deleteRegValue(envRoot, envSub, L"HEXAL_HOME");
            broadcastEnvChange();
        }
        RegDeleteTreeW(HKEY_CURRENT_USER, UNINSTALL_REG_SUBKEY);
        RegDeleteTreeW(HKEY_LOCAL_MACHINE, UNINSTALL_REG_SUBKEY);
        unregisterHexFileAssociation();
        cleanAllHexalStartMenuFolders();
    }

    step(75, L"Suppression propre des fichiers HEXAL (projets personnels préservés)...");
    fs::path selfExe = getSelfExePath();
    std::wstring selfNorm = toLowerW(normalizePathEntry(selfExe.wstring()));
    std::error_code ec;
    bool selfInsideDst = (toLowerW(normalizePathEntry(selfExe.parent_path().wstring())) == toLowerW(normalizePathEntry(dst.wstring())));
    if (fs::is_directory(dst, ec)) {
        static const wchar_t* KNOWN_FILES[] = {
            L"hexal.exe", L"hexal_qt6.dll", L"hexal_3d.dll", L"desinstaller.exe",
            L"hexal.exe.ancien", L"hexal_qt6.dll.ancien", L"hexal_3d.dll.ancien",
            L"qt.conf", L"hexal_install.ini", L"LICENSE", L"README.md", L"INSTALLATION.md",
            L"CHANGELOG.md", L"MIGRATION_2_VERS_3.md", L"CONTRIBUER.md", L"VERSION",
            L"HEXAL_AI_CONTEXT.md", L"HEXAL_MODULES_AUDIT.md", L"HEXAL_MODULES_REPORT.json", L"AGENTS.md"
        };
        static const wchar_t* KNOWN_DIRS[] = {
            L"qt", L"docs", L"exemples", L"applications", L"benchmarks", L"vscode-hexal", L"tests"
        };
        for (const wchar_t* f : KNOWN_FILES) {
            fs::path p = dst / f;
            if (toLowerW(normalizePathEntry(p.wstring())) == selfNorm) continue;
            if (fs::is_regular_file(p, ec)) fs::remove(p, ec);
        }
        for (const wchar_t* d : KNOWN_DIRS) {
            fs::path p = dst / d;
            if (fs::is_directory(p, ec)) fs::remove_all(p, ec);
        }
        if (!selfInsideDst) {
            if (fs::is_empty(dst, ec)) fs::remove(dst, ec);
        } else {
            std::wstring cmd = L"cmd.exe /c ping 127.0.0.1 -n 2 >nul & del /f /q \"" + selfExe.wstring() +
                               L"\" >nul 2>&1 & rmdir \"" + dst.wstring() + L"\" >nul 2>&1";
            STARTUPINFOW si{}; si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            }
        }
    }

    step(100, L"HEXAL " HEXAL_VERSION_WIDE L" a été désinstallé proprement. Vos projets personnels ont été conservés.");
    report = L"HEXAL " HEXAL_VERSION_WIDE L" désinstallé depuis : " + dst.wstring();
    return true;
}

// ============================================================================
// Interface graphique moderne DPI-aware, double-buffered, 100 % owner-drawn
// ============================================================================

const wchar_t* STEP_NAMES[8] = {
    L"1. Bienvenue",
    L"2. Présentation",
    L"3. Type d'installation",
    L"4. Dossier cible",
    L"5. Composants",
    L"6. Installation",
    L"7. Résumé",
    L"8. Fin"
};

struct WizardState {
    int page = 0; // 0..7
    int dpi = 96;
    bool existingDetected = false;
    std::wstring existingVer;
    std::wstring existingPath;

    SetupConfig cfg;
    std::atomic<int> progressPct{0};
    bool isWorking = false;
    bool workSuccess = false;
    std::wstring statusMsg = L"Prêt à démarrer l'installation...";
    std::wstring verifiedVer;
    std::wstring finalReport;
    std::vector<std::wstring> logLines;

    HFONT fTitle = nullptr, fSub = nullptr, fBody = nullptr, fBold = nullptr, fSmall = nullptr, fMono = nullptr;
    HBRUSH brBg = nullptr, brCard = nullptr, brInput = nullptr;

    HWND hBtnBack = nullptr, hBtnNext = nullptr, hBtnCancel = nullptr;
    HWND hBtnRepair = nullptr, hBtnUninst = nullptr;
    HWND hRadUser = nullptr, hRadSystem = nullptr;
    HWND hEditDir = nullptr, hBtnBrowse = nullptr;
    HWND hChkCore = nullptr, hChkQt = nullptr, hChk3D = nullptr, hChkDocs = nullptr,
         hChkExamples = nullptr, hChkVsCode = nullptr, hChkPath = nullptr, hChkAssoc = nullptr,
         hChkShortcut = nullptr, hChkOpenTerm = nullptr;

    int S(int v) const { return MulDiv(v, dpi, 96); }
};

void enablePerMonitorDpi() {
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    if (!hUser) return;
    using SetDpiCtxFn = BOOL (WINAPI*)(HANDLE);
    auto fn = reinterpret_cast<SetDpiCtxFn>(GetProcAddress(hUser, "SetProcessDpiAwarenessContext"));
    if (fn) {
        // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 = (HANDLE)-4
        fn(reinterpret_cast<HANDLE>(static_cast<intptr_t>(-4)));
    }
}

int queryWindowDpi(HWND hwnd) {
    HMODULE hUser = GetModuleHandleW(L"user32.dll");
    if (hUser) {
        using GetDpiForWndFn = UINT (WINAPI*)(HWND);
        auto fn = reinterpret_cast<GetDpiForWndFn>(GetProcAddress(hUser, "GetDpiForWindow"));
        if (fn && hwnd) {
            UINT d = fn(hwnd);
            if (d >= 72 && d <= 480) return static_cast<int>(d);
        }
        using GetDpiForSysFn = UINT (WINAPI*)();
        auto fnSys = reinterpret_cast<GetDpiForSysFn>(GetProcAddress(hUser, "GetDpiForSystem"));
        if (fnSys) {
            UINT d = fnSys();
            if (d >= 72 && d <= 480) return static_cast<int>(d);
        }
    }
    HDC hdc = GetDC(nullptr);
    int d = hdc ? GetDeviceCaps(hdc, LOGPIXELSX) : 96;
    if (hdc) ReleaseDC(nullptr, hdc);
    return d > 0 ? d : 96;
}

void enableDwmDarkRounded(HWND hwnd) {
    HMODULE hDwm = LoadLibraryW(L"dwmapi.dll");
    if (!hDwm) return;
    using Fn = HRESULT (WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    auto fn = reinterpret_cast<Fn>(GetProcAddress(hDwm, "DwmSetWindowAttribute"));
    if (fn) {
        BOOL dark = TRUE;
        fn(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
        DWORD corner = 2 /* DWMWCP_ROUND */;
        fn(hwnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof(corner));
    }
    FreeLibrary(hDwm);
}

void drawRoundedRect(HDC hdc, RECT rc, int rad, COLORREF fill, COLORREF border, int borderW = 1) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, borderW, border);
    HGDIOBJ oldBr = SelectObject(hdc, br);
    HGDIOBJ oldPen = SelectObject(hdc, pen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, rad, rad);
    SelectObject(hdc, oldBr);
    SelectObject(hdc, oldPen);
    DeleteObject(br);
    DeleteObject(pen);
}

void drawHexalLogo(HDC hdc, int cx, int cy, int r) {
    POINT pts[6];
    for (int i = 0; i < 6; ++i) {
        double ang = (60.0 * i - 30.0) * 3.141592653589793 / 180.0;
        pts[i].x = cx + static_cast<LONG>(r * std::cos(ang));
        pts[i].y = cy + static_cast<LONG>(r * std::sin(ang));
    }
    HBRUSH br = CreateSolidBrush(COL_ACCENT);
    HPEN pen = CreatePen(PS_SOLID, std::max(1, r / 11), COL_CYAN);
    HGDIOBJ ob = SelectObject(hdc, br), op = SelectObject(hdc, pen);
    Polygon(hdc, pts, 6);
    SelectObject(hdc, ob); SelectObject(hdc, op);
    DeleteObject(br); DeleteObject(pen);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, COL_TEXT);
    HFONT hf = CreateFontW(-r, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ of = SelectObject(hdc, hf);
    RECT tr{cx - r, cy - r, cx + r, cy + r};
    DrawTextW(hdc, L"H", -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, of);
    DeleteObject(hf);
}

void drawOwnerCheckbox(const DRAWITEMSTRUCT* dis, const WizardState* st, bool checked, bool requiredLocked, COLORREF bgFill) {
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;
    bool focused = (dis->itemState & ODS_FOCUS) != 0;

    // Clean background fill matching host container (zero ugly contrasting box!)
    HBRUSH bgBr = CreateSolidBrush(pressed ? COL_CARD_HI : bgFill);
    FillRect(hdc, &rc, bgBr);
    DeleteObject(bgBr);

    int h = rc.bottom - rc.top;
    int boxSz = st->S(18);
    int bx = rc.left + st->S(4);
    int by = rc.top + (h - boxSz) / 2;
    RECT box{bx, by, bx + boxSz, by + boxSz};

    COLORREF boxFill = requiredLocked ? RGB(67, 56, 202) : (checked ? COL_ACCENT : COL_INPUT_BG);
    COLORREF boxBord = requiredLocked ? COL_ACCENT_HI : (checked ? COL_CYAN : COL_BORDER);
    drawRoundedRect(hdc, box, st->S(5), boxFill, boxBord, 1);

    if (checked || requiredLocked) {
        // Crisp custom vector checkmark (works identically at every DPI!)
        HPEN ckPen = CreatePen(PS_SOLID, std::max(2, st->S(2)), COL_TEXT);
        HGDIOBJ op = SelectObject(hdc, ckPen);
        MoveToEx(hdc, bx + st->S(4), by + st->S(9), nullptr);
        LineTo(hdc, bx + st->S(7), by + st->S(13));
        LineTo(hdc, bx + st->S(14), by + st->S(5));
        SelectObject(hdc, op);
        DeleteObject(ckPen);
    }

    wchar_t txt[256]{};
    GetWindowTextW(dis->hwndItem, txt, 256);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, requiredLocked ? COL_CYAN : COL_TEXT);
    SelectObject(hdc, requiredLocked ? st->fBold : st->fBody);
    RECT tr{bx + boxSz + st->S(12), rc.top, rc.right - st->S(6), rc.bottom};
    DrawTextW(hdc, txt, -1, &tr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    if (focused) {
        HPEN fp = CreatePen(PS_DOT, 1, COL_ACCENT_HI);
        HGDIOBJ op = SelectObject(hdc, fp);
        HGDIOBJ ob = SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
        SelectObject(hdc, op);
        SelectObject(hdc, ob);
        DeleteObject(fp);
    }
}

void drawOwnerRadioCard(const DRAWITEMSTRUCT* dis, const WizardState* st, bool selected,
                        const wchar_t* title, const wchar_t* desc) {
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;

    // Paint page background outside rounded corners
    FillRect(hdc, &rc, st->brBg);

    RECT card{rc.left + 1, rc.top + 1, rc.right - 1, rc.bottom - 1};
    COLORREF fill = selected ? COL_CARD_HI : (pressed ? COL_CARD_HI : COL_CARD);
    COLORREF bord = selected ? COL_ACCENT_HI : COL_BORDER;
    drawRoundedRect(hdc, card, st->S(12), fill, bord, selected ? 2 : 1);

    // Custom vector radio circle
    int rSz = st->S(20);
    int rx = card.left + st->S(20);
    int ry = card.top + st->S(22);
    HBRUSH rBr = CreateSolidBrush(COL_INPUT_BG);
    HPEN rPen = CreatePen(PS_SOLID, 2, selected ? COL_CYAN : COL_BORDER);
    HGDIOBJ ob = SelectObject(hdc, rBr), op = SelectObject(hdc, rPen);
    Ellipse(hdc, rx, ry, rx + rSz, ry + rSz);
    SelectObject(hdc, ob); SelectObject(hdc, op);
    DeleteObject(rBr); DeleteObject(rPen);

    if (selected) {
        int pad = st->S(5);
        HBRUSH dotBr = CreateSolidBrush(COL_CYAN);
        HPEN dotPen = CreatePen(PS_SOLID, 1, COL_CYAN);
        ob = SelectObject(hdc, dotBr); op = SelectObject(hdc, dotPen);
        Ellipse(hdc, rx + pad, ry + pad, rx + rSz - pad, ry + rSz - pad);
        SelectObject(hdc, ob); SelectObject(hdc, op);
        DeleteObject(dotBr); DeleteObject(dotPen);
    }

    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, st->fSub);
    SetTextColor(hdc, selected ? COL_TEXT : COL_TEXT);
    RECT tRc{rx + rSz + st->S(14), card.top + st->S(18), card.right - st->S(18), card.top + st->S(46)};
    DrawTextW(hdc, title, -1, &tRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    SelectObject(hdc, st->fSmall);
    SetTextColor(hdc, COL_MUTED);
    RECT dRc{rx + rSz + st->S(14), card.top + st->S(52), card.right - st->S(18), card.bottom - st->S(14)};
    DrawTextW(hdc, desc, -1, &dRc, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
}

void drawOwnerButton(const DRAWITEMSTRUCT* dis, const WizardState* st, COLORREF bgOutside) {
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    bool primary = (dis->CtlID == IDC_BTN_NEXT || dis->CtlID == IDC_BTN_BROWSE);
    bool danger = (dis->CtlID == IDC_BTN_MAINT_UNINST);
    bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    bool pressed = (dis->itemState & ODS_SELECTED) != 0;

    HBRUSH outBr = CreateSolidBrush(bgOutside);
    FillRect(hdc, &rc, outBr);
    DeleteObject(outBr);

    COLORREF fill = disabled ? RGB(24, 34, 52)
                  : danger   ? (pressed ? COL_DANGER_HI : COL_DANGER)
                  : primary  ? (pressed ? RGB(67, 56, 202) : COL_ACCENT)
                             : (pressed ? RGB(44, 58, 84) : COL_CARD);
    COLORREF border = disabled ? RGB(42, 54, 76)
                    : danger   ? RGB(248, 113, 113)
                    : primary  ? COL_ACCENT_HI
                               : COL_BORDER;
    RECT brc{rc.left + 1, rc.top + 1, rc.right - 1, rc.bottom - 1};
    drawRoundedRect(hdc, brc, st->S(9), fill, border, 1);

    wchar_t txt[128]{};
    GetWindowTextW(dis->hwndItem, txt, 128);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, disabled ? COL_DISABLED : COL_TEXT);
    SelectObject(hdc, primary ? st->fBold : st->fBody);
    DrawTextW(hdc, txt, -1, &brc, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
}

void syncEditDirToConfig(WizardState* st) {
    if (st->hEditDir) {
        wchar_t buf[MAX_PATH]{};
        GetWindowTextW(st->hEditDir, buf, MAX_PATH);
        if (buf[0]) st->cfg.installDir = fs::path(buf);
    }
}

void updatePageVisibility(HWND hwnd, WizardState* st) {
    auto vis = [](HWND h, bool show) { if (h) ShowWindow(h, show ? SW_SHOW : SW_HIDE); };
    vis(st->hBtnRepair, st->page == 0 && st->existingDetected);
    vis(st->hBtnUninst, st->page == 0 && st->existingDetected);
    vis(st->hRadUser, st->page == 2);
    vis(st->hRadSystem, st->page == 2);
    vis(st->hEditDir, st->page == 3);
    vis(st->hBtnBrowse, st->page == 3);
    bool isComp = (st->page == 4);
    vis(st->hChkCore, isComp);
    vis(st->hChkQt, isComp);
    vis(st->hChk3D, isComp);
    vis(st->hChkDocs, isComp);
    vis(st->hChkExamples, isComp);
    vis(st->hChkVsCode, isComp);
    vis(st->hChkPath, isComp);
    vis(st->hChkAssoc, isComp);
    vis(st->hChkShortcut, isComp);
    vis(st->hChkOpenTerm, st->page == 7 && !st->cfg.uninstall && st->workSuccess);

    EnableWindow(st->hBtnBack, st->page > 0 && st->page < 5 && !st->isWorking);
    EnableWindow(st->hBtnNext, !st->isWorking);
    EnableWindow(st->hBtnCancel, !st->isWorking && st->page < 7);

    if (st->page == 4) SetWindowTextW(st->hBtnNext, L"Installer maintenant");
    else if (st->page == 5) SetWindowTextW(st->hBtnNext, L"En cours...");
    else if (st->page == 7) SetWindowTextW(st->hBtnNext, L"Terminer");
    else SetWindowTextW(st->hBtnNext, L"Suivant  >");

    InvalidateRect(hwnd, nullptr, FALSE);
}

void startBackgroundOperation(HWND hwnd, WizardState* st) {
    st->isWorking = true;
    st->progressPct.store(5);
    st->logLines.clear();
    st->verifiedVer.clear();
    st->statusMsg = st->cfg.uninstall
        ? L"Désinstallation de HEXAL " HEXAL_VERSION_WIDE L"..."
        : L"Initialisation de l'installation...";
    st->page = 5;
    updatePageVisibility(hwnd, st);

    SetupConfig cfgCopy = st->cfg;
    std::thread([hwnd, st, cfgCopy]() {
        std::wstring rep;
        std::wstring verObs;
        auto cb = [hwnd, st](int pct, const std::wstring& msg) {
            st->progressPct.store(pct);
            auto* heapMsg = new std::wstring(msg);
            PostMessageW(hwnd, WM_APP_PROGRESS, static_cast<WPARAM>(pct), reinterpret_cast<LPARAM>(heapMsg));
        };
        bool ok = cfgCopy.uninstall
            ? performUninstall(cfgCopy, rep, cb)
            : performInstall(cfgCopy, rep, &verObs, cb);
        st->verifiedVer = verObs;
        auto* heapRep = new std::wstring(rep);
        PostMessageW(hwnd, WM_APP_DONE, ok ? 1 : 0, reinterpret_cast<LPARAM>(heapRep));
    }).detach();
}

void paintWizardContent(HWND hwnd, HDC hdc, WizardState* st) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int W = rc.right, H = rc.bottom;
    int sideW = st->S(248);
    int footH = st->S(72);

    // 1. Backgrounds
    FillRect(hdc, &rc, st->brBg);
    RECT sideRc{0, 0, sideW, H};
    HBRUSH brSide = CreateSolidBrush(COL_SIDEBAR);
    FillRect(hdc, &sideRc, brSide);
    DeleteObject(brSide);

    // Dividers
    HPEN sepPen = CreatePen(PS_SOLID, 1, COL_BORDER);
    HGDIOBJ oldPen = SelectObject(hdc, sepPen);
    MoveToEx(hdc, sideW, 0, nullptr); LineTo(hdc, sideW, H);
    MoveToEx(hdc, sideW, H - footH, nullptr); LineTo(hdc, W, H - footH);
    SelectObject(hdc, oldPen);
    DeleteObject(sepPen);

    // 2. Sidebar Branding & 8-Step Rail
    drawHexalLogo(hdc, st->S(46), st->S(48), st->S(24));
    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, st->fSub);
    SetTextColor(hdc, COL_TEXT);
    RECT brandRc{st->S(82), st->S(26), sideW - st->S(14), st->S(50)};
    DrawTextW(hdc, L"HEXAL " HEXAL_VERSION_WIDE, -1, &brandRc, DT_LEFT | DT_SINGLELINE);
    SelectObject(hdc, st->fSmall);
    SetTextColor(hdc, COL_CYAN);
    RECT subBrandRc{st->S(82), st->S(50), sideW - st->S(14), st->S(70)};
    DrawTextW(hdc, L"Installateur officiel", -1, &subBrandRc, DT_LEFT | DT_SINGLELINE);

    for (int i = 0; i < 8; ++i) {
        int y = st->S(102) + i * st->S(50);
        RECT pill{st->S(16), y, sideW - st->S(16), y + st->S(38)};
        bool active = (i == st->page);
        bool done = (i < st->page);
        if (active) drawRoundedRect(hdc, pill, st->S(10), COL_ACCENT, COL_ACCENT_HI);
        else if (done) drawRoundedRect(hdc, pill, st->S(10), RGB(19, 32, 54), COL_BORDER);

        SelectObject(hdc, active ? st->fBold : st->fSmall);
        SetTextColor(hdc, active ? COL_TEXT : (done ? COL_GREEN : COL_MUTED));
        RECT tx{st->S(28), y, sideW - st->S(22), y + st->S(38)};
        std::wstring lbl = (done ? L"✓ " : L"") + std::wstring(STEP_NAMES[i]);
        DrawTextW(hdc, lbl.c_str(), -1, &tx, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    }

    // Sidebar footer badge
    SelectObject(hdc, st->fSmall);
    SetTextColor(hdc, COL_DISABLED);
    RECT verFoot{st->S(18), H - st->S(38), sideW - st->S(16), H - st->S(14)};
    DrawTextW(hdc, L"Windows x64 • Licence MIT", -1, &verFoot, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    // 3. Content Header
    int cx = sideW + st->S(32);
    int cw = W - cx - st->S(32);
    const wchar_t* titles[8] = {
        L"Bienvenue dans HEXAL " HEXAL_VERSION_WIDE,
        L"Découvrir l'écosystème HEXAL " HEXAL_VERSION_WIDE,
        L"Choisir le type d'installation",
        L"Dossier d'installation",
        L"Composants et intégration",
        st->cfg.uninstall ? L"Désinstallation en cours..." : L"Installation en cours...",
        L"Résumé de l'opération",
        st->cfg.uninstall ? L"Désinstallation terminée" : L"HEXAL " HEXAL_VERSION_WIDE L" est prêt !"
    };
    const wchar_t* subtitles[8] = {
        L"Assistant d'installation autonome — sans droits administrateur ni dépendance externe",
        L"Un langage généraliste français, compilé nativement et prêt pour l'IA",
        L"Sélectionnez la portée d'installation adaptée à votre poste Windows",
        L"Choisissez où installer HEXAL " HEXAL_VERSION_WIDE L" (vos projets personnels restent protégés)",
        L"Personnalisez les composants optionnels et l'intégration dans Windows",
        L"Veuillez patienter pendant la copie et la vérification automatique...",
        L"Vérifiez le détail complet de l'opération effectuée",
        L"Tout est configuré — suivez les indications ci-dessous pour démarrer"
    };
    SelectObject(hdc, st->fTitle);
    SetTextColor(hdc, COL_TEXT);
    RECT titleRc{cx, st->S(22), cx + cw, st->S(58)};
    DrawTextW(hdc, titles[st->page], -1, &titleRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    SelectObject(hdc, st->fSmall);
    SetTextColor(hdc, COL_MUTED);
    RECT subRc{cx, st->S(60), cx + cw, st->S(82)};
    DrawTextW(hdc, subtitles[st->page], -1, &subRc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    // 4. Page-Specific Content (strictly contained in y = [94..532] DIPs -> zero collision with footer!)
    if (st->page == 0) {
        RECT card{cx, st->S(96), cx + cw, st->S(326)};
        drawRoundedRect(hdc, card, st->S(12), COL_CARD, COL_BORDER);
        SelectObject(hdc, st->fBody);
        SetTextColor(hdc, COL_TEXT);
        RECT t1{cx + st->S(22), st->S(114), cx + cw - st->S(22), st->S(312)};
        std::wstring intro =
            L"Cet assistant va installer HEXAL " HEXAL_VERSION_WIDE L" sur votre ordinateur Windows.\n\n"
            L"• Installation utilisateur par défaut : AUCUN droit administrateur requis.\n"
            L"• Compilateur natif x86-64 autonome (aucune dépendance MSVC, GCC ou Python).\n"
            L"• Runtime Qt 6 & moteur 3D OpenGL intégrés pour fonctionner sur un Windows vierge.\n"
            L"• Mise à jour prioritaire du PATH utilisateur et nettoyage automatique des anciennes versions.\n"
            L"• Diagnostics 100 % en français, 31 modules certifiés, LSP, DAP et serveur MCP officiel.";
        DrawTextW(hdc, intro.c_str(), -1, &t1, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);

        if (st->existingDetected) {
            RECT mCard{cx, st->S(344), cx + cw, st->S(516)};
            drawRoundedRect(hdc, mCard, st->S(12), RGB(21, 36, 60), COL_CYAN);
            SelectObject(hdc, st->fBold);
            SetTextColor(hdc, COL_CYAN);
            RECT mt{cx + st->S(22), st->S(358), cx + cw - st->S(22), st->S(382)};
            std::wstring mh = L"Installation existante détectée (version " +
                              (st->existingVer.empty() ? L"précédente" : st->existingVer) + L")";
            DrawTextW(hdc, mh.c_str(), -1, &mt, DT_LEFT | DT_SINGLELINE);

            SelectObject(hdc, st->fMono);
            SetTextColor(hdc, COL_TEXT);
            RECT mp{cx + st->S(22), st->S(386), cx + cw - st->S(22), st->S(410)};
            DrawTextW(hdc, st->existingPath.c_str(), -1, &mp, DT_LEFT | DT_PATH_ELLIPSIS | DT_SINGLELINE);

            SelectObject(hdc, st->fSmall);
            SetTextColor(hdc, COL_MUTED);
            RECT md{cx + st->S(22), st->S(416), cx + cw - st->S(22), st->S(440)};
            DrawTextW(hdc, L"Cliquez sur « Suivant » pour mettre à jour vers " HEXAL_VERSION_WIDE L", ou choisissez une action :", -1, &md, DT_LEFT | DT_SINGLELINE);
            // Buttons hBtnRepair & hBtnUninst sit cleanly at y = 452..492 (12 DIPs below text!)
        }
    } else if (st->page == 1) {
        struct FeatureBox { const wchar_t* head; const wchar_t* body; };
        FeatureBox boxes[4] = {
            {L"Langage français moderne & sûr",
             L"Syntaxe lisible en français, typage statique vérifié (50 diagnostics), pattern matching, Resultat<T,E>, Option<T>, mémoire ARC sans fuite et tests natifs."},
            {L"Interfaces Qt 6 & Moteur 3D",
             L"Créez des applications bureau natives (Qt Widgets, Qt Quick/QML) et des scènes 3D OpenGL intégrées dans vos fenêtres grâce au runtime embarqué autonome."},
            {L"Conçu pour l'IA (AI-Native)",
             L"Référence officielle anti-dérive HEXAL_AI_CONTEXT.md, serveur MCP (hexal mcp), diagnostics structurés JSON et outils LSP/DAP intégrés pour VS Code."},
            {L"31 Modules standard certifiés",
             L"HTTP/REST, SQLite, fichiers, processus sécurisés sans shell, crypto SHA-256/JWT, configuration TOML, sérialisation HXB1, concurrence et événements."}
        };
        int gap = st->S(18);
        int bw = (cw - gap) / 2;
        int bh = st->S(198);
        for (int i = 0; i < 4; ++i) {
            int col = i % 2, row = i / 2;
            int bx = cx + col * (bw + gap);
            int by = st->S(98) + row * (bh + gap);
            RECT c{bx, by, bx + bw, by + bh};
            drawRoundedRect(hdc, c, st->S(12), COL_CARD, COL_BORDER);
            // Accent bar at left of title
            RECT bar{bx + st->S(18), by + st->S(18), bx + st->S(22), by + st->S(42)};
            HBRUSH accBr = CreateSolidBrush(col == 0 ? COL_ACCENT_HI : COL_CYAN);
            FillRect(hdc, &bar, accBr);
            DeleteObject(accBr);

            SelectObject(hdc, st->fBold); SetTextColor(hdc, COL_TEXT);
            RECT hr{bx + st->S(32), by + st->S(18), bx + bw - st->S(16), by + st->S(44)};
            DrawTextW(hdc, boxes[i].head, -1, &hr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

            SelectObject(hdc, st->fSmall); SetTextColor(hdc, COL_MUTED);
            RECT br{bx + st->S(18), by + st->S(54), bx + bw - st->S(18), by + bh - st->S(16)};
            DrawTextW(hdc, boxes[i].body, -1, &br, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        }
    } else if (st->page == 2) {
        // Two owner-drawn interactive Radio Cards sit at y = 104..238 and y = 258..392.
        // Info banner below:
        RECT note{cx, st->S(416), cx + cw, st->S(506)};
        drawRoundedRect(hdc, note, st->S(12), RGB(19, 32, 54), COL_BORDER);
        SelectObject(hdc, st->fBold); SetTextColor(hdc, COL_CYAN);
        RECT nh{cx + st->S(20), st->S(428), cx + cw - st->S(20), st->S(450)};
        DrawTextW(hdc, L"Mise à jour propre et zéro conflit de version", -1, &nh, DT_LEFT | DT_SINGLELINE);
        SelectObject(hdc, st->fSmall); SetTextColor(hdc, COL_MUTED);
        RECT nb{cx + st->S(20), st->S(454), cx + cw - st->S(20), st->S(496)};
        DrawTextW(hdc, L"L'installateur place HEXAL " HEXAL_VERSION_WIDE L" en priorité dans le PATH et neutralise automatiquement les anciens exécutables (3.0.0, 3.1.0, etc.) sans jamais toucher à vos projets.", -1, &nb, DT_LEFT | DT_WORDBREAK);
    } else if (st->page == 3) {
        RECT card{cx, st->S(100), cx + cw, st->S(450)};
        drawRoundedRect(hdc, card, st->S(12), COL_CARD, COL_BORDER);

        SelectObject(hdc, st->fBold); SetTextColor(hdc, COL_TEXT);
        RECT l1{cx + st->S(22), st->S(122), cx + cw - st->S(22), st->S(148)};
        DrawTextW(hdc, L"Dossier de destination pour HEXAL " HEXAL_VERSION_WIDE L" :", -1, &l1, DT_LEFT | DT_SINGLELINE);

        // Clean border frame around hEditDir
        RECT editFrame{cx + st->S(20), st->S(158), cx + cw - st->S(154), st->S(198)};
        drawRoundedRect(hdc, editFrame, st->S(8), COL_INPUT_BG, COL_BORDER);

        SelectObject(hdc, st->fBold); SetTextColor(hdc, COL_CYAN);
        RECT l2h{cx + st->S(22), st->S(224), cx + cw - st->S(22), st->S(248)};
        DrawTextW(hdc, L"Dossier des données utilisateur (plugins, paquets, cache) :", -1, &l2h, DT_LEFT | DT_SINGLELINE);

        SelectObject(hdc, st->fMono); SetTextColor(hdc, COL_TEXT);
        RECT l2p{cx + st->S(22), st->S(252), cx + cw - st->S(22), st->S(276)};
        std::wstring uDataStr = defaultUserDataDir().wstring();
        DrawTextW(hdc, uDataStr.c_str(), -1, &l2p, DT_LEFT | DT_PATH_ELLIPSIS | DT_SINGLELINE);

        RECT safeBox{cx + st->S(22), st->S(304), cx + cw - st->S(22), st->S(422)};
        drawRoundedRect(hdc, safeBox, st->S(10), RGB(19, 32, 54), COL_BORDER);
        SelectObject(hdc, st->fBold); SetTextColor(hdc, COL_GREEN);
        RECT sh{cx + st->S(38), st->S(318), cx + cw - st->S(38), st->S(342)};
        DrawTextW(hdc, L"Garantie de sécurité", -1, &sh, DT_LEFT | DT_SINGLELINE);
        SelectObject(hdc, st->fSmall); SetTextColor(hdc, COL_MUTED);
        RECT sb{cx + st->S(38), st->S(346), cx + cw - st->S(38), st->S(410)};
        DrawTextW(hdc, L"• Espace disque requis : ~95 Mo (avec runtime Qt 6 et moteur 3D autonomes).\n• Vos projets personnels, plugins et paquets ne sont jamais supprimés lors d'une mise à jour ou désinstallation.", -1, &sb, DT_LEFT | DT_WORDBREAK);
    } else if (st->page == 4) {
        // Section 1: Software components (6 checkboxes at y = 134, 166, 198, 230, 262, 294)
        RECT c1{cx, st->S(94), cx + cw, st->S(338)};
        drawRoundedRect(hdc, c1, st->S(12), COL_CARD, COL_BORDER);
        SelectObject(hdc, st->fBold); SetTextColor(hdc, COL_CYAN);
        RECT h1{cx + st->S(20), st->S(106), cx + cw - st->S(20), st->S(128)};
        DrawTextW(hdc, L"Composants logiciels", -1, &h1, DT_LEFT | DT_SINGLELINE);

        // Section 2: Windows integration (3 checkboxes at y = 396, 430, 464)
        RECT c2{cx, st->S(354), cx + cw, st->S(512)};
        drawRoundedRect(hdc, c2, st->S(12), COL_CARD, COL_BORDER);
        SelectObject(hdc, st->fBold); SetTextColor(hdc, COL_CYAN);
        RECT h2{cx + st->S(20), st->S(366), cx + cw - st->S(20), st->S(388)};
        DrawTextW(hdc, L"Intégration Windows", -1, &h2, DT_LEFT | DT_SINGLELINE);
    } else if (st->page == 5) {
        RECT card{cx, st->S(100), cx + cw, st->S(508)};
        drawRoundedRect(hdc, card, st->S(12), COL_CARD, COL_BORDER);

        SelectObject(hdc, st->fSub); SetTextColor(hdc, COL_TEXT);
        RECT sr{cx + st->S(24), st->S(122), cx + cw - st->S(24), st->S(152)};
        DrawTextW(hdc, st->statusMsg.c_str(), -1, &sr, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        int pct = std::clamp(st->progressPct.load(), 0, 100);
        RECT barBg{cx + st->S(24), st->S(168), cx + cw - st->S(24), st->S(194)};
        drawRoundedRect(hdc, barBg, st->S(10), COL_INPUT_BG, COL_BORDER);
        if (pct > 0) {
            int fw = static_cast<int>((barBg.right - barBg.left) * pct / 100);
            if (fw < st->S(16)) fw = st->S(16);
            RECT barFg{barBg.left, barBg.top, std::min(barBg.right, barBg.left + fw), barBg.bottom};
            drawRoundedRect(hdc, barFg, st->S(10), COL_ACCENT_HI, COL_CYAN);
        }
        SelectObject(hdc, st->fBold); SetTextColor(hdc, COL_CYAN);
        std::wstring pctTxt = std::to_wstring(pct) + L" %";
        RECT pr{cx + st->S(24), st->S(202), cx + cw - st->S(24), st->S(226)};
        DrawTextW(hdc, pctTxt.c_str(), -1, &pr, DT_RIGHT | DT_SINGLELINE);

        RECT logBox{cx + st->S(24), st->S(238), cx + cw - st->S(24), st->S(484)};
        drawRoundedRect(hdc, logBox, st->S(8), COL_INPUT_BG, COL_BORDER);
        SelectObject(hdc, st->fMono); SetTextColor(hdc, COL_MUTED);
        int ly = st->S(250);
        size_t startIdx = st->logLines.size() > 9 ? st->logLines.size() - 9 : 0;
        for (size_t i = startIdx; i < st->logLines.size(); ++i) {
            RECT lr{cx + st->S(36), ly, cx + cw - st->S(36), ly + st->S(22)};
            std::wstring line = L"› " + st->logLines[i];
            DrawTextW(hdc, line.c_str(), -1, &lr, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
            ly += st->S(24);
        }
    } else if (st->page == 6) {
        RECT card{cx, st->S(96), cx + cw, st->S(516)};
        drawRoundedRect(hdc, card, st->S(12), COL_CARD, st->workSuccess ? COL_GREEN : COL_DANGER, 2);

        SelectObject(hdc, st->fSub);
        SetTextColor(hdc, st->workSuccess ? COL_GREEN : RGB(248, 113, 113));
        RECT h{cx + st->S(24), st->S(116), cx + cw - st->S(24), st->S(146)};
        DrawTextW(hdc, st->workSuccess ? L"✓  Opération terminée avec succès" : L"✕  Une erreur est survenue", -1, &h, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);

        int ry = st->S(160);
        int lblW = st->S(156);
        auto drawRow = [&](const wchar_t* k, const std::wstring& v, int rowH = 28) {
            SelectObject(hdc, st->fBold); SetTextColor(hdc, COL_MUTED);
            RECT kr{cx + st->S(24), ry, cx + st->S(24) + lblW, ry + st->S(rowH)};
            DrawTextW(hdc, k, -1, &kr, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
            SelectObject(hdc, st->fBody); SetTextColor(hdc, COL_TEXT);
            RECT vr{cx + st->S(28) + lblW, ry, cx + cw - st->S(24), ry + st->S(rowH)};
            DrawTextW(hdc, v.c_str(), -1, &vr, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
            ry += st->S(rowH);
        };
        drawRow(L"Version installée", L"HEXAL " HEXAL_VERSION_WIDE);
        drawRow(L"Dossier cible", st->cfg.installDir.wstring());
        drawRow(L"Portée", st->cfg.systemScope ? L"Système (tous les utilisateurs)" : L"Utilisateur courant (sans administrateur)");
        if (!st->cfg.uninstall && st->workSuccess) {
            drawRow(L"PATH", st->cfg.modifyPath ? L"Prioritaire en tête du PATH (sans doublon)" : L"Non modifié");
            drawRow(L"Fichiers .hex", st->cfg.registerAssoc ? L"Associés avec l'icône HEXAL" : L"Non associés");
            std::wstring comps = L"Compilateur, Runtime, CLI";
            if (st->cfg.compQt) comps += L", Qt 6 autonome";
            if (st->cfg.comp3D) comps += L", Moteur 3D";
            if (st->cfg.compDocs) comps += L", Documentation & IA";
            if (st->cfg.compExamples) comps += L", Exemples";
            if (st->cfg.compVsCode) comps += L", VS Code";
            drawRow(L"Composants", comps, 44);
            if (!st->verifiedVer.empty()) {
                drawRow(L"Vérification CLI", st->verifiedVer, 40);
            }
            ry += st->S(12);
            SelectObject(hdc, st->fBold); SetTextColor(hdc, COL_CYAN);
            RECT ch{cx + st->S(24), ry, cx + cw - st->S(24), ry + st->S(24)};
            DrawTextW(hdc, L"Commandes de vérification dans un nouveau PowerShell :", -1, &ch, DT_LEFT | DT_SINGLELINE | DT_NOPREFIX);
            ry += st->S(28);
            SelectObject(hdc, st->fMono); SetTextColor(hdc, COL_TEXT);
            RECT cm{cx + st->S(36), ry, cx + cw - st->S(24), st->S(504)};
            DrawTextW(hdc, L"hexal version --detail\nhexal environnement\nhexal diagnostic", -1, &cm, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        } else {
            drawRow(L"Détail", st->finalReport, 90);
        }
    } else if (st->page == 7) {
        RECT card{cx, st->S(96), cx + cw, st->S(410)};
        drawRoundedRect(hdc, card, st->S(12), COL_CARD, COL_BORDER);
        SelectObject(hdc, st->fBody); SetTextColor(hdc, COL_TEXT);
        std::wstring finTxt = st->cfg.uninstall
            ? L"HEXAL " HEXAL_VERSION_WIDE L" a été désinstallé proprement de votre système.\n\n"
              L"• L'entrée PATH créée par HEXAL a été retirée sans affecter vos autres outils.\n"
              L"• Vos projets personnels ont été intégralement conservés."
            : L"Félicitations ! HEXAL " HEXAL_VERSION_WIDE L" est installé, vérifié et prêt à l'emploi.\n\n"
              L"IMPORTANT — OUVREZ UN NOUVEAU TERMINAL :\n"
              L"Les fenêtres PowerShell déjà ouvertes conservent leur ancien PATH. "
              L"Ouvrez un nouveau terminal Windows normal (sans droits administrateur) ou lancez le raccourci «\u00A0Terminal\u00A0HEXAL\u00A0», puis essayez :\n\n"
              L"    hexal version --detail\n"
              L"    hexal diagnostic\n"
              L"    hexal nouveau MonProjet";
        RECT body{cx + st->S(24), st->S(118), cx + cw - st->S(24), st->S(396)};
        DrawTextW(hdc, finTxt.c_str(), -1, &body, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        // hChkOpenTerm sits cleanly at y = 432..468 on COL_BG (zero overlap!)
    }
}

bool saveWindowScreenshotBmp(HWND hwnd, WizardState* st, const fs::path& outBmp) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int w = rc.right - rc.left;
    int h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0) return false;

    HDC hdcScreen = GetDC(hwnd);
    HDC memDC = CreateCompatibleDC(hdcScreen);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h; // top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 24;
    bi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HBITMAP hBmp = CreateDIBSection(hdcScreen, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!hBmp || !bits) {
        if (hBmp) DeleteObject(hBmp);
        DeleteDC(memDC);
        ReleaseDC(hwnd, hdcScreen);
        return false;
    }
    HGDIOBJ oldBmp = SelectObject(memDC, hBmp);
    // 1. Paint exact wizard background, sidebar, cards & texts
    paintWizardContent(hwnd, memDC, st);
    // 2. Render EVERY visible child control at its exact real client coordinates!
    struct ChildCtx { HWND parent; HDC dc; };
    ChildCtx cctx{hwnd, memDC};
    EnumChildWindows(hwnd, [](HWND child, LPARAM lp) -> BOOL {
        if (!IsWindowVisible(child)) return TRUE;
        auto* ctx = reinterpret_cast<ChildCtx*>(lp);
        RECT crc{};
        GetWindowRect(child, &crc);
        MapWindowPoints(nullptr, ctx->parent, reinterpret_cast<POINT*>(&crc), 2);
        int cw = crc.right - crc.left;
        int ch = crc.bottom - crc.top;
        int saved = SaveDC(ctx->dc);
        SetViewportOrgEx(ctx->dc, crc.left, crc.top, nullptr);
        IntersectClipRect(ctx->dc, 0, 0, cw, ch);
        LONG style = GetWindowLongW(child, GWL_STYLE);
        wchar_t cls[32]{};
        GetClassNameW(child, cls, 32);
        if (_wcsicmp(cls, L"BUTTON") == 0 && ((style & BS_TYPEMASK) == BS_OWNERDRAW)) {
            DRAWITEMSTRUCT dis{};
            dis.CtlType = ODT_BUTTON;
            dis.CtlID = static_cast<UINT>(GetDlgCtrlID(child));
            dis.hwndItem = child;
            dis.hDC = ctx->dc;
            dis.rcItem = RECT{0, 0, cw, ch};
            dis.itemAction = ODA_DRAWENTIRE;
            dis.itemState = IsWindowEnabled(child) ? 0 : ODS_DISABLED;
            SendMessageW(ctx->parent, WM_DRAWITEM, static_cast<WPARAM>(dis.CtlID), reinterpret_cast<LPARAM>(&dis));
        } else {
            SendMessageW(child, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(ctx->dc), PRF_CLIENT | PRF_ERASEBKGND);
        }
        RestoreDC(ctx->dc, saved);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&cctx));
    SelectObject(memDC, oldBmp);

    int stride = ((w * 3 + 3) & ~3);
    int imgSz = stride * h;
    BITMAPFILEHEADER fh{};
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    fh.bfSize = fh.bfOffBits + static_cast<DWORD>(imgSz);
    bi.bmiHeader.biHeight = h; // standard bottom-up BMP

    std::ofstream out(outBmp, std::ios::binary | std::ios::trunc);
    bool ok = false;
    if (out) {
        out.write(reinterpret_cast<const char*>(&fh), sizeof(fh));
        out.write(reinterpret_cast<const char*>(&bi.bmiHeader), sizeof(bi.bmiHeader));
        const char* base = static_cast<const char*>(bits);
        for (int row = h - 1; row >= 0; --row) {
            out.write(base + row * stride, stride);
        }
        ok = out.good();
    }
    DeleteObject(hBmp);
    DeleteDC(memDC);
    ReleaseDC(hwnd, hdcScreen);
    return ok;
}

LRESULT CALLBACK SetupWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<WizardState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            st = static_cast<WizardState*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
            st->dpi = queryWindowDpi(hwnd);
            enableDwmDarkRounded(hwnd);

            st->brBg    = CreateSolidBrush(COL_BG);
            st->brCard  = CreateSolidBrush(COL_CARD);
            st->brInput = CreateSolidBrush(COL_INPUT_BG);
            st->fTitle  = CreateFontW(-st->S(25), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            st->fSub    = CreateFontW(-st->S(16), 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            st->fBody   = CreateFontW(-st->S(14), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            st->fBold   = CreateFontW(-st->S(14), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            st->fSmall  = CreateFontW(-st->S(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            st->fMono   = CreateFontW(-st->S(13), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");

            if (readRegString(HKEY_CURRENT_USER, UNINSTALL_REG_SUBKEY, L"InstallLocation", st->existingPath)) {
                st->existingDetected = true;
                readRegString(HKEY_CURRENT_USER, UNINSTALL_REG_SUBKEY, L"DisplayVersion", st->existingVer);
            } else if (readRegString(HKEY_LOCAL_MACHINE, UNINSTALL_REG_SUBKEY, L"InstallLocation", st->existingPath)) {
                st->existingDetected = true;
                readRegString(HKEY_LOCAL_MACHINE, UNINSTALL_REG_SUBKEY, L"DisplayVersion", st->existingVer);
            }

            auto mk = [&](const wchar_t* cls, const wchar_t* txt, DWORD style, int x, int y, int w, int h, int id, HFONT f = nullptr) {
                HWND hw = CreateWindowExW(0, cls, txt, WS_CHILD | style,
                                          st->S(x), st->S(y), st->S(w), st->S(h),
                                          hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(id)), nullptr, nullptr);
                SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(f ? f : st->fBody), TRUE);
                return hw;
            };

            const int cx = 280; // sideW (248) + 32
            const int cw = 648; // 960 - 280 - 32

            // Footer navigation buttons (cleanly centered inside y = 548..620)
            st->hBtnBack   = mk(L"BUTTON", L"<  Précédent", WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, cx, 566, 134, 38, IDC_BTN_BACK, st->fBold);
            st->hBtnNext   = mk(L"BUTTON", L"Suivant  >",   WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, cx + cw - 294, 566, 174, 38, IDC_BTN_NEXT, st->fBold);
            st->hBtnCancel = mk(L"BUTTON", L"Annuler",      WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW, cx + cw - 108, 566, 108, 38, IDC_BTN_CANCEL, st->fBody);

            // Page 0 maintenance buttons (cleanly below path & hint at y = 452..492!)
            st->hBtnRepair = mk(L"BUTTON", L"Réparer l'installation", WS_TABSTOP | BS_OWNERDRAW, cx + 22, 452, 196, 38, IDC_BTN_MAINT_REPAIR, st->fBold);
            st->hBtnUninst = mk(L"BUTTON", L"Désinstaller",           WS_TABSTOP | BS_OWNERDRAW, cx + 232, 452, 146, 38, IDC_BTN_MAINT_UNINST, st->fBold);

            // Page 2 full owner-drawn interactive radio cards (zero ComCtl32 black-text bugs!)
            st->hRadUser   = mk(L"BUTTON", L"", WS_TABSTOP | BS_OWNERDRAW, cx, 104, cw, 134, IDC_RAD_USER);
            st->hRadSystem = mk(L"BUTTON", L"", WS_TABSTOP | BS_OWNERDRAW, cx, 258, cw, 134, IDC_RAD_SYSTEM);

            // Page 3 folder input (sits cleanly inside drawn rounded border frame at x=cx+20..cx+cw-154, y=158..198)
            st->hEditDir   = mk(L"EDIT", st->cfg.installDir.wstring().c_str(), WS_TABSTOP | ES_AUTOHSCROLL, cx + 30, 167, cw - 194, 24, IDC_EDIT_DIR, st->fBody);
            st->hBtnBrowse = mk(L"BUTTON", L"Parcourir...", WS_TABSTOP | BS_OWNERDRAW, cx + cw - 142, 158, 122, 40, IDC_BTN_BROWSE, st->fBold);

            // Page 4 owner-drawn checkboxes — Section 1: Composants logiciels (inside c1 y=94..338)
            st->hChkCore     = mk(L"BUTTON", L"Compilateur natif HEXAL " HEXAL_VERSION_WIDE L", Runtime, 31 modules & CLI (requis)", BS_OWNERDRAW, cx + 20, 134, cw - 40, 28, IDC_CHK_CORE);
            st->hChkQt       = mk(L"BUTTON", L"Runtime graphique Qt 6 autonome (Widgets, Quick/QML, SQLite, Images)", WS_TABSTOP | BS_OWNERDRAW, cx + 20, 166, cw - 40, 28, IDC_CHK_QT);
            st->hChk3D       = mk(L"BUTTON", L"Moteur graphique 3D OpenGL & Viewport intégré Qt 6 (hexal_3d.dll)",    WS_TABSTOP | BS_OWNERDRAW, cx + 20, 198, cw - 40, 28, IDC_CHK_3D);
            st->hChkDocs     = mk(L"BUTTON", L"Documentation complète (FR/EN), Licence MIT, HEXAL_AI_CONTEXT.md",     WS_TABSTOP | BS_OWNERDRAW, cx + 20, 230, cw - 40, 28, IDC_CHK_DOCS);
            st->hChkExamples = mk(L"BUTTON", L"Exemples, 35 tutoriels progressifs et 5 applications de démonstration", WS_TABSTOP | BS_OWNERDRAW, cx + 20, 262, cw - 40, 28, IDC_CHK_EXAMPLES);
            st->hChkVsCode   = mk(L"BUTTON", L"Extension Visual Studio Code officielle (hexal-language-" HEXAL_VERSION_WIDE L".vsix)", WS_TABSTOP | BS_OWNERDRAW, cx + 20, 294, cw - 40, 28, IDC_CHK_VSCODE);

            // Page 4 owner-drawn checkboxes — Section 2: Intégration Windows (inside c2 y=354..512)
            st->hChkPath     = mk(L"BUTTON", L"Ajouter HEXAL en priorité dans le PATH utilisateur (sans doublon)",     WS_TABSTOP | BS_OWNERDRAW, cx + 20, 396, cw - 40, 28, IDC_CHK_PATH);
            st->hChkAssoc    = mk(L"BUTTON", L"Associer les fichiers .hex et projets hexal.toml avec l'icône HEXAL",   WS_TABSTOP | BS_OWNERDRAW, cx + 20, 430, cw - 40, 28, IDC_CHK_ASSOC);
            st->hChkShortcut = mk(L"BUTTON", L"Créer le raccourci « Terminal HEXAL » dans le Menu Démarrer",           WS_TABSTOP | BS_OWNERDRAW, cx + 20, 464, cw - 40, 28, IDC_CHK_SHORTCUT);

            // Page 7 finish checkbox (sits cleanly on COL_BG at y = 432..468)
            st->hChkOpenTerm = mk(L"BUTTON", L"Ouvrir un nouveau terminal PowerShell configuré pour HEXAL " HEXAL_VERSION_WIDE, WS_TABSTOP | BS_OWNERDRAW, cx + 4, 432, cw - 8, 32, IDC_CHK_OPEN_TERM);

            updatePageVisibility(hwnd, st);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1; // Double-buffered WM_PAINT handles full background (zero flicker!)
        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, COL_TEXT);
            SetBkColor(hdc, COL_INPUT_BG);
            return reinterpret_cast<LRESULT>(st->brInput);
        }
        case WM_DRAWITEM: {
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
            if (!dis || !st) break;
            switch (dis->CtlID) {
                case IDC_BTN_BACK:
                case IDC_BTN_NEXT:
                case IDC_BTN_CANCEL:
                    drawOwnerButton(dis, st, COL_BG);
                    return TRUE;
                case IDC_BTN_MAINT_REPAIR:
                case IDC_BTN_MAINT_UNINST:
                    drawOwnerButton(dis, st, RGB(21, 36, 60));
                    return TRUE;
                case IDC_BTN_BROWSE:
                    drawOwnerButton(dis, st, COL_CARD);
                    return TRUE;
                case IDC_RAD_USER:
                    drawOwnerRadioCard(dis, st, !st->cfg.systemScope,
                        L"Installation utilisateur (Recommandée — sans droits administrateur)",
                        L"Installe dans %LOCALAPPDATA%\\Programs\\HEXAL\\ et place HEXAL en priorité dans votre PATH utilisateur.\nAucune fenêtre UAC ni terminal administrateur requis pour utiliser hexal.");
                    return TRUE;
                case IDC_RAD_SYSTEM:
                    drawOwnerRadioCard(dis, st, st->cfg.systemScope,
                        L"Installation système (Tous les utilisateurs — droits administrateur requis)",
                        L"Installe dans C:\\Program Files\\HEXAL\\ pour l'ensemble des comptes de cet ordinateur.\nNécessite d'exécuter cet installateur en tant qu'administrateur pour le PATH système.");
                    return TRUE;
                case IDC_CHK_CORE:     drawOwnerCheckbox(dis, st, true, true, COL_CARD); return TRUE;
                case IDC_CHK_QT:       drawOwnerCheckbox(dis, st, st->cfg.compQt, false, COL_CARD); return TRUE;
                case IDC_CHK_3D:       drawOwnerCheckbox(dis, st, st->cfg.comp3D, false, COL_CARD); return TRUE;
                case IDC_CHK_DOCS:     drawOwnerCheckbox(dis, st, st->cfg.compDocs, false, COL_CARD); return TRUE;
                case IDC_CHK_EXAMPLES: drawOwnerCheckbox(dis, st, st->cfg.compExamples, false, COL_CARD); return TRUE;
                case IDC_CHK_VSCODE:   drawOwnerCheckbox(dis, st, st->cfg.compVsCode, false, COL_CARD); return TRUE;
                case IDC_CHK_PATH:     drawOwnerCheckbox(dis, st, st->cfg.modifyPath, false, COL_CARD); return TRUE;
                case IDC_CHK_ASSOC:    drawOwnerCheckbox(dis, st, st->cfg.registerAssoc, false, COL_CARD); return TRUE;
                case IDC_CHK_SHORTCUT: drawOwnerCheckbox(dis, st, st->cfg.createShortcut, false, COL_CARD); return TRUE;
                case IDC_CHK_OPEN_TERM: drawOwnerCheckbox(dis, st, st->cfg.openTerminalOnFinish, false, COL_BG); return TRUE;
            }
            break;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (st) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                int w = rc.right - rc.left, h = rc.bottom - rc.top;
                HDC memDC = CreateCompatibleDC(hdc);
                HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
                HGDIOBJ oldBmp = SelectObject(memDC, memBmp);
                paintWizardContent(hwnd, memDC, st);
                BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
                SelectObject(memDC, oldBmp);
                DeleteObject(memBmp);
                DeleteDC(memDC);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_APP_PROGRESS: {
            auto* pMsg = reinterpret_cast<std::wstring*>(lParam);
            if (st && pMsg) {
                st->statusMsg = *pMsg;
                st->logLines.push_back(*pMsg);
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            delete pMsg;
            return 0;
        }
        case WM_APP_DONE: {
            auto* pRep = reinterpret_cast<std::wstring*>(lParam);
            if (st) {
                st->isWorking = false;
                st->workSuccess = (wParam != 0);
                if (pRep) st->finalReport = *pRep;
                st->page = 6;
                updatePageVisibility(hwnd, st);
            }
            delete pRep;
            return 0;
        }
        case WM_COMMAND: {
            if (!st) break;
            int id = LOWORD(wParam);
            switch (id) {
                case IDC_RAD_USER:
                    st->cfg.systemScope = false;
                    st->cfg.installDir = defaultUserInstallDir();
                    SetWindowTextW(st->hEditDir, st->cfg.installDir.wstring().c_str());
                    InvalidateRect(st->hRadUser, nullptr, FALSE);
                    InvalidateRect(st->hRadSystem, nullptr, FALSE);
                    return 0;
                case IDC_RAD_SYSTEM:
                    st->cfg.systemScope = true;
                    st->cfg.installDir = defaultSystemInstallDir();
                    SetWindowTextW(st->hEditDir, st->cfg.installDir.wstring().c_str());
                    InvalidateRect(st->hRadUser, nullptr, FALSE);
                    InvalidateRect(st->hRadSystem, nullptr, FALSE);
                    return 0;
                case IDC_CHK_QT:       st->cfg.compQt = !st->cfg.compQt; InvalidateRect(st->hChkQt, nullptr, FALSE); return 0;
                case IDC_CHK_3D:       st->cfg.comp3D = !st->cfg.comp3D; InvalidateRect(st->hChk3D, nullptr, FALSE); return 0;
                case IDC_CHK_DOCS:     st->cfg.compDocs = !st->cfg.compDocs; InvalidateRect(st->hChkDocs, nullptr, FALSE); return 0;
                case IDC_CHK_EXAMPLES: st->cfg.compExamples = !st->cfg.compExamples; InvalidateRect(st->hChkExamples, nullptr, FALSE); return 0;
                case IDC_CHK_VSCODE:   st->cfg.compVsCode = !st->cfg.compVsCode; InvalidateRect(st->hChkVsCode, nullptr, FALSE); return 0;
                case IDC_CHK_PATH:     st->cfg.modifyPath = !st->cfg.modifyPath; InvalidateRect(st->hChkPath, nullptr, FALSE); return 0;
                case IDC_CHK_ASSOC:    st->cfg.registerAssoc = !st->cfg.registerAssoc; InvalidateRect(st->hChkAssoc, nullptr, FALSE); return 0;
                case IDC_CHK_SHORTCUT: st->cfg.createShortcut = !st->cfg.createShortcut; InvalidateRect(st->hChkShortcut, nullptr, FALSE); return 0;
                case IDC_CHK_OPEN_TERM: st->cfg.openTerminalOnFinish = !st->cfg.openTerminalOnFinish; InvalidateRect(st->hChkOpenTerm, nullptr, FALSE); return 0;
                case IDC_BTN_BROWSE: {
                    BROWSEINFOW bi{};
                    bi.hwndOwner = hwnd;
                    bi.lpszTitle = L"Choisissez le dossier d'installation de HEXAL " HEXAL_VERSION_WIDE;
                    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
                    PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
                    if (pidl) {
                        wchar_t pathBuf[MAX_PATH]{};
                        if (SHGetPathFromIDListW(pidl, pathBuf)) {
                            fs::path chosen(pathBuf);
                            if (toLowerW(chosen.filename().wstring()) != L"hexal") chosen /= L"HEXAL";
                            st->cfg.installDir = chosen;
                            SetWindowTextW(st->hEditDir, chosen.wstring().c_str());
                        }
                        CoTaskMemFree(pidl);
                    }
                    return 0;
                }
                case IDC_BTN_MAINT_REPAIR:
                    st->cfg.repair = true;
                    st->cfg.uninstall = false;
                    if (!st->existingPath.empty()) st->cfg.installDir = fs::path(st->existingPath);
                    startBackgroundOperation(hwnd, st);
                    return 0;
                case IDC_BTN_MAINT_UNINST:
                    if (MessageBoxW(hwnd,
                        L"Voulez-vous désinstaller HEXAL " HEXAL_VERSION_WIDE L" ?\n\nL'entrée PATH créée par HEXAL sera retirée et vos projets personnels seront préservés.",
                        L"HEXAL " HEXAL_VERSION_WIDE L" — Confirmation de désinstallation", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                        st->cfg.uninstall = true;
                        if (!st->existingPath.empty()) st->cfg.installDir = fs::path(st->existingPath);
                        startBackgroundOperation(hwnd, st);
                    }
                    return 0;
                case IDC_BTN_BACK:
                    syncEditDirToConfig(st);
                    if (st->page > 0) { --st->page; updatePageVisibility(hwnd, st); }
                    return 0;
                case IDC_BTN_NEXT:
                    syncEditDirToConfig(st);
                    if (st->page < 4) {
                        ++st->page;
                        updatePageVisibility(hwnd, st);
                    } else if (st->page == 4) {
                        st->cfg.uninstall = false;
                        startBackgroundOperation(hwnd, st);
                    } else if (st->page == 6) {
                        st->page = 7;
                        updatePageVisibility(hwnd, st);
                    } else if (st->page == 7) {
                        if (st->cfg.openTerminalOnFinish && !st->cfg.uninstall) {
                            std::wstring args = L"-NoExit -Command \"$env:PATH = '" + st->cfg.installDir.wstring() +
                                                L";' + $env:PATH; $env:HEXAL_HOME = '" + st->cfg.installDir.wstring() +
                                                L"'; & '" + (st->cfg.installDir / L"hexal.exe").wstring() +
                                                L"' version --detail\"";
                            ShellExecuteW(nullptr, L"open", L"powershell.exe", args.c_str(), st->cfg.installDir.wstring().c_str(), SW_SHOW);
                        }
                        DestroyWindow(hwnd);
                    }
                    return 0;
                case IDC_BTN_CANCEL:
                    if (!st->isWorking) DestroyWindow(hwnd);
                    return 0;
            }
            return 0;
        }
        case WM_DESTROY:
            if (st) {
                for (HFONT f : {st->fTitle, st->fSub, st->fBody, st->fBold, st->fSmall, st->fMono}) if (f) DeleteObject(f);
                for (HBRUSH b : {st->brBg, st->brCard, st->brInput}) if (b) DeleteObject(b);
            }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// Automated QA verification of ALL 8 screens + real checkbox/radio interactions!
int runUiSelfTestAndCapture(HWND hwnd, WizardState* st, const fs::path& outDir) {
    std::error_code ec;
    fs::create_directories(outDir, ec);
    // Simulate existing install detected on Page 0 to test maintenance card layout too
    st->existingDetected = true;
    st->existingVer = L"3.0.2";
    st->existingPath = defaultUserInstallDir().wstring();
    st->workSuccess = true;
    st->verifiedVer = L"HEXAL " HEXAL_VERSION_WIDE L" (backend natif x86-64 indépendant)";
    st->progressPct.store(76);
    st->statusMsg = L"Extraction autonome de HEXAL " HEXAL_VERSION_WIDE L" et du runtime Qt 6...";
    st->logLines = {
        L"Préparation du dossier d'installation...",
        L"Anciens binaires conflictuels nettoyés (projets préservés).",
        L"Extraction autonome de HEXAL " HEXAL_VERSION_WIDE L" et du runtime Qt 6...",
        L"Vérification de la version installée de hexal.exe...",
        L"Mise à jour prioritaire du PATH utilisateur (sans admin)..."
    };

    auto pump = []() {
        MSG m;
        while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    };

    // Verify real radio & checkbox toggle interactions
    SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(IDC_RAD_SYSTEM, BN_CLICKED), reinterpret_cast<LPARAM>(st->hRadSystem));
    if (!st->cfg.systemScope) return 2;
    SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(IDC_RAD_USER, BN_CLICKED), reinterpret_cast<LPARAM>(st->hRadUser));
    if (st->cfg.systemScope) return 3;

    SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(IDC_CHK_VSCODE, BN_CLICKED), reinterpret_cast<LPARAM>(st->hChkVsCode));
    if (st->cfg.compVsCode) return 4; // should have toggled to false!
    SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(IDC_CHK_VSCODE, BN_CLICKED), reinterpret_cast<LPARAM>(st->hChkVsCode));
    if (!st->cfg.compVsCode) return 5; // should have toggled back to true!

    ShowWindow(hwnd, SW_SHOWNOACTIVATE);
    for (int p = 0; p < 8; ++p) {
        st->page = p;
        updatePageVisibility(hwnd, st);
        UpdateWindow(hwnd);
        pump();
        Sleep(40);
        pump();
        fs::path bmpPath = outDir / (L"ecran_" + std::to_wstring(p + 1) + L".bmp");
        if (!saveWindowScreenshotBmp(hwnd, st, bmpPath)) return 10 + p;
    }
    DestroyWindow(hwnd);
    return 0;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
    enablePerMonitorDpi();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES | ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&icc);

    SetupConfig cfg;
    cfg.sourceDir = findSourceDir();
    cfg.installDir = defaultUserInstallDir();

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--silencieux" || a == L"/S" || a == L"--silent") cfg.silent = true;
        else if (a == L"--reparer" || a == L"--repair") cfg.repair = true;
        else if (a == L"--desinstaller" || a == L"--uninstall") cfg.uninstall = true;
        else if (a == L"--path-systeme") cfg.systemScope = true;
        else if (a == L"--sans-path") cfg.modifyPath = false;
        else if (a == L"--sans-assoc") cfg.registerAssoc = false;
        else if (a == L"--sans-raccourci") cfg.createShortcut = false;
        else if (a == L"--sans-qt") cfg.compQt = false;
        else if (a == L"--sans-3d") cfg.comp3D = false;
        else if (a == L"--sans-docs") cfg.compDocs = false;
        else if (a == L"--sans-exemples") cfg.compExamples = false;
        else if (a == L"--sans-vscode") cfg.compVsCode = false;
        else if (a == L"--vscode") cfg.compVsCode = true;
        else if (a == L"--sans-registre") cfg.skipRegistry = true;
        else if ((a == L"--dossier" || a == L"--dir") && i + 1 < argc) cfg.installDir = fs::path(argv[++i]);
        else if (a == L"--source" && i + 1 < argc) cfg.sourceDir = fs::path(argv[++i]);
        else if (a == L"--capture-ecrans" && i + 1 < argc) cfg.captureDir = fs::path(argv[++i]);
    }
    if (argv) LocalFree(argv);

    if (cfg.silent) {
        std::wstring rep;
        bool ok = cfg.uninstall ? performUninstall(cfg, rep) : performInstall(cfg, rep);
        CoUninitialize();
        return ok ? 0 : 1;
    }

    WNDCLASSW wc{};
    wc.lpfnWndProc = SetupWndProc;
    wc.hInstance = hInst;
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(1));
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr; // double-buffered WM_PAINT
    wc.lpszClassName = L"HexalSetupWizard303";
    RegisterClassW(&wc);

    WizardState st;
    st.cfg = cfg;
    st.dpi = queryWindowDpi(nullptr);

    // Compute exact window outer size for a clean 960x620 DIP client area!
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT wr{0, 0, st.S(960), st.S(620)};
    AdjustWindowRectEx(&wr, style, FALSE, 0);
    int winW = wr.right - wr.left;
    int winH = wr.bottom - wr.top;
    int sx = std::max(0, (GetSystemMetrics(SM_CXSCREEN) - winW) / 2);
    int sy = std::max(0, (GetSystemMetrics(SM_CYSCREEN) - winH) / 2);

    HWND hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"Installateur HEXAL " HEXAL_VERSION_WIDE L" — Écosystème de développement français",
        style, sx, sy, winW, winH, nullptr, nullptr, hInst, &st);

    if (!cfg.captureDir.empty()) {
        int rc = runUiSelfTestAndCapture(hwnd, &st, cfg.captureDir);
        CoUninitialize();
        return rc;
    }

    if (cfg.uninstall) {
        st.cfg.uninstall = true;
        if (MessageBoxW(hwnd,
            L"Voulez-vous désinstaller HEXAL " HEXAL_VERSION_WIDE L" et nettoyer son entrée PATH ?\nVos projets personnels seront préservés.",
            L"HEXAL " HEXAL_VERSION_WIDE L" — Désinstallation", MB_YESNO | MB_ICONQUESTION) == IDYES) {
            ShowWindow(hwnd, nCmdShow);
            UpdateWindow(hwnd);
            startBackgroundOperation(hwnd, &st);
        } else {
            DestroyWindow(hwnd);
            CoUninitialize();
            return 0;
        }
    } else {
        ShowWindow(hwnd, nCmdShow);
        UpdateWindow(hwnd);
    }

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0)) {
        if (!IsDialogMessageW(hwnd, &m)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
    CoUninitialize();
    return 0;
}
