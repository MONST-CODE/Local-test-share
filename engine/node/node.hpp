#pragma once
// LDEVLINK237 — engine/node/node.hpp — le nœud local : une messagerie complète
// servie par UN ordinateur aux téléphones et ordinateurs du même réseau.
//
// Deux portes : http://127.0.0.1 pour la personne qui l'a installé, et HTTPS sur
// l'adresse du réseau local pour les autres. Jamais de clair sur le réseau.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include "../transfer/transfer.hpp"
#include "gateway.hpp"
#include "http.hpp"
#include "store.hpp"

namespace plpt::node {

struct NodeConfig {
    std::filesystem::path data;       // vide = mémoire seule (tests).
    std::filesystem::path downloads;  // fichiers reçus par l'envoi direct.
    IpAddress lan;                    // invalide = PLPT choisit l'interface privée.
    Port local_port{23700}, lan_port{23701}; // stables : l'appareil retrouve sa session.
    std::function<void(const std::filesystem::path&)> open_folder; // montre un dossier ; vide = bouton absent.
    std::filesystem::path web;        // développement : fichiers web lus sur le disque.
};

class Node {
public:
    explicit Node(NodeConfig config);
    ~Node();
    Node(const Node&) = delete;
    Node& operator=(const Node&) = delete;
    Result<void> start();
    void stop();
    Port local_port() const { return local_port_; }
    Port lan_port() const { return lan_port_; }
    const std::string& lan_note() const { return lan_note_; }
    std::string lan_origin() const;           // vide sans réseau local.
    std::string fingerprint() const { return identity_ ? identity_->fingerprint() : std::string(); }
    // Lien à usage unique ouvrant la session de la personne qui a installé le nœud.
    std::string owner_link();
    std::size_t connected() const;

private:
    struct Client;
    struct Share;
    struct Invite { std::chrono::steady_clock::time_point until; int left = 0; UserId user = 0; };
    struct Call { std::set<std::uint64_t> peers; MessageId message = 0; std::int64_t began = 0; };
    struct Incoming;
    struct Outgoing;

    void serve(Stream& stream, const IpAddress& peer, bool local);
    bool serve_api(Stream& stream, HttpReader& reader, const HttpHead& request, const IpAddress& peer, bool local);
    bool serve_file(Stream& stream, HttpReader& reader, const HttpHead& request);
    void serve_socket(Stream& stream, HttpReader& reader, const HttpHead& request, bool local);
    Json handle(Client& client, const Json& request);
    Json handle_owner(Client& client, const std::string& op, const Json& request);
    void changed();                                      // réveille tous les appareils ; verrou tenu.
    void push(const std::shared_ptr<Client>& client, const Json& event); // verrou tenu.
    void push_user(UserId user, const Json& event);      // verrou tenu.
    void push_online();                                  // verrou tenu.
    void leave_call(std::uint64_t client);               // verrou tenu.
    Json shares_json() const;                            // verrou tenu.
    Json call_json(ConversationId id) const;             // verrou tenu.
    bool throttled(const std::string& peer);

    NodeConfig config_;
    IpAddress lan_;
    std::string lan_note_;
    Port local_port_{}, lan_port_{};
    std::shared_ptr<TlsIdentity> identity_;
    mutable std::mutex mutex_;
    Store store_;
    std::uint64_t next_client_ = 1;
    std::map<std::uint64_t, std::shared_ptr<Client>> clients_;
    std::map<std::string, Invite> invites_;              // code normalisé -> droits.
    std::map<std::string, std::chrono::steady_clock::time_point> owner_links_;
    std::map<std::string, std::pair<std::uint64_t, std::chrono::steady_clock::time_point>> file_links_;
    std::map<std::string, std::deque<std::chrono::steady_clock::time_point>> attempts_;
    std::map<std::uint64_t, std::shared_ptr<std::atomic<bool>>> uploading_; // envoi en cours -> « laisse la place ».
    std::condition_variable upload_over_;
    std::map<ConversationId, Call> calls_;
    std::map<std::uint64_t, std::shared_ptr<Share>> shares_; // message de partage -> passerelle.
    std::unique_ptr<Incoming> incoming_;
    std::unique_ptr<Outgoing> outgoing_;
    HttpServer local_server_, lan_server_;
    std::atomic<bool> stopping_{false};
};

struct WebAsset { std::string_view path, type, body; };
std::span<const WebAsset> web_assets();

} // namespace plpt::node
