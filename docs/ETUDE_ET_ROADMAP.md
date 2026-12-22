# DevLink : étude comparative et roadmap

Date : 22 décembre 2026. Statut : base de discussion, aucune ligne de code n'a été modifiée. État décrit : `main` après la fusion de la PR #8 (`1fd7f73`).

> **Décisions prises :** la [section 8](#8-nouveau-volet--lidéologie-et-les-décisions) fixe la vision, le nom, la licence et la roadmap révisée. Elle prévaut sur les sections 1 à 7, conservées comme analyse de départ.

**Sources.** Code de `main` (`1fd7f73`), API GitHub du jour (étoiles, licences, activité), README des projets cités. Les concurrents ont été étudiés par leur documentation, pas par un audit de leur code. DevLink n'a été ni compilé ni lancé pour cette étude.

## 1. L'essentiel

1. **La base technique est réelle, mais pas encore prouvée.** Partage par WebView2, TLS 1.3 et messagerie par salons sont dans `main` depuis la fusion de la PR #8. Mais la CI échoue et aucun essai entre deux machines n'est rapporté.
2. **Le problème des ports multiples a une bonne solution, et une partie du code existe déjà** (section 4).
3. **Un « Discord open source » de plus ne suffira pas.** Sharkord, Piik et Haven occupent déjà cette place. Aucun des projets étudiés ne met en avant « je montre mon application locale, avec toutes ses dépendances, à quelqu'un qui n'installe rien, et on en parle au même endroit ». C'est là que DevLink peut être unique.
4. **La vision famille + développeurs contredit le document maître actuel**, qui décrit un outil temporaire, sur réseau local, sans conservation des messages. Il faut trancher avant de coder (section 7).

## 2. Où en est DevLink

| Domaine | État dans `main` | Reste à faire |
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
- Cryptographie maison. L'ancien canal, supprimé depuis, réutilisait la même suite de chiffrement tous les 32 octets : c'est un bon exemple du risque.
- Copie de code GPL ou AGPL sans décision de licence.
- Clone complet de Discord (boutique, statuts animés, grands serveurs publics) : beaucoup d'effort, aucune différence.

## 7. Roadmap

Chaque étape a une **porte** : on ne passe à la suivante que si elle est franchie. Pas de dates : elles dépendent de l'équipe, que cette étude ne connaît pas.

**Étape 0 : assainir.** Réparer la CI, choisir une licence, mettre à jour les notes de version et le document maître.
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

*Tranchées depuis : voir 8.2.*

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

## 8. Nouveau volet : l'idéologie et les décisions

Ajouté le 22 décembre 2026, d'après les décisions du porteur du projet. **En cas de contradiction, cette section remplace les sections 1 à 7.** Toujours aucun code à ce stade.

### 8.1 L'idée

> **Tatou. Parle à tes proches. Montre ce que tu construis.**

1. **La conversation d'abord.** L'application s'ouvre sur les messages. Une mère, un père ou un ami s'en sert sans rien apprendre.
2. **La puissance à un clic.** Le volet Code donne aux développeurs le partage, les ports, les fichiers et le terminal. Il ne gêne jamais ceux qui n'en ont pas besoin.
3. **Une connexion faible n'est pas une excuse.** L'application est conçue pour Douala avant de l'être pour la fibre.
4. **Notre produit, notre code.** L'expérience, le protocole et le serveur nous appartiennent.
5. **Rien ne sort sans accord.** Ni un port, ni un écran, ni un fichier.

### 8.2 Décisions prises

| # | Sujet | Décision |
|---|---|---|
| 1 | Durée | Partage d'application **temporaire**, conversations **permanentes**. Le document maître doit être modifié en ce sens |
| 2 | Interface | Moteur C++ pour l'ordinateur, **supérieur au web**. Client web construit sur le même cœur C++ (8.6) |
| 3 | Messagerie | **Serveur maison**, protocole propriétaire. Matrix est abandonné |
| 4 | Licence | **Propriétaire**, tous droits réservés |
| 5 | Nom | **Tatou**, validé le 22 décembre 2026 (8.3) |
| 6 | Modèle | **Telegram** pour la messagerie, **WhatsApp** pour les statuts seulement |
| 7 | Interface graphique | SDL3 et ImGui pour débuter, puis **framework maison** (8.9) |

*Matrix, pour mémoire :* un standard ouvert de messagerie, où des serveurs indépendants se parlent entre eux, un peu comme l'e-mail. Il aurait fait gagner du temps, mais le protocole n'aurait pas été le nôtre.

### 8.3 Le nom : Tatou

- **Un animal, qui finit en « ou »**, court, facile à dire et à écrire.
- **Il a du sens :** le tatou porte une carapace, donc la protection. À l'oreille, c'est aussi « t'as tout » : messages, appels, partage et code au même endroit.
- **Il donne un logo :** une carapace à bandes, dans le cuivre de l'identité actuelle.
- **Il donne des commandes :** `tatou share 3000`, `tatou send`.

| Nom | Domaines vérifiés le 22 décembre 2026 | Avis |
|---|---|---|
| **Tatou** | `tatou.chat` sans enregistrement trouvé ; `tatou.app` pris | **Nom retenu** |
| Sapajou (un singe) | `sapajou.app` sans enregistrement trouvé ; `sapajou.com` pris | Second choix, plus rare mais plus long |
| Hibou | `hibou.app` et `hibou.chat` pris | Écarté |
| Gnou | `gnou.app` sans enregistrement trouvé | Confusion avec GNU |

**Réserve :** un logiciel nommé « Tātou », apparemment lié à la paie, existe déjà. Avant toute communication, il faut une recherche de marque (OAPI pour le Cameroun, INPI et EUIPO pour l'Europe, USPTO pour les États-Unis). Le dépôt et le code gardent leur nom actuel jusque-là.

### 8.4 Propriétaire : ce que cela implique

**Ce que dira la licence.** Tous droits réservés. Sans accord écrit, il est interdit d'utiliser, de copier, de modifier, de distribuer ou de revendre le code ou le produit, même pour un usage personnel. Les utilisateurs de l'application recevront un droit d'usage séparé (conditions d'utilisation). Le texte final doit être relu par un juriste.

**Ce qui s'écrit chez nous et ce qui ne s'écrit pas**

| À nous | Jamais réécrit |
|---|---|
| Interface et identité | Algorithmes de chiffrement et TLS |
| Protocole, serveur, synchronisation | Codecs vidéo et audio |
| Détection de projet et garde réseau | Pilotes et fonctions du système |
| Moteur de qualité adaptative, transfert de fichiers | Moteur de navigateur (WebView2) |
| Framework graphique, à terme | |

Écrire son propre chiffrement ne rendrait pas le produit plus propriétaire, seulement plus fragile. Signal et WhatsApp reposent eux aussi sur des primitives publiques.

**Règles**
- Les projets de la section 3 servent à comprendre et à comparer. **On n'en copie pas le code**, même sous MIT.
- Aucune dépendance GPL ou AGPL. MIT, BSD, zlib et Apache-2.0 sont compatibles avec un produit vendu, à condition de garder leurs mentions : `third_party/licenses` doit rester.
- SDL3 (zlib) et ImGui (MIT) **permettent déjà la vente**. Le framework maison est un choix de qualité et d'indépendance, pas une obligation légale.
- Chaque contributeur doit céder ses droits par écrit, sinon le code n'appartient pas clairement au projet. La provenance du code généré par IA est à documenter.

**Passer le dépôt en privé.** Seul un administrateur du dépôt, donc MONST-CODE, peut le faire : *Settings → General → Danger Zone → Change repository visibility → Make private*.
- Avant : inviter les contributeurs, chercher d'éventuels secrets dans l'historique.
- Effets : étoiles et abonnés perdus ; la protection des branches peut demander une offre payante ; les exécutions CI sont soumises à un quota.
- Limite : **les copies déjà faites ne disparaissent pas**, et un fork public resterait public.
- À faire tôt : cette stratégie est elle-même lisible par tous tant que le dépôt est public.

### 8.5 L'interface : deux volets

Un sélecteur en haut à gauche, toujours au même endroit : **Messages** (par défaut) et **Code**. Même compte, mêmes contacts, mêmes conversations. Les noms, chiffres et contenus des maquettes sont des exemples.

**Volet Messages**

![Volet Messages : statuts, dossiers, conversations et carte d'application en direct](maquettes/messages.png)

| Repris de Telegram | Repris de WhatsApp | Propre à Tatou |
|---|---|---|
| Dossiers, recherche rapide | Statuts de 24 h | **Message vivant** : une application en direct dans la conversation |
| Groupes, canaux, réponses, réactions | | Écran partagé depuis n'importe quelle conversation |
| Synchronisation entre appareils | | Espace projet relié au volet Code |
| Notes pour soi, gros fichiers | | |

On reprend des **usages**, pas les écrans, les icônes ni le code de ces produits.

**Volet Code**

![Volet Code : projet partagé, services détectés, invités, qualité et terminal](maquettes/code.png)

À gauche les projets, outils et salons. Au centre l'application partagée et le terminal. À droite ce qui est ouvert, ce qui reste privé, qui regarde et avec quelle qualité. « Arrêter » est toujours visible.

**Mobile**

![Mobile : liste des conversations et application partagée](maquettes/mobile.png)

Un parent peut masquer l'onglet Code. Un invité voit « Connexion moyenne », jamais des mégabits.

**Règles visuelles :** cuivre pour l'action, vert pour « en ligne » ou « en direct » uniquement, thèmes clair et sombre dans les deux volets, texte agrandissable, zones tactiles d'au moins 44 px, clavier et lecteur d'écran dès la conception.

**À dessiner ensuite :** inscription, appel vidéo, publication d'un statut, envoi de fichier, autorisation d'un port, états vides et erreurs.

### 8.6 Un seul cœur C++ pour tout

| Couche | Ordinateur | Web | Mobile |
|---|---|---|---|
| Cœur : protocole, chiffrement, synchronisation, historique | C++ natif | **Même C++ compilé en WebAssembly** | Même C++ |
| Affichage | SDL3 + ImGui, puis framework maison | Page web légère | À décider |
| Réseau | Direct, local ou relais | WebRTC, WebSocket | Direct ou relais |

Cela répond à la demande d'un « moteur » côté web : une règle s'écrit une fois. Le web garde des limites imposées par le navigateur : pas de détection des ports, pas de terminal, pas de découverte du réseau local.

**La supériorité de l'application installée est donc naturelle :** héberger un partage, détecter un projet, transférer à pleine vitesse, encoder par la carte graphique, fonctionner sans Internet sur le réseau local. Le web sert à **rejoindre en un clic**, l'application à **tout faire**.

### 8.7 Le serveur maison

- **Rôle :** comptes, appareils, contacts, file des messages, notifications, mise en relation, relais. Écrit en C++, déployable par nous.
- **Chiffrement de bout en bout par défaut** pour les conversations privées et les groupes : le serveur garde des messages qu'il ne peut pas lire. Chez Telegram, il est réservé aux « Secret Chats » : c'est un argument face à lui. Les canaux publics ne sont pas concernés.
- **Prix à payer :** la recherche se fait sur l'appareil, et un nouvel appareil doit recevoir l'historique d'un ancien ou d'une sauvegarde chiffrée. Perdre tous ses appareils sans sauvegarde, c'est perdre l'historique.
- **Méthode :** standard MLS (RFC 9420), bibliothèque reconnue, audit externe avant ouverture au public.
- **Sans Internet :** sur un même réseau local, les messages passent directement d'un appareil à l'autre.
- **À trancher :** identification par numéro de téléphone (simple pour la famille, coût des SMS) ou par nom d'utilisateur. Proposition : **nom d'utilisateur et QR code**, numéro facultatif.

### 8.8 Du Cameroun aux États-Unis

**Chemin :** connexion directe si possible, sinon relais. L'hôte n'a aucun port à ouvrir sur sa box.

**La qualité s'adapte seule.** L'application mesure en continu débit, pertes et délai. Elle baisse vite et remonte prudemment, pour éviter l'effet yo-yo. Chaque invité reçoit sa propre qualité : le plus lent ne pénalise pas les autres.

| Débit utile mesuré | Application ou code (texte net d'abord) | Vidéo ou animation (fluidité d'abord) |
|---|---|---|
| Moins de 0,3 Mb/s | Images fixes à chaque changement, voix gardée | Voix seule, proposée clairement |
| 0,3 à 1 Mb/s | 720p, 5 images/s | 360p, 15 images/s |
| 1 à 3 Mb/s | 1080p, 10 à 15 images/s | 480p à 720p, 24 images/s |
| 3 à 8 Mb/s | 1080p, 30 images/s | 1080p, 30 images/s |
| Plus de 8 Mb/s | 1440p et plus, 60 images/s | 1080p, 60 images/s |

*Ce sont des paliers de départ, à corriger par des mesures.* **Ordre de sacrifice :** fluidité, puis définition, puis image. La voix et les clics passent toujours en premier.

**Repère de terrain :** SpeedGeo indique pour le Cameroun environ 24 Mb/s en réception et 13 Mb/s en envoi (avril 2025 à mars 2026) ; DataReportal cite une médiane fixe de 11 Mb/s en réception. Un partage 1080p est donc réaliste, mais une moyenne cache les coupures. **La distance ajoute un délai qu'aucune optimisation ne supprime :** le curseur local doit réagir tout de suite, sans attendre le retour de l'image.

### 8.9 Les fichiers : aussi vite que le matériel le permet

Attention aux unités : 1 Go/s (gigaoctet) = 8 Gb/s (gigabit). **Aucun logiciel ne dépasse la carte réseau, le disque ou la ligne Internet.**

| Situation | Plafond réaliste | 10 Go en |
|---|---:|---:|
| Demande « 10 Go/s » | Exige un lien de 80 Gb/s et des disques de centre de données | 1 s |
| Demande « 400 Mo/s en local » | Exige un réseau **5 ou 10 Gb/s** et des SSD | 25 s |
| Câble 1 Gb/s, le plus courant | Environ 110 Mo/s | 1 min 30 |
| Câble 2,5 Gb/s | Environ 280 Mo/s | 36 s |
| Wi-Fi récent, proche de la borne | 50 à 150 Mo/s, très variable | 1 à 3 min |
| Internet à 13 Mb/s en envoi | Environ 1,6 Mo/s | 1 h 45 |

**Notre promesse : au moins 90 % de ce que le lien permet**, donc 400 Mo/s et plus sur un réseau 5 ou 10 Gb/s. C'est exigeant, vérifiable et honnête.

**Moyens :** blocs envoyés en parallèle, lecture et écriture asynchrones, chiffrement accéléré par le processeur, reprise après coupure, vérification d'intégrité, compression seulement si elle aide, blocs déjà reçus jamais renvoyés. Sur une ligne lente, ce sont la reprise et ces deux derniers points qui comptent.

**Terminal :** `tatou send fichier --to paul`, `tatou receive`, `tatou share 3000`. Le destinataire accepte toujours. Aucune commande ne donne accès au terminal ou au disque d'un autre.

### 8.10 Le framework maison

Écrire un framework complet avant le produit pourrait arrêter le projet. Il doit **naître du produit** :

1. **Isoler.** Les écrans n'appellent plus ImGui directement, mais notre propre couche (boutons, listes, bulles, thèmes).
2. **Remplacer par morceaux.** Texte, listes longues, animations, puis rendu par la carte graphique. SDL3 reste pour les fenêtres et les entrées.
3. **Retirer ImGui** quand plus aucun écran n'en dépend.
4. **En faire un produit** seulement s'il a prouvé sa valeur dans Tatou.

Points les plus durs : saisie de texte dans toutes les langues, emoji, lecteurs d'écran.

**Objectifs à mesurer sur un PC modeste (4 Go de mémoire) :** ouverture en moins d'une seconde, moins de 150 Mo de mémoire en messagerie, 60 images/s au défilement, processeur presque au repos quand rien ne bouge.

### 8.11 Roadmap révisée

Les portes de la section 7 restent la règle : on n'avance pas tant que la précédente n'est pas franchie.

| Étape | Contenu | Porte |
|---|---|---|
| **0. Assainir** | CI verte, licence propriétaire, dépôt privé, nom vérifié, document maître corrigé | Tests verts sous Windows et Linux, droits clairs |
| **1. Prouver** | Partage entre deux vrais PC, puis cinq | Une personne extérieure réussit sans aide |
| **2. Dessiner** | Parcours complets des deux volets, essais sur papier ou maquette | Un parent envoie un message et un statut sans explication |
| **3. Messages** | Serveur maison, comptes, conversations chiffrées, images, couche graphique isolée | Une famille l'utilise une semaine |
| **4. Code** | Projet détecté, fichiers, commandes `tatou` | Cinq services partagés en un clic, 90 % du débit local atteint |
| **5. Internet** | Connexion directe et relais, qualité adaptative, client web | Une heure de partage Cameroun–États-Unis sans coupure |
| **6. Étendre** | Statuts, voix, appels, mobile, canaux | Appel stable à quatre |
| **7. Framework** | Retrait d'ImGui | Aucun écran n'en dépend |

**Ordre assumé :** la messagerie passe avant Internet, car elle est l'écran par défaut. Le partage existe déjà et garde l'avance technique du projet.

**Ce qui est repoussé volontairement :** boutique, grands serveurs publics, framework vendu séparément, agents IA. Discord se gagne groupe par groupe : une équipe de développeurs, puis ses clients, puis leurs proches.

### 8.12 Ce qu'il reste à trancher

| Question | Proposition |
|---|---|
| Le nom Tatou est-il libre de droits ? | Recherche de marque à faire avant toute communication |
| Qui détient les droits ? | Une personne ou une société, à nommer dans la licence |
| Comment gagner de l'argent ? | Messagerie gratuite ; offre payante pour les développeurs (relais, durée, taille d'équipe) |
| Qui paie les serveurs et relais ? | Budget à chiffrer avant l'étape 5 : un partage à 2 Mb/s consomme environ 0,9 Go par heure et par invité |
| Données personnelles et modération | Règles, signalement et suppression de compte avant toute ouverture publique |

**Sources du volet :** [Telegram, FAQ technique](https://core.telegram.org/techfaq), [Matrix](https://matrix.org/about), [visibilité d'un dépôt GitHub](https://docs.github.com/en/repositories/managing-your-repositorys-settings-and-features/managing-repository-settings/setting-repository-visibility), [SpeedGeo Cameroun](https://www.speedgeo.net/statistics/cameroon), [DataReportal Cameroun 2026](https://datareportal.com/reports/digital-2026-cameroon), [Tātou](https://saasbrowser.com/ca/saas/472780/tatou). Domaines vérifiés par RDAP. Débits de fichiers calculés, pas mesurés.
