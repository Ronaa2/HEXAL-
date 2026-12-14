#include "parser/formatter.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <vector>

namespace hexal {

static std::string trimLine(const std::string& s) {
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r')) --e;
    return s.substr(b, e - b);
}

static std::string firstWord(const std::string& s) {
    size_t i = 0;
    while (i < s.size() && (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '_' || static_cast<unsigned char>(s[i]) >= 128)) {
        ++i;
    }
    return s.substr(0, i);
}

static std::string secondWord(const std::string& s) {
    size_t i = 0;
    while (i < s.size() && (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '_' || static_cast<unsigned char>(s[i]) >= 128)) ++i;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t')) ++i;
    size_t start = i;
    while (i < s.size() && (std::isalnum(static_cast<unsigned char>(s[i])) || s[i] == '_' || static_cast<unsigned char>(s[i]) >= 128)) ++i;
    return s.substr(start, i - start);
}

static bool startsBlock(const std::string& trimmed) {
    if (trimmed.empty() || trimmed[0] == '#') return false;
    std::string w1 = firstWord(trimmed);
    std::string w2 = secondWord(trimmed);
    if (w1 == "si" || w1 == "repeter" || w1 == "tantque" || w1 == "pour" ||
        w1 == "selon" || w1 == "classe" || w1 == "structure" || w1 == "avec" ||
        w1 == "enumeration" || w1 == "essayer" || w1 == "constructeur" || w1 == "tester") {
        // Avoid single-line ternary or inline arrow
        if (w1 == "si" && trimmed.find("alors") == std::string::npos) return false;
        return true;
    }
    if (w1 == "macro" && trimmed.find("=>") == std::string::npos) return true;
    if (w1 == "interface" && !w2.empty() && trimmed.size() > 9 && std::isspace(static_cast<unsigned char>(trimmed[9]))) {
        return true;
    }
    if (w1 == "fonction" && trimmed.find("=>") == std::string::npos) return true;
    if ((w1 == "asynchrone" || w1 == "async") && w2 == "fonction" && trimmed.find("=>") == std::string::npos) return true;
    if ((w1 == "public" || w1 == "prive") && (w2 == "fonction" || w2 == "constructeur" || w2 == "asynchrone")) {
        if (trimmed.find("=>") == std::string::npos) return true;
    }
    return false;
}

static bool isMiddleClause(const std::string& w1) {
    return w1 == "sinon" || w1 == "sinonsi" || w1 == "attraper" || w1 == "enfin" || w1 == "cas" || w1 == "defaut" || w1 == "défaut";
}

std::string formaterSourceHexal(const std::string& source) {
    std::istringstream iss(source);
    std::ostringstream out;
    std::string raw;
    int indent = 0;
    int selonDepth = 0;
    bool inCas = false;
    bool prevBlank = false;
    bool firstLine = true;

    while (std::getline(iss, raw)) {
        std::string line = trimLine(raw);
        if (line.empty()) {
            if (!firstLine && !prevBlank) {
                out << "\n";
                prevBlank = true;
            }
            continue;
        }
        prevBlank = false;
        firstLine = false;

        std::string w1 = firstWord(line);
        if (w1 == "fin") {
            if (inCas && selonDepth > 0) {
                indent = std::max(0, indent - 1);
                inCas = false;
            }
            indent = std::max(0, indent - 1);
            if (selonDepth > 0) --selonDepth;
            out << std::string(static_cast<size_t>(indent) * 4, ' ') << line << "\n";
            continue;
        }

        if (w1 == "cas" || w1 == "defaut" || w1 == "défaut" || (w1 == "sinon" && inCas && selonDepth > 0)) {
            if (inCas) indent = std::max(0, indent - 1);
            out << std::string(static_cast<size_t>(indent) * 4, ' ') << line << "\n";
            ++indent;
            inCas = true;
            continue;
        }

        if (isMiddleClause(w1)) {
            int cur = std::max(0, indent - 1);
            out << std::string(static_cast<size_t>(cur) * 4, ' ') << line << "\n";
            continue;
        }

        out << std::string(static_cast<size_t>(indent) * 4, ' ') << line << "\n";

        if (startsBlock(line)) {
            ++indent;
            if (w1 == "selon") ++selonDepth;
        }
    }
    return out.str();
}

} // namespace hexal
