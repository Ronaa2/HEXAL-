#include "common/diagnostic.hpp"
#include "common/utf8.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iomanip>
#include <sstream>

namespace hexal {

namespace {

bool g_langInit = false;
DiagLang g_diagLang = DiagLang::FR;

void ensureLangInit() {
    if (g_langInit) return;
    g_langInit = true;
    if (const char* env = std::getenv("HEXAL_LANG")) {
        g_diagLang = parseDiagLang(env);
    }
}

std::string toLowerAscii(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

uint32_t foldAccentCodepoint(uint32_t cp) {
    if (cp >= 'A' && cp <= 'Z') return cp + 32;
    switch (cp) {
        case 0x00C0: case 0x00C1: case 0x00C2: case 0x00C3: case 0x00C4:
        case 0x00E0: case 0x00E1: case 0x00E2: case 0x00E3: case 0x00E4: return 'a';
        case 0x00C7: case 0x00E7: return 'c';
        case 0x00C8: case 0x00C9: case 0x00CA: case 0x00CB:
        case 0x00E8: case 0x00E9: case 0x00EA: case 0x00EB: return 'e';
        case 0x00CC: case 0x00CD: case 0x00CE: case 0x00CF:
        case 0x00EC: case 0x00ED: case 0x00EE: case 0x00EF: return 'i';
        case 0x00D1: case 0x00F1: return 'n';
        case 0x00D2: case 0x00D3: case 0x00D4: case 0x00D5: case 0x00D6:
        case 0x00F2: case 0x00F3: case 0x00F4: case 0x00F5: case 0x00F6: return 'o';
        case 0x00D9: case 0x00DA: case 0x00DB: case 0x00DC:
        case 0x00F9: case 0x00FA: case 0x00FB: case 0x00FC: return 'u';
        case 0x00DD: case 0x00FD: case 0x00FF: return 'y';
        default: return cp;
    }
}

std::vector<uint32_t> toFoldedCodepoints(const std::string& s) {
    std::vector<uint32_t> out;
    size_t i = 0;
    while (i < s.size()) {
        uint32_t cp = utf8DecodeNext(s, i);
        out.push_back(foldAccentCodepoint(cp));
    }
    return out;
}

int levenshteinCodepoints(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    size_t m = a.size(), n = b.size();
    std::vector<int> prev(n + 1), cur(n + 1);
    for (size_t j = 0; j <= n; ++j) prev[j] = static_cast<int>(j);
    for (size_t i = 1; i <= m; ++i) {
        cur[0] = static_cast<int>(i);
        for (size_t j = 1; j <= n; ++j) {
            int cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + cost});
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1]) {
                // Damerau transposition cost 1 (approximated cleanly)
                cur[j] = std::min(cur[j], prev[j - 1] + 1);
            }
        }
        std::swap(prev, cur);
    }
    return prev[n];
}

std::string extractLine(const std::string& source, int lineNum) {
    if (source.empty() || lineNum <= 0) return "";
    std::istringstream iss(source);
    std::string lineStr;
    int cur = 0;
    while (std::getline(iss, lineStr)) {
        ++cur;
        if (cur == lineNum) {
            if (!lineStr.empty() && lineStr.back() == '\r') lineStr.pop_back();
            return lineStr;
        }
    }
    return "";
}

std::string applyFixPreview(const std::string& lineStr, const DiagFix& fix) {
    if (lineStr.empty() || fix.colDebut < 1 || fix.colFin < fix.colDebut) return "";
    std::vector<size_t> byteOffs;
    size_t i = 0;
    while (i < lineStr.size()) {
        byteOffs.push_back(i);
        utf8DecodeNext(lineStr, i);
    }
    byteOffs.push_back(lineStr.size());
    size_t sIdx = static_cast<size_t>(fix.colDebut - 1);
    size_t eIdx = static_cast<size_t>(fix.colFin - 1);
    if (sIdx >= byteOffs.size() || eIdx >= byteOffs.size() || sIdx > eIdx) return "";
    return lineStr.substr(0, byteOffs[sIdx]) + fix.remplacement + lineStr.substr(byteOffs[eIdx]);
}

const char* severityLabel(DiagSeverite sev, DiagLang lang) {
    switch (lang) {
        case DiagLang::EN:
            switch (sev) {
                case DiagSeverite::Erreur: return "ERROR";
                case DiagSeverite::Avertissement: return "WARNING";
                case DiagSeverite::Info: return "INFO";
                case DiagSeverite::Conseil: return "HINT";
                case DiagSeverite::Optimisation: return "OPTIMIZATION";
            }
            break;
        case DiagLang::ES:
            switch (sev) {
                case DiagSeverite::Erreur: return "ERROR";
                case DiagSeverite::Avertissement: return "ADVERTENCIA";
                case DiagSeverite::Info: return "INFO";
                case DiagSeverite::Conseil: return "CONSEJO";
                case DiagSeverite::Optimisation: return "OPTIMIZACIÓN";
            }
            break;
        case DiagLang::DE:
            switch (sev) {
                case DiagSeverite::Erreur: return "FEHLER";
                case DiagSeverite::Avertissement: return "WARNUNG";
                case DiagSeverite::Info: return "INFO";
                case DiagSeverite::Conseil: return "HINWEIS";
                case DiagSeverite::Optimisation: return "OPTIMIERUNG";
            }
            break;
        case DiagLang::FR:
        default:
            switch (sev) {
                case DiagSeverite::Erreur: return "ERREUR";
                case DiagSeverite::Avertissement: return "AVERTISSEMENT";
                case DiagSeverite::Info: return "INFO";
                case DiagSeverite::Conseil: return "CONSEIL";
                case DiagSeverite::Optimisation: return "OPTIMISATION";
            }
            break;
    }
    return "ERREUR";
}

const char* severityJson(DiagSeverite sev) {
    switch (sev) {
        case DiagSeverite::Erreur: return "erreur";
        case DiagSeverite::Avertissement: return "avertissement";
        case DiagSeverite::Info: return "info";
        case DiagSeverite::Conseil: return "conseil";
        case DiagSeverite::Optimisation: return "optimisation";
    }
    return "erreur";
}

} // namespace

DiagLang getDiagLang() {
    ensureLangInit();
    return g_diagLang;
}

void setDiagLang(DiagLang lang) {
    g_langInit = true;
    g_diagLang = lang;
}

DiagLang parseDiagLang(const std::string& s) {
    std::string l = toLowerAscii(s);
    if (l.rfind("en", 0) == 0) return DiagLang::EN;
    if (l.rfind("es", 0) == 0) return DiagLang::ES;
    if (l.rfind("de", 0) == 0) return DiagLang::DE;
    return DiagLang::FR;
}

std::string diagLangCode(DiagLang lang) {
    switch (lang) {
        case DiagLang::EN: return "en";
        case DiagLang::ES: return "es";
        case DiagLang::DE: return "de";
        case DiagLang::FR: default: return "fr";
    }
}

std::string jsonEscape(const std::string& s) {
    std::ostringstream o;
    for (unsigned char c : s) {
        switch (c) {
            case '"': o << "\\\""; break;
            case '\\': o << "\\\\"; break;
            case '\b': o << "\\b"; break;
            case '\f': o << "\\f"; break;
            case '\n': o << "\\n"; break;
            case '\r': o << "\\r"; break;
            case '\t': o << "\\t"; break;
            default:
                if (c < 0x20) {
                    o << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(c) << std::dec;
                } else {
                    o << static_cast<char>(c);
                }
        }
    }
    return o.str();
}

std::string trouverMeilleureSuggestion(const std::string& cible,
                                       const std::vector<std::string>& candidats,
                                       int maxDist) {
    if (cible.empty() || candidats.empty()) return "";
    auto targetCps = toFoldedCodepoints(cible);
    bool targetLower = !cible.empty() && std::islower(static_cast<unsigned char>(cible[0]));
    // Allow smaller threshold for short identifiers
    int limit = std::min(maxDist, std::max(1, static_cast<int>(targetCps.size()) / 2 + 1));
    int bestDist = limit + 1;
    int bestPenalty = 999;
    std::string best;
    for (const auto& cand : candidats) {
        if (cand == cible || cand.empty()) continue;
        auto candCps = toFoldedCodepoints(cand);
        int d = levenshteinCodepoints(targetCps, candCps);
        if (d > limit) continue;
        // Prefer matching initial letter case (e.g. "resultat" -> "résultat" over type "Resultat")
        bool candLower = std::islower(static_cast<unsigned char>(cand[0])) || static_cast<unsigned char>(cand[0]) >= 0x80;
        int penalty = (targetLower == candLower) ? 0 : 1;
        if (d < bestDist || (d == bestDist && penalty < bestPenalty)) {
            bestDist = d;
            bestPenalty = penalty;
            best = cand;
        }
    }
    return (bestDist <= limit) ? best : "";
}

const std::vector<DiagCatalogEntry>& getDiagCatalog() {
    static const std::vector<DiagCatalogEntry> cat = {
        {"E1001", "Lexique", "Lexical",
         "CHAÎNE NON TERMINÉE", "UNTERMINATED STRING", "CADENA SIN TERMINAR", "UNBEENDETE ZEICHENKETTE",
         "Une chaîne de caractères a été ouverte sans guillemet fermant avant la fin de la ligne ou du fichier.",
         "A string literal was opened without a matching closing quote.",
         "Se abrió una cadena de texto sin comilla de cierre.",
         "Eine Zeichenkette wurde ohne schließendes Anführungszeichen geöffnet.",
         "Ajoute le guillemet fermant (\") ou utilise \"\"\"...\"\"\" pour une chaîne multiligne.",
         "Add the closing quote (\") or use \"\"\"...\"\"\" for multi-line strings.",
         "Agrega la comilla de cierre (\") o usa \"\"\"...\"\"\" para cadenas multilínea.",
         "Füge das schließende Anführungszeichen (\") hinzu oder nutze \"\"\"...\"\"\"."},

        {"E1002", "Lexique", "Lexical",
         "NOMBRE INVALIDE", "INVALID NUMBER LITERAL", "NÚMERO INVÁLIDO", "UNGÜLTIGES ZAHLENLITERAL",
         "Le littéral numérique contient une séquence mal formée (base hexadécimale, binaire ou décimale).",
         "The numeric literal contains a malformed sequence.",
         "El literal numérico contiene una secuencia mal formada.",
         "Das Zahlenliteral enthält eine ungültige Sequenz.",
         "Vérifie le format du nombre (ex: 42, 3.14, 0xFF, 0b1010, 1_000).",
         "Check the number format (e.g. 42, 3.14, 0xFF, 0b1010, 1_000).",
         "Verifica el formato numérico (ej. 42, 3.14, 0xFF, 0b1010).",
         "Prüfe das Zahlenformat (z.B. 42, 3.14, 0xFF, 0b1010)."},

        {"E1003", "Lexique", "Lexical",
         "CARACTÈRE INCONNU", "UNEXPECTED CHARACTER", "CARÁCTER DESCONOCIDO", "UNBEKANNTES ZEICHEN",
         "Le compilateur a rencontré un symbole qui ne fait pas partie de la syntaxe HEXAL.",
         "The lexer encountered a character that is not part of HEXAL syntax.",
         "El analizador léxico encontró un carácter no válido.",
         "Der Lexer traf auf ein ungültiges Zeichen.",
         "Supprime ou remplace ce caractère inattendu.",
         "Remove or replace the unexpected character.",
         "Elimina o reemplaza el carácter inesperado.",
         "Entferne oder ersetze das unerwartete Zeichen."},

        {"E2001", "Syntaxe", "Syntax",
         "ERREUR DE SYNTAXE", "SYNTAX ERROR", "ERROR DE SINTAXIS", "SYNTAXFEHLER",
         "Un délimiteur ou un élément attendu par la grammaire HEXAL est manquant ou mal placé.",
         "An expected delimiter or grammar token in HEXAL is missing or misplaced.",
         "Falta un delimitador esperado por la gramática.",
         "Ein erwartetes Trennzeichen fehlt.",
         "Vérifie les parenthèses, crochets, accolades et la structure de l'instruction.",
         "Check parentheses, brackets, braces, and statement structure.",
         "Revisa los paréntesis y la estructura de la instrucción.",
         "Überprüfe Klammern und Anweisungsstruktur."},

        {"E2002", "Syntaxe", "Syntax",
         "MOT-CLÉ ATTENDU", "EXPECTED KEYWORD", "PALABRA CLAVE ESPERADA", "SCHLÜSSELWORT ERWARTET",
         "Un mot-clé structurel HEXAL (alors, faire, fois, fin, importer, comme) est manquant.",
         "A structural HEXAL keyword (alors, faire, fois, fin, importer, comme) is missing.",
         "Falta una palabra clave estructural de HEXAL.",
         "Ein strukturelles HEXAL-Schlüsselwort fehlt.",
         "Ajoute le mot-clé manquant (ex: « si cond alors ... fin », « tantque cond faire ... fin »).",
         "Add the missing keyword (e.g. 'si cond alors ... fin').",
         "Agrega la palabra clave faltante.",
         "Füge das fehlende Schlüsselwort hinzu."},

        {"E2003", "Syntaxe", "Syntax",
         "OPÉRATEUR D'AFFECTATION ATTENDU", "EXPECTED ASSIGNMENT OPERATOR", "OPERADOR DE ASIGNACIÓN ESPERADO", "ZUWEISUNGSOPERATOR ERWARTET",
         "L'instruction « affecter » doit être suivie de « = » ou d'un opérateur composé (+=, -=, *=, /=).",
         "The 'affecter' statement must be followed by '=' or a compound assignment operator.",
         "La instrucción 'affecter' requiere '=' o un operador compuesto.",
         "Die 'affecter'-Anweisung erfordert '=' oder einen zusammengesetzten Operator.",
         "Écris « affecter variable = valeur » ou simplement « variable = valeur ».",
         "Write 'affecter variable = value' or simply 'variable = value'.",
         "Escribe 'affecter variable = valor'.",
         "Schreibe 'affecter variable = wert'."},

        {"E2004", "Syntaxe", "Syntax",
         "CIBLE D'AFFECTATION INVALIDE", "INVALID ASSIGNMENT TARGET", "DESTINO DE ASIGNACIÓN INVÁLIDO", "UNGÜLTIGES ZUWEISUNGSZIEL",
         "Seule une variable, un élément indexé (`liste[i]`) ou un attribut (`objet.champ`) peut recevoir une affectation.",
         "Only a variable, indexed element, or attribute can be assigned to.",
         "Solo se puede asignar a una variable, índice o atributo.",
         "Nur Variablen, indizierte Elemente oder Attribute können zugewiesen werden.",
         "Place une variable ou un attribut modifiable à gauche du signe « = ».",
         "Put a mutable variable or attribute on the left-hand side of '='.",
         "Coloca una variable o atributo a la izquierda de '='.",
         "Setze eine änderbare Variable links von '='."},

        {"E2005", "Syntaxe", "Syntax",
         "BORNE 'À' MANQUANTE DANS BOUCLE POUR", "MISSING 'a'/'à' IN FOR LOOP", "FALTA 'a' EN BUCLE POUR", "FEHLENDES 'a' IN POUR-SCHLEIFE",
         "Une boucle avec compteur s'écrit « pour i de debut a fin [pas p] faire ... fin ».",
         "A counter loop uses the form 'pour i de start a end [pas step] faire ... fin'.",
         "Un bucle con contador requiere 'a' o 'à' entre inicio y fin.",
         "Eine Zählschleife erfordert 'a' oder 'à' zwischen Start und Ende.",
         "Ajoute le mot-clé « a » ou « à » entre la borne de début et la borne de fin.",
         "Add 'a' or 'à' between start and end bounds.",
         "Agrega 'a' o 'à' entre el inicio y el fin.",
         "Füge 'a' oder 'à' zwischen Start und Ende ein."},

        {"E2006", "Syntaxe", "Syntax",
         "CLAUSE DE BOUCLE POUR MANQUANTE", "MISSING 'dans' OR 'de' IN FOR LOOP", "FALTA 'dans' O 'de' EN POUR", "FEHLENDES 'dans' ODER 'de' IN POUR",
         "Après la variable de boucle « pour », il faut indiquer soit « dans <collection> » soit « de <debut> a <fin> ».",
         "After the loop variable in 'pour', specify either 'dans <iterable>' or 'de <start> a <end>'.",
         "Después de la variable de 'pour', usa 'dans' o 'de'.",
         "Nach der Schleifenvariable von 'pour' muss 'dans' oder 'de' folgen.",
         "Utilise « pour x dans liste faire » ou « pour i de 0 a 10 faire ».",
         "Use 'pour x dans list faire' or 'pour i de 0 a 10 faire'.",
         "Usa 'pour x dans lista faire' o 'pour i de 0 a 10 faire'.",
         "Nutze 'pour x dans liste faire' oder 'pour i de 0 a 10 faire'."},

        {"E2007", "Syntaxe", "Syntax",
         "CLAUSE INVALIDE DANS SELON", "INVALID CLAUSE IN SELON", "CLÁUSULA INVÁLIDA EN SELON", "UNGÜLTIGE KLAUSEL IN SELON",
         "À l'intérieur d'un bloc « selon », seules les clauses « cas », « sinon », « defaut » ou « fin » sont autorisées.",
         "Inside a 'selon' block, only 'cas', 'sinon', 'defaut', or 'fin' clauses are allowed.",
         "Dentro de 'selon' solo se permiten 'cas', 'sinon', 'defaut' o 'fin'.",
         "Innerhalb von 'selon' sind nur 'cas', 'sinon', 'defaut' oder 'fin' zulässig.",
         "Commence chaque branche par « cas <motif> » ou termine par « sinon » puis « fin ».",
         "Start each branch with 'cas <pattern>' or end with 'sinon' and 'fin'.",
         "Comienza cada rama con 'cas <patrón>' o termina con 'sinon' y 'fin'.",
         "Beginne jeden Zweig mit 'cas <Muster>' oder beende mit 'sinon' und 'fin'."},

        {"E2008", "Syntaxe", "Syntax",
         "INDICE VIDE ENTRE CROCHETS", "EMPTY INDEX EXPRESSION", "ÍNDICE VACÍO", "LEERER INDEXAUSDRUCK",
         "Des crochets vides `[]` ne peuvent pas être utilisés pour indexer une valeur.",
         "Empty brackets '[]' cannot be used to index a value.",
         "No se pueden usar corchetes vacíos '[]' para indexar.",
         "Leere Klammern '[]' sind für die Indizierung ungültig.",
         "Indique un indice entier ou une clé entre les crochets (ex: `liste[0]`, `dico[\"cle\"]`).",
         "Provide an index or key inside brackets (e.g. list[0]).",
         "Proporciona un índice o clave entre corchetes.",
         "Gib einen Index oder Schlüssel zwischen den Klammern an."},

        {"E2009", "Syntaxe", "Syntax",
         "INTERPOLATION NON FERMÉE", "UNCLOSED F-STRING INTERPOLATION", "INTERPOLACIÓN SIN CERRAR", "NICHT GESCHLOSSENE INTERPOLATION",
         "Une accolade ouvrante « { » dans un texte formaté `f\"...\"` n'a pas d'accolade fermante « } ».",
         "An opening '{' inside an f-string lacks a matching closing '}'.",
         "Falta '}' para cerrar una expresión en un texto formateado.",
         "Eine öffnende '{' in einer f-Zeichenkette hat keine schließende '}'.",
         "Ferme l'expression avec « } » ou double l'accolade « {{ » pour un caractère littéral.",
         "Close the expression with '}' or double it as '{{' for a literal brace.",
         "Cierra con '}' o duplica '{{' para un carácter literal.",
         "Schließe mit '}' oder verdopple '{{' für ein literales Zeichen."},

        {"E2010", "Syntaxe", "Syntax",
         "EXPRESSION ATTENDUE", "EXPRESSION EXPECTED", "EXPRESIÓN ESPERADA", "AUSDRUCK ERWARTET",
         "Le compilateur attendait une valeur, une variable, un littéral ou une opération valide à cet emplacement.",
         "The parser expected a valid expression at this position.",
         "El analizador esperaba una expresión válida aquí.",
         "Der Parser erwartete hier einen gültigen Ausdruck.",
         "Complète l'expression ou supprime le symbole inattendu.",
         "Complete the expression or remove the unexpected token.",
         "Completa la expresión o elimina el símbolo inesperado.",
         "Vervollständige den Ausdruck oder entferne das unerwartete Symbol."},

        {"E2015", "Macros", "Macros",
         "RÉCURSION DE MACRO EXCESSIVE", "EXCESSIVE MACRO RECURSION", "RECURSIÓN DE MACRO EXCESIVA", "ÜBERMÄSSIGE MAKRO-REKURSION",
         "L'expansion d'une macro a dépassé la limite de sécurité (32 niveaux imbriqués), signe probable d'une boucle infinie.",
         "Macro expansion exceeded the safety depth limit (32 nested levels).",
         "La expansión de macro superó el límite de profundidad segura (32).",
         "Die Makro-Expansion überschritt das Sicherheitslimit von 32 Ebenen.",
         "Supprime l'auto-référence de la macro ou utilise une fonction récursive classique.",
         "Remove the macro self-recursion or use a regular recursive function.",
         "Elimina la recursión infinita de la macro o usa una función.",
         "Entferne die Makro-Rekursion oder verwende eine normale Funktion."},

        {"E2016", "Macros", "Macros",
         "ARITÉ DE MACRO INCORRECTE", "WRONG MACRO ARITY", "ARIDAD DE MACRO INCORRECTA", "FALSCHE MAKRO-ARITÄT",
         "La macro a été invoquée avec un nombre d'arguments différent de sa déclaration.",
         "The macro was invoked with a different number of arguments than declared.",
         "La macro recibió un número incorrecto de argumentos.",
         "Das Makro wurde mit der falschen Anzahl an Argumenten aufgerufen.",
         "Passe exactement le nombre de paramètres définis dans « macro nom(...) ».",
         "Pass the exact number of parameters declared in the macro.",
         "Pasa exactamente los parámetros declarados en la macro.",
         "Übergib genau die deklarierte Anzahl an Makro-Parametern."},

        {"E2017", "Macros", "Macros",
         "MACRO DE BLOC UTILISÉE COMME EXPRESSION", "BLOCK MACRO USED AS EXPRESSION", "MACRO DE BLOQUE USADA COMO EXPRESIÓN", "BLOCK-MAKRO ALS AUSDRUCK VERWENDET",
         "Une macro contenant des instructions (`macro m(...) ... fin`) ne produit pas de valeur directe.",
         "A block macro cannot be evaluated inside an expression.",
         "Una macro de bloque no puede usarse como expresión.",
         "Ein Block-Makro kann nicht als Ausdruck verwendet werden.",
         "Déclare une macro d'expression avec « => » (`macro m(x) => ...`) ou appelle-la comme instruction.",
         "Declare an expression macro with '=>' or invoke it as a statement.",
         "Declara una macro de expresión con '=>' o llámala como instrucción.",
         "Deklariere ein Ausdrucks-Makro mit '=>' oder rufe es als Anweisung auf."},

        {"E3001", "Typage", "Typing",
         "TYPE INCONNU", "UNKNOWN TYPE", "TIPO DESCONOCIDO", "UNBEKANNTER TYP",
         "Le type annoté n'est ni un type intégré (entier, decimal, texte, booleen, liste, dictionnaire, Resultat, Option...) ni une classe/structure/énumération déclarée.",
         "The annotated type is neither a built-in type nor a declared class, struct, enum, or alias.",
         "El tipo anotado no corresponde a ningún tipo integrado ni declarado.",
         "Der angegebene Typ ist weder eingebaut noch deklariert.",
         "Vérifie l'orthographe du type ou déclare la classe/structure/alias avant de l'utiliser.",
         "Check the type spelling or declare the class/struct/alias before use.",
         "Verifica la ortografía del tipo o decláralo antes de usarlo.",
         "Prüfe die Schreibweise des Typs oder deklariere ihn vor der Verwendung."},

        {"E3002", "Typage", "Typing",
         "VALEUR PAR DÉFAUT INCOMPATIBLE", "INCOMPATIBLE DEFAULT PARAMETER", "VALOR POR DEFECTO INCOMPATIBLE", "INKOMPATIBLER STANDARDWERT",
         "La valeur par défaut d'un paramètre ne correspond pas au type statique déclaré pour ce paramètre.",
         "A parameter's default value does not match its declared static type.",
         "El valor por defecto no coincide con el tipo declarado del parámetro.",
         "Der Standardwert passt nicht zum deklarierten Parametertyp.",
         "Adapte la valeur par défaut ou corrige le type du paramètre.",
         "Fix the default value or the parameter's type annotation.",
         "Corrige el valor por defecto o el tipo del parámetro.",
         "Passe den Standardwert oder den Parametertyp an."},

        {"E3003", "Typage", "Typing",
         "TYPE D'INITIALISATION INCOMPATIBLE", "INCOMPATIBLE INITIALIZER TYPE", "TIPO DE INICIALIZACIÓN INCOMPATIBLE", "INKOMPATIBLER INITIALISIERUNGSTYP",
         "La valeur affectée à la variable ne correspond pas au type statique déclaré.",
         "The assigned value does not match the declared static type.",
         "El valor asignado no coincide con el tipo estático declarado.",
         "Der zugewiesene Wert passt nicht zum deklarierten Typ.",
         "Convertis explicitement la valeur (entier(), decimal(), texte()) ou corrige l'annotation de type.",
         "Explicitly convert the value (entier(), decimal(), texte()) or fix the type annotation.",
         "Convierte explícitamente el valor o corrige la anotación de type.",
         "Konvertiere den Wert explizit oder korrigiere die Typannotation."},

        {"E3004", "Portée", "Scope",
         "VARIABLE NON DÉCLARÉE", "UNDECLARED VARIABLE", "VARIABLE NO DECLARADA", "NICHT DEKLARIERTE VARIABLE",
         "Tu tentes de modifier une variable qui n'a pas encore été déclarée dans cette portée.",
         "You are trying to assign to a variable that has not been declared in this scope.",
         "Intentas asignar a una variable que no ha sido declarada en este ámbito.",
         "Du versuchst einer nicht deklarierten Variable einen Wert zuzuweisen.",
         "Déclare la variable avec « variable nom = ... » ou corrige son orthographe.",
         "Declare the variable with 'variable name = ...' or fix its spelling.",
         "Declara la variable con 'variable nombre = ...' o corrige su nombre.",
         "Deklariere die Variable mit 'variable name = ...' oder korrigiere die Schreibweise."},

        {"E3005", "Immutabilité", "Immutability",
         "MODIFICATION D'UNE CONSTANTE", "CANNOT ASSIGN TO CONSTANT", "NO SE PUEDE MODIFICAR UNA CONSTANTE", "KONSTANTE KANN NICHT GEÄNDERT WERDEN",
         "Une constante déclarée avec « constante » est immuable et ne peut pas être réaffectée.",
         "A symbol declared with 'constante' is immutable and cannot be reassigned.",
         "Una constante declarada con 'constante' es inmutable.",
         "Eine mit 'constante' deklarierte Konstante ist unveränderlich.",
         "Remplace « constante » par « variable » si la valeur doit évoluer.",
         "Use 'variable' instead of 'constante' if this value needs to change.",
         "Usa 'variable' en lugar de 'constante' si el valor debe cambiar.",
         "Verwende 'variable' statt 'constante', wenn der Wert änderbar sein soll."},

        {"E3006", "Typage", "Typing",
         "AFFECTATION DE TYPE INCOMPATIBLE", "INCOMPATIBLE ASSIGNMENT TYPE", "ASIGNACIÓN DE TIPO INCOMPATIBLE", "INKOMPATIBLE ZUWEISUNG",
         "La nouvelle valeur n'est pas compatible avec le type statique de la variable.",
         "The new value is incompatible with the variable's static type.",
         "El nuevo valor es incompatible con el tipo estático de la variable.",
         "Der neue Wert ist nicht kompatibel mit dem Typ der Variable.",
         "Utilise une conversion explicite ou conserve un type cohérent.",
         "Use an explicit conversion or keep a consistent value type.",
         "Usa una conversión explícita o mantén un tipo coherente.",
         "Verwende eine explizite Konvertierung oder behalte denselben Typ bei."},

        {"E3007", "Encapsulation", "Encapsulation",
         "ACCÈS PRIVÉ INTERDIT", "PRIVATE MEMBER ACCESS DENIED", "ACCESO PRIVADO DENEGADO", "ZUGRIFF AUF PRIVATES MITGLIED VERWEIGERT",
         "Ce membre est marqué « prive » et n'est accessible que depuis les méthodes de sa propre classe.",
         "This member is marked 'prive' and can only be accessed inside its own class.",
         "Este miembro es privado y solo puede accederse dentro de su propia clase.",
         "Dieses Mitglied ist als 'prive' markiert und nur innerhalb seiner Klasse zugänglich.",
         "Passe par une méthode publique ou retire le modificateur « prive ».",
         "Access it through a public method or remove the 'prive' modifier.",
         "Accede mediante un método público o cambia su visibilidad.",
         "Greife über eine öffentliche Methode darauf zu oder ändere die Sichtbarkeit."},

        {"E3008", "Typage", "Typing",
         "CONDITION BOOLÉENNE ATTENDUE", "BOOLEAN CONDITION EXPECTED", "CONDICIÓN BOOLEANA ESPERADA", "BOOLESCHE BEDINGUNG ERWARTET",
         "Les instructions « si », « verifier », les gardes « cas ... si » et l'opérateur ternaire exigent une condition booléenne.",
         "Conditions in 'si', 'verifier', guards, and ternaries must evaluate to a boolean.",
         "Las condiciones deben ser expresiones booleanas.",
         "Bedingungen müssen einen booleschen Wert ergeben.",
         "Utilise une comparaison explicite (==, !=, <, >) ou convertis avec `booleen(...)`.",
         "Use an explicit comparison (==, !=, <, >) or convert with booleen(...).",
         "Usa una comparación explícita o booleen(...).",
         "Verwende einen Vergleich oder booleen(...)."},

        {"E3009", "Typage", "Typing",
         "COMPTEUR NUMÉRIQUE ATTENDU DANS REPETER", "NUMERIC COUNT EXPECTED IN REPETER", "CONTADOR NUMÉRICO ESPERADO", "NUMERISCHER ZÄHLER ERWARTET",
         "L'instruction « repeter N fois » attend un nombre entier ou numérique.",
         "'repeter N fois' expects a numeric count.",
         "'repeter N fois' espera un valor numérico.",
         "'repeter N fois' erwartet eine Zahl.",
         "Fournis un entier positif ou convertis avec `entier(...)`.",
         "Provide an integer or convert with entier(...).",
         "Proporciona un entero o convierte con entier(...).",
         "Gib eine ganze Zahl an oder konvertiere mit entier(...)."},

        {"E3010", "Typage", "Typing",
         "CONDITION BOOLÉENNE ATTENDUE DANS TANTQUE", "BOOLEAN EXPECTED IN TANTQUE", "BOOLEANO ESPERADO EN TANTQUE", "BOOLEANSCHER AUSDRUCK IN TANTQUE ERWARTET",
         "La boucle « tantque <condition> faire » exige une condition booléenne.",
         "A 'tantque' loop condition must be boolean.",
         "La condición de 'tantque' debe ser booleana.",
         "Die Bedingung einer 'tantque'-Schleife muss boolesch sein.",
         "Écris une condition booléenne explicite (ex: `tantque compteur < 10 faire`).",
         "Write an explicit boolean condition (e.g. tantque compteur < 10 faire).",
         "Escribe una condición booleana explícita.",
         "Schreibe eine explizite boolesche Bedingung."},

        {"E3011", "Typage", "Typing",
         "VALEUR NON ITÉRABLE", "NON-ITERABLE VALUE", "VALOR NO ITERABLE", "NICHT ITERIERBARER WERT",
         "La boucle « pour x dans ... » ne peut parcourir que des listes, textes, dictionnaires, tuples ou ensembles.",
         "'pour ... dans' can only iterate over lists, strings, dicts, tuples, or sets.",
         "No se puede iterar sobre este tipo de valor.",
         "Über diesen Typ kann nicht iteriert werden.",
         "Passe une collection itérable ou utilise « pour i de 0 a N faire » pour compter.",
         "Pass an iterable collection or use 'pour i de 0 a N faire'.",
         "Pasa una colección iterable o usa 'pour i de 0 a N faire'.",
         "Übergib eine iterierbare Sammlung oder nutze 'pour i de 0 a N faire'."},

        {"E3012", "Typage", "Typing",
         "BORNE DE BOUCLE NON NUMÉRIQUE", "NON-NUMERIC LOOP BOUND", "LÍMITE DE BUCLE NO NUMÉRICO", "NICHT-NUMERISCHE SCHLEIFENGRENZE",
         "Les bornes (début, fin, pas) d'une boucle « pour i de debut a fin » doivent être des nombres.",
         "Start, end, and step bounds of a counter 'pour' loop must be numeric.",
         "Los límites de un bucle contador deben ser numéricos.",
         "Start-, End- und Schrittwerte einer Zählschleife müssen numerisch sein.",
         "Vérifie que les bornes sont des entiers ou convertis-les avec `entier(...)`.",
         "Ensure bounds are numbers or convert with entier(...).",
         "Asegúrate de que los límites sean números.",
         "Stelle sicher, dass die Grenzen Zahlen sind."},

        {"E3013", "Contrôle de flux", "Control Flow",
         "ARRETER HORS BOUCLE", "BREAK OUTSIDE LOOP", "ARRETER FUERA DE BUCLE", "ARRETER AUSSERHALB EINER SCHLEIFE",
         "Le mot-clé « arreter » ne peut apparaître qu'à l'intérieur d'une boucle (pour, tantque, repeter).",
         "'arreter' can only be used inside a loop (pour, tantque, repeter).",
         "'arreter' solo puede usarse dentro de un bucle.",
         "'arreter' darf nur innerhalb einer Schleife verwendet werden.",
         "Place « arreter » dans une boucle ou utilise « retourner » pour quitter une fonction.",
         "Move 'arreter' inside a loop or use 'retourner' to exit a function.",
         "Coloca 'arreter' dentro de un bucle o usa 'retourner'.",
         "Verschiebe 'arreter' in eine Schleife oder verwende 'retourner'."},

        {"E3014", "Contrôle de flux", "Control Flow",
         "CONTINUER HORS BOUCLE", "CONTINUE OUTSIDE LOOP", "CONTINUER FUERA DE BUCLE", "CONTINUER AUSSERHALB EINER SCHLEIFE",
         "Le mot-clé « continuer » ne peut apparaître qu'à l'intérieur d'une boucle.",
         "'continuer' can only be used inside a loop.",
         "'continuer' solo puede usarse dentro de un bucle.",
         "'continuer' darf nur innerhalb einer Schleife verwendet werden.",
         "Déplace « continuer » dans le corps d'une boucle `pour`, `tantque` ou `repeter`.",
         "Move 'continuer' inside a loop body.",
         "Mueve 'continuer' dentro de un bucle.",
         "Verschiebe 'continuer' in einen Schleifenkörper."},

        {"E3015", "Contrôle de flux", "Control Flow",
         "RETOURNER HORS FONCTION", "RETURN OUTSIDE FUNCTION", "RETOURNER FUERA DE FUNCIÓN", "RETOURNER AUSSERHALB EINER FUNKTION",
         "L'instruction « retourner » ne peut être utilisée qu'à l'intérieur d'une fonction ou d'une méthode.",
         "'retourner' can only be used inside a function or method.",
         "'retourner' solo puede usarse dentro de una función.",
         "'retourner' darf nur innerhalb einer Funktion verwendet werden.",
         "Encapsule ce code dans une fonction ou utilise `systeme.quitter(code)` pour arrêter le programme.",
         "Wrap this code in a function or use systeme.quitter(code).",
         "Envuelve el código en una función o usa systeme.quitter(code).",
         "Kapsle den Code in eine Funktion oder nutze systeme.quitter(code)."},

        {"E3016", "Typage", "Typing",
         "TYPE DE RETOUR INCOMPATIBLE", "INCOMPATIBLE RETURN TYPE", "TIPO DE RETORNO INCOMPATIBLE", "INKOMPATIBLER RÜCKGABETYP",
         "La valeur renvoyée par « retourner » ne correspond pas au type déclaré après « -> ».",
         "The returned value does not match the function's declared '->' return type.",
         "El valor devuelto no coincide con el tipo de retorno declarado.",
         "Der Rückgabewert entspricht nicht dem deklarierten Rückgabetyp.",
         "Renvoie une valeur du type attendu ou ajuste la signature de retour de la fonction.",
         "Return a value of the declared type or update the function signature.",
         "Devuelve un valor del tipo esperado o ajusta la firma.",
         "Gib einen passenden Typ zurück oder passe die Funktionssignatur an."},

        {"E3017", "POO", "OOP",
         "CLASSE PARENTE INCONNUE", "UNKNOWN PARENT CLASS", "CLASE PADRE DESCONOCIDA", "UNBEKANNTE ELTERNKLASSE",
         "La classe mentionnée après « herite » n'a pas été déclarée ni importée.",
         "The parent class named after 'herite' was not declared or imported.",
         "La clase padre indicada tras 'herite' no existe.",
         "Die nach 'herite' angegebene Elternklasse wurde nicht gefunden.",
         "Déclare la classe parente ou importe le module qui la définit.",
         "Declare the parent class or import its module.",
         "Declara la clase padre o importa su módulo.",
         "Deklariere die Elternklasse oder importiere ihr Modul."},

        {"E3018", "POO / Interfaces", "OOP / Interfaces",
         "INTERFACE INCONNUE", "UNKNOWN INTERFACE", "INTERFAZ DESCONOCIDA", "UNBEKANNTE SCHNITTSTELLE",
         "L'interface indiquée après « implemente » n'existe pas dans cette portée.",
         "The interface named after 'implemente' does not exist in this scope.",
         "La interfaz indicada tras 'implemente' no existe.",
         "Die nach 'implemente' angegebene Schnittstelle existiert nicht.",
         "Déclare l'interface avec « interface Nom ... fin » ou vérifie son nom.",
         "Declare the interface or check its spelling.",
         "Declara la interfaz o revisa su nombre.",
         "Deklariere die Schnittstelle oder prüfe den Namen."},

        {"E3019", "POO / Interfaces", "OOP / Interfaces",
         "INTERFACE NON IMPLÉMENTÉE", "INTERFACE METHOD MISSING", "MÉTODO DE INTERFAZ FALTANTE", "FEHLENDE SCHNITTSTELLENMETHODE",
         "La classe déclare implémenter une interface mais ne définit pas toutes les méthodes exigées par son contrat.",
         "The class claims to implement an interface but does not define all required methods.",
         "La clase declara implementar una interfaz pero falta un método requerido.",
         "Die Klasse implementiert eine Schnittstelle, aber eine erforderliche Methode fehlt.",
         "Ajoute la méthode manquante dans la classe avec la signature attendue.",
         "Implement the missing method in the class with the expected signature.",
         "Implementa el método faltante en la clase.",
         "Implementiere die fehlende Methode in der Klasse."},

        {"E3020", "Modules", "Modules",
         "SYMBOLE ABSENT DU MODULE", "SYMBOL NOT EXPORTED BY MODULE", "SÍMBOLO NO EXPORTADO", "SYMBOL NICHT EXPORTIERT",
         "Le symbole demandé dans « depuis ... importer ... » n'existe pas dans ce module.",
         "The requested symbol in 'depuis ... importer ...' does not exist in this module.",
         "El símbolo solicitado no existe en este módulo.",
         "Das angeforderte Symbol existiert in diesem Modul nicht.",
         "Vérifie le nom du symbole avec `hexal documentation --module <nom>`.",
         "Check the exported symbol name with `hexal documentation --module <name>`.",
         "Verifica el nombre del símbolo exportado.",
         "Überprüfe den exportierten Symbolnamen."},

        {"E3021", "Portée", "Scope",
         "VARIABLE INTROUVABLE", "UNDECLARED IDENTIFIER", "VARIABLE NO ENCONTRADA", "UNBEKANNTE VARIABLE",
         "Aucune variable, constante ou fonction portant ce nom n'a été déclarée dans cette portée.",
         "No variable, constant, or function with this name was declared in the current scope.",
         "No se ha declarado ninguna variable, constante o función con este nombre en este ámbito.",
         "Keine Variable, Konstante oder Funktion mit diesem Namen wurde in diesem Bereich deklariert.",
         "Déclare la variable avant de l'utiliser ou vérifie son orthographe.",
         "Declare the variable before using it or check its spelling.",
         "Declara la variable antes de usarla o revisa su ortografía.",
         "Deklariere die Variable vor der Verwendung oder prüfe die Schreibweise."},

        {"E3022", "Opérateurs", "Operators",
         "OPÉRANDE BOOLÉEN ATTENDU POUR NON", "BOOLEAN EXPECTED FOR NOT", "BOOLEANO ESPERADO PARA NON", "BOOLESCHER OPERAND FÜR NON ERWARTET",
         "L'opérateur logique « non » (ou « ! ») ne s'applique qu'à un booléen ou une valeur optionnelle.",
         "The logical 'non' operator expects a boolean or optional value.",
         "El operador lógico 'non' espera un booleano.",
         "Der logische Operator 'non' erwartet einen booleschen Wert.",
         "Convertis explicitement la valeur avec `booleen(...)` ou écris une comparaison.",
         "Explicitly convert using booleen(...) or write a comparison.",
         "Convierte con booleen(...) o escribe una comparación.",
         "Konvertiere mit booleen(...) oder schreibe einen Vergleich."},

        {"E3023", "Opérateurs", "Operators",
         "OPÉRANDE NUMÉRIQUE ATTENDU", "NUMERIC OPERAND EXPECTED", "OPERANDO NUMÉRICO ESPERADO", "NUMERISCHER OPERAND ERWARTET",
         "Les opérateurs unaires « - » et « + » ne s'appliquent qu'aux nombres (entier ou decimal).",
         "Unary '-' and '+' only apply to numeric values.",
         "Los operadores unarios '-' y '+' requieren un número.",
         "Unäres '-' und '+' gelten nur für Zahlen.",
         "Assure-toi que l'opérande est numérique ou convertis-le avec `entier()` / `decimal()`.",
         "Ensure the operand is numeric or convert it.",
         "Asegúrate de que el operando sea numérico.",
         "Stelle sicher, dass der Operand numerisch ist."},

        {"E3024", "Opérateurs", "Operators",
         "OPÉRANDES BOOLÉENS ATTENDUS (ET / OU)", "BOOLEAN OPERANDS EXPECTED", "OPERANDOS BOOLEANOS ESPERADOS", "BOOLESCHE OPERANDEN ERWARTET",
         "Les opérateurs logiques « et » et « ou » exigent deux expressions booléennes.",
         "Logical 'et' and 'ou' operators require boolean operands.",
         "Los operadores 'et' y 'ou' requieren operandos booleanos.",
         "Die Operatoren 'et' und 'ou' erfordern boolesche Operanden.",
         "Compare les valeurs explicitement (ex: `a > 0 et b != \"\"`).",
         "Use explicit boolean comparisons (e.g. a > 0 et b != \"\").",
         "Usa comparaciones explícitas.",
         "Verwende explizite Vergleiche."},

        {"E3025", "Opérateurs", "Operators",
         "COMPARAISON ENTRE TYPES INCOMPATIBLES", "INCOMPATIBLE COMPARISON", "COMPARACIÓN INCOMPATIBLE", "INKOMPATIBLER VERGLEICH",
         "Les opérateurs d'ordre (<, <=, >, >=) exigent deux valeurs de types comparables (deux nombres ou deux textes).",
         "Ordering comparisons (<, <=, >, >=) require compatible types.",
         "No se pueden comparar estos tipos incompatibles.",
         "Vergleiche zwischen diesen inkompatiblen Typen sind nicht zulässig.",
         "Convertis l'une des deux valeurs pour comparer des types identiques.",
         "Convert one operand so both have compatible types.",
         "Convierte uno de los valores al mismo tipo.",
         "Konvertiere einen Operanden in denselben Typ."},

        {"E3026", "Opérateurs", "Operators",
         "OPÉRATION ARITHMÉTIQUE INCOMPATIBLE", "INCOMPATIBLE ARITHMETIC", "OPERACIÓN ARITMÉTICA INCOMPATIBLE", "INKOMPATIBLE ARITHMETIK",
         "Cette opération arithmétique n'est pas définie pour la combinaison de types fournie.",
         "This arithmetic operation is not supported for these types.",
         "Esta operación aritmética no es válida para estos tipos.",
         "Diese arithmetische Operation ist für diese Typen ungültig.",
         "Convertis explicitement les opérandes (ex: `entier(x)`, `decimal(x)`, `texte(x)`).",
         "Explicitly convert operands (e.g. entier(x), decimal(x), texte(x)).",
         "Convierte explícitamente los operandos.",
         "Konvertiere die Operanden explizit."},

        {"E3027", "Collections", "Collections",
         "INDICE NON ENTIER", "NON-INTEGER INDEX", "ÍNDICE NO ENTERO", "NICHT-GANZZAHLIGER INDEX",
         "Les listes, tuples et textes doivent être indexés avec un nombre entier.",
         "Lists, tuples, and strings must be indexed with an integer.",
         "Las listas, tuplas y textos requieren un índice entero.",
         "Listen, Tupel und Zeichenketten müssen mit einer Ganzzahl indiziert werden.",
         "Utilise un indice entier (ex: `elements[0]`) ou convertis avec `entier(...)`.",
         "Use an integer index (e.g. items[0]) or convert with entier(...).",
         "Usa un índice entero.",
         "Verwende einen ganzzahligen Index."},

        {"E3028", "Collections", "Collections",
         "TYPE NON INDEXABLE", "TYPE NOT INDEXABLE", "TIPO NO INDEXABLE", "TYP NICHT INDIZIERBAR",
         "Seuls les listes, dictionnaires, tuples et textes prennent en charge l'accès par crochets `[...]`.",
         "Only lists, dicts, tuples, and strings support bracket indexing.",
         "Este tipo no admite indexación con corchetes.",
         "Dieser Typ unterstützt keine Indizierung mit Klammern.",
         "Vérifie le type de la variable avant d'appliquer `[...]`.",
         "Check the variable's type before applying '[...]'.",
         "Verifica el tipo antes de indexar.",
         "Prüfe den Typ vor der Indizierung."},

        {"E3029", "Modules", "Modules",
         "MEMBRE DE MODULE INTROUVABLE", "UNKNOWN MODULE MEMBER", "MIEMBRO DE MÓDULO DESCONOCIDO", "UNBEKANNTES MODULMITGLIED",
         "Ce module standard ne contient aucune fonction ni constante portant ce nom.",
         "This standard module does not contain a function or constant with this name.",
         "Este módulo estándar no contiene una función o constante con ese nombre.",
         "Dieses Standardmodul enthält keine Funktion oder Konstante mit diesem Namen.",
         "Vérifie l'orthographe ou consulte `hexal documentation --module <nom>`.",
         "Check spelling or run `hexal documentation --module <name>`.",
         "Revisa la ortografía o consulta `hexal documentation`.",
         "Prüfe die Schreibweise oder nutze `hexal documentation`."},

        {"E3030", "Énumérations", "Enums",
         "VARIANTE D'ÉNUMÉRATION INCONNUE", "UNKNOWN ENUM VARIANT", "VARIANTE DE ENUMERACIÓN DESCONOCIDA", "UNBEKANNTE ENUM-VARIANTE",
         "Cette énumération ne définit aucune variante portant ce nom.",
         "This enumeration does not define a variant with this name.",
         "Esta enumeración no define esa variante.",
         "Diese Aufzählung definiert keine solche Variante.",
         "Vérifie les variantes déclarées dans le bloc « enumeration ».",
         "Check the declared variants in the 'enumeration' block.",
         "Revisa las variantes declaradas en 'enumeration'.",
         "Prüfe die deklarierten Varianten in 'enumeration'."},

        {"E3031", "Portée", "Scope",
         "FONCTION OU CLASSE INTROUVABLE", "UNKNOWN FUNCTION OR CLASS", "FUNCIÓN O CLASE DESCONOCIDA", "UNBEKANNTE FUNKTION ODER KLASSE",
         "Tu appelles un symbole qui n'a pas été déclaré ni importé dans cette portée.",
         "You are calling a symbol that has not been declared or imported in this scope.",
         "Estás llamando a un símbolo no declarado ni importado.",
         "Du rufst ein nicht deklariertes oder importiertes Symbol auf.",
         "Déclare la fonction/classe, importe son module ou corrige l'orthographe.",
         "Declare the function/class, import its module, or fix its spelling.",
         "Declara la función/clase, importa su módulo o corrige la ortografía.",
         "Deklariere die Funktion/Klasse, importiere das Modul oder prüfe die Schreibweise."},

        {"E3032", "Appels", "Calls",
         "NOMBRE D'ARGUMENTS INCORRECT", "WRONG NUMBER OF ARGUMENTS", "NÚMERO INCORRECTO DE ARGUMENTOS", "FALSCHE ANZAHL VON ARGUMENTEN",
         "L'appel transmet trop peu ou trop d'arguments par rapport à la signature de la fonction.",
         "The call passes too few or too many arguments for the function signature.",
         "La llamada pasa demasiados o muy pocos argumentos.",
         "Der Aufruf übergibt zu wenige oder zu viele Argumente.",
         "Ajuste le nombre d'arguments selon la signature déclarée.",
         "Adjust the number of arguments to match the function signature.",
         "Ajusta el número de argumentos según la firma declarada.",
         "Passe die Anzahl der Argumente an die Funktionssignatur an."},

        {"E3033", "Typage", "Typing",
         "ARGUMENT INVALIDE POUR LONGUEUR()", "INVALID ARGUMENT FOR LONGUEUR()", "ARGUMENTO INVÁLIDO PARA LONGUEUR()", "UNGÜLTIGES ARGUMENT FÜR LONGUEUR()",
         "La fonction native `longueur()` n'accepte qu'un texte, une liste, un dictionnaire, un tuple ou un ensemble.",
         "Built-in 'longueur()' only accepts a string or collection.",
         "'longueur()' solo acepta textos o colecciones.",
         "'longueur()' akzeptiert nur Zeichenketten oder Sammlungen.",
         "Convertis la valeur en texte avec `texte(val)` si tu souhaites compter ses caractères.",
         "Convert the value with texte(val) if you want character length.",
         "Convierte a texto con texte(val) si deseas contar caracteres.",
         "Konvertiere mit texte(val), um Zeichen zu zählen."},

        {"E3034", "Typage", "Typing",
         "ARGUMENT DE TYPE INCOMPATIBLE", "INCOMPATIBLE ARGUMENT TYPE", "TIPO DE ARGUMENTO INCOMPATIBLE", "INKOMPATIBLER ARGUMENTTYP",
         "Le type d'un argument passé à la fonction ne correspond pas au type de paramètre attendu.",
         "An argument passed to the function does not match the expected parameter type.",
         "El tipo de un argumento no coincide con el tipo esperado.",
         "Ein übergebenes Argument entspricht nicht dem erwarteten Parametertyp.",
         "Convertis l'argument vers le type attendu ou vérifie l'ordre des paramètres.",
         "Convert the argument to the expected type or verify parameter order.",
         "Convierte el argumento al tipo esperado.",
         "Konvertiere das Argument in den erwarteten Typ."},

        {"E3035", "POO", "OOP",
         "SUPER HORS CLASSE", "SUPER OUTSIDE CLASS", "SUPER FUERA DE CLASE", "SUPER AUSSERHALB EINER KLASSE",
         "Le mot-clé « super » ne peut être utilisé qu'à l'intérieur d'une méthode d'une classe dérivée.",
         "'super' can only be used inside a method of a subclass.",
         "'super' solo puede usarse dentro de una clase.",
         "'super' darf nur innerhalb einer Klasse verwendet werden.",
         "Utilise « super » uniquement dans le constructeur ou une méthode d'une classe fille.",
         "Use 'super' only inside a subclass constructor or method.",
         "Usa 'super' solo dentro de una subclase.",
         "Verwende 'super' nur in einer Unterklasse."},

        {"E3036", "POO", "OOP",
         "AUCUNE CLASSE PARENTE POUR SUPER", "NO PARENT CLASS FOR SUPER", "SIN CLASE PADRE PARA SUPER", "KEINE ELTERNKLASSE FÜR SUPER",
         "Tu appelles « super » dans une classe qui ne déclare aucun héritage (« herite ... »).",
         "You called 'super' inside a class that does not inherit from any parent class.",
         "Llamaste a 'super' en una clase sin herencia.",
         "'super' wurde in einer Klasse ohne Elternklasse aufgerufen.",
         "Ajoute « herite ClasseParente » à la classe ou supprime l'appel à « super ».",
         "Add 'herite ParentClass' or remove the 'super' call.",
         "Agrega 'herite ClasePadre' o elimina la llamada a 'super'.",
         "Füge 'herite Elternklasse' hinzu oder entferne 'super'."},

        {"E3037", "Typage", "Typing",
         "VALEUR NON APPELABLE", "NON-CALLABLE VALUE", "VALOR NO INVOCABLE", "NICHT AUFRUFBARER WERT",
         "Tu essaies d'appeler comme une fonction un module ou une valeur dont le type n'est pas appelable.",
         "You attempted to call a module or a value whose static type is not callable.",
         "Intentaste llamar a un módulo o valor cuyo tipo no es invocable.",
         "Du versuchst, ein Modul oder einen nicht aufrufbaren Wert wie eine Funktion aufzurufen.",
         "Pour un module, appelle l'une de ses fonctions (`module.fonction(...)`). Pour convertir une valeur en texte, utilise `texte(valeur)` ou `valeur.vers_texte()`.",
         "For a module, call one of its functions (`module.func(...)`). To convert to string, use `texte(val)` or `val.vers_texte()`.",
         "Para un módulo, llama a una de sus funciones (`modulo.funcion(...)`).",
         "Rufe bei einem Modul eine seiner Funktionen auf (`modul.funktion(...)`)."},

        {"E3038", "Typage", "Typing",
         "MEMBRE OU MÉTHODE INTROUVABLE", "UNKNOWN MEMBER OR METHOD", "MIEMBRO O MÉTODO DESCONOCIDO", "UNBEKANNTES MITGLIED ODER METHODE",
         "Ce type, cette classe ou cette interface ne possède aucun attribut ni aucune méthode portant ce nom.",
         "This type, class, or interface does not have an attribute or method with this name.",
         "Este tipo, clase o interfaz no posee un atributo o método con ese nombre.",
         "Dieser Typ, diese Klasse oder dieses Interface hat kein Attribut und keine Methode mit diesem Namen.",
         "Vérifie l'orthographe du membre ou consulte les méthodes disponibles pour ce type dans `HEXAL_AI_CONTEXT.md`.",
         "Check the member spelling or consult the available methods for this type.",
         "Verifica la ortografía del miembro o consulta los métodos disponibles.",
         "Überprüfe die Schreibweise oder die verfügbaren Methoden dieses Typs."},

        {"E3101", "Modules", "Modules",
         "IMPORTATION CIRCULAIRE", "CIRCULAR IMPORT", "IMPORTACIÓN CIRCULAR", "ZIRKULÄRER IMPORT",
         "Deux ou plusieurs modules s'importent mutuellement en boucle fermée.",
         "Two or more modules import each other in a cycle.",
         "Dos o más módulos se importan mutuamente formando un ciclo.",
         "Zwei oder mehr Module importieren sich gegenseitig zyklisch.",
         "Extrais les types ou fonctions partagés dans un troisième module commun.",
         "Extract shared types or functions into a third common module.",
         "Extrae los tipos o funciones compartidos en un tercer módulo.",
         "Lagere gemeinsame Typen oder Funktionen in ein drittes Modul aus."},

        {"E3102", "Modules", "Modules",
         "FICHIER MODULE ILLISIBLE", "UNREADABLE MODULE FILE", "ARCHIVO DE MÓDULO ILEGIBLE", "MODULDATEI NICHT LESBAR",
         "Le fichier source HEXAL résolu pour ce module n'a pas pu être ouvert en lecture.",
         "The resolved HEXAL module file could not be opened for reading.",
         "No se pudo abrir el archivo del módulo.",
         "Die Moduldatei konnte nicht geöffnet werden.",
         "Vérifie les permissions de lecture et l'existence du fichier sur le disque.",
         "Check file permissions and existence on disk.",
         "Verifica los permisos y la existencia del archivo.",
         "Prüfe Dateiberechtigungen und Existenz."},

        {"E3103", "Modules", "Modules",
         "MODULE INTROUVABLE", "MODULE NOT FOUND", "MÓDULO NO ENCONTRADO", "MODUL NICHT GEFUNDEN",
         "Le compilateur n'a trouvé aucun module standard, fichier local, plugin ni paquet installé portant ce nom.",
         "No standard module, local file, plugin, or installed package matches this module name.",
         "No se encontró ningún módulo estándar, archivo local o paquete con ese nombre.",
         "Kein Standardmodul, lokale Datei oder installiertes Paket gefunden.",
         "Vérifie le nom du module ou installe-le avec `hexal installer <paquet>` ou `hexal plugin installer <chemin>`.",
         "Check the module name or install it via `hexal installer <package>`.",
         "Verifica el nombre del módulo o instálalo con `hexal installer`.",
         "Prüfe den Modulnamen oder installiere das Paket mit `hexal installer`."},

        {"W3101", "Qualité", "Quality",
         "VARIABLE INUTILISÉE", "UNUSED VARIABLE", "VARIABLE NO UTILIZADA", "UNBENUTZTE VARIABLE",
         "Cette variable locale a été déclarée mais n'est jamais lue dans sa portée.",
         "This local variable was declared but is never read in its scope.",
         "Esta variable local fue declarada pero nunca se lee.",
         "Diese lokale Variable wurde deklariert, aber nie gelesen.",
         "Supprime la variable inutile ou préfixe son nom par « _ » si c'est intentionnel.",
         "Remove the unused variable or prefix its name with '_' if intentional.",
         "Elimina la variable o antepón '_' si es intencional.",
         "Entferne die Variable oder stelle '_' voran, wenn dies beabsichtigt ist."},

        {"W3102", "Qualité", "Quality",
         "BLOC ATTRAPER VIDE", "EMPTY CATCH BLOCK", "BLOQUE CATCH VACÍO", "LEERER CATCH-BLOCK",
         "Ce bloc « attraper » intercepte une exception sans la traiter ni la journaliser.",
         "This 'attraper' block catches an exception without handling or logging it.",
         "Este bloque 'attraper' captura una excepción sin manejarla.",
         "Dieser 'attraper'-Block fängt eine Ausnahme ab, ohne sie zu behandeln.",
         "Journalise l'erreur avec `journal.erreur(...)` ou gère explicitement le cas d'échec.",
         "Log the error or handle the failure explicitly.",
         "Registra el error o manéjalo explícitamente.",
         "Protokolliere den Fehler oder behandle ihn explizit."},

        {"W3103", "Concurrence", "Concurrency",
         "TÂCHE ASYNCHRONE NON ATTENDUE", "UNAWAITED ASYNC CALL", "LLAMADA ASÍNCRONA SIN ESPERAR", "NICHT ERWARTETER ASYNC-AUFRUF",
         "Une fonction « asynchrone » est appelée comme instruction isolée sans « attendre » ni stockage de la tâche.",
         "An 'asynchrone' function is called as a bare statement without 'attendre' or storing the task handle.",
         "Se llama a una función asíncrona sin 'attendre' ni guardar la tarea.",
         "Eine asynchrone Funktion wird ohne 'attendre' oder Speichern des Tasks aufgerufen.",
         "Ajoute « attendre » devant l'appel ou conserve la tâche dans une variable.",
         "Add 'attendre' before the call or store the task in a variable.",
         "Agrega 'attendre' o guarda la tarea en una variable.",
         "Füge 'attendre' hinzu oder speichere den Task in einer Variable."},

        {"W3104", "Correspondance", "Pattern Matching",
         "CORRESPONDANCE SELON NON EXHAUSTIVE", "NON-EXHAUSTIVE PATTERN MATCH", "COINCIDENCIA NO EXHAUSTIVA", "UNVOLLSTÄNDIGES PATTERN MATCHING",
         "Le bloc « selon » ne couvre pas toutes les variantes possibles de ce type (Resultat, Option ou énumération).",
         "The 'selon' block does not cover all possible variants of this type.",
         "El bloque 'selon' no cubre todas las variantes posibles.",
         "Der 'selon'-Block deckt nicht alle möglichen Varianten ab.",
         "Ajoute les branches « cas » manquantes ou une branche « sinon » / « defaut ».",
         "Add the missing 'cas' branches or a 'sinon' / 'defaut' catch-all.",
         "Agrega las ramas 'cas' faltantes o una rama 'sinon'.",
         "Füge die fehlenden 'cas'-Zweige oder 'sinon' hinzu."},

        {"W3105", "Ressources", "Resources",
         "RESSOURCE POTENTIELLEMENT NON LIBÉRÉE", "POTENTIALLY UNCLOSED RESOURCE", "RECURSO POSIBLEMENTE NO LIBERADO", "POTENZIELL NICHT FREIGEGEBENE RESSOURCE",
         "Une ressource système (base de données, serveur, socket) a été ouverte sans fermeture détectée dans cette portée.",
         "A native resource was opened without a detected close call in this scope.",
         "Se abrió un recurso sin cierre detectado en este ámbito.",
         "Eine Ressource wurde geöffnet, aber nicht sichtbar geschlossen.",
         "Utilise le bloc RAII « avec ... comme r faire ... fin » ou appelle « r.fermer() » dans un bloc « enfin ».",
         "Use 'avec ... comme r faire ... fin' or call r.fermer() in 'enfin'.",
         "Usa 'avec ... comme r faire ... fin' o llama a r.fermer().",
         "Verwende 'avec ... comme r faire ... fin' oder rufe r.fermer() auf."},

        {"W3106", "Qualité", "Quality",
         "CODE MORT INACCESSIBLE", "UNREACHABLE DEAD CODE", "CÓDIGO MUERTO INACCESIBLE", "UNERREICHBARER CODE",
         "Cette instruction suit un « retourner », « lever », « arreter » ou « continuer » et ne sera jamais exécutée.",
         "This statement follows a terminator and will never execute.",
         "Esta instrucción nunca se ejecutará.",
         "Diese Anweisung wird niemals ausgeführt.",
         "Supprime le code inaccessible ou vérifie la structure conditionnelle.",
         "Remove unreachable code or fix control flow.",
         "Elimina el código muerto o revisa el flujo.",
         "Entferne unerreichbaren Code oder korrigiere den Kontrollfluss."},

        {"W3107", "Modules", "Modules",
         "MODULE IMPORTÉ INUTILISÉ", "UNUSED IMPORT", "IMPORTACIÓN NO UTILIZADA", "UNBENUTZTER IMPORT",
         "Ce module a été importé mais aucun de ses membres n'est référencé dans ce fichier.",
         "This module was imported but never referenced in this file.",
         "Este módulo se importó pero nunca se utiliza.",
         "Dieses Modul wurde importiert, aber nie verwendet.",
         "Retire l'instruction « importer » inutile pour clarifier les dépendances.",
         "Remove the unused 'importer' statement.",
         "Elimina la importación innecesaria.",
         "Entferne die unbenutzte Import-Anweisung."},

        {"W3108", "Concurrence", "Concurrency",
         "RISQUE DE CONCURRENCE SUR VARIABLE GLOBALE", "CONCURRENT GLOBAL MUTATION RISK", "RIESGO DE CONCURRENCIA", "NEBENLÄUFIGKEITSRISIKO",
         "Une variable globale mutable est modifiée depuis une tâche parallèle sans synchronisation visible.",
         "A mutable global variable is modified inside a concurrent task without visible synchronization.",
         "Una variable global mutable se modifica desde una tarea paralela.",
         "Eine veränderbare globale Variable wird parallel ohne Synchronisation geändert.",
         "Protège l'accès par un verrou (`concurrence.creer_verrou()`) ou échange les données par canal (`concurrence.creer_canal()`).",
         "Guard access with a mutex or communicate via a channel.",
         "Protege el acceso con un cerrojo o usa un canal.",
         "Schütze den Zugriff mit einem Mutex oder verwende einen Kanal."},

        {"O3101", "Performance", "Performance",
         "CONCATÉNATION DE TEXTE EN BOUCLE", "STRING CONCATENATION IN LOOP", "CONCATENACIÓN EN BUCLE", "STRING-VERKETTUNG IN SCHLEIFE",
         "Concaténer un texte avec « += » à chaque itération d'une boucle provoque des réallocations successives.",
         "Repeated '+=' string concatenation inside a loop allocates on every iteration.",
         "Concatenar texto con '+=' en un bucle genera múltiples asignaciones.",
         "Wiederholtes '+=' in einer Schleife verursacht unnötige Allokationen.",
         "Accumule les fragments dans une liste puis assemble-les avec `morceaux.joindre(\"\")`.",
         "Collect fragments in a list and call morceaux.joindre(\"\").",
         "Acumula en una lista y usa morceaux.joindre(\"\").",
         "Sammle Teile in einer Liste und nutze morceaux.joindre(\"\")."}
    };
    return cat;
}

const DiagCatalogEntry* findDiagCatalogEntry(const std::string& code) {
    for (const auto& e : getDiagCatalog()) {
        if (e.code == code) return &e;
    }
    return nullptr;
}

std::string Diagnostic::formaterLangue(const std::string& source, DiagLang lang) const {
    const DiagCatalogEntry* cat = findDiagCatalogEntry(code);

    std::string effectiveCat = categorie;
    if (effectiveCat.empty() && cat) {
        effectiveCat = (lang == DiagLang::FR) ? cat->categorieFr : cat->categorieEn;
    }
    std::string effectiveTitle = titre;
    if (effectiveTitle.empty() && cat) {
        switch (lang) {
            case DiagLang::EN: effectiveTitle = cat->titreEn; break;
            case DiagLang::ES: effectiveTitle = cat->titreEs; break;
            case DiagLang::DE: effectiveTitle = cat->titreDe; break;
            default: effectiveTitle = cat->titreFr; break;
        }
    }
    std::string effectiveExpl = explication;
    if (effectiveExpl.empty() && cat) {
        switch (lang) {
            case DiagLang::EN: effectiveExpl = cat->explicationEn; break;
            case DiagLang::ES: effectiveExpl = cat->explicationEs; break;
            case DiagLang::DE: effectiveExpl = cat->explicationDe; break;
            default: effectiveExpl = cat->explicationFr; break;
        }
    }
    std::string effectiveAction = action;
    if (effectiveAction.empty() && cat) {
        switch (lang) {
            case DiagLang::EN: effectiveAction = cat->actionEn; break;
            case DiagLang::ES: effectiveAction = cat->actionEs; break;
            case DiagLang::DE: effectiveAction = cat->actionDe; break;
            default: effectiveAction = cat->actionFr; break;
        }
    }
    std::string effectiveDoc = docUrl;
    if (effectiveDoc.empty() && !code.empty()) {
        effectiveDoc = "hexal documentation erreurs " + code;
    }

    const char* lblFile = (lang == DiagLang::EN) ? "File" : (lang == DiagLang::ES) ? "Archivo" : (lang == DiagLang::DE) ? "Datei" : "Fichier";
    const char* lblLine = (lang == DiagLang::EN) ? "Line" : (lang == DiagLang::ES) ? "Línea" : (lang == DiagLang::DE) ? "Zeile" : "Ligne";
    const char* lblCol  = (lang == DiagLang::EN) ? "Column" : (lang == DiagLang::ES) ? "Columna" : (lang == DiagLang::DE) ? "Spalte" : "Colonne";
    const char* lblCode = (lang == DiagLang::EN) ? "RELEVANT CODE :" : (lang == DiagLang::ES) ? "CÓDIGO AFECTADO :" : (lang == DiagLang::DE) ? "BETROFFENER CODE :" : "CODE CONCERNÉ :";
    const char* lblCause= (lang == DiagLang::EN) ? "CAUSE :" : (lang == DiagLang::ES) ? "CAUSA :" : (lang == DiagLang::DE) ? "URSACHE :" : "CAUSE :";
    const char* lblSol  = (lang == DiagLang::EN) ? "POSSIBLE FIX :" : (lang == DiagLang::ES) ? "CORRECCIÓN POSIBLE :" : (lang == DiagLang::DE) ? "MÖGLICHE KORREKTUR :" : "CORRECTION POSSIBLE :";
    const char* lblFix  = (lang == DiagLang::EN) ? "SUGGESTED FIX :" : (lang == DiagLang::ES) ? "CORRECCIÓN SUGERIDA :" : (lang == DiagLang::DE) ? "VORGESCHLAGENE KORREKTUR :" : "CORRECTION SUGGÉRÉE :";
    const char* lblAct  = (lang == DiagLang::EN) ? "SOLUTION :" : (lang == DiagLang::ES) ? "SOLUCIÓN :" : (lang == DiagLang::DE) ? "LÖSUNG :" : "SOLUTION :";
    const char* lblDoc  = (lang == DiagLang::EN) ? "DOCUMENTATION :" : (lang == DiagLang::ES) ? "DOCUMENTACIÓN :" : (lang == DiagLang::DE) ? "DOKUMENTATION :" : "DOCUMENTATION :";

    std::ostringstream o;
    o << severityLabel(severite, lang);
    if (!code.empty()) o << " " << code;
    if (!effectiveTitle.empty()) o << " — " << effectiveTitle;
    if (!effectiveCat.empty()) o << " [" << effectiveCat << "]";
    o << "\n";

    if (!loc.fichier.empty() || loc.ligne > 0) {
        if (!loc.fichier.empty()) o << lblFile << " : " << loc.fichier << "\n";
        o << lblLine << " : " << loc.ligne << " | " << lblCol << " : " << loc.colonne << "\n";
    }
    o << "\n" << message << "\n";

    std::string lineStr = extractLine(source, loc.ligne);
    if (!lineStr.empty()) {
        o << "\n" << lblCode << "\n";
        std::string numStr = std::to_string(loc.ligne);
        o << "  " << numStr << " | " << lineStr << "\n";
        std::string pad(numStr.size() + 5, ' ');
        int col = loc.colonne > 0 ? loc.colonne - 1 : 0;
        o << pad << std::string(static_cast<size_t>(col), ' ') << "^";
        if (loc.finLigne == loc.ligne && loc.finColonne > loc.colonne) {
            o << std::string(static_cast<size_t>(loc.finColonne - loc.colonne - 1), '^');
        }
        o << "\n";
    }

    if (!effectiveExpl.empty() && effectiveExpl != message) {
        o << "\n" << lblCause << "\n  " << effectiveExpl << "\n";
    }

    if (!conseil.empty()) {
        o << "\n" << lblSol << "\n  " << conseil << "\n";
    }

    std::string preview = exempleCorrige;
    if (preview.empty() && !fixes.empty() && !lineStr.empty()) {
        preview = applyFixPreview(lineStr, fixes.front());
    }
    if (!preview.empty()) {
        o << "\n" << lblFix << "\n  " << preview << "\n";
    }

    if (!effectiveAction.empty()) {
        o << "\n" << lblAct << "\n  " << effectiveAction << "\n";
    }
    if (!detailsTechniques.empty()) {
        o << "\nDétails techniques : " << detailsTechniques << "\n";
    }
    if (!effectiveDoc.empty()) {
        o << "\n" << lblDoc << " " << effectiveDoc << "\n";
    }
    return o.str();
}

std::string Diagnostic::versJson(const std::string& source, DiagLang lang) const {
    const DiagCatalogEntry* cat = findDiagCatalogEntry(code);
    std::string effectiveCat = !categorie.empty() ? categorie : (cat ? (lang == DiagLang::FR ? cat->categorieFr : cat->categorieEn) : "Général");
    std::string effectiveTitle = !titre.empty() ? titre : (cat ? (lang == DiagLang::EN ? cat->titreEn : lang == DiagLang::ES ? cat->titreEs : lang == DiagLang::DE ? cat->titreDe : cat->titreFr) : "");
    std::string effectiveExpl = !explication.empty() ? explication : (cat ? (lang == DiagLang::EN ? cat->explicationEn : lang == DiagLang::ES ? cat->explicationEs : lang == DiagLang::DE ? cat->explicationDe : cat->explicationFr) : "");
    std::string effectiveAction = !action.empty() ? action : (cat ? (lang == DiagLang::EN ? cat->actionEn : lang == DiagLang::ES ? cat->actionEs : lang == DiagLang::DE ? cat->actionDe : cat->actionFr) : "");
    std::string effectiveDoc = !docUrl.empty() ? docUrl : (!code.empty() ? ("hexal documentation erreurs " + code) : "");
    std::string lineStr = extractLine(source, loc.ligne);
    std::string preview = exempleCorrige;
    if (preview.empty() && !fixes.empty() && !lineStr.empty()) {
        preview = applyFixPreview(lineStr, fixes.front());
    }

    std::ostringstream o;
    o << "{"
      << "\"code\":\"" << jsonEscape(code) << "\","
      << "\"severite\":\"" << severityJson(severite) << "\","
      << "\"langue\":\"" << diagLangCode(lang) << "\","
      << "\"categorie\":\"" << jsonEscape(effectiveCat) << "\","
      << "\"titre\":\"" << jsonEscape(effectiveTitle) << "\","
      << "\"message\":\"" << jsonEscape(message) << "\","
      << "\"explication\":\"" << jsonEscape(effectiveExpl) << "\","
      << "\"fichier\":\"" << jsonEscape(loc.fichier) << "\","
      << "\"ligne\":" << loc.ligne << ","
      << "\"colonne\":" << loc.colonne << ","
      << "\"fin_ligne\":" << loc.finLigne << ","
      << "\"fin_colonne\":" << loc.finColonne << ","
      << "\"extrait\":\"" << jsonEscape(lineStr) << "\","
      << "\"suggestion\":\"" << jsonEscape(conseil) << "\","
      << "\"exemple_corrige\":\"" << jsonEscape(preview) << "\","
      << "\"action\":\"" << jsonEscape(effectiveAction) << "\","
      << "\"doc_url\":\"" << jsonEscape(effectiveDoc) << "\","
      << "\"details_techniques\":\"" << jsonEscape(detailsTechniques) << "\","
      << "\"corrections\":[";
    for (size_t i = 0; i < fixes.size(); ++i) {
        if (i) o << ",";
        const auto& f = fixes[i];
        o << "{"
          << "\"fichier\":\"" << jsonEscape(f.fichier) << "\","
          << "\"ligne\":" << f.ligne << ","
          << "\"colonne_debut\":" << f.colDebut << ","
          << "\"colonne_fin\":" << f.colFin << ","
          << "\"remplacement\":\"" << jsonEscape(f.remplacement) << "\","
          << "\"description\":\"" << jsonEscape(f.description) << "\","
          << "\"est_sure\":" << (f.estSure ? "true" : "false")
          << "}";
    }
    o << "]}";
    return o.str();
}

int previsualiserEtAppliquerCorrections(const std::string& source,
                                        const std::vector<DiagFix>& fixes,
                                        std::string& outPatched,
                                        std::string& outDiffPreview) {
    outPatched = source;
    outDiffPreview.clear();
    if (fixes.empty()) return 0;

    // Split source preserving line endings
    std::vector<std::string> lines;
    std::vector<std::string> endings;
    size_t pos = 0;
    while (pos <= source.size()) {
        size_t nl = source.find('\n', pos);
        if (nl == std::string::npos) {
            std::string tail = source.substr(pos);
            if (!tail.empty() || lines.empty()) {
                lines.push_back(tail);
                endings.push_back("");
            }
            break;
        }
        bool crlf = (nl > pos && source[nl - 1] == '\r');
        lines.push_back(source.substr(pos, (crlf ? nl - 1 : nl) - pos));
        endings.push_back(crlf ? "\r\n" : "\n");
        pos = nl + 1;
        if (pos == source.size()) break;
    }

    // Sort fixes by line descending, then colDebut descending (so earlier indices stay valid)
    std::vector<DiagFix> sorted = fixes;
    std::sort(sorted.begin(), sorted.end(), [](const DiagFix& a, const DiagFix& b) {
        if (a.ligne != b.ligne) return a.ligne > b.ligne;
        return a.colDebut > b.colDebut;
    });

    std::vector<std::string> origLines = lines;
    std::vector<int> touchedLines;
    int applied = 0;
    for (const auto& f : sorted) {
        if (f.ligne < 1 || static_cast<size_t>(f.ligne) > lines.size()) continue;
        std::string patched = applyFixPreview(lines[static_cast<size_t>(f.ligne - 1)], f);
        if (patched.empty() && !f.remplacement.empty()) continue;
        if (patched != lines[static_cast<size_t>(f.ligne - 1)]) {
            lines[static_cast<size_t>(f.ligne - 1)] = patched;
            touchedLines.push_back(f.ligne);
            ++applied;
        }
    }

    std::sort(touchedLines.begin(), touchedLines.end());
    touchedLines.erase(std::unique(touchedLines.begin(), touchedLines.end()), touchedLines.end());

    std::ostringstream diff;
    for (int ln : touchedLines) {
        diff << "Ligne " << ln << " :\n"
             << "  - " << origLines[static_cast<size_t>(ln - 1)] << "\n"
             << "  + " << lines[static_cast<size_t>(ln - 1)] << "\n";
    }
    outDiffPreview = diff.str();

    std::ostringstream rebuilt;
    for (size_t i = 0; i < lines.size(); ++i) {
        rebuilt << lines[i] << endings[i];
    }
    outPatched = rebuilt.str();
    return applied;
}

} // namespace hexal
