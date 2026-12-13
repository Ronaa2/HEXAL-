#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace hexal {

inline void initConsoleUtf8() {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif
}

// Length of a UTF-8 sequence given its leading byte.
inline size_t utf8CharLen(unsigned char lead) {
    if ((lead & 0x80) == 0) return 1;
    if ((lead & 0xE0) == 0xC0) return 2;
    if ((lead & 0xF0) == 0xE0) return 3;
    if ((lead & 0xF8) == 0xF0) return 4;
    return 1;
}

// Count Unicode code points in a UTF-8 string.
inline size_t utf8Length(const std::string& s) {
    size_t count = 0;
    for (size_t i = 0; i < s.size(); ) {
        size_t len = utf8CharLen(static_cast<unsigned char>(s[i]));
        if (i + len > s.size()) len = s.size() - i;
        i += len;
        ++count;
    }
    return count;
}

// Decode a single UTF-8 code point starting at index `i`, advancing `i`.
inline uint32_t utf8DecodeNext(const std::string& s, size_t& i) {
    if (i >= s.size()) return 0;
    unsigned char c0 = static_cast<unsigned char>(s[i]);
    if (c0 < 0x80) {
        ++i;
        return c0;
    }
    if ((c0 & 0xE0) == 0xC0 && i + 1 < s.size()) {
        uint32_t cp = ((c0 & 0x1F) << 6) | (static_cast<unsigned char>(s[i + 1]) & 0x3F);
        i += 2;
        return cp;
    }
    if ((c0 & 0xF0) == 0xE0 && i + 2 < s.size()) {
        uint32_t cp = ((c0 & 0x0F) << 12)
                    | ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 6)
                    | (static_cast<unsigned char>(s[i + 2]) & 0x3F);
        i += 3;
        return cp;
    }
    if ((c0 & 0xF8) == 0xF0 && i + 3 < s.size()) {
        uint32_t cp = ((c0 & 0x07) << 18)
                    | ((static_cast<unsigned char>(s[i + 1]) & 0x3F) << 12)
                    | ((static_cast<unsigned char>(s[i + 2]) & 0x3F) << 6)
                    | (static_cast<unsigned char>(s[i + 3]) & 0x3F);
        i += 4;
        return cp;
    }
    ++i;
    return c0;
}

// Encode a Unicode code point to UTF-8.
inline std::string utf8Encode(uint32_t cp) {
    std::string out;
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0x10FFFF) {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
    return out;
}

// Extract the n-th Unicode character (supports negative indices) as a UTF-8 string.
inline bool utf8CharAt(const std::string& s, int64_t idx, std::string& out) {
    std::vector<std::pair<size_t, size_t>> spans;
    for (size_t i = 0; i < s.size(); ) {
        size_t len = utf8CharLen(static_cast<unsigned char>(s[i]));
        if (i + len > s.size()) len = s.size() - i;
        spans.push_back({i, len});
        i += len;
    }
    int64_t n = static_cast<int64_t>(spans.size());
    if (idx < 0) idx += n;
    if (idx < 0 || idx >= n) return false;
    out = s.substr(spans[static_cast<size_t>(idx)].first, spans[static_cast<size_t>(idx)].second);
    return true;
}

// Convert UTF-8 to lowercase (ASCII + French accented letters).
inline std::string utf8ToLower(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ) {
        uint32_t cp = utf8DecodeNext(s, i);
        if (cp >= 'A' && cp <= 'Z') cp += 32;
        else if (cp >= 0xC0 && cp <= 0xD6) cp += 32;      // À..Ö -> à..ö
        else if (cp >= 0xD8 && cp <= 0xDE) cp += 32;      // Ø..Þ -> ø..þ
        else if (cp == 0x0152) cp = 0x0153;               // Œ -> œ
        else if (cp == 0x0178) cp = 0x00FF;               // Ÿ -> ÿ
        out += utf8Encode(cp);
    }
    return out;
}

// Convert UTF-8 to uppercase (ASCII + French accented letters).
inline std::string utf8ToUpper(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); ) {
        uint32_t cp = utf8DecodeNext(s, i);
        if (cp >= 'a' && cp <= 'z') cp -= 32;
        else if (cp >= 0xE0 && cp <= 0xF6) cp -= 32;      // à..ö -> À..Ö
        else if (cp >= 0xF8 && cp <= 0xFE) cp -= 32;      // ø..þ -> Ø..Þ
        else if (cp == 0x0153) cp = 0x0152;               // œ -> Œ
        else if (cp == 0x00FF) cp = 0x0178;               // ÿ -> Ÿ
        out += utf8Encode(cp);
    }
    return out;
}

} // namespace hexal
