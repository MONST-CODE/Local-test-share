# DEVSKY — messagerie locale et partage pour développeurs

> Anciennement **LDEVLINK237**, et avant cela **DevLink**. Préversion de développement.

**Un seul programme, `DEVSKY.exe`.** On l'ouvre sur un ordinateur, et les autres
personnes du même réseau entrent depuis leur navigateur en scannant un code QR, sans
rien installer. Deux volets :

- **Messages**, pour tout le monde : conversations à deux et groupes, photos, vocaux,
  fichiers, appels audio et vidéo, statuts de 24 heures, sondages, épingles,
  transfert, messages enregistrés et éphémères, conversations secrètes chiffrées de
  bout en bout ;
- **Code**, pour les développeurs : partager une application locale
  (`localhost:3000`) sans donner le code, réunions avec partage d'écran, envoi direct
  de gros fichiers avec reprise, retours des testeurs.

Tout est conservé sur l'ordinateur hôte, chiffré sur le disque.

![La messagerie sur ordinateur](docs/realisation/captures/15-ordinateur.png)

> **État :** tout a été testé sur un seul ordinateur et par les tests automatiques de
> GitHub (Windows et Linux), mais **jamais entre deux vraies machines ni sur un vrai
> téléphone**. Lire [`docs/realisation/LIMITES.md`](docs/realisation/LIMITES.md) avant
> de présenter DEVSKY à quelqu'un.

## Documentation

| Document | Contenu |
|---|---|
| [`docs/realisation/README.md`](docs/realisation/README.md) | Ce que fait DEVSKY, comment l'essayer, comment tout s'assemble |
| [`docs/realisation/CHOIX.md`](docs/realisation/CHOIX.md) | Chaque décision et sa raison |
| [`docs/realisation/TESTS.md`](docs/realisation/TESTS.md) | Ce qui a été vérifié, les défauts corrigés, les mesures |
| [`docs/realisation/LIMITES.md`](docs/realisation/LIMITES.md) | Ce qui ne marche pas ou n'est pas prouvé |
| [`docs/ADR/ADR-022-chiffrement-et-fonctions-de-messagerie.md`](docs/ADR/ADR-022-chiffrement-et-fonctions-de-messagerie.md) | Chiffrement sur le disque et conversations secrètes |
| [`mobile/README.md`](mobile/README.md) | Applications Android (Kotlin) et iPhone (Swift) |
| [`docs/BUILD.md`](docs/BUILD.md) | Outils de compilation, détail des scripts |
| [`CHANGELOG.md`](CHANGELOG.md) | Historique des changements |

## Construire et lancer

Windows x64, avec MSYS2 UCRT64 installé sous `C:\msys64` (voir
[`docs/BUILD.md`](docs/BUILD.md)) :

```bat
build.bat deps --fetch
build.bat release
out\windows\release\bin\DEVSKY.exe
```

Le dossier `out\windows\release\bin` ne contient que `DEVSKY.exe` et les DLL dont il a
besoin. Le même programme sert aussi en terminal :

| Commande | Effet |
|---|---|
| `DEVSKY.exe` | Ouvre la fenêtre (fermée, elle se range près de l'horloge) |
| `DEVSKY.exe --terminal` | La messagerie sans fenêtre, dans le terminal |
| `DEVSKY.exe recevoir C:\Recus` | Attend un envoi direct et affiche le ticket à donner |
| `DEVSKY.exe envoyer <ticket> C:\Dossier` | Envoie un fichier ou un dossier |
| `DEVSKY.exe version` | Affiche la version |

Sous Linux (Clang++ 18 ou plus), `./build.sh release` produit `out/linux/release/bin/devsky`.

Les données sont dans `%LOCALAPPDATA%\DEVSKY` (Linux : `~/.local/share/devsky`). Un
ancien dossier `LDEVLINK237` est repris automatiquement au premier démarrage.

## Tester

```bat
build.bat test release
node tests\web\run.mjs out\windows\release\bin\DEVSKY.exe
```

La première commande compile et lance les 21 suites C++ ; la seconde lance les 10
suites qui attaquent le programme de l'extérieur et le pilotent dans un vrai Edge.
GitHub exécute tout cela sous Windows et Linux à chaque envoi sur `main` et à chaque
pull request (`.github/workflows/build.yml`).

## Organisation du dépôt

| Dossier | Contenu |
|---|---|
| `engine/node/` | Le nœud : serveur HTTPS et WebSocket, comptes, journal chiffré, fichiers, sauvegarde, passerelle de partage |
| `engine/transfer/` | Envoi direct sur plusieurs connexions TLS 1.3, avec reprise |
| `web/` | L'interface, embarquée dans le programme |
| `app/window/` | La fenêtre Windows (WebView2) et l'icône près de l'horloge |
| `app/node/` | Le mode terminal |
| `mobile/` | Applications Android et iPhone |
| `tests/` | Suites C++ (`tests/unit`) et suites externes Node.js (`tests/web`) |
| `out/old/` | Anciens exécutables, gardés pour l'historique seulement |

## L'ancien poste DevLink (historique)

Le dépôt contient encore les sources de l'ancien poste desktop SDL3/ImGui
(`devlink-desktop`, `devlink-monitor`) : partage d'une application web par images
TLS 1.3, modes A/B/C, messagerie de session. **Il n'est plus livré.** Ses programmes
ne sont construits que par `build.bat test`, pour que ses tests continuent de
protéger le socle commun (TLS, réseau, processus). Ses anciens exécutables sont dans
`out/old/`, avec un `LISEZMOI.txt`.

Sa documentation reste disponible et datée : [`docs/QUICKSTART.md`](docs/QUICKSTART.md),
[`docs/USER_GUIDE.md`](docs/USER_GUIDE.md), [`docs/SECURITY.md`](docs/SECURITY.md),
[`docs/NETWORK.md`](docs/NETWORK.md), [`docs/ARCHITECTURE.md`](docs/ARCHITECTURE.md),
les décisions ADR-011 à ADR-019 de [`docs/ADR/`](docs/ADR/) et les rapports de
`docs/reports/`. Les décisions ADR-020 à ADR-022 concernent DEVSKY.
