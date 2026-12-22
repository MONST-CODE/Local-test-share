#pragma once
// LDEVLINK237 — engine/node/local_services.hpp — ce qui tourne sur cette machine,
// groupé par projet : l'interface, ses API, et la base de données à protéger.
#include <cstdint>
#include <string>
#include <vector>

#include "../discovery/monitor.hpp"

namespace plpt::node {

struct LocalService {
    std::uint16_t port = 0;
    std::uint32_t pid = 0;
    std::string process;
    std::string kind;      // « web », « data » (base ou file de messages), « other ».
    std::uint32_t group = 0; // même valeur = même projet lancé ensemble ; 0 = inconnu.
    std::vector<std::uint16_t> uses; // ports locaux auxquels CE service est connecté.
};

// `ignore` : ports de LDEVLINK237 lui-même.
std::vector<LocalService> group_services(const Inventory& inventory, const std::vector<std::uint16_t>& ignore);
Result<std::vector<LocalService>> scan_local_services(const std::vector<std::uint16_t>& ignore);

// Vrai pour un port qu'il ne faut jamais ouvrir à un invité, même sur demande.
bool is_data_port(std::uint16_t port);

} // namespace plpt::node
