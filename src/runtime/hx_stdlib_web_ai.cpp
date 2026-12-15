#include "runtime/hx_internal.hpp"
#include "common/hx_version.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <iostream>
#include <mutex>
#include <sstream>
#include <unordered_map>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

void add_fn(HxObject* mod, const std::string& name,
            std::function<void(HxRuntimeAPI*, const HxVal*, int64_t, HxVal*)> fn) {
    mod->fields[name] = hx_native_fn_new(mod->class_name + "." + name, std::move(fn));
    mod->field_order.push_back(name);
}

void dict_put(HxDict* d, const char* k, HxVal v) {
    HxVal kv = hx_str_new(k);
    hx_dict_set(d, kv, v);
    hx_release_val(kv);
    hx_release_val(v);
}

std::string urlEncode(const std::string& s) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : s) {
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[(c >> 4) & 0xF]);
            out.push_back(hex[c & 0xF]);
        }
    }
    return out;
}

std::string urlDecode(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '+') {
            out.push_back(' ');
        } else if (s[i] == '%' && i + 2 < s.size()) {
            auto hexv = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
                if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
                return -1;
            };
            int h1 = hexv(s[i + 1]), h2 = hexv(s[i + 2]);
            if (h1 >= 0 && h2 >= 0) {
                out.push_back(static_cast<char>((h1 << 4) | h2));
                i += 2;
                continue;
            }
            out.push_back(s[i]);
        } else {
            out.push_back(s[i]);
        }
    }
    return out;
}

// RFC 4648 Base64URL (without '=' padding) for JWT & PKCE S256
std::string base64UrlEncode(const uint8_t* data, size_t len) {
    static const char* tbl = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    out.reserve((len * 4 + 2) / 3);
    size_t i = 0;
    while (i + 2 < len) {
        uint32_t v = (static_cast<uint32_t>(data[i]) << 16) |
                     (static_cast<uint32_t>(data[i + 1]) << 8) |
                     static_cast<uint32_t>(data[i + 2]);
        out.push_back(tbl[(v >> 18) & 63]);
        out.push_back(tbl[(v >> 12) & 63]);
        out.push_back(tbl[(v >> 6) & 63]);
        out.push_back(tbl[v & 63]);
        i += 3;
    }
    if (i < len) {
        uint32_t v = static_cast<uint32_t>(data[i]) << 16;
        if (i + 1 < len) v |= static_cast<uint32_t>(data[i + 1]) << 8;
        out.push_back(tbl[(v >> 18) & 63]);
        out.push_back(tbl[(v >> 12) & 63]);
        if (i + 1 < len) out.push_back(tbl[(v >> 6) & 63]);
    }
    return out;
}

bool base64UrlDecode(const std::string& in, std::string& out) {
    out.clear();
    auto valOf = [](unsigned char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return 26 + (c - 'a');
        if (c >= '0' && c <= '9') return 52 + (c - '0');
        if (c == '-' || c == '+') return 62;
        if (c == '_' || c == '/') return 63;
        return -1;
    };
    uint32_t buf = 0;
    int bits = 0;
    for (unsigned char c : in) {
        if (c == '=' || std::isspace(c)) continue;
        int v = valOf(c);
        if (v < 0) return false;
        buf = (buf << 6) | static_cast<uint32_t>(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<char>((buf >> bits) & 0xFF));
        }
    }
    return true;
}

bool constantTimeEquals(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0;
}

void ensureSocketsWeb() {
#ifdef _WIN32
    static bool init = false;
    static std::mutex mtx;
    std::lock_guard<std::mutex> lk(mtx);
    if (!init) { WSADATA wsa{}; WSAStartup(MAKEWORD(2, 2), &wsa); init = true; }
#endif
}

void closeSockWeb(intptr_t s) {
    if (s == -1) return;
#ifdef _WIN32
    closesocket(static_cast<SOCKET>(s));
#else
    close(static_cast<int>(s));
#endif
}

// ============================================================================
// Module: `serveur` — Real REST API Framework (Routes, Params, Middlewares, JSON)
// ============================================================================

struct RestRoute {
    std::string method; // "GET", "POST", ... or "*"
    std::string pattern;
    std::vector<std::string> segments;
    HxVal handler = hx_nul();
};

struct HxRestApp {
    std::vector<RestRoute> routes;
    std::vector<HxVal> middlewares;
    HxVal errorHandler = hx_nul();
    intptr_t listenSock = -1;
    int port = 0;
    bool open = false;
    bool logRequests = false;

    ~HxRestApp() {
        if (open && listenSock != -1) { closeSockWeb(listenSock); listenSock = -1; open = false; }
        for (auto& r : routes) hx_release_val(r.handler);
        for (auto& mw : middlewares) hx_release_val(mw);
        hx_release_val(errorHandler);
    }
};

std::atomic<bool> g_restStopSignal{false};
std::mutex g_activeRestMtx;
std::vector<HxRestApp*> g_activeRestApps;

void stopAllActiveRestApps() {
    g_restStopSignal.store(true);
    std::lock_guard<std::mutex> lk(g_activeRestMtx);
    for (auto* app : g_activeRestApps) {
        if (app && app->open && app->listenSock != -1) {
            intptr_t s = app->listenSock;
            app->open = false;
            app->listenSock = -1;
            closeSockWeb(s);
        }
    }
}

#ifdef _WIN32
BOOL WINAPI hexalHttpCtrlHandler(DWORD ctrlType) {
    if (ctrlType == CTRL_C_EVENT || ctrlType == CTRL_BREAK_EVENT || ctrlType == CTRL_CLOSE_EVENT) {
        stopAllActiveRestApps();
        return TRUE;
    }
    return FALSE;
}
#else
void hexalHttpPosixSignal(int) {
    g_restStopSignal.store(true);
}
#endif

void installHttpStopHandlers() {
    static bool installed = false;
    if (installed) return;
    installed = true;
#ifdef _WIN32
    SetConsoleCtrlHandler(hexalHttpCtrlHandler, TRUE);
#else
    struct sigaction sa{};
    sa.sa_handler = hexalHttpPosixSignal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0; // no SA_RESTART so select/accept wake immediately
    sigaction(SIGINT, &sa, nullptr);
    sigaction(SIGTERM, &sa, nullptr);
    signal(SIGPIPE, SIG_IGN);
#endif
}

struct ActiveRestGuard {
    HxRestApp* app;
    explicit ActiveRestGuard(HxRestApp* a) : app(a) {
        std::lock_guard<std::mutex> lk(g_activeRestMtx);
        g_activeRestApps.push_back(a);
    }
    ~ActiveRestGuard() {
        std::lock_guard<std::mutex> lk(g_activeRestMtx);
        g_activeRestApps.erase(std::remove(g_activeRestApps.begin(), g_activeRestApps.end(), app), g_activeRestApps.end());
    }
};

std::vector<std::string> splitPathSegs(const std::string& p) {
    std::vector<std::string> segs;
    size_t i = 0;
    while (i < p.size()) {
        while (i < p.size() && p[i] == '/') ++i;
        if (i >= p.size()) break;
        size_t j = p.find('/', i);
        if (j == std::string::npos) { segs.push_back(p.substr(i)); break; }
        segs.push_back(p.substr(i, j - i));
        i = j + 1;
    }
    return segs;
}

bool matchRoute(const RestRoute& r, const std::string& method, const std::vector<std::string>& reqSegs,
                std::unordered_map<std::string, std::string>& outParams) {
    if (r.method != "*" && r.method != method) return false;
    if (r.segments.size() != reqSegs.size()) return false;
    outParams.clear();
    for (size_t i = 0; i < r.segments.size(); ++i) {
        const auto& seg = r.segments[i];
        if (!seg.empty() && seg[0] == ':') {
            outParams[seg.substr(1)] = urlDecode(reqSegs[i]);
        } else if (seg != reqSegs[i]) {
            return false;
        }
    }
    return true;
}

bool bindRestSocket(HxRuntimeAPI* rt, HxRestApp* app, int requestedPort) {
    if (app->open && app->listenSock != -1) return true;
    ensureSocketsWeb();
#ifdef _WIN32
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) { hx_raise(rt, "ErreurReseau", "Impossible de créer le socket HTTP."); return false; }
    int excl = 1;
    setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&excl), sizeof(excl));
#else
    int s = socket(AF_INET, SOCK_STREAM, 0);
    if (s < 0) { hx_raise(rt, "ErreurReseau", "Impossible de créer le socket HTTP."); return false; }
    int opt = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));
#endif
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(static_cast<uint16_t>(requestedPort));
    if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(s, 32) != 0) {
#ifdef _WIN32
        int errCode = WSAGetLastError();
        bool inUse = (errCode == WSAEADDRINUSE || errCode == WSAEACCES);
#else
        int errCode = errno;
        bool inUse = (errCode == EADDRINUSE);
#endif
        closeSockWeb(static_cast<intptr_t>(s));
        if (inUse) {
            hx_raise(rt, "ErreurReseau",
                     "Le port " + std::to_string(requestedPort) +
                     " est déjà utilisé par un autre programme. Choisissez un autre port (ex: --port 8081 ou port = 0 pour un port automatique).");
        } else {
            hx_raise(rt, "ErreurReseau",
                     "Impossible d'écouter sur le port " + std::to_string(requestedPort) +
                     " (code système " + std::to_string(errCode) + ").");
        }
        return false;
    }
    socklen_t len = sizeof(addr);
    if (getsockname(s, reinterpret_cast<sockaddr*>(&addr), &len) == 0) {
        app->port = ntohs(addr.sin_port);
    } else {
        app->port = requestedPort;
    }
    app->listenSock = static_cast<intptr_t>(s);
    app->open = true;
    return true;
}

bool serveOneRestRequest(HxRuntimeAPI* rt, HxRestApp* app, bool pollForSignals = false) {
    if (!app->open || app->listenSock == -1) return false;
    if (pollForSignals) {
        while (app->open && app->listenSock != -1 && !g_restStopSignal.load()) {
            fd_set rfds;
            FD_ZERO(&rfds);
#ifdef _WIN32
            SOCKET ls = static_cast<SOCKET>(app->listenSock);
            FD_SET(ls, &rfds);
            timeval tv{0, 200000};
            int sel = select(0, &rfds, nullptr, nullptr, &tv);
#else
            int ls = static_cast<int>(app->listenSock);
            FD_SET(ls, &rfds);
            timeval tv{0, 200000};
            int sel = select(ls + 1, &rfds, nullptr, nullptr, &tv);
#endif
            if (g_restStopSignal.load() || !app->open) return false;
            if (sel > 0) break;
            if (sel < 0) {
#ifndef _WIN32
                if (errno == EINTR) continue;
#endif
                return false;
            }
        }
        if (g_restStopSignal.load() || !app->open || app->listenSock == -1) return false;
    }
    sockaddr_in cli{};
    socklen_t cliLen = sizeof(cli);
#ifdef _WIN32
    SOCKET cfd = accept(static_cast<SOCKET>(app->listenSock), reinterpret_cast<sockaddr*>(&cli), &cliLen);
    if (cfd == INVALID_SOCKET) return false;
#else
    int cfd = accept(static_cast<int>(app->listenSock), reinterpret_cast<sockaddr*>(&cli), &cliLen);
    if (cfd < 0) return false;
#endif
    auto reqStart = std::chrono::steady_clock::now();

    std::string raw;
    char buf[4096];
    size_t headerEnd = std::string::npos;
    size_t contentLen = 0;
    while (true) {
        int r = recv(cfd, buf, sizeof(buf), 0);
        if (r <= 0) break;
        raw.append(buf, static_cast<size_t>(r));
        if (headerEnd == std::string::npos) {
            headerEnd = raw.find("\r\n\r\n");
            if (headerEnd != std::string::npos) {
                std::string low = hexal::utf8ToLower(raw.substr(0, headerEnd));
                size_t clPos = low.find("content-length:");
                if (clPos != std::string::npos) {
                    size_t endL = low.find("\r\n", clPos);
                    try { contentLen = std::stoull(low.substr(clPos + 15, endL - (clPos + 15))); } catch (...) {}
                }
            }
        }
        if (headerEnd != std::string::npos && raw.size() >= headerEnd + 4 + contentLen) break;
    }

    std::string method = "GET", fullPath = "/", reqBody;
    auto* reqHeaders = new HxDict();
    if (headerEnd != std::string::npos) {
        std::istringstream iss(raw.substr(0, headerEnd));
        std::string reqLine;
        std::getline(iss, reqLine);
        if (!reqLine.empty() && reqLine.back() == '\r') reqLine.pop_back();
        { std::istringstream rl(reqLine); rl >> method >> fullPath; }
        std::string line;
        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            size_t col = line.find(':');
            if (col != std::string::npos) {
                std::string k = line.substr(0, col);
                std::string v = line.substr(col + 1);
                while (!v.empty() && v.front() == ' ') v.erase(v.begin());
                dict_put(reqHeaders, k.c_str(), hx_str_new(v));
                std::string klow = hexal::utf8ToLower(k);
                if (klow != k) dict_put(reqHeaders, klow.c_str(), hx_str_new(v));
            }
        }
        reqBody = raw.substr(headerEnd + 4, contentLen);
    }

    std::string path = fullPath, queryStr;
    size_t qpos = fullPath.find('?');
    if (qpos != std::string::npos) { path = fullPath.substr(0, qpos); queryStr = fullPath.substr(qpos + 1); }

    auto* queryDict = new HxDict();
    if (!queryStr.empty()) {
        size_t p = 0;
        while (p <= queryStr.size()) {
            size_t amp = queryStr.find('&', p);
            std::string pair = (amp == std::string::npos) ? queryStr.substr(p) : queryStr.substr(p, amp - p);
            if (!pair.empty()) {
                size_t eq = pair.find('=');
                std::string k = urlDecode(eq == std::string::npos ? pair : pair.substr(0, eq));
                std::string v = urlDecode(eq == std::string::npos ? "" : pair.substr(eq + 1));
                dict_put(queryDict, k.c_str(), hx_str_new(v));
            }
            if (amp == std::string::npos) break;
            p = amp + 1;
        }
    }

    auto reqSegs = splitPathSegs(path);
    const RestRoute* matched = nullptr;
    std::unordered_map<std::string, std::string> matchedParams;
    for (const auto& r : app->routes) {
        if (matchRoute(r, method, reqSegs, matchedParams)) {
            matched = &r;
            break;
        }
    }

    auto* paramsDict = new HxDict();
    for (const auto& kv : matchedParams) dict_put(paramsDict, kv.first.c_str(), hx_str_new(kv.second));

    auto* reqDict = new HxDict();
    dict_put(reqDict, "methode", hx_str_new(method));
    dict_put(reqDict, "chemin", hx_str_new(path));
    dict_put(reqDict, "requete", hx_str_new(queryStr));
    dict_put(reqDict, "parametres", hx_make_obj_val(queryDict));
    dict_put(reqDict, "params", hx_make_obj_val(paramsDict));
    dict_put(reqDict, "corps", hx_str_new(reqBody));
    dict_put(reqDict, "entetes", hx_make_obj_val(reqHeaders));

    // Auto-parse JSON body if valid JSON object/array
    HxVal parsedJson = hx_nul();
    std::string trimmedBody = reqBody;
    while (!trimmedBody.empty() && std::isspace(static_cast<unsigned char>(trimmedBody.front()))) trimmedBody.erase(trimmedBody.begin());
    if (!trimmedBody.empty() && (trimmedBody.front() == '{' || trimmedBody.front() == '[')) {
        HxVal pj = hx_json_parse_string(rt, trimmedBody);
        if (rt->has_exception) { rt->clear_exc(rt); hx_release_val(pj); }
        else parsedJson = pj;
    }
    dict_put(reqDict, "donnees", parsedJson);

    HxVal reqVal = hx_make_obj_val(reqDict);
    HxVal respVal = hx_nul();
    bool shortCircuited = false;

    // Execute middlewares in order
    for (const auto& mw : app->middlewares) {
        HxVal mwRes = hx_nul();
        rt->call_val(rt, &mw, &reqVal, 1, &mwRes);
        if (rt->has_exception) { hx_release_val(mwRes); shortCircuited = true; break; }
        if (mwRes.kind != HX_NUL) {
            respVal = mwRes;
            shortCircuited = true;
            break;
        }
        hx_release_val(mwRes);
    }

    if (!shortCircuited) {
        if (matched && matched->handler.kind == HX_FONCTION) {
            rt->call_val(rt, &matched->handler, &reqVal, 1, &respVal);
        } else {
            auto* nf = new HxDict();
            dict_put(nf, "statut", hx_int(404));
            dict_put(nf, "type", hx_str_new("application/json; charset=utf-8"));
            dict_put(nf, "corps", hx_str_new("{\"erreur\":\"Route introuvable\",\"chemin\":\"" + path + "\"}"));
            respVal = hx_make_obj_val(nf);
        }
    }

    if (rt->has_exception) {
        HxVal excVal = hx_nul();
        rt->get_exc(rt, &excVal);
        rt->clear_exc(rt);
        hx_release_val(respVal);
        if (app->errorHandler.kind == HX_FONCTION) {
            HxVal eargs[2] = { excVal, reqVal };
            rt->call_val(rt, &app->errorHandler, eargs, 2, &respVal);
            if (rt->has_exception) rt->clear_exc(rt);
        } else {
            auto* er = new HxDict();
            dict_put(er, "statut", hx_int(500));
            dict_put(er, "type", hx_str_new("application/json; charset=utf-8"));
            dict_put(er, "corps", hx_str_new("{\"erreur\":\"Erreur interne du serveur\"}"));
            respVal = hx_make_obj_val(er);
        }
        hx_release_val(excVal);
    }
    hx_release_val(reqVal);

    int status = 200;
    std::string respBody;
    std::string contentType = "application/json; charset=utf-8";
    std::string extraHeaders;
    if (respVal.kind == HX_DICO) {
        auto* rd = static_cast<HxDict*>(respVal.as.obj);
        HxVal ks = hx_str_new("statut"), kc = hx_str_new("corps"), kt = hx_str_new("type"), ke = hx_str_new("entetes");
        HxVal v = hx_nul();
        bool hasExplicit = false;
        if (hx_dict_get(rd, ks, v)) { int64_t sc = 200; hx_val_as_int(v, sc); status = static_cast<int>(sc); hx_release_val(v); hasExplicit = true; }
        if (hx_dict_get(rd, kc, v)) {
            respBody = (v.kind == HX_DICO || v.kind == HX_LISTE) ? hx_json_stringify(v, false) : hx_val_to_string(v);
            hx_release_val(v); hasExplicit = true;
        }
        if (hx_dict_get(rd, kt, v)) { contentType = hx_val_to_string(v); hx_release_val(v); }
        if (hx_dict_get(rd, ke, v) && v.kind == HX_DICO) {
            for (const auto& kv : static_cast<HxDict*>(v.as.obj)->entries) {
                extraHeaders += hx_val_to_string(kv.first) + ": " + hx_val_to_string(kv.second) + "\r\n";
            }
            hx_release_val(v);
        }
        hx_release_val(ks); hx_release_val(kc); hx_release_val(kt); hx_release_val(ke);
        if (!hasExplicit) {
            respBody = hx_json_stringify(respVal, false);
        }
    } else if (respVal.kind == HX_LISTE) {
        respBody = hx_json_stringify(respVal, false);
    } else {
        contentType = "text/plain; charset=utf-8";
        respBody = hx_val_to_string(respVal);
    }
    hx_release_val(respVal);

    const char* reason = (status == 200) ? "OK" : (status == 201 ? "Created" : (status == 204 ? "No Content" :
        (status == 400 ? "Bad Request" : (status == 401 ? "Unauthorized" : (status == 403 ? "Forbidden" :
        (status == 404 ? "Not Found" : (status == 500 ? "Internal Server Error" : "OK")))))));

    std::ostringstream httpResp;
    httpResp << "HTTP/1.1 " << status << " " << reason << "\r\n"
             << "Content-Type: " << contentType << "\r\n"
             << "Content-Length: " << respBody.size() << "\r\n"
             << "X-Powered-By: HEXAL-3.0\r\n"
             << "Connection: close\r\n"
             << extraHeaders << "\r\n" << respBody;
    std::string outStr = httpResp.str();
    send(cfd, outStr.data(), static_cast<int>(outStr.size()), 0);
    closeSockWeb(static_cast<intptr_t>(cfd));
    if (app->logRequests) {
        double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - reqStart).count();
        char msBuf[32]{};
        std::snprintf(msBuf, sizeof(msBuf), "%.2f", ms);
        std::cout << "[HTTP] " << method << " " << fullPath << " -> " << status << " (" << msBuf << " ms)" << std::endl;
    }
    return true;
}

int restAppMethod(HxRuntimeAPI* rt, void* ptr, const char*, const char* meth,
                  const HxVal* a, int64_t n, HxVal* out) {
    auto* app = static_cast<HxRestApp*>(ptr);
    std::string m(meth ? meth : "");
    auto regRoute = [&](const std::string& defaultMethod, int fnPosIdx) {
        std::string chemin = hx_arg_str(a, n, 0, "chemin", "/");
        std::string method = (fnPosIdx == 2) ? hx_arg_str(a, n, 1, "methode", defaultMethod) : defaultMethod;
        for (auto& c : method) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        HxVal fn = hx_nul();
        if (!hx_arg_get(a, n, fnPosIdx, "fonction", fn)) {
            hx_arg_get(a, n, 1, "fonction", fn);
        }
        if (fn.kind != HX_FONCTION) {
            hx_release_val(fn);
            hx_raise(rt, "ErreurType", "serveur.route() attend une fonction gestionnaire.");
            return;
        }
        RestRoute r;
        r.method = method;
        r.pattern = chemin;
        r.segments = splitPathSegs(chemin);
        r.handler = fn; // transfer ref
        app->routes.push_back(std::move(r));
        hx_assign_out(out, hx_nul());
    };
    if (m == "route") { regRoute("GET", 2); return 1; }
    if (m == "get") { regRoute("GET", 1); return 1; }
    if (m == "post") { regRoute("POST", 1); return 1; }
    if (m == "put") { regRoute("PUT", 1); return 1; }
    if (m == "patch") { regRoute("PATCH", 1); return 1; }
    if (m == "supprimer" || m == "delete") { regRoute("DELETE", 1); return 1; }
    if (m == "utiliser") {
        HxVal fn = hx_nul();
        if (hx_arg_get(a, n, 0, "middleware", fn) && fn.kind == HX_FONCTION) {
            app->middlewares.push_back(fn);
        } else {
            hx_release_val(fn);
            hx_raise(rt, "ErreurType", "app.utiliser() attend une fonction middleware.");
        }
        hx_assign_out(out, hx_nul());
        return 1;
    }
    if (m == "gestionnaire_erreur") {
        HxVal fn = hx_nul();
        if (hx_arg_get(a, n, 0, "fonction", fn) && fn.kind == HX_FONCTION) {
            hx_release_val(app->errorHandler);
            app->errorHandler = fn;
        } else {
            hx_release_val(fn);
        }
        hx_assign_out(out, hx_nul());
        return 1;
    }
    if (m == "ecouter") {
        int port = static_cast<int>(hx_arg_int(a, n, 0, "port", 0));
        if (bindRestSocket(rt, app, port)) hx_assign_out(out, hx_int(app->port));
        return 1;
    }
    if (m == "port") { hx_assign_out(out, hx_int(app->port)); return 1; }
    if (m == "journaliser") {
        app->logRequests = hx_arg_bool(a, n, 0, "actif", true);
        hx_assign_out(out, hx_nul());
        return 1;
    }
    if (m == "routes") {
        auto* list = new HxList();
        for (const auto& r : app->routes) {
            list->items.push_back(hx_str_new(r.method + " " + r.pattern));
        }
        hx_assign_out(out, hx_make_obj_val(list));
        return 1;
    }
    if (m == "servir_une") {
        if (!app->open && !bindRestSocket(rt, app, 0)) return 1;
        hx_assign_out(out, hx_bool(serveOneRestRequest(rt, app, false)));
        return 1;
    }
    if (m == "lancer") {
        int port = static_cast<int>(hx_arg_int(a, n, 0, "port", app->open ? app->port : 8080));
        int64_t maxReqs = hx_arg_int(a, n, 1, "max_requetes", 0);
        if (hx_arg_bool(a, n, -1, "journal", app->logRequests)) app->logRequests = true;
        if (!app->open && !bindRestSocket(rt, app, port)) return 1;
        g_restStopSignal.store(false);
        installHttpStopHandlers();
        ActiveRestGuard guard(app);
        int64_t served = 0;
        while (app->open && !g_restStopSignal.load() && (maxReqs <= 0 || served < maxReqs)) {
            if (!serveOneRestRequest(rt, app, true)) break;
            ++served;
        }
        if (g_restStopSignal.load()) {
            std::cout << "\nArrêt propre du serveur HTTP HEXAL (requêtes traitées : " << served << ").\n" << std::flush;
        }
        if (app->open && app->listenSock != -1) {
            closeSockWeb(app->listenSock);
            app->listenSock = -1;
            app->open = false;
        }
        hx_assign_out(out, hx_int(served));
        return 1;
    }
    if (m == "fermer" || m == "arreter") {
        if (app->open && app->listenSock != -1) { closeSockWeb(app->listenSock); app->listenSock = -1; app->open = false; }
        hx_assign_out(out, hx_bool(true));
        return 1;
    }
    return 0;
}

// ============================================================================
// Module: `xml` — Real Recursive-Descent XML 1.0 Parser & Serializer
// ============================================================================

struct XmlParser {
    const std::string& src;
    size_t pos = 0;
    HxRuntimeAPI* rt = nullptr;

    void skipWs() {
        while (pos < src.size() && std::isspace(static_cast<unsigned char>(src[pos]))) ++pos;
    }
    void skipPrologAndComments() {
        while (true) {
            skipWs();
            if (src.compare(pos, 2, "<?") == 0) {
                size_t end = src.find("?>", pos + 2);
                pos = (end == std::string::npos) ? src.size() : end + 2;
            } else if (src.compare(pos, 4, "<!--") == 0) {
                size_t end = src.find("-->", pos + 4);
                pos = (end == std::string::npos) ? src.size() : end + 3;
            } else if (src.compare(pos, 9, "<!DOCTYPE") == 0) {
                size_t end = src.find('>', pos + 9);
                pos = (end == std::string::npos) ? src.size() : end + 1;
            } else {
                break;
            }
        }
    }
    static std::string unescapeXml(const std::string& s) {
        std::string out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] == '&') {
                size_t semi = s.find(';', i);
                if (semi != std::string::npos) {
                    std::string ent = s.substr(i + 1, semi - i - 1);
                    if (ent == "lt") out.push_back('<');
                    else if (ent == "gt") out.push_back('>');
                    else if (ent == "amp") out.push_back('&');
                    else if (ent == "quot") out.push_back('"');
                    else if (ent == "apos") out.push_back('\'');
                    else out += s.substr(i, semi - i + 1);
                    i = semi;
                    continue;
                }
            }
            out.push_back(s[i]);
        }
        return out;
    }
    std::string parseName() {
        size_t start = pos;
        while (pos < src.size()) {
            unsigned char c = static_cast<unsigned char>(src[pos]);
            if (std::isalnum(c) || c == '_' || c == '-' || c == ':' || c == '.' || c >= 0x80) ++pos;
            else break;
        }
        return src.substr(start, pos - start);
    }
    HxVal parseElement() {
        skipPrologAndComments();
        if (pos >= src.size() || src[pos] != '<') {
            hx_raise(rt, "ErreurFormat", "XML invalide : balise '<' attendue.");
            return hx_nul();
        }
        ++pos; // '<'
        std::string tag = parseName();
        if (tag.empty()) { hx_raise(rt, "ErreurFormat", "XML invalide : nom de balise manquant."); return hx_nul(); }

        auto* attrs = new HxDict();
        while (pos < src.size()) {
            skipWs();
            if (pos >= src.size()) break;
            if (src[pos] == '>' || src.compare(pos, 2, "/>") == 0) break;
            std::string aname = parseName();
            if (aname.empty()) { ++pos; continue; }
            skipWs();
            std::string aval;
            if (pos < src.size() && src[pos] == '=') {
                ++pos; skipWs();
                if (pos < src.size() && (src[pos] == '"' || src[pos] == '\'')) {
                    char q = src[pos++];
                    size_t st = pos;
                    while (pos < src.size() && src[pos] != q) ++pos;
                    aval = unescapeXml(src.substr(st, pos - st));
                    if (pos < src.size()) ++pos;
                }
            }
            dict_put(attrs, aname.c_str(), hx_str_new(aval));
        }

        auto* children = new HxList();
        std::string textContent;
        if (src.compare(pos, 2, "/>") == 0) {
            pos += 2;
        } else if (pos < src.size() && src[pos] == '>') {
            ++pos;
            while (pos < src.size() && !rt->has_exception) {
                if (src.compare(pos, 2, "</") == 0) {
                    pos += 2;
                    std::string closeTag = parseName();
                    skipWs();
                    if (pos < src.size() && src[pos] == '>') ++pos;
                    if (closeTag != tag) {
                        delete attrs; delete children;
                        hx_raise(rt, "ErreurFormat", "Balise XML fermante '</" + closeTag + ">' ne correspond pas à '<" + tag + ">'.");
                        return hx_nul();
                    }
                    break;
                } else if (src.compare(pos, 4, "<!--") == 0) {
                    size_t end = src.find("-->", pos + 4);
                    pos = (end == std::string::npos) ? src.size() : end + 3;
                } else if (src.compare(pos, 9, "<![CDATA[") == 0) {
                    size_t end = src.find("]]>", pos + 9);
                    if (end == std::string::npos) { textContent += src.substr(pos + 9); pos = src.size(); }
                    else { textContent += src.substr(pos + 9, end - (pos + 9)); pos = end + 3; }
                } else if (src[pos] == '<') {
                    HxVal child = parseElement();
                    if (rt->has_exception) { hx_release_val(child); delete attrs; delete children; return hx_nul(); }
                    children->items.push_back(child);
                } else {
                    size_t nextTag = src.find('<', pos);
                    std::string seg = (nextTag == std::string::npos) ? src.substr(pos) : src.substr(pos, nextTag - pos);
                    pos = (nextTag == std::string::npos) ? src.size() : nextTag;
                    textContent += unescapeXml(seg);
                }
            }
        }
        // Trim pure whitespace text if element has child nodes
        if (!children->items.empty()) {
            bool allWs = true;
            for (char c : textContent) if (!std::isspace(static_cast<unsigned char>(c))) { allWs = false; break; }
            if (allWs) textContent.clear();
        }
        auto* node = new HxDict();
        dict_put(node, "balise", hx_str_new(tag));
        dict_put(node, "attributs", hx_make_obj_val(attrs));
        dict_put(node, "texte", hx_str_new(textContent));
        dict_put(node, "enfants", hx_make_obj_val(children));
        return hx_make_obj_val(node);
    }
};

std::string escapeXml(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '&') out += "&amp;";
        else if (c == '"') out += "&quot;";
        else out.push_back(c);
    }
    return out;
}

void serializeXmlNode(const HxVal& node, std::ostringstream& o, bool pretty, int depth) {
    if (node.kind != HX_DICO || !node.as.obj) return;
    auto* d = static_cast<HxDict*>(node.as.obj);
    auto getStr = [&](const char* k) -> std::string {
        HxVal kv = hx_str_new(k), v = hx_nul();
        std::string r;
        if (hx_dict_get(d, kv, v)) { r = hx_val_to_string(v); hx_release_val(v); }
        hx_release_val(kv);
        return r;
    };
    std::string tag = getStr("balise");
    if (tag.empty()) tag = "noeud";
    if (pretty) for (int i = 0; i < depth; ++i) o << "  ";
    o << "<" << tag;

    HxVal ka = hx_str_new("attributs"), av = hx_nul();
    if (hx_dict_get(d, ka, av) && av.kind == HX_DICO) {
        for (const auto& kv : static_cast<HxDict*>(av.as.obj)->entries) {
            o << " " << hx_val_to_string(kv.first) << "=\"" << escapeXml(hx_val_to_string(kv.second)) << "\"";
        }
    }
    hx_release_val(ka); hx_release_val(av);

    std::string txt = getStr("texte");
    HxVal ke = hx_str_new("enfants"), ev = hx_nul();
    bool hasKids = hx_dict_get(d, ke, ev) && ev.kind == HX_LISTE && !static_cast<HxList*>(ev.as.obj)->items.empty();
    hx_release_val(ke);

    if (txt.empty() && !hasKids) {
        o << "/>";
        if (pretty) o << "\n";
        hx_release_val(ev);
        return;
    }
    o << ">";
    if (!txt.empty()) o << escapeXml(txt);
    if (hasKids) {
        if (pretty) o << "\n";
        auto* kids = static_cast<HxList*>(ev.as.obj);
        for (const auto& k : kids->items) serializeXmlNode(k, o, pretty, depth + 1);
        if (pretty) for (int i = 0; i < depth; ++i) o << "  ";
    }
    o << "</" << tag << ">";
    if (pretty) o << "\n";
    hx_release_val(ev);
}

void findXmlRec(const HxVal& node, const std::string& target, std::vector<HxVal>& found, bool stopFirst) {
    if (node.kind != HX_DICO || !node.as.obj) return;
    if (stopFirst && !found.empty()) return;
    auto* d = static_cast<HxDict*>(node.as.obj);
    HxVal kb = hx_str_new("balise"), bv = hx_nul();
    if (hx_dict_get(d, kb, bv)) {
        if (hx_val_to_string(bv) == target) {
            HxVal c = node; hx_retain_val(c);
            found.push_back(c);
            hx_release_val(kb); hx_release_val(bv);
            if (stopFirst) return;
        } else {
            hx_release_val(kb); hx_release_val(bv);
        }
    } else {
        hx_release_val(kb);
    }
    HxVal ke = hx_str_new("enfants"), ev = hx_nul();
    if (hx_dict_get(d, ke, ev) && ev.kind == HX_LISTE) {
        for (const auto& k : static_cast<HxList*>(ev.as.obj)->items) {
            findXmlRec(k, target, found, stopFirst);
            if (stopFirst && !found.empty()) break;
        }
    }
    hx_release_val(ke); hx_release_val(ev);
}

// ============================================================================
// Module: `ia` — Conversation Handle & Local MCP Stdio Client
// ============================================================================

struct HxConvIA {
    std::string systeme;
    std::vector<std::pair<std::string, std::string>> msgs;
};

int convIaMethod(HxRuntimeAPI*, void* ptr, const char*, const char* meth,
                 const HxVal* a, int64_t n, HxVal* out) {
    auto* c = static_cast<HxConvIA*>(ptr);
    std::string m(meth ? meth : "");
    if (m == "ajouter") {
        c->msgs.push_back({hx_arg_str(a, n, 0, "role", "user"), hx_arg_str(a, n, 1, "contenu", "")});
        hx_assign_out(out, hx_nul());
        return 1;
    }
    if (m == "utilisateur") {
        c->msgs.push_back({"user", hx_arg_str(a, n, 0, "contenu", "")});
        hx_assign_out(out, hx_nul());
        return 1;
    }
    if (m == "assistant") {
        c->msgs.push_back({"assistant", hx_arg_str(a, n, 0, "contenu", "")});
        hx_assign_out(out, hx_nul());
        return 1;
    }
    if (m == "effacer") { c->msgs.clear(); hx_assign_out(out, hx_nul()); return 1; }
    if (m == "longueur") {
        hx_assign_out(out, hx_int(static_cast<int64_t>(c->msgs.size() + (c->systeme.empty() ? 0 : 1))));
        return 1;
    }
    if (m == "messages") {
        auto* list = new HxList();
        if (!c->systeme.empty()) {
            auto* d = new HxDict();
            dict_put(d, "role", hx_str_new("system"));
            dict_put(d, "contenu", hx_str_new(c->systeme));
            list->items.push_back(hx_make_obj_val(d));
        }
        for (const auto& kv : c->msgs) {
            auto* d = new HxDict();
            dict_put(d, "role", hx_str_new(kv.first));
            dict_put(d, "contenu", hx_str_new(kv.second));
            list->items.push_back(hx_make_obj_val(d));
        }
        hx_assign_out(out, hx_make_obj_val(list));
        return 1;
    }
    return 0;
}

bool runLocalMcpExchange(const std::string& cmd, const std::string& inputLines, std::string& outputLines) {
#ifdef _WIN32
    SECURITY_ATTRIBUTES sa{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    HANDLE childInR = nullptr, childInW = nullptr, childOutR = nullptr, childOutW = nullptr;
    if (!CreatePipe(&childInR, &childInW, &sa, 0) || !CreatePipe(&childOutR, &childOutW, &sa, 0)) return false;
    SetHandleInformation(childInW, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(childOutR, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = childInR;
    si.hStdOutput = childOutW;
    si.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION pi{};
    std::string mutableCmd = cmd;
    BOOL ok = CreateProcessA(nullptr, mutableCmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(childInR);
    CloseHandle(childOutW);
    if (!ok) { CloseHandle(childInW); CloseHandle(childOutR); return false; }

    DWORD written = 0;
    WriteFile(childInW, inputLines.data(), static_cast<DWORD>(inputLines.size()), &written, nullptr);
    CloseHandle(childInW);

    char buf[4096];
    DWORD got = 0;
    while (ReadFile(childOutR, buf, sizeof(buf), &got, nullptr) && got > 0) {
        outputLines.append(buf, got);
    }
    CloseHandle(childOutR);
    WaitForSingleObject(pi.hProcess, 10000);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
#else
    int inPipe[2], outPipe[2];
    if (pipe(inPipe) != 0 || pipe(outPipe) != 0) return false;
    pid_t pid = fork();
    if (pid == 0) {
        dup2(inPipe[0], STDIN_FILENO);
        dup2(outPipe[1], STDOUT_FILENO);
        close(inPipe[0]); close(inPipe[1]); close(outPipe[0]); close(outPipe[1]);
        execl("/bin/sh", "sh", "-c", cmd.c_str(), nullptr);
        _exit(127);
    }
    close(inPipe[0]); close(outPipe[1]);
    (void)write(inPipe[1], inputLines.data(), inputLines.size());
    close(inPipe[1]);
    char buf[4096];
    ssize_t r;
    while ((r = read(outPipe[0], buf, sizeof(buf))) > 0) outputLines.append(buf, static_cast<size_t>(r));
    close(outPipe[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    return true;
#endif
}

} // namespace

// ============================================================================
// Exported Module Builders
// ============================================================================

HxVal hx_build_mod_serveur(HxRuntimeAPI*) {
    auto* m = new HxObject("serveur", true);
    add_fn(m, "creer", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        auto* app = new HxRestApp();
        hx_assign_out(out, hx_make_obj_val(new HxHandleObj(
            "AppServeur", app, [](void* p){ delete static_cast<HxRestApp*>(p); },
            restAppMethod, nullptr, nullptr)));
    });
    add_fn(m, "reponse_json", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        HxVal data = hx_nul();
        hx_arg_get(a, n, 0, "donnees", data);
        int64_t st = hx_arg_int(a, n, 1, "statut", 200);
        auto* d = new HxDict();
        dict_put(d, "statut", hx_int(st));
        dict_put(d, "type", hx_str_new("application/json; charset=utf-8"));
        dict_put(d, "corps", hx_str_new(hx_json_stringify(data, false)));
        HxVal hdrs = hx_nul();
        if (hx_arg_get(a, n, 2, "entetes", hdrs) && hdrs.kind == HX_DICO) {
            dict_put(d, "entetes", hdrs);
        } else {
            hx_release_val(hdrs);
        }
        hx_release_val(data);
        hx_assign_out(out, hx_make_obj_val(d));
    });
    add_fn(m, "reponse_texte", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        std::string txt = hx_arg_str(a, n, 0, "texte", "");
        int64_t st = hx_arg_int(a, n, 1, "statut", 200);
        auto* d = new HxDict();
        dict_put(d, "statut", hx_int(st));
        dict_put(d, "type", hx_str_new("text/plain; charset=utf-8"));
        dict_put(d, "corps", hx_str_new(txt));
        hx_assign_out(out, hx_make_obj_val(d));
    });
    add_fn(m, "reponse_erreur", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        std::string msg = hx_arg_str(a, n, 0, "message", "Erreur");
        int64_t st = hx_arg_int(a, n, 1, "statut", 400);
        auto* bodyD = new HxDict();
        dict_put(bodyD, "erreur", hx_str_new(msg));
        dict_put(bodyD, "statut", hx_int(st));
        HxVal bv = hx_make_obj_val(bodyD);
        auto* d = new HxDict();
        dict_put(d, "statut", hx_int(st));
        dict_put(d, "type", hx_str_new("application/json; charset=utf-8"));
        dict_put(d, "corps", hx_str_new(hx_json_stringify(bv, false)));
        hx_release_val(bv);
        hx_assign_out(out, hx_make_obj_val(d));
    });
    return hx_make_obj_val(m);
}

HxVal hx_build_mod_auth(HxRuntimeAPI*) {
    auto* m = new HxObject("auth", true);
    add_fn(m, "jwt_creer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        HxVal payload = hx_nul();
        if (!hx_arg_get(a, n, 0, "charge", payload) || payload.kind != HX_DICO) {
            hx_release_val(payload);
            hx_raise(rt, "ErreurType", "auth.jwt_creer(charge_dico, secret, [expiration_s]) attendu.");
            return;
        }
        std::string secret = hx_arg_str(a, n, 1, "secret", "");
        if (secret.empty()) { hx_release_val(payload); hx_raise(rt, "ErreurValeur", "Le secret JWT ne peut pas être vide."); return; }
        int64_t expSec = hx_arg_int(a, n, 2, "expiration_s", 3600);

        auto* claimDict = new HxDict();
        for (const auto& kv : static_cast<HxDict*>(payload.as.obj)->entries) {
            hx_dict_set(claimDict, kv.first, kv.second);
        }
        hx_release_val(payload);
        int64_t now = static_cast<int64_t>(std::time(nullptr));
        HxVal kiat = hx_str_new("iat");
        if (!hx_dict_has(claimDict, kiat)) dict_put(claimDict, "iat", hx_int(now));
        hx_release_val(kiat);
        if (expSec > 0) {
            HxVal kexp = hx_str_new("exp");
            if (!hx_dict_has(claimDict, kexp)) dict_put(claimDict, "exp", hx_int(now + expSec));
            hx_release_val(kexp);
        }

        std::string headerJson = "{\"alg\":\"HS256\",\"typ\":\"JWT\"}";
        HxVal claimVal = hx_make_obj_val(claimDict);
        std::string payloadJson = hx_json_stringify(claimVal, false);
        hx_release_val(claimVal);

        std::string h64 = base64UrlEncode(reinterpret_cast<const uint8_t*>(headerJson.data()), headerJson.size());
        std::string p64 = base64UrlEncode(reinterpret_cast<const uint8_t*>(payloadJson.data()), payloadJson.size());
        std::string signingInput = h64 + "." + p64;
        auto sig = hx_hmac_sha256_bytes(secret, signingInput);
        std::string s64 = base64UrlEncode(sig.data(), sig.size());
        hx_assign_out(out, hx_str_new(signingInput + "." + s64));
    });

    add_fn(m, "jwt_verifier", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string tok = hx_arg_str(a, n, 0, "jeton", "");
        std::string secret = hx_arg_str(a, n, 1, "secret", "");
        auto makeRes = [&](bool ok, HxVal hdr, HxVal pay, const std::string& err) {
            auto* d = new HxDict();
            dict_put(d, "valide", hx_bool(ok));
            dict_put(d, "entete", hdr);
            dict_put(d, "charge", pay);
            dict_put(d, "erreur", hx_str_new(err));
            hx_assign_out(out, hx_make_obj_val(d));
        };
        size_t d1 = tok.find('.');
        size_t d2 = (d1 == std::string::npos) ? std::string::npos : tok.find('.', d1 + 1);
        if (d1 == std::string::npos || d2 == std::string::npos || tok.find('.', d2 + 1) != std::string::npos) {
            makeRes(false, hx_nul(), hx_nul(), "Format JWT invalide (3 segments requis).");
            return;
        }
        std::string signingInput = tok.substr(0, d2);
        std::string gotSig = tok.substr(d2 + 1);
        auto expectedBytes = hx_hmac_sha256_bytes(secret, signingInput);
        std::string expectedSig = base64UrlEncode(expectedBytes.data(), expectedBytes.size());
        if (!constantTimeEquals(gotSig, expectedSig)) {
            makeRes(false, hx_nul(), hx_nul(), "Signature JWT HS256 invalide.");
            return;
        }
        std::string hJson, pJson;
        if (!base64UrlDecode(tok.substr(0, d1), hJson) || !base64UrlDecode(tok.substr(d1 + 1, d2 - d1 - 1), pJson)) {
            makeRes(false, hx_nul(), hx_nul(), "Décodage Base64URL échoué.");
            return;
        }
        HxVal hVal = hx_json_parse_string(rt, hJson);
        if (rt->has_exception) { rt->clear_exc(rt); hx_release_val(hVal); makeRes(false, hx_nul(), hx_nul(), "En-tête JSON invalide."); return; }
        HxVal pVal = hx_json_parse_string(rt, pJson);
        if (rt->has_exception) { rt->clear_exc(rt); hx_release_val(hVal); hx_release_val(pVal); makeRes(false, hx_nul(), hx_nul(), "Charge JSON invalide."); return; }

        if (pVal.kind == HX_DICO) {
            HxVal kexp = hx_str_new("exp"), ev = hx_nul();
            if (hx_dict_get(static_cast<HxDict*>(pVal.as.obj), kexp, ev)) {
                int64_t expTs = 0;
                if (hx_val_as_int(ev, expTs) && expTs < static_cast<int64_t>(std::time(nullptr))) {
                    hx_release_val(kexp); hx_release_val(ev);
                    makeRes(false, hVal, pVal, "Jeton JWT expiré.");
                    return;
                }
                hx_release_val(ev);
            }
            hx_release_val(kexp);
        }
        makeRes(true, hVal, pVal, "");
    });

    add_fn(m, "jwt_decoder", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string tok = hx_arg_str(a, n, 0, "jeton", "");
        size_t d1 = tok.find('.');
        size_t d2 = (d1 == std::string::npos) ? std::string::npos : tok.find('.', d1 + 1);
        if (d1 == std::string::npos || d2 == std::string::npos) {
            hx_raise(rt, "ErreurFormat", "Jeton JWT mal formé."); return;
        }
        std::string hJson, pJson;
        if (!base64UrlDecode(tok.substr(0, d1), hJson) || !base64UrlDecode(tok.substr(d1 + 1, d2 - d1 - 1), pJson)) {
            hx_raise(rt, "ErreurFormat", "Base64URL JWT invalide."); return;
        }
        HxVal hv = hx_json_parse_string(rt, hJson);
        if (rt->has_exception) { hx_release_val(hv); return; }
        HxVal pv = hx_json_parse_string(rt, pJson);
        if (rt->has_exception) { hx_release_val(hv); hx_release_val(pv); return; }
        auto* d = new HxDict();
        dict_put(d, "entete", hv);
        dict_put(d, "charge", pv);
        hx_assign_out(out, hx_make_obj_val(d));
    });

    add_fn(m, "pkce_generer", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        uint8_t raw[32]{};
        hx_fill_csprng(raw, sizeof(raw));
        std::string verifier = base64UrlEncode(raw, sizeof(raw));
        auto digest = hx_sha256_bytes(reinterpret_cast<const uint8_t*>(verifier.data()), verifier.size());
        std::string challenge = base64UrlEncode(digest.data(), digest.size());
        auto* d = new HxDict();
        dict_put(d, "verifieur", hx_str_new(verifier));
        dict_put(d, "defi", hx_str_new(challenge));
        dict_put(d, "methode", hx_str_new("S256"));
        hx_assign_out(out, hx_make_obj_val(d));
    });

    add_fn(m, "oauth2_url_autorisation", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        std::string base = hx_arg_str(a, n, 0, "url_base", "");
        std::string cid = hx_arg_str(a, n, 1, "client_id", "");
        std::string redir = hx_arg_str(a, n, 2, "redirect_uri", "");
        std::string scopes = hx_arg_str(a, n, 3, "scopes", "openid profile email");
        std::string state = hx_arg_str(a, n, 4, "etat", "");
        std::string chal = hx_arg_str(a, n, 5, "code_challenge", "");
        std::ostringstream u;
        u << base << (base.find('?') == std::string::npos ? "?" : "&")
          << "response_type=code&client_id=" << urlEncode(cid)
          << "&redirect_uri=" << urlEncode(redir)
          << "&scope=" << urlEncode(scopes);
        if (!state.empty()) u << "&state=" << urlEncode(state);
        if (!chal.empty()) u << "&code_challenge=" << urlEncode(chal) << "&code_challenge_method=S256";
        hx_assign_out(out, hx_str_new(u.str()));
    });

    add_fn(m, "secret_env", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string name = hx_arg_str(a, n, 0, "nom", "");
        bool required = hx_arg_bool(a, n, 1, "obligatoire", true);
        const char* v = name.empty() ? nullptr : std::getenv(name.c_str());
        if (!v || !*v) {
            if (required) { hx_raise(rt, "ErreurSysteme", "Secret requis introuvable dans la variable d'environnement '" + name + "'."); return; }
            hx_assign_out(out, hx_str_new(""));
            return;
        }
        hx_assign_out(out, hx_str_new(v));
    });

    add_fn(m, "masquer_secret", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = hx_arg_str(a, n, 0, "valeur", "");
        if (s.size() <= 8) hx_assign_out(out, hx_str_new("****"));
        else hx_assign_out(out, hx_str_new(s.substr(0, 3) + "..." + s.substr(s.size() - 4)));
    });
    return hx_make_obj_val(m);
}

HxVal hx_build_mod_xml(HxRuntimeAPI*) {
    auto* m = new HxObject("xml", true);
    add_fn(m, "analyser", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = hx_arg_str(a, n, 0, "texte", "");
        XmlParser xp{s, 0, rt};
        HxVal v = xp.parseElement();
        if (rt->has_exception) { hx_release_val(v); return; }
        hx_assign_out(out, v);
    });
    add_fn(m, "serialiser", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1) { hx_assign_out(out, hx_str_new("")); return; }
        bool pretty = hx_arg_bool(a, n, 1, "indenter", false);
        std::ostringstream o;
        serializeXmlNode(a[0], o, pretty, 0);
        hx_assign_out(out, hx_str_new(o.str()));
    });
    add_fn(m, "chercher", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2) { hx_assign_out(out, hx_nul()); return; }
        std::string tag = hx_arg_str(a, n, 1, "balise", "");
        std::vector<HxVal> res;
        findXmlRec(a[0], tag, res, true);
        if (res.empty()) hx_assign_out(out, hx_nul());
        else hx_assign_out(out, res[0]);
    });
    add_fn(m, "chercher_tout", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        auto* list = new HxList();
        if (n >= 2) {
            std::string tag = hx_arg_str(a, n, 1, "balise", "");
            std::vector<HxVal> res;
            findXmlRec(a[0], tag, res, false);
            list->items = std::move(res);
        }
        hx_assign_out(out, hx_make_obj_val(list));
    });
    return hx_make_obj_val(m);
}

HxVal hx_build_mod_ia(HxRuntimeAPI*) {
    auto* m = new HxObject("ia", true);
    add_fn(m, "message", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        auto* d = new HxDict();
        dict_put(d, "role", hx_str_new(hx_arg_str(a, n, 0, "role", "user")));
        dict_put(d, "contenu", hx_str_new(hx_arg_str(a, n, 1, "contenu", "")));
        hx_assign_out(out, hx_make_obj_val(d));
    });
    add_fn(m, "conversation", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        auto* c = new HxConvIA();
        c->systeme = hx_arg_str(a, n, 0, "systeme", "");
        hx_assign_out(out, hx_make_obj_val(new HxHandleObj(
            "ConversationIA", c, [](void* p){ delete static_cast<HxConvIA*>(p); },
            convIaMethod, nullptr, nullptr)));
    });
    add_fn(m, "outil", [](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        auto* fnD = new HxDict();
        dict_put(fnD, "name", hx_str_new(hx_arg_str(a, n, 0, "nom", "outil")));
        dict_put(fnD, "description", hx_str_new(hx_arg_str(a, n, 1, "description", "")));
        HxVal p = hx_nul();
        if (hx_arg_get(a, n, 2, "parametres", p) && p.kind == HX_DICO) dict_put(fnD, "parameters", p);
        else { hx_release_val(p); auto* ep = new HxDict(); dict_put(ep, "type", hx_str_new("object")); dict_put(fnD, "parameters", hx_make_obj_val(ep)); }
        auto* wrap = new HxDict();
        dict_put(wrap, "type", hx_str_new("function"));
        dict_put(wrap, "function", hx_make_obj_val(fnD));
        hx_assign_out(out, hx_make_obj_val(wrap));
    });

    auto normalizeMessages = [](const HxVal& msgList, bool geminiFmt) -> HxVal {
        auto* outL = new HxList();
        if (msgList.kind == HX_LISTE && msgList.as.obj) {
            for (const auto& item : static_cast<HxList*>(msgList.as.obj)->items) {
                std::string role = "user", content;
                if (item.kind == HX_DICO) {
                    auto* id = static_cast<HxDict*>(item.as.obj);
                    HxVal kr = hx_str_new("role"), kc = hx_str_new("contenu"), kc2 = hx_str_new("content"), v = hx_nul();
                    if (hx_dict_get(id, kr, v)) { role = hx_val_to_string(v); hx_release_val(v); }
                    if (hx_dict_get(id, kc, v)) { content = hx_val_to_string(v); hx_release_val(v); }
                    else if (hx_dict_get(id, kc2, v)) { content = hx_val_to_string(v); hx_release_val(v); }
                    hx_release_val(kr); hx_release_val(kc); hx_release_val(kc2);
                } else {
                    content = hx_val_to_string(item);
                }
                if (geminiFmt) {
                    auto* gd = new HxDict();
                    dict_put(gd, "role", hx_str_new(role == "assistant" ? "model" : "user"));
                    auto* parts = new HxList();
                    auto* p0 = new HxDict();
                    dict_put(p0, "text", hx_str_new(content));
                    parts->items.push_back(hx_make_obj_val(p0));
                    dict_put(gd, "parts", hx_make_obj_val(parts));
                    outL->items.push_back(hx_make_obj_val(gd));
                } else {
                    auto* od = new HxDict();
                    dict_put(od, "role", hx_str_new(role));
                    dict_put(od, "content", hx_str_new(content));
                    outL->items.push_back(hx_make_obj_val(od));
                }
            }
        }
        return hx_make_obj_val(outL);
    };

    add_fn(m, "construire_requete_openai", [normalizeMessages](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        std::string model = hx_arg_str(a, n, 0, "modele", "gpt-4o-mini");
        HxVal msgs = hx_nul(); hx_arg_get(a, n, 1, "messages", msgs);
        auto* d = new HxDict();
        dict_put(d, "model", hx_str_new(model));
        dict_put(d, "messages", normalizeMessages(msgs, false));
        hx_release_val(msgs);
        HxVal tools = hx_nul();
        if (hx_arg_get(a, n, 2, "outils", tools) && tools.kind == HX_LISTE && !static_cast<HxList*>(tools.as.obj)->items.empty()) {
            dict_put(d, "tools", tools);
        } else hx_release_val(tools);
        dict_put(d, "temperature", hx_float(hx_arg_num(a, n, 3, "temperature", 0.7)));
        hx_assign_out(out, hx_make_obj_val(d));
    });

    add_fn(m, "construire_requete_gemini", [normalizeMessages](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        HxVal msgs = hx_nul(); hx_arg_get(a, n, 1, "messages", msgs);
        std::string sys = hx_arg_str(a, n, 2, "systeme", "");
        auto* d = new HxDict();
        dict_put(d, "contents", normalizeMessages(msgs, true));
        hx_release_val(msgs);
        if (!sys.empty()) {
            auto* si = new HxDict();
            auto* parts = new HxList();
            auto* p0 = new HxDict(); dict_put(p0, "text", hx_str_new(sys));
            parts->items.push_back(hx_make_obj_val(p0));
            dict_put(si, "parts", hx_make_obj_val(parts));
            dict_put(d, "system_instruction", hx_make_obj_val(si));
        }
        hx_assign_out(out, hx_make_obj_val(d));
    });

    add_fn(m, "construire_requete_anthropic", [normalizeMessages](HxRuntimeAPI*, const HxVal* a, int64_t n, HxVal* out) {
        std::string model = hx_arg_str(a, n, 0, "modele", "claude-3-5-sonnet-latest");
        HxVal msgs = hx_nul(); hx_arg_get(a, n, 1, "messages", msgs);
        std::string sys = hx_arg_str(a, n, 2, "systeme", "");
        int64_t maxTok = hx_arg_int(a, n, 3, "max_jetons", 1024);
        auto* d = new HxDict();
        dict_put(d, "model", hx_str_new(model));
        dict_put(d, "max_tokens", hx_int(maxTok));
        if (!sys.empty()) dict_put(d, "system", hx_str_new(sys));
        dict_put(d, "messages", normalizeMessages(msgs, false));
        hx_release_val(msgs);
        hx_assign_out(out, hx_make_obj_val(d));
    });

    add_fn(m, "appeler_openai", [normalizeMessages](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string model = hx_arg_str(a, n, 0, "modele", "gpt-4o-mini");
        HxVal msgs = hx_nul(); hx_arg_get(a, n, 1, "messages", msgs);
        std::string url = hx_arg_str(a, n, 2, "url", "https://api.openai.com/v1/chat/completions");
        std::string key = hx_arg_str(a, n, 3, "cle_api", "");
        if (key.empty()) { if (const char* e = std::getenv("OPENAI_API_KEY")) key = e; }
        auto* req = new HxDict();
        dict_put(req, "model", hx_str_new(model));
        dict_put(req, "messages", normalizeMessages(msgs, false));
        hx_release_val(msgs);
        HxVal reqV = hx_make_obj_val(req);
        std::string body = hx_json_stringify(reqV, false);
        hx_release_val(reqV);
        auto* hdrs = new HxDict();
        dict_put(hdrs, "Content-Type", hx_str_new("application/json"));
        if (!key.empty()) dict_put(hdrs, "Authorization", hx_str_new("Bearer " + key));
        HxVal hdrV = hx_make_obj_val(hdrs);
        hx_http_request_ext(rt, "POST", url, body, &hdrV, 30000, 0, false, out);
        hx_release_val(hdrV);
    });

    add_fn(m, "appeler_gemini", [normalizeMessages](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string model = hx_arg_str(a, n, 0, "modele", "gemini-2.0-flash");
        HxVal msgs = hx_nul(); hx_arg_get(a, n, 1, "messages", msgs);
        std::string key = hx_arg_str(a, n, 2, "cle_api", "");
        if (key.empty()) { if (const char* e = std::getenv("GEMINI_API_KEY")) key = e; }
        std::string url = hx_arg_str(a, n, 3, "url",
            "https://generativelanguage.googleapis.com/v1beta/models/" + model + ":generateContent?key=" + urlEncode(key));
        auto* req = new HxDict();
        dict_put(req, "contents", normalizeMessages(msgs, true));
        hx_release_val(msgs);
        HxVal reqV = hx_make_obj_val(req);
        std::string body = hx_json_stringify(reqV, false);
        hx_release_val(reqV);
        auto* hdrs = new HxDict();
        dict_put(hdrs, "Content-Type", hx_str_new("application/json"));
        HxVal hdrV = hx_make_obj_val(hdrs);
        hx_http_request_ext(rt, "POST", url, body, &hdrV, 30000, 0, false, out);
        hx_release_val(hdrV);
    });

    add_fn(m, "appeler_ollama", [normalizeMessages](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string model = hx_arg_str(a, n, 0, "modele", "llama3");
        HxVal msgs = hx_nul(); hx_arg_get(a, n, 1, "messages", msgs);
        std::string url = hx_arg_str(a, n, 2, "url", "http://127.0.0.1:11434/api/chat");
        auto* req = new HxDict();
        dict_put(req, "model", hx_str_new(model));
        dict_put(req, "stream", hx_bool(false));
        dict_put(req, "messages", normalizeMessages(msgs, false));
        hx_release_val(msgs);
        HxVal reqV = hx_make_obj_val(req);
        std::string body = hx_json_stringify(reqV, false);
        hx_release_val(reqV);
        auto* hdrs = new HxDict();
        dict_put(hdrs, "Content-Type", hx_str_new("application/json"));
        HxVal hdrV = hx_make_obj_val(hdrs);
        hx_http_request_ext(rt, "POST", url, body, &hdrV, 30000, 0, false, out);
        hx_release_val(hdrV);
    });

    add_fn(m, "analyser_flux_sse", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string raw = hx_arg_str(a, n, 0, "flux", "");
        auto* list = new HxList();
        std::istringstream iss(raw);
        std::string line, curEvent = "message", curData;
        auto flushEv = [&]() {
            if (curData.empty()) return;
            auto* d = new HxDict();
            dict_put(d, "evenement", hx_str_new(curEvent));
            dict_put(d, "donnees", hx_str_new(curData));
            if (curData != "[DONE]" && (!curData.empty() && (curData[0] == '{' || curData[0] == '['))) {
                HxVal j = hx_json_parse_string(rt, curData);
                if (rt->has_exception) { rt->clear_exc(rt); hx_release_val(j); dict_put(d, "json", hx_nul()); }
                else dict_put(d, "json", j);
            } else {
                dict_put(d, "json", hx_nul());
            }
            list->items.push_back(hx_make_obj_val(d));
            curEvent = "message";
            curData.clear();
        };
        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) { flushEv(); continue; }
            if (line.rfind("event:", 0) == 0) {
                curEvent = line.substr(6);
                while (!curEvent.empty() && curEvent.front() == ' ') curEvent.erase(curEvent.begin());
            } else if (line.rfind("data:", 0) == 0) {
                std::string d = line.substr(5);
                if (!d.empty() && d.front() == ' ') d.erase(d.begin());
                if (!curData.empty()) curData += "\n";
                curData += d;
            }
        }
        flushEv();
        hx_assign_out(out, hx_make_obj_val(list));
    });

    add_fn(m, "mcp_appeler", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string cmd = hx_arg_str(a, n, 0, "commande", "");
        std::string tool = hx_arg_str(a, n, 1, "outil", "");
        HxVal argsVal = hx_nul();
        if (!hx_arg_get(a, n, 2, "arguments", argsVal) || argsVal.kind != HX_DICO) {
            hx_release_val(argsVal);
            argsVal = hx_make_obj_val(new HxDict());
        }
        std::string argsJson = hx_json_stringify(argsVal, false);
        hx_release_val(argsVal);

        std::ostringstream reqs;
        reqs << "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2024-11-05\",\"capabilities\":{},\"clientInfo\":{\"name\":\"hexal-ia\",\"version\":\"" HEXAL_VERSION_STR "\"}}}\n";
        reqs << "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n";
        reqs << "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/call\",\"params\":{\"name\":\"" << tool << "\",\"arguments\":" << argsJson << "}}\n";

        std::string respOut;
        if (!runLocalMcpExchange(cmd, reqs.str(), respOut)) {
            hx_raise(rt, "ErreurSysteme", "Impossible de démarrer le serveur MCP : " + cmd);
            return;
        }
        std::istringstream iss(respOut);
        std::string line, lastMatch;
        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.find("\"id\":2") != std::string::npos || line.find("\"id\": 2") != std::string::npos) {
                lastMatch = line;
            }
        }
        if (lastMatch.empty()) {
            auto* d = new HxDict();
            dict_put(d, "ok", hx_bool(false));
            dict_put(d, "sortie_brute", hx_str_new(respOut));
            hx_assign_out(out, hx_make_obj_val(d));
            return;
        }
        HxVal parsed = hx_json_parse_string(rt, lastMatch);
        if (rt->has_exception) { rt->clear_exc(rt); hx_release_val(parsed); hx_assign_out(out, hx_str_new(lastMatch)); return; }
        hx_assign_out(out, parsed);
    });
    return hx_make_obj_val(m);
}
