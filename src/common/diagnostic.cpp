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
    // Allow smaller threshold for short identifiers
    int limit = std::min(maxDist, std::max(1, static_cast<int>(targetCps.size()) / 2 + 1));
    int bestDist = limit + 1;
    std::string best;
    for (const auto& cand : candidats) {
        if (cand == cible || cand.empty()) continue;
        auto candCps = toFoldedCodepoints(cand);
        int d = levenshteinCodepoints(targetCps, candCps);
        // Exact match after folding accents/case gets priority (d == 0)
        if (d < bestDist) {
            bestDist = d;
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
         "Un mot-clé ou un délimiteur attendu par la grammaire HEXAL est manquant ou mal placé.",
         "An expected keyword or delimiter in HEXAL grammar is missing or misplaced.",
         "Falta una palabra clave o delimitador esperado por la gramática.",
         "Ein erwartetes Schlüsselwort oder Trennzeichen fehlt.",
         "Vérifie les blocs (si ... alors ... fin, fonction ... fin) et les parenthèses.",
         "Check block delimiters (si ... alors ... fin, fonction ... fin) and parentheses.",
         "Revisa los delimitadores de bloque y paréntesis.",
         "Überprüfe Blockgrenzen und Klammern."},

        {"E3001", "Typage", "Typing",
         "TYPE INCONNU", "UNKNOWN TYPE", "TIPO DESCONOCIDO", "UNBEKANNTER TYP",
         "Le type annoté n'est ni un type intégré (entier, decimal, texte, booleen, liste, dictionnaire...) ni une classe/structure/énumération déclarée.",
         "The annotated type is neither a built-in type nor a declared class, struct, enum, or alias.",
         "El tipo anotado no corresponde a ningún tipo integrado ni declarado.",
         "Der angegebene Typ ist weder eingebaut noch deklariert.",
         "Vérifie l'orthographe du type ou déclare la classe/structure/alias avant de l'utiliser.",
         "Check the type spelling or declare the class/struct/alias before use.",
         "Verifica la ortografía del tipo o decláralo antes de usarlo.",
         "Prüfe die Schreibweise des Typs oder deklariere ihn vor der Verwendung."},

        {"E3003", "Typage", "Typing",
         "TYPE D'INITIALISATION INCOMPATIBLE", "INCOMPATIBLE INITIALIZER TYPE", "TIPO DE INICIALIZACIÓN INCOMPATIBLE", "INKOMPATIBLER INITIALISIERUNGSTYP",
         "La valeur affectée à la variable ne correspond pas au type statique déclaré.",
         "The assigned value does not match the declared static type.",
         "El valor asignado no coincide con el tipo estático declarado.",
         "Der zugewiesene Wert passt nicht zum deklarierten Typ.",
         "Convertis explicitement la valeur (entier(), decimal(), texte()) ou corrige l'annotation de type.",
         "Explicitly convert the value (entier(), decimal(), texte()) or fix the type annotation.",
         "Convierte explícitamente el valor o corrige la anotación de tipo.",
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

        {"E3013", "Contrôle de flux", "Control Flow",
         "INSTRUCTION DE BOUCLE HORS BOUCLE", "LOOP CONTROL OUTSIDE LOOP", "CONTROL DE BUCLE FUERA DE BUCLE", "SCHLEIFENANWEISUNG AUSSERHALB EINER SCHLEIFE",
         "Les mots-clés « arreter » et « continuer » ne peuvent apparaître qu'à l'intérieur d'une boucle (pour, tantque, repeter).",
         "'arreter' and 'continuer' can only be used inside a loop (pour, tantque, repeter).",
         "'arreter' y 'continuer' solo pueden usarse dentro de un bucle.",
         "'arreter' und 'continuer' dürfen nur innerhalb einer Schleife verwendet werden.",
         "Place l'instruction dans une boucle ou utilise « retourner » pour quitter une fonction.",
         "Move the statement inside a loop or use 'retourner' to exit a function.",
         "Coloca la instrucción dentro de un bucle o usa 'retourner'.",
         "Verschiebe die Anweisung in eine Schleife oder verwende 'retourner'."},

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
         "Vérifie le nom du symbole dans la documentation du module (`hexal documentation --module <nom>`).",
         "Check the exported symbol name (`hexal documentation --module <name>`).",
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

        {"E3103", "Modules", "Modules",
         "MODULE INTROUVABLE", "MODULE NOT FOUND", "MÓDULO NO ENCONTRADO", "MODUL NICHT GEFUNDEN",
         "Le compilateur n'a trouvé aucun module standard, fichier local ni paquet installé portant ce nom.",
         "No standard module, local file, or installed package matches this module name.",
         "No se encontró ningún módulo estándar, archivo local o paquete con ese nombre.",
         "Kein Standardmodul, lokale Datei oder installiertes Paket gefunden.",
         "Vérifie le nom du module ou installe-le avec `hexal installer <paquet>`.",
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
         "Füge 'attendre' hinzu oder speichere den Task in einer Variable."}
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
        effectiveDoc = "https://hexal.dev/docs/erreurs/" + code;
    }

    const char* lblFile = (lang == DiagLang::EN) ? "File" : (lang == DiagLang::ES) ? "Archivo" : (lang == DiagLang::DE) ? "Datei" : "Fichier";
    const char* lblLine = (lang == DiagLang::EN) ? "Line" : (lang == DiagLang::ES) ? "Línea" : (lang == DiagLang::DE) ? "Zeile" : "Ligne";
    const char* lblCol  = (lang == DiagLang::EN) ? "Column" : (lang == DiagLang::ES) ? "Columna" : (lang == DiagLang::DE) ? "Spalte" : "Colonne";
    const char* lblCode = (lang == DiagLang::EN) ? "Relevant code :" : (lang == DiagLang::ES) ? "Código afectado :" : (lang == DiagLang::DE) ? "Betroffener Code :" : "Code concerné :";
    const char* lblSol  = (lang == DiagLang::EN) ? "POSSIBLE SOLUTION :" : (lang == DiagLang::ES) ? "SOLUCIÓN POSIBLE :" : (lang == DiagLang::DE) ? "MÖGLICHE LÖSUNG :" : "SOLUTION POSSIBLE :";
    const char* lblFix  = (lang == DiagLang::EN) ? "Suggested fix :" : (lang == DiagLang::ES) ? "Corrección sugerida :" : (lang == DiagLang::DE) ? "Vorgeschlagene Korrektur :" : "Correction suggérée :";
    const char* lblAct  = (lang == DiagLang::EN) ? "ACTION :" : (lang == DiagLang::ES) ? "ACCIÓN :" : (lang == DiagLang::DE) ? "MASSNAHME :" : "ACTION :";
    const char* lblDoc  = (lang == DiagLang::EN) ? "Documentation :" : (lang == DiagLang::ES) ? "Documentación :" : (lang == DiagLang::DE) ? "Dokumentation :" : "Documentation :";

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
    if (!effectiveExpl.empty() && effectiveExpl != message) {
        o << effectiveExpl << "\n";
    }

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
    std::string effectiveDoc = !docUrl.empty() ? docUrl : (!code.empty() ? ("https://hexal.dev/docs/erreurs/" + code) : "");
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
