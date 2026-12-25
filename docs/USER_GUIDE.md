# Guide d'utilisation — partager une application web locale

> **Historique : ancien poste DevLink.** Ce document décrit l'ancien poste desktop SDL3/ImGui (`devlink-*`), qui n'est plus livré : le produit est désormais **DEVSKY**, un seul programme `DEVSKY.exe`, décrit dans [`realisation/README.md`](realisation/README.md).

> **Portée réelle :** hôte et invité sous Windows 10/11 x64 (runtime Microsoft Edge
> WebView2 requis côté hôte, présent par défaut sur Windows 11). Le parcours est
> qualifié sur **une machine** (vrais exécutables hôte et invité). Le test sur deux
> ordinateurs du même LAN n'a pas encore été exécuté : voir
> `docs/reports/REAL_LAN_QUALIFICATION.md`.

## Ce que voit et fait l'invité

L'invité **ne reçoit ni le code, ni les fichiers, ni le `.env`, ni un accès HTTP** à
votre application. Un navigateur s'exécute sur votre machine, l'invité reçoit ses
images et lui renvoie souris, molette, clavier et texte. Il ne peut joindre que les
origines que vous avez choisies : pas d'autre port local, pas de base de données,
pas de Docker, pas de `file://`.

## Côté hôte

1. Lancez votre application comme d'habitude (Next.js, API, base locale…).
2. **Découverte** : repérez le serveur de l'application (port, processus) et
   cliquez « Choisir ». Rien n'est partagé à cette étape.
3. **Configuration** :
   - vérifiez l'**origine autorisée** proposée (par exemple
     `http://127.0.0.1:3000`). Ajoutez, séparées par des virgules, les autres
     origines dont la page a besoin (par exemple une API sur un autre port) ;
   - l'**URL d'entrée** (vide = racine de la première origine) ;
   - le **mode** :
     - **A — test indépendant** : chaque invité a son propre navigateur (cookies et
       stockage séparés). Le backend de l'application reste commun : un compte créé
       par un invité existe pour les autres ;
     - **B — collaboration** : une vue commune, un seul invité pilote à la fois ;
       vous donnez ou reprenez le contrôle ;
     - **C — observation** : les invités regardent, toute entrée est refusée par
       votre machine ;
   - l'approbation de chaque invité (activée par défaut).
4. « **Démarrer le partage** ». L'état passe par les étapes réelles (navigateur,
   chargement, première image, canal média). « Actif » n'apparaît qu'une fois tout
   confirmé. Un échec est affiché avec sa cause.
5. Communiquez le **code d'invitation** (écran « Session active ») par un canal de
   votre choix. Il n'est jamais diffusé sur le réseau.
6. **Session active** : approuvez, révoquez, donnez ou reprenez le contrôle,
   suspendez les entrées, suivez images et entrées acceptées ou refusées par invité.
   « Vue partagée » montre ce que voient les invités.
7. « **Arrêter la session** » coupe les flux, détruit les navigateurs et oublie les
   secrets.

Au premier partage, Windows demande l'accès réseau : autorisez-le pour les
**réseaux privés** uniquement.

## Côté invité

1. Basculez sur « Espace invité ». Dans **Sessions du réseau**, écoutez les
   annonces ou saisissez l'adresse et le port de l'hôte.
2. **Rejoindre** : votre nom et le code d'invitation.
3. Une fois admis, la **Vue partagée** s'ouvre : FLUX RÉEL, TLS 1.3, mode et droits
   s'affichent tels que l'hôte les décide. En mode B, « Demander le contrôle ».
4. Cliquez dans la page pour la piloter : le clavier lui est alors envoyé. Cliquez
   hors de la vue pour le récupérer. Le presse-papier n'est pas partagé.

## Si cela ne marche pas

| Symptôme | Cause probable |
|---|---|
| « Moteur navigateur indisponible » | runtime WebView2 absent sur l'hôte |
| « TLS 1.3 indisponible » | DLL OpenSSL du paquet manquantes : réinstallez le paquet complet |
| Invité : « hôte injoignable sur le port média (pare-feu ?) » | pare-feu Windows de l'hôte, ou réseau « public » |
| Aucune session annoncée | multicast bloqué par le réseau : saisie manuelle de l'adresse et du port |
| Page blanche ou bloquée | une ressource vient d'une origine non autorisée : ajoutez-la (compteurs « bloqués » dans Session active) |

## Lancer l'application

Double-cliquez sur `devlink-desktop.exe` (dossier `out\windows\debug\bin` après
`build.bat debug`, ou le dossier du paquet ZIP). Tout se fait ensuite dans la
fenêtre. La ligne de commande sert surtout à tester vite à deux postes :

```bat
:: Hôte : partage http://127.0.0.1:3000 en mode B, historique des salons conservé
devlink-desktop --host http://127.0.0.1:3000 --mode B --keep-history --print-invite

:: Invité : rejoint l'hôte (adresse, port et code affichés par l'hôte)
devlink-desktop --join 192.168.1.20 47100 --code ABCD-1234 --name Zoé --tab messaging
```

| Option | Effet |
|---|---|
| `--host <origines>` | démarre directement un partage des origines données (séparées par des virgules) |
| `--entry URL` · `--mode A\|B\|C` · `--bind IP` | page d'entrée, mode de partage, interface réseau |
| `--no-approval` | admet les invités sans approbation (tests uniquement) |
| `--keep-history` | conserve l'historique des salons sur ce poste (en ligne de commande, il est **désactivé** par défaut) |
| `--print-invite` | affiche adresse, port et code d'invitation dans la console |
| `--join <IP> <port> --code <code>` | rejoint une session ; `--name` fixe votre nom, `--request-control` demande le contrôle (mode B) |
| `--tab messaging\|session\|vue\|signalements\|diagnostics` | onglet ouvert au démarrage |
| `--chat-say texte` · `--chat-react symbole` · `--chat-reply texte` · `--chat-pin` · `--chat-search texte` | rejoue une conversation (qualification, captures) |

## Messagerie

Tout passe par le canal de contrôle chiffré (TLS 1.3) de la session, sans service
tiers. L'hôte est le serveur de la session : il fait autorité sur les salons et
peut techniquement lire les messages privés entre invités (pas de chiffrement de
bout en bout entre invités).

### L'écran en trois colonnes

- **À gauche — salons et messages privés.** Salons par défaut : #général,
  #annonces (seul l'hôte y écrit), #frontend, #backend, #bugs, #revue-code,
  #détente. L'hôte crée un salon avec le bouton **+**. Chaque salon affiche son
  nombre de non-lus et une pastille quand une mention vous vise. Sous les salons :
  vos conversations privées.
- **Au centre — le fil.** Les messages sont groupés par auteur avec la date
  (séparateur « NOUVEAU » au premier non-lu). Les mentions @nom apparaissent en
  pastille (orange si elles vous visent). Les liens http(s) sont soulignés et se
  copient d'un clic. Les blocs entre ``` s'affichent en police de code. L'onglet
  « Messagerie » affiche le total des non-lus.
- **À droite — les membres** en ligne / hors ligne. Cliquez sur un membre pour
  lui écrire en privé (un invité peut écrire à l'hôte).

### Écrire

| Touche | Action |
|---|---|
| Entrée | envoyer |
| Ctrl+Entrée | nouvelle ligne |
| ↑ (zone de saisie vide) | modifier votre dernier message |
| Échap | annuler une modification ou une réponse |
| @ | proposer les membres ; l'hôte dispose aussi de **@tous** |
| Ctrl+F ou ⌕ Rechercher | chercher dans tous les salons. Un clic sur un résultat ouvre le salon et met le message en évidence |

Au survol d'un message, la barre d'actions propose : **✔** (réaction rapide),
**☺+** (choisir une réaction), **↩** répondre, **✎** modifier et **✖** supprimer
(vos messages), **⚑** épingler ou désépingler (hôte). Le bouton des épinglés,
en tête du salon, liste les messages épinglés.

### Emojis et réactions

Douze symboles sont proposés dans la fenêtre **☺+** :

✔ ❤ ★ ☺ ☹ ⚡ ☕ ✨ ❓ ✋ ♫ ☀

- Sous le message, chaque réaction s'affiche comme une puce « symbole + nombre ».
  Elle est surlignée si vous avez réagi. Un clic sur la puce ajoute ou retire
  votre réaction. Survolez-la pour voir qui a réagi.
- Les symboles s'affichent en **monochrome**, dans la couleur du thème : c'est
  voulu. Ils viennent de la police de symboles embarquée
  (`assets/fonts/ui-symbols.ttf`), sinon de *Segoe UI Symbol* sous Windows. Les
  emojis couleur (😀 🎉 👍) demanderaient FreeType, non intégré. Collés dans un
  message, ils sont bien transmis, mais ils peuvent s'afficher comme « ? » ou
  comme un carré vide.

### Historique des salons

- **Activé par défaut dans l'interface** : case « Conserver l'historique des
  salons sur ce poste », dans la configuration du partage, côté **hôte**. Seul
  l'hôte stocke l'historique. À leur arrivée, les invités reçoivent les derniers
  messages de chaque salon.
- **Emplacement** : `%LOCALAPPDATA%\DEVSKY\historique\<nom-de-session>.ldh`
  (sous Linux : `~/.local/share/devsky/historique/`). Il y a un fichier par
  **nom de session** : relancez une session du même nom pour retrouver vos salons,
  vos messages, vos réactions et vos épinglés. Le dépôt partagé ne contient jamais
  ce fichier.
- **Contenu** : salons, messages, réactions et épinglés. Les **messages privés ne
  sont jamais écrits** sur le disque, et les signalements non plus.
- **Enregistrement** : environ toutes les 3 secondes quand quelque chose a
  changé, plus un enregistrement final à l'arrêt. L'écriture passe par un fichier
  temporaire puis un remplacement atomique : une coupure ne laisse pas de fichier
  à moitié écrit.
- **État visible** : en tête de la messagerie côté hôte, survolez « ⌛ historique »
  pour lire l'état réel : *restauré : N message(s), M salon(s)*, *conservé sur ce
  poste (nouveau)*, *en mémoire seulement*, ou *illisible, ignoré : cause*. Un
  fichier illisible ou d'une autre version n'est pas chargé, et il n'est écrasé
  qu'au premier nouveau message.
- **Effacer** : bouton « Effacer l'historique de cette session » dans la
  configuration, une fois la session arrêtée.
- Décochez la case (ou omettez `--keep-history` en ligne de commande) : tout reste
  en mémoire et disparaît à l'arrêt.

## Signalements

Ils passent eux aussi par le canal de contrôle chiffré, ne sont gardés qu'en
mémoire et sont perdus à l'arrêt.

Onglet **Signalements** :

- *Côté invité* : choisissez la gravité (information, mineure, majeure, bloquante),
  indiquez éventuellement le contexte (écran, route, étape) et décrivez ce que vous
  avez fait, ce que vous attendiez et ce qui s'est produit (2 048 octets au plus).
  « Envoyer le signalement ». L'accusé de réception de l'hôte apparaît sous le
  formulaire : seul cet accusé prouve la réception. N'y collez pas d'URL contenant
  un jeton, un identifiant ou une donnée personnelle. Aucune capture d'écran ni
  pièce jointe n'est envoyée.
- *Côté hôte* : les signalements arrivent en tête de liste, avec gravité, auteur,
  contexte et description, et des compteurs par gravité. Le journal de la session
  ne garde que le numéro et la gravité, jamais le texte.
