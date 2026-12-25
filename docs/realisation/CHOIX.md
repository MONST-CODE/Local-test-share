# Les choix, et leurs raisons

## Décisions déjà prises ensemble

| Décision | Ce que j'en ai fait |
|---|---|
| Messages par défaut, Code pour les développeurs | Appliqué |
| Partages temporaires, conversations permanentes | Appliqué : fermer un partage coupe l'accès, la conversation reste |
| D'abord en local, en ligne écrit mais bloqué | Appliqué |
| Conçu pour la 3G instable, puis amélioré pour la fibre | Appliqué et testé à 50 kb/s avec coupures |
| Application complète avant le modèle économique | Aucun paiement, aucune publicité, aucune fonction bridée |
| Pas de code recopié | Aucun fichier ni bibliothèque extérieure ajoutés au dépôt |
| Matrix pour la messagerie | **Reporté au mode en ligne**, voir ci-dessous |
| LiveKit pour les réunions | **Reporté au mode en ligne**, voir ci-dessous |

### Pourquoi ni Matrix ni LiveKit maintenant

Les deux demandent un serveur séparé à installer. Pour un ordinateur et des téléphones sur un même Wi-Fi, cela aurait remplacé « ouvrir un programme » par « administrer un serveur ». J'ai donc écrit un nœud local autonome. La question se reposera pour le mode en ligne, où il faut le chiffrement de bout en bout et de grandes réunions.

## Architecture

**Interface dans le navigateur, moteur en C++.** Le téléphone n'a rien à installer et une seule interface sert partout. Le C++ garde ce qu'il fait mieux : fichiers, réseau, ports, processus.

**Aucune bibliothèque d'interface.** Tout tient sous 130 Ko, police comprise puisqu'on utilise celle de l'appareil. Sur un réseau faible, c'est ce qui compte le plus au premier chargement.

**Un journal en ajout seul.** Chaque changement est ajouté à la fin d'un fichier et porte un numéro. Un appareil qui revient demande « tout depuis le numéro N » et ne reçoit que la différence. Une coupure de courant ne peut abîmer que la dernière ligne, qui est alors ignorée.

**Un identifiant par message, créé sur l'appareil.** Renvoyer un message après une coupure ne crée jamais de doublon.

## Nom et programme unique

**DEVSKY partout**, de la fenêtre au nom du programme, du bandeau de compilation aux applications mobiles. Les dossiers de données `LDEVLINK237` et les sauvegardes `LDEVLINK237-sauvegarde` déjà présents sont repris tels quels au premier démarrage : changer de nom ne fait rien perdre. Seules les abréviations internes `ldv` (stockage du navigateur, fichier de clé `cle.ldv`) sont restées, pour ne pas déconnecter les navigateurs déjà entrés.

**Un seul exécutable, `DEVSKY.exe`.** Un double-clic ouvre la fenêtre ; une commande (`--terminal`, `recevoir`, `envoyer`, `version`) donne le mode terminal dans le même programme. Une personne ne peut donc pas lancer le mauvais fichier, et le dossier `bin` ne contient que lui et ses DLL.

**Les outils de l'ancien poste ne sont plus livrés.** Leurs sources restent et `build.bat test` les construit encore : leurs tests protègent le socle que DEVSKY réutilise (TLS, réseau, processus). Les anciens exécutables sont rangés dans `out/old/`, avec un `LISEZMOI.txt` qui dit qu'ils sont obsolètes.

## Application Windows

**WebView2 plutôt que SDL3/ImGui.** L'interface web existe déjà, elle est testée et sert aussi aux téléphones. La refaire en ImGui obligerait à dessiner chaque écran deux fois. WebView2 est le moteur d'Edge, fourni avec Windows 11.

**Le cœur C++ est dans le même programme.** La fenêtre ne démarre pas un second programme : elle contient le nœud.

**La fenêtre ne peut afficher que notre interface.** Un lien reçu s'ouvre dans le navigateur habituel, seulement s'il commence par `http` ou `https`. Un fichier local ou un programme n'est jamais lancé. Le micro et la caméra ne sont accordés qu'à notre page.

**Si WebView2 manque**, l'interface s'ouvre dans le navigateur et l'icône près de l'horloge permet toujours d'arrêter.

**Deux programmes ne peuvent pas ouvrir les mêmes données.** Un verrou empêche d'abîmer le journal.

## Paramètres

**Ce qui suit la personne, ce qui reste sur l'appareil.** Photo, présentation, silence et présence suivent le compte. Thème, taille du texte, sons et mode économie se règlent sur chaque appareil : on peut vouloir l'économie sur le téléphone seulement.

**Cacher sa présence est réciproque**, comme sur les messageries connues : on ne voit plus celle des autres.

**La photo est réduite sur l'appareil** à 256 pixels et 40 Ko au plus, avant l'envoi. Le serveur vérifie que c'est bien une image.

**Déconnecter un appareil est immédiat** : sa liaison est coupée et sa clé ne vaut plus rien, y compris pour les fichiers.

**Le nettoyage n'efface que les envois abandonnés** depuis plus de 24 heures. Il ne supprime jamais un fichier d'une conversation.

## Statuts

**Le public est fixé à l'envoi.** Une personne arrivée après, exclue ou bloquée ne reçoit rien, pas même l'existence du statut. L'auteur seul voit qui il a exclu.

**La photo attend qu'on ouvre le statut.** Sur un forfait limité, la bande des statuts ne coûte presque rien. Le mode économie réduit encore la photo envoyée.

**Qui cache sa présence regarde sans être nommé, et ne voit pas qui regarde ses statuts.** C'est la même règle réciproque que pour « en ligne ».

**La durée est comptée par l'ordinateur hôte.** L'horloge d'un téléphone est souvent fausse.

**Répondre envoie un message privé** qui cite le début du statut. Il n'y a pas de deuxième messagerie dans les statuts.

**Chaque statut défile seul, avec un bouton pause**, et s'arrête pendant qu'on écrit une réponse.

## Sondages

**Une seule version.** Deux versions des sondages ont été écrites en parallèle, l'une sur `main`, l'autre avec les fonctions Telegram et Discord, avec des formats de journal incompatibles. Le 25 décembre, celle de `main` a été gardée partout (nœud, page web, applications mobiles) et l'autre retirée, pour qu'un journal n'ait jamais deux sortes de votes. Un sondage reste impossible dans une conversation secrète : l'hôte ne pourrait pas compter des votes qu'il ne lit pas.

**Un sondage est un message.** Il part donc hors connexion comme les autres, se cite, se cherche et se supprime de la même façon.

**Les votes sont nommés, et le formulaire le dit avant l'envoi.** Un vote anonyme serait trompeur : la personne qui héberge pourrait toujours lire le journal.

**La question et les choix ne se modifient plus.** Changer un choix après un vote ferait dire aux gens autre chose que ce qu'ils ont voté.

**L'auteur ou un administrateur peut clore, et c'est définitif.**

**Chaque vote est écrit sur le disque avant d'être confirmé**, contrairement à une réaction : un résultat compte davantage.

## Réseau qui change

**L'adresse en service est gardée tant qu'elle existe.** Brancher un câble ou activer un VPN ne casse donc pas les liens déjà donnés.

**Deux lectures identiques avant de croire à une coupure.** Un Wi-Fi qui hésite une seconde ne déconnecte personne.

**« Reconnecter » donne un lien vers le compte d'une personne**, valable une heure et une seule fois. Seul l'hôte peut le créer, depuis son ordinateur. Il pourrait donc entrer dans ce compte ; il peut déjà lire tous les messages, et le nouvel appareil apparaît dans la liste de la personne.

## Sauvegarde

**Une sauvegarde est un dossier de données ordinaire.** Pas de format à part, donc rien de plus à maintenir ni à craindre dans cinq ans.

**Seul ce qui manque est copié.** Les fichiers ne changent jamais après leur envoi, et le journal est relu et comparé après la copie.

**Jamais par-dessus un autre groupe ni une copie plus récente.** Le programme vérifie que la copie existante est exactement le début du journal actuel. Si deux ordinateurs ont continué chacun de leur côté, il refuse.

**La restauration attend le prochain démarrage**, avant toute lecture. Elle prépare et vérifie tout à côté, puis échange. Les données d'avant sont gardées. Si le disque manque, rien ne change et le programme le dit.

**La clé du certificat est sauvegardée aussi.** Sans elle, chaque téléphone reverrait l'avertissement de sécurité.

## Envoi de fichiers

**Plusieurs connexions en parallèle.** Le chiffrement et l'écriture se répartissent sur plusieurs cœurs, et un paquet perdu ne ralentit qu'une connexion.

**Une étiquette par bloc.** À la reprise, les blocs déjà présents sont relus et comparés avant d'être crus. Un fichier abîmé sur le disque est donc détecté.

**TLS 1.3 avec le code du ticket comme secret.** Sans le code, aucune donnée n'est échangée. Le relais ne voit passer que des données chiffrées.

**Compression écartée pour l'instant.** Photos, vidéos et archives sont déjà compressées. Elle aiderait surtout pour du code source sur réseau lent.

## Partage d'application

**Une seule adresse pour tous les ports.** Le testeur ouvre un lien. Les appels de la page vers `localhost:5400` sont redirigés vers la passerelle, qui les transmet si le port est autorisé.

**Détection automatique, puis un clic.** Les ports web lancés par le même projet sont proposés cochés. Ceux que la page réclame ensuite apparaissent avec un bouton **Autoriser**. Rien ne s'ouvre sans ce clic.

**Certains ports ne s'ouvrent jamais.** Bases de données, administration à distance et débogueurs : se connecter à un débogueur revient à exécuter du code sur l'ordinateur.

## Chiffrement

Le détail est dans [ADR-022](../ADR/ADR-022-chiffrement-et-fonctions-de-messagerie.md). En bref :

- **Tout est chiffré sur le disque** : le journal ligne par ligne, chaque fichier avec sa propre clé. Une clé USB de sauvegarde ou un disque volé ne montre rien sans la clé maîtresse, que Windows protège pour la session de la personne.
- **Les conversations ordinaires restent lisibles par l'hôte.** Il en a besoin pour remettre les messages aux appareils qui reviennent, chercher, et faire des sauvegardes. Le dire clairement vaut mieux qu'un chiffrement de bout en bout de façade.
- **Les conversations secrètes, elles, échappent à l'hôte** : à deux, chiffrées dans le navigateur, avec une empreinte à comparer, comme chez Telegram. Elles n'existent pas en groupe, faute de méthode sûre et simple sans serveur en ligne.

## Applications mobiles

**Kotlin pour Android, Swift pour iPhone**, les langages recommandés par Google et Apple. Elles parlent au nœud exactement comme la page web, et reprennent la même recette de chiffrement pour les conversations secrètes. Cette recette est vérifiée contre la vraie page par des vecteurs de test (`mobile/tools/check-vectors.mjs`). Elles se fient au certificat de l'ordinateur à l'octet près, après comparaison de son empreinte : pas d'avertissement à contourner, contrairement au navigateur.

## Sécurité

- Pas de mot de passe : une invitation dure 24 heures, un lien vers un second appareil 10 minutes et ne sert qu'une fois.
- Le serveur ne garde que l'empreinte des clés de session.
- Les actions du propriétaire ne sont acceptées que depuis son ordinateur.
- L'origine et l'adresse de chaque demande sont contrôlées, et les essais d'entrée limités à 12 par minute et par appareil.
- Le texte d'un message n'est jamais interprété comme du HTML. Un fichier reçu est toujours téléchargé, jamais affiché comme une page.
- À la réception de fichiers, on voit la liste et on accepte avant le premier octet. Rien n'est écrasé, rien n'est exécuté.

## Design

La palette brune, cuivre et crème et le logo `<-D->` viennent des maquettes. De 21st.dev et des messageries connues, j'ai gardé des principes, pas du code :

- une action principale par écran ;
- aucun mot technique dans Messages ;
- des zones tactiles d'au moins 44 pixels ;
- un état prévu pour le vide, le chargement, l'absence de réseau et l'erreur ;
- thèmes clair et sombre, animations coupées si l'appareil le demande.

| Téléphone, thème sombre | Sans réseau |
|---|---|
| ![Conversation en thème sombre](captures/14-conversation-390-sombre.png) | ![Conversation sans réseau](captures/13-sans-reseau.png) |
