#include "ai/ai_export.hpp"
#include "ai/ecosystem_tools.hpp"
#include "ai/security_analyzer.hpp"
#include "common/hx_version.hpp"
#include "backend/elf_emitter.hpp"
#include "backend/macho_emitter.hpp"
#include "backend/pe_linker.hpp"
#include "backend/x86_64_asm.hpp"
#include "backend/x86_64_codegen.hpp"
#include "ir/ir_builder.hpp"
#include "ir/ir_opt.hpp"
#include "ir/ir_vm.hpp"
#include "lexer/lexer.hpp"
#include "parser/formatter.hpp"
#include "parser/macro_expander.hpp"
#include "parser/parser.hpp"
#include "sema/modules.hpp"
#include "sema/sema.hpp"

#include <cassert>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace hexal;

static int g_passed = 0;
static int g_failed = 0;

#define CHECK(cond, msg) do { \
    if (cond) { ++g_passed; } \
    else { ++g_failed; std::cerr << "[ECHEC] " << (msg) << " (" << __FILE__ << ":" << __LINE__ << ")\n"; } \
} while(0)

static SemaResult checkSource(const std::string& code, DiagnosticList& parseDiags) {
    Lexer lex(code, "<test>");
    auto toks = lex.analyser(&parseDiags);
    Parser p(std::move(toks), "<test>", &parseDiags);
    auto ast = p.analyser();
    SemanticAnalyzer sema;
    return sema.analyserProgramme(ast);
}

static void testLexer() {
    DiagnosticList d;
    Lexer lex("variable âge: entier = 0x1F + 0b1010 + 1_000\nvariable pi = 3.14\nvariable s = f\"x={âge}\"\n", "t.hex");
    auto toks = lex.analyser(&d);
    CHECK(!d.contientErreurs(), "Lexer: source UTF-8 valide sans erreurs");
    CHECK(toks[0].texte == "variable", "Lexer: mot-clé variable");
    CHECK(toks[1].texte == "âge", "Lexer: identifiant UTF-8 accentué");
    CHECK(toks[5].kind == TokenKind::Entier && toks[5].valEntier == 31, "Lexer: entier hexadécimal 0x1F");
    CHECK(toks[7].kind == TokenKind::Entier && toks[7].valEntier == 10, "Lexer: entier binaire 0b1010");
    CHECK(toks[9].kind == TokenKind::Entier && toks[9].valEntier == 1000, "Lexer: séparateur 1_000");

    // Negative lexer test: unterminated string
    DiagnosticList d2;
    Lexer lex2("variable x = \"non termine", "bad.hex");
    lex2.analyser(&d2);
    CHECK(d2.contientErreurs() && d2.tous()[0].code == "E1001", "Lexer négatif: chaîne non terminée E1001");
}

static void testParserPrecedence() {
    DiagnosticList d;
    // 2 + 3 * 4 == 14 ; 2 ** 3 ** 2 == 512
    Lexer lex("variable a = 2 + 3 * 4\nvariable b = 2 ** 3 ** 2\n", "p.hex");
    Parser p(lex.analyser(&d), "p.hex", &d);
    auto prog = p.analyser();
    CHECK(!d.contientErreurs(), "Parser: priorités opératoires");
    CHECK(prog.instructions.size() == 2, "Parser: 2 instructions");

    auto vd1 = std::dynamic_pointer_cast<VarDeclStmt>(prog.instructions[0]);
    auto add = std::dynamic_pointer_cast<BinExpr>(vd1->valeur);
    CHECK(add && add->op == BinaryOp::Add, "Parser: + de plus basse priorité que *");
    auto mul = std::dynamic_pointer_cast<BinExpr>(add->droite);
    CHECK(mul && mul->op == BinaryOp::Mul, "Parser: * groupé à droite de +");

    auto vd2 = std::dynamic_pointer_cast<VarDeclStmt>(prog.instructions[1]);
    auto pow1 = std::dynamic_pointer_cast<BinExpr>(vd2->valeur);
    CHECK(pow1 && pow1->op == BinaryOp::Pow, "Parser: puissance racine");
    auto pow2 = std::dynamic_pointer_cast<BinExpr>(pow1->droite);
    CHECK(pow2 && pow2->op == BinaryOp::Pow, "Parser: puissance associative à droite");
}

static void testSemaPositiveAndNegative() {
    // Positive: generics, optionals, OOP, interfaces
    {
        DiagnosticList pd;
        auto r = checkSource(R"(
interface Nommable
    fonction nom() -> texte
fin
classe Utilisateur implemente Nommable
    prive secret: entier = 42
    public pseudo: texte = ""
    constructeur(p: texte)
        moi.pseudo = p
    fin
    fonction nom() -> texte
        retourner moi.pseudo
    fin
fin
variable notes: liste<entier> = [10, 15, 20]
variable opt: entier? = nul
opt = 7
constante MAX: entier = 100
variable u: Utilisateur = Utilisateur("Aaron")
afficher(u.nom())
)", pd);
        CHECK(!pd.contientErreurs() && !r.diags.contientErreurs(), "Sema positif: génériques, optionnels, OOP, interfaces");
    }

    // Negative: type mismatch
    {
        DiagnosticList pd;
        auto r = checkSource("variable x: entier = \"texte\"\n", pd);
        CHECK(r.diags.contientErreurs() && r.diags.tous()[0].code == "E3003", "Sema négatif: incompatibilité de type E3003");
    }

    // Negative: const reassignment
    {
        DiagnosticList pd;
        auto r = checkSource("constante C = 10\nC = 20\n", pd);
        CHECK(r.diags.contientErreurs() && r.diags.tous()[0].code == "E3005", "Sema négatif: modification de constante E3005");
    }

    // Negative: private field access outside class
    {
        DiagnosticList pd;
        auto r = checkSource(R"(
classe Boite
    prive code: entier = 99
fin
variable b = Boite()
afficher(b.code)
)", pd);
        CHECK(r.diags.contientErreurs() && r.diags.tous()[0].code == "E3007", "Sema négatif: accès champ privé E3007");
    }

    // Negative: missing interface method
    {
        DiagnosticList pd;
        auto r = checkSource(R"(
interface Volant
    fonction voler() -> texte
fin
classe Avion implemente Volant
    public nom: texte = "A"
fin
)", pd);
        CHECK(r.diags.contientErreurs() && r.diags.tous()[0].code == "E3019", "Sema négatif: interface non implémentée E3019");
    }

    // Negative: arreter outside loop
    {
        DiagnosticList pd;
        auto r = checkSource("arreter\n", pd);
        CHECK(r.diags.contientErreurs() && r.diags.tous()[0].code == "E3013", "Sema négatif: arreter hors boucle E3013");
    }
}

static void testIROptimizer() {
    DiagnosticList pd;
    Lexer lex("variable x = 2 + 3 * 4\nsi vrai alors\n    afficher(x)\nfin\n", "opt.hex");
    Parser p(lex.analyser(&pd), "opt.hex", &pd);
    auto prog = p.analyser();
    IRBuilder b;
    IRModule ir = b.construireProgramme(prog);
    OptStats stats = optimiserIR(ir, 2);
    CHECK(stats.foldedConstants >= 2, "IR Optimizer: repliement de constantes (2 + 3 * 4)");
    CHECK(stats.simplifiedOps >= 1, "IR Optimizer: simplification de branchement constant (si vrai)");
    CHECK(!ir.dump().empty(), "IR dump généré");
}

static void testX86EncoderAndEmitters() {
    // Test raw x86-64 encodings
    X86_64Assembler a(true);
    a.push(Reg64::RBP);
    a.mov(Reg64::RBP, Reg64::RSP);
    a.movImm32(Reg64::RAX, 42);
    a.pop(Reg64::RBP);
    a.ret();
    const auto& bytes = a.bytes();
    CHECK(bytes.size() == 11, "x86-64: taille encodage push/mov/movImm32/pop/ret == 11 octets");
    CHECK(bytes[0] == 0x55, "x86-64: push rbp == 0x55");
    CHECK(bytes[1] == 0x48 && bytes[2] == 0x89 && bytes[3] == 0xE5, "x86-64: mov rbp, rsp == 48 89 E5");
    CHECK(bytes[4] == 0xB8 && bytes[5] == 42, "x86-64: mov eax, 42 == B8 2A 00 00 00");
    CHECK(bytes[9] == 0x5D && bytes[10] == 0xC3, "x86-64: pop rbp; ret == 5D C3");

    // Compile a program to ELF64 & Mach-O 64 & PE32+
    DiagnosticList pd;
    Lexer lex("afficher(40 + 2)\n", "bin.hex");
    Parser p(lex.analyser(&pd), "bin.hex", &pd);
    IRBuilder b;
    IRModule ir = b.construireProgramme(p.analyser());
    optimiserIR(ir, 2);

    X86_64CodeGen cgWin(TargetABI::WindowsX64, true);
    auto unitWin = cgWin.compiler(ir);
    CHECK(!unitWin.code.empty() && !unitWin.asmListing.empty(), "CodeGen Windows x64: code machine & listing générés");

    X86_64CodeGen cgSysV(TargetABI::SysV_AMD64, false);
    auto unitSysV = cgSysV.compiler(ir);
    auto elf = ElfEmitter::construireELF64(unitSysV);
    CHECK(elf.size() > 0x1000 && elf[0] == 0x7F && elf[1] == 'E' && elf[2] == 'L' && elf[3] == 'F', "ELF64: en-tête valide");
    auto macho = MachOEmitter::construireMachO64(unitSysV);
    CHECK(macho.size() > 0x1000 && macho[0] == 0xCF && macho[1] == 0xFA && macho[2] == 0xED && macho[3] == 0xFE, "Mach-O 64: en-tête valide");
}

static void testFormatterAndSemver() {
    std::string messy = "si vrai alors\nafficher(1)\nsinon\nafficher(2)\nfin\n";
    std::string fmt = formaterSourceHexal(messy);
    CHECK(fmt == "si vrai alors\n    afficher(1)\nsinon\n    afficher(2)\nfin\n", "Formateur: indentation canonique");
    CHECK(formaterSourceHexal(fmt) == fmt, "Formateur: idempotence");

    CHECK(PackageManager::verifierSemver("1.2.3", ">=1.0.0"), "Semver: >=1.0.0");
    CHECK(PackageManager::verifierSemver("1.5.0", "^1.2.0"), "Semver: ^1.2.0");
    CHECK(!PackageManager::verifierSemver("2.0.0", "^1.2.0"), "Semver: ^1.2.0 rejette 2.0.0");
}

static void testHexal2Features() {
    // 1. Contextual `interface`: POO interface decl AND `importer interface` module call
    {
        DiagnosticList pd;
        std::string src =
            "importer interface\n"
            "interface Affichable\n"
            "    fonction decrire() -> texte\n"
            "fin\n"
            "variable v = interface.version_qt()\n";
        auto r = checkSource(src, pd);
        CHECK(!pd.contientErreurs() && !r.diags.contientErreurs(), "HEXAL 2.0: interface contextuel (POO + module interface)");
    }

    // 2. asynchrone fonction + attendre + multi-line lambda with si/fin inside call parens
    {
        DiagnosticList pd;
        std::string src =
            "importer interface\n"
            "asynchrone fonction calculer(n: entier) -> entier\n"
            "    retourner n * 2\n"
            "fin\n"
            "variable f = interface.creer_fenetre(titre = \"Test\", largeur = 400)\n"
            "variable b = interface.bouton(\"OK\")\n"
            "b.quand_clique(fonction()\n"
            "    variable t = calculer(21)\n"
            "    si (attendre t) == 42 alors\n"
            "        afficher(\"ok\")\n"
            "    fin\n"
            "fin)\n";
        auto r = checkSource(src, pd);
        CHECK(!pd.contientErreurs() && !r.diags.contientErreurs(), "HEXAL 2.0: asynchrone/attendre + lambda multiligne + kwargs");
    }

    // 3. Universal MAKE_KWARGS + DAP symbol tables (regNames / globalNames)
    {
        DiagnosticList pd;
        std::string src =
            "importer interface\n"
            "variable ma_globale = 99\n"
            "fonction test_fn(param_a: entier) -> entier\n"
            "    variable local_b = param_a + 1\n"
            "    retourner local_b\n"
            "fin\n"
            "variable w = interface.creer_fenetre(titre = \"A\", largeur = 500)\n";
        Lexer lex(src, "kw.hex");
        Parser p(lex.analyser(&pd), "kw.hex", &pd);
        auto prog = p.analyser();
        IRBuilder b;
        IRModule ir = b.construireProgramme(prog);
        bool hasKwargs = false;
        for (const auto& fn : ir.functions) {
            for (const auto& ins : fn.code) {
                if (ins.op == IROp::MAKE_KWARGS) hasKwargs = true;
            }
        }
        CHECK(hasKwargs, "HEXAL 2.0 IR: MAKE_KWARGS émis pour arguments nommés");
        bool hasGlobalName = ir.globalNames.count("ma_globale") > 0;
        CHECK(hasGlobalName, "HEXAL 2.0 DAP: IRModule::globalNames renseigné");
        bool hasRegName = false;
        for (const auto& fn : ir.functions) {
            if (fn.nom.find("test_fn") != std::string::npos) {
                for (const auto& rn : fn.regNames) if (rn.second == "local_b") hasRegName = true;
            }
        }
        CHECK(hasRegName, "HEXAL 2.0 DAP: IRFunc::regNames renseigné");
    }

    // 4. Optimizer 2.0: leaf function inlining + peephole NOT+JMP_IF_FALSE fusion
    {
        DiagnosticList pd;
        std::string src =
            "fonction doubler(x: entier) -> entier\n"
            "    retourner x + x\n"
            "fin\n"
            "variable r = doubler(21)\n"
            "si non (r == 0) alors\n"
            "    afficher(r)\n"
            "fin\n";
        Lexer lex(src, "opt2.hex");
        Parser p(lex.analyser(&pd), "opt2.hex", &pd);
        IRBuilder b;
        IRModule ir = b.construireProgramme(p.analyser());
        OptStats st = optimiserIR(ir, 2);
        CHECK(st.inlinedCalls >= 1, "HEXAL 2.0 Optimizer: inlining de fonction feuille");
        CHECK(st.simplifiedOps >= 1, "HEXAL 2.0 Optimizer: fusion peephole NOT + branchement");
    }

    // 5. All 31 standard modules registered (28 from 3.0 + 3 new in 3.1)
    {
        CHECK(ModuleResolver::modulesStandards().size() == 31, "HEXAL 3.1: 31 modules standard enregistrés");
        CHECK(ModuleResolver::estModuleStandard("interface"), "Module standard: interface");
        CHECK(ModuleResolver::estModuleStandard("base_de_donnees"), "Module standard: base_de_donnees");
        CHECK(ModuleResolver::estModuleStandard("graphique"), "Module standard: graphique");
        CHECK(ModuleResolver::estModuleStandard("ffi"), "Module standard: ffi");
        CHECK(ModuleResolver::estModuleStandard("serveur"), "Module standard 3.0: serveur");
        CHECK(ModuleResolver::estModuleStandard("auth"), "Module standard 3.0: auth");
        CHECK(ModuleResolver::estModuleStandard("xml"), "Module standard 3.0: xml");
        CHECK(ModuleResolver::estModuleStandard("ia"), "Module standard 3.0: ia");
        CHECK(ModuleResolver::estModuleStandard("graphique3d"), "Module standard 3.0: graphique3d");
        CHECK(ModuleResolver::estModuleStandard("evenements"), "Module standard 3.1: evenements");
        CHECK(ModuleResolver::estModuleStandard("configuration"), "Module standard 3.1: configuration");
        CHECK(ModuleResolver::estModuleStandard("serialisation"), "Module standard 3.1: serialisation");
    }

    // 6. Formatter 2.0: asynchrone fonction + interface.lancer()
    {
        std::string src = "asynchrone fonction f()\nretourner 1\nfin\ninterface.lancer()\nafficher(2)\n";
        std::string fmt = formaterSourceHexal(src);
        CHECK(fmt == "asynchrone fonction f()\n    retourner 1\nfin\ninterface.lancer()\nafficher(2)\n",
              "HEXAL 2.0 Formateur: asynchrone fonction & interface.lancer()");
    }
}

static void testHexal3Features() {
    // 1. Multilingual diagnostics (FR/EN/ES/DE), accent-insensitive Levenshtein & DiagFix auto-patch
    {
        std::string src = "variable résultat = 42\nafficher(resultat)\n";
        DiagnosticList pd;
        auto r = checkSource(src, pd);
        CHECK(r.diags.contientErreurs(), "HEXAL 3.0 Diag: faute d'accent détectée");
        const auto& all = r.diags.tous();
        CHECK(!all.empty() && all[0].code == "E3021", "HEXAL 3.0 Diag: code E3021");
        CHECK(!all[0].fixes.empty() && all[0].fixes[0].remplacement == "résultat", "HEXAL 3.0 Diag: suggestion intelligente résultat");

        std::string fmtFr = all[0].formaterLangue(src, DiagLang::FR);
        std::string fmtEn = all[0].formaterLangue(src, DiagLang::EN);
        std::string fmtEs = all[0].formaterLangue(src, DiagLang::ES);
        std::string fmtDe = all[0].formaterLangue(src, DiagLang::DE);
        CHECK(fmtFr.find("VARIABLE INTROUVABLE") != std::string::npos, "HEXAL 3.0 Diag: libellé FR");
        CHECK(fmtEn.find("UNDECLARED IDENTIFIER") != std::string::npos, "HEXAL 3.0 Diag: libellé EN");
        CHECK(fmtEs.find("VARIABLE NO ENCONTRADA") != std::string::npos || fmtEs.find("E3021") != std::string::npos, "HEXAL 3.0 Diag: libellé ES");
        CHECK(fmtDe.find("E3021") != std::string::npos && fmtDe != fmtEn, "HEXAL 3.0 Diag: libellé DE");

        std::string patched, diff;
        int n = previsualiserEtAppliquerCorrections(src, all[0].fixes, patched, diff);
        CHECK(n == 1 && patched.find("afficher(résultat)") != std::string::npos, "HEXAL 3.0 Corriger: patch appliqué proprement");
    }

    // 2. Quality warnings: W3101 (unused local var) + W3102 (empty catch) + W3103 (unawaited async)
    {
        std::string src =
            "asynchrone fonction travail()\n    retourner 1\nfin\n"
            "fonction demo()\n"
            "    variable inutile = 5\n"
            "    travail()\n"
            "    essayer\n"
            "        afficher(1)\n"
            "    attraper e\n"
            "    fin\n"
            "fin\n";
        DiagnosticList pd;
        auto r = checkSource(src, pd);
        bool hasW3101 = false, hasW3102 = false, hasW3103 = false;
        for (const auto& d : r.diags.tous()) {
            if (d.code == "W3101") hasW3101 = true;
            if (d.code == "W3102") hasW3102 = true;
            if (d.code == "W3103") hasW3103 = true;
        }
        CHECK(hasW3101, "HEXAL 3.0 Warning: W3101 variable locale inutilisée");
        CHECK(hasW3102, "HEXAL 3.0 Warning: W3102 bloc attraper vide");
        CHECK(hasW3103, "HEXAL 3.0 Warning: W3103 appel asynchrone non attendu");
    }

    // 3. IR Optimizer 3.0: Basic-block CSE + unused pure allocation elision
    {
        std::string src =
            "fonction calc(a: entier, b: entier) -> entier\n"
            "    variable tmp_inutile = [1, 2, 3]\n"
            "    variable x = a * b\n"
            "    variable y = a * b\n"
            "    retourner x + y\n"
            "fin\n";
        DiagnosticList pd;
        Lexer lex(src, "opt3.hex");
        Parser p(lex.analyser(&pd), "opt3.hex", &pd);
        IRBuilder b;
        IRModule ir = b.construireProgramme(p.analyser());
        OptStats st = optimiserIR(ir, 2);
        CHECK(st.eliminatedCSE >= 1, "HEXAL 3.0 Optimizer: CSE élimine une sous-expression redondante");
        CHECK(st.eliminatedAllocs >= 1, "HEXAL 3.0 Optimizer: élimination d'allocation pure inutilisée");
    }

    // 4. Security Static Analyzer (`SEC001..SEC007`)
    {
        std::string vulnSrc =
            "importer systeme\n"
            "importer reseau\n"
            "importer fichiers\n"
            "importer base_de_donnees\n"
            "variable cle_api = \"sk-1234567890abcdefghij123456\"\n"
            "variable nom = \"bob\"\n"
            "systeme.executer(\"dir \" + nom)\n"
            "variable bd = base_de_donnees.ouvrir(\":memory:\")\n"
            "bd.requete(\"SELECT * FROM u WHERE n = '\" + nom + \"'\")\n"
            "reseau.get(\"http://api.externe.example.com/data\")\n"
            "fichiers.lire(\"../../etc/passwd\")\n"
            "essayer\n    afficher(1)\nattraper e\nfin\n";
        DiagnosticList pd;
        Lexer lex(vulnSrc, "vuln.hex");
        Parser p(lex.analyser(&pd), "vuln.hex", &pd);
        LoadedModule lm; lm.nom = "vuln"; lm.chemin = "vuln.hex"; lm.source = vulnSrc; lm.ast = p.analyser();
        SecurityReport rep = analyserSecurite({lm});
        auto hasCode = [&](const std::string& c) {
            for (const auto& f : rep.findings) if (f.code == c) return true;
            return false;
        };
        CHECK(hasCode("SEC001"), "HEXAL 3.0 Sécurité: SEC001 secret en dur");
        CHECK(hasCode("SEC002"), "HEXAL 3.0 Sécurité: SEC002 injection de commande");
        CHECK(hasCode("SEC003"), "HEXAL 3.0 Sécurité: SEC003 injection SQL");
        CHECK(hasCode("SEC004"), "HEXAL 3.0 Sécurité: SEC004 HTTP externe non chiffré");
        CHECK(hasCode("SEC006"), "HEXAL 3.0 Sécurité: SEC006 traversée de chemin");
        CHECK(hasCode("SEC007"), "HEXAL 3.0 Sécurité: SEC007 bloc attraper vide");
        CHECK(rep.aRisquesCritiquesOuHauts(), "HEXAL 3.0 Sécurité: détection risques critiques/hauts");
    }

    // 5. AI Machine-Readable JSON Exporters (schema_version 3.1.0)
    {
        std::string src = "fonction double_n(x: entier) -> entier\n    retourner x * 2\nfin\n";
        DiagnosticList pd;
        Lexer lex(src, "ai.hex");
        Parser p(lex.analyser(&pd), "ai.hex", &pd);
        LoadedModule lm; lm.nom = "ai"; lm.chemin = "ai.hex"; lm.source = src; lm.ast = p.analyser();
        SemanticAnalyzer sema;
        auto sr = sema.analyserModules({lm});
        std::string astJ = exporterAstJson(lm.ast);
        std::string typJ = exporterTypesJson(sr);
        std::string docJ = exporterDocumentationJson();
        CHECK(astJ.find(std::string("\"schema_version\":\"") + HEXAL_VERSION_STR + "\"") != std::string::npos && astJ.find("double_n") != std::string::npos, "HEXAL AI: exporterAstJson");
        CHECK(typJ.find("double_n") != std::string::npos, "HEXAL 3.1 AI: exporterTypesJson");
        CHECK(docJ.find("\"nb_modules_standard\":31") != std::string::npos && docJ.find("evenements") != std::string::npos && docJ.find("serialisation") != std::string::npos, "HEXAL 3.1 AI: exporterDocumentationJson (31 modules)");
    }
}

static void testHexal31Features() {
    // 1. Controlled compile-time macros: expression, block, recursion limit (E2015), arity (E2016)
    {
        std::string src =
            "macro carre(x) => (x) * (x)\n"
            "macro repeter_deux_fois(cible)\n"
            "    cible += 1\n"
            "    cible += 1\n"
            "fin\n"
            "variable a = carre(6)\n"
            "variable c = 0\n"
            "repeter_deux_fois(c)\n";
        DiagnosticList pd;
        Lexer lex(src, "macro_ok.hex");
        Parser p(lex.analyser(&pd), "macro_ok.hex", &pd);
        auto ast = p.analyser();
        MacroExpander::etendre(ast, pd);
        CHECK(!pd.contientErreurs(), "HEXAL 3.1 Macros: expansion expression + bloc sans erreur");
        IRBuilder b;
        IRModule ir = b.construireProgramme(ast);
        IRVirtualMachine vm(ir);
        CHECK(vm.executer() == 0, "HEXAL 3.1 Macros: exécution VM OK");
    }
    {
        std::string badRec = "macro boucle(x) => boucle(x)\nvariable a = boucle(1)\n";
        DiagnosticList pd;
        Lexer lex(badRec, "macro_rec.hex");
        Parser p(lex.analyser(&pd), "macro_rec.hex", &pd);
        auto ast = p.analyser();
        MacroExpander::etendre(ast, pd);
        bool hasE2015 = false;
        for (const auto& d : pd.tous()) if (d.code == "E2015") hasE2015 = true;
        CHECK(hasE2015, "HEXAL 3.1 Macros: détection récursion infinie E2015");
    }
    {
        std::string badArity = "macro add2(a, b) => a + b\nvariable x = add2(1)\n";
        DiagnosticList pd;
        Lexer lex(badArity, "macro_arity.hex");
        Parser p(lex.analyser(&pd), "macro_arity.hex", &pd);
        auto ast = p.analyser();
        MacroExpander::etendre(ast, pd);
        bool hasE2016 = false;
        for (const auto& d : pd.tous()) if (d.code == "E2016") hasE2016 = true;
        CHECK(hasE2016, "HEXAL 3.1 Macros: détection arité invalide E2016");
    }

    // 2. Advanced pattern matching exhaustiveness warning (W3104) & Resultat/Option
    {
        std::string src =
            "fonction verifier_res(r: Resultat<entier, texte>) -> entier\n"
            "    selon r\n"
            "        cas Succes(v)\n"
            "            retourner v\n"
            "    fin\n"
            "    retourner 0\n"
            "fin\n";
        DiagnosticList pd;
        auto sr = checkSource(src, pd);
        bool hasW3104 = false;
        for (const auto& d : sr.diags.tous()) if (d.code == "W3104") hasW3104 = true;
        CHECK(hasW3104, "HEXAL 3.1 Sema: W3104 selon non exhaustif sur Resultat (Echec manquant)");
    }

    // 3. Advanced Static Analysis: W3105 (unclosed resource), W3106 (dead code), W3107 (unused import), W3108 (concurrency), O3101 (loop concat)
    {
        std::string src =
            "importer math\n"
            "importer base_de_donnees\n"
            "importer concurrence\n"
            "variable compteur_global = 0\n"
            "fonction demo() -> entier\n"
            "    variable bd = base_de_donnees.ouvrir(\":memory:\")\n"
            "    variable s = \"\"\n"
            "    pour i de 0 a 5 faire\n"
            "        s += \"a\"\n"
            "    fin\n"
            "    concurrence.lancer(fonction()\n"
            "        compteur_global = 1\n"
            "    fin)\n"
            "    retourner 1\n"
            "    variable mort = 99\n"
            "fin\n";
        DiagnosticList pd;
        auto sr = checkSource(src, pd);
        auto has = [&](const std::string& c) {
            for (const auto& d : sr.diags.tous()) if (d.code == c) return true;
            return false;
        };
        CHECK(has("W3105"), "HEXAL 3.1 Analyse statique: W3105 ressource non fermée");
        CHECK(has("W3106"), "HEXAL 3.1 Analyse statique: W3106 code mort après retourner");
        CHECK(has("W3107"), "HEXAL 3.1 Analyse statique: W3107 module importé inutilisé (math)");
        CHECK(has("W3108"), "HEXAL 3.1 Analyse statique: W3108 mutation globale dans tâche concurrente");
        CHECK(has("O3101"), "HEXAL 3.1 Analyse statique: O3101 concaténation de texte dans une boucle");
    }

    // 4. Native `tester` / `verifier` blocks + REAL line coverage instrumentation
    {
        std::string src =
            "fonction additionner(a: entier, b: entier) -> entier\n"
            "    si a < 0 alors\n"
            "        retourner 0\n"
            "    fin\n"
            "    retourner a + b\n"
            "fin\n"
            "tester \"addition positive\"\n"
            "    verifier additionner(2, 3) == 5\n"
            "fin\n"
            "tester \"echec volontaire\"\n"
            "    verifier additionner(1, 1) == 99, \"somme inattendue\"\n"
            "fin\n";
        DiagnosticList pd;
        Lexer lex(src, "tests_natifs.hex");
        Parser p(lex.analyser(&pd), "tests_natifs.hex", &pd);
        auto ast = p.analyser();
        IRBuilder b;
        IRModule ir = b.construireProgramme(ast);
        CHECK(ir.tests.size() == 2, "HEXAL 3.1 Tests natifs: 2 blocs tester abaissés en IR");
        IRVirtualMachine vm(ir);
        std::vector<VMTestCaseResult> res;
        VMCoverageReport cov;
        vm.executerTestsNatifs({}, res, &cov);
        CHECK(res.size() == 2 && res[0].reussi && !res[1].reussi, "HEXAL 3.1 Tests natifs: 1 succès, 1 échec capturé");
        size_t totalExec = 0, totalHit = 0;
        for (const auto& kv : cov.lignesExecutables) totalExec += kv.second.size();
        for (const auto& kv : cov.lignesExecutees) totalHit += kv.second.size();
        CHECK(totalHit > 0 && totalExec > totalHit,
              "HEXAL 3.1 Couverture réelle: branche non exécutée détectée");
    }

    // 5. Diagnostic catalog French completeness (>= 45 tailored entries)
    {
        const auto& cat = getDiagCatalog();
        CHECK(cat.size() >= 45, "HEXAL 3.1 Diagnostics: catalogue >= 45 codes français détaillés");
        const auto* e3021 = findDiagCatalogEntry("E3021");
        CHECK(e3021 && !e3021->explicationFr.empty() && !e3021->actionFr.empty() && !e3021->titreFr.empty(),
              "HEXAL 3.1 Diagnostics: E3021 possède titre, explication et action en français");
    }

    // 6. OpenAPI 3.0 YAML -> typed HEXAL client generator
    {
        namespace fs = std::filesystem;
        fs::path tmpSpec = fs::temp_directory_path() / "hexal_ut_openapi.yaml";
        fs::path tmpOut = fs::temp_directory_path() / "hexal_ut_client.hex";
        {
            std::ofstream f(tmpSpec);
            f << "openapi: 3.0.3\n"
                 "info:\n"
                 "  title: API Demo\n"
                 "  version: 1.0.0\n"
                 "servers:\n"
                 "  - url: http://127.0.0.1:8080\n"
                 "paths:\n"
                 "  /utilisateurs/{id}:\n"
                 "    get:\n"
                 "      operationId: obtenir_utilisateur\n"
                 "      summary: Récupère un utilisateur par identifiant\n";
        }
        std::string rapport;
        bool ok = genererClientOpenApi(tmpSpec, tmpOut, rapport);
        std::string hexCode;
        if (ok) {
            std::ifstream f(tmpOut);
            hexCode.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        }
        std::error_code ec;
        fs::remove(tmpSpec, ec);
        fs::remove(tmpOut, ec);
        CHECK(ok && hexCode.find("fonction obtenir_utilisateur(id: texte)") != std::string::npos &&
              hexCode.find("Resultat") != std::string::npos,
              "HEXAL 3.1 OpenAPI: génération client HEXAL typé depuis YAML");
        // Verify the generated HEXAL client parses cleanly without syntax errors!
        DiagnosticList pd;
        Lexer lex(hexCode, "client_gen.hex");
        Parser p(lex.analyser(&pd), "client_gen.hex", &pd);
        auto ast = p.analyser();
        CHECK(!pd.contientErreurs(), "HEXAL 3.1 OpenAPI: client généré syntaxiquement valide");
    }
}

static void testHexal302Features() {
    auto checkSemaHas = [](const std::string& code, const std::string& expectedCode) -> bool {
        DiagnosticList pd;
        Lexer lex(code, "t302.hex");
        Parser p(lex.analyser(&pd), "t302.hex", &pd);
        LoadedModule lm; lm.nom = "t302"; lm.chemin = "t302.hex"; lm.source = code; lm.ast = p.analyser();
        SemanticAnalyzer sema;
        auto sr = sema.analyserModules({lm});
        for (const auto& d : sr.diags.tous()) {
            if (d.code == expectedCode) return true;
        }
        return false;
    };
    auto checkSemaOk = [](const std::string& code) -> bool {
        DiagnosticList pd;
        Lexer lex(code, "t302_ok.hex");
        Parser p(lex.analyser(&pd), "t302_ok.hex", &pd);
        LoadedModule lm; lm.nom = "t302_ok"; lm.chemin = "t302_ok.hex"; lm.source = code; lm.ast = p.analyser();
        SemanticAnalyzer sema;
        auto sr = sema.analyserModules({lm});
        return !pd.contientErreurs() && !sr.diags.contientErreurs();
    };

    // 1. texte module + texte(...) conversion + .vers_texte() coexist cleanly
    CHECK(checkSemaOk("importer texte\nvariable a = texte.majuscules(\"ok\")\nvariable b = texte(42)\nvariable c = (99).vers_texte()\n"),
          "HEXAL 3.0.2 Sema: coexistence module texte + texte(...) + .vers_texte()");

    // 2. Calling a module or non-callable value rejected statically with E3037
    CHECK(checkSemaHas("importer math\nvariable x = math(1)\n", "E3037"),
          "HEXAL 3.0.2 Sema: E3037 appel d'un module");
    CHECK(checkSemaHas("importer texte comme t\nvariable x = t(42)\n", "E3037"),
          "HEXAL 3.0.2 Sema: E3037 appel d'un alias de module");
    CHECK(checkSemaHas("variable n: entier = 5\nvariable r = n()\n", "E3037"),
          "HEXAL 3.0.2 Sema: E3037 appel d'un entier non appelable");
    CHECK(checkSemaHas("importer math\nvariable r = math.PI()\n", "E3037"),
          "HEXAL 3.0.2 Sema: E3037 appel d'une constante de module");

    // 3. Unknown method/member on known types rejected statically with E3038
    CHECK(checkSemaHas("variable s: texte = \"abc\"\nvariable r = s.methode_inexistante()\n", "E3038"),
          "HEXAL 3.0.2 Sema: E3038 méthode inexistante sur texte");
    CHECK(checkSemaHas("variable l: liste = [1, 2]\nvariable r = l.methode_inexistante()\n", "E3038"),
          "HEXAL 3.0.2 Sema: E3038 méthode inexistante sur liste");
    CHECK(checkSemaHas("classe Point\n    champ x: entier = 0\nfin\nvariable p = Point()\nvariable z = p.inexistant\n", "E3038"),
          "HEXAL 3.0.2 Sema: E3038 membre inexistant sur classe");

    // 4. Stdlib module call wrong arity rejected statically with E3032
    CHECK(checkSemaHas("importer math\nvariable r = math.racine()\n", "E3032"),
          "HEXAL 3.0.2 Sema: E3032 mauvais nombre d'arguments sur module stdlib");

    // 5. VM execution: dual-namespace texte + recursive local fn + ARC cycle collection = 0 leaks!
    {
        std::string code =
            "importer texte\n"
            "importer systeme\n"
            "fonction outer() -> entier\n"
            "    fonction fact(n: entier) -> entier\n"
            "        si n <= 1 alors retourner 1 fin\n"
            "        retourner n * fact(n - 1)\n"
            "    fin\n"
            "    variable cyc = []\n"
            "    cyc.ajouter(cyc)\n"
            "    retourner fact(5)\n"
            "fin\n"
            "variable res = outer()\n"
            "affirmer(res == 120, \"fact(5) == 120\")\n"
            "affirmer(texte(res) == \"120\", \"texte(120)\")\n"
            "affirmer(texte.majuscules(\"ok\") == \"OK\", \"texte.majuscules\")\n"
            "affirmer(res.vers_texte() == \"120\", \"vers_texte\")\n";
        DiagnosticList pd;
        Lexer lex(code, "arc302.hex");
        Parser p(lex.analyser(&pd), "arc302.hex", &pd);
        LoadedModule lm; lm.nom = "arc302"; lm.chemin = "arc302.hex"; lm.source = code; lm.ast = p.analyser();
        SemanticAnalyzer sema;
        auto sr = sema.analyserModules({lm});
        CHECK(!pd.contientErreurs() && !sr.diags.contientErreurs(), "HEXAL 3.0.2 ARC+Rec: Sema OK");
        IRBuilder b;
        IRModule ir = b.construire({lm});
        optimiserIR(ir, 2);
        IRVirtualMachine vm(ir);
        VMMemoryStats ms{};
        int rc = vm.executer({"arc302.hex"}, nullptr, &ms);
        CHECK(rc == 0 && ms.objetsActifs == 0, "HEXAL 3.0.2 ARC+Rec: 0 objet résiduel après cycle & récursion locale");
    }
}

int main() {
    testLexer();
    testParserPrecedence();
    testSemaPositiveAndNegative();
    testIROptimizer();
    testX86EncoderAndEmitters();
    testFormatterAndSemver();
    testHexal2Features();
    testHexal3Features();
    testHexal31Features();
    testHexal302Features();

    std::cout << "Tests unitaires C++ HEXAL " << HEXAL_VERSION_STR << " : " << g_passed << " réussi(s), " << g_failed << " échec(s).\n";
    return g_failed == 0 ? 0 : 1;
}
