#pragma once
// LDEVLINK237 — engine/transfer/safe_path.hpp — un nom de fichier reçu du réseau
// est une donnée hostile. Ce module est le SEUL endroit qui transforme un chemin
// annoncé par un pair en chemin local.
#include <filesystem>
#include <string>
#include <string_view>

#include "../core/result.hpp"

namespace plpt::transfer {

inline constexpr std::size_t kMaxPathBytes = 1024;
inline constexpr std::size_t kMaxComponentBytes = 200;
inline constexpr std::size_t kMaxPathDepth = 32;

// UTF-8 <-> std::filesystem sans dépendre de la page de code de Windows.
std::filesystem::path path_from_utf8(std::string_view text);
std::string path_to_utf8(const std::filesystem::path& path);

// Valide un chemin relatif « a/b/c.txt » : UTF-8, séparateur « / » uniquement,
// aucun « .. », aucun lecteur, aucun flux NTFS (« : »), aucun nom réservé
// Windows (CON, NUL, COM1…), aucun point ou espace final. Les règles Windows
// s'appliquent partout : un dossier reçu sous Linux doit rester copiable.
Result<void> validate_relative_path(std::string_view path);

// Premier nom libre : « photo.jpg », puis « photo (2).jpg »… Jamais d'écrasement.
std::filesystem::path unused_name(const std::filesystem::path& wanted);

// Crée les dossiers parents sous `root` en refusant de traverser un lien
// symbolique ou une jonction posés là par quelqu'un d'autre.
Result<void> create_parents(const std::filesystem::path& root, std::string_view relative);

// Marque un fichier comme venu du réseau (Zone.Identifier) pour que Windows
// avertisse avant d'exécuter un programme reçu. Sans effet ailleurs.
void mark_from_network(const std::filesystem::path& path);

} // namespace plpt::transfer
