#pragma once
// LDEVLINK237 — engine/node/backup.hpp — sauvegarder et retrouver un groupe entier.
//
// Une sauvegarde est un dossier de données ordinaire : le même journal, les mêmes
// fichiers. Elle s'ouvre donc sans outil particulier. Seul ce qui manque est copié.
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>

#include "../core/result.hpp"
#include "store.hpp"

namespace plpt::node {

struct BackupDone { std::uint64_t files = 0, copied = 0, bytes = 0; };

// Le dossier réellement utilisé dans celui que la personne a choisi (clé USB, disque).
std::filesystem::path backup_home(const std::filesystem::path& chosen);
Result<void> check_backup_place(const std::filesystem::path& data, const std::filesystem::path& chosen);
Result<BackupDone> write_backup(const std::filesystem::path& data, const Store::Snapshot& what, const std::filesystem::path& home,
                                const std::atomic<bool>& stop, std::atomic<std::uint64_t>& done);

// La restauration se fait au démarrage suivant, avant toute lecture. Les données
// présentes sont mises de côté dans « avant-restauration-… », jamais effacées.
Result<Store::Summary> inspect_backup(const std::filesystem::path& home);
Result<void> ask_restore(const std::filesystem::path& data, const std::filesystem::path& home);
std::string apply_restore(const std::filesystem::path& data, std::int64_t now); // phrase à montrer, ou vide.

} // namespace plpt::node
