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

## Envoi de fichiers

**Plusieurs connexions en parallèle.** Le chiffrement et l'écriture se répartissent sur plusieurs cœurs, et un paquet perdu ne ralentit qu'une connexion.

**Une étiquette par bloc.** À la reprise, les blocs déjà présents sont relus et comparés avant d'être crus. Un fichier abîmé sur le disque est donc détecté.

**TLS 1.3 avec le code du ticket comme secret.** Sans le code, aucune donnée n'est échangée. Le relais ne voit passer que des données chiffrées.

**Compression écartée pour l'instant.** Photos, vidéos et archives sont déjà compressées. Elle aiderait surtout pour du code source sur réseau lent.

## Partage d'application

**Une seule adresse pour tous les ports.** Le testeur ouvre un lien. Les appels de la page vers `localhost:5400` sont redirigés vers la passerelle, qui les transmet si le port est autorisé.

**Détection automatique, puis un clic.** Les ports web lancés par le même projet sont proposés cochés. Ceux que la page réclame ensuite apparaissent avec un bouton **Autoriser**. Rien ne s'ouvre sans ce clic.

**Certains ports ne s'ouvrent jamais.** Bases de données, administration à distance et débogueurs : se connecter à un débogueur revient à exécuter du code sur l'ordinateur.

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
