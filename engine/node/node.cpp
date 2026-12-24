// DEVSKY — engine/node/node.cpp
#include "node.hpp"

#include <algorithm>
#include <charconv>
#include <condition_variable>
#include <fstream>

#include "../browser/cdp_json.hpp"
#include "../core/digest.hpp"
#include "../core/product.hpp"
#include "../core/random.hpp"
#include "../core/secrets.hpp"
#include "../core/text.hpp"
#include "../transfer/random_file.hpp"
#include "../transfer/relay.hpp"
#include "../transfer/safe_path.hpp"
#include "local_services.hpp"

namespace plpt::node {
namespace fs = std::filesystem;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
namespace {

constexpr std::size_t kMaxMessage = 64 * 1024;       // un message WebSocket.
constexpr std::size_t kMaxQueue = 2000;              // appareil trop lent : reconnecté, puis resynchronisé.
constexpr std::uint64_t kMaxUploadPart = 8 * 1024 * 1024;
constexpr std::size_t kMaxCall = 8;                  // maillage direct entre navigateurs.
constexpr auto kPing = 25s;
constexpr std::string_view kNoNetwork = "Aucun réseau pour l'instant : l'application marche sur cet ordinateur seulement. Les autres pourront se connecter dès le retour du Wi-Fi.";

std::int64_t wall_ms() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count(); }
Json error_json(std::string_view text) { return Json::map({{"err", text}}); }
Json error_json(const Error& error) { return error_json(error.message); }
template <typename T> Json outcome(const Result<T>& r) { if (!r) return error_json(r.error()); return Json::map({{"ok", true}}); }

std::string secret() {
    std::array<std::uint8_t, 32> raw{};
    return SecureRandom{}.fill(raw) ? to_hex(raw) : std::string();
}

// La page n'exécute que ses propres fichiers et ne parle qu'à ce nœud.
constexpr std::string_view kPagePolicy =
    "Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self' blob: data:; media-src 'self' blob:; "
    "connect-src 'self'; manifest-src 'self'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'\r\n"
    "Permissions-Policy: camera=(self), microphone=(self), display-capture=(self), geolocation=(), payment=(), usb=()\r\n"
    "Cross-Origin-Opener-Policy: same-origin\r\nCache-Control: no-cache\r\n";
constexpr std::string_view kNoStore = "Cache-Control: no-store\r\n";

// « Chrome sur Android » : de quoi reconnaître son appareil dans la liste, pas plus.
std::string device_name(std::string_view agent) {
    const auto has = [&](std::string_view s) { return agent.find(s) != std::string_view::npos; };
    const char* system = has("Android") ? "Android" : has("iPhone") ? "iPhone" : has("iPad") ? "iPad" : has("Windows") ? "Windows" : has("Mac OS") ? "Mac" : has("Linux") ? "Linux" : "";
    const char* program = has("DEVSKY") ? "Application" : has("Edg") ? "Edge" : has("OPR/") ? "Opera" : has("SamsungBrowser") ? "Samsung Internet" : has("Firefox") || has("FxiOS") ? "Firefox"
        : has("Chrome") || has("CriOS") ? "Chrome" : has("Safari") ? "Safari" : "";
    if (*program == 0) return *system == 0 ? std::string() : std::string(system);
    return *system == 0 ? std::string(program) : std::string(program) + " sur " + system;
}

bool one_of(std::string_view v, std::initializer_list<std::string_view> all) { return std::find(all.begin(), all.end(), v) != all.end(); }

} // namespace

struct Node::Client {
    std::uint64_t id = 0;
    UserId user = 0;
    bool local = false;
    std::string device;            // empreinte de son jeton : une déconnexion à distance le coupe.
    WakeupSignal wake;
    std::deque<std::string> out;   // protégé par Node::mutex_.
    bool dirty = false, closing = false;
    std::uint64_t rev = 0;
    double budget = 60;            // requêtes disponibles ; se recharge avec le temps.
    Clock::time_point refill = Clock::now();
};

struct Node::Share {
    std::shared_ptr<Gateway> gateway;
    ConversationId conversation = 0;
    std::string name;
};

struct Node::Incoming {
    std::unique_ptr<transfer::Receiver> receiver;
    std::string ticket;
    std::mutex mutex;
    std::condition_variable answered;
    std::optional<transfer::Offer> offer;
    std::optional<bool> answer;
    bool closing = false;
};
struct Node::Outgoing {
    std::unique_ptr<transfer::Sender> sender;
    std::mutex mutex;
    bool over = false;
    std::string error;
    std::uint64_t resumed = 0;
    std::jthread thread;
    ~Outgoing() { if (sender) sender->cancel(); }
};

Node::Node(NodeConfig config) : config_(std::move(config)), store_(wall_ms) {}
Node::~Node() { stop(); }

Result<void> Node::start() {
    start_note_ = apply_restore(config_.data, wall_ms());
    if (auto opened = store_.open(config_.data); !opened) return opened;
    // Un partage ou un appel ne survit pas à l'arrêt : l'historique doit le dire.
    for (const char* kind : {"share", "call"}) for (const MessageId id : store_.live(kind)) {
        Json meta = store_.message(id)->meta;
        (void)store_.set_meta(id, meta.set("on", false));
    }
    janitor_ = std::jthread([this](std::stop_token stop) {
        while (!stop.stop_requested()) {
            {
                std::lock_guard lock(mutex_);
                if (const auto due = store_.next_expiry(); due != 0 && due <= wall_ms() && store_.expire_messages() != 0) changed();
            }
            for (int i = 0; i < 5 && !stop.stop_requested(); ++i) std::this_thread::sleep_for(100ms);
        }
    });
    if (config_.find_lan) lan_ = config_.find_lan();
    else if (auto resolved = resolve_bind_address(config_.lan, IpFamily::Ipv4)) { lan_ = resolved.value().address; lan_note_ = resolved.value().note; }
    if (auto reach = transfer::check_reach(lan_); lan_.valid() && !lan_.is_any() && !reach) return reach;
    const bool lan = lan_.valid() && !lan_.is_any() && (!lan_.is_loopback() || config_.lan.valid() || config_.find_lan);

    const auto listen = [&](HttpServer& server, const IpAddress& address, Port wanted, std::shared_ptr<TlsIdentity> identity, bool local) {
        const auto handler = [this, local](Stream& stream, const IpAddress& peer) { serve(stream, peer, local); };
        auto bound = server.start(address, wanted, identity, handler);
        if (!bound && wanted.value != 0) bound = server.start(address, Port{0}, identity, handler); // port déjà pris.
        return bound;
    };
    // Créée même sans réseau : elle servira dès qu'un Wi-Fi apparaît.
    auto identity = TlsIdentity::load_or_create(config_.data, lan ? std::vector<std::string>{lan_.text} : std::vector<std::string>{});
    if (identity) identity_ = std::move(identity).value();
    else if (lan) return Result<void>::failure(identity.error());
    if (lan) {
        auto bound = listen(lan_server_, lan_, config_.lan_port, identity_, false);
        if (bound) {
            std::lock_guard lock(mutex_);
            lan_port_ = bound.value();
        } else if (config_.lan.valid()) {
            return Result<void>::failure(bound.error());
        } else {
            // Wi-Fi coupé : la carte garde une adresse inutilisable. L'ordinateur, lui, marche.
            lan_note_ = kNoNetwork;
        }
    } else lan_note_ = kNoNetwork;
    auto bound = listen(local_server_, IpAddress::loopback(IpFamily::Ipv4), config_.local_port, nullptr, true);
    if (!bound) return Result<void>::failure(bound.error());
    if (!config_.data.empty()) {
        std::ifstream in(config_.data / "sauvegarde.json", std::ios::binary);
        if (const auto kept = Json::parse(std::string(std::istreambuf_iterator<char>(in), {}))) {
            saving_.place = transfer::path_from_utf8((*kept)["place"].text());
            saving_.at = (*kept)["at"].integer();
        }
    }
    {
        std::lock_guard lock(mutex_);
        local_port_ = bound.value();
    }
    if (identity_ && (config_.find_lan || !config_.lan.valid())) watcher_ = std::jthread([this] { watch(); });
    if (!config_.data.empty()) saver_ = std::jthread([this] { save_loop(); });
    return Result<void>::success();
}

// --- réseau qui change ----------------------------------------------------------

void Node::watch() {
    IpAddress seen;      // dernière lecture différente de l'adresse en service.
    int times = 0;
    for (;;) {
        IpAddress now;
        {
            std::unique_lock lock(mutex_);
            wake_.wait_for(lock, config_.watch_every, [&] { return stopping_.load(); });
            if (stopping_) return;
            if (lan_port_.value != 0) now = lan_;
        }
        const IpAddress current = now;
        IpAddress next;
        if (config_.find_lan) next = config_.find_lan();
        else {
            const auto all = enumerate_network_interfaces();
            if (!all) continue;
            // On garde l'adresse en service tant qu'elle existe : brancher un câble ou un
            // VPN ne doit pas casser les liens déjà donnés.
            for (const auto& i : all.value()) if (i.is_up && current.valid() && i.address == current.text) next = current;
            if (!next.valid()) if (auto found = resolve_bind_address({}, IpFamily::Ipv4); found && !found.value().loopback_only) next = found.value().address;
        }
        if (next.valid() && !config_.find_lan && !transfer::check_reach(next)) next = {};
        if (next.valid() == current.valid() && next.text == current.text) { times = 0; continue; }
        times = next.valid() == seen.valid() && next.text == seen.text ? times + 1 : 1;
        seen = next;
        // Une coupure d'une seconde n'est pas un départ : deux lectures identiques.
        if (current.valid() && times < 2) continue;
        times = 0;
        move_to(next);
    }
}

void Node::move_to(const IpAddress& address) {
    std::vector<std::shared_ptr<Share>> shares;
    std::string old;
    Port wanted;
    {
        std::lock_guard lock(mutex_);
        old = lan_.text;
        wanted = lan_port_.value != 0 ? lan_port_ : config_.lan_port;
        lan_port_ = Port{0};
        if (address.valid()) lan_ = address;
        for (const auto& [id, share] : shares_) shares.push_back(share);
        for (auto& [id, client] : clients_) if (!client->local) { client->closing = true; client->wake.notify(); }
    }
    // Hors verrou : les connexions qui se terminent en ont besoin.
    lan_server_.stop();
    bool open = false;
    if (address.valid()) {
        const auto handler = [this](Stream& stream, const IpAddress& peer) { serve(stream, peer, false); };
        auto bound = lan_server_.start(address, wanted, identity_, handler);
        if (!bound && wanted.value != 0) bound = lan_server_.start(address, Port{0}, identity_, handler);
        if (bound) { std::lock_guard lock(mutex_); lan_port_ = bound.value(); open = true; }
    }
    for (const auto& share : shares) (void)share->gateway->move(open ? address : IpAddress{});
    if (!open || old != address.text) drop_incoming(); // son ticket contient l'ancienne adresse.
    std::lock_guard lock(mutex_);
    lan_note_ = open ? std::string() : std::string(kNoNetwork);
    const UserId owner = store_.owner();
    const Json event = Json::map({{"t", "net"}, {"lan", lan_url()}, {"moved", open && !old.empty() && old != address.text && old != "127.0.0.1"}});
    for (auto& [id, client] : clients_) if (client->local && client->user == owner) push(client, event);
}

void Node::drop_incoming() {
    std::unique_ptr<Incoming> old;
    { std::lock_guard lock(mutex_); old = std::move(incoming_); }
    if (!old) return;
    { std::lock_guard wait(old->mutex); old->closing = true; }
    old->answered.notify_all();
    old->receiver->stop();
}

// --- sauvegardes -------------------------------------------------------------------

void Node::keep_backup_settings() {
    const std::string text = Json::map({{"place", transfer::path_to_utf8(saving_.place)}, {"at", saving_.at}}).dump();
    std::ofstream(config_.data / "sauvegarde.json", std::ios::binary | std::ios::trunc) << text;
}

Json Node::backup_json() const {
    return Json::map({{"place", transfer::path_to_utf8(saving_.place)}, {"at", saving_.at}, {"running", saving_.running || saving_.wanted}, {"done", saved_bytes_.load()}, {"error", saving_.error}});
}

void Node::save_loop() {
    std::unique_lock lock(mutex_);
    while (!stopping_) {
        wake_.wait_for(lock, 1min, [&] { return stopping_.load() || saving_.wanted; });
        if (stopping_) return;
        (void)store_.expire(); // au plus une minute après leur fin, et jamais dans une sauvegarde.
        const bool asked = saving_.wanted;
        if (saving_.place.empty() || (!asked && wall_ms() - saving_.at < 24LL * 3600 * 1000)) { saving_.wanted = false; continue; }
        const fs::path place = saving_.place;
        saving_.running = true;
        saving_.wanted = false;
        saved_bytes_ = 0;
        const auto what = store_.snapshot();
        lock.unlock();
        std::error_code ec;
        const bool there = fs::is_directory(place, ec);
        auto done = !there ? Result<BackupDone>::failure({ErrorCode::NotFound, "Ce dossier est introuvable. Branche le disque, puis réessaie.", "sauvegarde"})
                           : write_backup(config_.data, what, backup_home(place), stopping_, saved_bytes_);
        lock.lock();
        saving_.running = false;
        if (stopping_) return;
        if (saving_.place != place) continue; // choix changé pendant la copie.
        if (done) { saving_.at = wall_ms(); saving_.error.clear(); keep_backup_settings(); }
        else if (asked || there) saving_.error = done.error().message; // une clé débranchée n'est pas une panne.
        push_user(store_.owner(), Json::map({{"t", "saved"}, {"ok", static_cast<bool>(done)}, {"asked", asked}}));
    }
}

void Node::stop() {
    if (stopping_.exchange(true)) return;
    { std::lock_guard lock(mutex_); } // personne ne s'endort entre le test et le réveil.
    wake_.notify_all();
    if (watcher_.joinable()) watcher_.join();
    if (saver_.joinable()) saver_.join();
    if (janitor_.joinable()) { janitor_.request_stop(); janitor_.join(); }
    std::map<std::uint64_t, std::shared_ptr<Share>> shares;
    std::unique_ptr<Incoming> incoming;
    std::unique_ptr<Outgoing> outgoing;
    {
        std::lock_guard lock(mutex_);
        for (const auto& [id, share] : shares_) if (const Message* m = store_.message(id)) { Json meta = m->meta; (void)store_.set_meta(id, meta.set("on", false)); }
        shares.swap(shares_);
        incoming = std::move(incoming_);
        outgoing = std::move(outgoing_);
        for (auto& [id, client] : clients_) { client->closing = true; client->wake.notify(); }
    }
    if (incoming) { { std::lock_guard lock(incoming->mutex); incoming->closing = true; } incoming->answered.notify_all(); incoming->receiver->stop(); }
    outgoing.reset();
    for (auto& [id, share] : shares) share->gateway->stop();
    lan_server_.stop();
    local_server_.stop();
}

std::string Node::lan_origin() const { std::lock_guard lock(mutex_); return lan_url(); }
std::string Node::lan_url() const { return lan_port_.value == 0 ? std::string() : "https://" + lan_.display(lan_port_); }
std::string Node::owner_link() {
    const std::string once = secret();
    if (once.empty()) return {};
    std::lock_guard lock(mutex_);
    owner_links_[once] = Clock::now() + 5min;
    return "http://127.0.0.1:" + std::to_string(local_port_.value) + "/#o=" + once;
}
std::size_t Node::connected() const { std::lock_guard lock(mutex_); return clients_.size(); }

// --- diffusion -----------------------------------------------------------------

void Node::push(const std::shared_ptr<Client>& client, const Json& event) {
    if (client->out.size() >= kMaxQueue) client->closing = true; else client->out.push_back(event.dump());
    client->wake.notify();
}
void Node::push_user(UserId user, const Json& event) { for (auto& [id, client] : clients_) if (client->user == user) push(client, event); }
void Node::changed() { for (auto& [id, client] : clients_) { client->dirty = true; client->wake.notify(); } }
void Node::push_online() {
    // Règle réciproque : qui cache sa présence ne voit pas non plus celle des autres.
    std::set<UserId> users;
    for (const auto& [id, client] : clients_) if (!store_.user(client->user)->hidden) users.insert(client->user);
    Json ids = Json::list();
    for (const UserId id : users) ids.push(id);
    const Json event = Json::map({{"t", "online"}, {"ids", ids}}), nobody = Json::map({{"t", "online"}, {"ids", Json::list()}});
    for (auto& [id, client] : clients_) push(client, store_.user(client->user)->hidden ? nobody : event);
}

// Au plus 12 essais de code par minute et par adresse. Le code a 80 bits : la
// limite protège surtout le journal et le processeur.
bool Node::throttled(const std::string& peer) {
    std::lock_guard lock(mutex_);
    const auto now = Clock::now();
    if (attempts_.size() > 4096) attempts_.clear();
    auto& list = attempts_[peer];
    while (!list.empty() && list.front() < now - 1min) list.pop_front();
    if (list.size() >= 12) return true;
    list.push_back(now);
    return false;
}

// --- HTTP ------------------------------------------------------------------------

void Node::serve(Stream& stream, const IpAddress& peer, bool local) {
    HttpReader reader(stream);
    std::set<std::string, std::less<>> hosts;
    {
        std::lock_guard lock(mutex_);
        const std::string port = std::to_string((local ? local_port_ : lan_port_).value);
        if (local) { hosts.insert("127.0.0.1:" + port); hosts.insert("localhost:" + port); } else hosts.insert(lan_.display(lan_port_));
    }
    for (;;) {
        auto got = reader.head(false, 60s);
        if (!got || !got.value()) {
            if (!got && one_of(to_string(got.error().code), {"ProtocolViolation", "TooLarge"})) (void)stream.write(http_response(400, "text/plain", "requete invalide", {}, false), 5s);
            return;
        }
        const HttpHead& request = *got.value();
        const auto reply = [&](int status, std::string_view type, std::string_view body, std::string_view extra = kNoStore, bool keep = true) {
            return static_cast<bool>(stream.write(http_response(status, type, body, extra, keep), 20s)) && keep;
        };
        if (hosts.count(request.header("host")) == 0) { reply(421, "text/plain", "hote inconnu", kNoStore, false); return; }
        // Toute écriture et tout WebSocket doivent venir de notre propre page.
        const std::string own = (stream.encrypted() ? "https://" : "http://") + std::string(request.header("host"));
        const std::string_view origin = request.header("origin");
        if ((!origin.empty() && origin != own) || (request.path == "/ws" && origin != own)) { reply(403, "text/plain", "origine refusee", kNoStore, false); return; }

        if (request.path == "/ws") { serve_socket(stream, reader, request, local); return; }
        if (request.path.starts_with("/api/file/")) { if (!serve_file(stream, reader, request)) return; continue; }
        if (request.path.starts_with("/api/")) { if (!serve_api(stream, reader, request, peer, local)) return; continue; }
        if (request.method != "GET" && request.method != "HEAD") { reply(405, "text/plain", "methode refusee", kNoStore, false); return; }
        const std::string_view path = request.path == "/" ? std::string_view("/index.html") : std::string_view(request.path);
        const WebAsset* asset = nullptr;
        for (const auto& a : web_assets()) if (a.path == path) asset = &a;
        if (asset == nullptr) { if (!reply(404, "text/plain; charset=utf-8", "Introuvable")) return; continue; }
        std::string body(asset->body);
        if (!config_.web.empty()) {
            std::ifstream in(config_.web / std::string(path.substr(1)), std::ios::binary);
            if (in) body.assign(std::istreambuf_iterator<char>(in), {});
        }
        auto hash = digest(DigestAlgorithm::Sha256, std::span(reinterpret_cast<const std::uint8_t*>(body.data()), body.size()));
        const std::string tag = "\"" + (hash ? to_hex(hash.value()).substr(0, 24) : std::string("0")) + "\"";
        const std::string extra = std::string(kPagePolicy) + "ETag: " + tag + "\r\n";
        if (request.header("if-none-match") == tag) { if (!reply(304, {}, {}, extra)) return; continue; }
        if (request.method == "HEAD") body.clear();
        if (!reply(200, asset->type, body, extra)) return;
    }
}

bool Node::serve_api(Stream& stream, HttpReader& reader, const HttpHead& request, const IpAddress& peer, bool local) {
    const auto reply = [&](int status, const Json& body, bool keep = true) {
        return static_cast<bool>(stream.write(http_response(status, "application/json", body.dump(), kNoStore, keep), 20s)) && keep;
    };
    const auto length = content_length(request);
    if (request.method != "POST" || !length || length.value() > 4096) return reply(400, error_json("Demande invalide."), false);
    std::string body(static_cast<std::size_t>(length.value()), '\0');
    for (std::size_t at = 0; at < body.size();) {
        auto part = reader.read(std::span(reinterpret_cast<std::uint8_t*>(body.data()) + at, body.size() - at), 15s);
        if (!part || part.value() == 0) return false;
        at += part.value();
    }
    const auto json = Json::parse(body);
    if (!json || !json->is_map()) return reply(400, error_json("Demande invalide."));

    if (request.path == "/api/claim" && local) { // la personne qui a lancé le programme.
        std::lock_guard lock(mutex_);
        const auto link = owner_links_.find(std::string((*json)["once"].text()));
        if (link == owner_links_.end() || link->second < Clock::now()) return reply(403, error_json("Ce lien a expiré. Relance DEVSKY pour en obtenir un nouveau."));
        UserId owner = store_.owner();
        if (owner == 0) {
            if ((*json)["name"].text().empty()) return reply(200, Json::map({{"need", "name"}}));
            auto made = store_.add_user((*json)["name"].text(), true);
            if (!made) return reply(409, error_json(made.error()));
            owner = made.value();
        }
        auto token = store_.issue_token(owner, device_name(request.header("user-agent")));
        if (!token) return reply(409, error_json(token.error()));
        owner_links_.erase(link);
        return reply(200, Json::map({{"token", token.value()}}));
    }
    if (request.path == "/api/join") {
        if (throttled(peer.text)) return reply(429, error_json("Trop d'essais. Attends une minute."));
        auto code = decode_invite_code((*json)["code"].text());
        if (!code) return reply(403, error_json("Ce code n'est pas complet ou contient une erreur."));
        std::lock_guard lock(mutex_);
        const auto invite = invites_.find(format_invite_code(code.value()));
        if (invite == invites_.end() || invite->second.until < Clock::now() || invite->second.left <= 0)
            return reply(403, error_json("Cette invitation n'est plus valable. Demande-en une nouvelle."));
        UserId user = invite->second.user;
        if (user == 0) {
            if ((*json)["name"].text().empty()) return reply(200, Json::map({{"need", "name"}}));
            auto made = store_.add_user((*json)["name"].text(), false);
            if (!made) return reply(409, error_json(made.error()));
            user = made.value();
            if (const UserId owner = store_.owner(); owner != 0) (void)store_.direct(owner, user); // jamais un écran vide.
        }
        auto token = store_.issue_token(user, device_name(request.header("user-agent")));
        if (!token) return reply(409, error_json(token.error()));
        if (--invite->second.left == 0) invites_.erase(invite);
        changed();
        return reply(200, Json::map({{"token", token.value()}}));
    }
    return reply(404, error_json("Introuvable."));
}

// GET  /api/file/<id>            contenu (Range accepté)
// GET  /api/file/<id>/state      octets déjà reçus, pour reprendre
// PUT  /api/file/<id>?at=<n>     suite du fichier à partir de l'octet n
bool Node::serve_file(Stream& stream, HttpReader& reader, const HttpHead& request) {
    const auto reply = [&](int status, const Json& body, bool keep = true) {
        return static_cast<bool>(stream.write(http_response(status, "application/json", body.dump(), kNoStore, keep), 20s)) && keep;
    };
    const auto length = content_length(request);
    if (!length) return reply(400, error_json("Demande invalide."), false);
    const bool had_body = length.value() != 0;
    std::uint64_t id = 0;
    const char* begin = request.path.data() + 10;
    const char* end = request.path.data() + request.path.size();
    const auto [stop, bad] = std::from_chars(begin, end, id);
    const std::string_view tail(stop, static_cast<std::size_t>(end - stop));
    if (bad != std::errc{} || (!tail.empty() && tail != "/state")) return reply(404, error_json("Introuvable."), !had_body);

    std::unique_lock lock(mutex_);
    const std::string_view bearer = request.header("authorization");
    UserId user = bearer.starts_with("Bearer ") ? store_.user_of_token(bearer.substr(7)) : 0;
    const Attachment* found = store_.file(id);
    bool by_link = false;
    if (user == 0 && request.method == "GET") {
        const auto link = file_links_.find(query_value(request.query, "k"));
        by_link = link != file_links_.end() && link->second.first == id && link->second.second > Clock::now();
    }
    if (user == 0 && !by_link) return reply(401, error_json("Session expirée."), !had_body);
    if (found == nullptr) return reply(404, error_json("Introuvable."), !had_body);
    const Attachment file = *found;
    const fs::path path = store_.file_path(id);
    const std::optional<FileKey> key = store_.file_key(id); // octets chiffrés sur le disque.
    std::error_code ec;

    if (request.method == "PUT" || tail == "/state") {
        if (file.owner != user) return reply(404, error_json("Introuvable."), !had_body);
        std::uint64_t have = fs::file_size(path, ec);
        if (ec) have = 0;
        if (tail == "/state") return reply(200, Json::map({{"have", have}, {"done", file.complete}}));
        // Un réseau mobile meurt sans prévenir : l'ancien envoi attendrait encore. Le
        // nouveau vient du même appareil, donc l'ancien lui laisse la place.
        if (const auto old = uploading_.find(id); old != uploading_.end()) {
            *old->second = true;
            if (!upload_over_.wait_for(lock, 5s, [&] { return uploading_.count(id) == 0; })) return reply(409, error_json("Envoi déjà en cours."), false);
            have = fs::file_size(path, ec);
            if (ec) have = 0;
            const Attachment* now = store_.file(id);
            if (now == nullptr || now->complete) return reply(409, Json::map({{"have", have}, {"done", now != nullptr}}), false);
        }
        std::uint64_t at = 0;
        const std::string text = query_value(request.query, "at");
        const auto parsed = std::from_chars(text.data(), text.data() + text.size(), at);
        if (parsed.ec != std::errc{} || length.value() == 0 || length.value() > kMaxUploadPart || at > file.size || length.value() > file.size - at) return reply(400, error_json("Morceau invalide."), false);
        if (file.complete || at != have) return reply(409, Json::map({{"have", have}, {"done", file.complete}}), false);
        const auto leave = std::make_shared<std::atomic<bool>>(false);
        uploading_[id] = leave;
        lock.unlock();
        bool good = false;
        {
            auto out = transfer::RandomFile::open_write(path);
            std::vector<std::uint8_t> chunk(256 * 1024);
            std::uint64_t left = length.value();
            auto heard = Clock::now();
            while (out && left != 0 && !*leave) {
                auto got = reader.read(std::span(chunk).first(static_cast<std::size_t>(std::min<std::uint64_t>(chunk.size(), left))), 250ms);
                if (!got && got.error().code == ErrorCode::TimedOut && Clock::now() - heard < 60s) continue;
                heard = Clock::now();
                if (!got || got.value() == 0 || (key && !Vault::crypt(*key, at, std::span(chunk).first(got.value())))
                    || !out.value().write_at(at, std::span<const std::uint8_t>(chunk).first(got.value()))) break;
                at += got.value();
                left -= got.value();
            }
            good = left == 0; // sinon : ce qui est arrivé reste, l'appareil reprendra là.
            if (good && at == file.size) good = static_cast<bool>(out.value().flush());
        }
        lock.lock();
        uploading_.erase(id);
        upload_over_.notify_all();
        if (!good) return false;
        if (at == file.size) if (auto done = store_.complete_file(user, id); !done) return reply(409, error_json(done.error()));
        lock.unlock();
        return reply(200, Json::map({{"have", at}, {"done", at == file.size}}));
    }
    if (request.method != "GET" || had_body) return reply(405, error_json("Méthode refusée."), false);
    if (!by_link && !store_.can_read_file(user, file)) return reply(404, error_json("Introuvable."));
    lock.unlock();

    auto in = transfer::RandomFile::open_read(path);
    if (!in) return reply(404, error_json("Ce fichier n'est plus disponible."));
    std::uint64_t from = 0, last = file.size - 1;
    bool partial = false;
    if (std::string_view range = request.header("range"); range.starts_with("bytes=") && range.find(',') == std::string_view::npos) {
        range.remove_prefix(6);
        const auto dash = range.find('-');
        const std::string_view a = range.substr(0, dash), b = dash == std::string_view::npos ? std::string_view() : range.substr(dash + 1);
        std::uint64_t x = 0, y = 0;
        const bool has_a = !a.empty() && std::from_chars(a.data(), a.data() + a.size(), x).ptr == a.data() + a.size();
        const bool has_b = !b.empty() && std::from_chars(b.data(), b.data() + b.size(), y).ptr == b.data() + b.size();
        if (has_a) { from = x; if (has_b) last = std::min(last, y); partial = true; }
        else if (has_b && y != 0) { from = y >= file.size ? 0 : file.size - y; partial = true; }
        if (from >= file.size || last < from) return static_cast<bool>(stream.write(http_response(416, {}, {}, "Content-Range: bytes */" + std::to_string(file.size) + "\r\n"), 10s));
    }
    // Toujours un téléchargement, jamais une page : un fichier HTML ou SVG reçu ne
    // peut pas s'exécuter sous notre adresse.
    std::string name;
    for (const char c : file.name) {
        static constexpr char kHex[] = "0123456789ABCDEF";
        const auto u = static_cast<unsigned char>(c);
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_') name.push_back(c);
        else { name.push_back('%'); name.push_back(kHex[u >> 4]); name.push_back(kHex[u & 15]); }
    }
    std::string head = partial ? "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + std::to_string(from) + "-" + std::to_string(last) + "/" + std::to_string(file.size) + "\r\n" : "HTTP/1.1 200 OK\r\n";
    head += "Content-Length: " + std::to_string(last - from + 1) + "\r\nContent-Type: application/octet-stream\r\nAccept-Ranges: bytes\r\nX-Content-Type-Options: nosniff\r\n"
        "Content-Security-Policy: sandbox; default-src 'none'\r\nCache-Control: private, no-store\r\nContent-Disposition: attachment; filename*=UTF-8''" + name + "\r\n\r\n";
    if (!stream.write(head, 20s)) return false;
    std::vector<std::uint8_t> chunk(256 * 1024);
    for (std::uint64_t at = from; at <= last;) {
        const auto part = std::span(chunk).first(static_cast<std::size_t>(std::min<std::uint64_t>(chunk.size(), last - at + 1)));
        if (!in.value().read_at(at, part) || (key && !Vault::crypt(*key, at, part)) || !stream.write(std::span<const std::uint8_t>(part), 60s)) return false;
        at += part.size();
    }
    return true;
}

// --- temps réel --------------------------------------------------------------------

void Node::serve_socket(Stream& stream, HttpReader& reader, const HttpHead& request, bool local) {
    auto accept = websocket_accept(request.header("sec-websocket-key"));
    if (!accept || request.header("sec-websocket-version") != "13" || !request.has_token("connection", "upgrade")) {
        (void)stream.write(http_response(400, "text/plain", "websocket attendu", {}, false), 5s);
        return;
    }
    if (!stream.write("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: " + accept.value() + "\r\n\r\n", 10s)) return;
    WebSocket socket(stream, reader.take_buffered());
    auto client = std::make_shared<Client>();
    if (!client->wake.open()) return;

    // Le jeton arrive dans le premier message : il n'apparaît ni dans une adresse ni dans un journal.
    const auto begun = Clock::now();
    auto heard = begun, pinged = begun;
    bool ready = false;
    const auto bye = [&](std::string_view why) { (void)socket.send(1, Json::map({{"t", "bye"}, {"why", why}}).dump()); (void)socket.send(8, {}); };
    for (;;) {
        // Envoi : file d'événements puis, si besoin, la différence depuis la dernière révision vue.
        if (ready) {
            std::deque<std::string> out;
            std::string delta;
            bool closing = false, gone = false, lost = false;
            {
                std::lock_guard lock(mutex_);
                out.swap(client->out);
                closing = client->closing;
                gone = store_.user(client->user)->removed;
                lost = !store_.device_known(client->user, client->device);
                if (client->dirty && !gone && !lost) {
                    client->dirty = false;
                    if (store_.rev() != client->rev) {
                        const Json sync = store_.sync(client->user, client->rev);
                        client->rev = store_.rev();
                        delta = Json::map({{"t", "sync"}, {"d", sync}}).dump();
                    }
                }
            }
            if (gone) { bye("removed"); break; }
            if (lost) { bye("session"); break; } // déconnecté depuis un autre appareil.
            if (closing) break;
            if (!delta.empty() && !socket.send(1, delta)) break;
            bool sent = true;
            for (const auto& text : out) if (!(sent = static_cast<bool>(socket.send(1, text)))) break;
            if (!sent) break;
        }
        const auto now = Clock::now();
        if (now - heard > 75s || (!ready && now - begun > 10s)) break; // appareil disparu sans prévenir.
        if (now - pinged > kPing) { pinged = now; if (!socket.send(9, {})) break; }
        if (!socket.ready()) {
            PollEntry p[2];
            p[0].socket = stream.native(); p[0].want_read = true;
            p[1].socket = client->wake.native(); p[1].want_read = true;
            if (!poll_sockets(p, 1000ms) || p[0].failed) break;
            if (p[1].readable) client->wake.drain();
            if (stopping_ || (!local && lan_server_.stopping())) break;
        }
        bool alive = true;
        for (;;) {
            auto frame = socket.poll(kMaxMessage);
            if (!frame) { alive = false; break; }
            if (!frame.value()) break;
            heard = Clock::now();
            const WsFrame& f = *frame.value();
            if (f.opcode == 8) { (void)socket.send(8, {}); alive = false; break; }
            if (f.opcode == 9) { if (!socket.send(10, f.payload)) { alive = false; break; } continue; }
            if (f.opcode != 1) continue;
            const auto json = Json::parse(f.payload);
            if (!json || !json->is_map()) { alive = false; break; }
            if (!ready) {
                std::string hello;
                {
                    std::lock_guard lock(mutex_);
                    client->user = store_.user_of_token((*json)["token"].text());
                    if (client->user != 0) {
                        client->id = next_client_++;
                        client->local = local;
                        client->device = Store::device_key((*json)["token"].text());
                        store_.touch_device(client->user, client->device, device_name(request.header("user-agent")));
                        const auto since = static_cast<std::uint64_t>(std::max<std::int64_t>(0, (*json)["since"].integer()));
                        Json sync = store_.sync(client->user, since);
                        client->rev = store_.rev();
                        clients_[client->id] = client;
                        Json calls = Json::list();
                        for (const auto& [conv, call] : calls_) if (store_.member(conv, client->user)) calls.push(call_json(conv));
                        const bool owner = store_.user(client->user)->owner;
                        Json h = Json::map({{"t", "hello"}, {"me", client->user}, {"peer", client->id}, {"owner", owner && local}, {"version", devlink::kProductVersion},
                            {"print", fingerprint()}, {"calls", calls}, {"d", sync}, {"device", client->device.substr(0, 16)}});
                        if (owner && local) {
                            h.set("shares", shares_json());
                            if (!start_note_.empty()) h.set("note", start_note_);
                        }
                        hello = h.dump();
                    }
                }
                if (client->user == 0) { bye("session"); alive = false; break; }
                ready = true;
                if (!socket.send(1, hello)) { alive = false; break; }
                std::lock_guard lock(mutex_);
                push_online();
                continue;
            }
            // Une page défectueuse ou hostile ne peut pas monopoliser le nœud.
            client->budget = std::min(120.0, client->budget + std::chrono::duration<double>(heard - client->refill).count() * 40);
            client->refill = heard;
            if (client->budget < 1) { alive = false; break; }
            client->budget -= 1;
            const std::string op((*json)["op"].text());
            Json answer = local && (op.starts_with("share.") || op.starts_with("rx.") || op.starts_with("tx.") || op.starts_with("own.")) && op != "share.open"
                ? handle_owner(*client, op, *json) : handle(*client, *json);
            answer.set("re", (*json)["id"].integer());
            if (!socket.send(1, answer.dump())) { alive = false; break; }
        }
        if (!alive) break;
    }
    if (client->id != 0) {
        std::lock_guard lock(mutex_);
        clients_.erase(client->id);
        leave_call(client->id);
        push_online();
    }
}

Json Node::call_json(ConversationId id) const {
    Json peers = Json::list();
    std::int64_t began = 0;
    if (const auto call = calls_.find(id); call != calls_.end()) {
        began = call->second.began;
        for (const auto peer : call->second.peers) if (const auto c = clients_.find(peer); c != clients_.end()) peers.push(Json::map({{"peer", peer}, {"user", c->second->user}}));
    }
    return Json::map({{"t", "call"}, {"conv", id}, {"peers", peers}, {"began", began}});
}

void Node::leave_call(std::uint64_t peer) {
    for (auto it = calls_.begin(); it != calls_.end(); ++it) {
        if (it->second.peers.erase(peer) == 0) continue;
        const ConversationId id = it->first;
        if (it->second.peers.empty()) {
            const Json meta = Json::map({{"on", false}, {"ms", wall_ms() - it->second.began}});
            (void)store_.set_meta(it->second.message, meta);
            calls_.erase(it);
            changed();
        }
        const Json event = call_json(id);
        if (const Conversation* c = store_.conversation(id)) for (const auto& [user, m] : c->members) push_user(user, event);
        return;
    }
}

Json Node::handle(Client& client, const Json& r) {
    const std::string_view op = r["op"].text();
    const UserId me = client.user;
    const ConversationId conv = r["conv"].id();
    std::lock_guard lock(mutex_);
    if (store_.user(me)->removed) return error_json("Ce compte a été retiré.");
    const std::uint64_t before = store_.rev();
    struct Notify { Node& node; std::uint64_t rev; ~Notify() { if (node.store_.rev() != rev) node.changed(); } } notify{*this, before};

    if (op == "post") {
        Store::Draft d;
        d.conversation = conv; d.client_id = r["cid"].text(); d.kind = r["kind"].text(); d.text = r["text"].text();
        d.reply = r["reply"].id(); d.file = r["file"].id(); d.meta = r["meta"]; d.device = client.device.substr(0, 16);
        auto id = store_.post(me, std::move(d));
        if (!id) return error_json(id.error());
        return Json::map({{"ok", true}, {"msg", id.value()}});
    }
    if (op == "read") return outcome(store_.mark_read(me, conv, r["upto"].id()));
    if (op == "status.post") {
        Store::StatusDraft d;
        d.client_id = r["cid"].text(); d.text = r["text"].text(); d.color = static_cast<int>(std::clamp<std::int64_t>(r["color"].integer(), 0, 7)); d.file = r["file"].id();
        for (const auto& who : r["except"].items()) d.except.push_back(who.id());
        auto id = store_.post_status(me, std::move(d));
        if (!id) return error_json(id.error());
        return Json::map({{"ok", true}, {"status", id.value()}});
    }
    if (op == "status.delete") return outcome(store_.erase_status(me, r["status"].id()));
    if (op == "status.view") return outcome(store_.view_status(me, r["status"].id()));
    if (op == "typing") {
        const Conversation* c = store_.conversation(conv);
        if (c == nullptr || c->members.count(me) == 0) return error_json("Conversation introuvable.");
        for (const auto& [user, m] : c->members) if (user != me && store_.user(user)->blocked.count(me) == 0) push_user(user, Json::map({{"t", "typing"}, {"conv", conv}, {"user", me}}));
        return Json::map({{"ok", true}});
    }
    if (op == "edit") return outcome(store_.edit(me, r["msg"].id(), r["text"].text(), client.device.substr(0, 16)));
    if (op == "pin") return outcome(store_.pin(me, r["msg"].id(), r["on"].truthy()));
    if (op == "place") return outcome(store_.place(me, conv, r["pin"].truthy(), r["archive"].truthy()));
    if (op == "save") return outcome(store_.save(me, r["msg"].id(), r["on"].truthy()));
    if (op == "saved") return Json::map({{"ok", true}, {"msgs", store_.saved(me)}});
    if (op == "conf") return outcome(store_.configure(me, conv, r));
    if (op == "vote") {
        std::vector<int> picked;
        for (const auto& o : r["opts"].items()) { if (picked.size() > kMaxPollOptions) break; picked.push_back(static_cast<int>(o.integer(-1))); }
        return outcome(store_.vote(me, r["msg"].id(), picked));
    }
    if (op == "poll.close") return outcome(store_.close_poll(me, r["msg"].id()));
    if (op == "forward") {
        const auto cid = r["cid"].text();
        if (cid.empty() || cid.size() > 40 || r["convs"].items().empty() || r["convs"].items().size() > 10) return error_json("Choisis de 1 à 10 conversations.");
        Json sent = Json::list();
        for (const auto& c : r["convs"].items()) {
            auto id = store_.forward(me, r["msg"].id(), c.id(), std::string(cid) + ":" + std::to_string(c.id()));
            if (!id) return error_json(id.error());
            sent.push(id.value());
        }
        return Json::map({{"ok", true}, {"msgs", sent}});
    }
    if (op == "secret") {
        auto id = store_.open_secret(me, r["user"].id(), client.device.substr(0, 16), r["key"].text());
        if (!id) return error_json(id.error());
        return Json::map({{"ok", true}, {"conv", id.value()}});
    }
    if (op == "secret.accept") return outcome(store_.accept_secret(me, conv, client.device.substr(0, 16), r["key"].text()));
    if (op == "delete") return outcome(store_.erase(me, r["msg"].id()));
    if (op == "react") return outcome(store_.react(me, r["msg"].id(), r["emoji"].text(), r["on"].truthy()));
    if (op == "history") return Json::map({{"ok", true}, {"msgs", store_.history(me, conv, r["before"].id(), 50)}});
    if (op == "search") return Json::map({{"ok", true}, {"msgs", store_.search(me, conv, r["q"].text(), 60)}});
    if (op == "direct") {
        auto id = store_.direct(me, r["user"].id());
        if (!id) return error_json(id.error());
        return Json::map({{"ok", true}, {"conv", id.value()}});
    }
    if (op == "group") {
        std::vector<UserId> members;
        for (const auto& m : r["members"].items()) members.push_back(m.id());
        auto id = store_.create_group(me, r["title"].text(), members);
        if (!id) return error_json(id.error());
        return Json::map({{"ok", true}, {"conv", id.value()}});
    }
    if (op == "group.title") return outcome(store_.rename_group(me, conv, r["title"].text()));
    if (op == "group.member") {
        auto done = store_.set_member(me, conv, r["user"].id(), r["on"].truthy(), r["admin"].truthy());
        // Quelqu'un qu'on retire quitte aussi l'appel en cours.
        if (done && !r["on"].truthy()) if (const auto call = calls_.find(conv); call != calls_.end()) {
            std::vector<std::uint64_t> out;
            for (const auto peer : call->second.peers) if (const auto c = clients_.find(peer); c != clients_.end() && !store_.member(conv, c->second->user)) out.push_back(peer);
            for (const auto peer : out) leave_call(peer);
        }
        return outcome(done);
    }
    if (op == "rename") return outcome(store_.rename_user(me, r["name"].text(), static_cast<int>(r["color"].integer())));
    if (op == "about") return outcome(store_.set_about(me, r["text"].text()));
    if (op == "photo") {
        const auto image = browser::cdp::base64_decode(r["data"].text(), kMaxPhotoBytes + 3);
        if (!image) return error_json("Cette image est illisible.");
        return outcome(store_.set_photo(me, *image));
    }
    if (op == "hide") { auto done = store_.set_hidden(me, r["on"].truthy()); if (done) push_online(); return outcome(done); }
    if (op == "mute") return outcome(store_.set_muted(me, conv, r["on"].truthy()));
    if (op == "devices") return Json::map({{"ok", true}, {"list", store_.devices(me, client.device)}});
    if (op == "device.off" || op == "devices.off") {
        auto done = op == "device.off" ? store_.revoke_device(me, r["device"].text()) : store_.revoke_others(me, client.device);
        if (done) for (auto& [id, c] : clients_) if (c->user == me) c->wake.notify();
        return outcome(done);
    }
    if (op == "files") return Json::map({{"ok", true}, {"msgs", store_.files(me, r["kind"].text(), r["mine"].truthy(), r["before"].id(), 40)}});
    if (op == "storage") return Json::map({{"ok", true}, {"use", store_.usage(me)}});
    if (op == "block") {
        const UserId who = r["user"].id();
        auto done = store_.set_blocked(me, who, r["on"].truthy());
        // Les statuts de chacun disparaissent aussitôt chez l'autre, ou reviennent.
        if (done) for (const UserId id : {me, who}) push_user(id, Json::map({{"t", "statuses"}, {"list", store_.statuses(id)}}));
        return outcome(done);
    }
    if (op == "file") {
        auto id = store_.declare_file(me, conv, r["name"].text(), r["mime"].text(), static_cast<std::uint64_t>(std::max<std::int64_t>(0, r["size"].integer())));
        if (!id) return error_json(id.error());
        return Json::map({{"ok", true}, {"file", id.value()}});
    }
    if (op == "file.link") { // gros fichiers : téléchargement direct par le navigateur, sans passer par la mémoire.
        const Attachment* f = store_.file(r["file"].id());
        if (f == nullptr || !store_.can_read_file(me, *f)) return error_json("Ce fichier n'est plus disponible.");
        const auto now = Clock::now();
        std::erase_if(file_links_, [&](const auto& l) { return l.second.second < now; });
        const std::string key = secret();
        if (key.empty() || file_links_.size() > 2000) return error_json("Réessaie dans un instant.");
        file_links_[key] = {f->id, now + 10min};
        return Json::map({{"ok", true}, {"url", "/api/file/" + std::to_string(f->id) + "?k=" + key}});
    }
    if (op == "device" || op == "invite") {
        // « device » : le même compte sur un autre appareil. « invite » : une nouvelle personne.
        const bool device = op == "device";
        if (!device && !store_.user(me)->owner) return error_json("Seule la personne qui a installé DEVSKY peut inviter.");
        if (lan_port_.value == 0) return error_json("Aucun réseau local détecté. Connecte cet ordinateur au Wi-Fi ou à un partage de connexion, puis réessaie dans quelques secondes.");
        const auto now = Clock::now();
        std::erase_if(invites_, [&](const auto& i) { return i.second.until < now; });
        if (invites_.size() >= 200) return error_json("Trop d'invitations en attente.");
        auto code = generate_invite_code();
        if (!code) return error_json(code.error());
        invites_[code.value().text] = device ? Invite{now + 10min, 1, me} : Invite{now + 24h, 30, 0};
        return Json::map({{"ok", true}, {"code", code.value().text}, {"url", lan_url() + "/#i=" + code.value().text}, {"print", fingerprint()}, {"hours", device ? 0 : 24}});
    }
    if (op == "logout") return outcome(store_.revoke_token(r["token"].text()));
    if (op == "remove") {
        const UserId target = r["user"].id();
        auto done = store_.remove_user(me, target);
        if (done) for (auto& [id, c] : clients_) if (c->user == target) c->wake.notify();
        return outcome(done);
    }
    if (op == "call.join") {
        if (!store_.member(conv, me)) return error_json("Conversation introuvable.");
        for (const auto& [id, call] : calls_) if (call.peers.count(client.id) != 0) return error_json("Tu es déjà dans un appel.");
        const auto found = calls_.find(conv);
        if (found != calls_.end() && found->second.peers.size() >= kMaxCall) return error_json("L'appel est complet (8 appareils).");
        if (found == calls_.end()) {
            auto m = store_.post_system(me, conv, "call", {}, Json::map({{"on", true}, {"video", r["video"].truthy()}}));
            if (!m) return error_json(m.error());
            calls_[conv] = {{}, m.value(), wall_ms()};
        }
        Json others = Json::list();
        for (const auto peer : calls_[conv].peers) others.push(peer);
        calls_[conv].peers.insert(client.id);
        const Json event = call_json(conv);
        for (const auto& [user, m] : store_.conversation(conv)->members) push_user(user, event);
        return Json::map({{"ok", true}, {"others", others}}); // le nouveau venu appelle chacun d'eux.
    }
    if (op == "call.leave") { leave_call(client.id); return Json::map({{"ok", true}}); }
    if (op == "signal") {
        const std::uint64_t to = r["peer"].id();
        for (const auto& [id, call] : calls_) if (call.peers.count(client.id) != 0 && call.peers.count(to) != 0) {
            if (const auto c = clients_.find(to); c != clients_.end()) push(c->second, Json::map({{"t", "signal"}, {"peer", client.id}, {"data", r["data"]}}));
            return Json::map({{"ok", true}});
        }
        return error_json("Cette personne a quitté l'appel.");
    }
    if (op == "share.open") {
        const auto share = shares_.find(r["share"].id());
        if (share == shares_.end()) return error_json("Ce partage est terminé.");
        if (!store_.member(share->second->conversation, me)) return error_json("Ce partage est terminé.");
        if (lan_port_.value == 0) return error_json("Le réseau est coupé. Réessaie dans un instant.");
        auto url = share->second->gateway->open_url(me);
        if (!url) return error_json(url.error());
        return Json::map({{"ok", true}, {"url", url.value()}});
    }
    return error_json("Action inconnue.");
}

// --- actions réservées à la personne qui héberge, depuis cet ordinateur -------------

Json Node::shares_json() const {
    Json out = Json::list();
    for (const auto& [id, share] : shares_) {
        Json allowed = Json::list(), wanted = Json::list();
        for (const auto p : share->gateway->allowed()) allowed.push(p);
        for (const auto p : share->gateway->wanted()) wanted.push(Json::map({{"port", p}, {"data", is_data_port(p)}}));
        out.push(Json::map({{"id", id}, {"conv", share->conversation}, {"name", share->name}, {"port", share->gateway->main_port()}, {"allowed", allowed}, {"wanted", wanted}, {"guests", share->gateway->guests()}}));
    }
    return out;
}

Json Node::handle_owner(Client& client, const std::string& op, const Json& r) {
    const UserId me = client.user;
    {
        std::lock_guard lock(mutex_);
        const User* u = store_.user(me);
        if (!u->owner || u->removed) return error_json("Réservé à la personne qui a installé DEVSKY.");
    }
    const auto push_shares = [this, me] { push_user(me, Json::map({{"t", "shares"}, {"list", shares_json()}})); };
    const auto port_of = [&](std::string_view key) { const auto v = r[key].integer(); return v > 0 && v < 65536 ? static_cast<std::uint16_t>(v) : std::uint16_t{0}; };

    // Un port protégé ne s'ouvre jamais, quel que soit le chemin suivi : connu comme
    // sensible, le nôtre, ou tenu par un moteur de base de données même sur un
    // numéro inhabituel. Interroge le système : à appeler hors verrou.
    std::uint16_t mine = 0, mine_lan = 0; // le port réseau peut changer : lu une fois sous verrou.
    IpAddress address;
    { std::lock_guard lock(mutex_); mine = local_port_.value; mine_lan = lan_port_.value; if (mine_lan != 0) address = lan_; }
    const auto protected_ports = [&](const std::vector<std::uint16_t>& ports) {
        std::set<std::uint16_t> out;
        for (const auto p : ports) if (is_data_port(p) || p == mine || p == mine_lan) out.insert(p);
        if (auto found = scan_local_services({})) for (const auto& s : found.value()) if (s.kind == "data") out.insert(s.port);
        return out;
    };

    if (op == "share.scan") {
        std::vector<std::uint16_t> own;
        {
            std::lock_guard lock(mutex_);
            own = {mine, mine_lan};
            for (const auto& [id, share] : shares_) own.push_back(share->gateway->port().value);
        }
        auto found = scan_local_services(own); // hors verrou : interroge le système.
        if (!found) return error_json(found.error());
        Json list = Json::list();
        for (const auto& s : found.value()) {
            Json uses = Json::list();
            for (const auto p : s.uses) uses.push(p);
            list.push(Json::map({{"port", s.port}, {"process", s.process}, {"kind", s.kind}, {"group", s.group}, {"uses", uses}}));
        }
        return Json::map({{"ok", true}, {"services", list}});
    }
    if (op == "share.start") {
        const std::uint16_t port = port_of("port");
        const ConversationId conv = r["conv"].id();
        if (port == 0 || port == mine || port == mine_lan) return error_json("Ce port ne peut pas être partagé.");
        std::vector<std::uint16_t> also;
        for (const auto& p : r["also"].items()) if (const auto v = p.integer(); v > 0 && v < 65536 && also.size() < 32) also.push_back(static_cast<std::uint16_t>(v));
        auto asked = also;
        asked.push_back(port);
        const auto closed = protected_ports(asked);
        if (closed.count(port) != 0) return error_json("Ce port est celui d'une base de données ou d'un service sensible. Il reste sur ton ordinateur.");
        if (mine_lan == 0) return error_json("Aucun réseau local détecté.");
        std::string name(r["name"].text().substr(0, 60));
        if (name.empty() || !valid_text(name)) name = "Application " + std::to_string(port);
        MessageId id = 0;
        {
            std::lock_guard lock(mutex_);
            if (!store_.member(conv, me)) return error_json("Choisis d'abord une conversation.");
            if (shares_.size() >= 8) return error_json("Huit partages au maximum en même temps.");
            for (const auto& [m, s] : shares_) if (s->conversation == conv && s->gateway->main_port() == port) return error_json("Cette application est déjà partagée ici.");
        }
        auto share = std::make_shared<Share>();
        share->conversation = conv;
        share->name = name;
        Gateway::Config g;
        g.address = address;
        g.identity = identity_;
        g.main_port = port;
        g.name = name;
        g.still_allowed = [this, conv](std::uint64_t user) { std::lock_guard lock(mutex_); return store_.member(conv, user) && !store_.user(user)->removed; };
        g.on_wanted = [this, push_shares](std::uint16_t) { std::lock_guard lock(mutex_); push_shares(); };
        g.on_feedback = [this, conv, name](const Gateway::Feedback& f) {
            std::lock_guard lock(mutex_);
            Store::Draft d;
            d.conversation = conv; d.client_id = secret().substr(0, 32); d.kind = "feedback"; d.text = f.text;
            d.meta = Json::map({{"app", name}, {"page", f.page}, {"screen", f.screen}});
            if (!store_.post(f.user, std::move(d))) return false;
            changed();
            return true;
        };
        share->gateway = std::make_shared<Gateway>(std::move(g));
        for (const auto p : also) if (closed.count(p) == 0) share->gateway->allow(p, true);
        if (auto started = share->gateway->start(); !started) return error_json(started.error());
        {
            std::lock_guard lock(mutex_);
            auto posted = store_.post_system(me, conv, "share", name, Json::map({{"on", true}, {"port", port}}));
            if (posted) { id = posted.value(); shares_[id] = share; changed(); push_shares(); }
        }
        if (id == 0) { share->gateway->stop(); return error_json("Partage impossible dans cette conversation."); }
        return Json::map({{"ok", true}, {"share", id}});
    }
    if (op == "share.stop") {
        std::shared_ptr<Share> share;
        {
            std::lock_guard lock(mutex_);
            const auto found = shares_.find(r["share"].id());
            if (found == shares_.end()) return error_json("Ce partage est déjà terminé.");
            share = found->second;
            Json meta = store_.message(found->first) ? store_.message(found->first)->meta : Json::map();
            (void)store_.set_meta(found->first, meta.set("on", false));
            shares_.erase(found);
            changed();
            push_shares();
        }
        share->gateway->stop(); // hors verrou : ses connexions peuvent consulter le nœud.
        return Json::map({{"ok", true}});
    }
    if (op == "share.allow") {
        const std::uint16_t port = port_of("port");
        const bool closed = r["on"].truthy() && protected_ports({port}).count(port) != 0;
        std::lock_guard lock(mutex_);
        const auto found = shares_.find(r["share"].id());
        if (found == shares_.end() || port == 0) return error_json("Ce partage est terminé.");
        if (closed) return error_json("Ce service est protégé : il ne s'ouvre jamais aux invités.");
        found->second->gateway->allow(port, r["on"].truthy());
        push_shares();
        return Json::map({{"ok", true}});
    }

    // Cet ordinateur : où sont les données, combien de place, quelle adresse.
    if (op == "own.info") {
        std::lock_guard lock(mutex_);
        const auto d = store_.disk();
        return Json::map({{"ok", true}, {"journal", d.journal}, {"files", d.files}, {"free", d.free}, {"data", transfer::path_to_utf8(config_.data)}, {"downloads", transfer::path_to_utf8(config_.downloads)},
            {"port", local_port_.value}, {"lan", lan_url()}, {"note", lan_note_}, {"restored", start_note_}, {"backup", backup_json()}, {"open", static_cast<bool>(config_.open_folder)}, {"online", devlink::kOnlineEnabled},
            {"vault", store_.protection()}});
    }
    if (op == "own.clean") { std::lock_guard lock(mutex_); return Json::map({{"ok", true}, {"freed", store_.clean()}}); }
    if (op == "own.open") { // deux dossiers connus, jamais un chemin venu de la page.
        const auto what = r["what"].text();
        const fs::path folder = what == "data" ? config_.data : what == "downloads" ? config_.downloads : fs::path();
        if (!config_.open_folder || folder.empty()) return error_json("Action impossible ici.");
        std::error_code ec;
        fs::create_directories(folder, ec);
        config_.open_folder(folder);
        return Json::map({{"ok", true}});
    }

    if (op == "own.link") {
        // L'adresse a changé ou la personne a effacé son navigateur : elle retrouve SON compte.
        const UserId who = r["user"].id();
        std::lock_guard lock(mutex_);
        const User* u = store_.user(who);
        if (u == nullptr || u->removed || u->owner) return error_json("Personne introuvable.");
        if (lan_port_.value == 0) return error_json(kNoNetwork);
        std::erase_if(invites_, [&](const auto& i) { return i.second.until < Clock::now() || i.second.user == who; }); // le dernier lien donné est le seul valable.
        if (invites_.size() >= 200) return error_json("Trop d'invitations en attente.");
        auto code = generate_invite_code();
        if (!code) return error_json(code.error());
        invites_[code.value().text] = Invite{Clock::now() + 1h, 1, who};
        return Json::map({{"ok", true}, {"code", code.value().text}, {"url", lan_url() + "/#i=" + code.value().text}, {"print", fingerprint()}});
    }
    if (op == "own.backup") {
        if (config_.data.empty()) return error_json("Action impossible ici.");
        std::string typed(r["place"].text());
        std::erase(typed, '"'); // « Copier en tant que chemin » de Windows ajoute des guillemets.
        fs::path place;
        { std::lock_guard lock(mutex_); place = typed.empty() ? saving_.place : transfer::path_from_utf8(typed); }
        if (auto fine = check_backup_place(config_.data, place); !fine) return error_json(fine.error()); // hors verrou : un disque réseau peut être lent.
        std::lock_guard lock(mutex_);
        if (saving_.running && saving_.place != place) return error_json("Une sauvegarde est en cours. Attends qu'elle se termine.");
        if (saving_.place != place) saving_.at = 0;
        saving_.place = place;
        saving_.wanted = true;
        saving_.error.clear();
        keep_backup_settings();
        wake_.notify_all();
        return Json::map({{"ok", true}});
    }
    if (op == "own.backup.off") {
        std::lock_guard lock(mutex_);
        saving_.place.clear(); saving_.at = 0; saving_.wanted = false; saving_.error.clear();
        if (!config_.data.empty()) keep_backup_settings();
        return Json::map({{"ok", true}});
    }
    if (op == "own.restore") {
        std::string typed(r["place"].text());
        std::erase(typed, '"');
        const fs::path chosen = transfer::path_from_utf8(typed);
        if (auto fine = check_backup_place(config_.data, chosen); !fine) return error_json(fine.error());
        const fs::path home = backup_home(chosen);
        auto found = inspect_backup(home);
        if (!found) return error_json(found.error());
        if (r["go"].truthy()) return outcome(ask_restore(config_.data, home));
        const auto& s = found.value();
        return Json::map({{"ok", true}, {"owner", s.owner}, {"people", s.people}, {"messages", s.messages}, {"missing", s.missing}, {"last", s.last}});
    }

    // Envoi direct de fichiers entre deux ordinateurs.
    if (op == "rx.start") {
        std::error_code ec;
        fs::create_directories(config_.downloads, ec);
        auto in = std::make_unique<Incoming>();
        Incoming* raw = in.get();
        transfer::ReceiverConfig c;
        c.folder = config_.downloads;
        c.bind = address;
        c.accept = [raw](const transfer::Offer& offer) {
            std::unique_lock wait(raw->mutex);
            raw->offer = offer;
            raw->answer.reset();
            raw->answered.wait_for(wait, 4min, [&] { return raw->closing || raw->answer.has_value(); });
            return !raw->closing && raw->answer.value_or(false);
        };
        in->receiver = std::make_unique<transfer::Receiver>(std::move(c));
        auto ticket = in->receiver->start();
        if (!ticket) return error_json(ticket.error());
        in->ticket = ticket.value().text();
        const std::string text = in->ticket;
        std::unique_ptr<Incoming> old;
        { std::lock_guard lock(mutex_); old = std::move(incoming_); incoming_ = std::move(in); }
        if (old) { { std::lock_guard w(old->mutex); old->closing = true; } old->answered.notify_all(); old->receiver->stop(); }
        return Json::map({{"ok", true}, {"ticket", text}, {"folder", transfer::path_to_utf8(config_.downloads)}});
    }
    if (op == "rx.stop") {
        drop_incoming();
        return Json::map({{"ok", true}});
    }
    const auto progress_json = [](const transfer::Progress& p) {
        return Json::map({{"total", p.total_bytes}, {"done", p.done_bytes}, {"rate", static_cast<std::int64_t>(p.bytes_per_second())}});
    };
    if (op == "rx.answer" || op == "rx.status") {
        std::lock_guard lock(mutex_);
        if (!incoming_) return Json::map({{"ok", true}, {"state", "off"}});
        std::lock_guard wait(incoming_->mutex);
        if (op == "rx.answer") { incoming_->answer = r["yes"].truthy(); if (!*incoming_->answer) incoming_->offer.reset(); incoming_->answered.notify_all(); }
        const auto s = incoming_->receiver->status();
        Json out = Json::map({{"ok", true}, {"ticket", incoming_->ticket}, {"p", progress_json(s.progress)}});
        out.set("state", s.finished ? "done" : incoming_->answer.value_or(false) ? "moving" : incoming_->offer ? "asking" : "waiting");
        if (!s.last_error.empty()) out.set("note", s.last_error);
        if (incoming_->offer) out.set("offer", Json::map({{"from", incoming_->offer->sender}, {"files", incoming_->offer->files.size()}, {"bytes", incoming_->offer->total_bytes()}, {"first", incoming_->offer->files.front().path}}));
        return out;
    }
    if (op == "tx.start") {
        auto ticket = transfer::Ticket::parse(r["ticket"].text());
        if (!ticket) return error_json("Ce ticket n'est pas complet. Recopie-le en entier.");
        if (!transfer::check_reach(ticket.value().address)) return error_json("L'envoi par Internet n'est pas encore ouvert.");
        const fs::path path = transfer::path_from_utf8(std::string(r["path"].text()));
        std::error_code ec;
        if (r["path"].text().empty() || !fs::exists(path, ec)) return error_json("Ce fichier ou ce dossier n'existe pas sur cet ordinateur.");
        std::unique_ptr<Outgoing> old;
        auto out = std::make_unique<Outgoing>();
        transfer::SendOptions options;
        { std::lock_guard lock(mutex_); options.sender_name = store_.user(me)->name; }
        options.economy = r["economy"].truthy();
        out->sender = std::make_unique<transfer::Sender>(options);
        Outgoing* raw = out.get();
        out->thread = std::jthread([raw, ticket = ticket.value(), path] {
            auto sent = raw->sender->send(ticket, {path});
            std::lock_guard lock(raw->mutex);
            raw->over = true;
            if (sent) raw->resumed = sent.value().resumed_bytes; else raw->error = sent.error().message;
        });
        { std::lock_guard lock(mutex_); old = std::move(outgoing_); outgoing_ = std::move(out); }
        return Json::map({{"ok", true}});
    }
    if (op == "tx.stop") {
        std::unique_ptr<Outgoing> old;
        { std::lock_guard lock(mutex_); old = std::move(outgoing_); }
        return Json::map({{"ok", true}});
    }
    if (op == "tx.status") {
        std::lock_guard lock(mutex_);
        if (!outgoing_) return Json::map({{"ok", true}, {"state", "off"}});
        std::lock_guard inner(outgoing_->mutex);
        Json out = Json::map({{"ok", true}, {"state", !outgoing_->over ? "moving" : outgoing_->error.empty() ? "done" : "failed"}, {"p", progress_json(outgoing_->sender->progress())}});
        if (!outgoing_->error.empty()) out.set("note", outgoing_->error);
        return out;
    }
    return error_json("Action inconnue.");
}

} // namespace plpt::node
