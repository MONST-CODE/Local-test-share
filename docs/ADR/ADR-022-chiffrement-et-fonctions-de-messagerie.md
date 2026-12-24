# ADR-022 — Chiffrement sur le disque, conversations secrètes et fonctions de messagerie

- **Statut :** réalisé le 24 décembre 2026, sur mandat du propriétaire (« inspire-toi de Telegram et Discord, gère le chiffrement, amène l'application à son stade final »). Qualifié sur une seule machine.
- **Complète :** ADR-020 (conversations permanentes) et ADR-021 (nœud local).

## Contexte

Le nœud gardait le journal des messages et les fichiers en clair dans son dossier de données. Toute personne ayant accès au disque, à une sauvegarde ou à une copie du dossier pouvait tout lire. Il n'existait aucune conversation que l'ordinateur hôte ne pouvait pas lire. Il manquait aussi des fonctions attendues d'une messagerie moderne : épingles, sondages, transfert, messages enregistrés, messages éphémères, groupes d'annonces, mise en forme du texte.

## Options étudiées

1. **Chiffrer toutes les conversations de bout en bout** (Signal, WhatsApp). Le nœud ne pourrait plus faire la recherche, les aperçus de notification, l'historique pour un nouvel appareil ni le nettoyage des fichiers. Il faudrait aussi un protocole de groupe (MLS) : trop lourd pour cette étape.
2. **Rien côté disque, tout de bout en bout en option.** Le cas le plus courant, un ordinateur volé ou un dossier copié, resterait ouvert.
3. **Retenue : le modèle de Telegram.** Toutes les données sont chiffrées sur le disque. Des conversations secrètes à deux, optionnelles, sont chiffrées de bout en bout et liées à un appareil.

## Décision

### Chiffrement sur le disque (`engine/node/vault.cpp`)

- Une clé maîtresse aléatoire de 32 octets est stockée dans `cle.ldv`. Sous Windows, elle est protégée par DPAPI, donc liée à la session Windows de l'hôte (en-tête `DPA1`). Ailleurs, le fichier est en `0600` (en-tête `RAW1`).
- Chaque ligne du journal est chiffrée en AES-256-GCM avec un nonce aléatoire : `~` + base64(nonce | chiffré | étiquette). Une ligne modifiée est détectée et ignorée comme une ligne abîmée.
- Les fichiers sont chiffrés en AES-256-CTR, avec une clé propre à chaque fichier dérivée par HMAC-SHA-256. Le mode CTR permet la reprise d'envoi et les lectures partielles (`Range`) sans tout déchiffrer.
- Les clés du journal et des fichiers sont dérivées de la clé maîtresse par HMAC-SHA-256, avec des libellés distincts.
- **Migration** : au premier démarrage, un journal en clair est réécrit chiffré par un fichier temporaire suivi d'un renommage. Une coupure à mi-chemin est rattrapée au démarrage suivant. Les fichiers `.bin` existants sont chiffrés en `.lfe`, puis l'original est supprimé.
- **Sauvegarde** : le journal et les fichiers sont copiés chiffrés, tels quels. La clé est copiée à côté, en clair (`RAW1`), pour qu'une sauvegarde puisse être restaurée sur un autre ordinateur ou un autre compte Windows. À la restauration, la clé est de nouveau protégée par DPAPI. Une sauvegarde est donc aussi sensible que les données elles-mêmes : la clé USB doit être gardée en lieu sûr.
- OpenSSL 3 est chargé dynamiquement, comme pour TLS. S'il manque, le coffre reste éteint et l'interface l'affiche (« Chiffrement sur le disque » dans Avancé). Un journal déjà chiffré refuse alors de s'ouvrir plutôt que de perdre des données.

### Conversations secrètes (`web/secret.js`)

- Elles se font à deux et chaque personne utilise un seul appareil. Chaque côté crée une paire ECDH P-256 dans WebCrypto. La clé privée n'est pas exportable et reste dans IndexedDB.
- Une clé AES-256-GCM est dérivée par HKDF-SHA-256. Le sel contient l'identifiant de la conversation et l'info les deux clés publiques triées. Les données associées lient chaque message à sa conversation.
- Les fichiers sont chiffrés par blocs de 64 Kio. Les données associées portent l'indice et le nombre de blocs, si bien qu'aucun bloc ne peut être retiré, déplacé ou ajouté.
- Le nœud ne reçoit que `e1.` + base64. Il vérifie que l'envoi vient de l'appareil inscrit, refuse les sondages et les transferts, et retire les métadonnées.
- Une empreinte de 8 emoji et 64 hexadécimaux, identique des deux côtés, se compare de vive voix.

### Fonctions de messagerie

Elles ont toutes été ajoutées au journal comme de nouveaux événements, sans changer les anciens.

- **Épingles** : jusqu'à 20 par conversation, posées par un administrateur dans les groupes et affichées dans un bandeau.
- **Sondages** : 2 à 10 réponses, à choix unique ou multiple. Les résultats s'affichent après son propre vote et l'auteur peut clore le sondage.
- **Transfert** : le message garde son auteur d'origine. Un fichier transféré n'est pas recopié sur le disque : les mêmes octets chiffrés sont partagés et ne sont supprimés qu'avec la dernière référence.
- **Messages enregistrés** : jusqu'à 1000, privés.
- **Rangement par personne** : épingler, archiver, mettre en silence, marquer comme lu.
- **Groupes d'annonces** : seuls les administrateurs écrivent. Le groupe peut avoir une description.
- **Messages éphémères** : de 5 secondes à 31 jours. Un fil du nœud efface les messages à l'heure, pour tout le monde.
- **Mise en forme** : **gras**, __italique__, ~~barré~~, `code`, ||masqué||, citations « > ». Les mentions de soi sont mises en valeur.
- **Autres** : « Lu par… », mode Ne pas déranger (seules les mentions passent), raccourcis clavier (Ctrl+B/I/E, Alt+↑/↓).

## Conséquences et risques, dits franchement

- **Les conversations ordinaires ne sont pas de bout en bout.** Le programme qui tourne sur l'ordinateur hôte les lit, de même que toute personne qui ouvre la session Windows de l'hôte, puisque DPAPI la déverrouille. Le chiffrement sur le disque protège contre le vol du disque, une copie du dossier, une sauvegarde ou un autre compte Windows.
- **Sous Linux, la clé est à côté des données.** Seule une copie du journal faite sans `cle.ldv` est protégée.
- **Perdre `cle.ldv` fait perdre l'historique.** Elle doit être sauvegardée avec le dossier. Une clé DPAPI ne s'ouvre que sur la même session Windows : une réinstallation de Windows la rend illisible.
- **Conversations secrètes** :
  - Elles n'apportent pas de confidentialité persistante message par message, car la clé est fixe pour la conversation.
  - Effacer les données du navigateur rend l'historique illisible.
  - L'hôte voit qui parle à qui, quand, et la taille des messages.
  - Un hôte malveillant pourrait substituer une clé publique : seule la comparaison des empreintes le détecte.
- **Ce qui n'a pas été fait** :
  - Une revue cryptographique par une personne extérieure.
  - Des groupes secrets, qui demanderaient MLS.
  - Des appels liés à l'empreinte. Un appel lancé depuis une conversation secrète fonctionne et reste chiffré par WebRTC (DTLS-SRTP), mais l'empreinte de la conversation ne le protège pas : il a le même niveau qu'un appel ordinaire.

## Tests

- `node_store_tests` : épingles, sondages, transfert avec partage des octets, enregistrés, rangement, groupe d'annonces, expiration, conversations secrètes, journal sans texte en clair, redémarrage, déchiffrement d'un fichier transféré.
- `node_test.mjs` : chaque nouvelle action est attaquée par une intruse. Le test vérifie aussi les durées et clés invalides, les doublons et le refus d'un second appareil. Il relit le journal et les fichiers sur le disque pour s'assurer qu'aucun texte n'y est lisible.
- `features_test.mjs` : deux personnes dans un vrai Edge. Le test couvre la mise en forme, un sondage voté des deux côtés, l'épingle, les enregistrés, puis une conversation secrète réellement chiffrée par WebCrypto. Il vérifie que le nœud ne détient que du chiffré et que les deux appareils affichent la même empreinte. Il mesure aussi le contraste, contrôle que rien ne dépasse et que chaque commande a un nom.
