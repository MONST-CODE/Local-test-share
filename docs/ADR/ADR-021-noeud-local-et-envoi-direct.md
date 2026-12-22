# ADR-021 — Nœud local, interface web, envoi direct et mode en ligne verrouillé

- **Statut :** réalisé le 22 décembre 2026, sur mandat du propriétaire (« autonomie totale »). Qualifié sur une seule machine.
- **Met en œuvre :** ADR-020.
- **Modifie :** §3.3 du document maître (le transfert de fichiers entre dans le périmètre) et ADR-013 pour ce nœud seulement : le partage par passerelle y est permis.

## Contexte

La messagerie doit servir à des personnes sans connaissance technique, sur téléphone, d'abord en local. Le poste SDL3/ImGui ne tourne pas sur téléphone.

## Options étudiées

1. Étendre le poste ImGui : pas de téléphone.
2. Installer un serveur Matrix et LiveKit : trop lourd à administrer pour un usage local.
3. **Un nœud C++ autonome avec interface web embarquée (retenue).**

## Décision

- `engine/node` héberge comptes, conversations permanentes, fichiers et passerelle de partage.
- `engine/transfer` envoie fichiers et dossiers par plusieurs connexions TLS 1.3, avec reprise vérifiée.
- Le mode en ligne existe mais `kOnlineEnabled` vaut faux : toute adresse extérieure au réseau local est refusée.
- Matrix et LiveKit restent candidats pour le mode en ligne.

## Conséquences et risques

- La passerelle transmet les pages de l'application partagée : un testeur en voit le code, contrairement au rendu distant d'ADR-018, qui reste disponible sous Windows dans le poste SDL3.
- L'hôte peut lire les messages ; le journal n'est pas chiffré sur le disque.
- Le certificat local provoque un avertissement du navigateur.

## Tests requis

Voir [TESTS.md](../realisation/TESTS.md) et [LIMITES.md](../realisation/LIMITES.md).
