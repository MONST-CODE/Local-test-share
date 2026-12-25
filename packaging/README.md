# DEVSKY 0.2.0-preview — messagerie locale et partage pour développeurs

**Préversion de développement.** Testée sur un seul ordinateur et par les tests
automatiques, pas encore entre deux machines ni sur un vrai téléphone. À utiliser sur
un réseau de confiance (maison, bureau).

## Lancer

- **Windows 10/11 x64** : double-cliquer sur `bin\DEVSKY.exe`. C'est le seul programme
  de l'archive ; les DLL à côté de lui (OpenSSL 3, WebView2Loader, runtime UCRT64)
  lui sont nécessaires. La fenêtre utilise Microsoft Edge WebView2, présent par défaut
  sur Windows 11. Sans lui, l'interface s'ouvre dans le navigateur.
- **Linux x64** : `bin/devsky` ouvre la messagerie dans le terminal. L'archive Linux
  contient encore, à côté, les outils de l'ancien poste DevLink (`devlink-*`).

Fermer la fenêtre la range près de l'horloge ; clic droit sur l'icône, puis
**Quitter**, pour tout arrêter.

## Ce que fait DEVSKY

- **Messages** : les autres personnes du même réseau scannent le code QR affiché et
  entrent depuis leur navigateur, sans rien installer. Conversations et groupes,
  photos, vocaux, fichiers, appels, statuts, sondages, conversations secrètes
  chiffrées de bout en bout.
- **Code** : partager une application locale (`localhost:3000`) sans donner les
  fichiers du projet, le serveur ni la base ; réunions ; envoi direct de gros fichiers.

## Commandes

```bat
DEVSKY.exe --terminal                       la messagerie sans fenêtre
DEVSKY.exe recevoir C:\Recus                attendre un envoi direct
DEVSKY.exe envoyer <ticket> C:\Dossier      envoyer des fichiers
DEVSKY.exe version
```

## Données

Les messages et fichiers restent sur cet ordinateur, chiffrés, dans
`%LOCALAPPDATA%\DEVSKY` (Linux : `~/.local/share/devsky`). La clé est dans `cle.ldv` :
sans elle et sans sauvegarde, l'historique est perdu. La sauvegarde se règle dans
**Paramètres > Données et stockage**.

**Désinstallation** : quitter l'application et supprimer le dossier de l'archive.
Aucune clé de registre, aucun service. Supprimer aussi le dossier de données pour
effacer l'historique.

## Documentation incluse

- `docs/SECURITY.md`, `docs/BUILD.md` : sécurité du socle et compilation
- `docs/QUICKSTART.md`, `docs/USER_GUIDE.md` : l'ancien poste DevLink, pour l'historique
- `docs/DEPENDENCIES.md` et `docs/runtime-dependencies.txt` : dépendances et provenance
- `docs/reports/` : dépendances de compilation et validation UCRT64
- `licenses/` : licences des bibliothèques et du runtime

La documentation complète de DEVSKY est dans le dépôt, sous `docs/realisation/`.
