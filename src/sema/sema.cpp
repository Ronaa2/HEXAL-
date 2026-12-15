#include "sema/sema.hpp"

#include <algorithm>
#include <functional>

namespace hexal {

static SymbolEntry makeBuiltinSym(const std::string& nom, TypePtr ret, size_t minA, size_t maxA, const std::string& doc) {
    SymbolEntry e;
    e.nom = nom;
    e.kind = SymbolKind::Fonction;
    e.type = makeFonctionType({}, std::move(ret));
    e.minArgs = minA;
    e.maxArgs = maxA;
    e.doc = doc;
    return e;
}

const std::unordered_map<std::string, std::vector<SymbolEntry>>& getStdlibSignatures() {
    static const std::unordered_map<std::string, std::vector<SymbolEntry>> tbl = []() {
        std::unordered_map<std::string, std::vector<SymbolEntry>> m;
        auto num = makeType(TypeKind::Nombre);
        auto flt = makeType(TypeKind::Decimal);
        auto i64 = makeType(TypeKind::Entier);
        auto str = makeType(TypeKind::Texte);
        auto bln = makeType(TypeKind::Booleen);
        auto lst = makeListeType();
        auto dic = makeDicoType();
        auto any = makeType(TypeKind::Inconnu);
        auto nul = makeType(TypeKind::Nul);

        auto addConst = [](std::vector<SymbolEntry>& v, const std::string& n, TypePtr t, const std::string& d) {
            SymbolEntry e; e.nom = n; e.kind = SymbolKind::Constante; e.type = std::move(t); e.estConstante = true; e.doc = d;
            v.push_back(std::move(e));
        };

        // math
        {
            auto& v = m["math"];
            addConst(v, "PI", flt, "Constante π (3.141592653589793)");
            addConst(v, "E", flt, "Constante d'Euler e (2.718281828459045)");
            addConst(v, "TAU", flt, "Constante τ = 2π");
            addConst(v, "INFINI", flt, "Infini positif flottant");
            v.push_back(makeBuiltinSym("racine", flt, 1, 1, "Racine carrée d'un nombre positif."));
            v.push_back(makeBuiltinSym("puissance", flt, 2, 2, "Élève x à la puissance y."));
            v.push_back(makeBuiltinSym("abs", num, 1, 1, "Valeur absolue."));
            v.push_back(makeBuiltinSym("arrondi", num, 1, 2, "Arrondit à l'entier ou à n décimales."));
            v.push_back(makeBuiltinSym("plancher", i64, 1, 1, "Entier inférieur ou égal."));
            v.push_back(makeBuiltinSym("plafond", i64, 1, 1, "Entier supérieur ou égal."));
            v.push_back(makeBuiltinSym("tronquer", i64, 1, 1, "Partie entière par troncature."));
            v.push_back(makeBuiltinSym("sin", flt, 1, 1, "Sinus (radians)."));
            v.push_back(makeBuiltinSym("cos", flt, 1, 1, "Cosinus (radians)."));
            v.push_back(makeBuiltinSym("tan", flt, 1, 1, "Tangente (radians)."));
            v.push_back(makeBuiltinSym("asin", flt, 1, 1, "Arc sinus."));
            v.push_back(makeBuiltinSym("acos", flt, 1, 1, "Arc cosinus."));
            v.push_back(makeBuiltinSym("atan", flt, 1, 1, "Arc tangente."));
            v.push_back(makeBuiltinSym("atan2", flt, 2, 2, "Arc tangente de y/x."));
            v.push_back(makeBuiltinSym("log", flt, 1, 1, "Logarithme népérien."));
            v.push_back(makeBuiltinSym("log10", flt, 1, 1, "Logarithme en base 10."));
            v.push_back(makeBuiltinSym("log2", flt, 1, 1, "Logarithme en base 2."));
            v.push_back(makeBuiltinSym("exp", flt, 1, 1, "Exponentielle e^x."));
            v.push_back(makeBuiltinSym("min", num, 2, 2, "Minimum de deux nombres."));
            v.push_back(makeBuiltinSym("max", num, 2, 2, "Maximum de deux nombres."));
            v.push_back(makeBuiltinSym("borner", flt, 3, 3, "Borne x dans [min, max]."));
            v.push_back(makeBuiltinSym("pgcd", i64, 2, 2, "Plus grand commun diviseur."));
            v.push_back(makeBuiltinSym("ppcm", i64, 2, 2, "Plus petit commun multiple."));
            v.push_back(makeBuiltinSym("est_nan", bln, 1, 1, "Teste si NaN."));
            v.push_back(makeBuiltinSym("est_infini", bln, 1, 1, "Teste si infini."));
            v.push_back(makeBuiltinSym("graine", nul, 1, 1, "Initialise la graine aléatoire."));
            v.push_back(makeBuiltinSym("aleatoire", flt, 0, 0, "Décimal aléatoire dans [0, 1)."));
            v.push_back(makeBuiltinSym("aleatoire_entier", i64, 2, 2, "Entier aléatoire dans [min, max]."));
            v.push_back(makeBuiltinSym("aleatoire_choix", any, 1, 1, "Élément aléatoire d'une liste."));
            v.push_back(makeBuiltinSym("melanger", nul, 1, 1, "Mélange une liste sur place."));
            v.push_back(makeBuiltinSym("degres", flt, 1, 1, "Convertit radians en degrés."));
            v.push_back(makeBuiltinSym("radians", flt, 1, 1, "Convertit degrés en radians."));
        }
        // texte
        {
            auto& v = m["texte"];
            v.push_back(makeBuiltinSym("majuscules", str, 1, 1, "Convertit en majuscules (UTF-8)."));
            v.push_back(makeBuiltinSym("minuscules", str, 1, 1, "Convertit en minuscules (UTF-8)."));
            v.push_back(makeBuiltinSym("titre", str, 1, 1, "Met une majuscule au début de chaque mot."));
            v.push_back(makeBuiltinSym("nettoyer", str, 1, 1, "Supprime les espaces en début et fin."));
            v.push_back(makeBuiltinSym("rechercher", i64, 2, 2, "Position d'une sous-chaîne (-1 si absente)."));
            v.push_back(makeBuiltinSym("remplacer", str, 3, 3, "Remplace toutes les occurrences."));
            v.push_back(makeBuiltinSym("decouper", lst, 1, 2, "Découpe en liste selon un séparateur."));
            v.push_back(makeBuiltinSym("joindre", str, 2, 2, "Joint une liste avec un séparateur."));
            v.push_back(makeBuiltinSym("contient", bln, 2, 2, "Vérifie la présence d'une sous-chaîne."));
            v.push_back(makeBuiltinSym("commence_par", bln, 2, 2, "Vérifie le préfixe."));
            v.push_back(makeBuiltinSym("finit_par", bln, 2, 2, "Vérifie le suffixe."));
            v.push_back(makeBuiltinSym("inverser", str, 1, 1, "Inverse les caractères UTF-8."));
            v.push_back(makeBuiltinSym("repeter", str, 2, 2, "Répète un texte n fois."));
            v.push_back(makeBuiltinSym("remplir_gauche", str, 2, 3, "Complète à gauche jusqu'à une largeur."));
            v.push_back(makeBuiltinSym("remplir_droite", str, 2, 3, "Complète à droite jusqu'à une largeur."));
            v.push_back(makeBuiltinSym("code_unicode", i64, 1, 1, "Point de code Unicode du premier caractère."));
            v.push_back(makeBuiltinSym("depuis_unicode", str, 1, 1, "Caractère UTF-8 depuis son point de code."));
            v.push_back(makeBuiltinSym("formater", str, 1, 64, "Formate un modèle '{}' avec des arguments."));
        }
        // fichiers
        {
            auto& v = m["fichiers"];
            v.push_back(makeBuiltinSym("lire", str, 1, 1, "Lit tout le contenu d'un fichier UTF-8."));
            v.push_back(makeBuiltinSym("lire_lignes", lst, 1, 1, "Lit toutes les lignes d'un fichier."));
            v.push_back(makeBuiltinSym("ecrire", bln, 2, 2, "Écrit du texte dans un fichier."));
            v.push_back(makeBuiltinSym("ajouter", bln, 2, 2, "Ajoute du texte à la fin d'un fichier."));
            v.push_back(makeBuiltinSym("existe", bln, 1, 1, "Vérifie si un chemin existe."));
            v.push_back(makeBuiltinSym("est_fichier", bln, 1, 1, "Vérifie si le chemin est un fichier."));
            v.push_back(makeBuiltinSym("est_dossier", bln, 1, 1, "Vérifie si le chemin est un dossier."));
            v.push_back(makeBuiltinSym("supprimer", bln, 1, 1, "Supprime un fichier."));
            v.push_back(makeBuiltinSym("creer_dossier", bln, 1, 1, "Crée un dossier (et ses parents)."));
            v.push_back(makeBuiltinSym("supprimer_dossier", i64, 1, 1, "Supprime un dossier récursivement."));
            v.push_back(makeBuiltinSym("lister", lst, 0, 1, "Liste les entrées d'un dossier."));
            v.push_back(makeBuiltinSym("copier", bln, 2, 2, "Copie un fichier."));
            v.push_back(makeBuiltinSym("deplacer", bln, 2, 2, "Déplace ou renomme un fichier."));
            v.push_back(makeBuiltinSym("taille", i64, 1, 1, "Taille en octets d'un fichier."));
            v.push_back(makeBuiltinSym("joindre_chemin", str, 1, 32, "Joint des segments de chemin."));
            v.push_back(makeBuiltinSym("nom_fichier", str, 1, 1, "Nom de base d'un chemin."));
            v.push_back(makeBuiltinSym("dossier_parent", str, 1, 1, "Dossier parent d'un chemin."));
            v.push_back(makeBuiltinSym("extension", str, 1, 1, "Extension d'un fichier."));
            v.push_back(makeBuiltinSym("chemin_absolu", str, 1, 1, "Chemin absolu."));
            v.push_back(makeBuiltinSym("metadonnees", dic, 1, 1, "Métadonnées détaillées (taille, modification, est_fichier, est_dossier, lecture_seule)."));
            v.push_back(makeBuiltinSym("lire_octets", lst, 1, 1, "Lit un fichier sous forme de liste d'octets (0..255)."));
            v.push_back(makeBuiltinSym("ecrire_octets", bln, 2, 2, "Écrit une liste d'octets dans un fichier."));
            v.push_back(makeBuiltinSym("surveiller", any, 2, 3, "Surveille un fichier/dossier en arrière-plan et appelle une fonction à chaque changement."));
            v.push_back(makeBuiltinSym("lire_async", any, 1, 1, "Lit un fichier de manière asynchrone (renvoie une tâche)."));
            v.push_back(makeBuiltinSym("ecrire_async", any, 2, 2, "Écrit un fichier de manière asynchrone (renvoie une tâche)."));
        }
        // systeme
        {
            auto& v = m["systeme"];
            v.push_back(makeBuiltinSym("arguments", lst, 0, 0, "Arguments de la ligne de commande."));
            v.push_back(makeBuiltinSym("env", str, 1, 2, "Lit une variable d'environnement."));
            v.push_back(makeBuiltinSym("definir_env", bln, 2, 2, "Définit une variable d'environnement."));
            v.push_back(makeBuiltinSym("os", str, 0, 0, "Système d'exploitation ('windows', 'linux', 'macos')."));
            v.push_back(makeBuiltinSym("architecture", str, 0, 0, "Architecture CPU ('x86_64', 'arm64')."));
            v.push_back(makeBuiltinSym("dossier_courant", str, 0, 0, "Répertoire de travail actuel."));
            v.push_back(makeBuiltinSym("changer_dossier", bln, 1, 1, "Change le répertoire de travail."));
            v.push_back(makeBuiltinSym("quitter", nul, 0, 1, "Termine le programme avec un code de sortie."));
            v.push_back(makeBuiltinSym("dormir", nul, 1, 1, "Suspend l'exécution pendant N millisecondes."));
            v.push_back(makeBuiltinSym("horodatage", flt, 0, 0, "Horodatage Unix en secondes."));
            v.push_back(makeBuiltinSym("horodatage_ms", i64, 0, 0, "Horodatage Unix en millisecondes."));
            v.push_back(makeBuiltinSym("date_heure", dic, 0, 0, "Date et heure locales actuelles."));
            v.push_back(makeBuiltinSym("executer", dic, 1, 1, "Exécute une commande système et renvoie {code, sortie}."));
            v.push_back(makeBuiltinSym("infos_materiel", dic, 0, 0, "Informations matérielles (coeurs_cpu, memoire_totale_mo, memoire_libre_mo)."));
            v.push_back(makeBuiltinSym("utilisateur", str, 0, 0, "Nom de l'utilisateur courant du système."));
            v.push_back(makeBuiltinSym("repertoires", dic, 0, 0, "Répertoires système (accueil, bureau, documents, temporaire, donnees)."));
            v.push_back(makeBuiltinSym("pid", i64, 0, 0, "Identifiant du processus courant."));
            v.push_back(makeBuiltinSym("permissions", dic, 1, 1, "Permissions d'un fichier ou dossier (lecture, ecriture, execution)."));
            v.push_back(makeBuiltinSym("definir_permissions", bln, 2, 2, "Modifie les permissions (lecture_seule ou masque)."));
            v.push_back(makeBuiltinSym("stats_memoire", dic, 0, 0, "Statistiques mémoire ARC en temps réel {allocations, liberations, objets_actifs, pic_objets}."));
            v.push_back(makeBuiltinSym("collecter_cycles", i64, 0, 0, "Exécute le collecteur de cycles ARC et renvoie le nombre d'objets cycliques libérés."));
        }
        // reseau
        {
            auto& v = m["reseau"];
            v.push_back(makeBuiltinSym("get", dic, 1, 8, "Effectue une requête HTTP/HTTPS GET (options: entetes, params, timeout_ms, retries, cookies)."));
            v.push_back(makeBuiltinSym("post", dic, 1, 8, "Effectue une requête HTTP/HTTPS POST (corps, json, formulaire, multipart, entetes, timeout_ms, retries)."));
            v.push_back(makeBuiltinSym("put", dic, 1, 8, "Effectue une requête HTTP/HTTPS PUT."));
            v.push_back(makeBuiltinSym("patch", dic, 1, 8, "Effectue une requête HTTP/HTTPS PATCH."));
            v.push_back(makeBuiltinSym("supprimer", dic, 1, 8, "Effectue une requête HTTP/HTTPS DELETE."));
            v.push_back(makeBuiltinSym("head", dic, 1, 8, "Effectue une requête HTTP/HTTPS HEAD."));
            v.push_back(makeBuiltinSym("options", dic, 1, 8, "Effectue une requête HTTP/HTTPS OPTIONS."));
            v.push_back(makeBuiltinSym("requete", dic, 2, 8, "Effectue une requête HTTP/HTTPS personnalisée."));
            v.push_back(makeBuiltinSym("get_async", any, 1, 8, "Effectue une requête HTTP/HTTPS GET asynchrone (renvoie une tâche)."));
            v.push_back(makeBuiltinSym("post_async", any, 1, 8, "Effectue une requête HTTP/HTTPS POST asynchrone (renvoie une tâche)."));
            v.push_back(makeBuiltinSym("telecharger", dic, 2, 6, "Télécharge un fichier depuis une URL HTTP/HTTPS."));
            v.push_back(makeBuiltinSym("ws_connecter", any, 1, 4, "Ouvre une connexion WebSocket (ws://) RFC 6455 avec reconnexion optionnelle."));
            v.push_back(makeBuiltinSym("ws_envoyer", bln, 2, 2, "Envoie un message texte sur un WebSocket."));
            v.push_back(makeBuiltinSym("ws_recevoir", str, 1, 2, "Reçoit le prochain message texte d'un WebSocket."));
            v.push_back(makeBuiltinSym("ws_fermer", nul, 1, 1, "Ferme proprement une connexion WebSocket."));
            v.push_back(makeBuiltinSym("tcp_connecter", any, 2, 3, "Ouvre un socket client TCP natif (hote, port, [timeout_ms])."));
            v.push_back(makeBuiltinSym("tcp_ecouter", any, 1, 2, "Ouvre un serveur TCP natif sur un port."));
            v.push_back(makeBuiltinSym("udp_creer", any, 0, 1, "Crée un socket UDP natif (port optionnel)."));
            v.push_back(makeBuiltinSym("resoudre_dns", lst, 1, 1, "Résout un nom de domaine en adresses IP."));
            v.push_back(makeBuiltinSym("creer_serveur_http", any, 0, 1, "Crée un serveur HTTP sur un port."));
            v.push_back(makeBuiltinSym("port_serveur", i64, 1, 1, "Renvoie le port d'écoute du serveur."));
            v.push_back(makeBuiltinSym("servir_une_requete", bln, 2, 2, "Traite une requête HTTP entrante."));
            v.push_back(makeBuiltinSym("fermer_serveur", nul, 1, 1, "Ferme le serveur HTTP."));
            v.push_back(makeBuiltinSym("ecouter_http", i64, 2, 3, "Démarre un serveur HTTP (port, gestionnaire, [max])."));
        }
        // json
        {
            auto& v = m["json"];
            v.push_back(makeBuiltinSym("analyser", any, 1, 1, "Analyse une chaîne JSON en valeurs HEXAL."));
            v.push_back(makeBuiltinSym("serialiser", str, 1, 2, "Sérialise une valeur HEXAL en JSON."));
            v.push_back(makeBuiltinSym("lire_fichier", any, 1, 1, "Lit et analyse un fichier JSON."));
            v.push_back(makeBuiltinSym("ecrire_fichier", bln, 2, 3, "Sérialise et écrit une valeur dans un fichier JSON."));
        }
        // regex
        {
            auto& v = m["regex"];
            v.push_back(makeBuiltinSym("correspond", bln, 2, 2, "Vérifie si toute la chaîne correspond au motif."));
            v.push_back(makeBuiltinSym("chercher", makeOptionnelType(str), 2, 2, "Cherche la première occurrence."));
            v.push_back(makeBuiltinSym("trouver_tout", lst, 2, 2, "Trouve toutes les occurrences."));
            v.push_back(makeBuiltinSym("groupes", lst, 2, 2, "Extrait les groupes capturés."));
            v.push_back(makeBuiltinSym("remplacer", str, 3, 3, "Remplace selon une expression régulière."));
            v.push_back(makeBuiltinSym("decouper", lst, 2, 2, "Découpe selon une expression régulière."));
        }
        // crypto
        {
            auto& v = m["crypto"];
            v.push_back(makeBuiltinSym("sha256", str, 1, 1, "Empreinte SHA-256 hexadécimale."));
            v.push_back(makeBuiltinSym("sha512", str, 1, 1, "Empreinte SHA-512 hexadécimale."));
            v.push_back(makeBuiltinSym("hmac_sha256", str, 2, 2, "Code d'authentification HMAC-SHA256."));
            v.push_back(makeBuiltinSym("jeton_aleatoire", str, 0, 1, "Jeton cryptographique aléatoire (hex)."));
            v.push_back(makeBuiltinSym("uuid4", str, 0, 0, "Génère un identifiant UUID v4 sécurisé."));
            v.push_back(makeBuiltinSym("base64_encoder", str, 1, 1, "Encode en Base64."));
            v.push_back(makeBuiltinSym("base64_decoder", str, 1, 1, "Décode depuis Base64."));
            v.push_back(makeBuiltinSym("hex_encoder", str, 1, 1, "Encode en hexadécimal."));
            v.push_back(makeBuiltinSym("hex_decoder", str, 1, 1, "Décode depuis l'hexadécimal."));
            v.push_back(makeBuiltinSym("comparer_constant", bln, 2, 2, "Comparaison en temps constant."));
        }
        // journal
        {
            auto& v = m["journal"];
            v.push_back(makeBuiltinSym("configurer", nul, 1, 2, "Configure niveau et fichier de journalisation."));
            v.push_back(makeBuiltinSym("deboguer", nul, 1, 32, "Journalise au niveau DEBOGUER."));
            v.push_back(makeBuiltinSym("info", nul, 1, 32, "Journalise au niveau INFO."));
            v.push_back(makeBuiltinSym("avertir", nul, 1, 32, "Journalise au niveau AVERTIR."));
            v.push_back(makeBuiltinSym("erreur", nul, 1, 32, "Journalise au niveau ERREUR."));
            v.push_back(makeBuiltinSym("critique", nul, 1, 32, "Journalise au niveau CRITIQUE."));
        }
        // compression
        {
            auto& v = m["compression"];
            v.push_back(makeBuiltinSym("compresser", str, 1, 1, "Compresse des données (LZ77 + CRC32)."));
            v.push_back(makeBuiltinSym("decompresser", str, 1, 1, "Décompresse et vérifie l'intégrité CRC32."));
            v.push_back(makeBuiltinSym("crc32", i64, 1, 1, "Calcule la somme de contrôle CRC32."));
            v.push_back(makeBuiltinSym("compresser_fichier", i64, 2, 2, "Compresse un fichier vers un autre."));
            v.push_back(makeBuiltinSym("decompresser_fichier", i64, 2, 2, "Décompresse un fichier."));
        }
        // tests
        {
            auto& v = m["tests"];
            v.push_back(makeBuiltinSym("affirmer", bln, 1, 2, "Vérifie qu'une condition est vraie."));
            v.push_back(makeBuiltinSym("affirmer_egal", bln, 2, 3, "Vérifie l'égalité de deux valeurs."));
            v.push_back(makeBuiltinSym("affirmer_different", bln, 2, 3, "Vérifie la différence de deux valeurs."));
            v.push_back(makeBuiltinSym("affirmer_erreur", bln, 1, 2, "Vérifie qu'une fonction lève une erreur."));
        }
        // concurrence
        {
            auto& v = m["concurrence"];
            v.push_back(makeBuiltinSym("lancer", any, 1, 32, "Lance une fonction dans un fil d'exécution natif."));
            v.push_back(makeBuiltinSym("attendre", any, 1, 1, "Attend la fin d'une tâche et renvoie son résultat."));
            v.push_back(makeBuiltinSym("attendre_tout", lst, 1, 1, "Attend une liste de tâches."));
            v.push_back(makeBuiltinSym("creer_verrou", any, 0, 0, "Crée un mutex natif."));
            v.push_back(makeBuiltinSym("verrouiller", nul, 1, 1, "Acquiert un verrou."));
            v.push_back(makeBuiltinSym("deverrouiller", nul, 1, 1, "Libère un verrou."));
            v.push_back(makeBuiltinSym("creer_canal", any, 0, 1, "Crée un canal thread-safe de messages (capacité optionnelle : 0 = illimité, >0 = borné)."));
            v.push_back(makeBuiltinSym("envoyer", nul, 2, 2, "Envoie une valeur dans un canal."));
            v.push_back(makeBuiltinSym("recevoir", any, 1, 1, "Reçoit la prochaine valeur d'un canal."));
            v.push_back(makeBuiltinSym("recevoir_delai", any, 2, 2, "Reçoit une valeur d'un canal avec un délai maximal en ms (renvoie Option)."));
            v.push_back(makeBuiltinSym("fermer_canal", nul, 1, 1, "Ferme un canal et débloque les lecteurs en attente."));
            v.push_back(makeBuiltinSym("est_canal_ferme", bln, 1, 1, "Indique si un canal est fermé."));
            v.push_back(makeBuiltinSym("attendre_delai", any, 2, 2, "Attend une tâche avec un délai maximal en millisecondes."));
            v.push_back(makeBuiltinSym("avec_delai", makeResultatType(), 2, 2, "Exécute ou attend une tâche avec délai max (ms) et renvoie Resultat<T, texte>."));
            v.push_back(makeBuiltinSym("selectionner", dic, 1, 2, "Attend la première tâche terminée parmi une liste et renvoie {indice, valeur}."));
            v.push_back(makeBuiltinSym("jeton_annulation", any, 0, 0, "Crée un jeton d'annulation coopérative partagé entre tâches."));
            v.push_back(makeBuiltinSym("tache_courante_annulee", bln, 0, 0, "Indique si la tâche asynchrone courante a reçu une demande d'annulation."));
            v.push_back(makeBuiltinSym("ordonnanceur_infos", dic, 0, 0, "Statistiques de l'ordonnanceur asynchrone {taches_lancees, taches_actives, taches_terminees, taches_annulees}."));
            v.push_back(makeBuiltinSym("annuler", bln, 1, 1, "Demande l'annulation d'une tâche."));
            v.push_back(makeBuiltinSym("est_annulee", bln, 1, 1, "Indique si une tâche a été annulée."));
            v.push_back(makeBuiltinSym("est_terminee", bln, 1, 1, "Indique si une tâche est terminée."));
            v.push_back(makeBuiltinSym("pool_lancer", lst, 2, 3, "Exécute une fonction sur une liste d'éléments via un pool de threads."));
        }
        // interface (Qt 6 Widgets + Qt Quick/QML)
        {
            auto& v = m["interface"];
            v.push_back(makeBuiltinSym("version_qt", str, 0, 0, "Version du moteur Qt 6 chargé."));
            v.push_back(makeBuiltinSym("creer_fenetre", any, 0, 16, "Crée une fenêtre native Qt 6 (titre, largeur, hauteur, theme, icone)."));
            v.push_back(makeBuiltinSym("creer_fenetre_secondaire", any, 0, 16, "Crée une fenêtre secondaire ou modale Qt 6."));
            v.push_back(makeBuiltinSym("lancer", i64, 0, 0, "Démarre la boucle d'événements graphique Qt 6."));
            v.push_back(makeBuiltinSym("quitter", nul, 0, 1, "Ferme proprement l'application graphique."));
            v.push_back(makeBuiltinSym("traiter_evenements", nul, 0, 0, "Traite les événements Qt en attente."));
            v.push_back(makeBuiltinSym("executer_sur_ui", nul, 1, 1, "Exécute un callback en toute sécurité sur le thread graphique principal Qt."));
            v.push_back(makeBuiltinSym("minuteur", any, 2, 3, "Crée un minuteur périodique Qt (ms, fonction, [unique])."));
            v.push_back(makeBuiltinSym("differe", nul, 2, 2, "Planifie un callback sur le thread UI après un délai en ms."));
            v.push_back(makeBuiltinSym("definir_theme", nul, 1, 1, "Applique un thème global ('sombre', 'clair' ou dictionnaire de jetons de design)."));
            v.push_back(makeBuiltinSym("definir_style", nul, 1, 1, "Applique une feuille de style QSS globale."));
            v.push_back(makeBuiltinSym("surveiller_style", bln, 1, 1, "Charge et recharge automatiquement à chaud une feuille de style QSS lors de ses modifications."));
            v.push_back(makeBuiltinSym("texte", any, 0, 8, "Crée un label texte (QLabel)."));
            v.push_back(makeBuiltinSym("bouton", any, 0, 8, "Crée un bouton interactif (QPushButton)."));
            v.push_back(makeBuiltinSym("champ_texte", any, 0, 8, "Crée un champ de saisie ligne (QLineEdit)."));
            v.push_back(makeBuiltinSym("zone_texte", any, 0, 8, "Crée une zone d'édition multiligne (QPlainTextEdit)."));
            v.push_back(makeBuiltinSym("case_a_cocher", any, 0, 8, "Crée une case à cocher (QCheckBox)."));
            v.push_back(makeBuiltinSym("bouton_radio", any, 0, 8, "Crée un bouton radio (QRadioButton)."));
            v.push_back(makeBuiltinSym("liste_deroulante", any, 0, 8, "Crée une liste déroulante (QComboBox)."));
            v.push_back(makeBuiltinSym("onglets", any, 0, 8, "Crée un conteneur à onglets (QTabWidget)."));
            v.push_back(makeBuiltinSym("barre_outils", any, 0, 8, "Crée une barre d'outils (QToolBar)."));
            v.push_back(makeBuiltinSym("barre_menus", any, 0, 8, "Crée ou récupère la barre de menus d'une fenêtre (QMenuBar)."));
            v.push_back(makeBuiltinSym("menu", any, 0, 8, "Crée un menu (QMenu)."));
            v.push_back(makeBuiltinSym("tableau", any, 0, 8, "Crée un tableau de données (QTableWidget)."));
            v.push_back(makeBuiltinSym("liste", any, 0, 8, "Crée une liste sélectionnable (QListWidget)."));
            v.push_back(makeBuiltinSym("arborescence", any, 0, 8, "Crée une vue arborescente (QTreeWidget)."));
            v.push_back(makeBuiltinSym("image", any, 0, 8, "Crée un composant image / SVG (QLabel + QPixmap)."));
            v.push_back(makeBuiltinSym("separateur", any, 0, 4, "Crée un séparateur horizontal ou vertical."));
            v.push_back(makeBuiltinSym("barre_progression", any, 0, 8, "Crée une barre de progression (QProgressBar)."));
            v.push_back(makeBuiltinSym("slider", any, 0, 8, "Crée un curseur glissant (QSlider)."));
            v.push_back(makeBuiltinSym("curseur", any, 0, 8, "Alias de slider() (QSlider)."));
            v.push_back(makeBuiltinSym("selecteur_date", any, 0, 8, "Crée un sélecteur de date (QDateEdit)."));
            v.push_back(makeBuiltinSym("compteur", any, 0, 8, "Crée un sélecteur numérique (QSpinBox)."));
            v.push_back(makeBuiltinSym("colonne", any, 0, 8, "Crée un conteneur en layout vertical (QVBoxLayout)."));
            v.push_back(makeBuiltinSym("layout_vertical", any, 0, 8, "Alias de colonne() (QVBoxLayout)."));
            v.push_back(makeBuiltinSym("ligne", any, 0, 8, "Crée un conteneur en layout horizontal (QHBoxLayout)."));
            v.push_back(makeBuiltinSym("layout_horizontal", any, 0, 8, "Alias de ligne() (QHBoxLayout)."));
            v.push_back(makeBuiltinSym("grille", any, 0, 8, "Crée un conteneur en layout grille (QGridLayout)."));
            v.push_back(makeBuiltinSym("layout_grille", any, 0, 8, "Alias de grille() (QGridLayout)."));
            v.push_back(makeBuiltinSym("conteneur", any, 0, 8, "Crée un panneau conteneur stylisable (QFrame)."));
            v.push_back(makeBuiltinSym("panneau", any, 0, 8, "Alias de conteneur() (QFrame)."));
            v.push_back(makeBuiltinSym("carte", any, 0, 8, "Crée une carte stylisée avec coins arrondis et bordure."));
            v.push_back(makeBuiltinSym("zone_defilement", any, 0, 8, "Crée une zone de défilement (QScrollArea)."));
            v.push_back(makeBuiltinSym("pile_vues", any, 0, 8, "Crée un gestionnaire de pages empilées (QStackedWidget)."));
            v.push_back(makeBuiltinSym("separateur_redimensionnable", any, 0, 8, "Crée un panneau séparé redimensionnable (QSplitter)."));
            v.push_back(makeBuiltinSym("dialogue_info", nul, 2, 4, "Affiche une boîte de dialogue d'information."));
            v.push_back(makeBuiltinSym("dialogue_avertissement", nul, 2, 4, "Affiche une boîte de dialogue d'avertissement."));
            v.push_back(makeBuiltinSym("dialogue_erreur", nul, 2, 4, "Affiche une boîte de dialogue d'erreur."));
            v.push_back(makeBuiltinSym("dialogue_confirmation", bln, 2, 4, "Affiche une boîte de confirmation Oui/Non."));
            v.push_back(makeBuiltinSym("dialogue_fichier_ouvrir", str, 0, 4, "Ouvre un sélecteur de fichier natif."));
            v.push_back(makeBuiltinSym("dialogue_fichier_enregistrer", str, 0, 4, "Ouvre un dialogue de sauvegarde natif."));
            v.push_back(makeBuiltinSym("dialogue_dossier", str, 0, 4, "Ouvre un sélecteur de dossier natif."));
            v.push_back(makeBuiltinSym("dialogue_texte", str, 1, 4, "Demande une saisie texte à l'utilisateur."));
            v.push_back(makeBuiltinSym("animer_sequence", any, 1, 4, "Exécute une liste d'animations en séquence."));
            v.push_back(makeBuiltinSym("animer_parallele", any, 1, 4, "Exécute une liste d'animations en parallèle."));
            v.push_back(makeBuiltinSym("creer_vue_qml", any, 1, 8, "Crée une fenêtre Qt Quick / QML interactive liée à HEXAL."));
            v.push_back(makeBuiltinSym("widget_qml", any, 1, 8, "Crée un composant QQuickWidget embarquable dans une fenêtre Qt Widgets."));
            v.push_back(makeBuiltinSym("viewport_3d", any, 1, 4, "Intègre une scène 3D (graphique3d) directement dans un layout Qt 6 (colonne, ligne, grille, séparateur, onglets)."));
        }
        // fenetres
        {
            auto& v = m["fenetres"];
            v.push_back(makeBuiltinSym("minimiser", nul, 1, 1, "Minimise une fenêtre."));
            v.push_back(makeBuiltinSym("maximiser", nul, 1, 1, "Maximise une fenêtre."));
            v.push_back(makeBuiltinSym("restaurer", nul, 1, 1, "Restaure la taille normale d'une fenêtre."));
            v.push_back(makeBuiltinSym("plein_ecran", nul, 1, 1, "Passe une fenêtre en plein écran."));
            v.push_back(makeBuiltinSym("normal", nul, 1, 1, "Quitte le mode plein écran ou maximisé."));
            v.push_back(makeBuiltinSym("definir_opacite", nul, 2, 2, "Définit la transparence de la fenêtre (0.0 à 1.0)."));
            v.push_back(makeBuiltinSym("definir_titre", nul, 2, 2, "Modifie le titre d'une fenêtre."));
            v.push_back(makeBuiltinSym("definir_icone", bln, 2, 2, "Définit l'icône d'une fenêtre depuis un fichier image."));
            v.push_back(makeBuiltinSym("definir_sans_bordure", nul, 2, 2, "Active ou désactive la barre de titre native."));
            v.push_back(makeBuiltinSym("centrer", nul, 1, 1, "Centre la fenêtre sur l'écran principal."));
            v.push_back(makeBuiltinSym("focus", nul, 1, 1, "Active et met au premier plan une fenêtre."));
            v.push_back(makeBuiltinSym("taille_ecran", dic, 0, 0, "Dimensions et DPI de l'écran principal."));
            v.push_back(makeBuiltinSym("liste_ecrans", lst, 0, 0, "Liste des écrans disponibles et leurs résolutions."));
        }
        // notifications
        {
            auto& v = m["notifications"];
            v.push_back(makeBuiltinSym("envoyer", bln, 2, 4, "Affiche une notification système native (titre, message, [icone], [duree_ms])."));
            v.push_back(makeBuiltinSym("est_disponible", bln, 0, 0, "Vérifie si la zone de notification système est disponible."));
        }
        // presse_papiers
        {
            auto& v = m["presse_papiers"];
            v.push_back(makeBuiltinSym("copier", bln, 1, 1, "Copie un texte dans le presse-papiers système."));
            v.push_back(makeBuiltinSym("lire", str, 0, 0, "Lit le texte actuel du presse-papiers système."));
            v.push_back(makeBuiltinSym("vider", bln, 0, 0, "Vide le presse-papiers."));
            v.push_back(makeBuiltinSym("contient_texte", bln, 0, 0, "Vérifie si le presse-papiers contient du texte."));
            v.push_back(makeBuiltinSym("copier_image", bln, 1, 1, "Copie une image (chemin ou objet image) dans le presse-papiers."));
        }
        // audio
        {
            auto& v = m["audio"];
            v.push_back(makeBuiltinSym("bip", bln, 0, 2, "Émet un signal sonore (fréquence Hz, durée ms)."));
            v.push_back(makeBuiltinSym("jouer_son", bln, 1, 2, "Joue un fichier audio WAV/MP3."));
            v.push_back(makeBuiltinSym("creer_lecteur", any, 0, 2, "Crée un lecteur multimédia Qt (QMediaPlayer)."));
        }
        // images
        {
            auto& v = m["images"];
            v.push_back(makeBuiltinSym("creer", any, 2, 3, "Crée une image RGBA en mémoire (largeur, hauteur, [couleur])."));
            v.push_back(makeBuiltinSym("charger", any, 1, 1, "Charge une image (PNG, JPG, BMP, WebP, SVG)."));
            v.push_back(makeBuiltinSym("sauvegarder", bln, 2, 3, "Sauvegarde une image vers un fichier."));
            v.push_back(makeBuiltinSym("largeur", i64, 1, 1, "Largeur d'une image en pixels."));
            v.push_back(makeBuiltinSym("hauteur", i64, 1, 1, "Hauteur d'une image en pixels."));
            v.push_back(makeBuiltinSym("redimensionner", any, 3, 4, "Redimensionne une image."));
            v.push_back(makeBuiltinSym("rogner", any, 5, 5, "Rogne une région (x, y, largeur, hauteur)."));
            v.push_back(makeBuiltinSym("pivoter", any, 2, 2, "Fait pivoter une image (angle en degrés)."));
            v.push_back(makeBuiltinSym("niveaux_gris", any, 1, 1, "Convertit une image en niveaux de gris."));
            v.push_back(makeBuiltinSym("inverser_couleurs", any, 1, 1, "Inverse les couleurs d'une image."));
        }
        // graphique
        {
            auto& v = m["graphique"];
            v.push_back(makeBuiltinSym("creer_canvas", any, 0, 4, "Crée un canvas de dessin 2D Qt (QPainter) intégrable dans une fenêtre."));
            v.push_back(makeBuiltinSym("graphique_barres", any, 1, 8, "Crée un widget graphique en barres (donnees, titre, couleur)."));
            v.push_back(makeBuiltinSym("graphique_ligne", any, 1, 8, "Crée un widget graphique en courbe (donnees, titre, couleur)."));
            v.push_back(makeBuiltinSym("graphique_camembert", any, 1, 8, "Crée un widget graphique circulaire (donnees, titre)."));
        }
        // base_de_donnees
        {
            auto& v = m["base_de_donnees"];
            v.push_back(makeBuiltinSym("ouvrir", any, 0, 1, "Ouvre une base de données SQLite (chemin ou ':memory:')."));
            v.push_back(makeBuiltinSym("pilotes", lst, 0, 0, "Liste les pilotes SQL disponibles (QSQLITE, etc.)."));
        }
        // temps
        {
            auto& v = m["temps"];
            v.push_back(makeBuiltinSym("maintenant", str, 0, 0, "Date et heure locales actuelles au format ISO-8601."));
            v.push_back(makeBuiltinSym("utc", dic, 0, 0, "Date et heure UTC actuelles {annee, mois, jour, heure, minute, seconde, iso}."));
            v.push_back(makeBuiltinSym("composants", dic, 0, 1, "Décompose un horodatage (ou l'instant courant) en {annee, mois, jour, heure, minute, seconde}."));
            v.push_back(makeBuiltinSym("horodatage", flt, 0, 0, "Horodatage Unix en secondes."));
            v.push_back(makeBuiltinSym("horodatage_ms", i64, 0, 0, "Horodatage Unix en millisecondes."));
            v.push_back(makeBuiltinSym("monotone_ms", i64, 0, 0, "Horloge monotone haute précision en millisecondes."));
            v.push_back(makeBuiltinSym("formater", str, 1, 2, "Formate une date selon un motif strftime (ex: '%Y-%m-%d %H:%M:%S')."));
            v.push_back(makeBuiltinSym("ajouter_jours", flt, 2, 2, "Ajoute N jours à un horodatage Unix en secondes."));
            v.push_back(makeBuiltinSym("difference_secondes", flt, 2, 2, "Calcule la différence en secondes entre deux horodatages."));
            v.push_back(makeBuiltinSym("dormir", nul, 1, 1, "Met en pause le thread courant pendant N millisecondes."));
            v.push_back(makeBuiltinSym("chronometre", any, 0, 0, "Crée un chronomètre haute résolution."));
        }
        // processus
        {
            auto& v = m["processus"];
            v.push_back(makeBuiltinSym("executer", dic, 1, 3, "Exécute une commande via le shell système et renvoie {code, sortie}."));
            v.push_back(makeBuiltinSym("executer_args", dic, 1, 6, "Exécute un programme directement sans shell avec arguments séparés (executable, args, [options|dossier|env|timeout_ms|jeton]) -> {code, sortie, erreur, succes, expire, annule}."));
            v.push_back(makeBuiltinSym("lancer", any, 1, 3, "Démarre un processus fils en arrière-plan."));
            v.push_back(makeBuiltinSym("pid_courant", i64, 0, 0, "PID du processus courant."));
            v.push_back(makeBuiltinSym("terminer", bln, 1, 1, "Termine un processus par son PID."));
        }
        // ffi
        {
            auto& v = m["ffi"];
            v.push_back(makeBuiltinSym("charger", any, 1, 1, "Charge dynamiquement une bibliothèque native (.dll/.so/.dylib)."));
            v.push_back(makeBuiltinSym("charger_extension", any, 1, 2, "Charge un module d'extension natif HEXAL conforme à HxHostAPI."));
            v.push_back(makeBuiltinSym("version_abi", i64, 0, 0, "Renvoie la version de l'ABI d'extensions natives HEXAL."));
        }
        // serveur (API REST : routes, middlewares, paramètres dynamiques, JSON)
        {
            auto& v = m["serveur"];
            v.push_back(makeBuiltinSym("creer", any, 0, 2, "Crée une application serveur HTTP/REST avec routage et middlewares."));
            v.push_back(makeBuiltinSym("reponse_json", dic, 1, 3, "Construit une réponse HTTP JSON {statut, entetes, corps}."));
            v.push_back(makeBuiltinSym("reponse_texte", dic, 1, 3, "Construit une réponse HTTP texte brut."));
            v.push_back(makeBuiltinSym("reponse_erreur", dic, 1, 2, "Construit une réponse d'erreur JSON standardisée."));
        }
        // auth (JWT HS256, OAuth 2.0, PKCE S256, gestion sécurisée des secrets)
        {
            auto& v = m["auth"];
            v.push_back(makeBuiltinSym("jwt_creer", str, 2, 4, "Signe un jeton JWT (RFC 7519 HS256) avec charge utile et secret."));
            v.push_back(makeBuiltinSym("jwt_verifier", dic, 2, 2, "Vérifie la signature HS256 et l'expiration d'un JWT ; renvoie {valide, charge, erreur}."));
            v.push_back(makeBuiltinSym("jwt_decoder", dic, 1, 1, "Décode l'en-tête et la charge utile d'un JWT sans vérifier la signature."));
            v.push_back(makeBuiltinSym("pkce_generer", dic, 0, 0, "Génère une paire PKCE OAuth 2.0 S256 {verifieur, defi, methode}."));
            v.push_back(makeBuiltinSym("oauth2_url_autorisation", str, 3, 6, "Construit une URL d'autorisation OAuth 2.0 / OpenID Connect."));
            v.push_back(makeBuiltinSym("secret_env", str, 1, 2, "Lit un secret depuis une variable d'environnement sans le stocker en clair."));
            v.push_back(makeBuiltinSym("masquer_secret", str, 1, 1, "Masque un secret pour une journalisation sûre."));
        }
        // xml (analyseur et sérialiseur XML natif)
        {
            auto& v = m["xml"];
            v.push_back(makeBuiltinSym("analyser", dic, 1, 1, "Analyse un document XML en arbre {balise, attributs, texte, enfants}."));
            v.push_back(makeBuiltinSym("serialiser", str, 1, 2, "Sérialise un noeud XML en chaîne XML bien formée."));
            v.push_back(makeBuiltinSym("chercher", any, 2, 2, "Trouve le premier descendant XML correspondant à une balise."));
            v.push_back(makeBuiltinSym("chercher_tout", lst, 2, 2, "Trouve tous les descendants XML correspondant à une balise."));
        }
        // ia (clients API IA multi-fournisseurs, SSE, schémas outils, connecteur MCP)
        {
            auto& v = m["ia"];
            v.push_back(makeBuiltinSym("message", dic, 2, 2, "Construit un message IA {role, contenu}."));
            v.push_back(makeBuiltinSym("conversation", any, 0, 1, "Crée une conversation IA structurée avec prompt système."));
            v.push_back(makeBuiltinSym("outil", dic, 2, 3, "Déclare un schéma d'outil JSON Schema pour appels de fonctions IA."));
            v.push_back(makeBuiltinSym("construire_requete_openai", dic, 2, 5, "Construit le payload JSON compatible OpenAI Chat Completions."));
            v.push_back(makeBuiltinSym("construire_requete_gemini", dic, 2, 4, "Construit le payload JSON compatible Google Gemini GenerateContent."));
            v.push_back(makeBuiltinSym("construire_requete_anthropic", dic, 2, 5, "Construit le payload JSON compatible Anthropic Messages."));
            v.push_back(makeBuiltinSym("appeler_openai", dic, 2, 5, "Appelle une API compatible OpenAI (clé lue depuis OPENAI_API_KEY ou option)."));
            v.push_back(makeBuiltinSym("appeler_gemini", dic, 2, 5, "Appelle l'API Google Gemini (clé lue depuis GEMINI_API_KEY ou option)."));
            v.push_back(makeBuiltinSym("appeler_ollama", dic, 2, 5, "Appelle une instance locale Ollama (/api/chat)."));
            v.push_back(makeBuiltinSym("analyser_flux_sse", lst, 1, 1, "Analyse un flux Server-Sent Events (SSE) en liste d'événements/morceaux."));
            v.push_back(makeBuiltinSym("mcp_appeler", dic, 2, 4, "Invoque un outil sur un serveur MCP stdio local (ex: hexal mcp)."));
        }
        // graphique3d (moteur 3D modulaire optionnel hexal_3d.dll : OpenGL 3.3 / Qt6 + OBJ/GLTF/GLB)
        {
            auto& v = m["graphique3d"];
            v.push_back(makeBuiltinSym("version_moteur", str, 0, 0, "Renvoie les informations du moteur graphique 3D (OpenGL/Qt6)."));
            v.push_back(makeBuiltinSym("creer_scene", any, 0, 6, "Crée une scène 3D interactive (titre, largeur, hauteur, fond)."));
            v.push_back(makeBuiltinSym("creer_scene_reference", any, 0, 4, "Crée une scène 3D de référence prête à l'emploi (fond identifiable, cube texturé, sol, lumière, grille, axes XYZ, caméra)."));
            v.push_back(makeBuiltinSym("vecteur3", lst, 3, 3, "Crée un vecteur 3D [x, y, z]."));
        }
        // evenements (bus d'événements natif typé, console et graphique Qt 6)
        {
            auto& v = m["evenements"];
            v.push_back(makeBuiltinSym("creer_bus", any, 0, 0, "Crée un nouveau bus d'événements typés thread-safe."));
            v.push_back(makeBuiltinSym("bus_global", any, 0, 0, "Renvoie le bus d'événements global partagé par l'application."));
        }
        // configuration (TOML, JSON, variables d'environnement, profils, validation de schéma)
        {
            auto& v = m["configuration"];
            v.push_back(makeBuiltinSym("analyser_toml", dic, 1, 1, "Analyse un texte TOML en dictionnaire HEXAL."));
            v.push_back(makeBuiltinSym("serialiser_toml", str, 1, 1, "Sérialise un dictionnaire HEXAL au format TOML."));
            v.push_back(makeBuiltinSym("charger", dic, 1, 4, "Charge un fichier TOML/JSON avec profil (developpement/production), surcharges ENV et schéma."));
            v.push_back(makeBuiltinSym("valider", dic, 2, 2, "Valide un dictionnaire de configuration contre un schéma typé ; renvoie {valide, donnees, erreurs}."));
        }
        // serialisation (JSON, TOML, format binaire versionné HXB1 avec CRC32 et validation de schéma)
        {
            auto& v = m["serialisation"];
            v.push_back(makeBuiltinSym("vers_json", str, 1, 2, "Sérialise une valeur HEXAL en JSON (compact ou formaté)."));
            v.push_back(makeBuiltinSym("depuis_json", any, 1, 1, "Désérialise une chaîne JSON en valeur HEXAL."));
            v.push_back(makeBuiltinSym("vers_toml", str, 1, 1, "Sérialise un dictionnaire HEXAL en TOML."));
            v.push_back(makeBuiltinSym("depuis_toml", dic, 1, 1, "Analyse une chaîne TOML en dictionnaire HEXAL."));
            v.push_back(makeBuiltinSym("encoder_binaire", str, 1, 2, "Encode une valeur HEXAL au format binaire versionné HXB1 (hexadécimal + CRC32)."));
            v.push_back(makeBuiltinSym("decoder_binaire", dic, 1, 3, "Décode un flux HXB1 avec vérification de version [min, max] et CRC32 ; renvoie {version, valeur}."));
            v.push_back(makeBuiltinSym("valider_schema", dic, 2, 2, "Valide une valeur contre un schéma structuré ; renvoie {valide, erreurs}."));
        }
        return m;
    }();
    return tbl;
}

void SemanticAnalyzer::initBuiltins() {
    auto add = [&](const std::string& nom, TypePtr ret, size_t minA, size_t maxA, const std::string& doc) {
        definir(makeBuiltinSym(nom, std::move(ret), minA, maxA, doc));
    };
    auto any = makeType(TypeKind::Inconnu);
    auto nul = makeType(TypeKind::Nul);
    auto i64 = makeType(TypeKind::Entier);
    auto flt = makeType(TypeKind::Decimal);
    auto num = makeType(TypeKind::Nombre);
    auto str = makeType(TypeKind::Texte);
    auto bln = makeType(TypeKind::Booleen);
    auto lst = makeListeType();

    add("afficher", nul, 0, 64, "Affiche une ou plusieurs valeurs suivies d'un retour à la ligne.");
    add("afficher_sans_saut", nul, 0, 64, "Affiche des valeurs sans retour à la ligne.");
    add("saisir", str, 0, 1, "Lit une ligne saisie par l'utilisateur.");
    add("longueur", i64, 1, 1, "Renvoie la longueur d'un texte, d'une liste, d'un dictionnaire, d'un tuple ou d'un ensemble.");
    add("texte", str, 1, 1, "Convertit une valeur en texte.");
    add("entier", i64, 1, 1, "Convertit une valeur en entier 64 bits.");
    add("decimal", flt, 1, 1, "Convertit une valeur en nombre décimal.");
    add("nombre", num, 1, 1, "Convertit une valeur en nombre.");
    add("booleen", bln, 1, 1, "Convertit une valeur en booléen.");
    add("liste", lst, 0, 1, "Crée une liste depuis un itérable.");
    add("tuple", makeTupleType(), 0, 1, "Crée un tuple depuis un itérable.");
    add("ensemble", makeEnsembleType(), 0, 1, "Crée un ensemble depuis un itérable.");
    add("ajouter", any, 2, 2, "Ajoute un élément à une liste/ensemble ou additionne deux valeurs.");
    add("plage", makeListeType(i64), 1, 3, "Génère une suite d'entiers.");
    add("type_de", str, 1, 1, "Renvoie le nom du type à l'exécution.");
    add("est_instance", bln, 2, 2, "Vérifie si un objet est instance d'une classe.");
    add("abs", num, 1, 1, "Valeur absolue d'un nombre.");
    add("min", any, 1, 64, "Minimum de plusieurs valeurs ou d'une liste.");
    add("max", any, 1, 64, "Maximum de plusieurs valeurs ou d'une liste.");
    add("somme", num, 1, 1, "Somme des éléments d'une liste numérique.");
    add("trier", lst, 1, 2, "Renvoie une nouvelle liste triée.");
    add("inverser", any, 1, 1, "Renvoie une liste ou un texte inversé.");
    add("enumerer", lst, 1, 1, "Associe chaque élément à son indice (indice, valeur).");
    add("zipper", lst, 2, 2, "Combine deux séquences en paires.");
    add("tout", bln, 1, 1, "Vrai si tous les éléments sont vrais.");
    add("au_moins_un", bln, 1, 1, "Vrai si au moins un élément est vrai.");
    add("affirmer", nul, 1, 2, "Lève ErreurAssertion si la condition est fausse.");
    add("attendre", any, 1, 1, "Attend la fin d'une tâche asynchrone et renvoie sa valeur.");
    add("await", any, 1, 1, "Alias de attendre() : attend la fin d'une tâche asynchrone.");

    // Native Resultat<T, E> and Option<T> constructors & namespaces (HEXAL 3.1.0)
    add("Succes", makeResultatType(), 1, 1, "Construit un Resultat réussi : Succes(valeur).");
    add("Echec", makeResultatType(), 1, 1, "Construit un Resultat en échec : Echec(erreur).");
    add("Quelque", makeOptionType(), 1, 1, "Construit une Option présente : Quelque(valeur).");
    {
        SymbolEntry aucunSym;
        aucunSym.nom = "Aucun";
        aucunSym.kind = SymbolKind::Constante;
        aucunSym.type = makeOptionType(makeType(TypeKind::Inconnu));
        aucunSym.estConstante = true;
        aucunSym.minArgs = 0;
        aucunSym.maxArgs = 0;
        aucunSym.doc = "Valeur absente de type Option<T> (utilisable comme `Aucun` ou `Aucun()`).";
        definir(aucunSym);
    }
    {
        // Pre-register built-in Resultat & Option enum namespaces (user `enumeration Resultat` shadows cleanly!)
        EnumMeta resEm;
        resEm.nom = "Resultat";
        VarianteEnum vs; vs.nom = "Succes"; ParamDecl pv; pv.nom = "valeur"; vs.champs.push_back(pv);
        VarianteEnum ve; ve.nom = "Echec"; ParamDecl pe; pe.nom = "erreur"; ve.champs.push_back(pe);
        resEm.variantes["Succes"] = vs;
        resEm.variantes["Echec"] = ve;
        res_.enums["Resultat"] = resEm;
        definir({"Resultat", SymbolKind::Enumeration, makeType(TypeKind::Classe, "Resultat"), true, false, {}, "Type natif Resultat<T, E> (Succes / Echec)"});

        EnumMeta optEm;
        optEm.nom = "Option";
        VarianteEnum vq; vq.nom = "Quelque"; ParamDecl pq; pq.nom = "valeur"; vq.champs.push_back(pq);
        VarianteEnum va; va.nom = "Aucun";
        optEm.variantes["Quelque"] = vq;
        optEm.variantes["Aucun"] = va;
        res_.enums["Option"] = optEm;
        definir({"Option", SymbolKind::Enumeration, makeType(TypeKind::Classe, "Option"), true, false, {}, "Type natif Option<T> (Quelque / Aucun)"});
    }

    // Built-in error types/constructors
    const char* errNames[] = {
        "Erreur", "ErreurType", "ErreurValeur", "ErreurIndice", "ErreurCle",
        "ErreurDivisionZero", "ErreurFichier", "ErreurReseau", "ErreurSysteme",
        "ErreurFormat", "ErreurAssertion", "ErreurAttribut",
        "ErreurConfiguration", "ErreurSerialisation", "ErreurCanal", "ErreurDelai", "ErreurEtat"
    };
    for (const char* en : errNames) {
        add(en, makeType(TypeKind::Erreur, en), 0, 1, std::string("Construit une exception ") + en + ".");
    }
}

void SemanticAnalyzer::definir(const SymbolEntry& sym) {
    if (scopes_.empty()) pushScope();
    scopes_.back().vars[sym.nom] = sym;
    if (!sym.defLoc.fichier.empty()) {
        res_.symboles.push_back(sym);
    }
}

SymbolEntry* SemanticAnalyzer::chercher(const std::string& nom) {
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
        auto f = it->vars.find(nom);
        if (f != it->vars.end()) {
            f->second.estUtilise = true;
            return &f->second;
        }
    }
    return nullptr;
}

bool SemanticAnalyzer::estConversionNative(const std::string& nom) {
    return nom == "texte" || nom == "entier" || nom == "decimal" || nom == "nombre" ||
           nom == "booleen" || nom == "liste" || nom == "tuple" || nom == "ensemble";
}

SymbolEntry* SemanticAnalyzer::chercherModule(const std::string& nom) {
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
        auto vf = it->vars.find(nom);
        if (vf != it->vars.end() && vf->second.kind != SymbolKind::Module && !vf->second.defLoc.fichier.empty()) {
            // Une variable/paramètre/fonction utilisateur masque le nom du module dans cette portée
            return nullptr;
        }
        auto mf = it->modules.find(nom);
        if (mf != it->modules.end()) {
            mf->second.estUtilise = true;
            return &mf->second;
        }
    }
    return nullptr;
}

void SemanticAnalyzer::collecterChampsMoi(const std::vector<StmtPtr>& stmts, ClassMeta& cm) {
    for (const auto& st : stmts) {
        if (!st) continue;
        if (auto as = std::dynamic_pointer_cast<AssignStmt>(st)) {
            if (auto mem = std::dynamic_pointer_cast<MembreExpr>(as->cible)) {
                if (auto oid = std::dynamic_pointer_cast<IdentExpr>(mem->objet)) {
                    if (oid->nom == "moi" && !cm.champs.count(mem->membre)) {
                        SymbolEntry fe;
                        fe.nom = mem->membre;
                        fe.kind = SymbolKind::Champ;
                        fe.type = makeType(TypeKind::Inconnu);
                        fe.defLoc = as->loc;
                        fe.doc = "Attribut dynamique " + cm.nom + "." + mem->membre;
                        cm.champs[mem->membre] = fe;
                    }
                }
            }
        } else if (auto si = std::dynamic_pointer_cast<SiStmt>(st)) {
            for (const auto& br : si->branches) collecterChampsMoi(br.corps, cm);
            collecterChampsMoi(si->sinonCorps, cm);
        } else if (auto tq = std::dynamic_pointer_cast<TantQueStmt>(st)) {
            collecterChampsMoi(tq->corps, cm);
        } else if (auto rep = std::dynamic_pointer_cast<RepeterStmt>(st)) {
            collecterChampsMoi(rep->corps, cm);
        } else if (auto pd = std::dynamic_pointer_cast<PourDansStmt>(st)) {
            collecterChampsMoi(pd->corps, cm);
        } else if (auto pc = std::dynamic_pointer_cast<PourCompteurStmt>(st)) {
            collecterChampsMoi(pc->corps, cm);
        } else if (auto es = std::dynamic_pointer_cast<EssayerStmt>(st)) {
            collecterChampsMoi(es->corps, cm);
            for (const auto& a : es->attrapers) collecterChampsMoi(a.corps, cm);
            collecterChampsMoi(es->enfinCorps, cm);
        }
    }
}

std::vector<std::string> SemanticAnalyzer::nomsVisibles() const {
    std::vector<std::string> userSyms;
    std::vector<std::string> builtinSyms;
    std::unordered_set<std::string> seen;
    for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
        std::vector<std::string> scopeUser, scopeBuiltin;
        for (const auto& kv : it->vars) {
            if (!seen.insert(kv.first).second) continue;
            if (!kv.second.defLoc.fichier.empty()) scopeUser.push_back(kv.first);
            else scopeBuiltin.push_back(kv.first);
        }
        std::sort(scopeUser.begin(), scopeUser.end());
        std::sort(scopeBuiltin.begin(), scopeBuiltin.end());
        userSyms.insert(userSyms.end(), scopeUser.begin(), scopeUser.end());
        builtinSyms.insert(builtinSyms.end(), scopeBuiltin.begin(), scopeBuiltin.end());
    }
    userSyms.insert(userSyms.end(), builtinSyms.begin(), builtinSyms.end());
    return userSyms;
}

std::vector<std::string> SemanticAnalyzer::nomsTypesVisibles() const {
    std::vector<std::string> out = {
        "entier", "decimal", "nombre", "texte", "booleen",
        "liste", "dictionnaire", "tuple", "ensemble", "optionnel", "nul", "auto", "fonction",
        "Resultat", "Option"
    };
    for (const auto& kv : res_.classes) out.push_back(kv.first);
    for (const auto& kv : res_.interfaces) out.push_back(kv.first);
    for (const auto& kv : res_.enums) out.push_back(kv.first);
    for (const auto& kv : typeAliases_) out.push_back(kv.first);
    return out;
}

void SemanticAnalyzer::verifierVariablesInutiliseesScope() {
    if (scopes_.empty() || profondeurFonction_ <= 0) return;
    for (const auto& kv : scopes_.back().vars) {
        const auto& sym = kv.second;
        if ((sym.kind == SymbolKind::Variable || sym.kind == SymbolKind::Constante) &&
            !sym.estUtilise && !sym.defLoc.fichier.empty() &&
            !sym.nom.empty() && sym.nom[0] != '_') {
            Diagnostic d;
            d.severite = DiagSeverite::Avertissement;
            d.code = "W3101";
            d.message = "La variable locale « " + sym.nom + " » est déclarée mais jamais utilisée.";
            d.loc = sym.defLoc;
            d.conseil = "Supprime « " + sym.nom + " » ou renomme-la en « _" + sym.nom + " » si elle est volontairement ignorée.";
            res_.diags.ajouter(std::move(d));
        }
    }
}

void SemanticAnalyzer::ajouterErreurAvecSuggestion(const std::string& code, const std::string& msg,
                                                   const SourceLoc& loc, const std::string& mauvaisNom,
                                                   const std::vector<std::string>& candidats,
                                                   const std::string& fallbackConseil) {
    Diagnostic d;
    d.severite = DiagSeverite::Erreur;
    d.code = code;
    d.message = msg;
    d.loc = loc;
    std::string sugg = trouverMeilleureSuggestion(mauvaisNom, candidats);
    if (!sugg.empty()) {
        d.conseil = "Tu voulais peut-être utiliser « " + sugg + " ».";
        DiagFix fix;
        fix.fichier = loc.fichier;
        fix.ligne = loc.ligne;
        fix.colDebut = loc.colonne;
        fix.colFin = (loc.finLigne == loc.ligne && loc.finColonne > loc.colonne)
            ? loc.finColonne
            : (loc.colonne + static_cast<int>(mauvaisNom.size()));
        fix.remplacement = sugg;
        fix.description = "Remplacer « " + mauvaisNom + " » par « " + sugg + " »";
        fix.estSure = true;
        d.fixes.push_back(std::move(fix));
    } else if (!fallbackConseil.empty()) {
        d.conseil = fallbackConseil;
    }
    res_.diags.ajouter(std::move(d));
}

void SemanticAnalyzer::enregistrerRef(const std::string& nom, const SourceLoc& loc, const SymbolEntry& sym) {
    res_.references.push_back({nom, loc, sym.defLoc, sym.type, sym.kind, sym.doc});
}

bool SemanticAnalyzer::estSousClasse(const std::string& sub, const std::string& base) const {
    if (sub == base) return true;
    std::string cur = sub;
    int guard = 0;
    while (!cur.empty() && guard++ < 64) {
        auto it = res_.classes.find(cur);
        if (it == res_.classes.end()) break;
        if (it->second.parent == base) return true;
        for (const auto& iface : it->second.interfaces) {
            if (iface == base) return true;
        }
        cur = it->second.parent;
    }
    return false;
}

bool SemanticAnalyzer::typesCompatibles(const TypePtr& attendu, const TypePtr& obtenu) const {
    if (!attendu || !obtenu) return true;
    if (attendu->kind == TypeKind::Inconnu || obtenu->kind == TypeKind::Inconnu) return true;

    if (attendu->kind == TypeKind::Optionnel) {
        if (obtenu->kind == TypeKind::Nul) return true;
        if (obtenu->kind == TypeKind::Optionnel) return typesCompatibles(attendu->retour, obtenu->retour);
        return typesCompatibles(attendu->retour, obtenu);
    }
    if (attendu->kind == TypeKind::Nombre && obtenu->estNumerique()) return true;
    if (attendu->kind == TypeKind::Decimal && obtenu->kind == TypeKind::Entier) return true;
    if (attendu->kind == TypeKind::Entier && obtenu->kind == TypeKind::Nombre) return true;
    if (attendu->kind == TypeKind::Decimal && obtenu->kind == TypeKind::Nombre) return true;

    if (attendu->kind == TypeKind::Resultat && obtenu->kind == TypeKind::Classe && obtenu->nom == "Resultat") return true;
    if (attendu->kind == TypeKind::Option && obtenu->kind == TypeKind::Classe && obtenu->nom == "Option") return true;
    if (attendu->kind == TypeKind::Classe && attendu->nom == "Resultat" && obtenu->kind == TypeKind::Resultat) return true;
    if (attendu->kind == TypeKind::Classe && attendu->nom == "Option" && obtenu->kind == TypeKind::Option) return true;

    if (attendu->kind != obtenu->kind) return false;

    if (attendu->kind == TypeKind::Liste || attendu->kind == TypeKind::Ensemble) {
        if (!attendu->args.empty() && !obtenu->args.empty()) {
            return typesCompatibles(attendu->args[0], obtenu->args[0]);
        }
        return true;
    }
    if (attendu->kind == TypeKind::Dictionnaire) {
        if (attendu->args.size() >= 2 && obtenu->args.size() >= 2) {
            return typesCompatibles(attendu->args[0], obtenu->args[0]) &&
                   typesCompatibles(attendu->args[1], obtenu->args[1]);
        }
        return true;
    }
    if (attendu->kind == TypeKind::Resultat) {
        if (obtenu->kind == TypeKind::Classe && obtenu->nom == "Resultat") return true;
        if (obtenu->kind != TypeKind::Resultat) return false;
        if (attendu->args.size() >= 2 && obtenu->args.size() >= 2) {
            return typesCompatibles(attendu->args[0], obtenu->args[0]) &&
                   typesCompatibles(attendu->args[1], obtenu->args[1]);
        }
        return true;
    }
    if (attendu->kind == TypeKind::Option) {
        if (obtenu->kind == TypeKind::Classe && obtenu->nom == "Option") return true;
        if (obtenu->kind != TypeKind::Option) return false;
        if (!attendu->args.empty() && !obtenu->args.empty()) {
            return typesCompatibles(attendu->args[0], obtenu->args[0]);
        }
        return true;
    }
    if (attendu->kind == TypeKind::Classe) {
        if (attendu->nom == "Resultat" && obtenu->kind == TypeKind::Resultat) return true;
        if (attendu->nom == "Option" && obtenu->kind == TypeKind::Option) return true;
        return estSousClasse(obtenu->nom, attendu->nom);
    }
    if (attendu->kind == TypeKind::Erreur) {
        return attendu->nom == "Erreur" || attendu->nom == obtenu->nom;
    }
    return true;
}

TypePtr SemanticAnalyzer::resoudreType(const TypeAnnotation& ta) {
    if (ta.estVide() || ta.nom == "auto" || ta.nom == "tout") {
        auto base = makeType(TypeKind::Inconnu);
        return ta.estOptionnel ? makeOptionnelType(base) : base;
    }
    if (genericParamsActifs_.count(ta.nom)) {
        auto base = makeType(TypeKind::Inconnu, ta.nom);
        return ta.estOptionnel ? makeOptionnelType(base) : base;
    }
    auto ait = typeAliases_.find(ta.nom);
    if (ait != typeAliases_.end()) {
        return ta.estOptionnel ? makeOptionnelType(ait->second) : ait->second;
    }

    TypePtr base;
    if (ta.nom == "entier" || ta.nom == "int") base = makeType(TypeKind::Entier);
    else if (ta.nom == "decimal" || ta.nom == "flottant") base = makeType(TypeKind::Decimal);
    else if (ta.nom == "nombre") base = makeType(TypeKind::Nombre);
    else if (ta.nom == "texte" || ta.nom == "chaine") base = makeType(TypeKind::Texte);
    else if (ta.nom == "booleen" || ta.nom == "bool") base = makeType(TypeKind::Booleen);
    else if (ta.nom == "nul") base = makeType(TypeKind::Nul);
    else if (ta.nom == "fonction") base = makeType(TypeKind::Fonction);
    else if (ta.nom == "liste") {
        TypePtr elem = !ta.argsGeneriques.empty() ? resoudreType(ta.argsGeneriques[0]) : nullptr;
        base = makeListeType(elem);
    } else if (ta.nom == "dictionnaire" || ta.nom == "dico") {
        TypePtr k = ta.argsGeneriques.size() >= 1 ? resoudreType(ta.argsGeneriques[0]) : nullptr;
        TypePtr v = ta.argsGeneriques.size() >= 2 ? resoudreType(ta.argsGeneriques[1]) : nullptr;
        base = makeDicoType(k, v);
    } else if (ta.nom == "ensemble") {
        TypePtr elem = !ta.argsGeneriques.empty() ? resoudreType(ta.argsGeneriques[0]) : nullptr;
        base = makeEnsembleType(elem);
    } else if (ta.nom == "tuple") {
        std::vector<TypePtr> elems;
        for (const auto& a : ta.argsGeneriques) elems.push_back(resoudreType(a));
        base = makeTupleType(std::move(elems));
    } else if (ta.nom == "optionnel") {
        TypePtr inner = !ta.argsGeneriques.empty() ? resoudreType(ta.argsGeneriques[0]) : makeType(TypeKind::Inconnu);
        return makeOptionnelType(inner);
    } else if (ta.nom == "Resultat" && (!ta.argsGeneriques.empty() || !res_.enums.count("Resultat") || res_.enums["Resultat"].defLoc.fichier.empty())) {
        TypePtr okT = ta.argsGeneriques.size() >= 1 ? resoudreType(ta.argsGeneriques[0]) : makeType(TypeKind::Inconnu);
        TypePtr errT = ta.argsGeneriques.size() >= 2 ? resoudreType(ta.argsGeneriques[1]) : makeType(TypeKind::Inconnu);
        base = makeResultatType(okT, errT);
    } else if (ta.nom == "Option" && (!ta.argsGeneriques.empty() || !res_.enums.count("Option") || res_.enums["Option"].defLoc.fichier.empty())) {
        TypePtr inT = !ta.argsGeneriques.empty() ? resoudreType(ta.argsGeneriques[0]) : makeType(TypeKind::Inconnu);
        base = makeOptionType(inT);
    } else if (res_.classes.count(ta.nom) || res_.interfaces.count(ta.nom) || res_.enums.count(ta.nom)) {
        base = makeType(TypeKind::Classe, ta.nom);
    } else if (ta.nom.rfind("Erreur", 0) == 0) {
        base = makeType(TypeKind::Erreur, ta.nom);
    } else {
        ajouterErreurAvecSuggestion("E3001", "Type HEXAL inconnu : '" + ta.nom + "'.", ta.loc, ta.nom,
                                    nomsTypesVisibles(),
                                    "Types disponibles : entier, decimal, nombre, texte, booleen, liste, dictionnaire, tuple, ensemble, nul, auto.");
        base = makeType(TypeKind::Inconnu);
    }
    return ta.estOptionnel ? makeOptionnelType(base) : base;
}

SymbolEntry* SemanticAnalyzer::chercherChamp(const std::string& cname, const std::string& champ, std::string* ownerOut) {
    std::string cur = cname;
    int guard = 0;
    while (!cur.empty() && guard++ < 64) {
        auto it = res_.classes.find(cur);
        if (it == res_.classes.end()) break;
        auto fit = it->second.champs.find(champ);
        if (fit != it->second.champs.end()) {
            if (ownerOut) *ownerOut = cur;
            return &fit->second;
        }
        cur = it->second.parent;
    }
    return nullptr;
}

SymbolEntry* SemanticAnalyzer::chercherMethode(const std::string& cname, const std::string& meth, std::string* ownerOut) {
    std::string cur = cname;
    int guard = 0;
    while (!cur.empty() && guard++ < 64) {
        auto it = res_.classes.find(cur);
        if (it == res_.classes.end()) break;
        auto mit = it->second.methodes.find(meth);
        if (mit != it->second.methodes.end()) {
            if (ownerOut) *ownerOut = cur;
            return &mit->second;
        }
        cur = it->second.parent;
    }
    return nullptr;
}

void SemanticAnalyzer::preEnregistrerDeclarations(const std::vector<StmtPtr>& stmts) {
    // Pass 1: type aliases, interfaces, enums, classes, structs
    for (const auto& s : stmts) {
        if (auto ta = std::dynamic_pointer_cast<TypeAliasStmt>(s)) {
            typeAliases_[ta->nom] = resoudreType(ta->cible);
        } else if (auto itf = std::dynamic_pointer_cast<InterfaceStmt>(s)) {
            InterfaceMeta im;
            im.nom = itf->nom;
            im.defLoc = itf->loc;
            for (const auto& m : itf->methodes) im.methodes[m.nom] = m;
            res_.interfaces[itf->nom] = im;
            SymbolEntry sym{itf->nom, SymbolKind::Interface, makeType(TypeKind::Classe, itf->nom), true, false, itf->loc, "Interface " + itf->nom};
            definir(sym);
        } else if (auto en = std::dynamic_pointer_cast<EnumerationStmt>(s)) {
            EnumMeta em;
            em.nom = en->nom;
            em.defLoc = en->loc;
            for (const auto& v : en->variantes) em.variantes[v.nom] = v;
            res_.enums[en->nom] = em;
            SymbolEntry sym{en->nom, SymbolKind::Enumeration, makeType(TypeKind::Classe, en->nom), true, false, en->loc, "Énumération " + en->nom};
            definir(sym);
        } else if (auto cl = std::dynamic_pointer_cast<ClasseStmt>(s)) {
            ClassMeta cm;
            cm.nom = cl->nom;
            cm.parent = cl->parent;
            cm.interfaces = cl->interfaces;
            cm.estStructure = false;
            cm.defLoc = cl->loc;
            res_.classes[cl->nom] = cm;
            SymbolEntry sym;
            sym.nom = cl->nom;
            sym.kind = SymbolKind::Classe;
            sym.type = makeType(TypeKind::Classe, cl->nom);
            sym.defLoc = cl->loc;
            sym.doc = "Classe " + cl->nom;
            if (cl->constructeur) {
                sym.maxArgs = cl->constructeur->params.size();
                sym.minArgs = 0;
                for (const auto& p : cl->constructeur->params) {
                    sym.paramNoms.push_back(p.nom);
                    if (!p.defaut) ++sym.minArgs;
                }
            } else {
                sym.minArgs = 0;
                sym.maxArgs = 64;
            }
            definir(sym);
        } else if (auto st = std::dynamic_pointer_cast<StructureStmt>(s)) {
            ClassMeta cm;
            cm.nom = st->nom;
            cm.estStructure = true;
            cm.defLoc = st->loc;
            res_.classes[st->nom] = cm;
            SymbolEntry sym;
            sym.nom = st->nom;
            sym.kind = SymbolKind::Structure;
            sym.type = makeType(TypeKind::Classe, st->nom);
            sym.defLoc = st->loc;
            sym.doc = "Structure " + st->nom;
            sym.maxArgs = st->champs.size();
            sym.minArgs = 0;
            for (const auto& ch : st->champs) {
                sym.paramNoms.push_back(ch.nom);
                if (!ch.defaut) ++sym.minArgs;
            }
            definir(sym);
        }
    }

    // Pass 2: populate class/struct fields & methods, and top-level functions (for mutual recursion)
    for (const auto& s : stmts) {
        if (auto cl = std::dynamic_pointer_cast<ClasseStmt>(s)) {
            auto savedGens = genericParamsActifs_;
            for (const auto& g : cl->paramsGeneriques) genericParamsActifs_.insert(g);
            auto& cm = res_.classes[cl->nom];
            for (const auto& ch : cl->champs) {
                SymbolEntry fe;
                fe.nom = ch.nom;
                fe.kind = SymbolKind::Champ;
                fe.type = resoudreType(ch.type);
                fe.estPrive = ch.estPrive;
                fe.defLoc = ch.loc;
                fe.doc = "Attribut " + cl->nom + "." + ch.nom + " : " + fe.type->toString();
                cm.champs[ch.nom] = fe;
                cm.ordreChamps.push_back(ch.nom);
            }
            for (const auto& m : cl->methodes) {
                SymbolEntry me;
                me.nom = m->nom;
                me.kind = SymbolKind::Methode;
                me.estPrive = m->estPrive;
                me.defLoc = m->loc;
                std::vector<TypePtr> ptypes;
                me.minArgs = 0;
                me.maxArgs = m->params.size();
                for (const auto& p : m->params) {
                    ptypes.push_back(resoudreType(p.type));
                    me.paramNoms.push_back(p.nom);
                    if (!p.defaut) ++me.minArgs;
                }
                TypePtr retT = m->estAsynchrone ? makeType(TypeKind::Inconnu) : resoudreType(m->typeRetour);
                me.type = makeFonctionType(ptypes, retT);
                me.doc = (m->estAsynchrone ? "Méthode asynchrone " : "Méthode ") + cl->nom + "." + m->nom + " : " + me.type->toString();
                cm.methodes[m->nom] = me;
            }
            if (cl->constructeur) collecterChampsMoi(cl->constructeur->corps, cm);
            for (const auto& m : cl->methodes) collecterChampsMoi(m->corps, cm);
            genericParamsActifs_ = savedGens;
        } else if (auto st = std::dynamic_pointer_cast<StructureStmt>(s)) {
            auto savedGens = genericParamsActifs_;
            for (const auto& g : st->paramsGeneriques) genericParamsActifs_.insert(g);
            auto& cm = res_.classes[st->nom];
            for (const auto& ch : st->champs) {
                SymbolEntry fe;
                fe.nom = ch.nom;
                fe.kind = SymbolKind::Champ;
                fe.type = resoudreType(ch.type);
                fe.estPrive = ch.estPrive;
                fe.defLoc = ch.loc;
                fe.doc = "Champ " + st->nom + "." + ch.nom + " : " + fe.type->toString();
                cm.champs[ch.nom] = fe;
                cm.ordreChamps.push_back(ch.nom);
            }
            for (const auto& m : st->methodes) {
                SymbolEntry me;
                me.nom = m->nom;
                me.kind = SymbolKind::Methode;
                me.estPrive = m->estPrive;
                me.defLoc = m->loc;
                std::vector<TypePtr> ptypes;
                me.minArgs = 0;
                me.maxArgs = m->params.size();
                for (const auto& p : m->params) {
                    ptypes.push_back(resoudreType(p.type));
                    me.paramNoms.push_back(p.nom);
                    if (!p.defaut) ++me.minArgs;
                }
                TypePtr retT = m->estAsynchrone ? makeType(TypeKind::Inconnu) : resoudreType(m->typeRetour);
                me.type = makeFonctionType(ptypes, retT);
                cm.methodes[m->nom] = me;
            }
            for (const auto& m : st->methodes) collecterChampsMoi(m->corps, cm);
            genericParamsActifs_ = savedGens;
        } else if (auto fn = std::dynamic_pointer_cast<FonctionStmt>(s)) {
            auto savedGens = genericParamsActifs_;
            for (const auto& g : fn->paramsGeneriques) genericParamsActifs_.insert(g);
            SymbolEntry fe;
            fe.nom = fn->nom;
            fe.kind = SymbolKind::Fonction;
            fe.estAsynchrone = fn->estAsynchrone;
            fe.defLoc = fn->loc;
            std::vector<TypePtr> ptypes;
            fe.minArgs = 0;
            fe.maxArgs = fn->params.size();
            for (const auto& p : fn->params) {
                ptypes.push_back(resoudreType(p.type));
                fe.paramNoms.push_back(p.nom);
                if (!p.defaut) ++fe.minArgs;
            }
            TypePtr retT = fn->estAsynchrone ? makeType(TypeKind::Inconnu) : resoudreType(fn->typeRetour);
            fe.type = makeFonctionType(ptypes, retT);
            fe.doc = (fn->estAsynchrone ? "Fonction asynchrone " : "Fonction ") + fn->nom + " : " + fe.type->toString();
            definir(fe);
            genericParamsActifs_ = savedGens;
        }
    }
}

SemaResult SemanticAnalyzer::analyserProgramme(const Programme& prog) {
    LoadedModule lm;
    lm.nom = "__principal__";
    lm.chemin = prog.fichier;
    lm.ast = prog;
    return analyserModules({lm});
}

void SemanticAnalyzer::verifierImportsInutilisesScope() {
    if (scopes_.empty()) return;
    std::unordered_set<std::string> dejaSignales;
    auto checkMap = [&](const std::unordered_map<std::string, SymbolEntry>& tbl) {
        for (const auto& kv : tbl) {
            const auto& sym = kv.second;
            if (sym.kind == SymbolKind::Module && !sym.estUtilise && !sym.defLoc.fichier.empty() &&
                !sym.nom.empty() && sym.nom[0] != '_' && dejaSignales.insert(sym.nom).second) {
                Diagnostic d;
                d.severite = DiagSeverite::Avertissement;
                d.code = "W3107";
                d.message = "Le module importé « " + sym.nom + " » n'est jamais utilisé dans ce fichier.";
                d.loc = sym.defLoc;
                d.conseil = "Supprime l'instruction « importer " + sym.nom + " » si ce module n'est plus nécessaire.";
                res_.diags.ajouter(std::move(d));
            }
        }
    };
    checkMap(scopes_.front().modules);
    checkMap(scopes_.front().vars);
}

void SemanticAnalyzer::verifierRessourcesNonLiberees() {
    for (const auto& kv : ressourcesScope_) {
        if (!ressourcesFermees_.count(kv.first)) {
            Diagnostic d;
            d.severite = DiagSeverite::Avertissement;
            d.code = "W3105";
            d.message = "La ressource « " + kv.first + " » est ouverte mais ne semble pas être fermée dans cette portée.";
            d.loc = kv.second;
            d.conseil = "Utilise « avec ... comme " + kv.first + " faire ... fin » ou appelle « " + kv.first + ".fermer() » dans un bloc « enfin ».";
            res_.diags.ajouter(std::move(d));
        }
    }
}

void SemanticAnalyzer::verifierRisqueConcurrence(const std::shared_ptr<LambdaExpr>& lam, const SourceLoc& callLoc) {
    if (!lam || globalesMutables_.empty()) return;
    std::function<void(const std::vector<StmtPtr>&)> scan = [&](const std::vector<StmtPtr>& ss) {
        for (const auto& s : ss) {
            if (auto as = std::dynamic_pointer_cast<AssignStmt>(s)) {
                if (auto id = std::dynamic_pointer_cast<IdentExpr>(as->cible)) {
                    if (globalesMutables_.count(id->nom)) {
                        res_.diags.avertissement("W3108",
                            "Accès concurrent potentiellement risqué : la variable globale mutable « " + id->nom +
                            " » est modifiée dans une tâche parallèle sans verrou visible.",
                            as->loc.ligne > 0 ? as->loc : callLoc,
                            "Protège l'accès avec un verrou (`concurrence.creer_verrou()`) ou communique via un canal (`concurrence.creer_canal()`).");
                    }
                }
            } else if (auto si = std::dynamic_pointer_cast<SiStmt>(s)) {
                for (const auto& br : si->branches) scan(br.corps);
                scan(si->sinonCorps);
            } else if (auto tq = std::dynamic_pointer_cast<TantQueStmt>(s)) scan(tq->corps);
            else if (auto rep = std::dynamic_pointer_cast<RepeterStmt>(s)) scan(rep->corps);
            else if (auto pd = std::dynamic_pointer_cast<PourDansStmt>(s)) scan(pd->corps);
            else if (auto pc = std::dynamic_pointer_cast<PourCompteurStmt>(s)) scan(pc->corps);
        }
    };
    scan(lam->blocCorps);
}

SemaResult SemanticAnalyzer::analyserModules(const std::vector<LoadedModule>& modules) {
    res_ = SemaResult{};
    scopes_.clear();
    typeAliases_.clear();
    genericParamsActifs_.clear();

    // Populate stdlib exports table
    for (const auto& kv : getStdlibSignatures()) {
        for (const auto& sym : kv.second) {
            res_.modulesExports[kv.first][sym.nom] = sym;
        }
    }

    for (const auto& mod : modules) {
        scopes_.clear();
        globalesMutables_.clear();
        ressourcesScope_.clear();
        ressourcesFermees_.clear();
        pushScope();
        initBuiltins();

        preEnregistrerDeclarations(mod.ast.instructions);
        verifierBloc(mod.ast.instructions);
        verifierImportsInutilisesScope();
        verifierRessourcesNonLiberees();

        // Export top-level user symbols of this module
        if (!scopes_.empty()) {
            for (const auto& kv : scopes_.front().vars) {
                if (!kv.second.defLoc.fichier.empty()) {
                    res_.modulesExports[mod.nom][kv.first] = kv.second;
                }
            }
        }
    }
    return res_;
}

void SemanticAnalyzer::verifierBloc(const std::vector<StmtPtr>& stmts) {
    bool blocTermine = false;
    for (const auto& s : stmts) {
        if (!s) continue;
        if (blocTermine) {
            res_.diags.avertissement("W3106",
                "Code mort détecté : cette instruction ne sera jamais exécutée après « retourner », « lever », « arreter » ou « continuer ».",
                s->loc,
                "Supprime le code inaccessible ou vérifie la logique de contrôle de flux.");
            blocTermine = false; // report once per unreachable sequence
        }
        verifierStmt(s);
        if (std::dynamic_pointer_cast<RetournerStmt>(s) ||
            std::dynamic_pointer_cast<LeverStmt>(s) ||
            std::dynamic_pointer_cast<ArreterStmt>(s) ||
            std::dynamic_pointer_cast<ContinuerStmt>(s)) {
            blocTermine = true;
        }
    }
}

void SemanticAnalyzer::verifierFonction(const std::shared_ptr<FonctionStmt>& f, bool estMethode) {
    auto savedGens = genericParamsActifs_;
    for (const auto& g : f->paramsGeneriques) genericParamsActifs_.insert(g);

    TypePtr prevRet = retourCourant_;
    retourCourant_ = resoudreType(f->typeRetour);
    ++profondeurFonction_;
    pushScope();

    if (estMethode && !classeCourante_.empty()) {
        SymbolEntry selfSym{"moi", SymbolKind::Parametre, makeType(TypeKind::Classe, classeCourante_), true, false, f->loc, "Instance courante de " + classeCourante_};
        definir(selfSym);
    }

    for (const auto& p : f->params) {
        TypePtr pt = resoudreType(p.type);
        if (p.defaut) {
            TypePtr dt = verifierExpr(p.defaut);
            if (!typesCompatibles(pt, dt)) {
                res_.diags.erreur("E3002", "Valeur par défaut incompatible pour le paramètre '" + p.nom + "' (" + dt->toString() + " pour " + pt->toString() + ").", p.loc);
            }
            if (pt->kind == TypeKind::Inconnu) pt = dt;
        }
        SymbolEntry pe{p.nom, SymbolKind::Parametre, pt, false, false, p.loc, "Paramètre " + p.nom + " : " + pt->toString()};
        definir(pe);
    }

    auto prevRess = ressourcesScope_;
    auto prevFerm = ressourcesFermees_;
    ressourcesScope_.clear();
    ressourcesFermees_.clear();

    preEnregistrerDeclarations(f->corps);
    verifierBloc(f->corps);

    verifierVariablesInutiliseesScope();
    verifierRessourcesNonLiberees();
    ressourcesScope_ = std::move(prevRess);
    ressourcesFermees_ = std::move(prevFerm);
    popScope();
    --profondeurFonction_;
    retourCourant_ = prevRet;
    genericParamsActifs_ = savedGens;
}

void SemanticAnalyzer::verifierStmt(const StmtPtr& stmt) {
    if (!stmt) return;

    if (auto vd = std::dynamic_pointer_cast<VarDeclStmt>(stmt)) {
        TypePtr valType = verifierExpr(vd->valeur);
        if (!vd->destructuration.empty()) {
            for (size_t i = 0; i < vd->destructuration.size(); ++i) {
                TypePtr et = (valType->kind == TypeKind::Tuple && i < valType->args.size())
                    ? valType->args[i] : makeType(TypeKind::Inconnu);
                SymbolEntry se{vd->destructuration[i], vd->estConstante ? SymbolKind::Constante : SymbolKind::Variable,
                               et, vd->estConstante, false, vd->loc, "Variable " + vd->destructuration[i] + " : " + et->toString()};
                definir(se);
            }
            return;
        }
        TypePtr declared = resoudreType(vd->type);
        if (!typesCompatibles(declared, valType)) {
            res_.diags.erreur("E3003", "La variable '" + vd->nom + "' est déclarée en " + declared->toString() +
                              " mais reçoit une valeur de type " + valType->toString() + ".", vd->loc);
        }
        bool estAutoExplicite = (vd->type.nom == "auto");
        TypePtr finalType = (declared->kind == TypeKind::Inconnu)
            ? ((estAutoExplicite || valType->kind == TypeKind::Nul) ? makeType(TypeKind::Inconnu) : valType)
            : declared;
        SymbolEntry se{vd->nom, vd->estConstante ? SymbolKind::Constante : SymbolKind::Variable,
                       finalType, vd->estConstante, false, vd->loc,
                       (vd->estConstante ? "Constante " : "Variable ") + vd->nom + " : " + finalType->toString()};
        definir(se);
        if (!vd->estConstante && profondeurFonction_ == 0 && scopes_.size() == 1) {
            globalesMutables_.insert(vd->nom);
        }
        // Track opened native resources for unclosed-resource warning W3105
        if (auto app = std::dynamic_pointer_cast<AppelExpr>(vd->valeur)) {
            if (auto mem = std::dynamic_pointer_cast<MembreExpr>(app->cible)) {
                if (auto oid = std::dynamic_pointer_cast<IdentExpr>(mem->objet)) {
                    if ((oid->nom == "base_de_donnees" && mem->membre == "ouvrir") ||
                        (oid->nom == "reseau" && (mem->membre == "creer_serveur_http" || mem->membre == "tcp_connecter" ||
                                                  mem->membre == "tcp_ecouter" || mem->membre == "ws_connecter"))) {
                        ressourcesScope_[vd->nom] = vd->loc;
                    }
                }
            }
        }
        return;
    }

    if (auto as = std::dynamic_pointer_cast<AssignStmt>(stmt)) {
        TypePtr valType = verifierExpr(as->valeur);
        if (auto id = std::dynamic_pointer_cast<IdentExpr>(as->cible)) {
            SymbolEntry* sym = chercher(id->nom);
            if (!sym) {
                ajouterErreurAvecSuggestion("E3004", "Impossible d'affecter '" + id->nom + "' : variable non déclarée.",
                                            id->loc, id->nom, nomsVisibles(),
                                            "Déclarez-la d'abord avec : variable " + id->nom + " = ...");
                return;
            }
            enregistrerRef(id->nom, id->loc, *sym);
            if (sym->estConstante) {
                res_.diags.erreur("E3005", "Impossible de modifier la constante '" + id->nom + "'.", id->loc);
                return;
            }
            if (as->op == AssignOp::Egal) {
                if (!typesCompatibles(sym->type, valType)) {
                    res_.diags.erreur("E3006", "Type incompatible lors de l'affectation de '" + id->nom +
                                      "' : attendu " + sym->type->toString() + ", obtenu " + valType->toString() + ".", as->loc);
                }
            } else if (as->op == AssignOp::PlusEgal && profondeurBoucle_ > 0 &&
                       sym->type && sym->type->kind == TypeKind::Texte) {
                res_.diags.optimisation("O3101",
                    "Concaténation répétée de texte « " + id->nom + " += ... » dans une boucle.",
                    as->loc,
                    "Pour de gros volumes, accumule dans une liste et utilise `morceaux.joindre(\"\")` à la fin.");
            }
        } else if (auto idx = std::dynamic_pointer_cast<IndexExpr>(as->cible)) {
            verifierExpr(idx->cible);
            verifierExpr(idx->indice);
        } else if (auto mem = std::dynamic_pointer_cast<MembreExpr>(as->cible)) {
            TypePtr objType = verifierExpr(mem->objet);
            if (objType->kind == TypeKind::Classe) {
                std::string owner;
                SymbolEntry* f = chercherChamp(objType->nom, mem->membre, &owner);
                if (f) {
                    if (f->estPrive && owner != classeCourante_) {
                        res_.diags.erreur("E3007", "L'attribut privé '" + mem->membre + "' de '" + owner + "' n'est pas accessible ici.", mem->loc);
                    }
                    if (as->op == AssignOp::Egal && !typesCompatibles(f->type, valType)) {
                        res_.diags.erreur("E3006", "Type incompatible pour l'attribut '" + mem->membre +
                                          "' : attendu " + f->type->toString() + ", obtenu " + valType->toString() + ".", as->loc);
                    }
                }
            }
        }
        return;
    }

    if (auto es = std::dynamic_pointer_cast<ExprStmt>(stmt)) {
        if (auto app = std::dynamic_pointer_cast<AppelExpr>(es->expr)) {
            if (auto id = std::dynamic_pointer_cast<IdentExpr>(app->cible)) {
                if (SymbolEntry* sym = chercher(id->nom)) {
                    if (sym->estAsynchrone) {
                        res_.diags.avertissement("W3103",
                            "La fonction asynchrone « " + id->nom + "() » est appelée sans « attendre » ni stockage de la tâche.",
                            app->loc,
                            "Utilise « attendre " + id->nom + "(...) » ou stocke le résultat dans une variable.");
                    }
                }
            }
        }
        verifierExpr(es->expr);
        return;
    }

    if (auto si = std::dynamic_pointer_cast<SiStmt>(stmt)) {
        for (const auto& br : si->branches) {
            TypePtr ct = verifierExpr(br.condition);
            if (ct->kind != TypeKind::Booleen && ct->kind != TypeKind::Inconnu) {
                res_.diags.erreur("E3008", "La condition de 'si' doit être booléenne (obtenu " + ct->toString() + ").", br.loc);
            }
            pushScope();
            verifierBloc(br.corps);
            popScope();
        }
        if (!si->sinonCorps.empty()) {
            pushScope();
            verifierBloc(si->sinonCorps);
            popScope();
        }
        return;
    }

    if (auto rep = std::dynamic_pointer_cast<RepeterStmt>(stmt)) {
        TypePtr ct = verifierExpr(rep->fois);
        if (!ct->estNumerique() && ct->kind != TypeKind::Inconnu) {
            res_.diags.erreur("E3009", "Le nombre de répétitions de 'repeter' doit être numérique (obtenu " + ct->toString() + ").", rep->loc);
        }
        ++profondeurBoucle_;
        pushScope();
        verifierBloc(rep->corps);
        popScope();
        --profondeurBoucle_;
        return;
    }

    if (auto tq = std::dynamic_pointer_cast<TantQueStmt>(stmt)) {
        TypePtr ct = verifierExpr(tq->condition);
        if (ct->kind != TypeKind::Booleen && ct->kind != TypeKind::Inconnu) {
            res_.diags.erreur("E3010", "La condition de 'tantque' doit être booléenne (obtenu " + ct->toString() + ").", tq->loc);
        }
        ++profondeurBoucle_;
        pushScope();
        verifierBloc(tq->corps);
        popScope();
        --profondeurBoucle_;
        return;
    }

    if (auto pd = std::dynamic_pointer_cast<PourDansStmt>(stmt)) {
        TypePtr itType = verifierExpr(pd->iterable);
        if (itType->kind != TypeKind::Liste && itType->kind != TypeKind::Texte &&
            itType->kind != TypeKind::Dictionnaire && itType->kind != TypeKind::Tuple &&
            itType->kind != TypeKind::Ensemble && itType->kind != TypeKind::Inconnu) {
            res_.diags.erreur("E3011", "Impossible de parcourir une valeur de type " + itType->toString() + ".", pd->loc);
        }
        TypePtr elemType = makeType(TypeKind::Inconnu);
        if (itType->kind == TypeKind::Texte) elemType = makeType(TypeKind::Texte);
        else if ((itType->kind == TypeKind::Liste || itType->kind == TypeKind::Ensemble) && !itType->args.empty()) elemType = itType->args[0];
        else if (itType->kind == TypeKind::Dictionnaire && !itType->args.empty()) elemType = itType->args[0];

        ++profondeurBoucle_;
        pushScope();
        if (!pd->destructuration.empty()) {
            for (const auto& vn : pd->destructuration) {
                definir({vn, SymbolKind::Variable, makeType(TypeKind::Inconnu), false, false, pd->loc, "Variable de boucle " + vn});
            }
        } else {
            definir({pd->variable, SymbolKind::Variable, elemType, false, false, pd->loc, "Variable de boucle " + pd->variable + " : " + elemType->toString()});
        }
        verifierBloc(pd->corps);
        popScope();
        --profondeurBoucle_;
        return;
    }

    if (auto pc = std::dynamic_pointer_cast<PourCompteurStmt>(stmt)) {
        TypePtr td = verifierExpr(pc->debut);
        TypePtr tf = verifierExpr(pc->fin);
        if (!td->estNumerique() && td->kind != TypeKind::Inconnu)
            res_.diags.erreur("E3012", "La borne de début de 'pour' doit être numérique.", pc->loc);
        if (!tf->estNumerique() && tf->kind != TypeKind::Inconnu)
            res_.diags.erreur("E3012", "La borne de fin de 'pour' doit être numérique.", pc->loc);
        if (pc->pas) {
            TypePtr tp = verifierExpr(pc->pas);
            if (!tp->estNumerique() && tp->kind != TypeKind::Inconnu)
                res_.diags.erreur("E3012", "Le pas de 'pour' doit être numérique.", pc->loc);
        }
        ++profondeurBoucle_;
        pushScope();
        definir({pc->variable, SymbolKind::Variable, makeType(TypeKind::Entier), false, false, pc->loc, "Compteur " + pc->variable + " : entier"});
        verifierBloc(pc->corps);
        popScope();
        --profondeurBoucle_;
        return;
    }

    if (auto sel = std::dynamic_pointer_cast<SelonStmt>(stmt)) {
        TypePtr subjType = verifierExpr(sel->sujet);
        bool hasCatchAll = !sel->defautCorps.empty();
        std::unordered_set<std::string> coveredVariants;

        for (const auto& cas : sel->cas) {
            pushScope();
            if (!cas.motifsAvances.empty()) {
                for (const auto& pat : cas.motifsAvances) {
                    if (pat.kind == CasPatternKind::Joker) {
                        if (!cas.garde) hasCatchAll = true;
                    } else if (pat.kind == CasPatternKind::Variante) {
                        std::string vnorm = (pat.varianteNom == "Erreur") ? "Echec" : pat.varianteNom;
                        if (!cas.garde) coveredVariants.insert(vnorm);
                        for (size_t bi = 0; bi < pat.bindings.size(); ++bi) {
                            const std::string& bn = pat.bindings[bi];
                            if (bn == "_") continue;
                            TypePtr bt = makeType(TypeKind::Inconnu);
                            if (subjType->kind == TypeKind::Resultat) {
                                if (pat.varianteNom == "Succes" && !subjType->args.empty()) bt = subjType->args[0];
                                else if ((pat.varianteNom == "Echec" || pat.varianteNom == "Erreur") && subjType->args.size() >= 2) bt = subjType->args[1];
                            } else if (subjType->kind == TypeKind::Option && pat.varianteNom == "Quelque" && !subjType->args.empty()) {
                                bt = subjType->args[0];
                            }
                            definir({bn, SymbolKind::Variable, bt, false, false, pat.loc, "Variable liée par motif : " + bn});
                        }
                    } else if (pat.kind == CasPatternKind::Tuple) {
                        if (!cas.garde) hasCatchAll = true;
                        for (size_t bi = 0; bi < pat.bindings.size(); ++bi) {
                            const std::string& bn = pat.bindings[bi];
                            if (bn == "_") continue;
                            TypePtr bt = (subjType->kind == TypeKind::Tuple && bi < subjType->args.size())
                                ? subjType->args[bi] : makeType(TypeKind::Inconnu);
                            definir({bn, SymbolKind::Variable, bt, false, false, pat.loc, "Variable tuple liée : " + bn});
                        }
                    } else if (pat.expr) {
                        verifierExpr(pat.expr);
                        if (!pat.varianteNom.empty() && !cas.garde) {
                            coveredVariants.insert(pat.varianteNom);
                        }
                    }
                }
            } else {
                for (const auto& m : cas.motifs) verifierExpr(m);
            }
            if (cas.garde) {
                TypePtr gt = verifierExpr(cas.garde);
                if (gt->kind != TypeKind::Booleen && gt->kind != TypeKind::Inconnu) {
                    res_.diags.erreur("E3008", "La garde 'si' d'un bloc 'cas' doit être booléenne (obtenu " + gt->toString() + ").", cas.loc);
                }
            }
            verifierBloc(cas.corps);
            popScope();
        }
        if (!sel->defautCorps.empty()) {
            pushScope();
            verifierBloc(sel->defautCorps);
            popScope();
        }
        // Exhaustiveness check for Resultat, Option, and user enumerations
        if (!hasCatchAll) {
            std::vector<std::string> missing;
            if (subjType->kind == TypeKind::Resultat) {
                if (!coveredVariants.count("Succes")) missing.push_back("Succes");
                if (!coveredVariants.count("Echec")) missing.push_back("Echec");
            } else if (subjType->kind == TypeKind::Option) {
                if (!coveredVariants.count("Quelque")) missing.push_back("Quelque");
                if (!coveredVariants.count("Aucun")) missing.push_back("Aucun");
            } else if (subjType->kind == TypeKind::Classe && res_.enums.count(subjType->nom)) {
                for (const auto& kv : res_.enums[subjType->nom].variantes) {
                    if (!coveredVariants.count(kv.first)) missing.push_back(kv.first);
                }
            }
            if (!missing.empty()) {
                std::sort(missing.begin(), missing.end());
                std::string mlist;
                for (size_t i = 0; i < missing.size(); ++i) { if (i) mlist += ", "; mlist += missing[i]; }
                res_.diags.avertissement("W3104",
                    "Correspondance « selon » non exhaustive : cas manquant(s) [" + mlist + "].",
                    sel->loc,
                    "Ajoute les cas manquants ou une branche « sinon » / « defaut ».");
            }
        }
        return;
    }

    if (auto tst = std::dynamic_pointer_cast<TesterStmt>(stmt)) {
        pushScope();
        verifierBloc(tst->corps);
        popScope();
        return;
    }

    if (auto ver = std::dynamic_pointer_cast<VerifierStmt>(stmt)) {
        TypePtr ct = verifierExpr(ver->condition);
        if (ct->kind != TypeKind::Booleen && ct->kind != TypeKind::Inconnu) {
            res_.diags.erreur("E3008", "La condition de 'verifier' doit être booléenne (obtenu " + ct->toString() + ").", ver->loc);
        }
        if (ver->message) verifierExpr(ver->message);
        return;
    }

    if (auto av = std::dynamic_pointer_cast<AvecStmt>(stmt)) {
        TypePtr rt = verifierExpr(av->ressource);
        pushScope();
        definir({av->variable, SymbolKind::Variable, rt, false, false, av->loc, "Ressource gérée par 'avec' : " + av->variable});
        ressourcesFermees_.insert(av->variable); // guaranteed deterministic cleanup!
        verifierBloc(av->corps);
        popScope();
        return;
    }

    if (std::dynamic_pointer_cast<MacroDeclStmt>(stmt)) {
        return;
    }

    if (auto arr = std::dynamic_pointer_cast<ArreterStmt>(stmt)) {
        if (profondeurBoucle_ <= 0) {
            res_.diags.erreur("E3013", "'arreter' ne peut être utilisé qu'à l'intérieur d'une boucle.", arr->loc);
        }
        return;
    }

    if (auto cont = std::dynamic_pointer_cast<ContinuerStmt>(stmt)) {
        if (profondeurBoucle_ <= 0) {
            res_.diags.erreur("E3014", "'continuer' ne peut être utilisé qu'à l'intérieur d'une boucle.", cont->loc);
        }
        return;
    }

    if (auto ret = std::dynamic_pointer_cast<RetournerStmt>(stmt)) {
        if (profondeurFonction_ <= 0) {
            res_.diags.erreur("E3015", "'retourner' ne peut être utilisé qu'à l'intérieur d'une fonction.", ret->loc);
            return;
        }
        if (ret->valeur) {
            if (auto id = std::dynamic_pointer_cast<IdentExpr>(ret->valeur)) {
                ressourcesFermees_.insert(id->nom); // Ownership transferred to caller
            }
        }
        TypePtr rt = ret->valeur ? verifierExpr(ret->valeur) : makeType(TypeKind::Nul);
        if (retourCourant_ && !typesCompatibles(retourCourant_, rt)) {
            res_.diags.erreur("E3016", "Type de retour incompatible : attendu " + retourCourant_->toString() +
                              ", obtenu " + rt->toString() + ".", ret->loc);
        }
        return;
    }

    if (auto fn = std::dynamic_pointer_cast<FonctionStmt>(stmt)) {
        verifierFonction(fn, false);
        return;
    }

    if (auto cl = std::dynamic_pointer_cast<ClasseStmt>(stmt)) {
        if (!cl->parent.empty() && !res_.classes.count(cl->parent)) {
            res_.diags.erreur("E3017", "Classe parente inconnue : '" + cl->parent + "'.", cl->loc);
        }
        for (const auto& ifaceName : cl->interfaces) {
            auto it = res_.interfaces.find(ifaceName);
            if (it == res_.interfaces.end()) {
                res_.diags.erreur("E3018", "Interface inconnue : '" + ifaceName + "'.", cl->loc);
                continue;
            }
            for (const auto& mreq : it->second.methodes) {
                if (!chercherMethode(cl->nom, mreq.first)) {
                    res_.diags.erreur("E3019", "La classe '" + cl->nom + "' n'implémente pas la méthode '" + mreq.first +
                                      "' requise par l'interface '" + ifaceName + "'.", cl->loc);
                }
            }
        }
        std::string prevClass = classeCourante_;
        classeCourante_ = cl->nom;
        for (const auto& ch : cl->champs) {
            if (ch.defaut) {
                TypePtr dt = verifierExpr(ch.defaut);
                TypePtr ft = resoudreType(ch.type);
                if (!typesCompatibles(ft, dt)) {
                    res_.diags.erreur("E3003", "Valeur par défaut incompatible pour l'attribut '" + ch.nom + "'.", ch.loc);
                }
            }
        }
        if (cl->constructeur) verifierFonction(cl->constructeur, true);
        for (const auto& m : cl->methodes) verifierFonction(m, true);
        classeCourante_ = prevClass;
        return;
    }

    if (auto st = std::dynamic_pointer_cast<StructureStmt>(stmt)) {
        std::string prevClass = classeCourante_;
        classeCourante_ = st->nom;
        for (const auto& ch : st->champs) {
            if (ch.defaut) {
                TypePtr dt = verifierExpr(ch.defaut);
                TypePtr ft = resoudreType(ch.type);
                if (!typesCompatibles(ft, dt)) {
                    res_.diags.erreur("E3003", "Valeur par défaut incompatible pour le champ '" + ch.nom + "'.", ch.loc);
                }
            }
        }
        for (const auto& m : st->methodes) verifierFonction(m, true);
        classeCourante_ = prevClass;
        return;
    }

    if (auto ess = std::dynamic_pointer_cast<EssayerStmt>(stmt)) {
        pushScope();
        verifierBloc(ess->corps);
        popScope();
        for (const auto& cl : ess->attrapers) {
            pushScope();
            if (!cl.variable.empty()) {
                TypePtr et = makeType(TypeKind::Erreur, cl.typeErreur.empty() ? "Erreur" : cl.typeErreur);
                definir({cl.variable, SymbolKind::Variable, et, false, false, cl.loc, "Exception interceptée : " + et->toString()});
            }
            if (cl.corps.empty()) {
                res_.diags.avertissement("W3102", "Bloc « attraper » vide : l'exception est ignorée silencieusement.", cl.loc,
                                         "Journalise l'erreur ou traite explicitement le cas d'échec.");
            }
            verifierBloc(cl.corps);
            popScope();
        }
        if (!ess->enfinCorps.empty()) {
            pushScope();
            verifierBloc(ess->enfinCorps);
            popScope();
        }
        return;
    }

    if (auto lev = std::dynamic_pointer_cast<LeverStmt>(stmt)) {
        verifierExpr(lev->expression);
        return;
    }

    if (auto imp = std::dynamic_pointer_cast<ImporterStmt>(stmt)) {
        if (!imp->estDepuis) {
            std::string bindName = imp->alias.empty() ? imp->module : imp->alias;
            size_t dot = bindName.rfind('.');
            if (imp->alias.empty() && dot != std::string::npos) bindName = bindName.substr(dot + 1);
            SymbolEntry ms{bindName, SymbolKind::Module, makeType(TypeKind::Module, imp->module), true, false, imp->loc, "Module " + imp->module};
            if (scopes_.empty()) pushScope();
            scopes_.back().modules[bindName] = ms;
            // Préserver les fonctions natives de conversion (ex. texte(...)) quand un module porte le même nom
            if (!estConversionNative(bindName)) {
                definir(ms);
            } else if (!ms.defLoc.fichier.empty()) {
                res_.symboles.push_back(ms);
            }
        } else {
            auto mit = res_.modulesExports.find(imp->module);
            for (const auto& sym : imp->symboles) {
                std::string localName = sym.alias.empty() ? sym.nom : sym.alias;
                if (mit != res_.modulesExports.end()) {
                    auto sit = mit->second.find(sym.nom);
                    if (sit != mit->second.end()) {
                        SymbolEntry copy = sit->second;
                        copy.nom = localName;
                        definir(copy);
                        continue;
                    }
                    if (ModuleResolver::estModuleStandard(imp->module)) {
                        std::vector<std::string> cands;
                        for (const auto& kv : mit->second) cands.push_back(kv.first);
                        ajouterErreurAvecSuggestion("E3020", "Le module standard '" + imp->module + "' n'exporte pas '" + sym.nom + "'.",
                                                    sym.loc, sym.nom, cands);
                    }
                }
                definir({localName, SymbolKind::Variable, makeType(TypeKind::Inconnu), false, false, sym.loc, "Importé depuis " + imp->module});
            }
        }
        return;
    }
}

TypePtr SemanticAnalyzer::verifierExpr(const ExprPtr& expr) {
    if (!expr) return makeType(TypeKind::Inconnu);

    if (std::dynamic_pointer_cast<LitEntierExpr>(expr)) return makeType(TypeKind::Entier);
    if (std::dynamic_pointer_cast<LitDecimalExpr>(expr)) return makeType(TypeKind::Decimal);
    if (std::dynamic_pointer_cast<LitTexteExpr>(expr)) return makeType(TypeKind::Texte);
    if (std::dynamic_pointer_cast<LitBoolExpr>(expr)) return makeType(TypeKind::Booleen);
    if (std::dynamic_pointer_cast<LitNulExpr>(expr)) return makeType(TypeKind::Nul);

    if (auto ft = std::dynamic_pointer_cast<FTexteExpr>(expr)) {
        for (const auto& p : ft->parties) verifierExpr(p);
        return makeType(TypeKind::Texte);
    }

    if (auto id = std::dynamic_pointer_cast<IdentExpr>(expr)) {
        SymbolEntry* sym = chercher(id->nom);
        if (!sym) {
            ajouterErreurAvecSuggestion("E3021", "Tu utilises la variable « " + id->nom + " », mais aucune variable portant ce nom n'a été déclarée dans cette portée.",
                                        id->loc, id->nom, nomsVisibles());
            return makeType(TypeKind::Inconnu);
        }
        enregistrerRef(id->nom, id->loc, *sym);
        return sym->type ? sym->type : makeType(TypeKind::Inconnu);
    }

    if (auto lst = std::dynamic_pointer_cast<ListeExpr>(expr)) {
        TypePtr elemType = nullptr;
        for (const auto& el : lst->elements) {
            TypePtr et = verifierExpr(el);
            if (!elemType) elemType = et;
            else if (!typesCompatibles(elemType, et)) elemType = makeType(TypeKind::Inconnu);
        }
        return makeListeType(elemType);
    }

    if (auto dic = std::dynamic_pointer_cast<DicoExpr>(expr)) {
        TypePtr kt, vt;
        for (const auto& kv : dic->paires) {
            TypePtr k = verifierExpr(kv.first);
            TypePtr v = verifierExpr(kv.second);
            if (!kt) kt = k; else if (!typesCompatibles(kt, k)) kt = makeType(TypeKind::Inconnu);
            if (!vt) vt = v; else if (!typesCompatibles(vt, v)) vt = makeType(TypeKind::Inconnu);
        }
        return makeDicoType(kt, vt);
    }

    if (auto tup = std::dynamic_pointer_cast<TupleExpr>(expr)) {
        std::vector<TypePtr> ts;
        for (const auto& el : tup->elements) ts.push_back(verifierExpr(el));
        return makeTupleType(std::move(ts));
    }

    if (auto ens = std::dynamic_pointer_cast<EnsembleExpr>(expr)) {
        TypePtr elemType;
        for (const auto& el : ens->elements) {
            TypePtr et = verifierExpr(el);
            if (!elemType) elemType = et;
            else if (!typesCompatibles(elemType, et)) elemType = makeType(TypeKind::Inconnu);
        }
        return makeEnsembleType(elemType);
    }

    if (auto una = std::dynamic_pointer_cast<UnaExpr>(expr)) {
        TypePtr t = verifierExpr(una->operande);
        if (una->op == UnaryOp::Non) {
            if (t->kind != TypeKind::Booleen && t->kind != TypeKind::Inconnu && t->kind != TypeKind::Optionnel) {
                res_.diags.erreur("E3022", "L'opérateur 'non' attend une valeur booléenne (obtenu " + t->toString() + ").", una->loc);
            }
            return makeType(TypeKind::Booleen);
        }
        if (!t->estNumerique() && t->kind != TypeKind::Inconnu) {
            res_.diags.erreur("E3023", "L'opérateur unaire '-'/'+' attend un nombre (obtenu " + t->toString() + ").", una->loc);
        }
        return t;
    }

    if (auto bin = std::dynamic_pointer_cast<BinExpr>(expr)) {
        TypePtr lt = verifierExpr(bin->gauche);
        TypePtr rt = verifierExpr(bin->droite);
        switch (bin->op) {
            case BinaryOp::Et:
            case BinaryOp::Ou:
                if ((lt->kind != TypeKind::Booleen && lt->kind != TypeKind::Inconnu) ||
                    (rt->kind != TypeKind::Booleen && rt->kind != TypeKind::Inconnu)) {
                    res_.diags.erreur("E3024", "Les opérateurs 'et' et 'ou' attendent des booléens.", bin->loc);
                }
                return makeType(TypeKind::Booleen);
            case BinaryOp::Eq:
            case BinaryOp::Neq:
                return makeType(TypeKind::Booleen);
            case BinaryOp::Lt:
            case BinaryOp::Le:
            case BinaryOp::Gt:
            case BinaryOp::Ge:
                if (lt->kind != TypeKind::Inconnu && rt->kind != TypeKind::Inconnu) {
                    bool bothNum = lt->estNumerique() && rt->estNumerique();
                    bool sameKind = (lt->kind == rt->kind);
                    if (!bothNum && !sameKind) {
                        res_.diags.erreur("E3025", "Comparaison impossible entre " + lt->toString() + " et " + rt->toString() + ".", bin->loc);
                    }
                }
                return makeType(TypeKind::Booleen);
            case BinaryOp::Dans:
            case BinaryOp::PasDans:
                return makeType(TypeKind::Booleen);
            case BinaryOp::Coalesce:
                if (lt->kind == TypeKind::Optionnel && lt->retour) return lt->retour;
                return rt;
            case BinaryOp::Add:
                if (lt->kind == TypeKind::Texte || rt->kind == TypeKind::Texte) return makeType(TypeKind::Texte);
                if (lt->kind == TypeKind::Liste && (rt->kind == TypeKind::Liste || rt->kind == TypeKind::Inconnu)) return lt;
                if (rt->kind == TypeKind::Liste && lt->kind == TypeKind::Inconnu) return rt;
                if ((lt->estNumerique() || lt->kind == TypeKind::Inconnu) && (rt->estNumerique() || rt->kind == TypeKind::Inconnu)) {
                    if (lt->kind == TypeKind::Decimal || rt->kind == TypeKind::Decimal) return makeType(TypeKind::Decimal);
                    if (lt->kind == TypeKind::Entier && rt->kind == TypeKind::Entier) return makeType(TypeKind::Entier);
                    return makeType(TypeKind::Nombre);
                }
                res_.diags.erreur("E3026", "Addition impossible entre " + lt->toString() + " et " + rt->toString() + ".", bin->loc);
                return makeType(TypeKind::Inconnu);
            case BinaryOp::Mul:
                if ((lt->kind == TypeKind::Texte && rt->kind == TypeKind::Entier) || (rt->kind == TypeKind::Texte && lt->kind == TypeKind::Entier))
                    return makeType(TypeKind::Texte);
                if ((lt->kind == TypeKind::Liste && rt->kind == TypeKind::Entier) || (rt->kind == TypeKind::Liste && lt->kind == TypeKind::Entier))
                    return lt->kind == TypeKind::Liste ? lt : rt;
                [[fallthrough]];
            case BinaryOp::Sub:
            case BinaryOp::Div:
            case BinaryOp::FloorDiv:
            case BinaryOp::Mod:
            case BinaryOp::Pow:
                if ((lt->estNumerique() || lt->kind == TypeKind::Inconnu) && (rt->estNumerique() || rt->kind == TypeKind::Inconnu)) {
                    if (bin->op == BinaryOp::Div) return makeType(TypeKind::Decimal);
                    if (bin->op == BinaryOp::FloorDiv) return makeType(TypeKind::Entier);
                    if (lt->kind == TypeKind::Decimal || rt->kind == TypeKind::Decimal) return makeType(TypeKind::Decimal);
                    if (lt->kind == TypeKind::Entier && rt->kind == TypeKind::Entier) return makeType(TypeKind::Entier);
                    return makeType(TypeKind::Nombre);
                }
                res_.diags.erreur("E3026", "Opération arithmétique impossible entre " + lt->toString() + " et " + rt->toString() + ".", bin->loc);
                return makeType(TypeKind::Inconnu);
        }
    }

    if (auto idx = std::dynamic_pointer_cast<IndexExpr>(expr)) {
        TypePtr ct = verifierExpr(idx->cible);
        TypePtr it = verifierExpr(idx->indice);
        if (ct->kind == TypeKind::Texte) {
            if (!it->estNumerique() && it->kind != TypeKind::Inconnu)
                res_.diags.erreur("E3027", "Un indice de texte doit être un entier.", idx->loc);
            return makeType(TypeKind::Texte);
        }
        if (ct->kind == TypeKind::Liste) {
            if (!it->estNumerique() && it->kind != TypeKind::Inconnu)
                res_.diags.erreur("E3027", "Un indice de liste doit être un entier.", idx->loc);
            return !ct->args.empty() ? ct->args[0] : makeType(TypeKind::Inconnu);
        }
        if (ct->kind == TypeKind::Tuple) {
            if (!it->estNumerique() && it->kind != TypeKind::Inconnu)
                res_.diags.erreur("E3027", "Un indice de tuple doit être un entier.", idx->loc);
            if (auto lit = std::dynamic_pointer_cast<LitEntierExpr>(idx->indice)) {
                if (lit->valeur >= 0 && static_cast<size_t>(lit->valeur) < ct->args.size())
                    return ct->args[static_cast<size_t>(lit->valeur)];
            }
            return makeType(TypeKind::Inconnu);
        }
        if (ct->kind == TypeKind::Dictionnaire) {
            return ct->args.size() >= 2 ? ct->args[1] : makeType(TypeKind::Inconnu);
        }
        if (ct->kind != TypeKind::Inconnu) {
            res_.diags.erreur("E3028", "Le type " + ct->toString() + " n'est pas indexable.", idx->loc);
        }
        return makeType(TypeKind::Inconnu);
    }

    if (auto sl = std::dynamic_pointer_cast<SliceExpr>(expr)) {
        TypePtr ct = verifierExpr(sl->cible);
        if (sl->debut) verifierExpr(sl->debut);
        if (sl->fin) verifierExpr(sl->fin);
        if (sl->pas) verifierExpr(sl->pas);
        return ct;
    }

    if (auto mem = std::dynamic_pointer_cast<MembreExpr>(expr)) {
        TypePtr ot;
        if (auto oid = std::dynamic_pointer_cast<IdentExpr>(mem->objet)) {
            if (SymbolEntry* msym = chercherModule(oid->nom)) {
                msym->estUtilise = true;
                if (SymbolEntry* vsym = chercher(oid->nom)) {
                    if (vsym->kind == SymbolKind::Module) vsym->estUtilise = true;
                }
                enregistrerRef(oid->nom, oid->loc, *msym);
                ot = msym->type;
            }
        }
        if (!ot) ot = verifierExpr(mem->objet);
        if (mem->membre == "vers_texte" && ot->kind != TypeKind::Module) {
            return makeFonctionType({}, makeType(TypeKind::Texte));
        }
        if (ot->kind == TypeKind::Module) {
            auto mit = res_.modulesExports.find(ot->nom);
            if (mit != res_.modulesExports.end()) {
                auto sit = mit->second.find(mem->membre);
                if (sit != mit->second.end()) {
                    enregistrerRef(mem->membre, mem->loc, sit->second);
                    return sit->second.type;
                }
                if (ModuleResolver::estModuleStandard(ot->nom)) {
                    std::vector<std::string> cands;
                    for (const auto& kv : mit->second) cands.push_back(kv.first);
                    ajouterErreurAvecSuggestion("E3029", "Le module '" + ot->nom + "' ne possède pas de membre '" + mem->membre + "'.",
                                                mem->loc, mem->membre, cands);
                }
            }
            return makeType(TypeKind::Inconnu);
        }
        if (ot->kind == TypeKind::Classe) {
            if (res_.enums.count(ot->nom)) {
                const auto& em = res_.enums[ot->nom];
                auto vit = em.variantes.find(mem->membre);
                if (vit != em.variantes.end()) {
                    if (vit->second.champs.empty()) return ot;
                    return makeFonctionType({}, ot);
                }
                if (mem->membre == "nom" || mem->membre == "variante") return makeType(TypeKind::Texte);
                if (mem->membre == "valeur" || mem->membre == "valeurs") return makeType(TypeKind::Inconnu);
                std::vector<std::string> vcands;
                for (const auto& kv : em.variantes) vcands.push_back(kv.first);
                ajouterErreurAvecSuggestion("E3030", "Variante inconnue '" + mem->membre + "' pour l'énumération '" + ot->nom + "'.",
                                            mem->loc, mem->membre, vcands);
                return ot;
            }
            std::string owner;
            if (SymbolEntry* f = chercherChamp(ot->nom, mem->membre, &owner)) {
                if (f->estPrive && owner != classeCourante_) {
                    res_.diags.erreur("E3007", "L'attribut privé '" + mem->membre + "' de '" + owner + "' n'est pas accessible ici.", mem->loc);
                }
                enregistrerRef(mem->membre, mem->loc, *f);
                return f->type;
            }
            if (SymbolEntry* m = chercherMethode(ot->nom, mem->membre, &owner)) {
                if (m->estPrive && owner != classeCourante_) {
                    res_.diags.erreur("E3007", "La méthode privée '" + mem->membre + "' de '" + owner + "' n'est pas accessible ici.", mem->loc);
                }
                enregistrerRef(mem->membre, mem->loc, *m);
                return m->type;
            }
            if (res_.interfaces.count(ot->nom)) {
                auto& im = res_.interfaces[ot->nom];
                auto mit = im.methodes.find(mem->membre);
                if (mit != im.methodes.end()) return makeFonctionType({}, resoudreType(mit->second.typeRetour));
                std::vector<std::string> cands{"vers_texte"};
                for (const auto& kv : im.methodes) cands.push_back(kv.first);
                ajouterErreurAvecSuggestion("E3038", "L'interface '" + ot->nom + "' ne déclare pas la méthode '" + mem->membre + "'.",
                                            mem->loc, mem->membre, cands);
                return makeType(TypeKind::Inconnu);
            }
            if (res_.classes.count(ot->nom)) {
                std::vector<std::string> cands{"vers_texte"};
                std::string cur = ot->nom;
                int guard = 0;
                while (!cur.empty() && guard++ < 64 && res_.classes.count(cur)) {
                    const auto& cm = res_.classes[cur];
                    for (const auto& kv : cm.champs) cands.push_back(kv.first);
                    for (const auto& kv : cm.methodes) cands.push_back(kv.first);
                    cur = cm.parent;
                }
                ajouterErreurAvecSuggestion("E3038", "La classe ou structure '" + ot->nom + "' ne possède pas de membre '" + mem->membre + "'.",
                                            mem->loc, mem->membre, cands);
                return makeType(TypeKind::Inconnu);
            }
        }
        if (ot->kind == TypeKind::Resultat || ot->kind == TypeKind::Option) {
            if (mem->membre == "est_succes" || mem->membre == "est_echec" || mem->membre == "est_erreur" ||
                mem->membre == "est_quelque" || mem->membre == "est_aucun") {
                return makeFonctionType({}, makeType(TypeKind::Booleen));
            }
            if (mem->membre == "deballer" || mem->membre == "deballer_ou" ||
                mem->membre == "deballer_ou_calculer" || mem->membre == "attendre_valeur") {
                return makeFonctionType({}, !ot->args.empty() ? ot->args[0] : makeType(TypeKind::Inconnu));
            }
            if (mem->membre == "deballer_erreur") {
                return makeFonctionType({}, ot->args.size() >= 2 ? ot->args[1] : makeType(TypeKind::Inconnu));
            }
            if (mem->membre == "transformer" || mem->membre == "transformer_erreur" || mem->membre == "et_puis") {
                return makeFonctionType({}, ot->kind == TypeKind::Resultat ? makeResultatType() : makeOptionType());
            }
            if (mem->membre == "nom" || mem->membre == "variante") return makeType(TypeKind::Texte);
            if (mem->membre == "valeur" || mem->membre == "valeurs") return makeType(TypeKind::Inconnu);
            static const std::vector<std::string> cands{
                "est_succes", "est_echec", "est_erreur", "est_quelque", "est_aucun",
                "deballer", "attendre_valeur", "deballer_ou", "deballer_ou_calculer",
                "deballer_erreur", "transformer", "transformer_erreur", "et_puis", "vers_texte"
            };
            ajouterErreurAvecSuggestion("E3038", "Le type '" + ot->toString() + "' ne possède pas de membre '" + mem->membre + "'.",
                                        mem->loc, mem->membre, cands);
            return makeType(TypeKind::Inconnu);
        }
        if (ot->kind == TypeKind::Erreur) {
            if (mem->membre == "type" || mem->membre == "message" || mem->membre == "fichier" || mem->membre == "trace")
                return makeType(TypeKind::Texte);
            if (mem->membre == "ligne") return makeType(TypeKind::Entier);
            static const std::vector<std::string> cands{"type", "message", "fichier", "trace", "ligne", "vers_texte"};
            ajouterErreurAvecSuggestion("E3038", "Une erreur ne possède pas de membre '" + mem->membre + "'.",
                                        mem->loc, mem->membre, cands);
            return makeType(TypeKind::Inconnu);
        }
        if (ot->kind == TypeKind::Liste) {
            if (mem->membre == "filtrer" || mem->membre == "copier") return makeFonctionType({}, ot);
            if (mem->membre == "transformer") return makeFonctionType({}, makeListeType());
            if (mem->membre == "joindre") return makeFonctionType({}, makeType(TypeKind::Texte));
            if (mem->membre == "longueur" || mem->membre == "indice") return makeFonctionType({}, makeType(TypeKind::Entier));
            if (mem->membre == "contient" || mem->membre == "supprimer") return makeFonctionType({}, makeType(TypeKind::Booleen));
            if (mem->membre == "ajouter" || mem->membre == "inserer" || mem->membre == "vider" ||
                mem->membre == "inverser" || mem->membre == "trier") return makeFonctionType({}, makeType(TypeKind::Nul));
            if (mem->membre == "retirer" || mem->membre == "depiler" || mem->membre == "reduire")
                return makeFonctionType({}, makeType(TypeKind::Inconnu));
            static const std::vector<std::string> cands{
                "longueur", "ajouter", "inserer", "retirer", "depiler", "supprimer", "contient",
                "indice", "vider", "copier", "inverser", "trier", "joindre", "filtrer", "transformer", "reduire", "vers_texte"
            };
            ajouterErreurAvecSuggestion("E3038", "Le type 'liste' ne possède pas de méthode '" + mem->membre + "'.",
                                        mem->loc, mem->membre, cands);
            return makeType(TypeKind::Inconnu);
        }
        if (ot->kind == TypeKind::Texte) {
            if (mem->membre == "decouper" || mem->membre == "caracteres") return makeFonctionType({}, makeListeType(makeType(TypeKind::Texte)));
            if (mem->membre == "contient" || mem->membre == "commence_par" || mem->membre == "finit_par" || mem->membre == "est_numerique")
                return makeFonctionType({}, makeType(TypeKind::Booleen));
            if (mem->membre == "longueur" || mem->membre == "trouver") return makeFonctionType({}, makeType(TypeKind::Entier));
            if (mem->membre == "majuscules" || mem->membre == "minuscules" || mem->membre == "nettoyer" ||
                mem->membre == "nettoyer_gauche" || mem->membre == "nettoyer_droite" || mem->membre == "remplacer" ||
                mem->membre == "joindre" || mem->membre == "inverser" || mem->membre == "formater")
                return makeFonctionType({}, makeType(TypeKind::Texte));
            static const std::vector<std::string> cands{
                "longueur", "majuscules", "minuscules", "nettoyer", "nettoyer_gauche", "nettoyer_droite",
                "contient", "commence_par", "finit_par", "trouver", "remplacer", "decouper", "joindre",
                "caracteres", "inverser", "est_numerique", "formater", "vers_texte"
            };
            ajouterErreurAvecSuggestion("E3038", "Le type 'texte' ne possède pas de méthode '" + mem->membre + "'.",
                                        mem->loc, mem->membre, cands);
            return makeType(TypeKind::Inconnu);
        }
        if (ot->kind == TypeKind::Dictionnaire) {
            if (mem->membre == "cles" || mem->membre == "valeurs" || mem->membre == "paires") return makeFonctionType({}, makeListeType());
            if (mem->membre == "contient" || mem->membre == "supprimer") return makeFonctionType({}, makeType(TypeKind::Booleen));
            if (mem->membre == "longueur") return makeFonctionType({}, makeType(TypeKind::Entier));
            if (mem->membre == "copier") return makeFonctionType({}, ot);
            // Note: les dictionnaires autorisent aussi l'accès par attribut aux clés (ex. reponse.succes, reponse.json())
        }
        if (ot->kind == TypeKind::Ensemble) {
            if (mem->membre == "union" || mem->membre == "intersection" || mem->membre == "difference") return makeFonctionType({}, ot);
            if (mem->membre == "contient" || mem->membre == "supprimer") return makeFonctionType({}, makeType(TypeKind::Booleen));
            if (mem->membre == "longueur") return makeFonctionType({}, makeType(TypeKind::Entier));
            if (mem->membre == "ajouter" || mem->membre == "vider") return makeFonctionType({}, makeType(TypeKind::Nul));
            static const std::vector<std::string> cands{
                "longueur", "ajouter", "supprimer", "contient", "union", "intersection", "difference", "vider", "vers_texte"
            };
            ajouterErreurAvecSuggestion("E3038", "Le type 'ensemble' ne possède pas de méthode '" + mem->membre + "'.",
                                        mem->loc, mem->membre, cands);
            return makeType(TypeKind::Inconnu);
        }
        if (ot->kind == TypeKind::Tuple) {
            if (mem->membre == "longueur") return makeFonctionType({}, makeType(TypeKind::Entier));
            if (mem->membre == "contient") return makeFonctionType({}, makeType(TypeKind::Booleen));
            static const std::vector<std::string> cands{"longueur", "contient", "vers_texte"};
            ajouterErreurAvecSuggestion("E3038", "Le type 'tuple' ne possède pas de méthode '" + mem->membre + "'.",
                                        mem->loc, mem->membre, cands);
            return makeType(TypeKind::Inconnu);
        }
        if (ot->kind == TypeKind::Entier || ot->kind == TypeKind::Decimal || ot->kind == TypeKind::Nombre ||
            ot->kind == TypeKind::Booleen || ot->kind == TypeKind::Nul) {
            static const std::vector<std::string> cands{"vers_texte"};
            ajouterErreurAvecSuggestion("E3038", "Le type '" + ot->toString() + "' ne possède pas de membre '" + mem->membre + "'.",
                                        mem->loc, mem->membre, cands);
            return makeType(TypeKind::Inconnu);
        }
        return makeType(TypeKind::Inconnu);
    }

    if (auto app = std::dynamic_pointer_cast<AppelExpr>(expr)) {
        std::vector<TypePtr> argTypes;
        for (const auto& a : app->args) argTypes.push_back(verifierExpr(a.valeur));

        auto estTypeNonAppelable = [](const TypePtr& t) -> bool {
            if (!t) return false;
            switch (t->kind) {
                case TypeKind::Module:
                case TypeKind::Entier:
                case TypeKind::Decimal:
                case TypeKind::Nombre:
                case TypeKind::Texte:
                case TypeKind::Booleen:
                case TypeKind::Liste:
                case TypeKind::Dictionnaire:
                case TypeKind::Tuple:
                case TypeKind::Ensemble:
                case TypeKind::Nul:
                case TypeKind::Resultat:
                case TypeKind::Option:
                case TypeKind::Erreur:
                    return true;
                default:
                    return false;
            }
        };

        // Track resource closing calls & concurrency risks + validate stdlib module member arity
        if (auto mem = std::dynamic_pointer_cast<MembreExpr>(app->cible)) {
            if (auto oid = std::dynamic_pointer_cast<IdentExpr>(mem->objet)) {
                if (mem->membre == "fermer") {
                    ressourcesFermees_.insert(oid->nom);
                } else if (oid->nom == "reseau" && (mem->membre == "fermer_serveur" || mem->membre == "ws_fermer") &&
                           !app->args.empty()) {
                    if (auto aid = std::dynamic_pointer_cast<IdentExpr>(app->args[0].valeur)) {
                        ressourcesFermees_.insert(aid->nom);
                    }
                } else if (oid->nom == "concurrence" && mem->membre == "lancer" && !app->args.empty()) {
                    if (auto lam = std::dynamic_pointer_cast<LambdaExpr>(app->args[0].valeur)) {
                        verifierRisqueConcurrence(lam, app->loc);
                    }
                }
                // Check stdlib module member arity & non-callable constant calls (e.g. math.PI())
                if (SymbolEntry* msym = chercherModule(oid->nom)) {
                    auto mit = res_.modulesExports.find(msym->type->nom);
                    if (mit != res_.modulesExports.end()) {
                        auto sit = mit->second.find(mem->membre);
                        if (sit != mit->second.end()) {
                            const auto& expSym = sit->second;
                            if (expSym.kind == SymbolKind::Constante) {
                                res_.diags.erreur("E3037", "Impossible d'appeler la constante '" + oid->nom + "." + mem->membre +
                                                  "' comme une fonction.", app->loc);
                            } else if (expSym.kind == SymbolKind::Fonction &&
                                       (app->args.size() < expSym.minArgs || app->args.size() > expSym.maxArgs)) {
                                res_.diags.erreur("E3032", "Nombre d'arguments incorrect pour '" + oid->nom + "." + mem->membre +
                                                  "' : reçu " + std::to_string(app->args.size()) + ", attendu entre " +
                                                  std::to_string(expSym.minArgs) + " et " + std::to_string(expSym.maxArgs) + ".", app->loc);
                            }
                        }
                    }
                }
            }
        }

        // Direct call to known identifier: validate callability, arity & special builtins
        if (auto id = std::dynamic_pointer_cast<IdentExpr>(app->cible)) {
            if (id->nom == "Succes" && argTypes.size() == 1) {
                return makeResultatType(argTypes[0], makeType(TypeKind::Inconnu));
            }
            if (id->nom == "Echec" && argTypes.size() == 1) {
                return makeResultatType(makeType(TypeKind::Inconnu), argTypes[0]);
            }
            if (id->nom == "Quelque" && argTypes.size() == 1) {
                return makeOptionType(argTypes[0]);
            }
            if (id->nom == "Aucun" && argTypes.empty()) {
                return makeOptionType(makeType(TypeKind::Inconnu));
            }
            SymbolEntry* sym = chercher(id->nom);
            if (!sym) {
                ajouterErreurAvecSuggestion("E3031", "Fonction ou classe inconnue : '" + id->nom + "'.",
                                            id->loc, id->nom, nomsVisibles());
                return makeType(TypeKind::Inconnu);
            }
            enregistrerRef(id->nom, id->loc, *sym);
            if (sym->kind == SymbolKind::Module) {
                res_.diags.erreur("E3037", "Impossible d'appeler le module '" + id->nom +
                                  "' comme une fonction. Utilisez '" + id->nom + ".<fonction>(...)' ou une conversion explicite.", app->loc);
                return makeType(TypeKind::Inconnu);
            }
            if (sym->kind == SymbolKind::Fonction || sym->kind == SymbolKind::Classe || sym->kind == SymbolKind::Structure) {
                if (sym->maxArgs > 0 || sym->minArgs > 0) {
                    if (app->args.size() < sym->minArgs || app->args.size() > sym->maxArgs) {
                        res_.diags.erreur("E3032", "Nombre d'arguments incorrect pour '" + id->nom + "' : reçu " +
                                          std::to_string(app->args.size()) + ", attendu entre " +
                                          std::to_string(sym->minArgs) + " et " + std::to_string(sym->maxArgs) + ".", app->loc);
                    }
                }
                if (id->nom == "longueur" && argTypes.size() == 1) {
                    auto k = argTypes[0]->kind;
                    if (k != TypeKind::Texte && k != TypeKind::Liste && k != TypeKind::Dictionnaire &&
                        k != TypeKind::Tuple && k != TypeKind::Ensemble && k != TypeKind::Inconnu) {
                        res_.diags.erreur("E3033", "longueur() attend un texte ou une collection.", app->loc);
                    }
                }
                if (sym->kind == SymbolKind::Classe || sym->kind == SymbolKind::Structure) {
                    return makeType(TypeKind::Classe, sym->nom);
                }
                if (sym->type && sym->type->kind == TypeKind::Fonction) {
                    // Check parameter types when statically annotated
                    for (size_t i = 0; i < argTypes.size() && i < sym->type->args.size(); ++i) {
                        if (app->args[i].nom.empty() && !typesCompatibles(sym->type->args[i], argTypes[i])) {
                            res_.diags.erreur("E3034", "Argument #" + std::to_string(i + 1) + " incompatible pour '" + id->nom +
                                              "' : attendu " + sym->type->args[i]->toString() + ", obtenu " + argTypes[i]->toString() + ".", app->args[i].loc);
                        }
                    }
                    return sym->type->retour ? sym->type->retour : makeType(TypeKind::Inconnu);
                }
            }
            if (sym->type && sym->type->kind == TypeKind::Fonction && sym->type->retour) {
                return sym->type->retour;
            }
            if (sym->kind == SymbolKind::Variable || sym->kind == SymbolKind::Constante || sym->kind == SymbolKind::Parametre) {
                if (sym->type && (estTypeNonAppelable(sym->type) || sym->type->kind == TypeKind::Classe)) {
                    res_.diags.erreur("E3037", "Impossible d'appeler '" + id->nom + "' de type '" +
                                      sym->type->toString() + "' : cette valeur n'est pas appelable.", app->loc);
                    return makeType(TypeKind::Inconnu);
                }
            }
            return makeType(TypeKind::Inconnu);
        }

        TypePtr ct = verifierExpr(app->cible);
        if (ct->kind == TypeKind::Fonction && ct->retour) return ct->retour;
        if (estTypeNonAppelable(ct)) {
            res_.diags.erreur("E3037", "Impossible d'appeler une expression de type '" + ct->toString() + "' : valeur non appelable.", app->loc);
        }
        return makeType(TypeKind::Inconnu);
    }

    if (auto lam = std::dynamic_pointer_cast<LambdaExpr>(expr)) {
        TypePtr prevRet = retourCourant_;
        retourCourant_ = resoudreType(lam->typeRetour);
        ++profondeurFonction_;
        pushScope();
        std::vector<TypePtr> ptypes;
        for (const auto& p : lam->params) {
            TypePtr pt = resoudreType(p.type);
            ptypes.push_back(pt);
            definir({p.nom, SymbolKind::Parametre, pt, false, false, p.loc, "Paramètre " + p.nom});
        }
        TypePtr inferredRet = retourCourant_;
        if (lam->exprCorps) {
            TypePtr et = verifierExpr(lam->exprCorps);
            if (inferredRet->kind == TypeKind::Inconnu) inferredRet = et;
        } else {
            verifierBloc(lam->blocCorps);
        }
        popScope();
        --profondeurFonction_;
        retourCourant_ = prevRet;
        return makeFonctionType(std::move(ptypes), inferredRet);
    }

    if (auto sup = std::dynamic_pointer_cast<SuperExpr>(expr)) {
        if (classeCourante_.empty()) {
            res_.diags.erreur("E3035", "'super' ne peut être utilisé qu'à l'intérieur d'une classe.", sup->loc);
        } else if (res_.classes[classeCourante_].parent.empty()) {
            res_.diags.erreur("E3036", "La classe '" + classeCourante_ + "' n'a pas de classe parente.", sup->loc);
        }
        for (const auto& a : sup->args) verifierExpr(a.valeur);
        return makeType(TypeKind::Inconnu);
    }

    if (auto att = std::dynamic_pointer_cast<AttendreExpr>(expr)) {
        (void)verifierExpr(att->valeur);
        return makeType(TypeKind::Inconnu);
    }

    if (auto ter = std::dynamic_pointer_cast<TernaireExpr>(expr)) {
        TypePtr ct = verifierExpr(ter->condition);
        if (ct->kind != TypeKind::Booleen && ct->kind != TypeKind::Inconnu) {
            res_.diags.erreur("E3008", "La condition d'une expression ternaire doit être booléenne.", ter->loc);
        }
        TypePtr tv = verifierExpr(ter->siVrai);
        TypePtr tf = verifierExpr(ter->siFaux);
        return typesCompatibles(tv, tf) ? tv : makeType(TypeKind::Inconnu);
    }

    return makeType(TypeKind::Inconnu);
}

} // namespace hexal
