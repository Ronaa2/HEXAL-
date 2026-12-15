// ============================================================================
// HEXAL 3.1.0 — Installateur & Assistant de maintenance natif Windows
//   • Identité visuelle HEXAL (sombre/indigo, coins arrondis, 8 écrans)
//   • 100 % en français, zéro dépendance DLL externe (/MT), manifeste asInvoker
//   • Installation standard sans droits administrateur : %LOCALAPPDATA%\Programs\HEXAL\
//   • Données utilisateur : %LOCALAPPDATA%\HEXAL\
//   • Gestion sûre du PATH utilisateur (sans doublon, nettoyage ancien PATH, retrait ciblé)
//   • Composants optionnels sélectionnables (Qt 6, 3D, Docs, Exemples, VS Code)
//   • Associations .hex et hexal.toml, réparation, mise à jour, modification & désinstallation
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

// HEXAL 3.1 Visual Identity Palette
constexpr COLORREF COL_BG        = RGB(15, 23, 42);    // #0F172A Slate 900
constexpr COLORREF COL_SIDEBAR   = RGB(11, 17, 32);    // #0B1120 Deep Navy
constexpr COLORREF COL_CARD      = RGB(30, 41, 59);    // #1E293B Slate 800
constexpr COLORREF COL_BORDER    = RGB(51, 65, 85);    // #334155 Slate 700
constexpr COLORREF COL_ACCENT    = RGB(79, 70, 229);   // #4F46E5 Indigo 600
constexpr COLORREF COL_ACCENT_HI = RGB(99, 102, 241);  // #6366F1 Indigo 500
constexpr COLORREF COL_CYAN      = RGB(6, 182, 212);   // #06B6D4 Cyan 500
constexpr COLORREF COL_GREEN     = RGB(34, 197, 94);   // #22C55E Emerald 500
constexpr COLORREF COL_TEXT      = RGB(241, 245, 249); // #F1F5F9 Slate 100
constexpr COLORREF COL_MUTED     = RGB(148, 163, 184); // #94A3B8 Slate 400
constexpr COLORREF COL_INPUT_BG  = RGB(15, 23, 42);

constexpr UINT WM_APP_PROGRESS = WM_APP + 10;
constexpr UINT WM_APP_DONE     = WM_APP + 11;

// Control IDs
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
    bool systemScope = false; // false = User (no admin, default!), true = System (admin)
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
};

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

// Safely adds `entry` to User (HKCU) or System (HKLM) PATH without duplicates;
// also cleans stale legacy %LOCALAPPDATA%\HEXAL entry if migrating to %LOCALAPPDATA%\Programs\HEXAL.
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

    std::vector<std::wstring> nextParts;
    bool alreadyPresent = false;
    bool changed = false;
    for (const auto& p : parts) {
        std::wstring np = toLowerW(normalizePathEntry(p));
        if (np.empty()) continue;
        // Drop legacy %LOCALAPPDATA%\HEXAL path entry when installing into %LOCALAPPDATA%\Programs\HEXAL
        if (!systemScope && np == normLegacy && normLegacy != normTarget) {
            changed = true;
            continue;
        }
        if (np == normTarget) {
            if (!alreadyPresent) {
                nextParts.push_back(cleanEntry);
                alreadyPresent = true;
            } else {
                changed = true; // deduplicate
            }
            continue;
        }
        nextParts.push_back(p);
    }
    if (!alreadyPresent) {
        nextParts.push_back(cleanEntry);
        wasAdded = true;
        changed = true;
    }
    if (!changed) return true;

    std::wstring nextPath = joinPathList(nextParts);
    if (!writeRegString(root, subkey, L"Path", nextPath, REG_EXPAND_SZ)) {
        err = systemScope
            ? L"Droits administrateur requis pour modifier le PATH système. Choisissez l'installation utilisateur."
            : L"Impossible de mettre à jour la variable PATH utilisateur.";
        return false;
    }
    broadcastEnvChange();
    return true;
}

// Removes ONLY the exact PATH entry added by HEXAL, preserving all other user PATH entries intact!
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
        // Try cleaning up any leftover .ancien binary from a prior locked upgrade
        DeleteFileW(oldPath.c_str());
        if (fs::is_regular_file(target, ec)) {
            if (!DeleteFileW(target.c_str())) {
                // Binary is currently in use (e.g. VS Code running `hexal lsp`).
                // On Windows NTFS, renaming a running executable/DLL succeeds without admin!
                if (!MoveFileExW(target.c_str(), oldPath.c_str(), MOVEFILE_REPLACE_EXISTING)) {
                    fs::path uniqOld = dstDir / (std::wstring(name) + L".ancien." + std::to_wstring(GetCurrentProcessId()));
                    MoveFileExW(target.c_str(), uniqOld.c_str(), MOVEFILE_REPLACE_EXISTING);
                }
            }
        }
    }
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
    observedOut = std::wstring(out.begin(), out.end());
    return code == 0 && out.find(HEXAL_VERSION_STR) != std::string::npos;
}

bool extractEmbeddedPayload(const fs::path& exePath, uint64_t off, uint64_t sz, const fs::path& dstDir) {
    stageAwayLockedBinaries(dstDir);
    wchar_t tmpDir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmpDir);
    fs::path tmpZip = fs::path(tmpDir) / L"hexal_payload.zip";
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
        return fs::copy_file(selfExe, uninstExe, fs::copy_options::overwrite_existing, ec);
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

// Registers .hex and hexal.toml file associations in HKCU\Software\Classes (NO ADMIN NEEDED)
void registerHexFileAssociation(const fs::path& installDir) {
    std::wstring hexalExe = (installDir / L"hexal.exe").wstring();
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\.hex", L"", L"HEXAL.SourceFile", REG_SZ);
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\.hex", L"Content Type", L"text/plain", REG_SZ);
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\.hex", L"PerceivedType", L"text", REG_SZ);
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile", L"", L"Programme source HEXAL " HEXAL_VERSION_WIDE, REG_SZ);
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile\\DefaultIcon", L"", hexalExe + L",0", REG_SZ);
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile\\shell\\open", L"", L"Exécuter avec HEXAL " HEXAL_VERSION_WIDE, REG_SZ);
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile\\shell\\open\\command", L"",
                   L"\"" + hexalExe + L"\" \"%1\" %*", REG_SZ);
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile\\shell\\verifier", L"", L"Vérifier la syntaxe et les types HEXAL", REG_SZ);
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile\\shell\\verifier\\command", L"",
                   L"cmd.exe /K \"\"" + hexalExe + L"\" verifier \"%1\"\"", REG_SZ);

    // Project manifest association (only ProgID metadata, never hijacks generic .toml!)
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.ProjectManifest", L"", L"Manifeste de projet HEXAL (hexal.toml)", REG_SZ);
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.ProjectManifest\\DefaultIcon", L"", hexalExe + L",0", REG_SZ);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

void unregisterHexFileAssociation() {
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\.hex");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.ProjectManifest");
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

fs::path getStartMenuFolder() {
    wchar_t buf[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAMS, nullptr, 0, buf))) {
        return fs::path(buf) / (L"HEXAL " HEXAL_VERSION_WIDE);
    }
    return {};
}

void createStartMenuShortcut(const fs::path& installDir) {
    fs::path smDir = getStartMenuFolder();
    if (smDir.empty()) return;
    std::error_code ec;
    fs::create_directories(smDir, ec);
    IShellLinkW* psl = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&psl)))) {
        psl->SetPath(L"powershell.exe");
        std::wstring args = L"-NoExit -Command \"$env:PATH = '" + installDir.wstring() +
                            L";' + $env:PATH; Write-Host 'HEXAL " HEXAL_VERSION_WIDE L" pret ! Tapez hexal diagnostic ou hexal aide.' -ForegroundColor Cyan\"";
        psl->SetArguments(args.c_str());
        psl->SetWorkingDirectory(installDir.wstring().c_str());
        psl->SetIconLocation((installDir / L"hexal.exe").wstring().c_str(), 0);
        psl->SetDescription(L"Terminal PowerShell développeur HEXAL " HEXAL_VERSION_WIDE);
        IPersistFile* ppf = nullptr;
        if (SUCCEEDED(psl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&ppf)))) {
            ppf->Save((smDir / (L"Terminal HEXAL " HEXAL_VERSION_WIDE L".lnk")).wstring().c_str(), TRUE);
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

bool performInstall(const SetupConfig& cfg, std::wstring& report, const ProgressCb& cb = nullptr) {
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

    step(8, L"Création du dossier d'installation utilisateur...");
    fs::create_directories(dst, ec);
    if (ec) {
        report = L"Impossible de créer le dossier : " + dst.wstring() + L" (vérifiez les droits d'écriture).";
        return false;
    }
    // Prepare user data space (%LOCALAPPDATA%\HEXAL\plugins & paquets) without admin!
    if (!cfg.skipRegistry) {
        fs::path uData = defaultUserDataDir();
        fs::create_directories(uData / L"plugins", ec);
        fs::create_directories(uData / L"paquets", ec);
    }

    if (hasEmbedded) {
        step(25, L"Extraction autonome de HEXAL " HEXAL_VERSION_WIDE L"...");
        if (!extractEmbeddedPayload(selfExe, payOff, paySz, dst) || !fs::is_regular_file(dst / L"hexal.exe", ec)) {
            report = L"Échec de l'extraction de l'archive embarquée HEXAL " HEXAL_VERSION_WIDE L".";
            return false;
        }
        std::wstring verObs;
        if (!verifyInstalledVersion(dst / L"hexal.exe", verObs)) {
            report = L"Le fichier hexal.exe installé ne correspond pas à la version " HEXAL_VERSION_WIDE
                     L" (reçu : " + verObs + L"). Fermez les processus HEXAL actifs et relancez l'installateur.";
            return false;
        }
        // Honor optional component deselections cleanly!
        step(55, L"Application de votre sélection de composants...");
        if (!cfg.compQt) {
            fs::remove(dst / L"hexal_qt6.dll", ec);
            if (!cfg.comp3D) fs::remove_all(dst / L"qt", ec);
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
        step(20, L"Installation du compilateur natif, du runtime et de la CLI...");
        fs::copy_file(src / L"hexal.exe", dst / L"hexal.exe", fs::copy_options::overwrite_existing, ec);
        if (ec) { report = L"Échec de copie de hexal.exe."; return false; }

        if (cfg.compQt && fs::is_regular_file(src / L"hexal_qt6.dll", ec)) {
            step(35, L"Installation des extensions graphiques Qt 6...");
            fs::copy_file(src / L"hexal_qt6.dll", dst / L"hexal_qt6.dll", fs::copy_options::overwrite_existing, ec);
        }
        if (cfg.comp3D && fs::is_regular_file(src / L"hexal_3d.dll", ec)) {
            step(45, L"Installation du moteur 3D OpenGL modulaire...");
            fs::copy_file(src / L"hexal_3d.dll", dst / L"hexal_3d.dll", fs::copy_options::overwrite_existing, ec);
        }
        if ((cfg.compQt || cfg.comp3D) && fs::is_directory(src / L"qt", ec)) {
            step(52, L"Copie du runtime Qt 6 embarqué...");
            copyDirSafe(src / L"qt", dst / L"qt");
        }
        if (cfg.compDocs) {
            step(60, L"Installation de la documentation et de HEXAL_AI_CONTEXT.md...");
            if (fs::is_directory(src / L"docs", ec)) copyDirSafe(src / L"docs", dst / L"docs");
            for (const wchar_t* f : {L"README.md", L"INSTALLATION.md", L"CHANGELOG.md", L"HEXAL_AI_CONTEXT.md", L"AGENTS.md", L"VERSION"}) {
                if (fs::is_regular_file(src / f, ec)) fs::copy_file(src / f, dst / f, fs::copy_options::overwrite_existing, ec);
            }
        }
        if (cfg.compExamples) {
            step(68, L"Installation des exemples, tutoriels et applications...");
            for (const wchar_t* sub : {L"exemples", L"applications", L"benchmarks"}) {
                if (fs::is_directory(src / sub, ec)) copyDirSafe(src / sub, dst / sub);
            }
        }
        if (cfg.compVsCode && fs::is_directory(src / L"vscode-hexal", ec)) {
            copyDirSafe(src / L"vscode-hexal", dst / L"vscode-hexal");
        }
    }

    step(74, L"Création de l'assistant de maintenance et désinstallation...");
    fs::path uninstExe = dst / L"desinstaller.exe";
    if (toLowerW(selfExe.wstring()) != toLowerW(uninstExe.wstring())) {
        copyUninstallerStub(selfExe, uninstExe);
    }

    // Preserve previous path_added status during repair/upgrade
    bool prevScope = cfg.systemScope;
    std::wstring prevEntry;
    bool prevAdded = false;
    bool hadManifest = loadInstallManifest(dst, prevScope, prevEntry, prevAdded);
    bool addedNow = prevAdded;
    std::wstring recordedEntry = hadManifest ? prevEntry : L"";

    if (cfg.modifyPath && !cfg.skipRegistry) {
        step(82, L"Configuration automatique du PATH utilisateur (sans doublon)...");
        bool newlyAdded = false;
        std::wstring pathErr;
        if (!addPathEntry(cfg.systemScope, dst.wstring(), newlyAdded, pathErr)) {
            report = pathErr;
            return false;
        }
        if (newlyAdded) addedNow = true;
        recordedEntry = dst.wstring();
        HKEY envRoot = cfg.systemScope ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
        const wchar_t* envSub = cfg.systemScope
            ? L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"
            : L"Environment";
        writeRegString(envRoot, envSub, L"HEXAL_HOME", dst.wstring(), REG_SZ);
    }

    saveInstallManifest(dst, cfg, recordedEntry, addedNow);

    if (!cfg.skipRegistry) {
        step(88, L"Enregistrement dans Windows (.hex, Applications installées)...");
        HKEY regRoot = cfg.systemScope ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
        writeRegString(regRoot, UNINSTALL_REG_SUBKEY, L"DisplayName", L"HEXAL " HEXAL_VERSION_WIDE L" — Écosystème de développement français");
        writeRegString(regRoot, UNINSTALL_REG_SUBKEY, L"DisplayVersion", HEXAL_VER_W);
        writeRegString(regRoot, UNINSTALL_REG_SUBKEY, L"Publisher", L"Projet HEXAL");
        writeRegString(regRoot, UNINSTALL_REG_SUBKEY, L"InstallLocation", dst.wstring());
        writeRegString(regRoot, UNINSTALL_REG_SUBKEY, L"UninstallString", L"\"" + uninstExe.wstring() + L"\" --desinstaller");
        writeRegString(regRoot, UNINSTALL_REG_SUBKEY, L"ModifyPath", L"\"" + uninstExe.wstring() + L"\"");
        writeRegString(regRoot, UNINSTALL_REG_SUBKEY, L"DisplayIcon", (dst / L"hexal.exe").wstring() + L",0");
        if (cfg.registerAssoc) registerHexFileAssociation(dst);
        if (cfg.createShortcut) createStartMenuShortcut(dst);
    }

    if (cfg.compVsCode && !cfg.skipRegistry) {
        fs::path vsix = dst / L"vscode-hexal" / (L"hexal-language-" HEXAL_VERSION_WIDE L".vsix");
        if (!fs::is_regular_file(vsix, ec)) vsix = dst / L"vscode-hexal" / L"hexal-language-3.0.0.vsix";
        if (fs::is_regular_file(vsix, ec)) {
            step(94, L"Installation de l'extension Visual Studio Code...");
            runCommandHidden(L"cmd.exe /c code --install-extension \"" + vsix.wstring() + L"\" --force", 30000);
        }
    }

    step(100, L"HEXAL " HEXAL_VERSION_WIDE L" a été installé avec succès !");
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
        step(50, L"Suppression des clés de registre et associations HEXAL...");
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
        fs::path smDir = getStartMenuFolder();
        std::error_code smec;
        if (!smDir.empty() && fs::exists(smDir, smec)) fs::remove_all(smDir, smec);
    }

    step(75, L"Suppression propre des fichiers HEXAL (vos projets personnels sont préservés)...");
    fs::path selfExe = getSelfExePath();
    std::wstring selfNorm = toLowerW(normalizePathEntry(selfExe.wstring()));
    std::error_code ec;
    bool selfInsideDst = (toLowerW(normalizePathEntry(selfExe.parent_path().wstring())) == toLowerW(normalizePathEntry(dst.wstring())));
    if (fs::is_directory(dst, ec)) {
        // Strictly remove ONLY known HEXAL-owned files/dirs so user projects are NEVER deleted!
        static const wchar_t* KNOWN_FILES[] = {
            L"hexal.exe", L"hexal_qt6.dll", L"hexal_3d.dll", L"desinstaller.exe",
            L"hexal.exe.ancien", L"hexal_qt6.dll.ancien", L"hexal_3d.dll.ancien",
            L"hexal_install.ini", L"README.md", L"INSTALLATION.md", L"CHANGELOG.md",
            L"MIGRATION_2_VERS_3.md", L"CONTRIBUER.md", L"VERSION",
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
            // Only remove dst itself if it is now completely empty (preserves any user folder!)
            if (fs::is_empty(dst, ec)) fs::remove(dst, ec);
        } else {
            // Delete running desinstaller.exe after exit, then rmdir (no /s!) ONLY if dst is empty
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
// Modern 8-Step HEXAL 3.1.0 Win32 GUI Wizard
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
    bool existingDetected = false;
    std::wstring existingVer;
    std::wstring existingPath;

    SetupConfig cfg;
    std::atomic<int> progressPct{0};
    bool isWorking = false;
    bool workSuccess = false;
    std::wstring statusMsg = L"Prêt à démarrer l'installation...";
    std::wstring finalReport;
    std::vector<std::wstring> logLines;

    HFONT fTitle = nullptr, fSub = nullptr, fBody = nullptr, fBold = nullptr, fSmall = nullptr, fMono = nullptr;
    HBRUSH brBg = nullptr, brCard = nullptr, brInput = nullptr;

    // Persistent controls shown/hidden per page
    HWND hBtnBack = nullptr, hBtnNext = nullptr, hBtnCancel = nullptr;
    HWND hBtnRepair = nullptr, hBtnUninst = nullptr;
    HWND hRadUser = nullptr, hRadSystem = nullptr;
    HWND hEditDir = nullptr, hBtnBrowse = nullptr;
    HWND hChkCore = nullptr, hChkQt = nullptr, hChk3D = nullptr, hChkDocs = nullptr,
         hChkExamples = nullptr, hChkVsCode = nullptr, hChkPath = nullptr, hChkAssoc = nullptr,
         hChkShortcut = nullptr, hChkOpenTerm = nullptr;
};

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

void drawRoundedRect(HDC hdc, RECT rc, int rad, COLORREF fill, COLORREF border) {
    HBRUSH br = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 1, border);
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
    HPEN pen = CreatePen(PS_SOLID, 2, COL_CYAN);
    HGDIOBJ ob = SelectObject(hdc, br), op = SelectObject(hdc, pen);
    Polygon(hdc, pts, 6);
    SelectObject(hdc, ob); SelectObject(hdc, op);
    DeleteObject(br); DeleteObject(pen);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, COL_TEXT);
    HFONT hf = CreateFontW(-(r), 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HGDIOBJ of = SelectObject(hdc, hf);
    RECT tr{cx - r, cy - r, cx + r, cy + r};
    DrawTextW(hdc, L"H", -1, &tr, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, of);
    DeleteObject(hf);
}

void syncUiToConfig(WizardState* st) {
    if (st->hRadSystem) st->cfg.systemScope = (SendMessageW(st->hRadSystem, BM_GETCHECK, 0, 0) == BST_CHECKED);
    if (st->hEditDir) {
        wchar_t buf[MAX_PATH]{};
        GetWindowTextW(st->hEditDir, buf, MAX_PATH);
        if (buf[0]) st->cfg.installDir = fs::path(buf);
    }
    if (st->hChkQt) st->cfg.compQt = (SendMessageW(st->hChkQt, BM_GETCHECK, 0, 0) == BST_CHECKED);
    if (st->hChk3D) st->cfg.comp3D = (SendMessageW(st->hChk3D, BM_GETCHECK, 0, 0) == BST_CHECKED);
    if (st->hChkDocs) st->cfg.compDocs = (SendMessageW(st->hChkDocs, BM_GETCHECK, 0, 0) == BST_CHECKED);
    if (st->hChkExamples) st->cfg.compExamples = (SendMessageW(st->hChkExamples, BM_GETCHECK, 0, 0) == BST_CHECKED);
    if (st->hChkVsCode) st->cfg.compVsCode = (SendMessageW(st->hChkVsCode, BM_GETCHECK, 0, 0) == BST_CHECKED);
    if (st->hChkPath) st->cfg.modifyPath = (SendMessageW(st->hChkPath, BM_GETCHECK, 0, 0) == BST_CHECKED);
    if (st->hChkAssoc) st->cfg.registerAssoc = (SendMessageW(st->hChkAssoc, BM_GETCHECK, 0, 0) == BST_CHECKED);
    if (st->hChkShortcut) st->cfg.createShortcut = (SendMessageW(st->hChkShortcut, BM_GETCHECK, 0, 0) == BST_CHECKED);
    if (st->hChkOpenTerm) st->cfg.openTerminalOnFinish = (SendMessageW(st->hChkOpenTerm, BM_GETCHECK, 0, 0) == BST_CHECKED);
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
    else if (st->page == 5) SetWindowTextW(st->hBtnNext, L"Installation...");
    else if (st->page == 7) SetWindowTextW(st->hBtnNext, L"Terminer");
    else SetWindowTextW(st->hBtnNext, L"Suivant  >");

    InvalidateRect(hwnd, nullptr, TRUE);
}

void startBackgroundOperation(HWND hwnd, WizardState* st) {
    st->isWorking = true;
    st->progressPct.store(5);
    st->logLines.clear();
    st->statusMsg = st->cfg.uninstall ? L"Désinstallation de HEXAL " HEXAL_VERSION_WIDE L"..." : L"Initialisation de l'installation...";
    st->page = 5;
    updatePageVisibility(hwnd, st);

    SetupConfig cfgCopy = st->cfg;
    std::thread([hwnd, st, cfgCopy]() {
        std::wstring rep;
        auto cb = [hwnd, st](int pct, const std::wstring& msg) {
            st->progressPct.store(pct);
            auto* heapMsg = new std::wstring(msg);
            PostMessageW(hwnd, WM_APP_PROGRESS, static_cast<WPARAM>(pct), reinterpret_cast<LPARAM>(heapMsg));
        };
        bool ok = cfgCopy.uninstall ? performUninstall(cfgCopy, rep, cb) : performInstall(cfgCopy, rep, cb);
        auto* heapRep = new std::wstring(rep);
        PostMessageW(hwnd, WM_APP_DONE, ok ? 1 : 0, reinterpret_cast<LPARAM>(heapRep));
    }).detach();
}

void paintWizard(HWND hwnd, HDC hdc, WizardState* st) {
    RECT rc{};
    GetClientRect(hwnd, &rc);
    int W = rc.right, H = rc.bottom;
    int sideW = 228;

    // 1. Backgrounds
    FillRect(hdc, &rc, st->brBg);
    RECT sideRc{0, 0, sideW, H};
    HBRUSH brSide = CreateSolidBrush(COL_SIDEBAR);
    FillRect(hdc, &sideRc, brSide);
    DeleteObject(brSide);

    // Vertical divider
    HPEN sepPen = CreatePen(PS_SOLID, 1, COL_BORDER);
    HGDIOBJ oldPen = SelectObject(hdc, sepPen);
    MoveToEx(hdc, sideW, 0, nullptr); LineTo(hdc, sideW, H);
    MoveToEx(hdc, sideW, H - 68, nullptr); LineTo(hdc, W, H - 68);
    SelectObject(hdc, oldPen);
    DeleteObject(sepPen);

    // 2. Sidebar Branding & 8-step Rail
    drawHexalLogo(hdc, 44, 44, 22);
    SetBkMode(hdc, TRANSPARENT);
    SelectObject(hdc, st->fBold);
    SetTextColor(hdc, COL_TEXT);
    RECT brandRc{76, 24, sideW - 12, 46};
    DrawTextW(hdc, L"HEXAL " HEXAL_VERSION_WIDE, -1, &brandRc, DT_LEFT | DT_SINGLELINE);
    SelectObject(hdc, st->fSmall);
    SetTextColor(hdc, COL_CYAN);
    RECT subBrandRc{76, 46, sideW - 12, 64};
    DrawTextW(hdc, L"Installateur officiel", -1, &subBrandRc, DT_LEFT | DT_SINGLELINE);

    for (int i = 0; i < 8; ++i) {
        int y = 94 + i * 44;
        RECT pill{14, y, sideW - 14, y + 34};
        bool active = (i == st->page);
        bool done = (i < st->page);
        if (active) drawRoundedRect(hdc, pill, 10, COL_ACCENT, COL_ACCENT_HI);
        else if (done) drawRoundedRect(hdc, pill, 10, RGB(20, 35, 58), COL_BORDER);

        SelectObject(hdc, active ? st->fBold : st->fSmall);
        SetTextColor(hdc, active ? COL_TEXT : (done ? COL_GREEN : COL_MUTED));
        RECT tx{26, y + 7, sideW - 20, y + 28};
        std::wstring lbl = (done ? L"✓ " : L"") + std::wstring(STEP_NAMES[i]);
        DrawTextW(hdc, lbl.c_str(), -1, &tx, DT_LEFT | DT_SINGLELINE);
    }

    // 3. Content Header
    int cx = sideW + 32;
    int cw = W - cx - 32;
    const wchar_t* titles[8] = {
        L"Bienvenue dans HEXAL " HEXAL_VERSION_WIDE,
        L"Découvrir l'écosystème HEXAL " HEXAL_VERSION_WIDE,
        L"Choisir le type d'installation",
        L"Dossier d'installation",
        L"Sélection des composants",
        st->cfg.uninstall ? L"Désinstallation en cours..." : L"Installation en cours...",
        L"Résumé de l'installation",
        st->cfg.uninstall ? L"Désinstallation terminée" : L"HEXAL " HEXAL_VERSION_WIDE L" est prêt !"
    };
    SelectObject(hdc, st->fTitle);
    SetTextColor(hdc, COL_TEXT);
    RECT titleRc{cx, 26, cx + cw, 62};
    DrawTextW(hdc, titles[st->page], -1, &titleRc, DT_LEFT | DT_SINGLELINE);

    // 4. Page-Specific Rich Content Cards
    if (st->page == 0) {
        RECT card{cx, 82, cx + cw, 286};
        drawRoundedRect(hdc, card, 14, COL_CARD, COL_BORDER);
        SelectObject(hdc, st->fBody);
        SetTextColor(hdc, COL_TEXT);
        RECT t1{cx + 22, 102, cx + cw - 22, 270};
        std::wstring intro =
            L"Cet assistant va installer HEXAL " HEXAL_VERSION_WIDE L" sur votre ordinateur Windows.\n\n"
            L"• Installation utilisateur par défaut : AUCUN droit administrateur requis.\n"
            L"• Compilateur natif x86-64 autonome (aucune dépendance MSVC, GCC ou Python).\n"
            L"• Configuration automatique du PATH utilisateur sans doublons.\n"
            L"• Support complet : Qt 6, moteur 3D OpenGL, HTTP/REST, IA/MCP et diagnostics en français.";
        DrawTextW(hdc, intro.c_str(), -1, &t1, DT_LEFT | DT_WORDBREAK);

        if (st->existingDetected) {
            RECT mCard{cx, 304, cx + cw, 384};
            drawRoundedRect(hdc, mCard, 12, RGB(24, 39, 64), COL_CYAN);
            SelectObject(hdc, st->fBold);
            SetTextColor(hdc, COL_CYAN);
            RECT mt{cx + 18, 314, cx + cw - 18, 336};
            std::wstring mh = L"Installation existante détectée (v" + (st->existingVer.empty() ? L"précédente" : st->existingVer) + L") :";
            DrawTextW(hdc, mh.c_str(), -1, &mt, DT_LEFT | DT_SINGLELINE);
            SelectObject(hdc, st->fSmall);
            SetTextColor(hdc, COL_MUTED);
            RECT mp{cx + 18, 338, cx + cw - 18, 360};
            DrawTextW(hdc, st->existingPath.c_str(), -1, &mp, DT_LEFT | DT_PATH_ELLIPSIS | DT_SINGLELINE);
        }
    } else if (st->page == 1) {
        struct FeatureBox { const wchar_t* head; const wchar_t* body; };
        FeatureBox boxes[4] = {
            {L"Langage français moderne & typé", L"Pattern matching, Resultat<T,E>, Option<T>, macros contrôlées, tests natifs et couverture réelle."},
            {L"Interfaces Qt 6 & Moteur 3D", L"Créez des applications bureau (Widgets, Quick/QML) et scènes 3D OpenGL avec rechargement à chaud."},
            {L"Conçu pour l'IA (AI-Native)", L"Contexte unique HEXAL_AI_CONTEXT.md, serveur MCP officiel, diagnostics français + JSON."},
            {L"Autonomie & Sécurité", L"Générateur OpenAPI, plugins utilisateur, configuration TOML/JSON et sérialisation binaire HXB1."}
        };
        for (int i = 0; i < 4; ++i) {
            int col = i % 2, row = i / 2;
            int bw = (cw - 16) / 2;
            RECT c{cx + col * (bw + 16), 84 + row * 144, cx + col * (bw + 16) + bw, 212 + row * 144};
            drawRoundedRect(hdc, c, 12, COL_CARD, COL_BORDER);
            SelectObject(hdc, st->fBold); SetTextColor(hdc, COL_CYAN);
            RECT hr{c.left + 16, c.top + 14, c.right - 16, c.top + 38};
            DrawTextW(hdc, boxes[i].head, -1, &hr, DT_LEFT | DT_SINGLELINE);
            SelectObject(hdc, st->fSmall); SetTextColor(hdc, COL_TEXT);
            RECT br{c.left + 16, c.top + 44, c.right - 16, c.bottom - 12};
            DrawTextW(hdc, boxes[i].body, -1, &br, DT_LEFT | DT_WORDBREAK);
        }
    } else if (st->page == 2) {
        RECT c1{cx, 88, cx + cw, 218};
        RECT c2{cx, 236, cx + cw, 356};
        drawRoundedRect(hdc, c1, 12, COL_CARD, !st->cfg.systemScope ? COL_ACCENT_HI : COL_BORDER);
        drawRoundedRect(hdc, c2, 12, COL_CARD, st->cfg.systemScope ? COL_ACCENT_HI : COL_BORDER);
        SelectObject(hdc, st->fSmall); SetTextColor(hdc, COL_MUTED);
        RECT d1{cx + 42, 134, cx + cw - 20, 206};
        DrawTextW(hdc, L"Installe dans %LOCALAPPDATA%\\Programs\\HEXAL\\ et configure uniquement le PATH utilisateur.\nAucune fenêtre UAC ni terminal administrateur requis pour utiliser `hexal` dans PowerShell.", -1, &d1, DT_LEFT | DT_WORDBREAK);
        RECT d2{cx + 42, 282, cx + cw - 20, 344};
        DrawTextW(hdc, L"Installe dans C:\\Program Files\\HEXAL\\ pour tous les comptes Windows.\nNécessite une exécution en tant qu'administrateur pour modifier le PATH système.", -1, &d2, DT_LEFT | DT_WORDBREAK);
    } else if (st->page == 3) {
        RECT card{cx, 88, cx + cw, 280};
        drawRoundedRect(hdc, card, 12, COL_CARD, COL_BORDER);
        SelectObject(hdc, st->fBold); SetTextColor(hdc, COL_TEXT);
        RECT l1{cx + 20, 108, cx + cw - 20, 132};
        DrawTextW(hdc, L"Emplacement d'installation de HEXAL " HEXAL_VERSION_WIDE L" :", -1, &l1, DT_LEFT | DT_SINGLELINE);
        SelectObject(hdc, st->fSmall); SetTextColor(hdc, COL_MUTED);
        RECT l2{cx + 20, 194, cx + cw - 20, 264};
        std::wstring info = L"Dossier des données utilisateur (plugins, paquets, cache) :\n" +
                            defaultUserDataDir().wstring() +
                            L"\n\nVos projets personnels ne seront jamais supprimés lors d'une mise à jour ou désinstallation.";
        DrawTextW(hdc, info.c_str(), -1, &l2, DT_LEFT | DT_WORDBREAK);
    } else if (st->page == 4) {
        RECT card{cx, 78, cx + cw, 408};
        drawRoundedRect(hdc, card, 12, COL_CARD, COL_BORDER);
    } else if (st->page == 5) {
        RECT card{cx, 88, cx + cw, 380};
        drawRoundedRect(hdc, card, 12, COL_CARD, COL_BORDER);
        SelectObject(hdc, st->fBold); SetTextColor(hdc, COL_TEXT);
        RECT sr{cx + 22, 112, cx + cw - 22, 142};
        DrawTextW(hdc, st->statusMsg.c_str(), -1, &sr, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);

        // Custom smooth rounded progress bar
        int pct = std::clamp(st->progressPct.load(), 0, 100);
        RECT barBg{cx + 22, 156, cx + cw - 22, 180};
        drawRoundedRect(hdc, barBg, 10, COL_BG, COL_BORDER);
        if (pct > 0) {
            int fw = static_cast<int>((barBg.right - barBg.left) * pct / 100);
            if (fw < 14) fw = 14;
            RECT barFg{barBg.left, barBg.top, std::min(barBg.right, barBg.left + fw), barBg.bottom};
            drawRoundedRect(hdc, barFg, 10, COL_ACCENT_HI, COL_CYAN);
        }
        SelectObject(hdc, st->fSmall); SetTextColor(hdc, COL_CYAN);
        std::wstring pctTxt = std::to_wstring(pct) + L" %";
        RECT pr{cx + 22, 188, cx + cw - 22, 208};
        DrawTextW(hdc, pctTxt.c_str(), -1, &pr, DT_RIGHT | DT_SINGLELINE);

        // Live installation log
        SelectObject(hdc, st->fMono); SetTextColor(hdc, COL_MUTED);
        int ly = 216;
        size_t startIdx = st->logLines.size() > 6 ? st->logLines.size() - 6 : 0;
        for (size_t i = startIdx; i < st->logLines.size(); ++i) {
            RECT lr{cx + 22, ly, cx + cw - 22, ly + 22};
            std::wstring line = L"› " + st->logLines[i];
            DrawTextW(hdc, line.c_str(), -1, &lr, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
            ly += 24;
        }
    } else if (st->page == 6) {
        RECT card{cx, 84, cx + cw, 396};
        drawRoundedRect(hdc, card, 12, COL_CARD, st->workSuccess ? COL_GREEN : RGB(239, 68, 68));
        SelectObject(hdc, st->fBold);
        SetTextColor(hdc, st->workSuccess ? COL_GREEN : RGB(248, 113, 113));
        RECT h{cx + 22, 104, cx + cw - 22, 130};
        DrawTextW(hdc, st->workSuccess ? L"Opération réussie avec succès" : L"Une erreur est survenue", -1, &h, DT_LEFT | DT_SINGLELINE);

        SelectObject(hdc, st->fBody); SetTextColor(hdc, COL_TEXT);
        std::wostringstream ss;
        ss << L"Version : HEXAL " HEXAL_VERSION_WIDE L"\n"
           << L"Dossier : " << st->cfg.installDir.wstring() << L"\n"
           << L"Portée  : " << (st->cfg.systemScope ? L"Système (administrateur)" : L"Utilisateur courant (sans administrateur)") << L"\n";
        if (!st->cfg.uninstall) {
            ss << L"PATH    : " << (st->cfg.modifyPath ? L"Configuré automatiquement (sans doublon)" : L"Non modifié") << L"\n"
               << L"Fichiers .hex : " << (st->cfg.registerAssoc ? L"Associés avec icône HEXAL" : L"Non associés") << L"\n"
               << L"Composants : Compilateur + Runtime + CLI"
               << (st->cfg.compQt ? L", Qt 6" : L"")
               << (st->cfg.comp3D ? L", Moteur 3D" : L"")
               << (st->cfg.compDocs ? L", Documentation + IA" : L"")
               << (st->cfg.compExamples ? L", Exemples" : L"")
               << (st->cfg.compVsCode ? L", VS Code" : L"") << L"\n\n"
               << L"Commandes de vérification dans un nouveau PowerShell :\n"
               << L"  hexal version --detail\n"
               << L"  hexal environnement\n"
               << L"  hexal diagnostic";
        } else {
            ss << L"\n" << st->finalReport;
        }
        RECT body{cx + 22, 140, cx + cw - 22, 384};
        std::wstring txt = ss.str();
        DrawTextW(hdc, txt.c_str(), -1, &body, DT_LEFT | DT_WORDBREAK);
    } else if (st->page == 7) {
        RECT card{cx, 84, cx + cw, 310};
        drawRoundedRect(hdc, card, 12, COL_CARD, COL_BORDER);
        SelectObject(hdc, st->fBody); SetTextColor(hdc, COL_TEXT);
        std::wstring finTxt = st->cfg.uninstall
            ? L"HEXAL " HEXAL_VERSION_WIDE L" a été désinstallé proprement de votre système.\n\n"
              L"L'entrée PATH créée par HEXAL a été retirée et vos projets personnels ont été intégralement conservés."
            : L"Félicitations ! HEXAL " HEXAL_VERSION_WIDE L" est installé et configuré.\n\n"
              L"IMPORTANT — OUVREZ UN NOUVEAU TERMINAL :\n"
              L"Les fenêtres PowerShell déjà ouvertes conservent leur ancien PATH. "
              L"Ouvrez un nouveau terminal Windows normal (sans administrateur), puis tapez :\n\n"
              L"    hexal version\n"
              L"    hexal nouveau MonProjet\n"
              L"    hexal diagnostic";
        RECT body{cx + 22, 106, cx + cw - 22, 298};
        DrawTextW(hdc, finTxt.c_str(), -1, &body, DT_LEFT | DT_WORDBREAK);
    }
}

LRESULT CALLBACK SetupWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<WizardState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            st = static_cast<WizardState*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));
            enableDwmDarkRounded(hwnd);

            st->brBg    = CreateSolidBrush(COL_BG);
            st->brCard  = CreateSolidBrush(COL_CARD);
            st->brInput = CreateSolidBrush(COL_INPUT_BG);
            st->fTitle  = CreateFontW(-24, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            st->fSub    = CreateFontW(-15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            st->fBody   = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            st->fBold   = CreateFontW(-14, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            st->fSmall  = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            st->fMono   = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH, L"Consolas");

            // Detect existing installation
            if (readRegString(HKEY_CURRENT_USER, UNINSTALL_REG_SUBKEY, L"InstallLocation", st->existingPath)) {
                st->existingDetected = true;
                readRegString(HKEY_CURRENT_USER, UNINSTALL_REG_SUBKEY, L"DisplayVersion", st->existingVer);
            } else if (readRegString(HKEY_LOCAL_MACHINE, UNINSTALL_REG_SUBKEY, L"InstallLocation", st->existingPath)) {
                st->existingDetected = true;
                readRegString(HKEY_LOCAL_MACHINE, UNINSTALL_REG_SUBKEY, L"DisplayVersion", st->existingVer);
            }

            auto mk = [&](const wchar_t* cls, const wchar_t* txt, DWORD style, int x, int y, int w, int h, int id, HFONT f = nullptr) {
                HWND hw = CreateWindowExW(0, cls, txt, WS_CHILD | style, x, y, w, h, hwnd,
                                          reinterpret_cast<HMENU>(static_cast<intptr_t>(id)), nullptr, nullptr);
                SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(f ? f : st->fBody), TRUE);
                return hw;
            };

            const int cx = 260;
            // Footer navigation buttons (owner-drawn rounded!)
            st->hBtnBack   = mk(L"BUTTON", L"<  Précédent", WS_VISIBLE | BS_OWNERDRAW, 260, 444, 126, 36, IDC_BTN_BACK, st->fBold);
            st->hBtnNext   = mk(L"BUTTON", L"Suivant  >", WS_VISIBLE | BS_OWNERDRAW, 566, 444, 162, 36, IDC_BTN_NEXT, st->fBold);
            st->hBtnCancel = mk(L"BUTTON", L"Annuler", WS_VISIBLE | BS_OWNERDRAW, 740, 444, 102, 36, IDC_BTN_CANCEL, st->fBody);

            // Page 0 maintenance buttons
            st->hBtnRepair = mk(L"BUTTON", L"Réparer", BS_OWNERDRAW, cx + 18, 344, 124, 30, IDC_BTN_MAINT_REPAIR, st->fBold);
            st->hBtnUninst = mk(L"BUTTON", L"Désinstaller", BS_OWNERDRAW, cx + 154, 344, 134, 30, IDC_BTN_MAINT_UNINST, st->fBody);

            // Page 2 scope radios
            st->hRadUser   = mk(L"BUTTON", L"Installation utilisateur (recommandée — sans droits administrateur)", BS_AUTORADIOBUTTON | WS_GROUP, cx + 20, 102, 530, 26, IDC_RAD_USER, st->fBold);
            st->hRadSystem = mk(L"BUTTON", L"Installation système (tous les utilisateurs — droits administrateur requis)", BS_AUTORADIOBUTTON, cx + 20, 250, 530, 26, IDC_RAD_SYSTEM, st->fBold);
            SendMessageW(st->hRadUser, BM_SETCHECK, BST_CHECKED, 0);

            // Page 3 folder picker
            st->hEditDir   = mk(L"EDIT", st->cfg.installDir.wstring().c_str(), WS_BORDER | ES_AUTOHSCROLL, cx + 20, 144, 420, 30, IDC_EDIT_DIR, st->fBody);
            st->hBtnBrowse = mk(L"BUTTON", L"Parcourir...", BS_OWNERDRAW, cx + 450, 143, 104, 32, IDC_BTN_BROWSE, st->fBold);

            // Page 4 component checkboxes
            st->hChkCore     = mk(L"BUTTON", L"Compilateur natif HEXAL " HEXAL_VERSION_WIDE L", Runtime, Bibliothèque standard & CLI (requis)", BS_AUTOCHECKBOX | WS_DISABLED, cx + 20, 94, 540, 24, IDC_CHK_CORE, st->fBold);
            st->hChkQt       = mk(L"BUTTON", L"Extensions graphiques Qt 6 (Widgets, Qt Quick/QML, SQLite, Images)", BS_AUTOCHECKBOX, cx + 20, 128, 540, 24, IDC_CHK_QT);
            st->hChk3D       = mk(L"BUTTON", L"Moteur graphique 3D OpenGL modulaire (hexal_3d.dll)", BS_AUTOCHECKBOX, cx + 20, 160, 540, 24, IDC_CHK_3D);
            st->hChkDocs     = mk(L"BUTTON", L"Documentation complète (FR/EN) + HEXAL_AI_CONTEXT.md + AGENTS.md", BS_AUTOCHECKBOX, cx + 20, 192, 540, 24, IDC_CHK_DOCS);
            st->hChkExamples = mk(L"BUTTON", L"Exemples, 35 tutoriels et applications de démonstration", BS_AUTOCHECKBOX, cx + 20, 224, 540, 24, IDC_CHK_EXAMPLES);
            st->hChkVsCode   = mk(L"BUTTON", L"Extension Visual Studio Code officielle (hexal-language-" HEXAL_VERSION_WIDE L".vsix)", BS_AUTOCHECKBOX, cx + 20, 256, 540, 24, IDC_CHK_VSCODE);
            st->hChkPath     = mk(L"BUTTON", L"Ajouter HEXAL automatiquement au PATH utilisateur (sans doublon)", BS_AUTOCHECKBOX, cx + 20, 298, 540, 24, IDC_CHK_PATH);
            st->hChkAssoc    = mk(L"BUTTON", L"Associer les fichiers .hex et les projets hexal.toml avec l'icône HEXAL", BS_AUTOCHECKBOX, cx + 20, 330, 540, 24, IDC_CHK_ASSOC);
            st->hChkShortcut = mk(L"BUTTON", L"Créer un raccourci « Terminal HEXAL " HEXAL_VERSION_WIDE L" » dans le Menu Démarrer", BS_AUTOCHECKBOX, cx + 20, 362, 540, 24, IDC_CHK_SHORTCUT);

            for (HWND chk : {st->hChkCore, st->hChkQt, st->hChk3D, st->hChkDocs, st->hChkExamples, st->hChkVsCode, st->hChkPath, st->hChkAssoc, st->hChkShortcut}) {
                SendMessageW(chk, BM_SETCHECK, BST_CHECKED, 0);
            }

            // Page 7 finish checkbox
            st->hChkOpenTerm = mk(L"BUTTON", L"Ouvrir un nouveau terminal PowerShell configuré pour HEXAL " HEXAL_VERSION_WIDE, BS_AUTOCHECKBOX, cx + 20, 332, 520, 26, IDC_CHK_OPEN_TERM);
            SendMessageW(st->hChkOpenTerm, BM_SETCHECK, BST_UNCHECKED, 0);

            updatePageVisibility(hwnd, st);
            return 0;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, COL_TEXT);
            SetBkColor(hdc, COL_CARD);
            return reinterpret_cast<LRESULT>(st->brCard);
        }
        case WM_CTLCOLOREDIT: {
            HDC hdc = reinterpret_cast<HDC>(wParam);
            SetTextColor(hdc, COL_TEXT);
            SetBkColor(hdc, COL_INPUT_BG);
            return reinterpret_cast<LRESULT>(st->brInput);
        }
        case WM_DRAWITEM: {
            auto* dis = reinterpret_cast<DRAWITEMSTRUCT*>(lParam);
            if (!dis || !st) break;
            bool primary = (dis->CtlID == IDC_BTN_NEXT || dis->CtlID == IDC_BTN_BROWSE);
            bool danger = (dis->CtlID == IDC_BTN_MAINT_UNINST);
            bool disabled = (dis->itemState & ODS_DISABLED) != 0;
            bool pressed = (dis->itemState & ODS_SELECTED) != 0;
            COLORREF fill = disabled ? RGB(30, 41, 59)
                          : danger   ? (pressed ? RGB(185, 28, 28) : RGB(220, 38, 38))
                          : primary  ? (pressed ? RGB(67, 56, 202) : COL_ACCENT)
                                     : (pressed ? RGB(51, 65, 85) : COL_CARD);
            COLORREF border = disabled ? COL_BORDER : (primary ? COL_ACCENT_HI : COL_BORDER);
            drawRoundedRect(dis->hDC, dis->rcItem, 10, fill, border);
            wchar_t txt[128]{};
            GetWindowTextW(dis->hwndItem, txt, 128);
            SetBkMode(dis->hDC, TRANSPARENT);
            SetTextColor(dis->hDC, disabled ? COL_MUTED : COL_TEXT);
            SelectObject(dis->hDC, primary ? st->fBold : st->fBody);
            DrawTextW(dis->hDC, txt, -1, &dis->rcItem, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
            return TRUE;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            if (st) paintWizard(hwnd, hdc, st);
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
            if (id == IDC_RAD_USER) {
                st->cfg.systemScope = false;
                st->cfg.installDir = defaultUserInstallDir();
                SetWindowTextW(st->hEditDir, st->cfg.installDir.wstring().c_str());
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (id == IDC_RAD_SYSTEM) {
                st->cfg.systemScope = true;
                st->cfg.installDir = defaultSystemInstallDir();
                SetWindowTextW(st->hEditDir, st->cfg.installDir.wstring().c_str());
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (id == IDC_BTN_BROWSE) {
                BROWSEINFOW bi{};
                bi.hwndOwner = hwnd;
                bi.lpszTitle = L"Choisissez le dossier d'installation de HEXAL " HEXAL_VERSION_WIDE;
                bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
                PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
                if (pidl) {
                    wchar_t pathBuf[MAX_PATH]{};
                    if (SHGetPathFromIDListW(pidl, pathBuf)) {
                        SetWindowTextW(st->hEditDir, (fs::path(pathBuf) / L"HEXAL").wstring().c_str());
                    }
                    CoTaskMemFree(pidl);
                }
            } else if (id == IDC_BTN_MAINT_REPAIR) {
                st->cfg.repair = true;
                st->cfg.uninstall = false;
                if (!st->existingPath.empty()) st->cfg.installDir = fs::path(st->existingPath);
                startBackgroundOperation(hwnd, st);
            } else if (id == IDC_BTN_MAINT_UNINST) {
                if (MessageBoxW(hwnd,
                    L"Voulez-vous désinstaller HEXAL " HEXAL_VERSION_WIDE L" ?\n\nL'entrée PATH créée par HEXAL sera retirée et vos projets personnels seront préservés.",
                    L"HEXAL " HEXAL_VERSION_WIDE L" — Confirmation de désinstallation", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                    st->cfg.uninstall = true;
                    if (!st->existingPath.empty()) st->cfg.installDir = fs::path(st->existingPath);
                    startBackgroundOperation(hwnd, st);
                }
            } else if (id == IDC_BTN_BACK) {
                syncUiToConfig(st);
                if (st->page > 0) { --st->page; updatePageVisibility(hwnd, st); }
            } else if (id == IDC_BTN_NEXT) {
                syncUiToConfig(st);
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
                                            L";' + $env:PATH; hexal version; Write-Host 'HEXAL " HEXAL_VERSION_WIDE L" pret !' -ForegroundColor Cyan\"";
                        ShellExecuteW(nullptr, L"open", L"powershell.exe", args.c_str(), st->cfg.installDir.wstring().c_str(), SW_SHOW);
                    }
                    DestroyWindow(hwnd);
                }
            } else if (id == IDC_BTN_CANCEL) {
                if (!st->isWorking) DestroyWindow(hwnd);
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

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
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
    wc.hbrBackground = CreateSolidBrush(COL_BG);
    wc.lpszClassName = L"Hexal31SetupWizard";
    RegisterClassW(&wc);

    WizardState st;
    st.cfg = cfg;

    int winW = 876, winH = 532;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - winW) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - winH) / 2;
    HWND hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"Installateur HEXAL " HEXAL_VERSION_WIDE L" — Écosystème de développement français",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        sx, sy, winW, winH, nullptr, nullptr, hInst, &st);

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
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    CoUninitialize();
    return 0;
}
