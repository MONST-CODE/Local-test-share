# Ce qui ne marche pas, ou n'est pas encore prouvé

À lire avant de présenter DEVSKY à quelqu'un.

## Jamais essayé

- **Deux vrais appareils.** Tout a été testé sur un seul ordinateur, avec de vrais programmes et un vrai navigateur, mais pas encore entre deux machines. C'est le premier essai à faire.
- **Un vrai téléphone**, Android ou iPhone. L'affichage a été vérifié aux tailles de téléphone dans Edge.
- **Un vrai réseau MTN, Orange ou Blue.** Le réseau faible est simulé.
- **Une réunion à 8.** L'appel a été vérifié à deux.
- **Une charge de 100 personnes.**
- **Les applications Android et iPhone.** Elles n'ont jamais été compilées : Gradle n'a pas fini en 10 minutes, et l'iPhone demande un Mac.
- **L'analyse mémoire (ASan) et les données aléatoires (libFuzzer) sur le code propre à Windows.** Ces outils manquent à MSYS2 UCRT64 ; ils ne tournent que sous Linux.

## Limites connues

- **L'avertissement de sécurité du navigateur.** Le nœud crée son propre certificat. Le navigateur ne le connaît pas et prévient à la première visite. La connexion est chiffrée, mais c'est un vrai frein pour une personne non technicienne. Un domaine et un certificat reconnu le supprimeront.
- **Les conversations ordinaires ne sont pas chiffrées de bout en bout.** Elles sont chiffrées sur le réseau et sur le disque, mais l'ordinateur hôte peut les lire, tout comme une personne qui ouvre sa session Windows. Seules les **conversations secrètes** (à deux, sur un seul appareil chacun) échappent à l'hôte. Le détail figure dans [ADR-022](../ADR/ADR-022-chiffrement-et-fonctions-de-messagerie.md).
- **Sans sauvegarde, perdre la clé du disque `cle.ldv` fait perdre l'historique.** Sous Windows, elle ne s'ouvre que dans la même session : une réinstallation de Windows la rend illisible. Chaque sauvegarde emporte une copie de cette clé. Sous Linux, la clé est rangée à côté des données.
- **Une conversation secrète est liée au navigateur.** Effacer les données du site, ou changer de téléphone, rend son historique illisible. Elle n'existe pas en groupe. L'hôte voit qui parle à qui et quand, mais pas ce qui est dit.
- **Le chiffrement n'a pas été revu par une personne extérieure.**
- **Une sauvegarde contient la clé de ses données**, pour pouvoir être restaurée sur un autre ordinateur. Une clé USB de sauvegarde perdue peut donc être lue par la personne qui la trouve : garde-la en lieu sûr.
- **La sauvegarde automatique n'a lieu que si l'application est ouverte et le disque branché.** Elle prévient en cas d'échec, mais pas si le disque reste débranché : la date de la dernière copie est dans Données et stockage.
- **Un message supprimé disparaît de l'application, mais son texte reste dans le journal** et donc dans les sauvegardes. Un fichier supprimé, lui, est effacé des deux.
- **Un statut fini ou supprimé disparaît de l'application et sa photo est effacée, mais son texte reste dans le journal**, comme pour un message supprimé.
- **Rien n'empêche une capture d'écran d'un statut**, et l'auteur n'en est pas prévenu.
- **Voter demande une connexion.** Créer un sondage fonctionne hors réseau, mais un vote n'attend pas : il faut le refaire au retour du réseau.
- **Si l'ordinateur hôte est éteint, la messagerie est arrêtée.**
- **Un testeur reçoit le code des pages**, comme sur n'importe quel site. En mode développement (`npm run dev`), ces pages peuvent contenir le code source lisible de l'interface. Partager la version de production l'évite. Les fichiers du projet, le serveur et la base ne sont pas transmis.
- **Pas de notification sur téléphone quand la page est fermée.** Il faut pour cela un service en ligne et une application mobile. Sur l'ordinateur hôte, l'application rangée près de l'horloge prévient.
- **L'application Windows n'est pas signée.** Windows peut afficher un avertissement au premier lancement. Une signature demande un certificat payant.
- **Pas encore d'installateur ni de démarrage avec Windows.** On lance l'application depuis son dossier.
- **Une photo retirée du profil** peut rester quelque temps dans la mémoire du navigateur des autres.
- **Un autre Wi-Fi donne une autre adresse.** Le programme suit seul, mais un navigateur garde sa session par adresse : chaque proche doit alors recevoir un nouveau lien (**Reconnecter**, dans les détails de sa conversation). Un nom de domaine supprimera cette étape.

## Vitesse

- **10 Go/s est hors de portée** d'un réseau et d'un disque ordinaires.
- **400 Mo/s n'est pas atteint** sur l'ordinateur de test. Les mesures sont dans [TESTS.md](TESTS.md). Il faudrait aussi un réseau de 5 Gb/s ou plus.

## Pas encore fait

- Statuts en vidéo, prise de contrôle à distance.
- Dans les applications mobiles : créer un groupe, modifier un message, envoyer un sondage depuis l'écran (voir [mobile/README.md](../../mobile/README.md)).
- Compression des fichiers texte pendant l'envoi.
- **Le programme unique n'est appliqué que sous Windows.** L'archive Linux (`build.sh package`) contient encore, à côté de `devsky`, les outils de l'ancien poste.
- Avant le mode en ligne : chiffrement de bout en bout des groupes, comptes récupérables sans l'aide de l'hôte, protection contre les abus, essai de charge, revue de sécurité par une personne extérieure.

## Ce qui dépend de vous

- Passer le dépôt en privé (MONST-CODE seulement) et désigner le titulaire des droits pour la licence propriétaire.
- Louer un serveur et un domaine, ouvrir les comptes Google Play et Apple.
- Faire valider par un juriste la loi sur les données personnelles et l'hébergement à l'étranger.
- Prêter deux ordinateurs et un téléphone pour les premiers vrais essais.
