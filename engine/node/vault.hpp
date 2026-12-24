#pragma once
// DEVSKY — engine/node/vault.hpp — chiffrement des données sur le disque.
//
// Une clé maîtresse de 256 bits, tirée au hasard à la première ouverture :
//   - Windows : protégée par DPAPI, donc liée au compte Windows qui héberge. Un
//     disque copié ou volé, ou un autre compte de la machine, ne la déchiffre pas ;
//   - ailleurs : un fichier lisible par son seul propriétaire (0600).
// Le journal est chiffré ligne par ligne en AES-256-GCM (authentifié : une ligne
// modifiée est rejetée). Les fichiers sont chiffrés en AES-256-CTR, une clé par
// fichier : on peut écrire et relire à n'importe quel endroit, ce qu'exigent la
// reprise des envois et les lectures partielles d'un lecteur vidéo ou audio.
// Aucun algorithme maison : tout vient d'OpenSSL 3, déjà chargé pour TLS.
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "../core/result.hpp"

namespace plpt::node {

using FileKey = std::array<std::uint8_t, 32>;

class Vault {
public:
    // Dossier vide ou OpenSSL absent : coffre fermé, données en clair (rétrocompatible).
    // `own` : dossier de données de ce programme. Il reçoit une clé neuve s'il n'en a pas,
    // et une clé venue d'une sauvegarde y est de nouveau protégée par Windows. Une
    // sauvegarde examinée (own = faux) n'est jamais modifiée.
    static Result<Vault> open(const std::filesystem::path& folder, bool own = true);
    // Copie de la clé dans une sauvegarde, lisible sur un autre ordinateur (« RAW1 »).
    Result<void> export_key(const std::filesystem::path& folder) const;
    bool on() const { return on_; }
    std::string_view protection() const { return protection_; } // « DPAPI », « fichier 0600 » ou vide.

    // Ligne du journal : « ~ » suivi de base64(nonce | chiffré | étiquette).
    std::string seal_line(std::string_view plain) const;
    static bool sealed_line(std::string_view line) { return !line.empty() && line.front() == '~'; }
    std::optional<std::string> open_line(std::string_view line) const;

    FileKey file_key(std::uint64_t physical) const;
    // Chiffre ou déchiffre sur place (CTR est symétrique) les octets situés à `offset`.
    static bool crypt(const FileKey& key, std::uint64_t offset, std::span<std::uint8_t> data);

private:
    bool on_ = false;
    std::string protection_;
    std::array<std::uint8_t, 32> master_{}, journal_{};
};

std::string base64_encode(std::span<const std::uint8_t> data);

} // namespace plpt::node
