#pragma once
// LDEVLINK237 — engine/transfer/relay.hpp — le relais aveugle du mode en ligne.
//
// Deux ordinateurs derrière une box ou un réseau mobile ne peuvent pas se joindre
// directement. Chacun appelle donc le relais, qui apparie les deux appels et
// recopie les octets. Il ne connaît que l'empreinte du code (jamais le code) et ne
// voit passer que du TLS 1.3 établi de bout en bout : il ne peut ni lire, ni
// modifier, ni se faire passer pour l'un des deux.
//
//   appelant → relais : « LDV1 <64 hexadécimaux> <R|S>\n »
//   relais → chacun   : « OK\n » une fois la paire formée, puis les octets bruts.
//
// VERROUILLÉ : tant que devlink::kOnlineEnabled est faux, seules cette machine et
// le réseau local sont acceptés, côté relais comme côté appelants.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>

#include "../core/result.hpp"
#include "../platform/socket.hpp"

namespace plpt::transfer {

// Point de passage unique du verrou « en ligne ».
Result<void> check_reach(const IpAddress& address);

std::string relay_room(std::string_view code);

// Bloquant jusqu'à l'appariement. `stop` interrompt l'attente.
Result<Socket> relay_dial(const IpAddress& address, Port port, std::string_view room, bool receiver,
                          std::chrono::milliseconds wait, const std::atomic<bool>* stop);

struct RelayLimits {
    std::size_t connections = 1024, per_peer = 64, per_room = 48; // 16 flux + contrôle, des deux côtés, et 4 attentes.
    std::chrono::milliseconds hello{5000}, waiting{120000}, silent{600000};
};
struct RelayStats { std::uint64_t pairs = 0, bytes = 0, refused = 0; std::size_t open = 0; };

class Relay {
public:
    explicit Relay(RelayLimits limits = {});
    ~Relay();
    Relay(const Relay&) = delete;
    Relay& operator=(const Relay&) = delete;
    Result<Port> start(const IpAddress& address, Port port);
    void stop();
    RelayStats stats() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace plpt::transfer
