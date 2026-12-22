#pragma once
// LDEVLINK237 — engine/transfer/transfer.hpp — envoi de fichiers et de dossiers
// de machine à machine.
//
// Principe : le destinataire ouvre une réception et obtient un TICKET
// (« 192.168.1.20:41234#K7QF-2MXA-9TRD-4BCS »). L'expéditeur s'y connecte. Le code
// du ticket est le secret partagé d'une poignée de main TLS 1.3 PSK : sans lui,
// aucun octet applicatif n'est échangé, dans un sens comme dans l'autre.
//
// Vitesse : plusieurs connexions TLS se partagent les blocs manquants. Chacune
// lit et émet dans son propre fil ; côté réception, chacune étiquette et écrit à
// sa position. Le travail se répartit donc sur plusieurs cœurs, et une perte de
// paquet ne ralentit qu'un flux sur N.
//
// Fiabilité : TLS 1.3 authentifie chaque octet en transit. Le destinataire garde
// une étiquette GMAC de chaque bloc écrit. Un transfert coupé reprend aux blocs
// manquants ; les blocs déjà présents sont RELUS sur le disque et comparés des
// deux côtés avant d'être crus.
//
// Sécurité : le destinataire voit la liste et accepte avant le premier octet, les
// noms passent par safe_path, rien n'est écrasé, rien n'est exécuté.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "../core/result.hpp"
#include "../platform/socket.hpp"

namespace plpt::transfer {

inline constexpr std::size_t kMaxFiles = 10000;
inline constexpr std::uint32_t kMaxBlocks = 200000;
inline constexpr std::uint32_t kMinBlockBytes = 64 * 1024;
inline constexpr std::uint32_t kMaxBlockBytes = 16 * 1024 * 1024;
inline constexpr unsigned kMaxStreams = 16;

struct Ticket {
    IpAddress address;
    Port port{};
    std::string code; // forme canonique « XXXX-XXXX-XXXX-XXXX ».
    bool relayed = false; // « relais:adresse:port#CODE » : l'adresse est celle du relais.
    std::string text() const;
    static Result<Ticket> parse(std::string_view text);
};

struct FileEntry {
    std::string path;          // relatif, séparateur « / ».
    std::uint64_t size = 0;
    std::uint64_t stamp = 0;   // date de modification opaque : identité de reprise.
};

struct Offer {
    std::string sender;        // nom affiché, non vérifié : le ticket fait foi.
    std::uint32_t block_bytes = 0;
    std::vector<FileEntry> files;
    std::uint64_t total_bytes() const;
};

struct Progress {
    std::uint64_t total_bytes = 0;
    std::uint64_t done_bytes = 0;    // présent chez le destinataire, reprise comprise.
    std::uint64_t moved_bytes = 0;   // réellement transmis pendant cet essai.
    double seconds = 0;              // durée de la phase de transmission.
    double bytes_per_second() const { return seconds > 0 ? static_cast<double>(moved_bytes) / seconds : 0; }
};

struct SendOptions {
    std::string sender_name = "LDEVLINK237";
    unsigned streams = 4;
    bool economy = false;                  // petits blocs, un seul flux : réseau mobile.
    std::uint64_t bytes_per_second = 0;    // 0 = sans limite.
    std::chrono::milliseconds stall{30000};
    std::chrono::milliseconds answer_wait{300000}; // temps laissé à l'humain d'en face.
    unsigned attempts = 5;                 // reprises automatiques après coupure.
};

struct SendReport {
    Progress progress;
    std::uint64_t resumed_bytes = 0; // déjà présents avant l'envoi.
    unsigned attempts = 0;
};

class Sender {
public:
    explicit Sender(SendOptions options) : options_(std::move(options)) {}
    // Bloquant. Relance seul après une coupure, jamais après un refus.
    Result<SendReport> send(const Ticket& ticket, const std::vector<std::filesystem::path>& sources);
    void cancel() { cancelled_ = true; }
    Progress progress() const;
private:
    struct Plan;
    Result<SendReport> attempt(const Ticket& ticket, Plan& plan, const std::string& transfer_id);
    SendOptions options_;
    std::atomic<bool> cancelled_{false};
    std::atomic<std::uint64_t> total_{0}, done_{0}, moved_{0};
    std::atomic<std::int64_t> started_us_{0};
};

struct ReceiverConfig {
    std::filesystem::path folder;
    IpAddress bind{};           // invalide = interface LAN privée choisie par PLPT.
    Port port{};                // 0 = éphémère.
    // Port non nul : on n'écoute pas, on attend ses correspondants sur ce relais.
    IpAddress relay{};
    Port relay_port{};
    bool keep_open = false;     // vrai : le même ticket reçoit plusieurs envois.
    std::uint64_t max_bytes = 0;// 0 = limité par l'espace libre seulement.
    std::chrono::milliseconds stall{30000};
    // Appelé hors verrou, une seule fois par envoi. Absent = tout refuser.
    std::function<bool(const Offer&)> accept;
};

struct ReceivedFile { std::string offered; std::filesystem::path path; std::uint64_t size = 0; };

struct ReceiverStatus {
    bool finished = false;      // un envoi complet a été vérifié et rangé.
    std::vector<ReceivedFile> files;
    Progress progress;
    std::string last_error;     // dernière coupure ou dernier refus, affichable.
    unsigned refused_handshakes = 0;
};

class Receiver {
public:
    explicit Receiver(ReceiverConfig config);
    ~Receiver();
    Receiver(const Receiver&) = delete;
    Receiver& operator=(const Receiver&) = delete;
    Result<Ticket> start();
    void stop();
    bool wait_finished(std::chrono::milliseconds timeout);
    ReceiverStatus status() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace plpt::transfer
