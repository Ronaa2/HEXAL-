#pragma once

#include <memory>
#include <string>
#include <vector>

namespace hexal {

enum class TypeKind {
    Inconnu,      // auto / tout / uninstantiated generic
    Nul,
    Booleen,
    Entier,
    Decimal,
    Nombre,       // supertype of Entier & Decimal
    Texte,
    Liste,
    Dictionnaire,
    Tuple,
    Ensemble,
    Optionnel,    // T?
    Fonction,
    Classe,       // class / struct / interface / enum
    Module,
    Erreur
};

struct TypeInfo;
using TypePtr = std::shared_ptr<TypeInfo>;

struct TypeInfo {
    TypeKind kind = TypeKind::Inconnu;
    std::string nom; // class/struct/enum/interface/module/error name
    std::vector<TypePtr> args; // generic args, tuple elems, function params
    TypePtr retour; // function return type or optional inner type

    std::string toString() const {
        switch (kind) {
            case TypeKind::Inconnu: return nom.empty() ? "auto" : nom;
            case TypeKind::Nul: return "nul";
            case TypeKind::Booleen: return "booleen";
            case TypeKind::Entier: return "entier";
            case TypeKind::Decimal: return "decimal";
            case TypeKind::Nombre: return "nombre";
            case TypeKind::Texte: return "texte";
            case TypeKind::Liste:
                return args.empty() ? "liste" : ("liste<" + args[0]->toString() + ">");
            case TypeKind::Dictionnaire:
                if (args.size() >= 2) return "dictionnaire<" + args[0]->toString() + ", " + args[1]->toString() + ">";
                return "dictionnaire";
            case TypeKind::Tuple: {
                if (args.empty()) return "tuple";
                std::string r = "tuple<";
                for (size_t i = 0; i < args.size(); ++i) {
                    if (i) r += ", ";
                    r += args[i]->toString();
                }
                return r + ">";
            }
            case TypeKind::Ensemble:
                return args.empty() ? "ensemble" : ("ensemble<" + args[0]->toString() + ">");
            case TypeKind::Optionnel:
                return (retour ? retour->toString() : "auto") + "?";
            case TypeKind::Fonction: {
                std::string r = "fonction(";
                for (size_t i = 0; i < args.size(); ++i) {
                    if (i) r += ", ";
                    r += args[i]->toString();
                }
                r += ")";
                if (retour) r += " -> " + retour->toString();
                return r;
            }
            case TypeKind::Classe: return nom.empty() ? "objet" : nom;
            case TypeKind::Module: return "module<" + nom + ">";
            case TypeKind::Erreur: return nom.empty() ? "Erreur" : nom;
        }
        return "auto";
    }

    bool estNumerique() const {
        return kind == TypeKind::Entier || kind == TypeKind::Decimal || kind == TypeKind::Nombre;
    }
};

inline TypePtr makeType(TypeKind k, std::string nom = "") {
    auto t = std::make_shared<TypeInfo>();
    t->kind = k;
    t->nom = std::move(nom);
    return t;
}

inline TypePtr makeListeType(TypePtr elem = nullptr) {
    auto t = makeType(TypeKind::Liste);
    if (elem) t->args.push_back(std::move(elem));
    return t;
}

inline TypePtr makeDicoType(TypePtr k = nullptr, TypePtr v = nullptr) {
    auto t = makeType(TypeKind::Dictionnaire);
    if (k && v) { t->args.push_back(std::move(k)); t->args.push_back(std::move(v)); }
    return t;
}

inline TypePtr makeEnsembleType(TypePtr elem = nullptr) {
    auto t = makeType(TypeKind::Ensemble);
    if (elem) t->args.push_back(std::move(elem));
    return t;
}

inline TypePtr makeTupleType(std::vector<TypePtr> elems = {}) {
    auto t = makeType(TypeKind::Tuple);
    t->args = std::move(elems);
    return t;
}

inline TypePtr makeOptionnelType(TypePtr inner) {
    auto t = makeType(TypeKind::Optionnel);
    t->retour = std::move(inner);
    return t;
}

inline TypePtr makeFonctionType(std::vector<TypePtr> params, TypePtr ret) {
    auto t = makeType(TypeKind::Fonction);
    t->args = std::move(params);
    t->retour = std::move(ret);
    return t;
}

} // namespace hexal
