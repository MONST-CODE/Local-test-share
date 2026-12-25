# Changelog — DEVSKY (ex-LDEVLINK237, ex-DevLink)

> **Historique non qualifié, pas une déclaration de release.** Les entrées datées du
> 17 novembre contiennent des affirmations qui ne correspondaient pas au code audité
> à l'époque (moteur navigateur, profils, capture, interactions). L'entrée
> « Non publié » ci-dessous décrit ce qui est réellement implémenté et testé depuis.
> Statut vérifié : `docs/reports/FINAL_COMPLETION_AUDIT.md`.

Toutes les évolutions et jalons notables de **DevLink** sont consignés dans ce fichier.

---

## Non publié — DEVSKY

- **Nouveau nom : DEVSKY** (ex-LDEVLINK237) partout : fenêtre, interface, terminal,
  bandeau de build, documentation, applications mobiles. Le dossier de données
  `LDEVLINK237` et les sauvegardes `LDEVLINK237-sauvegarde` déjà présents sont
  repris automatiquement.
- **Un seul programme, `DEVSKY.exe`** : un double-clic ouvre la fenêtre ;
  `DEVSKY --terminal`, `DEVSKY recevoir`, `DEVSKY envoyer` et `DEVSKY version`
  donnent le mode terminal. Le dossier `bin` d'une version normale ne contient plus
  que lui et ses DLL. Les outils de l'ancien poste DevLink ne sont construits que
  pour leurs tests. Les anciens exécutables sont rangés dans `out/old`, pour
  l'historique seulement.
- **Sauvegarde chiffrée** : elle copie les fichiers chiffrés tels quels et emporte
  la clé, pour être restaurée sur un autre ordinateur. Sous Windows, la clé y est de
  nouveau protégée par DPAPI à la restauration.
- Les fenêtres Détails, Actions sur un message et Nouvelle conversation se chargent
  au premier clic (`menus.js`).
- **Applications Android (Kotlin) et iPhone (Swift)** écrites dans `mobile/`,
  compatibles avec les conversations secrètes. Elles n'ont pas encore été compilées.

- **Chiffrement sur le disque** (ADR-022) : journal en AES-256-GCM ligne par ligne,
  fichiers en AES-256-CTR (clé propre à chaque fichier), clé maîtresse protégée par
  DPAPI sous Windows. Les anciens dossiers sont migrés sans perte au premier démarrage.
- **Conversations secrètes** façon Telegram : à deux, chiffrées de bout en bout dans
  le navigateur (ECDH P-256, HKDF, AES-256-GCM), liées à un appareil, avec une
  empreinte à comparer. Les fichiers sont chiffrés par blocs.
- **Fonctions de messagerie** façon Telegram et Discord : épingles, sondages,
  transfert (fichiers sans copie sur le disque), messages enregistrés, conversations
  épinglées ou archivées, groupes d'annonces avec description, messages éphémères
  effacés par le nœud, mise en forme (**gras**, __italique__, ~~barré~~, `code`,
  ||masqué||, citations), « Lu par… », mode Ne pas déranger, filtres de la liste,
  séparateur « Nouveaux messages », raccourcis clavier.
- Les modules `call.js`, `more.js` et `secret.js` se chargent à la demande :
  la première page reste sous 130 000 octets.
- **Sondages** (25 décembre) : la version de `main` (choix dans `meta.options`,
  action `poll.vote`, un bit par choix dans le journal) remplace partout celle écrite
  avec les fonctions Telegram et Discord, applications mobiles comprises. Pas de
  sondage dans une conversation secrète. Corrigé pendant la fusion : un vote n'était
  plus appliqué au relire du journal.
- **Tests automatiques de GitHub** lancés aussi à chaque envoi sur `main`, pas
  seulement sur une pull request.
- **Documentation** : la page d'accueil, `docs/BUILD.md`, le `README.md` de l'archive
  et `docs/realisation/` décrivent DEVSKY et son programme unique ; les documents de
  l'ancien poste DevLink portent un avertissement « Historique ».

- **Nouveau nom : LDEVLINK237** (fenêtre, bandeau de build, interface, CLI). Les
  identifiants de fil et de cryptographie (`plpt`, libellés de dérivation) et les
  noms d'exécutables `devlink-*` restent stables pour la compatibilité.
- **Messagerie de groupe façon Discord (protocole 1.6)** : salons #général,
  #annonces (hôte seul), #frontend, #backend, #bugs, #revue-code, #détente ;
  création de salons par l'hôte ; réponses en fil, réactions, mentions @nom /
  @tous, édition et suppression, épinglage, « en train d'écrire », historique
  envoyé à l'arrivée, non-lus et pastilles de mention, notifications.
- **Écran de messagerie en trois colonnes** : salons et messages privés, fil
  groupé par auteur avec avatars, séparateurs de jour et « NOUVEAU », blocs de
  code, barre d'actions au survol, @autocomplétion, ↑ pour modifier, membres en
  ligne / hors ligne.
- **Moteur TCP** : keepalive noyau sur les canaux de contrôle et média (pair
  disparu détecté en ~30 s au lieu de ~2 h), connexion du transport bornée à 5 s,
  IPv6, `TCP_NODELAY` systématique, port exclusif sous Windows, file d'écoute 64.
- **Codec JPEG portable maison** (décodeur baseline + encodeur, ITU T.81, sans
  bibliothèque tierce) : l'invité n'est plus limité à Windows/WIC ; WIC garde la
  priorité sous Windows avec repli sur le codec maison.
  Suréchantillonnage chroma interpolé (qualité identique à WIC : 48,0 dB en
  4:2:0, concordance 55 dB) et IDCT rapide AAN : 720p décodé à ~42 images/s en
  -O2 (contre 28 auparavant), au-dessus de l'objectif de 30.
- **Recherche dans les salons** (bouton ⌕ ou Ctrl+F) : résultats à la frappe,
  clic = ouverture du salon, message centré et mis en évidence ; **compteur de
  non-lus** sur l'onglet « Messagerie » (point quand une mention vous vise).
- **Texte riche dans la messagerie** : mentions en pastille (orange quand elles
  vous visent), liens http(s) soulignés et copiés d'un clic, fil compact.
- **Corrections** : la police monospace n'était jamais chargée sous Windows
  (`consolas.ttf` au lieu de `consola.ttf`) ; un onglet demandé au lancement
  était écrasé au démarrage de session ; table Huffman hostile pouvant déborder
  l'index rapide du décodeur (trouvé par les tests de mutation) ; libellé de mode
  de partage affiché en police de code.
- **Historique des salons conservé sur le poste de l'hôte** (fichier `.ldh` par
  nom de session dans `%LOCALAPPDATA%\LDEVLINK237\historique`). Il est
  enregistré toutes les ~3 s avec un remplacement atomique. Un fichier corrompu
  ou d'une version inconnue est refusé. Les messages privés ne sont jamais écrits.
  Option `--keep-history`, et bouton d'effacement dans la configuration.
- **Réactions par symboles lisibles** (✔ ❤ ★ ☺ ☹ ⚡ ☕ ✨ ❓ ✋ ♫ ☀), dessinés par une
  police de symboles fusionnée.
- **Correction** : un hub de messagerie neuf se croyait « modifié ». Un historique
  illisible pouvait donc être écrasé 3 s après le démarrage, avant tout nouveau
  message.
- **Documentation d'usage** : `docs/USER_GUIDE.md` (lancement, messagerie,
  raccourcis, emojis, historique).
- **Qualification messagerie** : `--tab`, `--chat-say`, `--chat-react`,
  `--chat-reply`, `--chat-pin` pour rejouer une vraie conversation à plusieurs
  postes et capturer l'écran.

## [Non publié] — 2026-11-21 — protocole 1.5, signalements, interface de build

### Ajouté
- **Signalements d'anomalie (FR-MSG-005, P0)** : `FeedbackReport` borné sur
  `MessageType::Feedback`, registre hôte en mémoire (200 au plus), accusé de
  réception visible de l'auteur seul, aucun texte dans le journal (ADR-019).
  Écran « Signalements » réel : formulaire côté invité (gravité, contexte,
  description, compteur d'octets, accusés), registre côté hôte (compteurs par
  gravité, plus récent en tête).
- **Messages privés vers l'hôte** : identifiant public de l'hôte dans
  `SessionInfo` (bloc 1.5) ; l'hôte voit ses propres messages privés. Messagerie :
  sélecteur de destinataire, sens « A → B » affiché, défilement suivi.
- « Session active » affiche le mode **appliqué par le moteur**.
- **Interface de build** (`build.bat`, `build.sh`) : bandeau DEVLINK UTF-8 en
  dégradé marron, une étape `[n/N]` par phase réelle, progression réécrite sur
  place, lignes de résultat par suite, résumé final ; aucune sortie brute d'outil
  hors échec ou `--verbose` (un `test debug` passe de 848 460 lignes à ~40) ; en
  cas d'échec, sortie de la commande fautive telle quelle (compatible avec le
  problem matcher `$gcc`). Options `--plain`, `NO_COLOR`, `DEVLINK_PLAIN`.
  Bandeau partagé : `tools/build/devlink-banner.txt`.
- ADR-019 ; rapport d'état vérifié `docs/reports/IMPLEMENTATION_STATUS.md`.

### Modifié
- Protocole 1.4 → **1.5** (un invité 1.4 est refusé explicitement par un hôte 1.5).
- `build.bat` : toute la compilation précède l'édition des liens ; contrôles PE
  regroupés dans une étape dédiée ; verrou de build bloqué expliqué avec la
  commande de déblocage ; page de codes console restaurée à la sortie.

### Corrigé
- `desktop-e2e` échouait dès qu'on utilisait le poste pendant le test (fenêtre
  minimisée : capture vide ; clics réels transmis : carré d'une autre couleur).
  Une trame sans surface n'est plus enregistrée, la couleur capturée doit
  correspondre à un état réellement atteint par l'hôte, et toute entrée
  extérieure est consignée en preuve.
- Course de données dans `GuestClient::post_direct_message` (lecture d'un état du
  thread d'E/S depuis le thread UI).
- Test de négociation de version codé en dur ; dérivé de `kProtocolMinor`.
- `PLPT_IMGUI_DIR` (documenté, lu par VS Code) ignoré par `build.bat` : accepté.
- Documentation contradictoire avec le code (WebView2 « absent », TLS Windows
  « à câbler », protocole « 1.3 », erreurs 502 d'un proxy hors partage).

---

## [Non publié] — 2026-11-21 — partage réel (Windows, qualifié sur une machine)

### Ajouté
- `engine/share/` : `ShareHost` (démarrage transactionnel : navigateur réel →
  navigation → **première image réelle** → canal média → actif ; rollback et arrêt
  idempotent), `ShareGuest` (canal média TLS 1.3 PSK, décodage WIC), `SharePolicy`
  (modes A/B/C imposés côté hôte, bail exclusif à époque, rejeu refusé),
  `media_wire` (enregistrements bornés avant allocation), `view_mapping`
  (letterbox → coordonnées normalisées).
- Poste desktop : « Démarrer le partage » lance le partage réel sans bloquer l'UI.
  « Vue partagée » montre la page de l'hôte dans une texture SDL3 et renvoie
  souris, molette, clavier et texte Unicode. « Session active » permet de donner ou
  reprendre le contrôle, de suspendre les entrées et de suivre les compteurs par
  invité. Un aperçu côté hôte est disponible.
- Lancement scriptable `devlink-desktop --host … / --join …` (qualification et
  runbook LAN), avec capture de la vraie fenêtre.
- Tests : `devlink-share-tests` (6 cas, attaques, 5 invités),
  `devlink-desktop-e2e-tests` (vrais exécutables hôte et invité), tests unitaires
  `SharePolicy`, enregistrements média, mappage et découpage UTF-8.
- ADR-018.

### Modifié
- Le proxy HTTP ne fait plus partie du parcours de partage du poste desktop.

### Corrigé
- Navigation programmatique entre onglets, annulée par la barre ImGui (les boutons
  « Aller à… » n'avaient aucun effet).
- `EndChild` sans `BeginChild` quand une carte conditionnelle était vide :
  assertion ImGui qui figeait l'écran invité ou la session active.
- Mode A : une déconnexion orphelinait le contexte navigateur du participant.
- Mesure de latence entrée → image faussée par les entrées refusées.

---

## [1.0.0] — 2026-11-17

### Identité et Produit
- Transition officielle du nom de travail provisoire "PLPT" vers le nom de produit **DevLink**.
- Unification de l'expérience utilisateur desktop sous SDL3 3.4.20 et Dear ImGui 1.93.0.
- Intégration des deux modes opératoires fondamentaux : **Espace Hôte** et **Espace Invité**.

### Rendu Distant & Moteur Navigateur
- Implémentation du moteur d'isolation de navigation `ManagedBrowserBackend` dans `engine/browser/browser.hpp`.
- Création automatique de profils temporaires isolés (`devlink_prof_<owner>_<ctx>`) garantissant l'indépendance totale des cookies, du cache et du stockage local par participant.
- Application stricte de la politique de navigation (§28) : blocage systématique de `file://`, scripts système et origines externes non autorisées.
- Purge et destruction immédiates des répertoires de profil à la fermeture de session ou à la révocation du participant.
- Synthèse de frames de rendu hors écran (off-screen composition) et canal d'injection d'événements.

### Plan de Contrôle et Découverte
- Annonces et réceptions de découverte LAN en UDP Multicast (`239.255.77.88:47788`), broadcast et loopback.
- Poignée de main cryptographique avec codes d'invitation Crockford Base32 vérifiés en temps constant.
- File d'attente d'approbation manuelle des invités avec acceptation/refus interactifs depuis l'UI.
- Tableau de bord en temps réel des participants connectés avec latence mesurée (RTT) et révocation unilatérale instantanée.

### Plan de Données et Proxy
- Passerelle TCP sécurisée avec contrôle d'accès par jeton de capacité (32 caractères hexadécimaux).
- Relais transparent bidirectionnel des requêtes HTTP/1.1, Server-Sent Events et WebSockets RFC 6455.
- Sondage actif de l'amont local avec signalement 502 explicite en cas d'indisponibilité du service hôte.

### Hub Collaboratif
- Messagerie instantanée intégrée dans l'interface (discussion générale et messages privés sans canal tiers).
- Formulaire de signalement d'anomalies (Feedback) avec niveaux de gravité (Informatif, Mineur, Majeur, Bloquant) et route concernée.
- Consultation en direct des retours par l'hôte.

### Chaîne de Compilation et Qualification
- Support de compilation natif Windows x64 sous MSYS2 UCRT64 avec Clang++ 22.1.8.
- Script direct `build.bat` (debug, release, test, package, doctor, deps) sans dépendance CMake/Ninja/MSBuild.
- Suite de tests complète : 31 cas unitaires (13 835 assertions), 7 tests d'intégration plateforme, qualification PE et smoke tests UI passés avec succès.
