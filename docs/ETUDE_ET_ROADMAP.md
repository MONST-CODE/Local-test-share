# DevLink : étude comparative et roadmap

> **Étude préalable.** Elle a servi de base au travail fait ensuite. Ce qui a réellement été construit, le produit **DEVSKY**, est décrit dans [`realisation/README.md`](realisation/README.md).

Date : 22 décembre 2026. Statut : base de discussion, aucune ligne de code n'a été modifiée. État décrit : `main` après la fusion de la PR #8 (`1fd7f73`).

**Sources.** Code de `main` (`1fd7f73`), API GitHub du jour (étoiles, licences, activité), README des projets cités. Les concurrents ont été étudiés par leur documentation, pas par un audit de leur code. DevLink n'a été ni compilé ni lancé pour cette étude.

> **Mise à jour du 22 décembre 2026 :** les décisions ouvertes de la section 7 sont tranchées. La vision et la roadmap en vigueur sont dans la [section 8](#8-nouveau-volet--la-vision-devsky).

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

| # | Décision | Recommandation |
|---|---|---|
| 1 | Temporaire ou permanent ? | **Les deux** : partage d'application temporaire, conversations permanentes. Le document maître doit le dire |
| 2 | Interface | Garder le moteur C++ et ImGui pour l'hôte ; **client web** pour les invités et la messagerie |
| 3 | Base de la messagerie permanente | Prototype **Matrix** d'abord ; serveur maison seulement si l'intégration échoue |
| 4 | Licence | **Apache-2.0** pour favoriser l'adoption ; AGPL si la priorité est d'empêcher une reprise commerciale fermée |
| 5 | Nom | Choisir un seul nom : le code emploie « DevLink », « DEVSKY » et « plpt ». Vérifier sa disponibilité (marque, domaine) avant toute communication |

### Risques principaux

| Risque | Parade |
|---|---|
| Tout construire à la fois | Respecter les portes |
| Fuite de données d'un hôte | Un clic explicite, bases jamais exposées, audit externe avant l'ouverture à Internet |
| Coût et abus d'un relais public | Direct d'abord, quotas, auto-hébergement |
| Modération dès qu'il y a du public | Rester sur invitation jusqu'à l'étape 5 |
| Piik ou Sharkord ajoutent le partage de projet local | Avancer vite sur les étapes 2 et 3 |

## 8. Nouveau volet : la vision DEVSKY

> **En cours de révision :** la [section 9](#9-stratégie-repensée--une-messagerie-pour-tous-un-atelier-pour-les-développeurs) propose de revoir le socle, le mobile et la roadmap. Elle attend validation.

Date : 22 décembre 2026. Décisions du propriétaire du produit. **En cas de contradiction, cette section remplace les recommandations des sections 5 à 7.** Aucun code n'est écrit à ce stade. Les choix marqués « proposé » viennent de cette étude et restent à confirmer par un prototype.

### 8.1 L'idéologie

> **DEVSKY : tu parles, tu montres, tu envoies. Au même endroit.**

1. **D'abord une messagerie.** Un père ou une mère ouvre l'application et parle à quelqu'un, sans rien apprendre de technique.
2. **Un atelier à côté.** Le développeur bascule sur le volet Code et y trouve tout ce qui le concerne.
3. **La vitesse est une fonction.** L'application native C++ doit être nettement meilleure que la version web.
4. **Notre produit, notre code.** On étudie les autres pour comprendre, puis on conçoit nous-mêmes.
5. **Rien n'est partagé sans un geste explicite.**
6. **On n'annonce que ce qui a été mesuré.**

### 8.2 Décisions arrêtées

| # | Sujet | Décision |
|---|---|---|
| 1 | Durée | **Les deux** : partage d'application temporaire, conversations permanentes ([ADR-020](ADR/ADR-020-conversations-permanentes.md)) |
| 2 | Interface | Application native C++ en priorité ; client web en complément |
| 3 | Messagerie | **Serveur maison**. Matrix est écarté |
| 4 | Licence | **Propriétaire**, tous droits réservés. Apache-2.0 est écartée |
| 5 | Nom | **DEVSKY** pour l'instant ; nom définitif plus tard (8.3) |
| 6 | SDL3 et Dear ImGui | Utilisés pour débuter, sans commercialisation à ce stade ; remplacés ensuite par un framework maison |
| 7 | Modèle d'interface | Telegram pour la messagerie, WhatsApp seulement pour les statuts |

*Matrix, pour mémoire :* c'est un protocole ouvert de messagerie, avec des serveurs déjà écrits par d'autres. Il ferait gagner du temps, mais le cœur du produit ne nous appartiendrait pas. D'où le choix du serveur maison.

### 8.3 Le nom : DEVSKY

**Décision du 22 décembre 2026 : on garde DEVSKY pour l'instant.** Le nom définitif, simple et facile à retenir, sera choisi plus tard. Le dépôt et le code ne changent pas.

Pistes déjà examinées, pour ne pas refaire la recherche :

| Nom | Constat du 22 décembre 2026 |
|---|---|
| Sapajou | Aucune application de ce nom sur l'App Store (France, Cameroun, États-Unis) ; `sapajou.app` sans enregistrement trouvé, `sapajou.com` pris |
| Tatou | Une application porte exactement ce nom, un logiciel « Tātou » existe, et la recherche renvoie surtout des applications de tatouage |
| Hibou, Loulou, Caribou, Kangourou | Applications du même nom, ou très proche, déjà présentes |

**Avant tout nom définitif :** recherche de marque (OAPI, INPI, EUIPO, USPTO) et réservation du domaine.

### 8.4 Ce que « propriétaire » veut dire ici

**Écrit par nous :** serveur, protocole applicatif, comptes, synchronisation, messagerie, partage, adaptation de la qualité, transfert de fichiers, interface, puis framework graphique.

**Non réécrit :** chiffrement et TLS, codecs vidéo et audio, interfaces du système, moteur web. Le document maître (§2.3 et §2.4) pose déjà cette limite, et l'ancien canal chiffré maison du projet contenait une vraie faille. Nos algorithmes ne seraient pas plus « à nous » s'ils étaient cassables.

**Règle de travail**
- Aucun code copié depuis un autre projet, même sous licence MIT. Les projets de la section 3 servent à comprendre les idées.
- Chaque dépendance conservée est inventoriée, isolée derrière notre propre interface et remplaçable.
- Chaque contributeur cède ses droits par écrit, et la provenance du code généré par IA est documentée.
- Aucune dépendance GPL ou AGPL.
- Les mentions de licence de ces dépendances restent livrées avec le produit : c'est une obligation, même dans un logiciel propriétaire.

**À savoir :** SDL3 (zlib) et Dear ImGui (MIT) autorisent déjà la vente d'un produit fermé. Les remplacer est un choix d'identité et de qualité, pas une contrainte juridique.

### 8.5 Licence et dépôt privé

Texte proposé pour le fichier `LICENSE`, à faire relire par un juriste :

> Copyright © 2026 [titulaire à préciser]. Tous droits réservés. Ce logiciel, son code source et sa documentation sont confidentiels et propriétaires. Toute copie, utilisation, modification, distribution, revente ou création d'œuvre dérivée, même à titre personnel, est interdite sans autorisation écrite préalable du titulaire. Les composants tiers restent soumis à leurs licences respectives.

**À régler avant de l'ajouter**
- **Qui est le titulaire ?** L'historique Git contient deux auteurs, `MONST-CODE` et `manonnathan`. Un accord écrit entre eux doit dire à qui appartiennent les droits.
- **Les utilisateurs** auront besoin de conditions d'utilisation séparées : elles leur donnent le droit de se servir de l'application, pas de la copier ni de la revendre.

**Passer le dépôt en privé.** Il est actuellement **public**, sans licence et sans fork connu. Le propriétaire du dépôt (`MONST-CODE`) ouvre *Settings → General → Danger Zone → Change repository visibility → Make private*. Ensuite :
- chercher **avant** d'éventuels secrets dans l'historique ;
- vérifier que chaque collaborateur garde son accès ;
- prévoir un autre lieu de téléchargement, car les fichiers du dépôt ne seront plus publics ;
- vérifier le quota GitHub Actions du compte ;
- se souvenir que les copies déjà téléchargées ne peuvent pas être reprises.

### 8.6 Architecture cible (proposée)

```text
              CŒUR DEVSKY (C++20, écrit une fois)
     protocole · comptes · synchronisation · transferts · qualité
           |                    |                      |
   Application native      Client web            Serveur maison
   Windows, puis Linux     cœur compilé en       comptes, messages,
   et mobile               WebAssembly           présence, relais
```

- **Client web.** Le même cœur C++ est compilé en WebAssembly ; l'affichage reste en HTML et CSS, mieux adapté au texte, au mobile et à l'accessibilité. *Repli :* si le prototype se révèle trop lourd ou trop complexe, le client web est écrit en TypeScript avec le même protocole.
- **Serveur.** Un seul programme C++, facile à installer. Il garde les messages quand les correspondants sont absents.
- **Connexion.** Directe quand c'est possible, sinon par notre relais. Aucun service de tunnel tiers (ADR-003 maintenue).
- **Confidentialité.** Les conversations privées sont chiffrées de bout en bout dès la première version publique. L'ajouter après coup casserait l'historique et le multi-appareil. Une bibliothèque éprouvée est obligatoire.
- **Navigateur.** WebTransport est pris en charge par les navigateurs récents (Safari depuis la version 26.4). Il passe par un serveur ; une liaison directe avec un navigateur demande toujours WebRTC.

**Pourquoi l'application native sera supérieure**

| Fonction | Native | Web |
|---|---|---|
| Messages, statuts, appels | Oui | Oui |
| Voir un écran ou une application partagée | Qualité maximale | Oui, limitée par le navigateur |
| Détecter et partager ses projets locaux | **Oui** | Non |
| Envoi de fichiers | Vitesse maximale, reprise, ligne de commande | Oui, plus lent |
| Fonctionnement sans Internet, en réseau local | **Oui** | Très limité |

### 8.7 Partage d'écran et qualité automatique

Objectif : une personne au Cameroun montre son écran à une personne aux États-Unis, si la connexion le permet.

Le moteur mesure en continu le débit, le délai et les pertes. Il **baisse vite** quand la connexion se dégrade et **remonte lentement** quand elle s'améliore, pour éviter que l'image oscille.

| Niveau | Débit disponible (départ, à mesurer) | Image | Priorité |
|---|---|---|---|
| Excellent | plus de 15 Mbit/s | 1440p ou plus, 60 images/s | Fidélité |
| Bon | 5 à 15 Mbit/s | 1080p, 30 à 60 images/s | Équilibre |
| Moyen | 1,5 à 5 Mbit/s | 720p, 15 à 30 images/s | Fluidité |
| Faible | 0,3 à 1,5 Mbit/s | 480p à 720p, 5 à 10 images/s | Texte lisible |
| Minimal | moins de 0,3 Mbit/s | Image fixe rafraîchie | **Voix et messages d'abord** |

- **Deux profils :** « Texte et code » garde la netteté et réduit les images par seconde ; « Vidéo et jeu » fait l'inverse.
- Seules les zones modifiées sont envoyées. L'encodage utilise la carte graphique quand elle le permet.
- L'utilisateur voit un mot simple (« Connexion faible »), jamais des chiffres. Le volet Code affiche les détails.
- Chaque invité reçoit sa propre qualité : le plus lent ne pénalise pas les autres.
- **Repère de terrain :** SpeedGeo indique pour le Cameroun environ 24 Mbit/s en réception et 13 Mbit/s en envoi (avril 2025 à mars 2026). Un partage en 1080p est réaliste, mais une moyenne cache les coupures.
- **La distance a un coût physique :** le délai entre deux continents ne peut pas être supprimé, seulement masqué en partie.

**Changement de périmètre.** Le partage d'écran est désormais voulu. Il est en **lecture seule par défaut**, avec choix de la fenêtre ou de l'écran et un indicateur permanent. Le contrôle à distance d'un bureau complet reste exclu.

### 8.8 Fichiers : objectifs de vitesse réalistes

La vitesse est plafonnée par le maillon le plus lent : réseau, disque ou processeur.

| Liaison | Maximum théorique | 400 Mo/s possible ? |
|---|---:|---|
| Ethernet 1 Gbit/s | 125 Mo/s | Non |
| Ethernet 2,5 Gbit/s | 312 Mo/s | Non |
| Ethernet 5 Gbit/s | 625 Mo/s | **Oui** |
| Ethernet 10 Gbit/s | 1 250 Mo/s | **Oui** |
| Câble USB 5 Gbit/s | 625 Mo/s avant pertes | Limite, à mesurer |
| Wi-Fi | Très variable | Seulement avec du Wi-Fi récent, tout près |

- **En local :** 400 Mo/s est l'objectif **sur du matériel capable**. L'engagement général est d'utiliser **au moins 90 % du débit réellement disponible**.
- **En ligne :** 10 Go/s représentent 80 Gbit/s, hors de portée d'une connexion Internet de particulier. La cible est donc la même : 90 % du débit de la connexion la plus lente des deux.
- **Moyens :** plusieurs flux parallèles, lecture et envoi simultanés, compression seulement quand elle fait gagner du temps, vérification d'intégrité par bloc, **reprise après coupure**.

**Par le terminal**, avec une commande à la syntaxe provisoire :

```text
devsky send build.zip --to paul
devsky receive
devsky share 3000
```

Cette commande envoie **un fichier choisi par son propriétaire**, et le destinataire doit l'accepter. Elle ne donne jamais accès au terminal ni au disque de l'autre.

### 8.9 L'interface complète

**Principe :** une seule application, deux volets, comme les onglets d'une application de bureau moderne. **Messages** est toujours le volet par défaut. **Code** s'active dans les réglages ou à la première utilisation d'un outil de développement : un parent peut ne jamais le voir.

#### Maquettes

Les noms, prix et mesures affichés sont des exemples. En cas d'écart de détail, les règles écrites plus bas prévalent.

![Volet Messages : statuts, dossiers, conversations et carte vivante](maquettes/messages.png)

![Volet Code : projet, services détectés, invités, qualité et terminal](maquettes/code.png)

![Téléphone : liste des conversations et application partagée](maquettes/mobile.png)

#### Volet Messages (ordinateur)

```text
+----+----------------------+--------------------------------+---------------+
|    | [ Messages | Code ]  |  Maman              appel  ... |  Infos        |
| () | Rechercher           |  en ligne                      |  photo, nom   |
|    | (o)(o)(o) statuts    |--------------------------------|               |
| M  | Tous Famille Travail |            Bonjour maman !  vv |  Médias       |
| A  |----------------------|  Bonjour, tu manges quand ?    |  Fichiers     |
| C  | Maman        12:04 2 |                                |  Liens        |
|    | Équipe site  11:50   |  +--------------------------+  |  Applications |
|    | Karim        hier    |  | Ma boutique   EN DIRECT  |  |  partagées    |
|    |                      |  |        [ Ouvrir ]        |  |               |
| R  |          (+) nouveau |  +--------------------------+  |               |
|    |                      |  + Écrire un message...    mic |               |
+----+----------------------+--------------------------------+---------------+
 M messages   A appels   C contacts   R réglages
```

- **Repris de l'esprit Telegram :** dossiers, recherche globale instantanée, réponses par glissement, messages modifiables, groupes et canaux, « Messages enregistrés », synchronisation entre appareils, raccourcis clavier, animations brèves.
- **Repris de l'esprit WhatsApp :** les **statuts** seulement. Photo, texte ou vidéo pendant 24 heures, avec choix de qui peut voir.
- **Propre à DEVSKY :** la **carte vivante**. Une application ou un écran partagé apparaît dans la conversation et s'ouvre d'un clic. Une fois le partage terminé, la carte indique « Terminé ».
- On s'inspire des usages. Les icônes, sons, textes, dessins et le code de Telegram et WhatsApp ne sont pas repris.

#### Volet Code (ordinateur)

```text
+----+----------------------+--------------------------------+---------------+
|    | [ Messages | Code ]  |  ma-boutique          [Partager]|  Session     |
| () | + Nouveau partage    |--------------------------------|  Karim   voit |
|    |                      |  Site       3000   partagé     |  Awa   pilote |
| P  | PROJETS              |  API        5470   partagé     |               |
| E  |  ma-boutique    o    |  PostgreSQL 5400   protégé     |  Discussion   |
| F  |  api-mobile          |--------------------------------|  du projet    |
| S  | EN COURS             |                                |               |
|    |  Démo client  2 pers |     Aperçu en direct           |  Signalements |
|    | RÉCENTS              |                                |  Bouton caché |
| R  |  build.zip   envoyé  |  Réseau : bon   28 ms   1080p  |  Page lente   |
+----+----------------------+--------------------------------+---------------+
 P projets   E écran   F fichiers   S signalements   R réglages
```

- **Partager** propose d'abord **où** : *Réseau local* ou *En ligne*. Puis **quoi** : projet, fenêtre, écran ou fichier. Puis **avec qui**.
- Les bases de données apparaissent « protégées » et ne peuvent pas être partagées.
- Un partage ouvert reste visible en permanence, avec un bouton **Arrêter** accessible partout.
- La discussion du projet est la même conversation que dans Messages : rien n'est dupliqué.

#### Téléphone

- Barre basse : **Messages, Statuts, Appels, Réglages**, plus **Code** s'il est activé.
- Un seul écran à la fois : liste, puis conversation, puis infos. Actions principales à portée de pouce.
- Le volet Code sur téléphone sert à **regarder, tester et signaler**, pas à héberger un projet.

#### Premier lancement

1. Choisir un nom et une photo.
2. Ajouter quelqu'un : QR code, lien ou identifiant.
3. Écrire. Aucune question technique, aucun mot comme « port » ou « serveur ».

#### Identité visuelle

L'ambiance existante, brun, cuivre et crème, est conservée : elle distingue DEVSKY du bleu de Telegram et du vert de WhatsApp.

| Rôle | Sombre | Clair |
|---|---|---|
| Fond | `#17100E` | `#FAF3EC` |
| Surface | `#241A16` | `#FFFFFF` |
| Texte | `#FAF0E6` | `#1C1210` |
| Texte secondaire | `#B9A79C` | `#6E5A50` |
| Accent (cuivre) | `#D08A5B`, texte sombre dessus | `#965936`, texte blanc dessus |

- **Logo :** la marque actuelle `<-D->` est conservée tant que le nom définitif n'est pas choisi. Elle doit rester lisible à 16 pixels.
- Coins arrondis, espaces généreux, une seule couleur d'accent. Le cuivre signale l'action principale ou ce qui est en direct, rien d'autre.
- Animations de 120 à 220 ms, désactivées si le système demande moins de mouvement.
- Chaque écran prévoit ses états vide, chargement, hors ligne et erreur.
- Texte agrandissable à 200 %, navigation complète au clavier, compatibilité avec les lecteurs d'écran.

#### Maquettes à produire

Faites : Messages (clair), Code (sombre), téléphone (liste et partage). Restent : Messages sombre, Code clair, conversation et statuts sur téléphone, appel, envoi de fichier, premier lancement, états vides et erreurs. Les images générées servent de **direction artistique** : elles sont ensuite redessinées par nous, car une image générée contient souvent des textes et des détails faux.

### 8.10 Le framework graphique maison

Il remplace SDL3 et Dear ImGui **par morceaux**, sans jamais bloquer le produit.

| Étape | Contenu | Porte |
|---|---|---|
| A | Notre couche au-dessus d'ImGui : couleurs, composants, mise en page, animations | Aucun écran n'appelle ImGui directement |
| B | Notre moteur de rendu : formes, images, ombres, texte | Même écran, rendu identique ou meilleur, à 60 images/s |
| C | Texte complet : émojis, langues écrites de droite à gauche, saisie, sélection, lecteurs d'écran | Un parent écrit un message sans gêne |
| D | Notre gestion des fenêtres et entrées, à la place de SDL3 | Windows, puis Linux, sans régression |

L'étape C est la plus difficile, et c'est celle dont une messagerie dépend le plus. Tant qu'elle n'est pas franchie, les essais avec des personnes non techniques se font avec le client web. La commercialisation attend l'étape D, selon la décision 6.

**Objectifs à mesurer sur un PC modeste (4 Go de mémoire) :** ouverture en moins d'une seconde, moins de 150 Mo de mémoire en messagerie, 60 images/s au défilement, processeur presque au repos quand rien ne bouge.

### 8.11 Roadmap révisée

Elle remplace celle de la section 7. La règle des portes ne change pas.

| Étape | Contenu | Porte |
|---|---|---|
| **0. Assainir** | CI, dépôt privé, titulaire et licence, maquettes validées | CI verte sous Windows et Linux ; droits clarifiés |
| **1. Prouver** | Partage actuel entre deux PC, puis cinq invités | Une personne extérieure teste une vraie application sans aide |
| **2. Projet détecté** | Section 4 | Cinq services partagés en un clic, base inaccessible |
| **3. Messagerie** | Serveur maison, comptes, contacts, historique, volet Messages, client web | Une famille l'utilise une semaine sans aide |
| **4. En ligne** | Relais, partage d'écran, qualité automatique | Une session Cameroun – États-Unis de 30 minutes reste utilisable malgré une baisse de débit provoquée |
| **5. Fichiers** | Transfert local et en ligne, terminal, reprise | 90 % du débit disponible ; 400 Mo/s sur une liaison de 5 Gbit/s ou plus |
| **6. Vie quotidienne** | Statuts, appels, applications mobiles | Appel stable à quatre |
| **7. Indépendance** | Framework maison, étapes B à D | SDL3 et ImGui retirés ; commercialisation possible |

L'étape A du framework commence avec l'étape 3, pour ne pas écrire deux fois l'interface.

### 8.12 Ce qui reste à trancher

| Question | Pourquoi maintenant |
|---|---|
| Qui est le titulaire des droits ? | Bloque la licence |
| Qui héberge et paie le serveur et le relais ? | Un partage à 2 Mbit/s consomme environ 0,9 Go par heure et par invité |
| Inscription par numéro, e-mail ou simple identifiant ? | Le numéro facilite la recherche d'amis, mais les SMS sont payants |
| Quelles données garde le serveur, et combien de temps ? | Nécessaire avant d'accueillir de vrais utilisateurs |

**Risque principal :** serveur, messagerie, vidéo, transfert et framework sont chacun un projet entier. Les mener tous à la fois est la façon la plus sûre de n'en finir aucun. L'ordre ci-dessus compte autant que les idées.

**Sources ajoutées :** [SpeedGeo Cameroun](https://www.speedgeo.net/statistics/cameroon), [visibilité d'un dépôt GitHub](https://docs.github.com/en/repositories/managing-your-repositorys-settings-and-features/managing-repository-settings/setting-repository-visibility), [Tātou](https://saasbrowser.com/ca/saas/472780/tatou), recherche App Store et registres de domaines (RDAP).

## 9. Stratégie repensée : une messagerie pour tous, un atelier pour les développeurs

Date : 22 décembre 2026. **Statut : proposition à valider.** Une fois validée, elle remplacera les points contraires de la section 8 : serveur maison (8.2), cœur WebAssembly (8.6), réseau maison (8.4) et roadmap (8.11). Le document maître et l'ADR-020 seront alors alignés. Aucun code n'est écrit. La section 10 la complète pour le contexte camerounais et prime en cas de différence.

### 9.1 Ce qu'on construit

> **Un seul compte, deux volets.** Messages pour parler à tout le monde. Code pour travailler, montrer et se réunir.

| | Messages (par défaut) | Code |
|---|---|---|
| Pour qui | Parents, neveux, amis, tout le monde | Développeurs, clients, testeurs |
| On y fait | Écrire, appeler, envoyer photos et vocaux, publier un statut | Se réunir, partager une application, un écran ou des fichiers, recevoir des retours |
| Référence | Telegram, avec les statuts de WhatsApp | Google Meet pour les réunions, avec ce que Meet ne fait pas |
| Premier appareil | **Téléphone** | **Ordinateur** |
| Mots interdits | Port, serveur, protocole, clé | Aucun |

**Le pont entre les deux est notre force :** le développeur partage depuis Code, son père ou son client reçoit une carte dans Messages et l'essaie d'un clic.

### 9.2 Matrix : validé, pour les bonnes raisons

**Correction importante : WhatsApp n'utilise pas Matrix.** Il utilise le protocole **Signal**, d'après son propre document de sécurité. En Europe, il s'ouvre depuis novembre 2025 à des applications tierces, d'abord BirdyChat et Haiket. Matrix n'en fait pas partie, à part des travaux annoncés comme expérimentaux. **Choisir Matrix ne permettra donc pas d'écrire à un contact WhatsApp.**

**Pourquoi Matrix reste un bon choix**

| Ce qu'il apporte déjà | Ce qu'il ne règle pas |
|---|---|
| Comptes, salons, historique, plusieurs appareils | L'interface, qui fera la différence |
| Chiffrement de bout en bout du contenu | Le serveur voit encore **qui** parle à **qui** et **quand** |
| Bibliothèques réutilisables dans un produit fermé | La récupération des clés, à rendre simple pour un parent |
| Le temps d'une équipe entière de spécialistes | Le coût des serveurs, la modération, les notifications |

**Et le propriétaire ?** WhatsApp a fait le même choix : un protocole public pour la sécurité, un produit fermé autour. **Restent à nous :** les applications, l'interface, le volet Code, le partage, la détection de projet, la qualité automatique et le transfert de fichiers. **Ne sont plus à nous :** le protocole de messagerie et le serveur de base.

**Réglages proposés**
- Notre propre serveur, **fermé aux autres serveurs Matrix** au départ : moins de spam, de modération et de risques.
- Chiffrement **toujours actif** pour les conversations privées et les groupes. Matrix le laisse facultatif : c'est à nous de l'imposer.
- Aucun pont vers WhatsApp, Telegram ou Discord : les ponts étudiés sont en AGPL, et ces services n'ont pas donné leur accord.

### 9.3 Les dépôts analysés

Données GitHub du 22 décembre 2026. Étude des licences et de la documentation, pas audit du code. Ce tableau complète ceux de la section 3.

**Messagerie Matrix**

| Projet | Étoiles | Licence | Notre usage |
|---|---:|---|---|
| [matrix-rust-sdk](https://github.com/matrix-org/matrix-rust-sdk) | 2 389 | Apache-2.0 ✅ | **Retenu** pour ordinateur et mobile |
| [matrix-js-sdk](https://github.com/matrix-org/matrix-js-sdk) | 2 217 | Apache-2.0 ✅ | **Retenu** pour l'interface web |
| [vodozemac](https://github.com/matrix-org/vodozemac) | 430 | Apache-2.0 ✅ | Chiffrement, déjà inclus dans le SDK Rust |
| [Tuwunel](https://github.com/matrix-construct/tuwunel) | 2 913 | Apache-2.0 ✅ | **Serveur à essayer en premier.** Son README le dit financé surtout par la Suisse, où il sert déjà aux citoyens |
| [Continuwuity](https://github.com/continuwuity/continuwuity) | 1 243 | Apache-2.0 ✅ | Serveur de repli |
| [Synapse](https://github.com/element-hq/synapse) | 4 896 | AGPL ⚠️ | Référence de comparaison. Toute modification proposée en ligne devrait être publiée |
| [mtxclient](https://github.com/Nheko-Reborn/mtxclient) | 44 | MIT ✅ | C++, mais peu actif : écarté |
| [Element](https://github.com/element-hq/element-web), [Cinny](https://github.com/cinnyapp/cinny), [FluffyChat](https://github.com/krille-chan/fluffychat) | 13 719 / 4 027 / 3 377 | AGPL ⚠️ | Idées seulement |

**Réunions**

| Projet | Étoiles | Licence | Ce qu'on en retient |
|---|---:|---|---|
| [LiveKit](https://github.com/livekit/livekit) | 22 810 | Apache-2.0 ✅ | **Retenu** comme serveur audio et vidéo |
| [LiveKit C++](https://github.com/livekit/client-sdk-cpp) | 74 | Apache-2.0 ✅ | Relie notre moteur C++ aux réunions. Jeune : à éprouver tôt |
| [LiveKit Meet](https://github.com/livekit-examples/meet) | 1 015 | Apache-2.0 ✅ | Exemple complet à étudier |
| [La Suite Meet](https://github.com/suitenumerique/meet) | 2 545 | MIT ✅ | Meet de l'État français, construit sur LiveKit. Son chiffrement de bout en bout est encore « à venir » : point à éprouver chez nous dès l'étape 1 |
| [Jitsi Meet](https://github.com/jitsi/jitsi-meet) | 30 482 | Apache-2.0 ✅ | La référence mûre. **Plan B** |
| [mediasoup](https://github.com/versatica/mediasoup) | 7 440 | ISC ✅ | Moteur C++ performant, mais tout le reste est à écrire |
| [Galene](https://github.com/jech/galene) | 1 475 | MIT ✅ | Très léger : modèle de sobriété |
| [BigBlueButton](https://github.com/bigbluebutton/bigbluebutton) | 9 307 | LGPL ⚠️ | Idées pour les cours : tableau, petits groupes |
| [Element Call](https://github.com/element-hq/element-call) | 1 043 | AGPL ⚠️ | Idées seulement. Associe déjà Matrix et LiveKit : **notre combinaison est éprouvée** |

### 9.4 Le téléphone d'abord, pour Messages

**C'est le plus grand changement proposé.** Un père, une mère ou un neveu utilise WhatsApp sur son téléphone. La section 8 plaçait le mobile à l'étape 6 : à ce rythme, ils ne viendraient jamais.

| Option | Avantage | Inconvénient |
|---|---|---|
| **A. Une interface Messages commune, en technologie web (recommandée)** | Écrite une fois pour téléphone, navigateur et ordinateur. Émojis, clavier, langues et lecteurs d'écran fonctionnent tout de suite | L'écran Messages n'est pas dessiné en C++ |
| B. Tout en C++ avec ImGui, puis framework maison | Indépendance complète | Pas de mobile avant longtemps ; saisie de texte et accessibilité à écrire |

**Avec l'option A, le C++ reste le cœur de la puissance :** capture, encodage, détection des ports, transfert de fichiers, qualité automatique, terminal. L'application Windows affiche Messages avec WebView2, **déjà utilisé par le projet**. Le framework maison devient un projet de long terme, consacré d'abord au volet Code.

**Sur téléphone :** site installable d'abord, pour essayer vite ; puis vraies applications Android et iPhone, nécessaires pour faire sonner un appel de façon fiable.

```text
        MESSAGES (téléphone, web, ordinateur)      CODE (ordinateur)
        interface commune                          moteur natif C++
                    |                                     |
        +-----------+------------------+------------------+
        |                              |                  |
   Serveur Matrix                Serveur LiveKit     Lien direct
   messages, comptes             appels, réunions,   fichiers et partage
   (chez nous)                   partage en ligne    en réseau local
```

### 9.5 Les réunions du volet Code

![Réunion : application en direct, participants et retours](maquettes/reunion.png)

Google Meet gratuit réunit jusqu'à 100 personnes, mais arrête les réunions à trois ou plus au bout de 60 minutes. Le battre sur le nombre serait coûteux et inutile. **On le bat sur le travail :**

| Dans Google Meet | Dans DEVSKY |
|---|---|
| On regarde une image de l'écran | On **manipule** l'application, chacun son tour |
| « Tu peux cliquer là ? » | « Je te passe la main » |
| Les défauts se perdent à l'oral | Chaque retour garde capture, page et taille d'écran |
| La réunion finie, il ne reste rien | Notes, retours et fichiers restent dans le salon du projet |

**Première version :** lien d'invitation, salle d'attente, invité sans compte dans le navigateur, micro, caméra, écran, application en direct, main levée, discussion, retours. **Palier de départ : 10 personnes**, puis 25 après mesure.

**Ensuite :** calendrier, sous-titres, enregistrement. Attention : avec le chiffrement de bout en bout, le serveur ne peut pas enregistrer ; ce sera à l'appareil d'un participant de le faire, avec l'accord visible de tous.

**Connexion faible :** la voix passe avant tout, puis le texte net, puis la vidéo des visages (section 8.7).

### 9.6 Devenir un rival

Personne ne quitte WhatsApp pour une copie de WhatsApp : ses contacts y sont. On gagne **groupe par groupe**, avec une raison d'entrer.

| Face à | Sa force | Notre angle |
|---|---|---|
| **WhatsApp** | Tout le monde y est | Inscription sans numéro obligatoire, grands fichiers, vraie version ordinateur |
| **Telegram** | Rapide, riche | Chiffrement de bout en bout **par défaut**, réservé chez lui aux « Secret Chats » |
| **Discord** | Communautés, voix | Pas de pièce d'identité demandée à tous ; interface simple ; atelier intégré |
| **Google Meet** | Rien à installer | Application manipulable, retours conservés |

**Une occasion existe côté Discord :** son projet de vérification d'âge, annoncé pour mars 2026 puis repoussé au second semestre, a poussé des utilisateurs à chercher ailleurs. La presse cite Stoat, TeamSpeak, Matrix et Signal. La protection des mineurs reste une obligation : il faudra une réponse sérieuse, pas une absence de règles.

**L'ordre de conquête**
1. **Cinq équipes de développeurs** qui font leurs revues dans Code.
2. **Leurs clients et testeurs**, qui entrent par un lien, sans compte.
3. **Leurs familles et amis**, invités dans Messages par quelqu'un qu'ils connaissent.
4. **Les communautés**, quand la modération est prête.

**Ce qui prouvera que ça marche :** sur 100 invités, combien reviennent la semaine suivante ; combien de groupes sont encore actifs après un mois ; combien de personnes chaque utilisateur amène. Pas le nombre de téléchargements.

### 9.7 Le niveau d'exigence

| Moment | Exigence |
|---|---|
| Première ouverture | Premier message envoyé en moins d'une minute, sans aide |
| Envoi d'un message | Affiché aussitôt, même hors ligne, puis envoyé au retour du réseau |
| Coupure de réseau | Aucun message perdu, aucun doublon |
| Téléphone perdu | Conversations retrouvées avec une procédure qu'un parent comprend |
| Réunion | Un invité rejoint en deux clics |
| Partage | Aucun port ni base exposé sans accord |
| Accessibilité | Texte à 200 %, clavier, lecteur d'écran |

### 9.8 Roadmap proposée

| Étape | Contenu | Porte |
|---|---|---|
| **0. Assainir** | Tests automatiques réparés, dépôt privé, titulaire des droits | Tests verts sous Windows et Linux |
| **1. Éprouver le socle** | Petits prototypes jetables : Matrix, LiveKit, interface dans WebView2 | Deux comptes échangent un message chiffré ; un appel à trois tient ; C++ publie une image dans LiveKit |
| **2. Messages** | Inscription, contacts, conversations, groupes, photos, vocaux, notifications, téléphone | **Une famille l'utilise une semaine sans aide** |
| **3. Code** | Réunions, application en direct, projet détecté, retours | **Une équipe y fait trois vraies revues à la place de Meet** |
| **4. À distance** | Relais, qualité automatique, fichiers en ligne et en local | Une heure Cameroun–États-Unis reste utilisable |
| **5. Vie quotidienne** | Appels, statuts, applications Android et iPhone | Un appel sonne à coup sûr, téléphone verrouillé |
| **6. Ouverture** | Modération, audit de sécurité, communautés, puis étude du modèle économique (section 11) | Audit externe sans faille grave ouverte |

Si un prototype de l'étape 1 échoue, on change de brique **avant** d'avoir bâti dessus : Continuwuity pour Tuwunel, Jitsi pour LiveKit.

### 9.9 La première longue session de travail

Dès la stratégie validée, le travail commence **sur une branche à part**, dans cet ordre. Chaque lot est testé et enregistré avant le suivant : si la session s'arrête, ce qui est fait reste utilisable.

1. **Tests automatiques :** trouver et corriger les deux échecs connus.
2. **Matrix :** serveur local, deux comptes, message chiffré, historique retrouvé après redémarrage.
3. **Messages :** premier écran réel, relié à Matrix, au format ordinateur et téléphone.
4. **Réunion :** LiveKit local, trois participants, micro et partage d'écran.
5. **Le pont :** une carte dans la conversation ouvre l'application partagée.

**Livré à la fin :** un prototype qui se lance, les résultats des tests, et la liste honnête de ce qui ne marche pas. **Ce ne sera pas un rival de WhatsApp en une session**, mais la preuve que le socle tient.

**Hors de portée sans vous :** essai entre plusieurs vrais appareils et depuis les États-Unis, location d'un serveur et d'un nom de domaine, comptes Google Play et Apple, dépôt privé, choix du titulaire des droits.

### 9.10 À valider

| # | Décision | Proposition |
|---|---|---|
| 1 | Socle de messagerie | **Matrix**, en sachant que WhatsApp ne l'utilise pas et qu'il ne nous y reliera pas |
| 2 | Écran Messages | **Option A** : interface commune téléphone, web et ordinateur ; C++ pour le moteur et le volet Code |
| 3 | Réunions | **LiveKit**, 10 personnes au départ |

**Sources :** [document de sécurité de WhatsApp](https://www.whatsapp.com/security/WhatsApp-Security-Whitepaper.pdf), [Signal et WhatsApp](https://signal.org/blog/whatsapp-complete/), [ouverture de WhatsApp en Europe](https://www.engadget.com/apps/whatsapp-enables-interoperability-with-two-other-messengers-in-the-eu-140000835.html), [travaux de Matrix avec WhatsApp](https://tuta.com/blog/whatsapp-interoperable-in-europe), [métadonnées dans Matrix](https://dev.to/havenmessenger/matrix-the-open-protocol-for-federated-encrypted-messaging-2c88), [Telegram, FAQ technique](https://core.telegram.org/techfaq), [limites de Google Meet](https://tldv.io/blog/google-meet-time-limit/), [Discord et la vérification d'âge](https://techcrunch.com/2026/03/01/best-discord-alternatives-age-verification-identity-privacy).

## 10. Adaptation au Cameroun : réseau faible, lancement et serveur

Date : 22 décembre 2026. **Statut : proposition à valider.** Cette section complète la section 9 et la corrige là où elles diffèrent. Aucun code de l'application n'est écrit.

### 10.1 La règle

> **On conçoit pour la 3G instable, puis on améliore pour la fibre.** Jamais l'inverse.

Fin 2025, le Cameroun comptait 29 millions de lignes mobiles actives, mais seulement 12,6 millions d'utilisateurs d'Internet mobile (41,9 % de la population). En 2023, environ 13 % de la population n'était couverte que par la 2G.

### 10.2 Ce que consomme chaque usage : nos mesures

Mesures faites sur un PC avec les encodeurs de Chrome. La voix est un signal de synthèse et l'écran une page de code simulée de 1280 × 720 à 5 images par seconde. **Ce sont des ordres de grandeur, pas des essais sur MTN, Orange ou Blue.**

| Usage | Réglage courant | Réglage économe | Gain |
|---|---:|---:|---:|
| Voix, par minute et par sens (en-têtes compris) | 320 Ko (24 kb/s, paquets de 20 ms) | **122 Ko** (12 kb/s, paquets de 60 ms) | 62 % |
| Voix, mode secours | – | **83 Ko** (6 kb/s) | 74 % |
| Photo de 1280 pixels, moyenne sur 12 images | 51 Ko (JPEG) | **12,5 Ko** (AVIF) | 75 % |
| Aperçu flou affiché avant la photo | – | **environ 0,1 Ko** | – |
| Message court chiffré, au format Matrix | 868 octets | 671 octets compressé | 23 % |

**Trois enseignements**
- **Les en-têtes pèsent plus que la voix.** À 12 kb/s, regrouper le son par 60 ms compte autant que le choix du codec. En échange, on ajoute environ 40 ms de délai.
- **Le format de Matrix est bavard.** Un format binaire à nous tiendrait dans environ 160 octets (estimation). Mais 1 000 messages Matrix font moins de 1 Mo : **les photos, vocaux et vidéos comptent bien plus.** On optimise donc les médias d'abord.
- **Un partage de code peut être très léger, sauf quand on fait défiler :**

| Codec, cible 150 kb/s | Début et lecture | Frappe au clavier | Défilement |
|---|---:|---:|---:|
| **AV1** | 54 kb/s | **7 kb/s** | 297 kb/s |
| VP9 | 194 kb/s | 94 kb/s | 385 kb/s |

L'image AV1 reste lisible même pendant le défilement, avec de petites traces. Le conseil « 5 images par seconde et texte net » est donc **bon**, à une condition : pendant un défilement, le débit dépasse la cible, et il faut baisser le nombre d'images au lieu de bloquer la voix. AV1 demande plus de calcul : VP9 ou H.264 resteront nécessaires pour les appareils modestes.

### 10.3 L'appel qui ne coupe pas

L'application mesure le réseau en continu et change de palier seule. Les seuils sont des objectifs à régler sur le terrain.

| Débit réel | Ce qui passe | Ce qui s'arrête |
|---|---|---|
| Plus de 2 Mb/s | Voix, visages, écran fluide | Rien |
| 300 kb/s à 2 Mb/s | Voix, écran net, visages réduits | Haute définition |
| 60 à 300 kb/s | Voix, écran à 1–5 images par seconde | Visages, remplacés par la photo |
| 20 à 60 kb/s | **Voix seule**, image fixe de l'écran de temps en temps | Vidéo |
| Moins de 20 kb/s | Messages, et vocal envoyé dès que possible | Appel en direct |
| Coupure | L'appel **reste ouvert et reprend seul** pendant 60 secondes | – |

- **La voix est prioritaire sur tout.** Un fichier en cours d'envoi se met en pause pendant un appel.
- **Changer de réseau** (wifi vers 3G) ne raccroche pas.
- **Limite honnête :** sans aucun réseau, aucun appel n'est possible. On promet de reprendre vite, pas de ne jamais couper.

### 10.4 Le mode économie

- Rien ne se télécharge seul en données mobiles, sauf textes et aperçus. **Le poids est affiché avant chaque téléchargement.**
- Les envois reprennent là où ils se sont arrêtés, sans repartir de zéro.
- Un fichier déjà envoyé à quelqu'un n'est pas renvoyé.
- Compteur visible : « aujourd'hui : 4,2 Mo », avec un plafond choisi par l'utilisateur.
- Application Android légère : **objectif de moins de 25 Mo**, à essayer sur un téléphone d'entrée de gamme.
- Entre deux appareils du même wifi, les fichiers passent **directement, sans consommer de forfait**.

### 10.5 Le tri des conseils du mode IA de Google

| Conseil | Verdict | Pourquoi |
|---|---|---|
| Attaquer par une niche | ✅ **Retenu** | Rejoint la section 9.6 |
| Ne jamais inventer son chiffrement | ✅ **Retenu** | – |
| LiveKit pour les appels | ✅ **Retenu** | Déjà choisi en section 9 |
| Notifications FCM et APNs | ✅ **Retenu** | Nécessaires pour réveiller un téléphone. Le contenu du message n'y figure jamais |
| Netteté du texte avant la fluidité | ✅ **Retenu** | Confirmé par nos mesures |
| LibSignal | ❌ Écarté | Licence AGPL, incompatible avec un produit fermé, et usage hors de Signal « non pris en charge » d'après son README |
| Serveur Elixir ou Erlang, « comme WhatsApp » | ⏳ Plus tard | WhatsApp a bien dépassé 2 millions de connexions par machine avec Erlang. À 100 ou 10 000 utilisateurs, ce n'est pas notre problème, et il faudrait réécrire ce que Matrix donne déjà |
| Passerelle vers WhatsApp | ❌ Écarté | WhatsApp interdit les applications non officielles et peut **bannir le compte**. La passerelle étudiée est en AGPL |
| Importer les contacts | ✅ **Retenu** | Depuis le **répertoire du téléphone**, avec accord. On ne récupère pas les discussions WhatsApp |
| RustDesk pour le contrôle à distance | ❌ Code écarté | AGPL. Idées seulement ; dans Code, l'application partagée est déjà manipulable |
| Commissions Mobile Money | ⏳ Après l'application complète, via un partenaire agréé | Voir 10.8 et 11.1 |
| Mini-applications, catalogues | ⏳ Plus tard | Un seul vrai besoin d'abord |

**Et Signal ?** On garde sa méthode sans sa bibliothèque : [vodozemac](https://github.com/matrix-org/vodozemac), le chiffrement de Matrix, utilise le même principe de **Double Ratchet**. Il est sous licence Apache-2.0 et a été audité par Least Authority, sans faille importante trouvée. **C'est donc Matrix qui nous donne une sécurité de la famille Signal dans un produit fermé.**

### 10.6 Dépôts étudiés pour le réseau faible

Données GitHub du 22 décembre 2026. Lecture des licences et des présentations, pas audit du code. **On étudie, on ne recopie pas.** Seuls les dépôts publics sont accessibles : personne ne peut lire légitimement le code privé d'autrui.

| Projet | Licence | Ce qu'on en apprend | Usage |
|---|---|---|---|
| [TDLib](https://github.com/tdlib/td) (Telegram, C++) | BSL-1.0 ✅ | Base locale, ordre garanti, stable sur connexion lente | **Modèle à étudier en premier.** Faite pour les serveurs de Telegram : pas utilisable telle quelle |
| [Opus](https://github.com/xiph/opus) | BSD ✅ | Voix de 6 kb/s à la haute qualité | **Retenu**, déjà dans WebRTC |
| [Lyra](https://github.com/google/lyra), [LPCNet](https://github.com/xiph/LPCNet) | Apache-2.0 / BSD ✅ | Voix à très bas débit | Écartés : plus d'activité depuis 2024 |
| [libavif](https://github.com/AOMediaCodec/libavif) | BSD ✅ | Photos quatre fois plus légères que JPEG dans notre essai | **Retenu** |
| [quiche](https://github.com/cloudflare/quiche), [msquic](https://github.com/microsoft/msquic) | BSD / MIT ✅ | QUIC : survit au passage du wifi à la 3G | À essayer pour les fichiers |
| [tusd](https://github.com/tus/tusd) | MIT ✅ | Envoi de fichier qui reprend | Principe retenu |
| [iroh](https://github.com/n0-computer/iroh), [sendme](https://github.com/n0-computer/sendme) | Apache-2.0 ✅ | Lien direct entre deux appareils, relais en secours | À essayer pour les gros fichiers |
| [LocalSend](https://github.com/localsend/localsend), [croc](https://github.com/schollz/croc) | Apache-2.0 / MIT ✅ | Envoi local ; envoi par terminal avec un code | Simplicité à égaler |
| [frp](https://github.com/fatedier/frp), [bore](https://github.com/ekzhang/bore), [cloudflared](https://github.com/cloudflare/cloudflared) | Apache-2.0 / MIT ✅ | Rendre un `localhost` accessible par un lien | Architecture à étudier pour le lien public temporaire |
| [ntfy](https://github.com/binwiederhier/ntfy) | Apache-2.0 ✅ | Notifications sans Google | Secours pour téléphones sans services Google |
| [Signal-Server](https://github.com/signalapp/Signal-Server), [RingRTC](https://github.com/signalapp/ringrtc), [Wire](https://github.com/wireapp/wire-server), [SimpleX](https://github.com/simplex-chat/simplexmq) | AGPL ⚠️ | Vie privée, appels | Idées seulement |
| [Tinode](https://github.com/tinode/chat), [Sunshine](https://github.com/LizardByte/Sunshine), [Moonlight](https://github.com/moonlight-stream/moonlight-qt) | GPL ⚠️ | Messagerie légère ; image à faible délai | Idées seulement |
| [Briar](https://github.com/briar/briar) | GPL-3.0 ⚠️ | Messages de téléphone à téléphone, sans Internet | Idée pour plus tard, utile pendant une coupure |

### 10.7 Le serveur : un laptop suffit-il ?

**Pour 100 utilisateurs actifs, la puissance suffit largement.** Un laptop de 16 Go de RAM peut porter Matrix, la base et LiveKit. Les 4 Go de carte graphique ne servent à rien ici : le serveur transmet la vidéo, il ne la recalcule pas.

| Charge supposée pour 100 actifs | Calcul | Débit sortant |
|---|---|---:|
| 100 messages par jour et par personne | 10 000 × 0,9 Ko | 9 Mo par **jour** |
| 10 appels à deux, tous relayés | 20 flux × 16 kb/s | 0,3 Mb/s |
| Une réunion de 10 avec écran | 9 × (300 kb/s + 3 voix de 16 kb/s) | 3,1 Mb/s |
| Une réunion de 10 avec tous les visages à 150 kb/s | 10 × 9 × 150 kb/s | **13,5 Mb/s en plus** |

La limite est donc **la connexion montante et la fiabilité**, pas l'ordinateur.

**Pourquoi pas chez un ami avec Starlink**
1. **Légalité.** D'après la presse, Starlink est interdit au Cameroun depuis 2024 et des kits y sont saisis, encore en 2026. Un accord est en négociation : à vérifier auprès de l'ART avant tout achat.
2. **Pas joignable de l'extérieur.** L'offre résidentielle bloque toutes les connexions entrantes. L'adresse IPv4 publique est liée aux offres Priority. Un tunnel contourne le problème pour les messages, mais les appels ont besoin d'un relais public.
3. **Une seule panne arrête tout le monde :** courant, chute, vol, disque, ou simplement l'ami qui débranche.
4. **La responsabilité.** Les comptes et métadonnées de 100 personnes seraient chez un particulier.

| Solution | Coût observé | Avis |
|---|---|---|
| **Petit serveur loué** : 4 cœurs, 8 Go | **Environ 5,50 à 9 € par mois** (Contabo, OVHcloud, Hetzner) | **Recommandé dès le premier vrai utilisateur** |
| Laptop que vous avez déjà | 0 € | **Parfait pour développer, tester et recevoir une sauvegarde chiffrée** |
| Laptop acheté pour servir de serveur | Prix de plusieurs années de location | Déconseillé |

« Mondial » ne demande pas plusieurs machines au début : un serveur en Europe est joignable de partout. Le délai depuis Douala et les États-Unis reste **à mesurer avant de choisir la ville**. Plus tard, on ajoute un relais d'appels près des utilisateurs.

| Utilisateurs actifs | Installation envisagée |
|---:|---|
| 100 | Un serveur, sauvegarde chaque nuit ailleurs |
| 1 000 | Messages et appels sur deux serveurs |
| 10 000 et plus | Plusieurs relais d'appels ; choix du serveur de messages revu **après mesure** |

À titre de repère, LiveKit publie un essai de 150 personnes en vidéo dans une même salle sur une machine de 16 cœurs, occupée à 85 %.

### 10.8 La loi et l'argent

- **Données personnelles :** la loi camerounaise n° 2024/017 s'applique depuis le **23 juin 2026**. Elle encadre le consentement, la sécurité, les fuites et les **transferts à l'étranger**. Un serveur en Europe est donc un point à faire valider par un juriste avant l'ouverture au public.
- **Paiement :** en zone CEMAC, fournir un service de paiement demande un **agrément** (règlement n° 04/18). Nous ne gardons donc **jamais** l'argent : on passe par un prestataire agréé. Des articles évoquent 1,5 à 2,5 % de frais marchands, à confirmer avec MTN et Orange ; notre commission s'ajouterait à ces frais.
- **Modèle économique :** reporté après l'application complète, par décision du 22 décembre 2026 (section 11.1).

### 10.9 La première niche

| Groupe | Besoin quotidien | Notre avantage aujourd'hui | Rang |
|---|---|---|---|
| **Développeurs freelance et leurs clients** | Montrer, corriger, valider | **Fort** : le partage existe déjà dans le projet | **1** |
| **Étudiants en informatique, campus** | Projets de groupe, fichiers, peu de forfait | Fort : fichiers en wifi local, mode économie | **2** |
| Associations et tontines | Annonces, présences, cotisations | Moyen : suivi possible sans toucher à l'argent | 3 |
| Commerçants et livreurs | Catalogue, commandes, paiement | Faible : tout reste à construire | 4 |

**On commence par 1 et 2 ensemble**, car un étudiant développeur appartient aux deux et invite sa famille. La phrase de lancement : **« Montre ton projet à ton client, même en 3G. »**

### 10.10 Ce que cela change dans la roadmap

| Étape | Ajout |
|---|---|
| 1. Éprouver le socle | **Banc d'essai de mauvais réseau** : 50 kb/s, 300 ms de délai, 5 % de pertes, coupures de 30 s. Chaque prototype doit le passer |
| 2. Messages | Mode économie, compteur, reprise des envois, contacts du répertoire |
| 3. Code | Lien public temporaire, écran en AV1 avec solution de repli |
| 4. À distance | Essais réels sur MTN, Orange et Blue, dans deux villes au moins |
| 5. Vie quotidienne | Voix de secours à 6 kb/s, essai d'une heure sur téléphone d'entrée de gamme |

**Porte ajoutée à l'étape 1 :** sur le banc à 50 kb/s, 100 messages arrivent sans perte ni doublon, et un appel vocal de 10 minutes survit à une coupure de 30 secondes. **Si Matrix échoue ici, on revoit le choix avant de construire l'interface.** C'est le vrai risque : la version simplifiée de sa synchronisation ne cherche plus à réduire la consommation au minimum.

### 10.11 À valider

| # | Décision | Proposition |
|---|---|---|
| 1 | Sécurité des messages | **Matrix**, qui apporte la méthode de Signal sans sa licence AGPL |
| 2 | Écran Messages | Interface commune téléphone, web et ordinateur ; C++ pour le moteur et Code |
| 3 | Appels et réunions | **LiveKit**, 10 personnes au départ |
| 4 | Règle de conception | **3G instable d'abord**, avec banc d'essai obligatoire |
| 5 | Première niche | **Développeurs freelance et étudiants en informatique** |
| 6 | Serveur | Laptop existant pour tester ; **petit serveur loué** au premier vrai utilisateur |

**Sources :** [usage mobile au Cameroun](https://meatechwatch.com/2026/01/27/digital-development-efforts-ramp-up-in-cameroon-and-madagascar/), [couverture 2G–4G](https://www.businessincameroon.com/public-management/1806-14767-75-of-cameroonians-now-on-3g-or-4g-networks-itu-reports), [Starlink : connexions entrantes](https://starlink.com/support/article/1192f3ef-2a17-31d9-261a-a59d215629f4), [Starlink : IP publique et offre Priority](https://natchecker.com/blog/starlink-port-forwarding), [Starlink au Cameroun](https://newswatchcameroon.com/cameroon-starlink-licensing-stalls-over-security-sovereignty-concerns/), [saisies et négociation](https://camertoday.com/starlink-in-africa-the-connectivity-promise-against-the-sovereignty-and-security-reckoning/), [prix des serveurs](https://dev.to/hostingsift/is-hetzner-still-the-cheapest-vps-we-priced-24-alternatives-october-2026-271g), [essais de LiveKit](https://docs.livekit.io/transport/self-hosting/benchmark/), [WhatsApp et Erlang](https://blog.whatsapp.com/1-million-is-so-2011), [applications WhatsApp non officielles](https://faq.whatsapp.com/1217634902127718), [passerelle WhatsApp](https://docs.mau.fi/bridges/go/whatsapp/authentication.html), [libsignal](https://github.com/signalapp/libsignal), [synchronisation de Matrix, présentation de la conférence 2024](https://2025.matrix.org/documents/talk_slides/LAB3%202024-09-20%2010_15%20Matthew%20-%20Matrix%202.0%20is%20Here_%20The%20Matrix%20Conference%20Keynote.pdf), [loi 2024/017](https://droitmediasfinance.com/index.php/actualites/droit-tech-fintech/1297-cameroun-la-loi-sur-la-protection-des-donnees-a-caractere-personnel-entre-en-vigueur-ce-23-juin-2026), [règlement CEMAC 04/18](https://www.beac.int/supervision-bancaire/reglements-de-cobac/), [frais Mobile Money](https://kolonell.com/en/blog/mtn-momo-merchant-fees-cameroon-2026).

## 11. L'application complète d'abord, l'argent ensuite

Date : 22 décembre 2026. **Décision prise :** on conçoit et on construit d'abord une application complète, belle et qui fonctionne bien. Le modèle économique sera étudié **après**. Le contenu détaillé ci-dessous est une proposition.

### 11.1 L'ordre du travail

1. **Fonctions, design et interface** : cette section.
2. **Construction et essais** avec de vrais utilisateurs.
3. **Modèle économique**, une fois l'application complète et utilisée. Pistes gardées pour ce moment, sans choix : offre pour certains utilisateurs, ou monnaie interne à la manière des **étoiles de Telegram**.

D'ici là, **aucun écran de paiement, aucune publicité, aucune fonction bridée**. Une seule précaution : mesurer ce que coûte le serveur par utilisateur, pour décider plus tard avec de vrais chiffres.

### 11.2 Les fonctions du volet Messages

**V1** = nécessaire pour qu'un groupe remplace son application actuelle. **V2** = juste après. **Plus tard** = quand le reste est solide.

| Domaine | V1 | V2 | Plus tard |
|---|---|---|---|
| Compte | Nom, photo, numéro facultatif, récupération simple | Plusieurs appareils gérés depuis une liste | Plusieurs comptes |
| Trouver quelqu'un | QR code, lien, identifiant | Répertoire du téléphone, avec accord | – |
| Écrire | Texte, réponse, réaction, modification, suppression, mention | Messages programmés, brouillons partagés entre appareils | Traduction |
| Médias | Photo, vocal, fichier avec reprise | Vidéo compressée, vocal accéléré | Autocollants maison |
| Groupes | Création, administrateurs, lien d'invitation | Sujets, sondages, dossiers | Canaux, grandes communautés |
| Appels | Appel vocal à deux | Vidéo, appel de groupe | – |
| Statuts | – | Photo ou texte pendant 24 h, choix du public | Vidéo |
| Retrouver | Recherche dans une conversation | Recherche partout, messages enregistrés | – |
| Sécurité | Chiffrement, blocage, signalement, verrouillage | Messages qui disparaissent | – |
| Réseau faible | File d'attente, poids affiché, mode économie | Compteur détaillé, envoi direct en wifi | Téléphone à téléphone sans Internet |

### 11.3 Les fonctions du volet Code

| Domaine | V1 | V2 | Plus tard |
|---|---|---|---|
| Partager une application | Projet détecté avec ses ports, réseau local, base protégée | Lien public temporaire | Adresse réservée |
| Se réunir | Lien, salle d'attente, voix, écran, 10 personnes | Caméras, main levée, prise de contrôle, 25 personnes | Calendrier, sous-titres |
| Retours | Capture, page, taille d'écran, commentaire | Dessin sur l'écran, état « corrigé » | Lien avec GitHub |
| Fichiers | Envoi avec reprise, vitesse affichée | Envoi par terminal | Dossier synchronisé |
| Code | Extrait de code coloré dans la discussion | Dépôt lié au salon | Édition à plusieurs |

### 11.4 Pour les étudiants, d'un campus à l'autre

Premier public complet visé : **les étudiants d'un même établissement**, puis des étudiants de n'importe quel pays.

| Besoin | Réponse |
|---|---|
| Former le groupe du cours | QR code affiché en classe |
| Rendre un projet à plusieurs | Un salon par projet, avec fichiers, réunion et application partagée |
| Partager un gros fichier sans forfait | Envoi direct si le wifi du campus le permet, sinon par le serveur |
| Travailler avec un étudiant à l'étranger | Heure locale de chacun affichée, français et anglais dès la V1 |
| Connexions très inégales | Chacun reçoit la qualité que **sa** connexion permet, sans ralentir les autres |

### 11.5 Le design : cinq règles

1. **Une mère comprend Messages sans explication.** Aucun mot technique.
2. **Une action principale par écran**, toujours au même endroit.
3. **Le réseau n'est jamais un mystère.** L'application dit ce qui se passe et ce qu'elle va faire.
4. **Rien ne se perd.** Un message écrit est gardé, même téléphone éteint juste après.
5. **On reconnaît DEVSKY sans logo** : cuivre, crème, brun, et la carte vivante.

### 11.6 Les écrans du réseau faible

![Premier lancement, conversation sans réseau, appel avec connexion faible, données mobiles](maquettes/reseau-faible.png)

Chiffres et textes d'exemple. Ces écrans montrent ce qui nous distingue : l'application reste utilisable et claire quand la connexion ne l'est pas.

### 11.7 Tous les écrans à dessiner

| Volet | Faits | Restants |
|---|---|---|
| Entrée | Premier lancement | Connexion, récupération du compte, ajout du premier contact |
| Messages, téléphone | Liste, conversation sans réseau, appel faible, données | Conversation normale, groupe, statuts, appel entrant, recherche, réglages |
| Messages, ordinateur | Conversation (clair) | Version sombre, infos du groupe, recherche |
| Code, ordinateur | Projet, réunion | Choix de ce qu'on partage, salle d'attente, fichiers, liste des retours, version claire |
| Code, téléphone | Application partagée | Rejoindre une réunion, signaler un défaut |
| Partout | – | États vides, chargement, erreurs |

**Ordre conseillé :** entrée, puis parcours Messages complet sur téléphone, puis Code. Ensuite un **prototype cliquable** essayé par cinq personnes, dont au moins deux qui ne sont pas informaticiennes, avant de construire les écrans définitifs.

### 11.8 Quand peut-on dire « complète » ?

- Toutes les fonctions V1 marchent sur Android, navigateur et Windows.
- **30 étudiants l'utilisent pendant deux semaines** pour un vrai projet, sans revenir à leur ancienne application pour ce projet.
- Aucun message perdu pendant l'essai, y compris sur le banc de mauvais réseau (10.10).
- Un essai réussi entre deux pays.

**C'est seulement après que s'ouvre le travail sur le modèle économique.**

## 12. Ce qui est réalisé

La première version locale existe depuis le 22 décembre 2026 : messagerie, partage d'application à plusieurs ports, réunions, envoi direct, mode en ligne verrouillé. Le détail, les tests et les limites sont dans [le dossier de réalisation](realisation/README.md).
