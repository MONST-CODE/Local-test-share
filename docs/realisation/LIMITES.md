# Ce qui ne marche pas, ou n'est pas encore prouvé

À lire avant de présenter LDEVLINK237 à quelqu'un.

## Jamais essayé

- **Deux vrais appareils.** Tout a été testé sur un seul ordinateur, avec de vrais programmes et un vrai navigateur, mais pas encore entre deux machines. C'est le premier essai à faire.
- **Un vrai téléphone**, Android ou iPhone. L'affichage a été vérifié aux tailles de téléphone dans Edge.
- **Un vrai réseau MTN, Orange ou Blue.** Le réseau faible est simulé.
- **Une réunion à 8.** L'appel a été vérifié à deux.
- **Une charge de 100 personnes.**

## Limites connues

- **L'avertissement de sécurité du navigateur.** Le nœud crée son propre certificat. Le navigateur ne le connaît pas et prévient à la première visite. La connexion est chiffrée, mais c'est un vrai frein pour une personne non technicienne. Un domaine et un certificat reconnu le supprimeront.
- **Pas de chiffrement de bout en bout.** Les échanges sont chiffrés sur le réseau, mais la personne qui héberge peut lire les messages de son ordinateur.
- **Les messages ne sont pas chiffrés sur le disque.** Une personne qui a accès à la session Windows peut les lire. La sauvegarde non plus : une clé USB perdue peut être lue par celui qui la trouve.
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

- Statuts en vidéo, application Android et iPhone, prise de contrôle à distance, messages éphémères.
- Compression des fichiers texte pendant l'envoi.
- Relier l'ancien poste SDL3/ImGui au nouveau nœud.
- Avant le mode en ligne : chiffrement de bout en bout, comptes récupérables sans l'aide de l'hôte, protection contre les abus, essai de charge, revue de sécurité par une personne extérieure.

## Ce qui dépend de vous

- Passer le dépôt en privé (MONST-CODE seulement) et désigner le titulaire des droits pour la licence propriétaire.
- Louer un serveur et un domaine, ouvrir les comptes Google Play et Apple.
- Faire valider par un juriste la loi sur les données personnelles et l'hébergement à l'étranger.
- Prêter deux ordinateurs et un téléphone pour les premiers vrais essais.
