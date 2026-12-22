# ADR-020 — Conversations permanentes, partages temporaires

- **Statut :** VALIDÉ par le propriétaire du produit le 22 décembre 2026. Réalisé en local par [ADR-021](ADR-021-noeud-local-et-envoi-direct.md).
- **Modifie :** ADR-008 (messagerie en mémoire), principe 2.3-6 et exigence FR-MSG-007 du document maître.

## Contexte

Le document maître décrit une messagerie de session, effacée à la fermeture. La vision du produit s'élargit à une messagerie quotidienne pour tous ([étude, section 8](../ETUDE_ET_ROADMAP.md)). FR-MSG-007 prévoyait cette évolution par une « décision future explicite » : c'est celle-ci.

## Options étudiées

1. Tout garder temporaire : simple, mais inutilisable comme messagerie quotidienne.
2. Tout rendre permanent : conserverait sans raison des profils et des secrets de test.
3. **Séparer les deux durées de vie (retenue).**

## Décision

- **Partage d'application ou d'écran : temporaire.** Profils de navigation, clés de session, images et accès sont supprimés à la fermeture, comme avant.
- **Conversations entre comptes : permanentes**, jusqu'à suppression par l'utilisateur. Elles sont gérées par un serveur maison.
- Une conversation liée à un partage survit à sa fermeture. La carte du partage passe à « Terminé » et ne donne plus aucun accès.
- Un invité sans compte reste dans le régime temporaire.

## Conséquences et risques

- Il faut des comptes, un stockage durable, des sauvegardes, la suppression et l'export des données.
- Une fuite du serveur devient un risque majeur : chiffrement de bout en bout des conversations privées avant toute ouverture publique, avec une bibliothèque éprouvée.
- Le code actuel ne change pas tant que l'étape 3 de la roadmap n'est pas commencée.

## Tests requis

- Fermer un partage supprime ses données temporaires et conserve la conversation.
- Un ancien lien ou une ancienne carte ne redonne jamais accès.
- Un message envoyé à une personne absente lui parvient à son retour.
- Supprimer une conversation la retire du serveur et des appareils, selon des limites documentées.
