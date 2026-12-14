#include "runtime/hx_internal.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <random>
#include <regex>
#include <sstream>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <winhttp.h>
#include <bcrypt.h>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")
#else
#include <arpa/inet.h>
#include <cerrno>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

#ifdef _WIN32
using HxNativeSocket = SOCKET;
#else
using HxNativeSocket = int;
#endif

static void add_fn(HxObject* mod, const std::string& name,
                   std::function<void(HxRuntimeAPI*, const HxVal*, int64_t, HxVal*)> fn) {
    mod->fields[name] = hx_native_fn_new(mod->class_name + "." + name, std::move(fn));
    mod->field_order.push_back(name);
}

static std::string need_str_net(HxRuntimeAPI* rt, const HxVal* args, int64_t argc, int64_t idx, const char* fn) {
    if (idx >= argc) { hx_raise(rt, "ErreurValeur", std::string(fn) + "() manque un argument."); return ""; }
    if (args[idx].kind != HX_TEXTE) { hx_raise(rt, "ErreurType", std::string(fn) + "() attend un texte."); return ""; }
    return static_cast<HxString*>(args[idx].as.obj)->data;
}

// ============================================================================
// Sockets lifecycle & HxHttpServerObj
// ============================================================================

static void ensure_sockets_init() {
#ifdef _WIN32
    static bool initialized = false;
    static std::mutex mtx;
    std::lock_guard<std::mutex> lk(mtx);
    if (!initialized) {
        WSADATA wsa{};
        WSAStartup(MAKEWORD(2, 2), &wsa);
        initialized = true;
    }
#endif
}

static void close_sock(intptr_t s) {
    if (s == -1) return;
#ifdef _WIN32
    closesocket(static_cast<SOCKET>(s));
#else
    close(static_cast<int>(s));
#endif
}

static int send_sock(intptr_t s, const char* buf, int len) {
#ifdef _WIN32
    return send(static_cast<SOCKET>(s), buf, len, 0);
#else
    return static_cast<int>(send(static_cast<int>(s), buf, static_cast<size_t>(len), 0));
#endif
}

static int recv_sock(intptr_t s, char* buf, int len) {
#ifdef _WIN32
    return recv(static_cast<SOCKET>(s), buf, len, 0);
#else
    return static_cast<int>(recv(static_cast<int>(s), buf, static_cast<size_t>(len), 0));
#endif
}

HxHttpServerObj::~HxHttpServerObj() {
    if (open && listen_socket != -1) {
        close_sock(listen_socket);
        listen_socket = -1;
        open = false;
    }
}

// ============================================================================
// Module: reseau (HTTP client + HTTP server)
// ============================================================================

struct ParsedUrl {
    bool is_https = false;
    std::string host;
    int port = 80;
    std::string path = "/";
    bool valid = false;
};

static ParsedUrl parse_url(const std::string& url) {
    ParsedUrl u;
    size_t pos = 0;
    if (url.rfind("https://", 0) == 0) { u.is_https = true; u.port = 443; pos = 8; }
    else if (url.rfind("http://", 0) == 0) { u.is_https = false; u.port = 80; pos = 7; }
    else return u;

    size_t slash = url.find('/', pos);
    std::string authority = (slash == std::string::npos) ? url.substr(pos) : url.substr(pos, slash - pos);
    u.path = (slash == std::string::npos) ? "/" : url.substr(slash);

    size_t colon = authority.rfind(':');
    if (colon != std::string::npos) {
        u.host = authority.substr(0, colon);
        try { u.port = std::stoi(authority.substr(colon + 1)); } catch (...) { return u; }
    } else {
        u.host = authority;
    }
    u.valid = !u.host.empty() && u.port > 0 && u.port <= 65535;
    return u;
}

#ifdef _WIN32
static std::wstring utf8_to_wide(const std::string& s) {
    if (s.empty()) return {};
    int sz = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(sz), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), sz);
    return w;
}

static std::string wide_to_utf8(const std::wstring& w) {
    if (w.empty()) return {};
    int sz = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(sz), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), sz, nullptr, nullptr);
    return s;
}
#endif

static std::string url_encode_comp(const std::string& s) {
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

static HxVal make_http_err_dict(const std::string& errMsg) {
    auto* res = new HxDict();
    auto put = [&](const char* k, HxVal v) { HxVal kv = hx_str_new(k); hx_dict_set(res, kv, v); hx_release_val(kv); hx_release_val(v); };
    put("statut", hx_int(0));
    put("ok", hx_bool(false));
    put("succes", hx_bool(false));
    put("erreur", hx_str_new(errMsg));
    put("corps", hx_str_new(""));
    put("entetes", hx_make_obj_val(new HxDict()));
    return hx_make_obj_val(res);
}

void hx_http_request_ext(HxRuntimeAPI* rt, const std::string& method, const std::string& url,
                         const std::string& body, const HxVal* headersVal,
                         int timeoutMs, int retries, bool raiseOnNetErr, HxVal* out) {
    ParsedUrl u = parse_url(url);
    if (!u.valid) {
        if (raiseOnNetErr) hx_raise(rt, "ErreurReseau", "URL invalide : '" + url + "'.");
        else hx_assign_out(out, make_http_err_dict("URL invalide : '" + url + "'."));
        return;
    }
    int maxAttempts = std::max(1, retries + 1);
    int toMs = timeoutMs > 0 ? timeoutMs : 15000;
    (void)toMs;
    std::string lastErr;

    for (int attempt = 0; attempt < maxAttempts; ++attempt) {
        if (attempt > 0) std::this_thread::sleep_for(std::chrono::milliseconds(150 * attempt));
#ifdef _WIN32
        HINTERNET hSession = WinHttpOpen(L"HEXAL/3.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                         WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!hSession) { lastErr = "Impossible d'initialiser WinHTTP."; continue; }
        WinHttpSetTimeouts(hSession, toMs, toMs, toMs, toMs);

        std::wstring whost = utf8_to_wide(u.host);
        HINTERNET hConnect = WinHttpConnect(hSession, whost.c_str(), static_cast<INTERNET_PORT>(u.port), 0);
        if (!hConnect) {
            WinHttpCloseHandle(hSession);
            lastErr = "Connexion impossible vers '" + u.host + ":" + std::to_string(u.port) + "'.";
            continue;
        }

        std::wstring wmethod = utf8_to_wide(method);
        std::wstring wpath = utf8_to_wide(u.path);
        DWORD flags = u.is_https ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET hRequest = WinHttpOpenRequest(hConnect, wmethod.c_str(), wpath.c_str(), nullptr,
                                                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (!hRequest) {
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            lastErr = "Impossible de créer la requête HTTP.";
            continue;
        }

        if (headersVal && headersVal->kind == HX_DICO) {
            auto* d = static_cast<HxDict*>(headersVal->as.obj);
            for (const auto& kv : d->entries) {
                std::wstring h = utf8_to_wide(hx_val_to_string(kv.first) + ": " + hx_val_to_string(kv.second));
                WinHttpAddRequestHeaders(hRequest, h.c_str(), static_cast<DWORD>(h.size()),
                                         WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
            }
        }

        BOOL sent = WinHttpSendRequest(
            hRequest, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
            body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data()),
            static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0);
        if (!sent || !WinHttpReceiveResponse(hRequest, nullptr)) {
            DWORD err = GetLastError();
            WinHttpCloseHandle(hRequest);
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);
            lastErr = "Échec de la requête HTTP vers '" + url + "' (code Windows " + std::to_string(err) + ").";
            continue;
        }

        DWORD statusCode = 0;
        DWORD statusSize = sizeof(statusCode);
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);

        auto* respHeaders = new HxDict();
        DWORD rawHdrSize = 0;
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
                            nullptr, &rawHdrSize, WINHTTP_NO_HEADER_INDEX);
        if (rawHdrSize > 0) {
            std::wstring rawHdr(rawHdrSize / sizeof(wchar_t), L'\0');
            if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_RAW_HEADERS_CRLF, WINHTTP_HEADER_NAME_BY_INDEX,
                                    rawHdr.data(), &rawHdrSize, WINHTTP_NO_HEADER_INDEX)) {
                std::istringstream iss(wide_to_utf8(rawHdr));
                std::string line;
                bool first = true;
                while (std::getline(iss, line)) {
                    if (!line.empty() && line.back() == '\r') line.pop_back();
                    if (first) { first = false; continue; }
                    size_t col = line.find(':');
                    if (col != std::string::npos) {
                        std::string k = line.substr(0, col);
                        std::string v = line.substr(col + 1);
                        while (!v.empty() && v.front() == ' ') v.erase(v.begin());
                        HxVal kv = hx_str_new(k), vv = hx_str_new(v);
                        hx_dict_set(respHeaders, kv, vv);
                        hx_release_val(kv); hx_release_val(vv);
                    }
                }
            }
        }

        std::string respBody;
        if (method != "HEAD") {
            DWORD avail = 0;
            while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
                std::string chunk(avail, '\0');
                DWORD readBytes = 0;
                if (WinHttpReadData(hRequest, chunk.data(), avail, &readBytes)) {
                    respBody.append(chunk.data(), readBytes);
                } else {
                    break;
                }
            }
        }

        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);

        bool ok = (statusCode >= 200 && statusCode < 300);
        auto* res = new HxDict();
        auto put = [&](const char* k, HxVal v) { HxVal kv = hx_str_new(k); hx_dict_set(res, kv, v); hx_release_val(kv); hx_release_val(v); };
        put("statut", hx_int(static_cast<int64_t>(statusCode)));
        put("ok", hx_bool(ok));
        put("succes", hx_bool(ok));
        put("erreur", hx_str_new(ok ? "" : ("HTTP " + std::to_string(statusCode))));
        put("corps", hx_str_new(respBody));
        put("entetes", hx_make_obj_val(respHeaders));
        hx_assign_out(out, hx_make_obj_val(res));
        return;
#else
        if (u.is_https) {
            lastErr = "HTTPS natif utilise WinHTTP sous Windows (HTTP direct supporté sur POSIX).";
            break;
        }
        struct addrinfo hints{}, *addr = nullptr;
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(u.host.c_str(), std::to_string(u.port).c_str(), &hints, &addr) != 0 || !addr) {
            lastErr = "Résolution DNS échouée pour '" + u.host + "'.";
            continue;
        }
        int fd = socket(addr->ai_family, addr->ai_socktype, addr->ai_protocol);
        if (fd < 0 || connect(fd, addr->ai_addr, addr->ai_addrlen) != 0) {
            if (fd >= 0) close(fd);
            freeaddrinfo(addr);
            lastErr = "Connexion impossible vers '" + u.host + "'.";
            continue;
        }
        freeaddrinfo(addr);
        std::ostringstream req;
        req << method << " " << u.path << " HTTP/1.1\r\nHost: " << u.host << "\r\nUser-Agent: HEXAL/3.1\r\nConnection: close\r\n";
        if (!body.empty()) req << "Content-Length: " << body.size() << "\r\n";
        if (headersVal && headersVal->kind == HX_DICO) {
            for (const auto& kv : static_cast<HxDict*>(headersVal->as.obj)->entries)
                req << hx_val_to_string(kv.first) << ": " << hx_val_to_string(kv.second) << "\r\n";
        }
        req << "\r\n" << body;
        std::string reqStr = req.str();
        send(fd, reqStr.data(), reqStr.size(), 0);
        std::string raw;
        char buf[4096];
        ssize_t r;
        while ((r = recv(fd, buf, sizeof(buf), 0)) > 0) raw.append(buf, static_cast<size_t>(r));
        close(fd);
        size_t hdrEnd = raw.find("\r\n\r\n");
        std::string hdrPart = hdrEnd != std::string::npos ? raw.substr(0, hdrEnd) : raw;
        std::string bodyPart = (method != "HEAD" && hdrEnd != std::string::npos) ? raw.substr(hdrEnd + 4) : "";
        int statusCode = 0;
        auto* respHeaders = new HxDict();
        {
            std::istringstream iss(hdrPart);
            std::string firstLine;
            if (std::getline(iss, firstLine)) {
                std::istringstream fl(firstLine);
                std::string proto;
                fl >> proto >> statusCode;
            }
            std::string hline;
            while (std::getline(iss, hline)) {
                if (!hline.empty() && hline.back() == '\r') hline.pop_back();
                size_t col = hline.find(':');
                if (col != std::string::npos) {
                    std::string hk = hline.substr(0, col);
                    std::string hv = hline.substr(col + 1);
                    while (!hv.empty() && hv.front() == ' ') hv.erase(hv.begin());
                    HxVal k = hx_str_new(hk), v = hx_str_new(hv);
                    hx_dict_set(respHeaders, k, v);
                    hx_release_val(k); hx_release_val(v);
                }
            }
        }
        // Decode HTTP/1.1 Transfer-Encoding: chunked on POSIX sockets
        {
            std::string lowHdr = hdrPart;
            for (auto& ch : lowHdr) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            if (lowHdr.find("transfer-encoding:") != std::string::npos &&
                lowHdr.find("chunked") != std::string::npos) {
                std::string decoded;
                size_t pos = 0;
                while (pos < bodyPart.size()) {
                    size_t lineEnd = bodyPart.find("\r\n", pos);
                    if (lineEnd == std::string::npos) break;
                    std::string lenHex = bodyPart.substr(pos, lineEnd - pos);
                    size_t semi = lenHex.find(';');
                    if (semi != std::string::npos) lenHex = lenHex.substr(0, semi);
                    size_t chunkLen = 0;
                    try { chunkLen = std::stoull(lenHex, nullptr, 16); } catch (...) { break; }
                    pos = lineEnd + 2;
                    if (chunkLen == 0) break;
                    if (pos + chunkLen > bodyPart.size()) {
                        decoded.append(bodyPart.data() + pos, bodyPart.size() - pos);
                        break;
                    }
                    decoded.append(bodyPart.data() + pos, chunkLen);
                    pos += chunkLen;
                    if (pos + 2 <= bodyPart.size() && bodyPart[pos] == '\r' && bodyPart[pos + 1] == '\n') pos += 2;
                }
                bodyPart = std::move(decoded);
            }
        }
        bool ok = (statusCode >= 200 && statusCode < 300);
        auto* res = new HxDict();
        auto put = [&](const char* k, HxVal v) { HxVal kv = hx_str_new(k); hx_dict_set(res, kv, v); hx_release_val(kv); hx_release_val(v); };
        put("statut", hx_int(statusCode));
        put("ok", hx_bool(ok));
        put("succes", hx_bool(ok));
        put("erreur", hx_str_new(ok ? "" : ("HTTP " + std::to_string(statusCode))));
        put("corps", hx_str_new(bodyPart));
        put("entetes", hx_make_obj_val(respHeaders));
        hx_assign_out(out, hx_make_obj_val(res));
        return;
#endif
    }
    if (raiseOnNetErr) hx_raise(rt, "ErreurReseau", lastErr);
    else hx_assign_out(out, make_http_err_dict(lastErr));
}

static void do_http_request(HxRuntimeAPI* rt, const std::string& method, const std::string& url,
                            const std::string& body, const HxVal* headersVal, HxVal* out) {
    hx_http_request_ext(rt, method, url, body, headersVal, 15000, 0, true, out);
}

static void dispatch_http_verb(HxRuntimeAPI* rt, const std::string& method, bool hasBodyPosArg,
                               const HxVal* a, int64_t n, HxVal* out) {
    int64_t pc = hx_arg_pos_count(a, n);
    std::string url = hx_arg_str(a, n, 0, "url", "");
    if (url.empty()) { hx_raise(rt, "ErreurValeur", "URL HTTP attendue."); return; }

    // Append query params if provided
    HxVal paramsVal = hx_nul();
    if (hx_arg_get(a, n, -1, "params", paramsVal) && paramsVal.kind == HX_DICO) {
        auto* pd = static_cast<HxDict*>(paramsVal.as.obj);
        std::string qs;
        for (size_t i = 0; i < pd->entries.size(); ++i) {
            if (i) qs += "&";
            qs += url_encode_comp(hx_val_to_string(pd->entries[i].first)) + "=" +
                  url_encode_comp(hx_val_to_string(pd->entries[i].second));
        }
        if (!qs.empty()) url += (url.find('?') == std::string::npos ? "?" : "&") + qs;
    }
    hx_release_val(paramsVal);

    // Prepare headers dict
    auto* hdrs = new HxDict();
    HxVal hdrIn = hx_nul();
    int hdrPos = hasBodyPosArg ? 2 : 1;
    if (hx_arg_get(a, n, hdrPos, "entetes", hdrIn) && hdrIn.kind == HX_DICO) {
        for (const auto& kv : static_cast<HxDict*>(hdrIn.as.obj)->entries) {
            hx_dict_set(hdrs, kv.first, kv.second);
        }
    }
    hx_release_val(hdrIn);

    // Cookies header
    HxVal cookiesVal = hx_nul();
    if (hx_arg_get(a, n, -1, "cookies", cookiesVal) && cookiesVal.kind == HX_DICO) {
        std::string ck;
        auto* cd = static_cast<HxDict*>(cookiesVal.as.obj);
        for (size_t i = 0; i < cd->entries.size(); ++i) {
            if (i) ck += "; ";
            ck += hx_val_to_string(cd->entries[i].first) + "=" + hx_val_to_string(cd->entries[i].second);
        }
        if (!ck.empty()) {
            HxVal k = hx_str_new("Cookie"), v = hx_str_new(ck);
            hx_dict_set(hdrs, k, v);
            hx_release_val(k); hx_release_val(v);
        }
    }
    hx_release_val(cookiesVal);

    // Body: json > formulaire > multipart > positional/kwarg corps
    std::string body;
    HxVal jv = hx_nul(), fv = hx_nul(), mv = hx_nul();
    if (hx_arg_get(a, n, -1, "json", jv)) {
        body = hx_json_stringify(jv, false);
        HxVal k = hx_str_new("Content-Type"), v = hx_str_new("application/json; charset=utf-8");
        hx_dict_set(hdrs, k, v);
        hx_release_val(k); hx_release_val(v);
        hx_release_val(jv);
    } else if (hx_arg_get(a, n, -1, "formulaire", fv) && fv.kind == HX_DICO) {
        auto* fd = static_cast<HxDict*>(fv.as.obj);
        for (size_t i = 0; i < fd->entries.size(); ++i) {
            if (i) body += "&";
            body += url_encode_comp(hx_val_to_string(fd->entries[i].first)) + "=" +
                    url_encode_comp(hx_val_to_string(fd->entries[i].second));
        }
        HxVal k = hx_str_new("Content-Type"), v = hx_str_new("application/x-www-form-urlencoded");
        hx_dict_set(hdrs, k, v);
        hx_release_val(k); hx_release_val(v);
        hx_release_val(fv);
    } else if (hx_arg_get(a, n, -1, "multipart", mv) && mv.kind == HX_DICO) {
        const std::string boundary = "----HexalBoundary300";
        auto* md = static_cast<HxDict*>(mv.as.obj);
        for (const auto& kv : md->entries) {
            body += "--" + boundary + "\r\n";
            body += "Content-Disposition: form-data; name=\"" + hx_val_to_string(kv.first) + "\"\r\n\r\n";
            body += hx_val_to_string(kv.second) + "\r\n";
        }
        body += "--" + boundary + "--\r\n";
        HxVal k = hx_str_new("Content-Type"), v = hx_str_new("multipart/form-data; boundary=" + boundary);
        hx_dict_set(hdrs, k, v);
        hx_release_val(k); hx_release_val(v);
        hx_release_val(mv);
    } else if (hasBodyPosArg) {
        HxVal bv = hx_nul();
        if (hx_arg_get(a, n, 1, "corps", bv)) {
            body = hx_val_to_string(bv);
            hx_release_val(bv);
        }
    } else {
        HxVal bv = hx_nul();
        if (hx_arg_get(a, n, -1, "corps", bv)) {
            body = hx_val_to_string(bv);
            hx_release_val(bv);
        }
    }

    int timeoutMs = static_cast<int>(hx_arg_int(a, n, -1, "timeout_ms", 15000));
    int retries = static_cast<int>(hx_arg_int(a, n, -1, "retries", 0));
    bool raiseErr = hx_arg_bool(a, n, -1, "lever_erreur", true);
    HxVal hdrVal = hx_make_obj_val(hdrs);
    hx_http_request_ext(rt, method, url, body, &hdrVal, timeoutMs, retries, raiseErr, out);
    hx_release_val(hdrVal);
    (void)pc;
}

static bool serve_one_http_conn(HxRuntimeAPI* rt, HxHttpServerObj* srv, const HxVal& handler) {
    if (!srv || !srv->open || srv->listen_socket == -1) {
        hx_raise(rt, "ErreurReseau", "Serveur HTTP fermé.");
        return false;
    }
    sockaddr_in cli{};
    socklen_t cliLen = sizeof(cli);
#ifdef _WIN32
    SOCKET cfd = accept(static_cast<SOCKET>(srv->listen_socket), reinterpret_cast<sockaddr*>(&cli), &cliLen);
    if (cfd == INVALID_SOCKET) return false;
#else
    int cfd = accept(static_cast<int>(srv->listen_socket), reinterpret_cast<sockaddr*>(&cli), &cliLen);
    if (cfd < 0) return false;
#endif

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
                std::string hdrs = hexal::utf8ToLower(raw.substr(0, headerEnd));
                size_t clPos = hdrs.find("content-length:");
                if (clPos != std::string::npos) {
                    size_t endL = hdrs.find("\r\n", clPos);
                    try { contentLen = std::stoull(hdrs.substr(clPos + 15, endL - (clPos + 15))); } catch (...) {}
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
        {
            std::istringstream rl(reqLine);
            rl >> method >> fullPath;
        }
        std::string line;
        while (std::getline(iss, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            size_t col = line.find(':');
            if (col != std::string::npos) {
                std::string k = line.substr(0, col);
                std::string v = line.substr(col + 1);
                while (!v.empty() && v.front() == ' ') v.erase(v.begin());
                HxVal kv = hx_str_new(k), vv = hx_str_new(v);
                hx_dict_set(reqHeaders, kv, vv);
                hx_release_val(kv); hx_release_val(vv);
            }
        }
        reqBody = raw.substr(headerEnd + 4, contentLen);
    }

    std::string path = fullPath, query;
    size_t qpos = fullPath.find('?');
    if (qpos != std::string::npos) { path = fullPath.substr(0, qpos); query = fullPath.substr(qpos + 1); }

    auto* reqDict = new HxDict();
    auto putReq = [&](const char* k, HxVal v) { HxVal kv = hx_str_new(k); hx_dict_set(reqDict, kv, v); hx_release_val(kv); hx_release_val(v); };
    putReq("methode", hx_str_new(method));
    putReq("chemin", hx_str_new(path));
    putReq("requete", hx_str_new(query));
    putReq("corps", hx_str_new(reqBody));
    putReq("entetes", hx_make_obj_val(reqHeaders));

    HxVal reqVal = hx_make_obj_val(reqDict);
    HxVal respVal = hx_nul();
    rt->call_val(rt, &handler, &reqVal, 1, &respVal);
    hx_release_val(reqVal);

    int status = 200;
    std::string respBody;
    std::string contentType = "text/plain; charset=utf-8";
    std::string extraHeaders;
    if (rt->has_exception) {
        status = 500;
        respBody = "Erreur interne du serveur";
    } else if (respVal.kind == HX_DICO) {
        auto* rd = static_cast<HxDict*>(respVal.as.obj);
        HxVal ks = hx_str_new("statut"), kc = hx_str_new("corps"), kt = hx_str_new("type"), ke = hx_str_new("entetes");
        HxVal v = hx_nul();
        if (hx_dict_get(rd, ks, v)) { int64_t sc = 200; hx_val_as_int(v, sc); status = static_cast<int>(sc); hx_release_val(v); }
        if (hx_dict_get(rd, kc, v)) { respBody = hx_val_to_string(v); hx_release_val(v); }
        if (hx_dict_get(rd, kt, v)) { contentType = hx_val_to_string(v); hx_release_val(v); }
        if (hx_dict_get(rd, ke, v) && v.kind == HX_DICO) {
            for (const auto& kv : static_cast<HxDict*>(v.as.obj)->entries) {
                extraHeaders += hx_val_to_string(kv.first) + ": " + hx_val_to_string(kv.second) + "\r\n";
            }
            hx_release_val(v);
        }
        hx_release_val(ks); hx_release_val(kc); hx_release_val(kt); hx_release_val(ke);
    } else {
        respBody = hx_val_to_string(respVal);
    }
    hx_release_val(respVal);

    const char* reason = (status == 200) ? "OK" : (status == 201 ? "Created" : (status == 404 ? "Not Found" : (status == 400 ? "Bad Request" : (status == 500 ? "Internal Server Error" : "OK"))));
    std::ostringstream httpResp;
    httpResp << "HTTP/1.1 " << status << " " << reason << "\r\n"
             << "Content-Type: " << contentType << "\r\n"
             << "Content-Length: " << respBody.size() << "\r\n"
             << "Connection: close\r\n"
             << extraHeaders << "\r\n" << respBody;
    std::string outStr = httpResp.str();
    send(cfd, outStr.data(), static_cast<int>(outStr.size()), 0);
    close_sock(static_cast<intptr_t>(cfd));
    return true;
}

HxVal hx_build_mod_reseau(HxRuntimeAPI*) {
    auto* m = new HxObject("reseau", true);
    add_fn(m, "get", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        dispatch_http_verb(rt, "GET", false, a, n, out);
    });
    add_fn(m, "post", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        dispatch_http_verb(rt, "POST", true, a, n, out);
    });
    add_fn(m, "put", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        dispatch_http_verb(rt, "PUT", true, a, n, out);
    });
    add_fn(m, "patch", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        dispatch_http_verb(rt, "PATCH", true, a, n, out);
    });
    add_fn(m, "supprimer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        dispatch_http_verb(rt, "DELETE", false, a, n, out);
    });
    add_fn(m, "head", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        dispatch_http_verb(rt, "HEAD", false, a, n, out);
    });
    add_fn(m, "options", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        dispatch_http_verb(rt, "OPTIONS", false, a, n, out);
    });
    add_fn(m, "requete", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string meth = need_str_net(rt, a, n, 0, "reseau.requete");
        if (rt->has_exception) return;
        dispatch_http_verb(rt, meth, true, a + 1, n - 1, out);
    });
    add_fn(m, "get_async", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string url = need_str_net(rt, a, n, 0, "reseau.get_async"); if (rt->has_exception) return;
        HxVal hdrCopy = (n >= 2) ? a[1] : hx_nul();
        hx_retain_val(hdrCopy);
        HxRuntimeAPI parentRt = *rt;
        auto* task = new HxTask();
        task->worker = std::thread([task, url, hdrCopy, parentRt]() mutable {
            HxRuntimeAPI thRt = parentRt;
            thRt.has_exception = 0;
            thRt.thread_ctx = new HxThreadCtx();
            HxVal res = hx_nul();
            do_http_request(&thRt, "GET", url, "", hdrCopy.kind == HX_DICO ? &hdrCopy : nullptr, &res);
            {
                std::lock_guard<std::mutex> lk(task->mtx);
                if (thRt.has_exception) {
                    task->had_error = true;
                    thRt.get_exc(&thRt, &task->error);
                    hx_release_val(res);
                } else {
                    task->result = res;
                }
                task->finished = true;
            }
            task->cv.notify_all();
            hx_release_val(hdrCopy);
            delete static_cast<HxThreadCtx*>(thRt.thread_ctx);
        });
        hx_assign_out(out, hx_make_obj_val(task));
    });
    add_fn(m, "post_async", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string url = need_str_net(rt, a, n, 0, "reseau.post_async");
        std::string body = (n >= 2 && !rt->has_exception) ? hx_val_to_string(a[1]) : "";
        if (rt->has_exception) return;
        HxVal hdrCopy = (n >= 3) ? a[2] : hx_nul();
        hx_retain_val(hdrCopy);
        HxRuntimeAPI parentRt = *rt;
        auto* task = new HxTask();
        task->worker = std::thread([task, url, body, hdrCopy, parentRt]() mutable {
            HxRuntimeAPI thRt = parentRt;
            thRt.has_exception = 0;
            thRt.thread_ctx = new HxThreadCtx();
            HxVal res = hx_nul();
            do_http_request(&thRt, "POST", url, body, hdrCopy.kind == HX_DICO ? &hdrCopy : nullptr, &res);
            {
                std::lock_guard<std::mutex> lk(task->mtx);
                if (thRt.has_exception) {
                    task->had_error = true;
                    thRt.get_exc(&thRt, &task->error);
                    hx_release_val(res);
                } else {
                    task->result = res;
                }
                task->finished = true;
            }
            task->cv.notify_all();
            hx_release_val(hdrCopy);
            delete static_cast<HxThreadCtx*>(thRt.thread_ctx);
        });
        hx_assign_out(out, hx_make_obj_val(task));
    });
    add_fn(m, "telecharger", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string url = need_str_net(rt, a, n, 0, "reseau.telecharger");
        std::string dest = rt->has_exception ? "" : need_str_net(rt, a, n, 1, "reseau.telecharger");
        if (rt->has_exception) return;
        HxVal resp = hx_nul();
        do_http_request(rt, "GET", url, "", n >= 3 ? &a[2] : nullptr, &resp);
        if (rt->has_exception) { hx_release_val(resp); return; }
        auto* rd = static_cast<HxDict*>(resp.as.obj);
        HxVal kc = hx_str_new("corps"), ks = hx_str_new("statut");
        HxVal bodyVal = hx_nul(), stVal = hx_nul();
        hx_dict_get(rd, kc, bodyVal);
        hx_dict_get(rd, ks, stVal);
        std::string content = bodyVal.kind == HX_TEXTE ? static_cast<HxString*>(bodyVal.as.obj)->data : "";
        std::ofstream f(std::filesystem::u8path(dest), std::ios::binary | std::ios::trunc);
        if (!f) {
            hx_release_val(kc); hx_release_val(ks); hx_release_val(bodyVal); hx_release_val(stVal); hx_release_val(resp);
            hx_raise(rt, "ErreurFichier", "Impossible d'enregistrer le téléchargement dans '" + dest + "'.");
            return;
        }
        f.write(content.data(), static_cast<std::streamsize>(content.size()));
        auto* info = new HxDict();
        auto put = [&](const char* k, HxVal v) { HxVal kv = hx_str_new(k); hx_dict_set(info, kv, v); hx_release_val(kv); hx_release_val(v); };
        put("chemin", hx_str_new(dest));
        put("octets", hx_int(static_cast<int64_t>(content.size())));
        put("statut", stVal); // transfer ref
        hx_release_val(kc); hx_release_val(ks); hx_release_val(bodyVal); hx_release_val(resp);
        hx_assign_out(out, hx_make_obj_val(info));
    });
    // --- Real RFC 6455 WebSocket client ---
    struct WsConn {
        intptr_t sock = -1;
        bool open = false;
        ~WsConn() { if (open && sock != -1) { close_sock(sock); sock = -1; open = false; } }
    };
    add_fn(m, "ws_connecter", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string url = need_str_net(rt, a, n, 0, "reseau.ws_connecter"); if (rt->has_exception) return;
        std::string norm = url;
        if (norm.rfind("ws://", 0) == 0) norm = "http://" + norm.substr(5);
        else if (norm.rfind("wss://", 0) == 0) {
            hx_raise(rt, "ErreurReseau", "WebSocket TLS (wss://) nécessite un proxy ou QtWebSockets; utilisez ws:// pour les connexions directes.");
            return;
        }
        ParsedUrl u = parse_url(norm);
        if (!u.valid) { hx_raise(rt, "ErreurReseau", "URL WebSocket invalide : '" + url + "'."); return; }
        ensure_sockets_init();
        addrinfo hints{}, *resAddr = nullptr;
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(u.host.c_str(), std::to_string(u.port).c_str(), &hints, &resAddr) != 0 || !resAddr) {
            hx_raise(rt, "ErreurReseau", "Hôte WebSocket introuvable : '" + u.host + "'.");
            return;
        }
        intptr_t fd = -1;
#ifdef _WIN32
        SOCKET s = socket(resAddr->ai_family, resAddr->ai_socktype, resAddr->ai_protocol);
        if (s == INVALID_SOCKET || connect(s, resAddr->ai_addr, static_cast<int>(resAddr->ai_addrlen)) != 0) {
            if (s != INVALID_SOCKET) closesocket(s);
            freeaddrinfo(resAddr);
            hx_raise(rt, "ErreurReseau", "Connexion WebSocket impossible vers '" + url + "'.");
            return;
        }
        fd = static_cast<intptr_t>(s);
#else
        int s = socket(resAddr->ai_family, resAddr->ai_socktype, resAddr->ai_protocol);
        if (s < 0 || connect(s, resAddr->ai_addr, resAddr->ai_addrlen) != 0) {
            if (s >= 0) close(s);
            freeaddrinfo(resAddr);
            hx_raise(rt, "ErreurReseau", "Connexion WebSocket impossible vers '" + url + "'.");
            return;
        }
        fd = static_cast<intptr_t>(s);
#endif
        freeaddrinfo(resAddr);
        // RFC 6455 Opening Handshake
        std::string keyB64 = "dGhlIHNhbXBsZSBub25jZQ==";
        std::ostringstream req;
        req << "GET " << u.path << " HTTP/1.1\r\n"
            << "Host: " << u.host << ":" << u.port << "\r\n"
            << "Upgrade: websocket\r\n"
            << "Connection: Upgrade\r\n"
            << "Sec-WebSocket-Key: " << keyB64 << "\r\n"
            << "Sec-WebSocket-Version: 13\r\n\r\n";
        std::string reqStr = req.str();
        send_sock(fd, reqStr.data(), static_cast<int>(reqStr.size()));
        std::string hdr;
        char ch = 0;
        while (hdr.find("\r\n\r\n") == std::string::npos && hdr.size() < 8192) {
            int r = recv_sock(fd, &ch, 1);
            if (r <= 0) break;
            hdr.push_back(ch);
        }
        if (hdr.find(" 101 ") == std::string::npos) {
            close_sock(fd);
            hx_raise(rt, "ErreurReseau", "Échec du handshake WebSocket (réponse non-101).");
            return;
        }
        auto* ws = new WsConn();
        ws->sock = fd;
        ws->open = true;
        auto* h = new HxHandleObj(
            "WebSocket", ws,
            [](void* p) { delete static_cast<WsConn*>(p); },
            [](HxRuntimeAPI* crt, void* p, const char*, const char* meth, const HxVal* ma, int64_t mn, HxVal* mout) -> int {
            auto* c = static_cast<WsConn*>(p);
            std::string mm(meth);
            if (mm == "fermer") {
                if (c->open) {
                    unsigned char closeFrame[6] = {0x88, 0x80, 0x12, 0x34, 0x56, 0x78};
                    send_sock(c->sock, reinterpret_cast<const char*>(closeFrame), 6);
                    close_sock(c->sock); c->sock = -1; c->open = false;
                }
                hx_assign_out(mout, hx_nul());
                return 1;
            }
            if (mm == "envoyer") {
                if (!c->open) { hx_raise(crt, "ErreurReseau", "WebSocket fermé."); return 1; }
                std::string msg = mn >= 1 ? hx_val_to_string(ma[0]) : "";
                std::vector<unsigned char> frame;
                frame.push_back(0x81); // FIN + Text opcode
                unsigned char mask[4] = {0x37, 0xfa, 0x21, 0x3d};
                if (msg.size() < 126) {
                    frame.push_back(static_cast<unsigned char>(0x80 | msg.size()));
                } else if (msg.size() <= 65535) {
                    frame.push_back(0x80 | 126);
                    frame.push_back(static_cast<unsigned char>((msg.size() >> 8) & 0xFF));
                    frame.push_back(static_cast<unsigned char>(msg.size() & 0xFF));
                } else {
                    frame.push_back(0x80 | 127);
                    uint64_t sz = msg.size();
                    for (int i = 7; i >= 0; --i) frame.push_back(static_cast<unsigned char>((sz >> (i * 8)) & 0xFF));
                }
                for (int i = 0; i < 4; ++i) frame.push_back(mask[i]);
                for (size_t i = 0; i < msg.size(); ++i) frame.push_back(static_cast<unsigned char>(msg[i]) ^ mask[i & 3]);
                int sent = send_sock(c->sock, reinterpret_cast<const char*>(frame.data()), static_cast<int>(frame.size()));
                hx_assign_out(mout, hx_bool(sent == static_cast<int>(frame.size())));
                return 1;
            }
            if (mm == "recevoir") {
                if (!c->open) { hx_raise(crt, "ErreurReseau", "WebSocket fermé."); return 1; }
                auto recvExact = [&](unsigned char* dst, size_t len) -> bool {
                    size_t got = 0;
                    while (got < len) {
                        int r = recv_sock(c->sock, reinterpret_cast<char*>(dst + got), static_cast<int>(len - got));
                        if (r <= 0) return false;
                        got += static_cast<size_t>(r);
                    }
                    return true;
                };
                while (true) {
                    unsigned char h2[2];
                    if (!recvExact(h2, 2)) { c->open = false; hx_assign_out(mout, hx_str_new("")); return 1; }
                    unsigned char opcode = h2[0] & 0x0F;
                    bool masked = (h2[1] & 0x80) != 0;
                    uint64_t plen = h2[1] & 0x7F;
                    if (plen == 126) {
                        unsigned char ext[2]; if (!recvExact(ext, 2)) { hx_assign_out(mout, hx_str_new("")); return 1; }
                        plen = (uint64_t(ext[0]) << 8) | ext[1];
                    } else if (plen == 127) {
                        unsigned char ext[8]; if (!recvExact(ext, 8)) { hx_assign_out(mout, hx_str_new("")); return 1; }
                        plen = 0; for (int i = 0; i < 8; ++i) plen = (plen << 8) | ext[i];
                    }
                    unsigned char maskKey[4] = {0, 0, 0, 0};
                    if (masked && !recvExact(maskKey, 4)) { hx_assign_out(mout, hx_str_new("")); return 1; }
                    std::string payload(static_cast<size_t>(plen), '\0');
                    if (plen > 0 && !recvExact(reinterpret_cast<unsigned char*>(payload.data()), static_cast<size_t>(plen))) {
                        hx_assign_out(mout, hx_str_new("")); return 1;
                    }
                    if (masked) for (size_t i = 0; i < payload.size(); ++i) payload[i] ^= static_cast<char>(maskKey[i & 3]);
                    if (opcode == 0x08) { // Close
                        close_sock(c->sock); c->sock = -1; c->open = false;
                        hx_assign_out(mout, hx_str_new("")); return 1;
                    }
                    if (opcode == 0x09) { // Ping -> Pong
                        std::vector<unsigned char> pong = {0x8A, static_cast<unsigned char>(0x80 | std::min<size_t>(payload.size(), 125)), 0, 0, 0, 0};
                        for (size_t i = 0; i < std::min<size_t>(payload.size(), 125); ++i) pong.push_back(static_cast<unsigned char>(payload[i]));
                        send_sock(c->sock, reinterpret_cast<const char*>(pong.data()), static_cast<int>(pong.size()));
                        continue;
                    }
                    hx_assign_out(mout, hx_str_new(payload));
                    return 1;
                }
            }
            if (mm == "est_ouvert") { hx_assign_out(mout, hx_bool(c->open)); return 1; }
            return 0;
        }, nullptr, nullptr);
        hx_assign_out(out, hx_make_obj_val(h));
    });
    add_fn(m, "ws_envoyer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2) { hx_raise(rt, "ErreurValeur", "reseau.ws_envoyer(ws, message) attendu."); return; }
        rt->method_call(rt, &a[0], "envoyer", &a[1], 1, out);
    });
    add_fn(m, "ws_recevoir", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1) { hx_raise(rt, "ErreurValeur", "reseau.ws_recevoir(ws) attendu."); return; }
        rt->method_call(rt, &a[0], "recevoir", nullptr, 0, out);
    });
    add_fn(m, "ws_fermer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1) { hx_raise(rt, "ErreurValeur", "reseau.ws_fermer(ws) attendu."); return; }
        rt->method_call(rt, &a[0], "fermer", nullptr, 0, out);
    });
    // --- Real TCP, UDP, and DNS primitives ---
    struct TcpSockBox {
        intptr_t sock = -1;
        int port = 0;
        bool open = false;
        ~TcpSockBox() { if (open && sock != -1) { close_sock(sock); sock = -1; open = false; } }
    };
    auto tcpMethod = [](HxRuntimeAPI* rt, void* ptr, const char*, const char* meth, const HxVal* a, int64_t n, HxVal* out) -> int {
        auto* tb = static_cast<TcpSockBox*>(ptr);
        std::string mm(meth ? meth : "");
        if (mm == "port") { hx_assign_out(out, hx_int(tb->port)); return 1; }
        if (mm == "fermer") { if (tb->open && tb->sock != -1) { close_sock(tb->sock); tb->sock = -1; tb->open = false; } hx_assign_out(out, hx_bool(true)); return 1; }
        if (mm == "envoyer") {
            std::string data = hx_arg_str(a, n, 0, "donnees", "");
            int sent = tb->open ? send_sock(tb->sock, data.data(), static_cast<int>(data.size())) : -1;
            hx_assign_out(out, hx_int(sent));
            return 1;
        }
        if (mm == "recevoir") {
            int maxLen = static_cast<int>(hx_arg_int(a, n, 0, "taille", 4096));
            if (maxLen < 1) maxLen = 4096;
            std::string buf(static_cast<size_t>(maxLen), '\0');
            int got = tb->open ? recv_sock(tb->sock, buf.data(), maxLen) : -1;
            if (got <= 0) hx_assign_out(out, hx_str_new(""));
            else { buf.resize(static_cast<size_t>(got)); hx_assign_out(out, hx_str_new(buf)); }
            return 1;
        }
        if (mm == "accepter") {
            sockaddr_in cli{}; socklen_t len = sizeof(cli);
#ifdef _WIN32
            SOCKET cfdRaw = accept(static_cast<SOCKET>(tb->sock), reinterpret_cast<sockaddr*>(&cli), &len);
            if (cfdRaw == INVALID_SOCKET) { hx_raise(rt, "ErreurReseau", "tcp.accepter() a échoué."); return 1; }
            intptr_t cfd = static_cast<intptr_t>(cfdRaw);
#else
            int cfdRaw = accept(static_cast<int>(tb->sock), reinterpret_cast<sockaddr*>(&cli), &len);
            if (cfdRaw < 0) { hx_raise(rt, "ErreurReseau", "tcp.accepter() a échoué."); return 1; }
            intptr_t cfd = static_cast<intptr_t>(cfdRaw);
#endif
            auto* cb = new TcpSockBox{cfd, ntohs(cli.sin_port), true};
            auto disp = [](HxRuntimeAPI*, void* p2, const char*, const char* m2, const HxVal* a2, int64_t n2, HxVal* o2) -> int {
                auto* b2 = static_cast<TcpSockBox*>(p2);
                std::string sm(m2 ? m2 : "");
                if (sm == "envoyer") { std::string d = hx_arg_str(a2, n2, 0, "donnees", ""); hx_assign_out(o2, hx_int(b2->open ? send_sock(b2->sock, d.data(), static_cast<int>(d.size())) : -1)); return 1; }
                if (sm == "recevoir") { int ml = std::max(1, static_cast<int>(hx_arg_int(a2, n2, 0, "taille", 4096))); std::string bf(static_cast<size_t>(ml), '\0'); int g = b2->open ? recv_sock(b2->sock, bf.data(), ml) : -1; bf.resize(g > 0 ? static_cast<size_t>(g) : 0); hx_assign_out(o2, hx_str_new(bf)); return 1; }
                if (sm == "fermer") { if (b2->open && b2->sock != -1) { close_sock(b2->sock); b2->sock = -1; b2->open = false; } hx_assign_out(o2, hx_bool(true)); return 1; }
                if (sm == "port") { hx_assign_out(o2, hx_int(b2->port)); return 1; }
                return 0;
            };
            hx_assign_out(out, hx_make_obj_val(new HxHandleObj("SocketTCP", cb, [](void* p){ delete static_cast<TcpSockBox*>(p); }, disp, nullptr, nullptr)));
            return 1;
        }
        return 0;
    };
    add_fn(m, "tcp_connecter", [tcpMethod](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string host = hx_arg_str(a, n, 0, "hote", "");
        int64_t port = hx_arg_int(a, n, 1, "port", 0);
        if (host.empty() || port <= 0) { hx_raise(rt, "ErreurValeur", "reseau.tcp_connecter(hote, port) attendu."); return; }
        ensure_sockets_init();
        addrinfo hints{}, *resAddr = nullptr;
        hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
        if (getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &resAddr) != 0 || !resAddr) {
            hx_raise(rt, "ErreurReseau", "Hôte TCP introuvable : '" + host + "'."); return;
        }
        intptr_t fd = -1;
#ifdef _WIN32
        SOCKET s = socket(resAddr->ai_family, resAddr->ai_socktype, resAddr->ai_protocol);
        if (s == INVALID_SOCKET || connect(s, resAddr->ai_addr, static_cast<int>(resAddr->ai_addrlen)) != 0) {
            if (s != INVALID_SOCKET) closesocket(s);
            freeaddrinfo(resAddr);
            hx_raise(rt, "ErreurReseau", "Connexion TCP impossible vers " + host + ":" + std::to_string(port)); return;
        }
        fd = static_cast<intptr_t>(s);
#else
        int s = socket(resAddr->ai_family, resAddr->ai_socktype, resAddr->ai_protocol);
        if (s < 0 || connect(s, resAddr->ai_addr, resAddr->ai_addrlen) != 0) {
            if (s >= 0) close(s);
            freeaddrinfo(resAddr);
            hx_raise(rt, "ErreurReseau", "Connexion TCP impossible vers " + host + ":" + std::to_string(port)); return;
        }
        fd = static_cast<intptr_t>(s);
#endif
        freeaddrinfo(resAddr);
        auto* tb = new TcpSockBox{fd, static_cast<int>(port), true};
        hx_assign_out(out, hx_make_obj_val(new HxHandleObj("SocketTCP", tb, [](void* p){ delete static_cast<TcpSockBox*>(p); }, tcpMethod, nullptr, nullptr)));
    });
    add_fn(m, "tcp_ecouter", [tcpMethod](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        ensure_sockets_init();
        int64_t port = hx_arg_int(a, n, 0, "port", 0);
#ifdef _WIN32
        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s == INVALID_SOCKET) { hx_raise(rt, "ErreurReseau", "Socket TCP échoué."); return; }
#else
        int s = socket(AF_INET, SOCK_STREAM, 0);
        if (s < 0) { hx_raise(rt, "ErreurReseau", "Socket TCP échoué."); return; }
#endif
        int opt = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));
        sockaddr_in addr{}; addr.sin_family = AF_INET; addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK); addr.sin_port = htons(static_cast<uint16_t>(port));
        if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(s, 16) != 0) {
            close_sock(static_cast<intptr_t>(s)); hx_raise(rt, "ErreurReseau", "Impossible d'écouter en TCP."); return;
        }
        socklen_t len = sizeof(addr);
        if (getsockname(s, reinterpret_cast<sockaddr*>(&addr), &len) == 0) port = ntohs(addr.sin_port);
        auto* tb = new TcpSockBox{static_cast<intptr_t>(s), static_cast<int>(port), true};
        hx_assign_out(out, hx_make_obj_val(new HxHandleObj("ServeurTCP", tb, [](void* p){ delete static_cast<TcpSockBox*>(p); }, tcpMethod, nullptr, nullptr)));
    });
    add_fn(m, "udp_creer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        ensure_sockets_init();
        int64_t port = hx_arg_int(a, n, 0, "port", 0);
#ifdef _WIN32
        SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s == INVALID_SOCKET) { hx_raise(rt, "ErreurReseau", "Socket UDP échoué."); return; }
#else
        int s = socket(AF_INET, SOCK_DGRAM, 0);
        if (s < 0) { hx_raise(rt, "ErreurReseau", "Socket UDP échoué."); return; }
#endif
        sockaddr_in addr{}; addr.sin_family = AF_INET; addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK); addr.sin_port = htons(static_cast<uint16_t>(port));
        if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
            close_sock(static_cast<intptr_t>(s)); hx_raise(rt, "ErreurReseau", "bind UDP échoué."); return;
        }
        socklen_t len = sizeof(addr);
        if (getsockname(s, reinterpret_cast<sockaddr*>(&addr), &len) == 0) port = ntohs(addr.sin_port);
        auto* ub = new TcpSockBox{static_cast<intptr_t>(s), static_cast<int>(port), true};
        auto udpDisp = [](HxRuntimeAPI*, void* p, const char*, const char* meth, const HxVal* aa, int64_t nn, HxVal* oo) -> int {
            auto* b = static_cast<TcpSockBox*>(p);
            std::string mm(meth ? meth : "");
            if (mm == "port") { hx_assign_out(oo, hx_int(b->port)); return 1; }
            if (mm == "fermer") { if (b->open && b->sock != -1) { close_sock(b->sock); b->sock = -1; b->open = false; } hx_assign_out(oo, hx_bool(true)); return 1; }
            if (mm == "envoyer") {
                std::string host = hx_arg_str(aa, nn, 0, "hote", "127.0.0.1");
                int64_t pt = hx_arg_int(aa, nn, 1, "port", 0);
                std::string data = hx_arg_str(aa, nn, 2, "donnees", "");
                sockaddr_in dst{}; dst.sin_family = AF_INET; dst.sin_port = htons(static_cast<uint16_t>(pt));
                inet_pton(AF_INET, host.c_str(), &dst.sin_addr);
                int r = static_cast<int>(sendto(static_cast<HxNativeSocket>(b->sock), data.data(), static_cast<int>(data.size()), 0, reinterpret_cast<sockaddr*>(&dst), sizeof(dst)));
                hx_assign_out(oo, hx_int(r));
                return 1;
            }
            if (mm == "recevoir") {
                int ml = std::max(1, static_cast<int>(hx_arg_int(aa, nn, 0, "taille", 4096)));
                std::string buf(static_cast<size_t>(ml), '\0');
                sockaddr_in src{}; socklen_t slen = sizeof(src);
                int r = static_cast<int>(recvfrom(static_cast<HxNativeSocket>(b->sock), buf.data(), ml, 0, reinterpret_cast<sockaddr*>(&src), &slen));
                buf.resize(r > 0 ? static_cast<size_t>(r) : 0);
                char ipbuf[64]{};
                inet_ntop(AF_INET, &src.sin_addr, ipbuf, sizeof(ipbuf));
                auto* d = new HxDict();
                auto put = [&](const char* k, HxVal v) { HxVal kv = hx_str_new(k); hx_dict_set(d, kv, v); hx_release_val(kv); hx_release_val(v); };
                put("donnees", hx_str_new(buf));
                put("hote", hx_str_new(ipbuf));
                put("port", hx_int(ntohs(src.sin_port)));
                hx_assign_out(oo, hx_make_obj_val(d));
                return 1;
            }
            return 0;
        };
        hx_assign_out(out, hx_make_obj_val(new HxHandleObj("SocketUDP", ub, [](void* p){ delete static_cast<TcpSockBox*>(p); }, udpDisp, nullptr, nullptr)));
    });
    add_fn(m, "resoudre_dns", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string host = hx_arg_str(a, n, 0, "hote", "");
        if (host.empty()) { hx_raise(rt, "ErreurValeur", "reseau.resoudre_dns(hote) attendu."); return; }
        ensure_sockets_init();
        addrinfo hints{}, *resAddr = nullptr;
        hints.ai_family = AF_UNSPEC; hints.ai_socktype = SOCK_STREAM;
        auto* list = new HxList();
        std::unordered_set<std::string> seen;
        if (getaddrinfo(host.c_str(), nullptr, &hints, &resAddr) == 0 && resAddr) {
            for (addrinfo* p = resAddr; p; p = p->ai_next) {
                char ipbuf[INET6_ADDRSTRLEN]{};
                if (p->ai_family == AF_INET) {
                    inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in*>(p->ai_addr)->sin_addr, ipbuf, sizeof(ipbuf));
                } else if (p->ai_family == AF_INET6) {
                    inet_ntop(AF_INET6, &reinterpret_cast<sockaddr_in6*>(p->ai_addr)->sin6_addr, ipbuf, sizeof(ipbuf));
                }
                std::string ip(ipbuf);
                if (!ip.empty() && seen.insert(ip).second) list->items.push_back(hx_str_new(ip));
            }
            freeaddrinfo(resAddr);
        }
        hx_assign_out(out, hx_make_obj_val(list));
    });
    add_fn(m, "creer_serveur_http", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        ensure_sockets_init();
        int64_t port = 8080;
        if (n >= 1 && !hx_val_as_int(a[0], port)) { hx_raise(rt, "ErreurType", "Le port doit être un entier."); return; }
#ifdef _WIN32
        SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (s == INVALID_SOCKET) { hx_raise(rt, "ErreurReseau", "Impossible de créer le socket serveur."); return; }
        int excl = 1;
        setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, reinterpret_cast<const char*>(&excl), sizeof(excl));
#else
        int s = socket(AF_INET, SOCK_STREAM, 0);
        if (s < 0) { hx_raise(rt, "ErreurReseau", "Impossible de créer le socket serveur."); return; }
        int opt = 1;
        setsockopt(s, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));
#endif
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        addr.sin_port = htons(static_cast<uint16_t>(port));
        if (bind(s, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 || listen(s, 16) != 0) {
#ifdef _WIN32
            bool inUse = (WSAGetLastError() == WSAEADDRINUSE || WSAGetLastError() == WSAEACCES);
#else
            bool inUse = (errno == EADDRINUSE);
#endif
            close_sock(static_cast<intptr_t>(s));
            if (inUse) {
                hx_raise(rt, "ErreurReseau", "Le port " + std::to_string(port) + " est déjà utilisé par un autre processus.");
            } else {
                hx_raise(rt, "ErreurReseau", "Impossible d'écouter sur le port " + std::to_string(port) + ".");
            }
            return;
        }
        socklen_t len = sizeof(addr);
        if (getsockname(s, reinterpret_cast<sockaddr*>(&addr), &len) == 0) {
            port = ntohs(addr.sin_port);
        }
        auto* srv = new HxHttpServerObj();
        srv->listen_socket = static_cast<intptr_t>(s);
        srv->port = static_cast<int>(port);
        srv->open = true;
        hx_assign_out(out, hx_make_obj_val(srv));
    });
    add_fn(m, "port_serveur", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_SERVEUR) { hx_raise(rt, "ErreurType", "Serveur HTTP attendu."); return; }
        hx_assign_out(out, hx_int(static_cast<HxHttpServerObj*>(a[0].as.obj)->port));
    });
    add_fn(m, "servir_une_requete", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2 || a[0].kind != HX_SERVEUR || a[1].kind != HX_FONCTION) {
            hx_raise(rt, "ErreurType", "servir_une_requete(serveur, gestionnaire) attendu."); return;
        }
        bool ok = serve_one_http_conn(rt, static_cast<HxHttpServerObj*>(a[0].as.obj), a[1]);
        hx_assign_out(out, hx_bool(ok));
    });
    add_fn(m, "fermer_serveur", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_SERVEUR) { hx_raise(rt, "ErreurType", "Serveur HTTP attendu."); return; }
        auto* srv = static_cast<HxHttpServerObj*>(a[0].as.obj);
        if (srv->open) { close_sock(srv->listen_socket); srv->listen_socket = -1; srv->open = false; }
        hx_assign_out(out, hx_nul());
    });
    add_fn(m, "ecouter_http", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2 || a[1].kind != HX_FONCTION) { hx_raise(rt, "ErreurType", "ecouter_http(port, gestionnaire, [max_requetes]) attendu."); return; }
        int64_t maxReqs = -1;
        if (n >= 3) hx_val_as_int(a[2], maxReqs);
        HxVal srvVal = hx_nul();
        HxVal mod = hx_nul();
        rt->get_stdlib(rt, "reseau", &mod);
        rt->method_call(rt, &mod, "creer_serveur_http", &a[0], 1, &srvVal);
        hx_release_val(mod);
        if (rt->has_exception) { hx_release_val(srvVal); return; }
        auto* srv = static_cast<HxHttpServerObj*>(srvVal.as.obj);
        int64_t count = 0;
        while (srv->open && !rt->has_exception && (maxReqs < 0 || count < maxReqs)) {
            if (!serve_one_http_conn(rt, srv, a[1])) break;
            ++count;
        }
        hx_release_val(srvVal);
        hx_assign_out(out, hx_int(count));
    });
    return hx_make_obj_val(m);
}

// ============================================================================
// Module: json (Full RFC 8259 parser & serializer)
// ============================================================================

class JsonParser {
    std::string s_;
    size_t p_ = 0;
    HxRuntimeAPI* rt_;

    void skipWs() { while (p_ < s_.size() && (s_[p_] == ' ' || s_[p_] == '\t' || s_[p_] == '\r' || s_[p_] == '\n')) ++p_; }
    char peek() const { return p_ < s_.size() ? s_[p_] : '\0'; }
    char next() { return p_ < s_.size() ? s_[p_++] : '\0'; }

    std::string parseStr() {
        if (next() != '"') { hx_raise(rt_, "ErreurFormat", "JSON: '\"' attendu."); return ""; }
        std::string r;
        while (p_ < s_.size()) {
            char c = next();
            if (c == '"') return r;
            if (c == '\\') {
                char e = next();
                switch (e) {
                    case '"': r += '"'; break;
                    case '\\': r += '\\'; break;
                    case '/': r += '/'; break;
                    case 'b': r += '\b'; break;
                    case 'f': r += '\f'; break;
                    case 'n': r += '\n'; break;
                    case 'r': r += '\r'; break;
                    case 't': r += '\t'; break;
                    case 'u': {
                        if (p_ + 4 > s_.size()) { hx_raise(rt_, "ErreurFormat", "JSON: échappement \\u incomplet."); return ""; }
                        uint32_t cp = static_cast<uint32_t>(std::stoul(s_.substr(p_, 4), nullptr, 16));
                        p_ += 4;
                        r += hexal::utf8Encode(cp);
                        break;
                    }
                    default: r += e; break;
                }
            } else {
                r += c;
            }
        }
        hx_raise(rt_, "ErreurFormat", "JSON: chaîne non terminée.");
        return "";
    }

public:
    JsonParser(std::string s, HxRuntimeAPI* rt) : s_(std::move(s)), rt_(rt) {}

    HxVal parseValue() {
        skipWs();
        if (p_ >= s_.size()) { hx_raise(rt_, "ErreurFormat", "JSON inattendu : fin de chaîne."); return hx_nul(); }
        char c = peek();
        if (c == '"') { std::string str = parseStr(); return rt_->has_exception ? hx_nul() : hx_str_new(str); }
        if (c == '{') {
            next();
            auto* d = new HxDict();
            skipWs();
            if (peek() == '}') { next(); return hx_make_obj_val(d); }
            while (true) {
                skipWs();
                std::string k = parseStr();
                if (rt_->has_exception) { delete d; return hx_nul(); }
                skipWs();
                if (next() != ':') { delete d; hx_raise(rt_, "ErreurFormat", "JSON: ':' attendu."); return hx_nul(); }
                HxVal v = parseValue();
                if (rt_->has_exception) { hx_release_val(v); delete d; return hx_nul(); }
                HxVal kv = hx_str_new(k);
                hx_dict_set(d, kv, v);
                hx_release_val(kv); hx_release_val(v);
                skipWs();
                if (peek() == ',') { next(); continue; }
                if (peek() == '}') { next(); break; }
                delete d; hx_raise(rt_, "ErreurFormat", "JSON: ',' ou '}' attendu."); return hx_nul();
            }
            return hx_make_obj_val(d);
        }
        if (c == '[') {
            next();
            auto* l = new HxList();
            skipWs();
            if (peek() == ']') { next(); return hx_make_obj_val(l); }
            while (true) {
                HxVal v = parseValue();
                if (rt_->has_exception) { hx_release_val(v); delete l; return hx_nul(); }
                l->items.push_back(v);
                skipWs();
                if (peek() == ',') { next(); continue; }
                if (peek() == ']') { next(); break; }
                delete l; hx_raise(rt_, "ErreurFormat", "JSON: ',' ou ']' attendu."); return hx_nul();
            }
            return hx_make_obj_val(l);
        }
        if (s_.compare(p_, 4, "true") == 0) { p_ += 4; return hx_bool(true); }
        if (s_.compare(p_, 5, "false") == 0) { p_ += 5; return hx_bool(false); }
        if (s_.compare(p_, 4, "null") == 0) { p_ += 4; return hx_nul(); }
        if (c == '-' || std::isdigit(static_cast<unsigned char>(c))) {
            size_t start = p_;
            if (peek() == '-') next();
            while (std::isdigit(static_cast<unsigned char>(peek()))) next();
            bool isFloat = false;
            if (peek() == '.') { isFloat = true; next(); while (std::isdigit(static_cast<unsigned char>(peek()))) next(); }
            if (peek() == 'e' || peek() == 'E') {
                isFloat = true; next();
                if (peek() == '+' || peek() == '-') next();
                while (std::isdigit(static_cast<unsigned char>(peek()))) next();
            }
            std::string num = s_.substr(start, p_ - start);
            try {
                if (isFloat) return hx_float(std::stod(num));
                return hx_int(std::stoll(num));
            } catch (...) {
                hx_raise(rt_, "ErreurFormat", "JSON: nombre invalide '" + num + "'.");
                return hx_nul();
            }
        }
        hx_raise(rt_, "ErreurFormat", std::string("JSON: caractère inattendu '") + c + "'.");
        return hx_nul();
    }

    void checkEnd() {
        skipWs();
        if (p_ != s_.size()) hx_raise(rt_, "ErreurFormat", "JSON: caractères supplémentaires après la valeur.");
    }
};

static std::string json_escape(const std::string& s) {
    std::string r = "\"";
    for (unsigned char c : s) {
        switch (c) {
            case '"': r += "\\\""; break;
            case '\\': r += "\\\\"; break;
            case '\b': r += "\\b"; break;
            case '\f': r += "\\f"; break;
            case '\n': r += "\\n"; break;
            case '\r': r += "\\r"; break;
            case '\t': r += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8]; std::snprintf(buf, sizeof(buf), "\\u%04x", c); r += buf;
                } else {
                    r += static_cast<char>(c);
                }
        }
    }
    return r + "\"";
}

static void json_serialize(const HxVal& v, std::ostringstream& o, bool pretty, int depth) {
    auto ind = [&](int d) { if (pretty) o << std::string(static_cast<size_t>(d) * 2, ' '); };
    switch (v.kind) {
        case HX_NUL: o << "null"; break;
        case HX_BOOL: o << (v.as.i ? "true" : "false"); break;
        case HX_ENTIER: o << v.as.i; break;
        case HX_DECIMAL: o << std::setprecision(15) << v.as.f; break;
        case HX_TEXTE: o << json_escape(static_cast<HxString*>(v.as.obj)->data); break;
        case HX_LISTE:
        case HX_TUPLE: {
            const auto& items = v.kind == HX_LISTE
                ? static_cast<HxList*>(v.as.obj)->items
                : static_cast<HxTuple*>(v.as.obj)->items;
            o << "[";
            if (pretty && !items.empty()) o << "\n";
            for (size_t i = 0; i < items.size(); ++i) {
                if (i) o << (pretty ? ",\n" : ",");
                if (pretty) ind(depth + 1);
                json_serialize(items[i], o, pretty, depth + 1);
            }
            if (pretty && !items.empty()) { o << "\n"; ind(depth); }
            o << "]";
            break;
        }
        case HX_DICO: {
            auto* d = static_cast<HxDict*>(v.as.obj);
            o << "{";
            if (pretty && !d->entries.empty()) o << "\n";
            for (size_t i = 0; i < d->entries.size(); ++i) {
                if (i) o << (pretty ? ",\n" : ",");
                if (pretty) ind(depth + 1);
                o << json_escape(hx_val_to_string(d->entries[i].first)) << (pretty ? ": " : ":");
                json_serialize(d->entries[i].second, o, pretty, depth + 1);
            }
            if (pretty && !d->entries.empty()) { o << "\n"; ind(depth); }
            o << "}";
            break;
        }
        case HX_OBJET: {
            auto* obj = static_cast<HxObject*>(v.as.obj);
            o << "{";
            size_t idx = 0;
            for (const auto& kv : obj->fields) {
                if (idx++) o << (pretty ? ",\n" : ",");
                else if (pretty) o << "\n";
                if (pretty) ind(depth + 1);
                o << json_escape(kv.first) << (pretty ? ": " : ":");
                json_serialize(kv.second, o, pretty, depth + 1);
            }
            if (pretty && idx > 0) { o << "\n"; ind(depth); }
            o << "}";
            break;
        }
        default:
            o << json_escape(hx_val_to_string(v));
            break;
    }
}

HxVal hx_json_parse_string(HxRuntimeAPI* rt, const std::string& s) {
    JsonParser jp(s, rt);
    HxVal v = jp.parseValue();
    if (!rt->has_exception) jp.checkEnd();
    return v;
}

std::string hx_json_stringify(const HxVal& v, bool pretty) {
    std::ostringstream o;
    json_serialize(v, o, pretty, 0);
    return o.str();
}

HxVal hx_build_mod_json(HxRuntimeAPI*) {
    auto* m = new HxObject("json", true);
    add_fn(m, "analyser", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = need_str_net(rt, a, n, 0, "json.analyser"); if (rt->has_exception) return;
        JsonParser jp(s, rt);
        HxVal v = jp.parseValue();
        if (!rt->has_exception) jp.checkEnd();
        if (rt->has_exception) { hx_release_val(v); return; }
        hx_assign_out(out, v);
    });
    add_fn(m, "serialiser", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1) { hx_raise(rt, "ErreurValeur", "json.serialiser() attend 1 ou 2 arguments."); return; }
        bool pretty = n >= 2 && hx_val_is_truthy(a[1]);
        std::ostringstream o;
        json_serialize(a[0], o, pretty, 0);
        hx_assign_out(out, hx_str_new(o.str()));
    });
    add_fn(m, "lire_fichier", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str_net(rt, a, n, 0, "json.lire_fichier"); if (rt->has_exception) return;
        std::ifstream f(std::filesystem::u8path(p), std::ios::binary);
        if (!f) { hx_raise(rt, "ErreurFichier", "Impossible de lire le fichier JSON '" + p + "'."); return; }
        std::ostringstream ss; ss << f.rdbuf();
        JsonParser jp(ss.str(), rt);
        HxVal v = jp.parseValue();
        if (!rt->has_exception) jp.checkEnd();
        if (rt->has_exception) { hx_release_val(v); return; }
        hx_assign_out(out, v);
    });
    add_fn(m, "ecrire_fichier", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string p = need_str_net(rt, a, n, 0, "json.ecrire_fichier");
        if (rt->has_exception || n < 2) { if (!rt->has_exception) hx_raise(rt, "ErreurValeur", "json.ecrire_fichier(chemin, valeur)"); return; }
        bool pretty = n < 3 || hx_val_is_truthy(a[2]);
        std::ostringstream o;
        json_serialize(a[1], o, pretty, 0);
        std::ofstream f(std::filesystem::u8path(p), std::ios::binary | std::ios::trunc);
        if (!f) { hx_raise(rt, "ErreurFichier", "Impossible d'écrire le fichier JSON '" + p + "'."); return; }
        f << o.str();
        hx_assign_out(out, hx_bool(true));
    });
    return hx_make_obj_val(m);
}

// ============================================================================
// Module: regex
// ============================================================================

HxVal hx_build_mod_regex(HxRuntimeAPI*) {
    auto* m = new HxObject("regex", true);
    add_fn(m, "correspond", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string pat = need_str_net(rt, a, n, 0, "regex.correspond");
        std::string txt = rt->has_exception ? "" : need_str_net(rt, a, n, 1, "regex.correspond");
        if (rt->has_exception) return;
        try { hx_assign_out(out, hx_bool(std::regex_match(txt, std::regex(pat)))); }
        catch (const std::regex_error& e) { hx_raise(rt, "ErreurFormat", std::string("Regex invalide : ") + e.what()); }
    });
    add_fn(m, "chercher", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string pat = need_str_net(rt, a, n, 0, "regex.chercher");
        std::string txt = rt->has_exception ? "" : need_str_net(rt, a, n, 1, "regex.chercher");
        if (rt->has_exception) return;
        try {
            std::smatch sm;
            if (std::regex_search(txt, sm, std::regex(pat))) hx_assign_out(out, hx_str_new(sm.str(0)));
            else hx_assign_out(out, hx_nul());
        } catch (const std::regex_error& e) { hx_raise(rt, "ErreurFormat", std::string("Regex invalide : ") + e.what()); }
    });
    add_fn(m, "trouver_tout", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string pat = need_str_net(rt, a, n, 0, "regex.trouver_tout");
        std::string txt = rt->has_exception ? "" : need_str_net(rt, a, n, 1, "regex.trouver_tout");
        if (rt->has_exception) return;
        try {
            std::regex re(pat);
            auto* l = new HxList();
            for (std::sregex_iterator it(txt.begin(), txt.end(), re), end; it != end; ++it) {
                l->items.push_back(hx_str_new(it->str(0)));
            }
            hx_assign_out(out, hx_make_obj_val(l));
        } catch (const std::regex_error& e) { hx_raise(rt, "ErreurFormat", std::string("Regex invalide : ") + e.what()); }
    });
    add_fn(m, "groupes", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string pat = need_str_net(rt, a, n, 0, "regex.groupes");
        std::string txt = rt->has_exception ? "" : need_str_net(rt, a, n, 1, "regex.groupes");
        if (rt->has_exception) return;
        try {
            std::smatch sm;
            auto* l = new HxList();
            if (std::regex_search(txt, sm, std::regex(pat))) {
                for (size_t i = 0; i < sm.size(); ++i) l->items.push_back(hx_str_new(sm.str(i)));
            }
            hx_assign_out(out, hx_make_obj_val(l));
        } catch (const std::regex_error& e) { hx_raise(rt, "ErreurFormat", std::string("Regex invalide : ") + e.what()); }
    });
    add_fn(m, "remplacer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string pat = need_str_net(rt, a, n, 0, "regex.remplacer");
        std::string txt = rt->has_exception ? "" : need_str_net(rt, a, n, 1, "regex.remplacer");
        std::string rep = rt->has_exception ? "" : need_str_net(rt, a, n, 2, "regex.remplacer");
        if (rt->has_exception) return;
        try { hx_assign_out(out, hx_str_new(std::regex_replace(txt, std::regex(pat), rep))); }
        catch (const std::regex_error& e) { hx_raise(rt, "ErreurFormat", std::string("Regex invalide : ") + e.what()); }
    });
    add_fn(m, "decouper", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string pat = need_str_net(rt, a, n, 0, "regex.decouper");
        std::string txt = rt->has_exception ? "" : need_str_net(rt, a, n, 1, "regex.decouper");
        if (rt->has_exception) return;
        try {
            std::regex re(pat);
            auto* l = new HxList();
            for (std::sregex_token_iterator it(txt.begin(), txt.end(), re, -1), end; it != end; ++it) {
                l->items.push_back(hx_str_new(it->str()));
            }
            hx_assign_out(out, hx_make_obj_val(l));
        } catch (const std::regex_error& e) { hx_raise(rt, "ErreurFormat", std::string("Regex invalide : ") + e.what()); }
    });
    return hx_make_obj_val(m);
}

// ============================================================================
// Module: crypto (Real FIPS 180-4 SHA-256, SHA-512, HMAC-SHA256, CSPRNG, Base64, Hex)
// ============================================================================

static std::string bytes_to_hex(const uint8_t* data, size_t len) {
    static const char hex[] = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out.push_back(hex[data[i] >> 4]);
        out.push_back(hex[data[i] & 0x0F]);
    }
    return out;
}

static std::array<uint8_t, 32> sha256_raw(const uint8_t* data, size_t len) {
    static const uint32_t k[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
        0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
        0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
        0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
        0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
    };
    uint32_t h[8] = {
        0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
        0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19
    };
    auto rotr = [](uint32_t x, uint32_t n) { return (x >> n) | (x << (32 - n)); };
    std::vector<uint8_t> msg(data, data + len);
    uint64_t bitLen = static_cast<uint64_t>(len) * 8;
    msg.push_back(0x80);
    while ((msg.size() % 64) != 56) msg.push_back(0);
    for (int i = 7; i >= 0; --i) msg.push_back(static_cast<uint8_t>((bitLen >> (i * 8)) & 0xFF));

    for (size_t chunk = 0; chunk < msg.size(); chunk += 64) {
        uint32_t w[64];
        for (int i = 0; i < 16; ++i) {
            w[i] = (uint32_t(msg[chunk + i * 4]) << 24) | (uint32_t(msg[chunk + i * 4 + 1]) << 16) |
                   (uint32_t(msg[chunk + i * 4 + 2]) << 8) | uint32_t(msg[chunk + i * 4 + 3]);
        }
        for (int i = 16; i < 64; ++i) {
            uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
            uint32_t ch = (e & f) ^ ((~e) & g);
            uint32_t temp1 = hh + S1 + ch + k[i] + w[i];
            uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
            uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint32_t temp2 = S0 + maj;
            hh = g; g = f; f = e; e = d + temp1; d = c; c = b; b = a; a = temp1 + temp2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    std::array<uint8_t, 32> out{};
    for (int i = 0; i < 8; ++i) {
        out[i * 4 + 0] = static_cast<uint8_t>((h[i] >> 24) & 0xFF);
        out[i * 4 + 1] = static_cast<uint8_t>((h[i] >> 16) & 0xFF);
        out[i * 4 + 2] = static_cast<uint8_t>((h[i] >> 8) & 0xFF);
        out[i * 4 + 3] = static_cast<uint8_t>(h[i] & 0xFF);
    }
    return out;
}

static std::array<uint8_t, 64> sha512_raw(const uint8_t* data, size_t len) {
    static const uint64_t k[80] = {
        0x428a2f98d728ae22ULL,0x7137449123ef65cdULL,0xb5c0fbcfec4d3b2fULL,0xe9b5dba58189dbbcULL,
        0x3956c25bf348b538ULL,0x59f111f1b605d019ULL,0x923f82a4af194f9bULL,0xab1c5ed5da6d8118ULL,
        0xd807aa98a3030242ULL,0x12835b0145706fbeULL,0x243185be4ee4b28cULL,0x550c7dc3d5ffb4e2ULL,
        0x72be5d74f27b896fULL,0x80deb1fe3b1696b1ULL,0x9bdc06a725c71235ULL,0xc19bf174cf692694ULL,
        0xe49b69c19ef14ad2ULL,0xefbe4786384f25e3ULL,0x0fc19dc68b8cd5b5ULL,0x240ca1cc77ac9c65ULL,
        0x2de92c6f592b0275ULL,0x4a7484aa6ea6e483ULL,0x5cb0a9dcbd41fbd4ULL,0x76f988da831153b5ULL,
        0x983e5152ee66dfabULL,0xa831c66d2db43210ULL,0xb00327c898fb213fULL,0xbf597fc7beef0ee4ULL,
        0xc6e00bf33da88fc2ULL,0xd5a79147930aa725ULL,0x06ca6351e003826fULL,0x142929670a0e6e70ULL,
        0x27b70a8546d22ffcULL,0x2e1b21385c26c926ULL,0x4d2c6dfc5ac42aedULL,0x53380d139d95b3dfULL,
        0x650a73548baf63deULL,0x766a0abb3c77b2a8ULL,0x81c2c92e47edaee6ULL,0x92722c851482353bULL,
        0xa2bfe8a14cf10364ULL,0xa81a664bbc423001ULL,0xc24b8b70d0f89791ULL,0xc76c51a30654be30ULL,
        0xd192e819d6ef5218ULL,0xd69906245565a910ULL,0xf40e35855771202aULL,0x106aa07032bbd1b8ULL,
        0x19a4c116b8d2d0c8ULL,0x1e376c085141ab53ULL,0x2748774cdf8eeb99ULL,0x34b0bcb5e19b48a8ULL,
        0x391c0cb3c5c95a63ULL,0x4ed8aa4ae3418acbULL,0x5b9cca4f7763e373ULL,0x682e6ff3d6b2b8a3ULL,
        0x748f82ee5defb2fcULL,0x78a5636f43172f60ULL,0x84c87814a1f0ab72ULL,0x8cc702081a6439ecULL,
        0x90befffa23631e28ULL,0xa4506cebde82bde9ULL,0xbef9a3f7b2c67915ULL,0xc67178f2e372532bULL,
        0xca273eceea26619cULL,0xd186b8c721c0c207ULL,0xeada7dd6cde0eb1eULL,0xf57d4f7fee6ed178ULL,
        0x06f067aa72176fbaULL,0x0a637dc5a2c898a6ULL,0x113f9804bef90daeULL,0x1b710b35131c471bULL,
        0x28db77f523047d84ULL,0x32caab7b40c72493ULL,0x3c9ebe0a15c9bebcULL,0x431d67c49c100d4cULL,
        0x4cc5d4becb3e42b6ULL,0x597f299cfc657e2aULL,0x5fcb6fab3ad6faecULL,0x6c44198c4a475817ULL
    };
    uint64_t h[8] = {
        0x6a09e667f3bcc908ULL,0xbb67ae8584caa73bULL,0x3c6ef372fe94f82bULL,0xa54ff53a5f1d36f1ULL,
        0x510e527fade682d1ULL,0x9b05688c2b3e6c1fULL,0x1f83d9abfb41bd6bULL,0x5be0cd19137e2179ULL
    };
    auto rotr = [](uint64_t x, uint64_t n) { return (x >> n) | (x << (64 - n)); };
    std::vector<uint8_t> msg(data, data + len);
    uint64_t bitLen = static_cast<uint64_t>(len) * 8;
    msg.push_back(0x80);
    while ((msg.size() % 128) != 112) msg.push_back(0);
    for (int i = 0; i < 8; ++i) msg.push_back(0); // high 64 bits
    for (int i = 7; i >= 0; --i) msg.push_back(static_cast<uint8_t>((bitLen >> (i * 8)) & 0xFF));

    for (size_t chunk = 0; chunk < msg.size(); chunk += 128) {
        uint64_t w[80];
        for (int i = 0; i < 16; ++i) {
            uint64_t v = 0;
            for (int b = 0; b < 8; ++b) v = (v << 8) | msg[chunk + i * 8 + b];
            w[i] = v;
        }
        for (int i = 16; i < 80; ++i) {
            uint64_t s0 = rotr(w[i - 15], 1) ^ rotr(w[i - 15], 8) ^ (w[i - 15] >> 7);
            uint64_t s1 = rotr(w[i - 2], 19) ^ rotr(w[i - 2], 61) ^ (w[i - 2] >> 6);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint64_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 80; ++i) {
            uint64_t S1 = rotr(e, 14) ^ rotr(e, 18) ^ rotr(e, 41);
            uint64_t ch = (e & f) ^ ((~e) & g);
            uint64_t temp1 = hh + S1 + ch + k[i] + w[i];
            uint64_t S0 = rotr(a, 28) ^ rotr(a, 34) ^ rotr(a, 39);
            uint64_t maj = (a & b) ^ (a & c) ^ (b & c);
            uint64_t temp2 = S0 + maj;
            hh = g; g = f; f = e; e = d + temp1; d = c; c = b; b = a; a = temp1 + temp2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    std::array<uint8_t, 64> out{};
    for (int i = 0; i < 8; ++i) {
        for (int b = 0; b < 8; ++b) out[i * 8 + b] = static_cast<uint8_t>((h[i] >> ((7 - b) * 8)) & 0xFF);
    }
    return out;
}

static bool fill_csprng(uint8_t* dst, size_t n) {
#ifdef _WIN32
    return BCryptGenRandom(nullptr, dst, static_cast<ULONG>(n), BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
#else
    std::ifstream ur("/dev/urandom", std::ios::binary);
    if (ur && ur.read(reinterpret_cast<char*>(dst), static_cast<std::streamsize>(n))) return true;
    std::random_device rd;
    for (size_t i = 0; i < n; ++i) dst[i] = static_cast<uint8_t>(rd() & 0xFF);
    return true;
#endif
}

std::vector<uint8_t> hx_sha256_bytes(const uint8_t* data, size_t len) {
    auto a = sha256_raw(data, len);
    return std::vector<uint8_t>(a.begin(), a.end());
}

std::string hx_sha256_hex(const uint8_t* data, size_t len) {
    auto a = sha256_raw(data, len);
    static const char* hex = "0123456789abcdef";
    std::string out;
    out.reserve(64);
    for (uint8_t b : a) {
        out.push_back(hex[(b >> 4) & 0xF]);
        out.push_back(hex[b & 0xF]);
    }
    return out;
}

std::vector<uint8_t> hx_hmac_sha256_bytes(const std::string& key, const std::string& msg) {
    std::vector<uint8_t> k(key.begin(), key.end());
    if (k.size() > 64) {
        auto hk = sha256_raw(k.data(), k.size());
        k.assign(hk.begin(), hk.end());
    }
    k.resize(64, 0);
    std::vector<uint8_t> ipad(64), opad(64);
    for (int i = 0; i < 64; ++i) { ipad[i] = k[i] ^ 0x36; opad[i] = k[i] ^ 0x5c; }
    ipad.insert(ipad.end(), msg.begin(), msg.end());
    auto inner = sha256_raw(ipad.data(), ipad.size());
    opad.insert(opad.end(), inner.begin(), inner.end());
    auto outer = sha256_raw(opad.data(), opad.size());
    return std::vector<uint8_t>(outer.begin(), outer.end());
}

bool hx_fill_csprng(uint8_t* dst, size_t n) {
    return fill_csprng(dst, n);
}

static std::string base64_encode(const std::string& in) {
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int val = 0, valb = -6;
    for (unsigned char c : in) {
        val = (val << 8) + c;
        valb += 8;
        while (valb >= 0) { out.push_back(tbl[(val >> valb) & 0x3F]); valb -= 6; }
    }
    if (valb > -6) out.push_back(tbl[((val << 8) >> (valb + 8)) & 0x3F]);
    while (out.size() % 4) out.push_back('=');
    return out;
}

static std::string base64_decode(const std::string& in) {
    std::vector<int> T(256, -1);
    const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < 64; ++i) T[static_cast<unsigned char>(tbl[i])] = i;
    std::string out;
    int val = 0, valb = -8;
    for (unsigned char c : in) {
        if (T[c] == -1) { if (c == '=') break; continue; }
        val = (val << 6) + T[c];
        valb += 6;
        if (valb >= 0) { out.push_back(static_cast<char>((val >> valb) & 0xFF)); valb -= 8; }
    }
    return out;
}

HxVal hx_build_mod_crypto(HxRuntimeAPI*) {
    auto* m = new HxObject("crypto", true);
    add_fn(m, "sha256", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = need_str_net(rt, a, n, 0, "crypto.sha256"); if (rt->has_exception) return;
        auto d = sha256_raw(reinterpret_cast<const uint8_t*>(s.data()), s.size());
        hx_assign_out(out, hx_str_new(bytes_to_hex(d.data(), d.size())));
    });
    add_fn(m, "sha512", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = need_str_net(rt, a, n, 0, "crypto.sha512"); if (rt->has_exception) return;
        auto d = sha512_raw(reinterpret_cast<const uint8_t*>(s.data()), s.size());
        hx_assign_out(out, hx_str_new(bytes_to_hex(d.data(), d.size())));
    });
    add_fn(m, "hmac_sha256", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string key = need_str_net(rt, a, n, 0, "crypto.hmac_sha256");
        std::string msg = rt->has_exception ? "" : need_str_net(rt, a, n, 1, "crypto.hmac_sha256");
        if (rt->has_exception) return;
        std::vector<uint8_t> k(64, 0);
        if (key.size() > 64) {
            auto kh = sha256_raw(reinterpret_cast<const uint8_t*>(key.data()), key.size());
            std::copy(kh.begin(), kh.end(), k.begin());
        } else {
            std::copy(key.begin(), key.end(), k.begin());
        }
        std::vector<uint8_t> ipad(64), opad(64);
        for (int i = 0; i < 64; ++i) { ipad[i] = k[i] ^ 0x36; opad[i] = k[i] ^ 0x5c; }
        ipad.insert(ipad.end(), msg.begin(), msg.end());
        auto inner = sha256_raw(ipad.data(), ipad.size());
        opad.insert(opad.end(), inner.begin(), inner.end());
        auto mac = sha256_raw(opad.data(), opad.size());
        hx_assign_out(out, hx_str_new(bytes_to_hex(mac.data(), mac.size())));
    });
    add_fn(m, "jeton_aleatoire", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        int64_t len = 32;
        if (n >= 1 && !hx_val_as_int(a[0], len)) { hx_raise(rt, "ErreurType", "Entier attendu."); return; }
        if (len < 1 || len > 4096) { hx_raise(rt, "ErreurValeur", "Taille invalide (1..4096)."); return; }
        std::vector<uint8_t> buf(static_cast<size_t>(len));
        fill_csprng(buf.data(), buf.size());
        hx_assign_out(out, hx_str_new(bytes_to_hex(buf.data(), buf.size())));
    });
    add_fn(m, "uuid4", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        uint8_t b[16];
        fill_csprng(b, 16);
        b[6] = (b[6] & 0x0F) | 0x40;
        b[8] = (b[8] & 0x3F) | 0x80;
        char s[40];
        std::snprintf(s, sizeof(s), "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                      b[0],b[1],b[2],b[3],b[4],b[5],b[6],b[7],b[8],b[9],b[10],b[11],b[12],b[13],b[14],b[15]);
        hx_assign_out(out, hx_str_new(s));
    });
    add_fn(m, "base64_encoder", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = need_str_net(rt, a, n, 0, "crypto.base64_encoder"); if (!rt->has_exception) hx_assign_out(out, hx_str_new(base64_encode(s)));
    });
    add_fn(m, "base64_decoder", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = need_str_net(rt, a, n, 0, "crypto.base64_decoder"); if (!rt->has_exception) hx_assign_out(out, hx_str_new(base64_decode(s)));
    });
    add_fn(m, "hex_encoder", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = need_str_net(rt, a, n, 0, "crypto.hex_encoder"); if (!rt->has_exception) hx_assign_out(out, hx_str_new(bytes_to_hex(reinterpret_cast<const uint8_t*>(s.data()), s.size())));
    });
    add_fn(m, "hex_decoder", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = need_str_net(rt, a, n, 0, "crypto.hex_decoder"); if (rt->has_exception) return;
        if (s.size() % 2 != 0) { hx_raise(rt, "ErreurFormat", "Chaîne hexadécimale de longueur impaire."); return; }
        std::string res;
        for (size_t i = 0; i < s.size(); i += 2) {
            try { res.push_back(static_cast<char>(std::stoul(s.substr(i, 2), nullptr, 16))); }
            catch (...) { hx_raise(rt, "ErreurFormat", "Caractère hexadécimal invalide."); return; }
        }
        hx_assign_out(out, hx_str_new(res));
    });
    add_fn(m, "comparer_constant", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string x = need_str_net(rt, a, n, 0, "crypto.comparer_constant");
        std::string y = rt->has_exception ? "" : need_str_net(rt, a, n, 1, "crypto.comparer_constant");
        if (rt->has_exception) return;
        if (x.size() != y.size()) { hx_assign_out(out, hx_bool(false)); return; }
        volatile unsigned char diff = 0;
        for (size_t i = 0; i < x.size(); ++i) diff |= static_cast<unsigned char>(x[i] ^ y[i]);
        hx_assign_out(out, hx_bool(diff == 0));
    });
    return hx_make_obj_val(m);
}

// ============================================================================
// Module: compression (Real Lossless LZ77 + IEEE CRC32)
// ============================================================================

static uint32_t compute_crc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) crc = (crc >> 1) ^ (0xEDB88320u & (-(static_cast<int32_t>(crc & 1))));
    }
    return ~crc;
}

static std::string lz77_compress(const std::string& input) {
    std::string out;
    // Header: "HXZ1" (4) + orig_len (4 LE) + crc32 (4 LE)
    out.append("HXZ1", 4);
    uint32_t origLen = static_cast<uint32_t>(input.size());
    uint32_t crc = compute_crc32(reinterpret_cast<const uint8_t*>(input.data()), input.size());
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>((origLen >> (i * 8)) & 0xFF));
    for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>((crc >> (i * 8)) & 0xFF));

    size_t i = 0;
    const size_t n = input.size();
    while (i < n) {
        size_t bestLen = 0, bestDist = 0;
        size_t winStart = (i > 2047) ? (i - 2047) : 0;
        for (size_t j = winStart; j < i; ++j) {
            size_t len = 0;
            while (len < 18 && i + len < n && input[j + len] == input[i + len]) ++len;
            if (len >= 3 && len > bestLen) {
                bestLen = len;
                bestDist = i - j;
                if (bestLen == 18) break;
            }
        }
        if (bestLen >= 3) {
            // 15-bit payload: 4 bits (len-3: 0..15) in bits 11..14 + 11 bits (dist: 1..2047) in bits 0..10
            uint16_t code = static_cast<uint16_t>(((bestLen - 3) << 11) | (bestDist & 0x07FF));
            out.push_back(static_cast<char>(0x80 | ((code >> 8) & 0x7F)));
            out.push_back(static_cast<char>(code & 0xFF));
            i += bestLen;
        } else {
            // Collect up to 127 literal bytes
            size_t litStart = i;
            size_t litLen = 0;
            while (i < n && litLen < 127) {
                // Stop early if next position has a good match
                if (litLen > 0) {
                    size_t ws = (i > 2047) ? (i - 2047) : 0;
                    bool hasMatch = false;
                    for (size_t j = ws; j < i; ++j) {
                        if (i + 3 <= n && input[j] == input[i] && input[j + 1] == input[i + 1] && input[j + 2] == input[i + 2]) {
                            hasMatch = true; break;
                        }
                    }
                    if (hasMatch) break;
                }
                ++i; ++litLen;
            }
            out.push_back(static_cast<char>(litLen & 0x7F));
            out.append(input.data() + litStart, litLen);
        }
    }
    return out;
}

static bool lz77_decompress(const std::string& input, std::string& out, std::string& err) {
    if (input.size() < 12 || input.compare(0, 4, "HXZ1") != 0) {
        err = "En-tête de compression HXZ1 invalide.";
        return false;
    }
    uint32_t origLen = 0, expectedCrc = 0;
    for (int i = 0; i < 4; ++i) origLen |= static_cast<uint32_t>(static_cast<unsigned char>(input[4 + i])) << (i * 8);
    for (int i = 0; i < 4; ++i) expectedCrc |= static_cast<uint32_t>(static_cast<unsigned char>(input[8 + i])) << (i * 8);
    out.clear();
    out.reserve(origLen);

    size_t p = 12;
    while (p < input.size()) {
        unsigned char tag = static_cast<unsigned char>(input[p++]);
        if (tag & 0x80) {
            if (p >= input.size()) { err = "Flux compressé tronqué."; return false; }
            uint16_t code = static_cast<uint16_t>(((tag & 0x7F) << 8) | static_cast<unsigned char>(input[p++]));
            size_t len = (code >> 11) + 3;
            size_t dist = code & 0x07FF;
            if (dist == 0 || dist > out.size()) { err = "Distance LZ77 corrompue."; return false; }
            for (size_t k = 0; k < len; ++k) out.push_back(out[out.size() - dist]);
        } else {
            size_t litLen = tag;
            if (p + litLen > input.size()) { err = "Bloc littéral tronqué."; return false; }
            out.append(input.data() + p, litLen);
            p += litLen;
        }
    }
    if (out.size() != origLen) { err = "Taille décompressée incohérente."; return false; }
    uint32_t actualCrc = compute_crc32(reinterpret_cast<const uint8_t*>(out.data()), out.size());
    if (actualCrc != expectedCrc) { err = "Somme de contrôle CRC32 invalide (données corrompues)."; return false; }
    return true;
}

HxVal hx_build_mod_compression(HxRuntimeAPI*) {
    auto* m = new HxObject("compression", true);
    add_fn(m, "compresser", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = need_str_net(rt, a, n, 0, "compression.compresser"); if (rt->has_exception) return;
        hx_assign_out(out, hx_str_new(lz77_compress(s)));
    });
    add_fn(m, "decompresser", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = need_str_net(rt, a, n, 0, "compression.decompresser"); if (rt->has_exception) return;
        std::string res, err;
        if (!lz77_decompress(s, res, err)) { hx_raise(rt, "ErreurFormat", err); return; }
        hx_assign_out(out, hx_str_new(res));
    });
    add_fn(m, "crc32", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string s = need_str_net(rt, a, n, 0, "compression.crc32"); if (rt->has_exception) return;
        hx_assign_out(out, hx_int(static_cast<int64_t>(compute_crc32(reinterpret_cast<const uint8_t*>(s.data()), s.size()))));
    });
    add_fn(m, "compresser_fichier", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string src = need_str_net(rt, a, n, 0, "compression.compresser_fichier");
        std::string dst = rt->has_exception ? "" : need_str_net(rt, a, n, 1, "compression.compresser_fichier");
        if (rt->has_exception) return;
        std::ifstream fi(std::filesystem::u8path(src), std::ios::binary);
        if (!fi) { hx_raise(rt, "ErreurFichier", "Impossible de lire '" + src + "'."); return; }
        std::ostringstream ss; ss << fi.rdbuf();
        std::string comp = lz77_compress(ss.str());
        std::ofstream fo(std::filesystem::u8path(dst), std::ios::binary | std::ios::trunc);
        if (!fo) { hx_raise(rt, "ErreurFichier", "Impossible d'écrire '" + dst + "'."); return; }
        fo.write(comp.data(), static_cast<std::streamsize>(comp.size()));
        hx_assign_out(out, hx_int(static_cast<int64_t>(comp.size())));
    });
    add_fn(m, "decompresser_fichier", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        std::string src = need_str_net(rt, a, n, 0, "compression.decompresser_fichier");
        std::string dst = rt->has_exception ? "" : need_str_net(rt, a, n, 1, "compression.decompresser_fichier");
        if (rt->has_exception) return;
        std::ifstream fi(std::filesystem::u8path(src), std::ios::binary);
        if (!fi) { hx_raise(rt, "ErreurFichier", "Impossible de lire '" + src + "'."); return; }
        std::ostringstream ss; ss << fi.rdbuf();
        std::string dec, err;
        if (!lz77_decompress(ss.str(), dec, err)) { hx_raise(rt, "ErreurFormat", err); return; }
        std::ofstream fo(std::filesystem::u8path(dst), std::ios::binary | std::ios::trunc);
        if (!fo) { hx_raise(rt, "ErreurFichier", "Impossible d'écrire '" + dst + "'."); return; }
        fo.write(dec.data(), static_cast<std::streamsize>(dec.size()));
        hx_assign_out(out, hx_int(static_cast<int64_t>(dec.size())));
    });
    return hx_make_obj_val(m);
}

uint32_t hx_crc32_bytes(const uint8_t* data, size_t len) {
    return compute_crc32(data, len);
}

// ============================================================================
// Module: concurrence (Real OS Threads, Mutexes, Bounded Channels, Scheduler)
// ============================================================================

static thread_local HxTask* g_current_hx_task = nullptr;

HxVal hx_build_mod_concurrence(HxRuntimeAPI*) {
    auto* m = new HxObject("concurrence", true);
    add_fn(m, "lancer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_FONCTION) { hx_raise(rt, "ErreurType", "concurrence.lancer() attend une fonction."); return; }
        auto* task = new HxTask();
        auto* gs = hx_gs(rt);
        if (gs) {
            gs->tasks_launched.fetch_add(1, std::memory_order_relaxed);
            gs->tasks_active.fetch_add(1, std::memory_order_relaxed);
        }
        HxVal fnCopy = a[0];
        hx_retain_val(fnCopy);
        std::vector<HxVal> argCopies;
        for (int64_t i = 1; i < n; ++i) { HxVal c = a[i]; hx_retain_val(c); argCopies.push_back(c); }
        HxRuntimeAPI parentRt = *rt;

        task->worker = std::thread([task, fnCopy, argCopies = std::move(argCopies), parentRt, gs]() mutable {
            HxTask* prevTask = g_current_hx_task;
            g_current_hx_task = task;
            HxRuntimeAPI threadRt = parentRt;
            threadRt.has_exception = 0;
            threadRt.thread_ctx = new HxThreadCtx();
            HxVal res = hx_nul();
            threadRt.call_val(&threadRt, &fnCopy, argCopies.data(), static_cast<int64_t>(argCopies.size()), &res);
            std::vector<HxVal> cbs;
            HxVal cbArg = hx_nul();
            {
                std::lock_guard<std::mutex> lk(task->mtx);
                if (threadRt.has_exception) {
                    task->had_error = true;
                    threadRt.get_exc(&threadRt, &task->error);
                    hx_release_val(res);
                } else {
                    task->result = res;
                    cbArg = res;
                    hx_retain_val(cbArg);
                }
                task->finished = true;
                cbs.swap(task->callbacks);
            }
            if (gs) {
                gs->tasks_active.fetch_sub(1, std::memory_order_relaxed);
                gs->tasks_completed.fetch_add(1, std::memory_order_relaxed);
            }
            task->cv.notify_all();
            if (!task->had_error) {
                for (auto& cb : cbs) {
                    HxVal ign = hx_nul();
                    threadRt.has_exception = 0;
                    threadRt.call_val(&threadRt, &cb, &cbArg, 1, &ign);
                    hx_release_val(ign);
                    hx_release_val(cb);
                }
            } else {
                for (auto& cb : cbs) hx_release_val(cb);
            }
            hx_release_val(cbArg);
            hx_release_val(fnCopy);
            for (auto& c : argCopies) hx_release_val(c);
            delete static_cast<HxThreadCtx*>(threadRt.thread_ctx);
            g_current_hx_task = prevTask;
        });
        hx_assign_out(out, hx_make_obj_val(task));
    });
    add_fn(m, "attendre", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_TACHE) { hx_raise(rt, "ErreurType", "concurrence.attendre() attend une tâche."); return; }
        auto* task = static_cast<HxTask*>(a[0].as.obj);
        if (task->worker.joinable()) task->worker.join();
        std::lock_guard<std::mutex> lk(task->mtx);
        if (task->had_error) {
            rt->throw_val(rt, &task->error);
            return;
        }
        HxVal r = task->result;
        hx_retain_val(r);
        hx_assign_out(out, r);
    });
    add_fn(m, "attendre_tout", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_LISTE) { hx_raise(rt, "ErreurType", "concurrence.attendre_tout() attend une liste de tâches."); return; }
        auto* src = static_cast<HxList*>(a[0].as.obj);
        auto* res = new HxList();
        for (const auto& t : src->items) {
            if (t.kind != HX_TACHE) { delete res; hx_raise(rt, "ErreurType", "Élément non-tâche dans attendre_tout()."); return; }
            auto* task = static_cast<HxTask*>(t.as.obj);
            if (task->worker.joinable()) task->worker.join();
            std::lock_guard<std::mutex> lk(task->mtx);
            if (task->had_error) { delete res; rt->throw_val(rt, &task->error); return; }
            HxVal r = task->result; hx_retain_val(r); res->items.push_back(r);
        }
        hx_assign_out(out, hx_make_obj_val(res));
    });
    add_fn(m, "creer_verrou", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        hx_assign_out(out, hx_make_obj_val(new HxMutexObj()));
    });
    add_fn(m, "verrouiller", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_VERROU) { hx_raise(rt, "ErreurType", "Verrou attendu."); return; }
        static_cast<HxMutexObj*>(a[0].as.obj)->mtx.lock();
        hx_assign_out(out, hx_nul());
    });
    add_fn(m, "deverrouiller", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_VERROU) { hx_raise(rt, "ErreurType", "Verrou attendu."); return; }
        static_cast<HxMutexObj*>(a[0].as.obj)->mtx.unlock();
        hx_assign_out(out, hx_nul());
    });
    add_fn(m, "creer_canal", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        int64_t cap = hx_arg_int(a, n, 0, "capacite", 0);
        if (cap < 0) { hx_raise(rt, "ErreurValeur", "La capacité d'un canal doit être >= 0."); return; }
        hx_assign_out(out, hx_make_obj_val(new HxChannelObj(static_cast<size_t>(cap))));
    });
    add_fn(m, "envoyer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2 || a[0].kind != HX_CANAL) { hx_raise(rt, "ErreurType", "concurrence.envoyer(canal, valeur) attendu."); return; }
        rt->method_call(rt, &a[0], "envoyer", &a[1], 1, out);
    });
    add_fn(m, "recevoir", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_CANAL) { hx_raise(rt, "ErreurType", "Canal attendu."); return; }
        rt->method_call(rt, &a[0], "recevoir", nullptr, 0, out);
    });
    add_fn(m, "recevoir_delai", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2 || a[0].kind != HX_CANAL) { hx_raise(rt, "ErreurType", "concurrence.recevoir_delai(canal, ms) attendu."); return; }
        rt->method_call(rt, &a[0], "recevoir_delai", &a[1], 1, out);
    });
    add_fn(m, "fermer_canal", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_CANAL) { hx_raise(rt, "ErreurType", "Canal attendu."); return; }
        rt->method_call(rt, &a[0], "fermer", nullptr, 0, out);
    });
    add_fn(m, "est_canal_ferme", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_CANAL) { hx_raise(rt, "ErreurType", "Canal attendu."); return; }
        rt->method_call(rt, &a[0], "est_ferme", nullptr, 0, out);
    });
    add_fn(m, "avec_delai", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2) { hx_raise(rt, "ErreurValeur", "concurrence.avec_delai(tache_ou_fn, ms) attendu."); return; }
        int64_t ms = 0; hx_val_as_int(a[1], ms);
        HxVal taskVal = hx_nul();
        if (a[0].kind == HX_TACHE) {
            taskVal = a[0]; hx_retain_val(taskVal);
        } else if (a[0].kind == HX_FONCTION) {
            HxVal mod = hx_nul();
            rt->get_stdlib(rt, "concurrence", &mod);
            rt->method_call(rt, &mod, "lancer", &a[0], 1, &taskVal);
            hx_release_val(mod);
            if (rt->has_exception) { hx_release_val(taskVal); return; }
        } else {
            hx_raise(rt, "ErreurType", "concurrence.avec_delai() attend une tâche ou une fonction."); return;
        }
        auto* task = static_cast<HxTask*>(taskVal.as.obj);
        std::unique_lock<std::mutex> lk(task->mtx);
        bool done = task->cv.wait_for(lk, std::chrono::milliseconds(ms), [&]() { return task->finished; });
        if (!done) {
            task->cancelled.store(true);
            if (auto* gs = hx_gs(rt)) gs->tasks_cancelled.fetch_add(1, std::memory_order_relaxed);
            lk.unlock();
            HxVal errMsg = hx_str_new("Délai d'attente dépassé (" + std::to_string(ms) + " ms).");
            rt->make_enum(rt, "Resultat", "Echec", &errMsg, 1, out);
            hx_release_val(errMsg);
            hx_release_val(taskVal);
            return;
        }
        if (task->had_error) {
            HxVal errMsg = hx_str_new(hx_val_to_string(task->error));
            lk.unlock();
            rt->make_enum(rt, "Resultat", "Echec", &errMsg, 1, out);
            hx_release_val(errMsg);
            hx_release_val(taskVal);
            return;
        }
        HxVal r = task->result; hx_retain_val(r);
        lk.unlock();
        rt->make_enum(rt, "Resultat", "Succes", &r, 1, out);
        hx_release_val(r);
        hx_release_val(taskVal);
    });
    add_fn(m, "selectionner", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_LISTE) { hx_raise(rt, "ErreurType", "concurrence.selectionner(liste_taches, [timeout_ms]) attendu."); return; }
        auto* list = static_cast<HxList*>(a[0].as.obj);
        if (list->items.empty()) { hx_raise(rt, "ErreurValeur", "La liste de tâches est vide."); return; }
        int64_t timeoutMs = (n >= 2) ? hx_arg_int(a, n, 1, "delai_ms", -1) : -1;
        auto start = std::chrono::steady_clock::now();
        while (true) {
            for (size_t i = 0; i < list->items.size(); ++i) {
                if (list->items[i].kind != HX_TACHE) { hx_raise(rt, "ErreurType", "Élément non-tâche dans selectionner()."); return; }
                auto* t = static_cast<HxTask*>(list->items[i].as.obj);
                std::lock_guard<std::mutex> lk(t->mtx);
                if (t->finished) {
                    if (t->had_error) { rt->throw_val(rt, &t->error); return; }
                    auto* d = new HxDict();
                    HxVal k1 = hx_str_new("indice"), v1 = hx_int(static_cast<int64_t>(i));
                    HxVal k2 = hx_str_new("valeur"), v2 = t->result; hx_retain_val(v2);
                    hx_dict_set(d, k1, v1); hx_dict_set(d, k2, v2);
                    hx_release_val(k1); hx_release_val(k2); hx_release_val(v2);
                    hx_assign_out(out, hx_make_obj_val(d));
                    return;
                }
            }
            if (timeoutMs >= 0) {
                auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
                if (elapsed >= timeoutMs) {
                    hx_raise(rt, "ErreurDelai", "Aucune tâche terminée dans le délai de " + std::to_string(timeoutMs) + " ms.");
                    return;
                }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    });
    add_fn(m, "jeton_annulation", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        struct CancelToken { std::atomic<bool> cancelled{false}; std::string raison; std::mutex mtx; };
        auto* tok = new CancelToken();
        auto* h = new HxHandleObj(
            "JetonAnnulation", tok,
            [](void* p) { delete static_cast<CancelToken*>(p); },
            [](HxRuntimeAPI* rt, void* p, const char*, const char* meth, const HxVal* args, int64_t argc, HxVal* rout) -> int {
                auto* t = static_cast<CancelToken*>(p);
                std::string mm(meth);
                if (mm == "annuler") {
                    {
                        std::lock_guard<std::mutex> lk(t->mtx);
                        t->raison = argc >= 1 ? hx_val_to_string(args[0]) : "Opération annulée.";
                    }
                    t->cancelled.store(true);
                    hx_assign_out(rout, hx_bool(true));
                    return 1;
                }
                if (mm == "est_annule") {
                    hx_assign_out(rout, hx_bool(t->cancelled.load()));
                    return 1;
                }
                if (mm == "raison") {
                    std::lock_guard<std::mutex> lk(t->mtx);
                    hx_assign_out(rout, hx_str_new(t->raison));
                    return 1;
                }
                if (mm == "verifier") {
                    if (t->cancelled.load()) {
                        std::lock_guard<std::mutex> lk(t->mtx);
                        hx_raise(rt, "ErreurEtat", t->raison.empty() ? "Tâche annulée." : t->raison);
                    } else {
                        hx_assign_out(rout, hx_nul());
                    }
                    return 1;
                }
                return 0;
            },
            nullptr, nullptr);
        hx_assign_out(out, hx_make_obj_val(h));
    });
    add_fn(m, "tache_courante_annulee", [](HxRuntimeAPI*, const HxVal*, int64_t, HxVal* out) {
        bool c = (g_current_hx_task != nullptr) && g_current_hx_task->cancelled.load();
        hx_assign_out(out, hx_bool(c));
    });
    add_fn(m, "ordonnanceur_infos", [](HxRuntimeAPI* rt, const HxVal*, int64_t, HxVal* out) {
        auto* gs = hx_gs(rt);
        auto* d = new HxDict();
        auto put = [&](const char* k, int64_t v) { HxVal kv = hx_str_new(k); HxVal vv = hx_int(v); hx_dict_set(d, kv, vv); hx_release_val(kv); };
        put("taches_lancees", gs ? gs->tasks_launched.load() : 0);
        put("taches_actives", gs ? gs->tasks_active.load() : 0);
        put("taches_terminees", gs ? gs->tasks_completed.load() : 0);
        put("taches_annulees", gs ? gs->tasks_cancelled.load() : 0);
        hx_assign_out(out, hx_make_obj_val(d));
    });
    add_fn(m, "attendre_delai", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2 || a[0].kind != HX_TACHE) { hx_raise(rt, "ErreurType", "concurrence.attendre_delai(tache, ms) attendu."); return; }
        int64_t ms = 0; hx_val_as_int(a[1], ms);
        auto* task = static_cast<HxTask*>(a[0].as.obj);
        std::unique_lock<std::mutex> lk(task->mtx);
        bool done = task->cv.wait_for(lk, std::chrono::milliseconds(ms), [&]() { return task->finished; });
        if (!done) { hx_assign_out(out, hx_nul()); return; }
        if (task->had_error) { rt->throw_val(rt, &task->error); return; }
        HxVal r = task->result; hx_retain_val(r);
        hx_assign_out(out, r);
    });
    add_fn(m, "annuler", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_TACHE) { hx_raise(rt, "ErreurType", "Tâche attendue."); return; }
        static_cast<HxTask*>(a[0].as.obj)->cancelled.store(true);
        hx_assign_out(out, hx_bool(true));
    });
    add_fn(m, "est_annulee", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_TACHE) { hx_raise(rt, "ErreurType", "Tâche attendue."); return; }
        hx_assign_out(out, hx_bool(static_cast<HxTask*>(a[0].as.obj)->cancelled.load()));
    });
    add_fn(m, "est_terminee", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 1 || a[0].kind != HX_TACHE) { hx_raise(rt, "ErreurType", "Tâche attendue."); return; }
        auto* task = static_cast<HxTask*>(a[0].as.obj);
        std::lock_guard<std::mutex> lk(task->mtx);
        hx_assign_out(out, hx_bool(task->finished));
    });
    add_fn(m, "pool_lancer", [](HxRuntimeAPI* rt, const HxVal* a, int64_t n, HxVal* out) {
        if (n < 2 || a[0].kind != HX_FONCTION || a[1].kind != HX_LISTE) {
            hx_raise(rt, "ErreurType", "concurrence.pool_lancer(fonction, liste, [nb_threads]) attendu.");
            return;
        }
        auto* items = static_cast<HxList*>(a[1].as.obj);
        size_t count = items->items.size();
        int64_t workers = static_cast<int64_t>(std::thread::hardware_concurrency());
        if (workers < 2) workers = 2;
        if (n >= 3) { hx_val_as_int(a[2], workers); if (workers < 1) workers = 1; }
        if (static_cast<size_t>(workers) > count) workers = static_cast<int64_t>(count);

        std::vector<HxVal> results(count, hx_nul());
        std::atomic<size_t> nextIdx{0};
        std::mutex errMtx;
        bool hasErr = false;
        HxVal firstErr = hx_nul();
        HxRuntimeAPI parentRt = *rt;

        std::vector<std::thread> pool;
        for (int64_t w = 0; w < workers; ++w) {
            HxVal fnCopy = a[0]; hx_retain_val(fnCopy);
            pool.emplace_back([&, fnCopy, parentRt]() mutable {
                HxRuntimeAPI thRt = parentRt;
                thRt.has_exception = 0;
                thRt.thread_ctx = new HxThreadCtx();
                while (true) {
                    size_t idx = nextIdx.fetch_add(1);
                    if (idx >= count) break;
                    HxVal arg = items->items[idx];
                    hx_retain_val(arg);
                    HxVal res = hx_nul();
                    thRt.has_exception = 0;
                    thRt.call_val(&thRt, &fnCopy, &arg, 1, &res);
                    hx_release_val(arg);
                    if (thRt.has_exception) {
                        hx_release_val(res);
                        std::lock_guard<std::mutex> lk(errMtx);
                        if (!hasErr) { hasErr = true; thRt.get_exc(&thRt, &firstErr); }
                        thRt.clear_exc(&thRt);
                    } else {
                        results[idx] = res;
                    }
                }
                hx_release_val(fnCopy);
                delete static_cast<HxThreadCtx*>(thRt.thread_ctx);
            });
        }
        for (auto& t : pool) if (t.joinable()) t.join();
        if (hasErr) {
            for (auto& v : results) hx_release_val(v);
            rt->throw_val(rt, &firstErr);
            hx_release_val(firstErr);
            return;
        }
        auto* outList = new HxList();
        outList->items = std::move(results);
        hx_assign_out(out, hx_make_obj_val(outList));
    });
    return hx_make_obj_val(m);
}
