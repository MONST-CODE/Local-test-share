# LDEVLINK237 — poste desktop local (préversion de développement)

> Anciennement **DevLink**. Les exécutables gardent leur nom `devlink-*` pour la compatibilité.

**C++20 · SDL3 · Dear ImGui · Windows x64 / Linux x64 selon toolchain disponible**

> **État : le partage réel fonctionne sous Windows et il est qualifié sur une seule
> machine. Le test LAN sur deux machines physiques n'a pas encore été exécuté.**
> L'hôte exécute l'application dans un vrai navigateur (WebView2), envoie ses images
> par un canal TLS 1.3 propre à chaque invité, et l'invité pilote la page (souris,
> clavier, texte Unicode) selon le mode A/B/C, que l'hôte fait respecter. Preuve :
> `devlink-desktop-e2e-tests` lance les vrais exécutables hôte et invité ; le clic et
> la saisie faits dans la fenêtre invitée modifient le DOM de l'hôte (ADR-018). Tant
> que `docs/reports/REAL_LAN_QUALIFICATION.md` n'est pas exécuté sur deux machines,
> cette branche n'est pas une release LAN qualifiée.

DevLink réunit un poste desktop et un moteur local en cours de reconstruction pour
observer des services, contrôler des sessions et, à terme, partager temporairement
une application web locale. L'objectif est de ne pas transférer le dépôt source et
ne pas exposer le bureau ou le système de fichiers de l'hôte. Les objectifs produit
ne sont pas à confondre avec les fonctions qualifiées dans l'état actuel.

## Nouveau : la messagerie locale `ldevlink237`

L'application Windows `ldevlink237-app` ouvre une messagerie à deux volets, Messages et
Code, utilisable depuis un téléphone du même réseau sans rien installer. Tout est expliqué dans
[`docs/realisation/`](docs/realisation/README.md), limites comprises.

La suite de cette page décrit le poste desktop d'origine.

## État fonctionnel vérifiable

- **Moniteur local :** observation des processus/services et de leurs ports, avec
  sélection explicite. La découverte ne constitue pas une autorisation de partage.
- **Poste desktop :** interface SDL3/ImGui, design system, ressources de marque et
  commandes reliées aux composants moteur disponibles. Le smoke test headless ne
  constitue pas une qualification de fenêtre native sur Windows ou Linux.
- **Plan de contrôle :** hôte/invité, admission, défi-réponse et TLS 1.3 PSK
  (OpenSSL 3 UCRT64 épinglé sous Windows, chargé depuis le dossier de l'application).
  Le démarrage d'un partage est refusé si TLS est indisponible, sans repli en clair.
- **Navigateur réel (Windows) :** WebView2 hors écran, un profil InPrivate par
  contexte, allowlist d'origines appliquée aux navigations, redirections,
  sous-ressources, fenêtres et téléchargements. Le navigateur ne sort que par une
  garde réseau SOCKS5 qui n'ouvre que les `hôte:port` choisis : pas d'autre port
  local, pas de base de données, pas de Docker.
- **Partage :** images JPEG du compositeur, canal média TLS 1.3 PSK séparé et propre
  à chaque invité (clé émise sur le contrôle chiffré), décodage WIC, texture SDL3,
  retour souris/molette/clavier/texte. Le mode A donne des profils navigateur
  indépendants (le backend de l'application reste commun). Le mode B donne un
  contrôle exclusif transférable. En mode C, les entrées sont refusées côté hôte.
- **Messagerie et signalements (protocole 1.5) :** canal général, messages privés
  entre tous les participants (hôte compris), signalements d'anomalie de l'invité
  vers l'hôte avec gravité et contexte, accusés de réception à l'auteur seul. Tout
  passe par le contrôle TLS 1.3 et reste en mémoire le temps de la session
  (ADR-019). Pas de chiffrement de bout en bout entre invités : l'hôte est le
  serveur de la session.
- **Proxy HTTP :** le module existe encore, mais il **ne fait plus partie du
  partage** : il donnerait aux invités les ressources web du projet (ADR-013/018).

## Plateformes et limites

- **Windows x64 / MSYS2 UCRT64 / Clang++ :** chaîne de référence définie par
  `build.bat`. Le 2026-11-21, `doctor` et `test debug` (17 tests, dont navigateur
  réel, partage et bout en bout sur les vrais exécutables) passent sur un poste
  Windows 11 : voir [`docs/reports/IMPLEMENTATION_STATUS.md`](docs/reports/IMPLEMENTATION_STATUS.md).
- **Linux x64 :** build distinct défini par `build.sh`. Les résultats GCC utilisés
  pour le diagnostic sont exploratoires et ne remplacent pas Clang++ >=18. La
  disponibilité d'un vrai navigateur de partage Linux n'est pas fournie.
- **DPI :** captures SDL logiciel aux facteurs typographiques 100/125/150/200 %
  disponibles sous `docs/reports/evidence/dpi-captures/`. Elles ne prouvent pas une
  transition entre moniteurs physiques.
- **LAN multi-machine :** pas encore exécuté. Le protocole reproductible (avec les
  commandes `devlink-desktop --host` / `--join`) se trouve dans
  `docs/reports/REAL_LAN_QUALIFICATION.md`. Les tests en boucle locale ne prouvent
  pas la connectivité physique.
- **Invité Linux :** le décodeur JPEG portable maison est intégré (codec
  `engine/media/jpeg_codec`) ; l'interface invité Linux reste à qualifier.

## Construire et tester

Consulter [`docs/BUILD.md`](docs/BUILD.md) avant le build. Les commandes officielles
sont les scripts versionnés ; elles ne téléchargent les dépendances que sur demande.

Windows x64 (terminal cmd, PowerShell ou VS Code ; MSYS2 UCRT64 sous `C:\msys64`) :

```bat
./build.bat help
./build.bat deps --fetch
./build.bat doctor
./build.bat test debug --native-ui
```

Linux x64 (Clang++ >= 18) :

```sh
./build.sh help
./build.sh deps --fetch
./build.sh doctor
./build.sh test debug --headless
```

Les deux scripts affichent le bandeau DevLink puis **une ligne par phase réelle**
(`[4/11] Compilation du moteur DevLink … 30 fichiers · 55,7 s`), avec une
progression réécrite sur place et un résumé final. Aucune sortie brute d'outil
n'apparaît : tout est journalisé sous `out/<plateforme>/logs/`, et un échec affiche
la sortie de la commande fautive telle quelle. `--verbose` montre tout, `--plain`
(ou `NO_COLOR`) retire couleurs et réécriture. Détails : « Lire la sortie du build »
dans `docs/BUILD.md`.

`--headless` est un profil de test, pas une build desktop distribuable. Les
commandes Windows ne sont pas qualifiées par un build croisé Linux, ni l'inverse.

## Branding et preuves

Le maître SVG et ses exports sont sous `assets/branding/`. Les limites et mesures
sont consignées dans `docs/reports/evidence/`; les rapports anciens restent datés
et ne remplacent pas une exécution courante. Voir aussi :

- [`docs/SECURITY.md`](docs/SECURITY.md) — garanties et risques résiduels ;
- [`docs/NETWORK.md`](docs/NETWORK.md) — transport et frontières réseau ;
- [`docs/QUICKSTART.md`](docs/QUICKSTART.md) — portée réelle de cette préversion ;
- [`docs/USER_GUIDE.md`](docs/USER_GUIDE.md) — partager une application, messagerie
  et signalements ;
- [`docs/reports/IMPLEMENTATION_STATUS.md`](docs/reports/IMPLEMENTATION_STATUS.md) —
  état vérifié exigence par exigence, défauts corrigés et reste à faire.
