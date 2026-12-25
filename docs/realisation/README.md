# DEVSKY : la réalisation du 22 au 25 décembre 2026

Ce dossier raconte tout le travail : ce qui existe, pourquoi, comment c'est assemblé, ce qui marche et ce qui ne marche pas.

| Document | Contenu |
|---|---|
| Cette page | Le résultat, comment l'essayer, comment tout s'assemble |
| [CHOIX.md](CHOIX.md) | Chaque décision, sa raison et ce qui a été écarté |
| [TESTS.md](TESTS.md) | Ce qui a été vérifié, les défauts trouvés et corrigés, les mesures |
| [LIMITES.md](LIMITES.md) | Ce qui ne marche pas, n'est pas prouvé ou reste à faire |

## Ce qui existe maintenant

Une application Windows, `DEVSKY.exe` : un seul programme, sans autre exécutable à côté. On l'ouvre sur un ordinateur ; les autres personnes du même réseau scannent un code QR et entrent avec leur navigateur, sans rien installer.

- **Une vraie fenêtre**, sans terminal ni onglet.
- **Fermer la fenêtre la range près de l'horloge.** Les proches restent joignables et les alertes arrivent dans Windows. Pour tout arrêter : clic droit sur l'icône, puis **Quitter**.
- **Une seule fenêtre à la fois** : la rouvrir montre celle qui tourne déjà.

Le même programme sert aussi dans un terminal : `DEVSKY --terminal` ouvre la messagerie sans fenêtre, `DEVSKY recevoir` et `DEVSKY envoyer` font l'envoi direct, `DEVSKY version` affiche la version. Sous Linux, le programme s'appelle `devsky`.

Des applications **Android** (Kotlin) et **iPhone** (Swift) sont écrites dans [`mobile/`](../../mobile/README.md). Elles n'ont pas encore été compilées.

![La messagerie sur ordinateur](captures/15-ordinateur.png)

**Messages**, le volet par défaut, pour tout le monde :

- conversations à deux et groupes, réponses, réactions, modification, suppression, recherche ;
- photos, messages vocaux, fichiers ;
- appels audio et vidéo ;
- **statuts de 24 heures** : texte ou photo, choix de qui les voit, liste des vues, réponse en message privé ;
- **sondages** : deux à dix choix, une ou plusieurs réponses, votes en direct, clôture ;
- fonctionnement hors réseau : un message écrit sans connexion part seul au retour ;
- épingles, transfert, messages enregistrés, messages éphémères, groupes d'annonces ;
- mise en forme du texte (**gras**, __italique__, ~~barré~~, `code`, ||masqué||, citations) ;
- conversations épinglées ou archivées, filtres Non lus, Groupes, Secrètes et Archives, mode Ne pas déranger ;
- **conversations secrètes** à deux, chiffrées de bout en bout : même l'ordinateur hôte ne peut pas les lire ;
- tout est chiffré sur le disque de l'ordinateur hôte (voir [ADR-022](../ADR/ADR-022-chiffrement-et-fonctions-de-messagerie.md)).

| Les statuts au-dessus des conversations | Un statut ouvert sur téléphone |
|---|---|
| ![Bande des statuts](captures/31-statuts-liste.png) | ![Statut photo](captures/36-statut-telephone.png) |

| Créer un sondage | Voter dans la conversation |
|---|---|
| ![Nouveau sondage](captures/50-sondage-nouveau.png) | ![Sondage sur téléphone](captures/52-sondage-390-clair.png) |

**Paramètres**, en cliquant sur son profil :

| Rubrique | Contenu |
|---|---|
| Profil | Photo, nom, présentation, couleur |
| Apparence | Thème Clair, Sombre ou Automatique ; taille du texte |
| Notifications | Alertes, aperçu, son, silence par conversation |
| Données et stockage | Mode économie, sauvegarde et restauration, espace utilisé, fichiers envoyés et reçus, nettoyage |
| Confidentialité | Présence « en ligne », personnes bloquées |
| Appareils | Appareils connectés, déconnexion à distance |
| Avancé | Adresse, port, dossiers, état du chiffrement sur le disque, version |

| Thème clair | Thème sombre |
|---|---|
| ![Paramètres en thème clair](captures/22-apparence-1280-clair.png) | ![Paramètres en thème sombre](captures/24-donnees-et-stockage-1280-sombre.png) |

**Sauvegarde**, dans **Paramètres > Données et stockage** : choisis une clé USB ou un disque externe. La copie est vérifiée, puis refaite chaque jour si le disque est branché. **Restaurer** remet tout en place sur cet ordinateur ou sur un autre, sans effacer ce qui s'y trouvait.

**Changement de Wi-Fi** : l'application suit seule. Si l'adresse a changé, ouvre la conversation d'un proche, puis **Plus > Reconnecter** pour lui donner un nouveau lien vers son compte.

![La sauvegarde](captures/28-sauvegarde.png)

**Code**, pour les développeurs :

- **Applications** : partager `localhost:3000` avec les ports dont la page a besoin, sans donner les fichiers du projet, le serveur ni la base ;
- **Réunions** : voix, caméra et écran, 8 appareils au plus ;
- **Envoi direct** : gros fichiers et dossiers, par plusieurs connexions, avec reprise ;
- **Retours** : les remarques des testeurs, rangées par application.

| Partager un projet | La carte que reçoit un testeur |
|---|---|
| ![Fenêtre de partage](captures/08-partager.png) | ![Carte de partage dans la conversation](captures/09-essayer.png) |

## L'essayer

Sous Windows, avec les outils décrits dans [BUILD.md](../BUILD.md) :

```bat
build.bat release
out\windows\release\bin\DEVSKY.exe
```

1. La fenêtre s'ouvre. Écris ton prénom.
2. Clique sur **Inviter quelqu'un** et fais scanner le code par un téléphone relié au même Wi-Fi.
3. Le téléphone affiche un avertissement de sécurité : c'est normal, l'explication est sous le code. Voir [LIMITES.md](LIMITES.md).
4. Pour partager un projet, lance-le, puis ouvre **Code > Applications > Partager**.

Envoyer des fichiers par le terminal :

```bat
DEVSKY recevoir C:\Recus
DEVSKY envoyer 192.168.1.20:41234#K7QF-2MXA-9TRD-4BCS C:\MonDossier
```

La première commande affiche le ticket à donner à l'autre personne. Le ticket ci-dessus est un exemple.

## Comment tout s'assemble

```
 Téléphone / autre PC (navigateur)            Ordinateur qui héberge
 ┌───────────────────────────┐   HTTPS   ┌──────────────────────────────────┐
 │ web/ : interface unique   │◄─────────►│ engine/node : messagerie locale  │
 │ file d'attente hors réseau│ WebSocket │   journal, comptes, fichiers     │
 └───────────┬───────────────┘           │   passerelle de partage          │
             │ WebRTC, direct            │        │ ports autorisés         │
             ▼ entre participants        │        ▼ seulement               │
        voix, vidéo, écran               │   localhost:3000, 5400…          │
                                         │   base de données : jamais       │
 Autre PC avec DEVSKY                    ├──────────────────────────────────┤
 ┌───────────────────────────┐  TLS 1.3  │ engine/transfer : envoi direct   │
 │ envoyer / recevoir        │◄═════════►│   1 à 16 connexions, reprise     │
 └───────────────────────────┘           └──────────────────────────────────┘
```

| Partie | Rôle | Emplacement |
|---|---|---|
| Transfert | Blocs répartis sur plusieurs connexions TLS, reprise vérifiée | `engine/transfer/` |
| Relais | Met en relation deux PC sans pouvoir lire. **Verrouillé** au réseau local | `engine/transfer/relay.*` |
| Nœud | Serveur HTTP et WebSocket, comptes, journal, fichiers | `engine/node/` |
| Coffre | Chiffrement du journal et des fichiers sur le disque, clé protégée par Windows | `engine/node/vault.*` |
| Sauvegarde | Copie vérifiée sur un disque externe, restauration | `engine/node/backup.*` |
| Passerelle | Partage d'application à plusieurs ports | `engine/node/gateway.*` |
| Interface | Messages et Code, embarquée dans le programme, moins de 130 Ko au premier chargement | `web/` |
| Fenêtre Windows | Le nœud et l'interface dans une fenêtre WebView2, l'icône près de l'horloge | `app/window/main.cpp` |
| Mode terminal | `--terminal`, `recevoir`, `envoyer`, `relais`, `version`, dans le même `DEVSKY.exe` | `app/node/main.cpp` |
| Applications mobiles | Android et iPhone, même protocole que la page web | `mobile/` |

Le nœud réutilise le socle déjà présent dans le dépôt : TLS, sockets, inventaire des processus, codes d'invitation. L'ancien poste SDL3/ImGui (`devlink-desktop`) n'est plus livré : ses sources restent, ses programmes ne sont construits que pour ses tests, et ses anciens exécutables sont rangés dans `out/old/`, pour l'historique seulement.

## Le mode en ligne

Il est écrit, testé en local et verrouillé par une seule constante, `kOnlineEnabled` dans `engine/core/product.hpp`. Tant qu'elle est fausse, toute adresse extérieure au réseau local est refusée. L'ouvrir demande d'abord un serveur loué, un domaine, un certificat, un avis juridique et les travaux listés dans [LIMITES.md](LIMITES.md).
