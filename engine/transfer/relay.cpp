#include "relay.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <list>
#include <map>
#include <thread>
#include <vector>

#include "../core/digest.hpp"
#include "../core/product.hpp"

namespace plpt::transfer {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
namespace {
constexpr std::size_t kHelloBytes = 5 + 64 + 1 + 1 + 1;
constexpr std::size_t kBuffer = 256 * 1024;

template <class T> Result<T> fail(ErrorCode code, std::string text) { return Result<T>::failure(Error{code, std::move(text), {}}); }
} // namespace

Result<void> check_reach(const IpAddress& address) {
    if (devlink::kOnlineEnabled || address.is_loopback() || address.is_private_lan()) return Result<void>::success();
    return fail<void>(ErrorCode::PermissionDenied, "Le mode en ligne n'est pas encore ouvert : seul le réseau local est accepté.");
}

std::string relay_room(std::string_view code) {
    const std::string text = "LDEVLINK237 relais 1|" + std::string(code);
    auto hash = digest(DigestAlgorithm::Sha256, std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
    std::string out;
    if (hash) for (const auto b : hash.value()) { out += "0123456789abcdef"[b >> 4]; out += "0123456789abcdef"[b & 15]; }
    return out;
}

Result<Socket> relay_dial(const IpAddress& address, Port port, std::string_view room, bool receiver, std::chrono::milliseconds wait, const std::atomic<bool>* stop) {
    if (auto reach = check_reach(address); !reach) return Result<Socket>::failure(reach.error());
    if (room.size() != 64) return fail<Socket>(ErrorCode::InvalidArgument, "salon de relais invalide");
    auto made = Socket::create(TransportProtocol::Tcp, address.family);
    if (!made) return made;
    Socket socket = std::move(made).value();
    if (auto r = socket.set_nonblocking(true); !r) return Result<Socket>::failure(r.error());
    if (auto r = connect_with_timeout(socket, address, port, 5s); !r) return fail<Socket>(ErrorCode::Disconnected, "relais injoignable : " + r.error().message);
    (void)socket.set_no_delay(true);
    (void)socket.set_keepalive(true);
    const std::string hello = "LDV1 " + std::string(room) + (receiver ? " R\n" : " S\n");
    // Socket neuf, tampon d'émission vide : ces quelques octets partent d'un coup.
    if (auto sent = socket.send(std::span(reinterpret_cast<const std::uint8_t*>(hello.data()), hello.size())); !sent || sent.value() != hello.size())
        return fail<Socket>(ErrorCode::Disconnected, "relais muet");
    std::array<std::uint8_t, 3> answer{};
    std::size_t have = 0;
    const auto deadline = Clock::now() + wait;
    while (have < answer.size()) {
        if (stop != nullptr && *stop) return fail<Socket>(ErrorCode::Cancelled, "annulé");
        if (Clock::now() >= deadline) return fail<Socket>(ErrorCode::Disconnected, "personne en face sur le relais");
        PollEntry entry;
        entry.socket = socket.native();
        entry.want_read = true;
        if (auto polled = poll_sockets(std::span(&entry, 1), 200ms); !polled) return Result<Socket>::failure(polled.error());
        if (entry.failed) return fail<Socket>(ErrorCode::Disconnected, "relais coupé");
        if (!entry.readable) continue;
        auto got = socket.receive(std::span(answer).subspan(have)); // jamais plus que « OK\n » : la suite appartient à TLS.
        if (!got) { if (got.error().code == ErrorCode::WouldBlock) continue; return Result<Socket>::failure(got.error()); }
        if (got.value() == 0) return fail<Socket>(ErrorCode::Disconnected, "le relais a refusé la connexion");
        have += got.value();
    }
    if (std::memcmp(answer.data(), "OK\n", 3) != 0) return fail<Socket>(ErrorCode::ProtocolViolation, "ce n'est pas un relais LDEVLINK237");
    return Result<Socket>::success(std::move(socket));
}

// Un seul fil et poll() : un relais ne calcule rien, il attend et recopie.
struct Relay::Impl {
    struct Peer {
        Socket socket;
        std::string address, hello, room;
        bool receiver = false, over = false, ended = false; // ended : plus rien à lire de ce côté.
        Peer* other = nullptr;
        std::vector<std::uint8_t> out; // à émettre vers ce pair.
        std::size_t sent = 0;
        Clock::time_point since = Clock::now();
        std::size_t pending() const { return out.size() - sent; }
    };
    RelayLimits limits;
    Socket listener;
    std::jthread thread;
    std::atomic<bool> stopping{false};
    std::list<Peer> peers;
    std::atomic<std::uint64_t> pairs{0}, bytes{0}, refused{0};
    std::atomic<std::size_t> open{0};

    void drop(Peer& p) { p.over = true; if (p.other != nullptr) p.other->over = true; }

    void accept() {
        for (int i = 0; i < 16; ++i) {
            IpAddress from;
            Port port;
            auto got = listener.accept(&from, &port);
            if (!got) return;
            const auto same = static_cast<std::size_t>(std::count_if(peers.begin(), peers.end(), [&](const Peer& p) { return p.address == from.text; }));
            if (peers.size() >= limits.connections || same >= limits.per_peer || !check_reach(from)) { ++refused; continue; }
            Peer& p = peers.emplace_back();
            p.socket = std::move(got).value();
            p.address = from.text;
            (void)p.socket.set_nonblocking(true);
            (void)p.socket.set_no_delay(true);
            (void)p.socket.set_keepalive(true);
        }
    }

    void greet(Peer& p) {
        const std::string& h = p.hello;
        const bool good = h.starts_with("LDV1 ") && h[69] == ' ' && (h[70] == 'R' || h[70] == 'S') && h[71] == '\n' &&
            std::all_of(h.begin() + 5, h.begin() + 69, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
        if (!good) { ++refused; p.over = true; return; }
        p.room = h.substr(5, 64);
        p.receiver = h[70] == 'R';
        p.since = Clock::now();
        std::size_t inside = 0;
        for (Peer& q : peers) {
            if (&q == &p || q.over || q.room != p.room) continue;
            ++inside;
            if (q.other != nullptr || q.receiver == p.receiver) continue;
            for (Peer* one : {&p, &q}) { one->out.insert(one->out.end(), {'O', 'K', '\n'}); one->since = Clock::now(); }
            p.other = &q;
            q.other = &p;
            ++pairs;
            return;
        }
        if (inside >= limits.per_room) { ++refused; p.over = true; }
    }

    void read(Peer& p) {
        if (p.room.empty()) {
            std::array<std::uint8_t, kHelloBytes> chunk;
            auto got = p.socket.receive(std::span(chunk).first(kHelloBytes - p.hello.size()));
            if (!got) { if (got.error().code != ErrorCode::WouldBlock) p.over = true; return; }
            if (got.value() == 0) { p.over = true; return; }
            p.hello.append(reinterpret_cast<const char*>(chunk.data()), got.value());
            if (p.hello.size() == kHelloBytes) greet(p);
            return;
        }
        if (p.other == nullptr) { p.over = true; return; } // parti, ou bavard avant l'appariement.
        Peer& to = *p.other;
        if (to.sent != 0) { to.out.erase(to.out.begin(), to.out.begin() + static_cast<std::ptrdiff_t>(to.sent)); to.sent = 0; }
        const std::size_t before = to.out.size();
        if (before >= kBuffer) return;
        to.out.resize(kBuffer);
        auto got = p.socket.receive(std::span(to.out).subspan(before));
        to.out.resize(before + (got ? got.value() : 0));
        if (!got) { if (got.error().code != ErrorCode::WouldBlock) p.ended = true; return; }
        if (got.value() == 0) { p.ended = true; return; }
        bytes += got.value();
        p.since = to.since = Clock::now();
        write(to);
    }

    void write(Peer& p) {
        while (p.pending() != 0) {
            auto sent = p.socket.send(std::span(p.out).subspan(p.sent));
            if (!sent) { if (sent.error().code != ErrorCode::WouldBlock) drop(p); return; }
            p.sent += sent.value();
        }
        p.out.clear();
        p.sent = 0;
    }

    void loop() {
        std::vector<PollEntry> entries;
        std::vector<Peer*> order;
        while (!stopping) {
            const auto now = Clock::now();
            for (Peer& p : peers) {
                const auto age = now - p.since;
                if (p.other == nullptr ? age > (p.room.empty() ? limits.hello : limits.waiting) : age > limits.silent) drop(p);
                // Un côté a fini : ses derniers octets sont livrés, puis la paire se ferme.
                if (p.ended && (p.other == nullptr || p.other->pending() == 0)) drop(p);
            }
            peers.remove_if([](const Peer& p) { return p.over; }); // les deux moitiés d'une paire tombent ensemble.
            open = peers.size();
            entries.assign(1, PollEntry{});
            entries[0].socket = listener.native();
            entries[0].want_read = true;
            order.clear();
            for (Peer& p : peers) {
                PollEntry e;
                e.socket = p.socket.native();
                e.want_read = !p.ended && (p.other == nullptr || p.other->pending() < kBuffer / 2);
                e.want_write = p.pending() != 0;
                if (!e.want_read && !e.want_write) continue;
                entries.push_back(e);
                order.push_back(&p);
            }
            if (!poll_sockets(entries, 200ms)) { std::this_thread::sleep_for(20ms); continue; }
            for (std::size_t i = 0; i < order.size(); ++i) {
                Peer& p = *order[i];
                const PollEntry& e = entries[i + 1];
                if (p.over) continue;
                if (e.writable) write(p);
                if (!p.over && (e.readable || e.failed) && e.want_read) read(p);
                else if (e.failed) drop(p);
            }
            if (entries[0].readable) accept();
        }
        peers.clear();
        open = 0;
    }
};

Relay::Relay(RelayLimits limits) : impl_(std::make_unique<Impl>()) { impl_->limits = limits; }
Relay::~Relay() { stop(); }

Result<Port> Relay::start(const IpAddress& address, Port port) {
    if (auto reach = check_reach(address); !reach) return Result<Port>::failure(reach.error());
    auto made = Socket::create(TransportProtocol::Tcp, address.family);
    if (!made) return Result<Port>::failure(made.error());
    Socket& listener = impl_->listener = std::move(made).value();
    if (auto r = listener.set_exclusive_bind(true); !r) return Result<Port>::failure(r.error());
#ifndef _WIN32
    if (auto r = listener.set_address_reuse(true); !r) return Result<Port>::failure(r.error()); // voir HttpServer::start.
#endif
    if (auto r = listener.bind(address, port); !r) return Result<Port>::failure(r.error());
    if (auto r = listener.listen(128); !r) return Result<Port>::failure(r.error());
    if (auto r = listener.set_nonblocking(true); !r) return Result<Port>::failure(r.error());
    auto bound = listener.bound_port();
    if (bound) impl_->thread = std::jthread([this] { impl_->loop(); });
    return bound;
}
void Relay::stop() {
    impl_->stopping = true;
    if (impl_->thread.joinable()) impl_->thread.join();
    impl_->listener.close();
}
RelayStats Relay::stats() const { return {impl_->pairs, impl_->bytes, impl_->refused, impl_->open}; }

} // namespace plpt::transfer
