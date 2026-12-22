# DevLink : étude comparative et roadmap

Date : 22 décembre 2026. Statut : base de discussion, aucune ligne de code n'a été modifiée. État décrit : la version de travail, c'est-à-dire le code de la PR #6 (`f2fa9be`, branche `arena/125b0385-local-test-share`). Sa fusion dans `main` a été annulée le 22 décembre 2026 : `main` est resté à la version précédente (`1e12c08`).

**Sources.** Code de la version de travail (`f2fa9be`) et de `main` (`1e12c08`), API GitHub du jour (étoiles, licences, activité), README des projets cités. Les concurrents ont été étudiés par leur documentation, pas par un audit de leur code. DevLink n'a été ni compilé ni lancé pour cette étude.

## 1. L'essentiel

1. **La base technique est réelle, mais elle n'est pas dans `main`.** Partage par WebView2, TLS 1.3 et messagerie par salons sont dans la version de travail. Dans `main`, l'interface ne correspond pas au moteur, le chat n'envoie rien et l'image distante est simulée. La CI de la version de travail échoue et aucun essai entre deux machines n'est rapporté.
2. **Le problème des ports multiples a une bonne solution, et une partie du code existe déjà** (section 4).
3. **Un « Discord open source » de plus ne suffira pas.** Sharkord, Piik et Haven occupent déjà cette place. Aucun des projets étudiés ne met en avant « je montre mon application locale, avec toutes ses dépendances, à quelqu'un qui n'installe rien, et on en parle au même endroit ». C'est là que DevLink peut être unique.
4. **La vision famille + développeurs contredit le document maître actuel**, qui décrit un outil temporaire, sur réseau local, sans conservation des messages. Il faut trancher avant de coder (section 7).

## 2. Où en est DevLink

| Domaine | Version de travail | Reste à faire |
|---|---|---|
| Détection des ports et processus | Présent | Relier plusieurs services en un projet |
| Chat de session | Salons, messages privés, réponses, réactions, mentions, édition, épinglage, indicateur de saisie | Images, accusés de lecture, recherche |
| Historique | Fichier local chez l'hôte, sans les messages privés | Disponible quand l'hôte est absent |
| Signalement de bugs | Transmis par le réseau | Capture d'écran jointe |
| Chiffrement | TLS 1.3 | Essai entre deux machines |
| Vue distante | WebView2, images JPEG, taille fixe 1280×720 | Encodage vidéo, taille adaptable |
| Contrôle partagé | 3 modes, un seul pilote à la fois en collaboration | Essai avec de vrais invités |
| Docker | Nom de processus seulement | Lecture des ports publiés |
| Voix, fichiers, mobile, Internet, comptes | Absent | À décider |

**Points forts**
- Rien n'est partagé sans choix explicite de l'hôte.
- Navigateur exécuté chez l'hôte : l'invité ne reçoit ni code, ni fichiers, ni accès réseau.
- Profils séparés par testeur : cinq personnes peuvent se connecter avec cinq comptes différents.
- Moteur natif C++, et une documentation honnête sur ce qui n'est pas prouvé.

**Points faibles**
- Documentation en retard sur le code : les notes de version disent encore absentes les réponses, réactions et mentions, et la messagerie purement en mémoire.
- CI en échec sur la dernière exécution (`35b2db8`) : vérification des sources SDL3/ImGui sous Windows, étape ASan/UBSan sous Linux. Les 12 exécutions précédentes avaient aussi échoué.
- Jamais testé entre deux machines physiques, selon les rapports du projet.
- L'invité doit installer une application Windows : rédhibitoire pour un parent ou un client.
- Dear ImGui convient à un outil technique, mal à une messagerie grand public (accessibilité, mobile, saisie de texte).
- Le garde réseau refuse tous les noms de domaine externes : une application qui utilise Google Fonts, Stripe ou une connexion Google sera cassée chez l'invité.
- Pas de licence : personne n'a le droit clair de réutiliser le code ou d'y contribuer.

## 3. Les projets comparables

### Règle de licence

| Licence | Ce que DevLink peut faire |
|---|---|
| MIT, BSD, ISC, Apache-2.0 | Reprendre du code en conservant les mentions de licence (et NOTICE pour Apache) |
| MPL-2.0 | Utiliser la bibliothèque ; publier les modifications faites **à ses fichiers** |
| GPL, AGPL | **S'inspirer des idées seulement**, sauf si DevLink adopte une licence compatible |

Cela résume l'usage courant et ne remplace pas un avis juridique.

### 3.1 Partage d'écran et bureau à distance

| Projet | Étoiles | Licence | Proximité | Point fort à retenir | Point faible pour notre usage |
|---|---:|---|---|---|---|
| [OpenUU](https://github.com/onekb/OpenUU) | 3 261 | MIT ✅ | Forte | Une seule application distante comme vraie fenêtre ; client web ; P2P puis relais | Donne accès à la machine ; pas centré sur le test ni le chat |
| [Piik](https://github.com/TNTcraftHIM/Piik) | 5 342 | MIT ✅ | **Très forte** | Salons, voix, chat, contrôle à distance ; invité par simple lien | Orienté loisirs, aucune notion de projet local |
| [Weblink](https://github.com/99percentpeople/weblink) | 936 | MIT ✅ | Forte | Chat, fichiers, appels et bureau à distance en WebRTC | Même limite |
| [Neko](https://github.com/m1k1o/neko) | 22 842 | Apache-2.0 ✅ | **Très forte** | Navigateur partagé diffusé en WebRTC : notre concept de rendu distant | Demande Docker |
| [screen-sharing](https://github.com/tonghohin/screen-sharing) | 1 694 | MIT ✅ | Partielle | Un code de salon, rien d'autre : modèle de simplicité | Vue seule |
| [Selkies](https://github.com/selkies-project/selkies) | 2 818 | MPL-2.0 ✅ | Partielle | Diffusion web à faible latence | Orienté serveurs et conteneurs |
| [Hopp](https://github.com/gethopp/hopp) | 759 | AGPL ⚠️ | Forte | Programmation à deux, latence annoncée sous 100 ms | Idées seulement |
| [RustDesk](https://github.com/rustdesk/rustdesk) | 136 871 | AGPL ⚠️ | Partielle | Référence du bureau à distance auto-hébergé | Idées seulement |
| [Sunshine](https://github.com/LizardByte/Sunshine) | 45 224 | GPL ⚠️ | Partielle | Encodage vidéo matériel | Idées seulement |
| [Screego](https://github.com/screego/server) | 10 766 | GPL ⚠️ | Partielle | Partage d'écran pour développeurs | Idées seulement |

### 3.2 Messageries et alternatives à Discord

| Projet | Étoiles | Licence | Proximité | Point fort à retenir | Point faible pour notre usage |
|---|---:|---|---|---|---|
| [Sharkord](https://github.com/Sharkord/sharkord) | 1 643 | MIT ✅ | **Très forte** | Salons, fils, voix, vidéo, rôles, extensions dans un seul binaire | Alpha ; serveur à héberger |
| [Campfire](https://github.com/basecamp/once-campfire) | 4 875 | MIT ✅ | Forte | Sobriété ; environ 2 000 personnes par cœur selon son README | Pas de voix |
| [Zulip](https://github.com/zulip/zulip) | 26 516 | Apache-2.0 ✅ | Partielle | Discussions rangées par sujet | Complexe pour une famille |
| [Matrix Rust SDK](https://github.com/matrix-org/matrix-rust-sdk) et [Tuwunel](https://github.com/matrix-construct/tuwunel) | 2 389 / 2 912 | Apache-2.0 ✅ | Socle | Comptes, historique, chiffrement et multi-appareils déjà résolus | Protocole lourd à intégrer |
| [Berty](https://github.com/berty/berty) | 9 392 | Apache-2.0 ✅ | Partielle | Messagerie pair à pair, même sans Internet | Réseau difficile à fiabiliser |
| [Mumble](https://github.com/mumble-voip/mumble) | 8 495 | BSD ✅ | Partielle | Voix à faible latence, en C++ | Interface datée |
| [Squiggle](https://github.com/hasankhan/Squiggle) | 127 | MIT ✅ | Forte | Messagerie locale sans serveur : voix, fichiers, historique | Petite communauté |
| [Canopy](https://github.com/kwalus/Canopy) | 306 | Apache-2.0 ✅ | Partielle | Messagerie locale où des agents IA participent | Jeune |
| [Haven](https://github.com/ancsemi/Haven) | 1 308 | AGPL ⚠️ | Forte | Installation en une minute, applications mobiles | Idées seulement |
| [Stoat](https://github.com/stoatchat/stoatchat) (ex-Revolt) | 3 526 | AGPL ⚠️ | Forte | Clone de Discord le plus direct | Idées seulement |
| [Telegram Desktop](https://github.com/telegramdesktop/tdesktop) | 33 982 | GPL ⚠️ | Partielle | Fluidité d'une interface native C++ | Idées seulement |
| [Signal](https://github.com/signalapp/Signal-Desktop), [SimpleX](https://github.com/simplex-chat/simplex-chat), [Element](https://github.com/element-hq/element-web) | 16 837 / 19 942 / 13 718 | AGPL ⚠️ | Partielle | Vie privée, chiffrement | Idées seulement. `libsignal` est aussi en AGPL |

WhatsApp n'est pas open source. Mattermost (39 915) et Rocket.Chat (46 725) n'ont pas de licence unique reconnue par GitHub : à examiner dossier par dossier avant tout emprunt.

### 3.3 Partage de services locaux

| Projet | Étoiles | Licence | Proximité | Point fort à retenir | Point faible pour notre usage |
|---|---:|---|---|---|---|
| [Portless](https://github.com/vercel-labs/portless) | 13 072 | Apache-2.0 ✅ | **Très forte** sur les ports | Des noms au lieu des numéros : `api.monapp.localhost` | Il faut lancer ses serveurs avec lui ou les déclarer |
| [zrok](https://github.com/openziti/zrok) | 4 864 | Apache-2.0 ✅ | Forte | Partage privé entre utilisateurs identifiés | Service par service, compte requis |
| [frp](https://github.com/fatedier/frp) | 111 239 | Apache-2.0 ✅ | Partielle | Tunnel robuste | Configuration manuelle |
| [bore](https://github.com/ekzhang/bore) | 11 682 | MIT ✅ | Partielle | Très petit, bon code à lire | Un port à la fois |
| [LocalSend](https://github.com/localsend/localsend) | 105 500 | Apache-2.0 ✅ | Partielle | Preuve qu'un outil local **très simple** peut toucher le grand public | Fichiers seulement |

### 3.4 Briques à intégrer plutôt qu'à réécrire

| Besoin | Brique | Licence | Remarque |
|---|---|---|---|
| Vidéo et données vers un navigateur | [libdatachannel](https://github.com/paullouisageneau/libdatachannel) | MPL-2.0 | C++, s'accorde avec le moteur. **Premier choix** |
| Connexion hors réseau local | [iroh](https://github.com/n0-computer/iroh) | MIT / Apache-2.0 | Rust ; direct, puis relais |
| Transport QUIC | [msquic](https://github.com/microsoft/msquic) | MIT | Utilisable depuis C++ |
| Voix de groupe | [LiveKit](https://github.com/livekit/livekit) ou [mediasoup](https://github.com/versatica/mediasoup) | Apache-2.0 / ISC | Demande un serveur |
| Codec audio | [Opus](https://github.com/xiph/opus) | À confirmer (GitHub ne la reconnaît pas) | |
| Codec vidéo | [OpenH264](https://github.com/cisco/openh264) | BSD-2 | Vérifier aussi les brevets H.264 |
| Chiffrement de groupe | [OpenMLS](https://github.com/openmls/openmls) | MIT | Alternative à `libsignal` |

## 4. Les ports multiples

### Ce qui se passe vraiment

Prenons un projet : site sur 3000, API sur 5470, PostgreSQL sur 5400.

| Liaison | Qui appelle ? | L'invité en a-t-il besoin ? |
|---|---|---|
| Site → PostgreSQL | Le **serveur** du site, sur ton PC | **Non.** Cela marche déjà, sans rien partager |
| Page → API | Le **navigateur** | **Oui.** C'est ici que ça casse |
| Boîte mail de test (interface web) | Le testeur, s'il veut la consulter | Au choix : à partager comme seconde application |

Avec un simple tunnel, `localhost:5470` désigne le PC **de l'invité**, d'où la panne. Avec le navigateur exécuté chez l'hôte, comme aujourd'hui, `localhost` désigne bien ton PC. Il manque seulement l'autorisation de ce port, aujourd'hui **saisie à la main**.

**La base de données ne doit donc jamais être ouverte aux invités.** Elle est coordonnée automatiquement parce que le serveur continue de lui parler.

### Solution proposée : « Projet détecté »

1. Le développeur choisit le port 3000.
2. DevLink cherche les dépendances avec deux détecteurs complémentaires :
   - **Table des connexions du système** : quel processus parle à quel port. Le moteur la lit déjà, mais ne garde que les ports en écoute.
   - **Répétition à blanc** : DevLink ouvre la page chez l'hôte avant d'inviter. Le garde réseau note chaque port refusé ; ce relevé existe déjà dans le moteur (`recent_denied`).
3. DevLink classe : API web (proposée), base de données (affichée « utilisée, non partagée »), outil d'administration (décoché, avec avertissement).
4. L'hôte valide **le groupe entier en un clic**. L'invité ne voit que l'application.
5. Si un nouveau port est demandé en cours de session, l'hôte reçoit « Autoriser 5480 ? ».

**Pourquoi deux détecteurs : essai réalisé sous Windows.** Un faux site gardait une connexion ouverte vers une « base » et faisait un appel bref toutes les 0,5 s vers une « API ». Sur 63 relevés en 15 s, la base a été vue **63 fois**, l'API **0 fois**. La table seule ne suffit donc pas ; la répétition à blanc couvre les appels faits par la page.

**Limites.** Un appel qui n'apparaît qu'après connexion ou sur une page rare ne sera vu qu'à ce moment, d'où l'étape 5. Un appel bref de serveur à serveur peut rester invisible, sans conséquence pour l'invité. Docker peut masquer le vrai processus : il faudra lire ses ports publiés.

**Pourquoi un clic et pas zéro.** Un port détecté peut être une console d'administration. Le tout-automatique silencieux exposerait un jour les données d'un utilisateur.

## 5. Positionnement

> **DevLink : montre ce que tu construis, parles-en au même endroit.**

Viser d'emblée tous les utilisateurs de Discord n'est pas réaliste : les gens restent là où sont leurs amis. Il faut une raison d'entrer que Discord n'offre pas, puis une raison de rester.

1. **Entrer** : un développeur envoie un lien. Son client ou sa mère clique et essaie l'application, sans rien installer.
2. **Rester** : la conversation, les retours et les versions testées restent dans l'espace du projet.
3. **S'étendre** : ces mêmes personnes créent des espaces sans projet (famille, amis, classe).

**Une application, deux niveaux.** Par défaut, tout le monde voit conversations, appels et partage. Le mode développeur ajoute ports, projets, diagnostics et journaux. Un parent ne doit jamais lire le mot « port ».

**Signatures possibles**
- **Le message vivant** : une carte dans la conversation, « Ma boutique, en ligne maintenant », qui s'ouvre d'un clic.
- **Le retour situé** : cliquer sur un défaut crée un message avec capture, page et taille d'écran.
- **Les testeurs isolés** : chacun son compte, côte à côte, sur la même application.

## 6. Fonctionnalités : le tri

**Acquis à consolider** : détection, invitation et approbation, TLS 1.3, trois modes de contrôle, salons et messages privés, réactions et mentions, signalements, profils isolés.

**À construire**
| Fonction | Pour qui | Inspiration |
|---|---|---|
| Projet détecté (ports multiples) | Développeurs | Portless |
| Invité dans le navigateur, sans installation | Tous | Piik, OpenUU |
| Vidéo WebRTC à la place des images JPEG | Tous | Neko, libdatachannel |
| Domaines externes autorisables (polices, paiement, connexion) | Développeurs | Aucune |
| Images, accusés de lecture, recherche | Tous | Campfire, Sharkord |
| Retour situé avec capture | Développeurs et testeurs | Aucune |

**À étudier avant de décider**
| Sujet | Question à trancher |
|---|---|
| Messagerie permanente | Matrix ou serveur maison ? |
| Accès par Internet | iroh, ou relais WebRTC (TURN) ? Qui paie le relais ? |
| Voix et appels | Pair à pair à 2–4 personnes, serveur au-delà |
| Partage d'une fenêtre native | Utile, mais élargit fortement le risque |
| Mobile | Site installable d'abord, application ensuite |
| Agents IA dans la conversation | Après la stabilité |

**À ne pas faire**
- Accès au terminal, au disque ou au bureau complet de l'hôte.
- Exposition d'une base de données aux invités.
- Cryptographie maison. Le canal encore présent dans `main`, supprimé de la version de travail, réutilise la même suite de chiffrement tous les 32 octets : c'est un bon exemple du risque.
- Copie de code GPL ou AGPL sans décision de licence.
- Clone complet de Discord (boutique, statuts animés, grands serveurs publics) : beaucoup d'effort, aucune différence.

## 7. Roadmap

Chaque étape a une **porte** : on ne passe à la suivante que si elle est franchie. Pas de dates : elles dépendent de l'équipe, que cette étude ne connaît pas.

**Étape 0 : assainir.** Réparer la CI, décider du retour de la version de travail dans `main`, choisir une licence, mettre à jour les notes de version et le document maître.
*Porte : `main` compile, CI verte sous Windows et Linux.*

**Étape 1 : prouver.** Essai réel entre deux PC, puis avec cinq invités.
*Porte : une personne extérieure teste une vraie application Next.js, depuis sa machine, sans aide.*

**Étape 2 : Projet détecté.** Section 4, plus la lecture des ports Docker et les domaines externes autorisables.
*Porte : un projet à cinq services se partage en un clic, sans saisir de port, et la base reste inaccessible.*

**Étape 3 : l'invité sans installation.** Client web, vidéo WebRTC, lien et QR code. Attention : sur une adresse locale sans HTTPS, les navigateurs bloquent micro, caméra et installation du site. La gestion du certificat est à résoudre ici.
*Porte : une personne non technique rejoint depuis son téléphone en moins d'une minute.*

**Étape 4 : la conversation qui reste.** Comptes, contacts, historique, images, notifications, espaces. Accès par Internet.
*Porte : une famille l'utilise une semaine sans intervention du développeur.*

**Étape 5 : voix, appels et mobile.** Puis extensions et agents IA.
*Porte : appel stable à quatre sur un réseau domestique.*

### Décisions à prendre

| # | Décision | Recommandation |
|---|---|---|
| 1 | Temporaire ou permanent ? | **Les deux** : partage d'application temporaire, conversations permanentes. Le document maître doit le dire |
| 2 | Interface | Garder le moteur C++ et ImGui pour l'hôte ; **client web** pour les invités et la messagerie |
| 3 | Base de la messagerie permanente | Prototype **Matrix** d'abord ; serveur maison seulement si l'intégration échoue |
| 4 | Licence | **Apache-2.0** pour favoriser l'adoption ; AGPL si la priorité est d'empêcher une reprise commerciale fermée |
| 5 | Nom | Choisir un seul nom : le code emploie « DevLink », « LDEVLINK237 » et « plpt ». Vérifier sa disponibilité (marque, domaine) avant toute communication |

### Risques principaux

| Risque | Parade |
|---|---|
| Tout construire à la fois | Respecter les portes |
| Fuite de données d'un hôte | Un clic explicite, bases jamais exposées, audit externe avant l'ouverture à Internet |
| Coût et abus d'un relais public | Direct d'abord, quotas, auto-hébergement |
| Modération dès qu'il y a du public | Rester sur invitation jusqu'à l'étape 5 |
| Piik ou Sharkord ajoutent le partage de projet local | Avancer vite sur les étapes 2 et 3 |
