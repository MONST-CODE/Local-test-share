#pragma once
// LDEVLINK237 — engine/node/http.hpp — couche web du nœud local.
//
// Un fil par connexion : le code se lit de haut en bas et l'objet TLS n'est
// jamais partagé entre deux fils. Tout est borné : taille des en-têtes, durée,
// nombre de connexions au total et par adresse.
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../core/result.hpp"
#include "../platform/socket.hpp"

namespace plpt::node {

// Certificat local auto-signé (ECDSA P-256), créé une fois puis conservé : son
// empreinte reste la même et peut être comparée à l'écran.
class TlsIdentity {
public:
    static Result<std::shared_ptr<TlsIdentity>> load_or_create(const std::filesystem::path& folder, const std::vector<std::string>& addresses);
    ~TlsIdentity();
    TlsIdentity(const TlsIdentity&) = delete;
    TlsIdentity& operator=(const TlsIdentity&) = delete;
    const std::string& fingerprint() const { return fingerprint_; } // SHA-256 hexadécimal.
    void* context() const { return context_; }
private:
    TlsIdentity() = default;
    void* context_ = nullptr;
    std::string fingerprint_;
};

// Flux bidirectionnel, en clair (boucle locale seulement) ou TLS 1.3.
class Stream {
public:
    explicit Stream(Socket socket) : socket_(std::move(socket)) {}
    ~Stream();
    Stream(const Stream&) = delete;
    Stream& operator=(const Stream&) = delete;
    Result<void> handshake(const TlsIdentity& identity, std::chrono::milliseconds timeout);
    // Un essai : octets, 0 = fin propre, WouldBlock = rien pour l'instant.
    Result<std::size_t> try_read(std::span<std::uint8_t> out);
    Result<std::size_t> try_write(std::span<const std::uint8_t> data);
    Result<std::size_t> read(std::span<std::uint8_t> out, std::chrono::milliseconds timeout);
    Result<void> write(std::span<const std::uint8_t> data, std::chrono::milliseconds stall);
    Result<void> write(std::string_view text, std::chrono::milliseconds stall);
    bool encrypted() const { return ssl_ != nullptr; }
    bool pending() const; // octets déjà déchiffrés, invisibles pour poll().
    NativeSocket native() const { return socket_.native(); }
    void set_stop(const std::atomic<bool>* stop) { stop_ = stop; }
    // Raccroche poliment : fermer un socket dont il reste des octets à lire envoie
    // un RST, et le client perd la réponse qu'on vient de lui écrire.
    void finish();
private:
    Result<void> wait(bool write, std::chrono::steady_clock::time_point deadline);
    Socket socket_;
    void* ssl_ = nullptr;
    bool want_write_ = false;
    const std::atomic<bool>* stop_ = nullptr;
};

struct HttpHead {
    std::string start;   // première ligne brute.
    std::string method, target, path, query; // requêtes ; path non décodé.
    int status = 0;      // réponses.
    std::vector<std::pair<std::string, std::string>> headers; // noms en minuscules.
    std::string_view header(std::string_view name) const;
    std::size_t count(std::string_view name) const;
    bool has_token(std::string_view name, std::string_view token) const; // « Connection: keep-alive, Upgrade »
    void remove(std::string_view name);
    void set(std::string name, std::string value);
};

// Lecture tamponnée d'un flux HTTP.
class HttpReader {
public:
    explicit HttpReader(Stream& stream) : stream_(stream) {}
    // `response` : ligne de statut au lieu d'une ligne de requête.
    // Rend nullopt si la connexion se ferme proprement avant une requête.
    Result<std::optional<HttpHead>> head(bool response, std::chrono::milliseconds timeout);
    Result<std::size_t> read(std::span<std::uint8_t> out, std::chrono::milliseconds timeout);
    Result<std::string> line(std::size_t max, std::chrono::milliseconds timeout);
    std::string take_buffered() { return std::exchange(buffer_, {}); }
    bool buffered() const { return !buffer_.empty(); }
private:
    Result<bool> fill(std::chrono::milliseconds timeout);
    Stream& stream_;
    std::string buffer_;
};

// Longueur annoncée d'un corps ; erreur si ambiguë (attaque par désynchronisation).
Result<std::uint64_t> content_length(const HttpHead& head);
std::string query_value(std::string_view query, std::string_view key);

std::string http_response(int status, std::string_view type, std::string_view body, std::string_view extra = {}, bool keep_alive = true);

// Serveur : un fil d'acceptation, un fil par connexion.
class HttpServer {
public:
    using Handler = std::function<void(Stream&, const IpAddress& peer)>;
    HttpServer() = default;
    ~HttpServer() { stop(); }
    HttpServer(const HttpServer&) = delete;
    HttpServer& operator=(const HttpServer&) = delete;
    // identity nul = clair, accepté uniquement sur la boucle locale.
    Result<Port> start(const IpAddress& address, Port port, std::shared_ptr<TlsIdentity> identity, Handler handler);
    void stop();
    const std::atomic<bool>& stopping() const { return stop_; }
private:
    struct Client { std::jthread thread; std::shared_ptr<std::atomic<bool>> over; std::string peer; };
    void loop();
    Socket listener_;
    std::shared_ptr<TlsIdentity> identity_;
    Handler handler_;
    std::atomic<bool> stop_{false};
    std::deque<Client> clients_; // fil d'acceptation seulement, puis stop().
    std::jthread acceptor_;
};

// WebSocket (RFC 6455), côté serveur.
Result<std::string> websocket_accept(std::string_view key);
struct WsFrame { std::uint8_t opcode = 0; std::string payload; };
class WebSocket {
public:
    WebSocket(Stream& stream, std::string buffered) : stream_(stream), buffer_(std::move(buffered)) {}
    // Avance la lecture sans bloquer ; rend un message complet s'il y en a un.
    Result<std::optional<WsFrame>> poll(std::size_t max_bytes);
    Result<void> send(std::uint8_t opcode, std::string_view payload);
    bool ready() const { return !buffer_.empty() || stream_.pending(); }
private:
    Result<std::optional<WsFrame>> parse(std::size_t max_bytes);
    Stream& stream_;
    std::string buffer_, message_;
    std::uint8_t opcode_ = 0;
};

} // namespace plpt::node
