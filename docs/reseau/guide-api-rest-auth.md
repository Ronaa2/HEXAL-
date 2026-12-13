# Guide Réseau 3.0, API REST, Authentification & XML — HEXAL 3.0.0

---

## 1. Client HTTP/HTTPS Avancé (`reseau`)

HEXAL 3.0 prend en charge tous les verbes HTTP (`get`, `post`, `put`, `patch`, `supprimer`, `head`, `options`, `requete`) avec TLS système (WinHTTP sous Windows / libcurl sous Unix), paramètres nommés et réponses ergonomiques :

```hexal
importer reseau

variable rep = reseau.post(
    "https://api.exemple.org/v1/articles",
    json = {"titre": "HEXAL 3.0", "publie": vrai},
    params = {"lang": "fr"},
    cookies = {"session": "abc123"},
    entetes = {"Authorization": "Bearer " + jeton},
    timeout_ms = 5000,
    retries = 2,
    lever_erreur = faux
)

si rep.succes alors
    afficher(rep.json())
sinon
    afficher("Erreur HTTP :", rep.statut, rep.erreur)
fin
```

### Primitives Bas Niveau (WebSocket, TCP, UDP, DNS)
- **WebSocket RFC 6455** : `reseau.ws_connecter(url)`, `ws_envoyer`, `ws_recevoir`, `ws_fermer`.
- **TCP natif** : `reseau.tcp_ecouter(port)`, `srv.accepter()`, `reseau.tcp_connecter(hote, port)`, `sock.envoyer(donnees)`, `sock.recevoir(taille)`, `sock.fermer()`.
- **UDP natif** : `reseau.udp_creer(port)`, `udp.envoyer(hote, port, donnees)`, `udp.recevoir(taille)`.
- **DNS natif** : `reseau.resoudre_dns("localhost") -> liste`.

---

## 2. Serveur API REST Natif (`serveur`)

```hexal
importer serveur

variable app = serveur.creer()

# Middleware global (retourne nul pour poursuivre, ou une réponse pour court-circuiter)
app.utiliser(fonction(req)
    si req["chemin"].commence_par("/prive") alors
        retourner serveur.reponse_erreur("Accès refusé", 403)
    fin
    retourner nul
fin)

app.get("/api/produits/:id", fonction(req)
    retourner serveur.reponse_json({
        "id": req["params"]["id"],
        "filtre": req["parametres"].obtenir("tri", "asc")
    })
fin)

app.post("/api/produits", fonction(req)
    # req["donnees"] contient automatiquement le JSON décodé du corps de la requête
    retourner serveur.reponse_json({"cree": req["donnees"]}, 201)
fin)

app.lancer(port = 8080)
```

---

## 3. Authentification & Secrets (`auth`)

- **JWT HS256 (RFC 7519)** :
  - `auth.jwt_creer(charge, secret, expiration_s = 3600) -> texte`
  - `auth.jwt_verifier(jeton, secret) -> {valide, entete, charge, erreur}` (comparaison en temps constant + vérification `exp`)
  - `auth.jwt_decoder(jeton) -> {entete, charge}`
- **OAuth 2.0 & OpenID Connect PKCE S256 (RFC 7636)** :
  - `auth.pkce_generer() -> {verifieur, defi, methode: "S256"}`
  - `auth.oauth2_url_autorisation(url_base, client_id, redirect_uri, scopes, etat, code_challenge)`
- **Gestion sûre des secrets** :
  - `auth.secret_env("MA_CLE_API", obligatoire = vrai)` — ne stockez jamais de clés en clair dans le code source.
  - `auth.masquer_secret(valeur)` — masque une clé avant journalisation (`"hx_...cdef"`).

---

## 4. Analyse & Sérialisation XML 1.0 (`xml`)

- `xml.analyser(texte) -> {balise, attributs, texte, enfants}` (décodage des entités `&lt;`, `&gt;`, `&amp;`, `&quot;`, `&apos;` et sections `CDATA`).
- `xml.serialiser(noeud, indenter = faux) -> texte`
- `xml.chercher(noeud, balise)` / `xml.chercher_tout(noeud, balise)`.
