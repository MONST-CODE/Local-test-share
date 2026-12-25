# Tests, défauts corrigés et mesures

Les résultats du premier tableau datent du 22 décembre 2026, sur un seul ordinateur : Windows 11, i5-8350U, 8 Go de mémoire. Les tests automatiques de GitHub ont ensuite tourné le 23 décembre, sous Windows et Linux. Les sections suivantes ajoutent, jour par jour, ce qui a été vérifié ensuite ; la plus récente est [celle du 25 décembre](#programme-unique-et-sondages-fusionnés-25-décembre-2026).

## Résultats sur la version optimisée

| Suite | Ce qu'elle vérifie | Résultat |
|---|---|---|
| `devlink-unit-tests` | Socle existant | 50 cas, 22 138 contrôles, 0 échec |
| `devlink-platform-tests` | Réseau et processus | 18 cas, 585 contrôles, 0 échec |
| `transfer_tests` | Envoi, coupures, reprise, bloc abîmé, noms piégés, mauvais code, relais | 9 cas, 133 contrôles, 0 échec |
| `node_store_tests` | Journal, coupure de courant, droits | 4 cas, 101 contrôles, 0 échec |
| `node_fuzz_tests` | Données aléatoires ou déformées | 5 cas, 0 échec |
| `node_test.mjs` | Messagerie, fichiers et partage attaqués de l'extérieur | 163 contrôles, 0 échec |
| `browser_test.mjs` | Deux personnes dans un vrai Edge, 320 à 1280 pixels | 24 contrôles, 0 échec |
| `bad_network_test.mjs` | 50 kb/s, 300 ms de délai, coupures | 5 contrôles, 0 échec |
| `qr_test.mjs` | Codes QR relus par un décodeur écrit à part | 47 202 contrôles, 0 échec |

Le nœud a aussi été testé dans une version qui s'arrête au premier comportement indéfini du C++ : aucun arrêt.

**Non exécuté sur cet ordinateur :**

- `build.bat` en entier, car il manque ici des paquets que je n'ai pas installés sans accord. Les mêmes fichiers ont été compilés par un autre script, avec les mêmes avertissements traités comme des erreurs. GitHub, lui, exécute le vrai script : il passe.
- La version Linux et l'analyse mémoire ASan : exécutées sur GitHub, voir plus bas.
- Les suites `devlink-browser-tests`, `devlink-share-tests` et `devlink-desktop-e2e-tests` de l'ancien poste : exécutées sur GitHub.

Relancer les suites externes, en une minute et demie environ :

```bat
node tests\web\run.mjs out\windows\release\bin\DEVSKY.exe
```

## Application Windows, paramètres et thème clair (23 décembre 2026)

Sur le même ordinateur, en version de débogage :

| Suite | Ce qu'elle vérifie | Résultat |
|---|---|---|
| `node_store_tests` | Avec les profils, appareils, silence et verrou | 5 cas, 130 contrôles, 0 échec |
| `node_fuzz_tests` | Avec les nouveaux événements dans le journal abîmé | 5 cas, 7 contrôles, 0 échec |
| `node_test.mjs` | Avec les attaques sur les profils et appareils | 184 contrôles, 0 échec |
| `settings_test.mjs` | Chaque rubrique et chaque écran, en clair et en sombre : contraste, débordements, boutons sans nom, texte à 150 % | 177 contrôles, 0 échec |
| `window_test.mjs` | La vraie fenêtre : ouverture, deuxième lancement, alerte, thème, sorties interdites, arrêt, retour | 17 contrôles, 0 échec, 8 passages sur 8 |

L'essai de la fenêtre pilote l'intérieur de l'application. La barre de titre et la fermeture vers l'horloge ont été vérifiées à part. **La bulle d'alerte de Windows et le menu près de l'horloge n'ont pas été vérifiés à l'œil.**

## Réseau qui change et sauvegarde (24 décembre 2026)

| Suite | Ce qu'elle vérifie | Résultat |
|---|---|---|
| `resilience_test.mjs` | Coupure, retour et changement d'adresse ; partage qui suit ; lien de reconnexion ; sauvegarde, refus, restauration, refus d'écraser une autre suite, disque débranché ou abîmé | 66 contrôles, 0 échec |
| `settings_test.mjs` | Avec les écrans de sauvegarde et de restauration | 181 contrôles, 0 échec |

Les sept suites externes passent ensemble. La nouvelle passe aussi 8 fois de suite dans la version qui s'arrête au premier comportement indéfini du C++. L'adresse du réseau est simulée par un fichier : **un vrai changement de Wi-Fi n'a pas été essayé**, ni une vraie clé USB retirée pendant la copie.

## Statuts (24 décembre 2026)

| Suite | Ce qu'elle vérifie | Résultat |
|---|---|---|
| `node_store_tests` | Public, blocage, présence cachée, photo, limite de 30, redémarrage, fin après 24 h | 181 contrôles, 0 échec |
| `status_test.mjs` | Deux invités, dont une exclue qui essaie de lire ; publication, lecture, réponse, suppression, 320 à 1280 pixels | 44 contrôles, 0 échec |

La fin après 24 heures est vérifiée avec une horloge simulée. Le geste du doigt n'a pas été essayé sur un vrai téléphone.

**GitHub, commit `079d241` :** Windows et Linux réussis ([exécution](https://github.com/MONST-CODE/Local-test-share/actions/runs/51604202599)), 8 suites externes sur 8 sous Windows et 7 sur 7 sous Linux. L'analyse mémoire et libFuzzer restent non exécutés sous Windows.

**Échec intermittent de l'ancien poste :** au passage précédent, l'effacement du profil temporaire du navigateur a été signalé incomplet une fois. Le délai est passé de 4 à 15 secondes et la cause est maintenant affichée. L'échec n'a pas été reproduit : un seul passage réussi ne prouve pas qu'il est réglé.

## Sondages (24 décembre 2026)

| Suite | Ce qu'elle vérifie | Résultat |
|---|---|---|
| `node_store_tests` | Choix refusés, vote unique ou multiple, renvoi, droits, clôture, redémarrage | 195 contrôles en tout, 0 échec |
| `poll_test.mjs` | Trois comptes, dont un hors du groupe qui tente de voter et de clore ; création, votes en direct, noms des votants, 320 à 1280 pixels | 44 contrôles, 0 échec |

## Défauts trouvés en testant, puis corrigés

- **Application rangée près de l'horloge, PC à 100 % :** le moteur web retirait sa priorité à la page cachée, qui ne répondait plus. Une alerte pouvait donc tarder. Mesuré le 24 décembre pendant la compilation d'un autre projet : 1 démarrage caché réussi sur 3 avant, 3 sur 3 après, en 5 secondes environ. La suite `window_test` complète est ensuite passée 5 fois sur 5, processeur toujours à 100 %. Fenêtre visible, l'application démarrait déjà, en 11 à 13 secondes.

| Défaut | Conséquence | Correction |
|---|---|---|
| Un envoi mort bloquait le suivant pendant 60 s | Sur un réseau instable, une photo pouvait ne jamais partir | Le nouvel envoi prend la place de l'ancien et reprend au bon endroit |
| La connexion était fermée avant la fin de la réponse | Erreurs incompréhensibles sur ligne lente | Fermeture progressive |
| Les messages en attente partaient un par un | Retour du réseau lent, et un message pouvait rester coincé | Envoi groupé, sans doublon possible |
| La politique de sécurité du projet partagé bloquait la passerelle | L'application partagée ne marchait pas | Politique adaptée sans être supprimée |
| Le programme refusait de s'ouvrir sans réseau | Inutilisable Wi-Fi coupé | Il s'ouvre sur l'ordinateur et l'explique |
| Des ports temporaires étaient cochés d'office au partage | Un testeur aurait pu atteindre un port imprévu | Décochés ; débogueurs interdits |
| Sous Linux, le port changeait après un redémarrage rapide | Les liens déjà donnés ne marchaient plus | Le programme reprend le même port |
| Ancien poste : l'hôte refusait un invité quand sa présentation et le début du chiffrement arrivaient ensemble | La vidéo ne démarrait jamais, selon quelques millisecondes de hasard | L'hôte lit exactement la présentation et laisse la suite au chiffrement |
| Demander l'ouverture d'un dossier inconnu ouvrait celui de réception | Sans danger, mais trop permissif | Seuls deux noms sont acceptés |
| La fenêtre reprenait le clavier à chaque redimensionnement | Une touche pouvait se perdre | Le clavier n'est pris que lorsque Windows le donne |
| Ancien poste : l'invité jetait le motif d'un refus arrivé en même temps que la fermeture | « Connexion fermée » au lieu de « capacité atteinte » | Il lit d'abord tout ce qui est arrivé ; essai répété 25 fois |
| Avec une ancienne version de WebView2, la page rouverte n'avait plus de lien avec la fenêtre | Alertes Windows et thème de la barre de titre perdus | L'application le vérifie et rouvre la page, trois fois au plus |
| Sur un petit téléphone, un texte agrandi faisait sortir la page « Données et stockage » de l'écran | Texte coupé à droite, vu d'abord par GitHub sous Linux | Les colonnes ne dépassent plus l'écran |
| « Automatique » était coupé dans le choix du thème sur téléphone | Texte illisible | Choix empilés sur petit écran |
| Quand l'adresse changeait, un invité ne pouvait plus retrouver son compte : son nom était « déjà pris » | Compte et messages perdus pour lui | Lien **Reconnecter** donné par l'hôte |
| Aucun signe de coupure dans une conversation sur téléphone | On croyait le message parti | Bandeau « hors réseau » |

Les ports cochés d'office étaient un vrai risque de sécurité : un débogueur ouvert permet d'exécuter du code sur l'ordinateur.

## Réseau faible

À 50 kb/s, avec 300 ms de délai et des coupures répétées, 100 messages sont arrivés, sans doublon et dans l'ordre. Une photo de 40 Ko est arrivée entière en 5 à 11 essais automatiques.

## Vitesse d'envoi

Mesures d'un envoi chiffré du PC vers lui-même : il lit et écrit sur le même disque, ce qui est défavorable.

| Moment | Disque seul, en écriture | Envoi, 1 connexion | Envoi, 4 connexions |
|---|---:|---:|---:|
| Première mesure (800 Mo) | 257 Mo/s | environ 110 Mo/s | environ 205 Mo/s |
| Seconde mesure (600 Mo), sur batterie, mémoire presque pleine | 58 à 117 Mo/s | 76 à 99 Mo/s | 85 à 89 Mo/s |

Sur cet ordinateur, c'est le disque qui limite. Un câble réseau courant (1 Gb/s) plafonne vers 110 Mo/s : dans le premier cas, le programme pouvait donc le remplir. **L'objectif de 400 Mo/s n'est pas atteint ici** et reste à mesurer entre deux machines rapides, sur un réseau d'au moins 5 Gb/s.

## Tests automatiques de GitHub

Avant ce travail, ils échouaient sous Windows et Linux :

- **Linux :** la liste des fichiers à compiler était incomplète. Elle est complétée dans `build.sh`.
- **Windows :** GitHub installait les dernières versions de SDL3 et d'OpenSSL, incompatibles avec le projet, et il manquait WebView2Loader. Les versions exactes sont maintenant installées, après contrôle de leur empreinte.

Ils se lancent à chaque pull request et, depuis le 25 décembre, à chaque envoi sur `main`.

**Tout passe maintenant sous Windows et Linux**, application Windows, paramètres et thème clair compris ([exécution du commit 0fdfb71](https://github.com/MONST-CODE/Local-test-share/actions/runs/51459321831)) : versions debug et optimisée, archive finale, et les suites Node.js sans aucune ignorée, six sous Windows et cinq sous Linux.

L'archive Windows contient `DEVSKY.exe`, mais GitHub ne lance pas l'application depuis cette archive : il l'essaie dans le dossier de construction.

| Étape | Linux | Windows |
|---|---|---|
| Analyse mémoire ASan et UBSan | Réussie | **Ignorée** : outil absent de MSYS2 UCRT64 |
| Tests par données aléatoires (libFuzzer) | Réussis | **Ignorés** : même raison |

Ces deux contrôles ne couvrent donc pas le code propre à Windows.

Les nouvelles suites C++ sont lancées par les deux scripts, et les suites Node.js par GitHub directement. Ces machines ne remplacent pas un essai entre deux vrais appareils, qui reste à faire.

## Chiffrement, fonctions Telegram et Discord, nom DEVSKY (24 décembre 2026)

Sur le même ordinateur. `build.bat test release` : 11 étapes sur 11, 21 suites, 0 échec. Puis `build.bat release`, qui ne produit plus que `DEVSKY.exe`, et toutes les suites externes sur ce programme :

| Suite | Ce qu'elle vérifie | Résultat |
|---|---|---|
| `node_store_tests` | En plus : journal chiffré, migration, épingles, sondages, transferts, enregistrés, éphémères, secrets, statuts | 7 cas, 219 contrôles, 0 échec |
| `node_test.mjs` | En plus : chaque nouvelle action attaquée, journal et fichiers illisibles sur le disque | 234 contrôles, 0 échec |
| `resilience_test.mjs` | Sauvegarde chiffrée avec sa clé, restauration, changement de Wi-Fi | 66 contrôles, 0 échec |
| `features_test.mjs` | Deux personnes dans Edge : mise en forme, sondage, épingle, enregistrés, conversation secrète chiffrée et même empreinte des deux côtés | 19 contrôles, 0 échec, 5 passages sur 5 |
| `status_test.mjs`, `browser_test.mjs`, `settings_test.mjs`, `window_test.mjs`, `bad_network_test.mjs`, `qr_test.mjs` | Inchangées, sur `DEVSKY.exe` | 0 échec |

La première page pèse moins de 130 000 octets. Les fenêtres ouvertes au clic se chargent à part (`menus.js`).

**Non exécuté :**

- la version Linux ;
- les applications Android et iPhone de `mobile/`, jamais compilées. Seul le chiffrement a été vérifié, par `mobile/tools/check-vectors.mjs` contre le vrai `web/secret.js`.

## Programme unique et sondages fusionnés (25 décembre 2026)

Les sondages de `main` ont remplacé ceux de la branche (voir [CHOIX.md](CHOIX.md#sondages)), puis tout a été relancé sur le même ordinateur.

| Vérification | Résultat |
|---|---|
| `build.bat test release` | 11 étapes sur 11, 21 suites, 0 échec |
| `build.bat test` (debug) | 11 étapes sur 11, 21 suites, 0 échec |
| `node_store_tests` | 8 cas, 233 contrôles, 0 échec (sondages de `main` et fonctions de messagerie) |
| Suites externes sur `DEVSKY.exe` optimisé et debug | 10 suites, 0 échec chacune, dont `poll_test.mjs` (44 contrôles, 3 passages sur 3) |
| `build.bat ide-check`, `build.bat selftest`, `build.bat debug` | Réussis |
| Dossiers `bin` optimisé et debug | `DEVSKY.exe` seul, avec ses DLL |
| `build.bat fuzz`, `build.bat test asan` | **Ignorés** ici : outils absents de MSYS2 UCRT64 |
| `build.bat package` | **Pas exécuté ici** : le programme était ouvert et verrouillait son dossier. Exécuté par GitHub |

**Défaut trouvé pendant la fusion, puis corrigé :** en réunissant les deux versions, le traitement d'un vote avait disparu du journal ; un vote s'enregistrait comme une réaction vide. `node_store_tests` s'arrêtait net. Le traitement de `main` a été remis, et ce test vérifie maintenant les votes après relecture du journal.

**Défaut de test corrigé :** `poll_test.mjs` cliquait dans « Nouvelle conversation » avant que la fenêtre, désormais chargée à la demande, ne soit ouverte. Il attend maintenant son ouverture, comme `status_test.mjs`.

**GitHub**, sur le commit 3fef269 ([exécution 51758648355](https://github.com/MONST-CODE/Local-test-share/actions/runs/51758648355)) :

| Étape | Linux | Windows |
|---|---|---|
| Versions debug et optimisée, avec leurs tests | Réussies | Réussies |
| Suites externes Node.js | Réussies | Réussies |
| Archive finale, lancée hors de l'environnement de compilation | Réussie | Réussie |
| Analyse mémoire ASan et UBSan | Réussie | **Ignorée** : outil absent |
| Tests par données aléatoires (libFuzzer) | Réussis | **Ignorés** : même raison |

**Toujours non exécuté :** les applications Android et iPhone, un essai entre deux vraies machines, un vrai téléphone.
