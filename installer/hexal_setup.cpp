// ============================================================================
// HEXAL 3.0.0 — Installateur & Désinstallateur natif Windows (Win32 GUI + CLI)
// Zero external DLL dependencies (/MT). Self-extracting payload support,
// safe PATH management, .hex file association, Start Menu shortcut, upgrade,
// repair & clean uninstall.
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

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

constexpr wchar_t HEXAL_VER_W[] = L"3.0.0";
constexpr wchar_t UNINSTALL_REG_SUBKEY[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\HEXAL";
constexpr char PAYLOAD_MAGIC[8] = {'H','X','3','Z','I','P','0','0'};

// Control IDs for Win32 GUI Wizard
constexpr int IDC_EDIT_DIR = 101;
constexpr int IDC_BTN_BROWSE = 102;
constexpr int IDC_CHK_PATH = 103;
constexpr int IDC_RAD_USER = 104;
constexpr int IDC_RAD_SYSTEM = 105;
constexpr int IDC_CHK_VSCODE = 106;
constexpr int IDC_PROGRESS = 107;
constexpr int IDC_STATUS = 108;
constexpr int IDC_BTN_INSTALL = 109;
constexpr int IDC_BTN_REPAIR = 110;
constexpr int IDC_BTN_UNINSTALL = 111;
constexpr int IDC_BTN_CLOSE = 112;
constexpr int IDC_CHK_ASSOC = 113;
constexpr int IDC_CHK_SHORTCUT = 114;

struct SetupConfig {
    fs::path sourceDir;
    fs::path installDir;
    bool modifyPath = true;
    bool systemScope = false; // false = HKCU (user), true = HKLM (system)
    bool installVsCode = false;
    bool registerAssoc = true;
    bool createShortcut = true;
    bool silent = false;
    bool repair = false;
    bool uninstall = false;
    bool skipRegistry = false; // for isolated sandbox tests if needed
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
        return fs::path(buf) / L"HEXAL";
    }
    return fs::path(L"C:\\HEXAL");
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

// Safely adds `entry` to User or System PATH without duplicates; returns true if added (or already present).
bool addPathEntry(bool systemScope, const std::wstring& entry, bool& wasAdded, std::wstring& err) {
    wasAdded = false;
    HKEY root = systemScope ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
    const wchar_t* subkey = systemScope
        ? L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment"
        : L"Environment";
    std::wstring normTarget = toLowerW(normalizePathEntry(entry));
    std::wstring curPath;
    readRegString(root, subkey, L"Path", curPath);
    auto parts = splitPathList(curPath);
    for (const auto& p : parts) {
        if (toLowerW(normalizePathEntry(p)) == normTarget) {
            return true; // Already present — avoid duplicate!
        }
    }
    parts.push_back(normalizePathEntry(entry));
    std::wstring nextPath = joinPathList(parts);
    if (!writeRegString(root, subkey, L"Path", nextPath, REG_EXPAND_SZ)) {
        err = systemScope
            ? L"Droits administrateur requis pour modifier le PATH système."
            : L"Impossible de mettre à jour la variable PATH utilisateur.";
        return false;
    }
    wasAdded = true;
    broadcastEnvChange();
    return true;
}

// Removes ONLY the exact PATH entry added by HEXAL, preserving every other user entry intact!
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

void saveInstallManifest(const fs::path& dir, bool systemScope, const std::wstring& addedPathEntry, bool addedNow) {
    std::ofstream f(dir / L"hexal_install.ini", std::ios::binary | std::ios::trunc);
    auto wToU8 = [](const std::wstring& w) {
        int sz = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
        std::string s(static_cast<size_t>(sz), '\0');
        if (sz > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), sz, nullptr, nullptr);
        return s;
    };
    f << "version=3.0.0\n";
    f << "scope=" << (systemScope ? "system" : "user") << "\n";
    f << "path_added=" << (addedNow ? "1" : "0") << "\n";
    f << "path_entry=" << wToU8(addedPathEntry) << "\n";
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

bool extractEmbeddedPayload(const fs::path& exePath, uint64_t off, uint64_t sz, const fs::path& dstDir) {
    wchar_t tmpDir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmpDir);
    fs::path tmpZip = fs::path(tmpDir) / L"hexal_3_0_payload.zip";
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
    auto runExtract = [](const std::wstring& cmdLine) -> bool {
        STARTUPINFOW si{}; si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        std::wstring mut = cmdLine;
        if (!CreateProcessW(nullptr, mut.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            return false;
        }
        WaitForSingleObject(pi.hProcess, 180000);
        DWORD code = 1;
        GetExitCodeProcess(pi.hProcess, &code);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return code == 0;
    };
    bool ok = false;
    if (fs::is_regular_file(tarExe, ec)) {
        std::wstring tarCmd = L"\"" + tarExe.wstring() + L"\" -xf \"" + tmpZip.wstring() + L"\" -C \"" + dstDir.wstring() + L"\"";
        ok = runExtract(tarCmd);
    }
    if (!ok) {
        std::wstring ps = fs::is_regular_file(psExe, ec) ? (L"\"" + psExe.wstring() + L"\"") : L"powershell";
        std::wstring cmd = ps + L" -NoProfile -WindowStyle Hidden -Command \"Expand-Archive -Path '" +
                           tmpZip.wstring() + L"' -DestinationPath '" + dstDir.wstring() + L"' -Force\"";
        ok = runExtract(cmd);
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

void registerHexFileAssociation(const fs::path& installDir) {
    std::wstring hexalExe = (installDir / L"hexal.exe").wstring();
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\.hex", L"", L"HEXAL.SourceFile", REG_SZ);
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\.hex", L"Content Type", L"text/plain", REG_SZ);
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile", L"", L"Programme source HEXAL 3.0", REG_SZ);
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile\\DefaultIcon", L"", hexalExe + L",0", REG_SZ);
    writeRegString(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile\\shell\\open\\command", L"",
                   L"\"" + hexalExe + L"\" \"%1\" %*", REG_SZ);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

void unregisterHexFileAssociation() {
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\.hex");
    RegDeleteTreeW(HKEY_CURRENT_USER, L"Software\\Classes\\HEXAL.SourceFile");
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

fs::path getStartMenuFolder() {
    wchar_t buf[MAX_PATH]{};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_PROGRAMS, nullptr, 0, buf))) {
        return fs::path(buf) / L"HEXAL 3.0.0";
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
        psl->SetPath(L"cmd.exe");
        std::wstring args = L"/K \"echo HEXAL 3.0.0 — Tapez hexal diagnostic ou hexal aide & set PATH=" + installDir.wstring() + L";%PATH%\"";
        psl->SetArguments(args.c_str());
        psl->SetWorkingDirectory(installDir.wstring().c_str());
        psl->SetDescription(L"Terminal développeur HEXAL 3.0.0");
        IPersistFile* ppf = nullptr;
        if (SUCCEEDED(psl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&ppf)))) {
            ppf->Save((smDir / L"Terminal HEXAL 3.0.0.lnk").wstring().c_str(), TRUE);
            ppf->Release();
        }
        psl->Release();
    }
}

bool loadInstallManifest(const fs::path& dir, bool& systemScope, std::wstring& pathEntry, bool& pathAdded) {
    std::ifstream f(dir / L"hexal_install.ini", std::ios::binary);
    if (!f) return false;
    auto u8ToW = [](const std::string& s) {
        int sz = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
        std::wstring w(static_cast<size_t>(sz), L'\0');
        if (sz > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), sz);
        return w;
    };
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

fs::path findSourceDir() {
    fs::path selfDir = getSelfExePath().parent_path();
    std::error_code ec;
    if (fs::is_regular_file(selfDir / L"hexal.exe", ec)) return selfDir;
    if (fs::is_regular_file(selfDir.parent_path().parent_path() / L"hexal.exe", ec))
        return selfDir.parent_path().parent_path();
    if (fs::is_regular_file(fs::current_path() / L"hexal.exe", ec)) return fs::current_path();
    return selfDir;
}

bool runCommandHidden(const std::wstring& cmdLine) {
    STARTUPINFOW si{}; si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::wstring mut = cmdLine;
    if (!CreateProcessW(nullptr, mut.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    WaitForSingleObject(pi.hProcess, 30000);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code == 0;
}

bool performInstall(const SetupConfig& cfg, std::wstring& report, HWND hProg = nullptr, HWND hStat = nullptr) {
    auto step = [&](int pct, const wchar_t* msg) {
        if (hProg) SendMessageW(hProg, PBM_SETPOS, static_cast<WPARAM>(pct), 0);
        if (hStat) SetWindowTextW(hStat, msg);
    };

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

    step(10, L"Création du dossier d'installation...");
    fs::create_directories(dst, ec);
    if (ec) {
        report = L"Impossible de créer le dossier d'installation : " + dst.wstring();
        return false;
    }

    if (hasEmbedded) {
        step(30, L"Extraction autonome de HEXAL 3.0.0 (compilateur, Qt 6, moteur 3D, documentation)...");
        if (!extractEmbeddedPayload(selfExe, payOff, paySz, dst) || !fs::is_regular_file(dst / L"hexal.exe", ec)) {
            report = L"Échec de l'extraction de la charge embarquée HEXAL 3.0.0.";
            return false;
        }
    } else {
        step(25, L"Installation du compilateur natif hexal.exe, Qt 6 et moteur 3D...");
        fs::copy_file(src / L"hexal.exe", dst / L"hexal.exe", fs::copy_options::overwrite_existing, ec);
        if (ec) { report = L"Échec de copie de hexal.exe."; return false; }

        if (fs::is_regular_file(src / L"hexal_qt6.dll", ec)) {
            fs::copy_file(src / L"hexal_qt6.dll", dst / L"hexal_qt6.dll", fs::copy_options::overwrite_existing, ec);
        }
        if (fs::is_regular_file(src / L"hexal_3d.dll", ec)) {
            fs::copy_file(src / L"hexal_3d.dll", dst / L"hexal_3d.dll", fs::copy_options::overwrite_existing, ec);
        }
        if (fs::is_directory(src / L"qt", ec)) {
            step(45, L"Copie des bibliothèques Qt 6 & OpenGL embarquées...");
            copyDirSafe(src / L"qt", dst / L"qt");
        }

        step(60, L"Installation des exemples, applications, benchmarks et documentation...");
        for (const wchar_t* sub : { L"exemples", L"applications", L"benchmarks", L"docs", L"vscode-hexal" }) {
            if (fs::is_directory(src / sub, ec)) {
                copyDirSafe(src / sub, dst / sub);
            }
        }
        for (const wchar_t* docf : { L"README.md", L"INSTALLATION.md", L"CHANGELOG.md", L"MIGRATION_2_VERS_3.md", L"VERSION" }) {
            if (fs::is_regular_file(src / docf, ec)) {
                fs::copy_file(src / docf, dst / docf, fs::copy_options::overwrite_existing, ec);
            }
        }
    }

    // Install lightweight uninstaller stub
    step(72, L"Création du désinstallateur...");
    fs::path uninstExe = dst / L"desinstaller.exe";
    if (toLowerW(selfExe.wstring()) != toLowerW(uninstExe.wstring())) {
        copyUninstallerStub(selfExe, uninstExe);
    }

    // Preserve previous path_added status during repair so we never lose track of what HEXAL added
    bool prevScope = cfg.systemScope;
    std::wstring prevEntry;
    bool prevAdded = false;
    bool hadManifest = loadInstallManifest(dst, prevScope, prevEntry, prevAdded);

    bool addedNow = prevAdded;
    std::wstring recordedEntry = hadManifest ? prevEntry : L"";
    if (cfg.modifyPath && !cfg.skipRegistry) {
        step(82, L"Configuration automatique de la variable PATH...");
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

    saveInstallManifest(dst, cfg.systemScope, recordedEntry, addedNow);

    // Register in Windows Apps & Features, .hex file association & Start Menu shortcut
    if (!cfg.skipRegistry) {
        step(88, L"Enregistrement dans Windows (.hex, Applications installées)...");
        HKEY regRoot = cfg.systemScope ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
        writeRegString(regRoot, UNINSTALL_REG_SUBKEY, L"DisplayName", L"HEXAL 3.0.0 — The Intelligent Native Development Ecosystem");
        writeRegString(regRoot, UNINSTALL_REG_SUBKEY, L"DisplayVersion", HEXAL_VER_W);
        writeRegString(regRoot, UNINSTALL_REG_SUBKEY, L"Publisher", L"HEXAL Project");
        writeRegString(regRoot, UNINSTALL_REG_SUBKEY, L"InstallLocation", dst.wstring());
        writeRegString(regRoot, UNINSTALL_REG_SUBKEY, L"UninstallString", L"\"" + uninstExe.wstring() + L"\" --desinstaller");
        writeRegString(regRoot, UNINSTALL_REG_SUBKEY, L"DisplayIcon", (dst / L"hexal.exe").wstring());
        if (cfg.registerAssoc) registerHexFileAssociation(dst);
        if (cfg.createShortcut) createStartMenuShortcut(dst);
    }

    if (cfg.installVsCode) {
        fs::path vsix = dst / L"vscode-hexal" / L"hexal-language-3.0.0.vsix";
        if (!fs::is_regular_file(vsix, ec)) vsix = dst / L"vscode-hexal" / L"hexal-language-2.0.0.vsix";
        if (fs::is_regular_file(vsix, ec)) {
            step(94, L"Installation de l'extension Visual Studio Code...");
            runCommandHidden(L"cmd.exe /c code --install-extension \"" + vsix.wstring() + L"\" --force");
        }
    }

    step(100, L"HEXAL 3.0.0 a été installé avec succès !");
    report = L"HEXAL 3.0.0 installé dans : " + dst.wstring();
    return true;
}

bool performUninstall(const SetupConfig& cfg, std::wstring& report, HWND hProg = nullptr, HWND hStat = nullptr) {
    auto step = [&](int pct, const wchar_t* msg) {
        if (hProg) SendMessageW(hProg, PBM_SETPOS, static_cast<WPARAM>(pct), 0);
        if (hStat) SetWindowTextW(hStat, msg);
    };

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

    step(25, L"Nettoyage de l'entrée PATH créée par HEXAL...");
    if (pathAdded && !pathEntry.empty() && !cfg.skipRegistry) {
        removePathEntry(systemScope, pathEntry);
    }

    if (!cfg.skipRegistry) {
        step(50, L"Suppression des clés de registre HEXAL...");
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

    step(75, L"Suppression des fichiers HEXAL...");
    fs::path selfExe = getSelfExePath();
    std::wstring selfNorm = toLowerW(normalizePathEntry(selfExe.wstring()));
    std::error_code ec;

    bool selfInsideDst = (toLowerW(normalizePathEntry(selfExe.parent_path().wstring())) == toLowerW(normalizePathEntry(dst.wstring())));
    if (fs::is_directory(dst, ec)) {
        for (const auto& e : fs::directory_iterator(dst, ec)) {
            if (toLowerW(normalizePathEntry(e.path().wstring())) == selfNorm) continue;
            fs::remove_all(e.path(), ec);
        }
        if (!selfInsideDst) {
            fs::remove_all(dst, ec);
        } else {
            // Schedule self-cleanup after exit
            std::wstring cmd = L"cmd.exe /c ping 127.0.0.1 -n 2 >nul & rmdir /s /q \"" + dst.wstring() + L"\"";
            STARTUPINFOW si{}; si.cb = sizeof(si);
            PROCESS_INFORMATION pi{};
            if (CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
                CloseHandle(pi.hThread);
                CloseHandle(pi.hProcess);
            }
        }
    }

    step(100, L"HEXAL 3.0.0 a été désinstallé proprement.");
    report = L"HEXAL 3.0.0 désinstallé depuis : " + dst.wstring();
    return true;
}

// ============================================================================
// Native Win32 GUI Wizard
// ============================================================================

struct GuiState {
    HFONT hFont = nullptr;
    HFONT hTitleFont = nullptr;
    HWND hEditDir = nullptr;
    HWND hChkPath = nullptr;
    HWND hRadUser = nullptr;
    HWND hRadSys = nullptr;
    HWND hChkVsCode = nullptr;
    HWND hProg = nullptr;
    HWND hStatus = nullptr;
    SetupConfig cfg;
};

LRESULT CALLBACK SetupWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<GuiState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
            st = static_cast<GuiState*>(cs->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(st));

            st->hFont = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
            st->hTitleFont = CreateFontW(-22, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                         OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

            auto mk = [&](const wchar_t* cls, const wchar_t* txt, DWORD style, int x, int y, int w, int h, int id = 0, HFONT f = nullptr) {
                HWND hw = CreateWindowExW(0, cls, txt, WS_CHILD | WS_VISIBLE | style, x, y, w, h, hwnd,
                                          reinterpret_cast<HMENU>(static_cast<intptr_t>(id)), nullptr, nullptr);
                SendMessageW(hw, WM_SETFONT, reinterpret_cast<WPARAM>(f ? f : st->hFont), TRUE);
                return hw;
            };

            mk(L"STATIC", L"Installateur HEXAL 3.0.0", SS_LEFT, 24, 18, 420, 32, 0, st->hTitleFont);
            mk(L"STATIC", L"Écosystème natif x86-64 autonome + Qt 6 + 3D OpenGL + AI/MCP + LSP/DAP", SS_LEFT, 24, 50, 540, 22);

            mk(L"STATIC", L"Dossier d'installation :", SS_LEFT, 24, 88, 220, 20);
            st->hEditDir = mk(L"EDIT", st->cfg.installDir.wstring().c_str(), WS_BORDER | ES_AUTOHSCROLL, 24, 110, 420, 26, IDC_EDIT_DIR);
            mk(L"BUTTON", L"Parcourir...", BS_PUSHBUTTON, 454, 109, 96, 28, IDC_BTN_BROWSE);

            st->hChkPath = mk(L"BUTTON", L"Ajouter HEXAL automatiquement au PATH (sans doublon)", BS_AUTOCHECKBOX, 24, 152, 460, 22, IDC_CHK_PATH);
            SendMessageW(st->hChkPath, BM_SETCHECK, BST_CHECKED, 0);

            st->hRadUser = mk(L"BUTTON", L"Utilisateur courant (recommandé, sans droits admin)", BS_AUTORADIOBUTTON | WS_GROUP, 44, 178, 440, 22, IDC_RAD_USER);
            st->hRadSys  = mk(L"BUTTON", L"Système entier (tous les utilisateurs, admin requis)", BS_AUTORADIOBUTTON, 44, 202, 440, 22, IDC_RAD_SYSTEM);
            SendMessageW(st->hRadUser, BM_SETCHECK, BST_CHECKED, 0);

            st->hChkVsCode = mk(L"BUTTON", L"Installer l'extension HEXAL 3.0 dans Visual Studio Code + associer .hex", BS_AUTOCHECKBOX, 24, 236, 510, 22, IDC_CHK_VSCODE);
            SendMessageW(st->hChkVsCode, BM_SETCHECK, BST_CHECKED, 0);

            st->hProg = CreateWindowExW(0, PROGRESS_CLASSW, nullptr, WS_CHILD | WS_VISIBLE | PBS_SMOOTH,
                                        24, 276, 526, 20, hwnd, reinterpret_cast<HMENU>(static_cast<intptr_t>(IDC_PROGRESS)), nullptr, nullptr);
            SendMessageW(st->hProg, PBM_SETRANGE, 0, MAKELPARAM(0, 100));

            std::wstring initStatus = L"Prêt à installer HEXAL 3.0.0.";
            std::wstring prevLoc, prevVer;
            if (readRegString(HKEY_CURRENT_USER, UNINSTALL_REG_SUBKEY, L"InstallLocation", prevLoc) ||
                readRegString(HKEY_LOCAL_MACHINE, UNINSTALL_REG_SUBKEY, L"InstallLocation", prevLoc)) {
                readRegString(HKEY_CURRENT_USER, UNINSTALL_REG_SUBKEY, L"DisplayVersion", prevVer);
                initStatus = L"Mise à jour / réparation détectée (" + (prevVer.empty() ? L"existante" : prevVer) + L") : " + prevLoc;
                SetWindowTextW(st->hEditDir, prevLoc.c_str());
            }
            st->hStatus = mk(L"STATIC", initStatus.c_str(), SS_LEFT, 24, 304, 526, 24, IDC_STATUS);

            mk(L"BUTTON", L"Installer", BS_DEFPUSHBUTTON, 24, 342, 120, 34, IDC_BTN_INSTALL);
            mk(L"BUTTON", L"Réparer", BS_PUSHBUTTON, 154, 342, 110, 34, IDC_BTN_REPAIR);
            mk(L"BUTTON", L"Désinstaller", BS_PUSHBUTTON, 274, 342, 120, 34, IDC_BTN_UNINSTALL);
            mk(L"BUTTON", L"Fermer", BS_PUSHBUTTON, 440, 342, 110, 34, IDC_BTN_CLOSE);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wParam);
            if (!st) break;
            auto syncUiToCfg = [&]() {
                wchar_t dirBuf[MAX_PATH]{};
                GetWindowTextW(st->hEditDir, dirBuf, MAX_PATH);
                st->cfg.installDir = fs::path(dirBuf);
                st->cfg.modifyPath = (SendMessageW(st->hChkPath, BM_GETCHECK, 0, 0) == BST_CHECKED);
                st->cfg.systemScope = (SendMessageW(st->hRadSys, BM_GETCHECK, 0, 0) == BST_CHECKED);
                st->cfg.installVsCode = (SendMessageW(st->hChkVsCode, BM_GETCHECK, 0, 0) == BST_CHECKED);
            };
            if (id == IDC_BTN_BROWSE) {
                BROWSEINFOW bi{};
                bi.hwndOwner = hwnd;
                bi.lpszTitle = L"Choisissez le dossier d'installation de HEXAL 2.0.0";
                bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
                PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
                if (pidl) {
                    wchar_t pathBuf[MAX_PATH]{};
                    if (SHGetPathFromIDListW(pidl, pathBuf)) {
                        SetWindowTextW(st->hEditDir, (fs::path(pathBuf) / L"HEXAL").wstring().c_str());
                    }
                    CoTaskMemFree(pidl);
                }
            } else if (id == IDC_BTN_INSTALL || id == IDC_BTN_REPAIR) {
                syncUiToCfg();
                st->cfg.repair = (id == IDC_BTN_REPAIR);
                std::wstring rep;
                if (performInstall(st->cfg, rep, st->hProg, st->hStatus)) {
                    MessageBoxW(hwnd, rep.c_str(), L"HEXAL 2.0.0 — Installation réussie", MB_OK | MB_ICONINFORMATION);
                } else {
                    MessageBoxW(hwnd, rep.c_str(), L"HEXAL 2.0.0 — Erreur", MB_OK | MB_ICONERROR);
                }
            } else if (id == IDC_BTN_UNINSTALL) {
                syncUiToCfg();
                if (MessageBoxW(hwnd, L"Voulez-vous désinstaller HEXAL 2.0.0 et retirer son entrée PATH ?",
                                L"Confirmation de désinstallation", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                    std::wstring rep;
                    if (performUninstall(st->cfg, rep, st->hProg, st->hStatus)) {
                        MessageBoxW(hwnd, rep.c_str(), L"HEXAL 2.0.0 — Désinstallation réussie", MB_OK | MB_ICONINFORMATION);
                    } else {
                        MessageBoxW(hwnd, rep.c_str(), L"HEXAL 2.0.0 — Erreur", MB_OK | MB_ICONERROR);
                    }
                }
            } else if (id == IDC_BTN_CLOSE) {
                DestroyWindow(hwnd);
            }
            return 0;
        }
        case WM_DESTROY:
            if (st) {
                if (st->hFont) DeleteObject(st->hFont);
                if (st->hTitleFont) DeleteObject(st->hTitleFont);
            }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_PROGRESS_CLASS };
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
        else if (a == L"--vscode") cfg.installVsCode = true;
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

    if (cfg.uninstall) {
        if (MessageBoxW(nullptr, L"Désinstaller HEXAL 2.0.0 et nettoyer son entrée PATH ?",
                        L"Désinstallateur HEXAL 2.0.0", MB_YESNO | MB_ICONQUESTION) == IDYES) {
            std::wstring rep;
            bool ok = performUninstall(cfg, rep);
            MessageBoxW(nullptr, rep.c_str(), L"Désinstallateur HEXAL 2.0.0",
                        MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
            CoUninitialize();
            return ok ? 0 : 1;
        }
        CoUninitialize();
        return 0;
    }

    GuiState state;
    state.cfg = cfg;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = SetupWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.lpszClassName = L"HexalSetup300Wnd";
    RegisterClassExW(&wc);

    int winW = 590, winH = 435;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - winW) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - winH) / 2;
    HWND hwnd = CreateWindowExW(0, wc.lpszClassName, L"Installation de HEXAL 3.0.0",
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                                sx, sy, winW, winH, nullptr, nullptr, hInst, &state);
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG m{};
    while (GetMessageW(&m, nullptr, 0, 0) > 0) {
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    CoUninitialize();
    return 0;
}
