# DEVSKY — applications mobiles

Deux applications natives qui rejoignent le nœud DEVSKY d'un ordinateur sur le même
Wi-Fi. Elles suivent la page web (`web/app.js`, `web/status.js`, `web/secret.js`) : même
protocole, même chiffrement, même organisation des écrans.

| | Android | iPhone / iPad |
|---|---|---|
| Langage | Kotlin, Jetpack Compose | Swift, SwiftUI |
| Dossier | `mobile/android` | `mobile/ios` |
| Identifiant | `cm.devsky.app` | `cm.devsky.app` |
| Système minimal | Android 8 (API 26) | iOS 16 |
| Code QR | Google Code Scanner (sans autorisation caméra) | VisionKit |
| Session | chiffrée par une clé du Keystore Android | trousseau iOS, cet appareil seulement |
| Clé des conversations secrètes | chiffrée par le Keystore | Secure Enclave quand l'appareil en a une |

## État : ce qui a été compilé et testé

État au 25 décembre 2026, sur un PC Windows sans Mac :

| Vérification | Résultat |
|---|---|
| Android : compilation Gradle (`assembleDebug`) | **pas faite.** Lancée une fois avec une limite de 10 minutes : Gradle en était encore au premier téléchargement des bibliothèques (Google Maven, Maven Central), aucune tâche de compilation n'avait commencé. Arrêtée. **Aucun APK n'a été produit.** |
| Android : test JVM `InteropTest.kt` | **écrit, pas exécuté** (même raison). |
| Recette de chiffrement Kotlin et Swift | **vérifiée autrement** : `mobile/tools/check-vectors.mjs` refait leurs étapes exactes avec `node:crypto` et déchiffre le message et le fichier de deux morceaux chiffrés par le vrai `web/secret.js`, empreinte comprise. Les listes d'émojis Kotlin et Swift sont identiques à celle de la page web. |
| Protocole | relu contre `engine/node/node.cpp` et `store.cpp` (entrée, `hello`, `sync`, `statuses`, `net`, `call`, actions `status.*`, `secret*`, fichiers par morceaux). Jamais essayé contre un vrai nœud depuis un téléphone. |
| Sondages | alignés le 25 décembre sur le format du nœud : choix dans `meta.options`, vote par `poll.vote {msg, option, on}`, clôture par `poll.close`, résultats reçus comme une liste de votants par choix. Relu, pas compilé. |
| iPhone : compilation | **impossible ici** : il faut un Mac avec Xcode. Le code Swift n'a été compilé nulle part. |

Le code n'a donc jamais tourné sur un téléphone. Attends-toi à corriger quelques erreurs
de compilation au premier passage dans Android Studio et dans Xcode.

## Organisation des écrans (comme la page web)

Barre du bas : **Messages**, **Code**, **Paramètres**. Une conversation ouverte prend
tout l'écran.

- **Entrée** : scanner le code QR ou coller le lien d'invitation. L'application relève
  l'empreinte SHA-256 du certificat de l'ordinateur et la montre **avant** d'envoyer quoi
  que ce soit ; la personne la compare à celle affichée sous le code QR. Ensuite
  l'application ne fait confiance qu'à ce certificat, à l'octet près (épinglage) : pas
  d'avertissement de navigateur à contourner.
- **Messages**
  - **Statuts de 24 heures** en haut de la liste : « Mon statut » puis ceux des autres
    (pas encore vus d'abord). Visionneuse plein écran : barres de progression, toucher à
    gauche pour revenir et ailleurs pour avancer, doigt posé pour mettre en pause,
    répondre (la réponse part dans la conversation, marquée « Réponse au statut »).
    Pour les siens : « Vu par », supprimer. Publier : texte sur l'un des 8 fonds de la
    page web, ou photo réduite à 1440 px, à cacher à certaines personnes. La durée
    restante vient du nœud (`left`), pas de l'horloge du téléphone.
  - Filtres Tout / Non lus / Groupes / Secrètes (si besoin) / Archives, conversations
    épinglées en haut, archiver, mettre en silence, présence, « écrit… », non-lus.
  - Conversation : texte avec **gras**, __italique__, ~~barré~~, `code`, ||spoiler||,
    blocs de code, réponses, réactions, accusés de lecture, messages épinglés (bandeau),
    enregistrer, transférés (affichage), éphémères (icône), sondages (voter, clore),
    applications partagées et retours de testeurs, fichiers (envoi par morceaux repris
    après coupure, ouverture dans une autre application), suppression pour tous.
  - Conversations secrètes : ouvrir, accepter sur cet appareil, vérifier l'empreinte.
- **Code** : Applications (les partages en direct, bouton « Essayer » qui ouvre le
  navigateur), Réunions (celles en cours), Envoi direct (expliqué : il part du programme
  d'un ordinateur), Retours des testeurs.
- **Paramètres** : Profil (nom, couleur, présentation), Confidentialité (cacher sa
  présence, bloquer et débloquer), Appareils (liste, déconnecter un appareil ou tous les
  autres), Messages enregistrés, Avancé (ce qui est protégé, adresse et empreinte de
  l'ordinateur, notifications, version, déconnexion).
- **Réseau** : hors connexion, les messages attendent et partent au retour, une seule
  fois (`cid`). L'événement `net` du nœud (Wi-Fi perdu, retrouvé, nouvelle adresse)
  s'affiche en message bref. Les téléphones nomment leur appareil « Application sur
  Android » ou « Application sur iPhone » dans la liste des appareils.

## Chiffrement : identique à `web/secret.js`, à l'octet près

ECDH P-256 → HKDF-SHA-256 (sel `devsky secret <id>`, info = les deux clés publiques
brutes en base64, triées, jointes par `|`) → AES-256-GCM.

- Texte : `e1.` + base64(nonce 12 | chiffré | étiquette 16), données associées
  `devsky/<id>/m`, contenu JSON `{k,t,l,n,m,s,x,v,ms}` comme la page web.
- Fichiers : morceaux de 64 Kio ; le nonce de départ voit ses octets 8 à 11
  (grand-boutiste) combinés par XOR au numéro du morceau ; données associées
  `devsky/<id>/f<i>/<total>` : un fichier tronqué ou réordonné est refusé.
- Empreinte : SHA-256 des clés publiques triées ; 8 premiers octets → émojis (même liste
  de 64), octets 8 à 23 → code hexadécimal.

Aucun algorithme n'est écrit à la main : Android utilise le fournisseur Java standard
(HKDF selon la RFC 5869 sur HMAC-SHA-256), iOS utilise CryptoKit.

**Preuve d'interopérabilité** : `mobile/tools/vectors.mjs` fait chiffrer un
message et un fichier de deux morceaux par le **vrai** `web/secret.js` (sous Node, avec
une petite IndexedDB en mémoire). `InteropTest.kt` vérifie sur la JVM que le code Kotlin
les déchiffre, calcule la même empreinte, et refuse un message falsifié, un message
déplacé dans une autre conversation et un fichier tronqué. `check-vectors.mjs` refait
la même recette avec `node:crypto` sans Gradle. À régénérer si `web/secret.js` change :

```
node mobile/tools/vectors.mjs > mobile/android/app/src/test/resources/vectors.json
node mobile/tools/check-vectors.mjs mobile/android/app/src/test/resources/vectors.json
```

## Construire

### Android (possible sous Windows)

Il faut le JDK d'Android Studio, le SDK Android 37 et Gradle 9.4.1. La première
compilation télécharge les bibliothèques (Google Maven, Maven Central).

```
cd mobile/android
gradle wrapper --gradle-version 9.4.1   # une fois, crée ./gradlew
./gradlew assembleDebug                 # APK de test : app/build/outputs/apk/debug/app-debug.apk
./gradlew testDebugUnitTest             # tests d'interopérabilité du chiffrement
./gradlew bundleRelease                 # AAB pour le Play Store (signature à configurer)
```

`local.properties` (chemin du SDK) est propre à chaque machine et ignoré par git.
Installer l'APK de test : `adb install app/build/outputs/apk/debug/app-debug.apk`, ou
copier le fichier sur le téléphone et autoriser « sources inconnues ». Google Play :
compte développeur (25 $ une fois) et une clé de signature gardée hors du dépôt (`*.jks`
est ignoré).

### iPhone (impossible sous Windows)

Apple n'autorise la compilation iOS que sur un Mac avec Xcode.

```
brew install xcodegen
cd mobile/ios && xcodegen        # crée DEVSKY.xcodeproj depuis project.yml
open DEVSKY.xcodeproj            # choisir son équipe dans « Signing », puis Exécuter
```

Sur son propre iPhone, un identifiant Apple gratuit suffit (application valable
7 jours). TestFlight et l'App Store demandent l'Apple Developer Program (99 $ par an). Au
moment de publier, il faudra répondre à la question d'Apple sur l'export du chiffrement
(chiffrement standard, de bout en bout) : ce choix n'est pas fait d'avance dans
`Info.plist`.

## Limites honnêtes

- **Pas de notification quand l'application est fermée.** La liaison s'arrête en
  arrière-plan (batterie). Réveiller un téléphone exige un serveur en ligne et les
  services de Google ou d'Apple ; le mode en ligne de DEVSKY est volontairement fermé.
- **Pas d'appels ni de réunions** dans les applications pour l'instant : l'onglet Code
  les liste, on les rejoint depuis le navigateur du téléphone.
- **Pas encore** : création de groupe, modification d'un message, envoi d'un sondage
  depuis l'écran (le code `Hub.poll` est prêt), transfert vers d'autres conversations,
  messages vocaux, photo de profil, recherche dans les messages, réglages d'un groupe
  (verrou, messages éphémères). Tout cela reste possible depuis la page web, sur le
  même compte.
- **Réservé à l'ordinateur qui héberge**, comme sur la page web : partager une
  application, envoi direct, sauvegarde et restauration des messages.
- **Fichiers lus en mémoire** : 200 Mo au plus depuis un téléphone.
- **Si l'adresse IP de l'ordinateur change**, il faut scanner une nouvelle invitation ;
  le certificat reste le même et l'épinglage tient.
- Une conversation secrète ouverte sur la page web ne se lit pas sur le téléphone (et
  inversement) : c'est voulu, la clé privée ne quitte jamais l'appareil qui l'a créée.
