// LDEVLINK237 — tests/integration/transfer_tests.cpp — transferts réels sur la
// boucle locale : vrais sockets, vrai TLS 1.3, vrais fichiers.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "engine/core/digest.hpp"
#include "engine/core/random.hpp"
#include "engine/core/secrets.hpp"
#include "engine/transfer/random_file.hpp"
#include "engine/transfer/safe_path.hpp"
#include "engine/transfer/relay.hpp"
#include "engine/transfer/transfer.hpp"

using namespace plpt;
using namespace plpt::transfer;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

namespace {
int checks = 0, failures = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)

struct Folder {
    fs::path path;
    explicit Folder(const char* name) {
        std::array<std::uint8_t, 6> raw{};
        SecureRandom{}.fill(raw);
        path = fs::temp_directory_path() / (std::string("ldv-test-") + name + "-" + to_hex(raw));
        fs::create_directories(path);
    }
    ~Folder() { std::error_code ec; fs::remove_all(path, ec); }
};

std::vector<std::uint8_t> noise(std::size_t size, std::uint32_t seed) {
    std::vector<std::uint8_t> out(size);
    std::uint32_t x = seed | 1u;
    for (auto& byte : out) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; byte = static_cast<std::uint8_t>(x); }
    return out;
}
void put(const fs::path& path, const std::vector<std::uint8_t>& data) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
}
std::vector<std::uint8_t> get(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
ReceiverConfig local(const fs::path& folder) {
    ReceiverConfig config;
    config.folder = folder;
    config.bind = IpAddress::loopback(IpFamily::Ipv4);
    config.accept = [](const Offer&) { return true; };
    config.stall = 3s;
    return config;
}
SendOptions quick() { SendOptions o; o.stall = 3s; o.attempts = 1; return o; }

// Mandataire TCP qui coupe toutes les connexions après `limit` octets : la seule
// façon honnête de reproduire une coupure réseau au milieu d'un envoi.
class Cutter {
public:
    Cutter(IpAddress target, Port port, std::uint64_t limit) : target_(std::move(target)), port_(port), left_(static_cast<std::int64_t>(limit)) {
        auto made = Socket::create(TransportProtocol::Tcp, IpFamily::Ipv4);
        listener_ = std::move(made).value();
        (void)listener_.bind(IpAddress::loopback(IpFamily::Ipv4), Port{0});
        (void)listener_.listen();
        (void)listener_.set_nonblocking(true);
        thread_ = std::jthread([this](std::stop_token stop) { run(stop); });
    }
    Port port() const { return listener_.bound_port().value(); }
    void heal() { left_ = std::int64_t{1} << 60; }
    std::vector<std::uint8_t> seen() { std::lock_guard lock(mutex_); return sample_; }
private:
    void run(std::stop_token stop) {
        std::vector<std::jthread> pairs;
        while (!stop.stop_requested()) {
            PollEntry e; e.socket = listener_.native(); e.want_read = true;
            if (!poll_sockets(std::span(&e, 1), 50ms) || !e.readable) continue;
            auto a = listener_.accept(nullptr, nullptr);
            auto b = Socket::create(TransportProtocol::Tcp, IpFamily::Ipv4);
            if (!a || !b || !b.value().connect(target_, port_)) continue;
            pairs.emplace_back([this, x = std::move(a).value(), y = std::move(b).value()](std::stop_token s) mutable {
                (void)x.set_nonblocking(true); (void)y.set_nonblocking(true);
                std::vector<std::uint8_t> buffer(64 * 1024);
                while (!s.stop_requested()) {
                    PollEntry p[2]; p[0].socket = x.native(); p[1].socket = y.native(); p[0].want_read = p[1].want_read = true;
                    if (!poll_sockets(p, 50ms)) return;
                    for (int i = 0; i < 2; ++i) {
                        if (p[i].failed) return;
                        if (!p[i].readable) continue;
                        auto got = (i == 0 ? x : y).receive(buffer);
                        if (!got) { if (got.error().code == ErrorCode::WouldBlock) continue; return; }
                        if (got.value() == 0) return;
                        { std::lock_guard lock(mutex_); if (sample_.size() < 4u << 20) sample_.insert(sample_.end(), buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(got.value())); }
                        if (left_.fetch_sub(static_cast<std::int64_t>(got.value())) < static_cast<std::int64_t>(got.value())) return;
                        if (!write_all(i == 0 ? y : x, std::span(buffer).first(got.value()), 3s)) return;
                    }
                }
            });
        }
    }
    IpAddress target_; Port port_; std::atomic<std::int64_t> left_;
    Socket listener_; std::mutex mutex_; std::vector<std::uint8_t> sample_; std::jthread thread_;
};

void paths() {
    for (const char* good : {"a.txt", "dossier/été à Douala.jpg", "a/b/c/d", ".env", "日本.txt", "COMA.txt", "archive.tar.gz"}) CHECK(validate_relative_path(good));
    for (const char* bad : {"", "/etc/passwd", "../x", "a/../../x", "a//b", "a/", "C:/x", "C:\\x", "a\\b", "x:flux", "CON", "con.txt", "a/NUL.log", "COM1",
            "LPT9.txt", "fin.", "fin ", " debut", "a/./b", "x\ny", "x\x7f", "q?", "\xC0\xAF", "photo\xE2\x80\xAEgpj.exe", "COM\xC2\xB9"}) CHECK(!validate_relative_path(bad));
    CHECK(!validate_relative_path(std::string(2000, 'a')));
    CHECK(!validate_relative_path(std::string("a\0b", 3)));
    std::string deep = "a"; for (int i = 0; i < 40; ++i) deep += "/a";
    CHECK(!validate_relative_path(deep));
    Folder f("noms");
    put(f.path / "x.txt", {1}); put(f.path / "x (2).txt", {1});
    CHECK(unused_name(f.path / "x.txt").filename() == "x (3).txt");
    CHECK(unused_name(f.path / "neuf.txt").filename() == "neuf.txt");
}

void tickets() {
    auto t = Ticket::parse(" 192.168.1.20:41234#k7qf-2mxa-9trd-4bcs\n");
    CHECK(t && t.value().port.value == 41234 && t.value().text() == "192.168.1.20:41234#K7QF-2MXA-9TRD-4BCS");
    auto six = Ticket::parse("[::1]:80#K7QF-2MXA-9TRD-4BCS");
    CHECK(six && Ticket::parse(six.value().text()));
    for (const char* bad : {"", "192.168.1.20", "192.168.1.20:0#K7QF-2MXA-9TRD-4BCS", "192.168.1.20:70000#K7QF-2MXA-9TRD-4BCS",
            "exemple.com:80#K7QF-2MXA-9TRD-4BCS", "192.168.1.20:80#COURT", ":80#K7QF-2MXA-9TRD-4BCS"}) CHECK(!Ticket::parse(bad));
}

void folder_round_trip() {
    Folder from("src"), to("dst");
    const auto big = noise(9 * 1024 * 1024 + 123, 7);
    put(from.path / "projet" / "gros.bin", big);
    put(from.path / "projet" / "vide.txt", {});
    put(from.path / "projet" / "sous" / path_from_utf8("été.txt"), {'o', 'k'});
    put(from.path / "projet" / "exact.bin", noise(1024 * 1024, 3));
    Offer seen;
    auto config = local(to.path);
    config.accept = [&](const Offer& offer) { seen = offer; return true; };
    Receiver receiver(config);
    auto ticket = receiver.start();
    CHECK(ticket);
    Sender sender(quick());
    auto sent = sender.send(ticket.value(), {from.path / "projet"});
    CHECK(sent);
    if (!sent) { std::printf("  %s\n", sent.error().message.c_str()); return; }
    CHECK(receiver.wait_finished(5s));
    CHECK(seen.files.size() == 4 && seen.total_bytes() == big.size() + 2 + 1024 * 1024);
    CHECK(get(to.path / "projet" / "gros.bin") == big);
    CHECK(fs::file_size(to.path / "projet" / "vide.txt") == 0);
    CHECK(get(to.path / "projet" / "sous" / path_from_utf8("été.txt")) == (std::vector<std::uint8_t>{'o', 'k'}));
    CHECK(!fs::exists(to.path / ".ldevlink237"));
    // Le ticket n'est pas réutilisable.
    CHECK(!sender.send(ticket.value(), {from.path / "projet"}));
#ifdef _WIN32
    CHECK(fs::exists((to.path / "projet" / "gros.bin").wstring() + L":Zone.Identifier"));
#endif
    // Deuxième envoi : rien n'est écrasé ni mélangé.
    Receiver again(local(to.path));
    auto second = again.start();
    CHECK(second && Sender(quick()).send(second.value(), {from.path / "projet"}));
    CHECK(get(to.path / "projet (2)" / "gros.bin") == big);
}

void refusals() {
    Folder from("src"), to("dst");
    put(from.path / "a.bin", noise(300000, 1));
    { // refus humain
        auto config = local(to.path);
        config.accept = [](const Offer&) { return false; };
        Receiver receiver(config);
        auto ticket = receiver.start();
        auto sent = Sender(quick()).send(ticket.value(), {from.path / "a.bin"});
        CHECK(!sent && sent.error().code == ErrorCode::PermissionDenied);
        CHECK(fs::is_empty(to.path));
    }
    { // mauvais code : aucune offre n'atteint le destinataire
        std::atomic<int> asked{0};
        auto config = local(to.path);
        config.accept = [&](const Offer&) { ++asked; return true; };
        Receiver receiver(config);
        auto ticket = receiver.start().value();
        ticket.code = "K7QF-2MXA-9TRD-4BCS";
        auto sent = Sender(quick()).send(ticket, {from.path / "a.bin"});
        CHECK(!sent && asked == 0 && fs::is_empty(to.path));
        CHECK(receiver.status().refused_handshakes >= 1);
    }
    { // limite de taille
        auto config = local(to.path);
        config.max_bytes = 1000;
        Receiver receiver(config);
        auto ticket = receiver.start();
        CHECK(!Sender(quick()).send(ticket.value(), {from.path / "a.bin"}));
    }
    { // sans fonction d'accord, tout est refusé
        auto config = local(to.path);
        config.accept = nullptr;
        Receiver receiver(config);
        auto ticket = receiver.start();
        CHECK(!Sender(quick()).send(ticket.value(), {from.path / "a.bin"}));
    }
    { // un curieux muet n'empêche pas un vrai envoi
        Receiver receiver(local(to.path));
        auto ticket = receiver.start();
        std::vector<Socket> mute;
        for (int i = 0; i < 6; ++i) {
            auto s = Socket::create(TransportProtocol::Tcp, IpFamily::Ipv4);
            CHECK(s && s.value().connect(ticket.value().address, ticket.value().port));
            mute.push_back(std::move(s).value());
        }
        CHECK(Sender(quick()).send(ticket.value(), {from.path / "a.bin"}));
    }
    CHECK(!Sender(quick()).send(Ticket{IpAddress::loopback(IpFamily::Ipv4), Port{1}, "K7QF-2MXA-9TRD-4BCS"}, {from.path / "absent"}));
}

void resume_after_cut() {
    Folder from("src"), to("dst");
    const auto data = noise(24 * 1024 * 1024, 99);
    put(from.path / "film.bin", data);
    std::atomic<int> asked{0};
    auto config = local(to.path);
    config.accept = [&](const Offer&) { ++asked; return true; };
    Receiver receiver(config);
    auto ticket = receiver.start().value();
    Cutter cutter(ticket.address, ticket.port, 12 * 1024 * 1024);
    Ticket through = ticket;
    through.port = cutter.port();
    { // coupure sans relance : échec visible, rien de rangé
        auto first = Sender(quick()).send(through, {from.path / "film.bin"});
        CHECK(!first);
        CHECK(!fs::exists(to.path / "film.bin"));
    }
    cutter.heal();
    auto options = quick();
    options.attempts = 4;
    auto sent = Sender(options).send(through, {from.path / "film.bin"});
    CHECK(sent);
    if (!sent) { std::printf("  %s\n", sent.error().message.c_str()); return; }
    CHECK(sent.value().resumed_bytes >= 4 * 1024 * 1024);
    CHECK(sent.value().progress.moved_bytes + sent.value().resumed_bytes == data.size());
    CHECK(get(to.path / "film.bin") == data);
    CHECK(asked == 2); // deux envois demandés par l'humain, aucune question pour les relances.
    // Ce qui passe sur le fil est chiffré : ni le nom, ni le contenu n'y figurent.
    const auto wire = cutter.seen();
    const std::string name = "film.bin";
    CHECK(std::search(wire.begin(), wire.end(), name.begin(), name.end()) == wire.end());
    CHECK(std::search(wire.begin(), wire.end(), data.begin(), data.begin() + 32) == wire.end());
}

void automatic_retry() {
    Folder from("src"), to("dst");
    const auto data = noise(16 * 1024 * 1024, 5);
    put(from.path / "v.bin", data);
    Receiver receiver(local(to.path));
    auto ticket = receiver.start().value();
    Cutter cutter(ticket.address, ticket.port, 8 * 1024 * 1024);
    ticket.port = cutter.port();
    auto options = quick();
    options.attempts = 5;
    Sender sender(options);
    std::jthread healer([&] { std::this_thread::sleep_for(700ms); cutter.heal(); });
    auto sent = sender.send(ticket, {from.path / "v.bin"});
    CHECK(sent && sent.value().attempts >= 2 && get(to.path / "v.bin") == data);
}

void poisoned_resume() {
    // Un fichier partiel trafiqué, ou une source modifiée à date égale, ne doit
    // jamais produire un fichier mélangé.
    Folder from("src"), to("dst");
    auto data = noise(8 * 1024 * 1024, 21);
    const fs::path source = from.path / "d.bin";
    put(source, data);
    const auto when = fs::last_write_time(source);
    Receiver receiver(local(to.path));
    auto ticket = receiver.start().value();
    {
        Cutter cutter(ticket.address, ticket.port, 5 * 1024 * 1024);
        auto through = ticket;
        through.port = cutter.port();
        CHECK(!Sender(quick()).send(through, {source}));
    }
    std::this_thread::sleep_for(300ms);
    fs::path part;
    for (const auto& entry : fs::directory_iterator(to.path / ".ldevlink237")) if (entry.path().extension() == ".part") part = entry.path();
    CHECK(!part.empty());
    {
        auto file = RandomFile::open_write(part);
        std::array<std::uint8_t, 16> junk{};
        for (std::uint64_t at = 0; at < data.size(); at += 2 * 1024 * 1024) CHECK(file.value().write_at(at + 100, junk));
    }
    for (std::size_t i = 1024 * 1024 + 5; i < data.size(); i += 3 * 1024 * 1024) data[i] ^= 0xFF;
    put(source, data);
    fs::last_write_time(source, when);
    auto sent = Sender(quick()).send(ticket, {source});
    CHECK(sent && get(to.path / "d.bin") == data);
}

void cancel_and_limit() {
    Folder from("src"), to("dst");
    put(from.path / "l.bin", noise(6 * 1024 * 1024, 2));
    {
        Receiver receiver(local(to.path));
        auto ticket = receiver.start().value();
        auto options = quick();
        options.bytes_per_second = 4 * 1024 * 1024;
        const auto begin = std::chrono::steady_clock::now();
        CHECK(Sender(options).send(ticket, {from.path / "l.bin"}));
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        CHECK(took > 1.2 && took < 3.0);
    }
    {
        Receiver receiver(local(to.path));
        auto ticket = receiver.start().value();
        auto options = quick();
        options.bytes_per_second = 512 * 1024;
        options.attempts = 5;
        Sender sender(options);
        std::jthread stopper([&] { std::this_thread::sleep_for(400ms); sender.cancel(); });
        const auto begin = std::chrono::steady_clock::now();
        auto sent = sender.send(ticket, {from.path / "l.bin"});
        CHECK(!sent && sent.error().code == ErrorCode::Cancelled);
        CHECK(std::chrono::steady_clock::now() - begin < 3s);
    }
}

// Relais : même protocole, mêmes garanties, mais par un tiers qui ne sait rien.
std::string relay_say(Port port, const std::string& text, std::chrono::milliseconds wait) {
    auto s = Socket::create(TransportProtocol::Tcp, IpFamily::Ipv4).value();
    CHECK(s.set_nonblocking(true));
    CHECK(connect_with_timeout(s, IpAddress::loopback(IpFamily::Ipv4), port, 2s));
    (void)s.send(std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
    std::array<std::uint8_t, 64> in{};
    auto got = read_some(s, in, wait);
    if (!got) return got.error().code == ErrorCode::TimedOut || got.error().code == ErrorCode::WouldBlock ? "attente" : "fermé";
    return got.value() == 0 ? "fermé" : std::string(in.begin(), in.begin() + static_cast<std::ptrdiff_t>(got.value()));
}

void relayed() {
    Folder from("src"), to("dst");
    put(from.path / "gros.bin", noise(24 * 1024 * 1024 + 17, 21));
    RelayLimits limits;
    limits.hello = 400ms;
    Relay relay(limits);
    const Port port = relay.start(IpAddress::loopback(IpFamily::Ipv4), Port{0}).value();
    {
        auto config = local(to.path);
        config.relay = IpAddress::loopback(IpFamily::Ipv4);
        config.relay_port = port;
        Receiver receiver(config);
        const auto ticket = receiver.start().value();
        CHECK(ticket.relayed && ticket.text().starts_with("relais:127.0.0.1:"));
        CHECK(Ticket::parse(ticket.text()).value().text() == ticket.text());
        // Mauvais code : autre salon, donc personne en face ; rien n'est reçu.
        auto wrong = ticket;
        wrong.code = generate_invite_code().value().text;
        auto options = quick();
        options.attempts = 1;
        Sender lost(options);
        std::jthread stopper([&] { std::this_thread::sleep_for(500ms); lost.cancel(); });
        CHECK(!lost.send(wrong, {from.path / "gros.bin"}));
        CHECK(Sender(quick()).send(ticket, {from.path / "gros.bin"}));
        CHECK(receiver.wait_finished(5s));
        CHECK(get(to.path / "gros.bin") == get(from.path / "gros.bin"));
        CHECK(relay.stats().bytes > 24 * 1024 * 1024 && relay.stats().pairs >= 2);
    }
    // Appelants hostiles, sur un relais aux salons étroits.
    limits.per_room = 3;
    Relay narrow(limits);
    const Port tight = narrow.start(IpAddress::loopback(IpFamily::Ipv4), Port{0}).value();
    const std::string room(64, 'a');
    CHECK(relay_say(port, "GET / HTTP/1.1\r\n" + std::string(80, 'x'), 1s) == "fermé");
    CHECK(relay_say(port, "LDV1 " + std::string(64, 'Z') + " R\n", 1s) == "fermé");
    CHECK(relay_say(port, "LDV1", 1500ms) == "fermé");                      // muet : délai de politesse.
    CHECK(relay_say(port, "LDV1 " + room + " R\ntrop tôt", 1s) == "fermé"); // parle avant l'appariement.
    {
        std::vector<Socket> held;
        for (int i = 0; i < 3; ++i) {
            held.push_back(Socket::create(TransportProtocol::Tcp, IpFamily::Ipv4).value());
            CHECK(held.back().set_nonblocking(true));
            CHECK(connect_with_timeout(held.back(), IpAddress::loopback(IpFamily::Ipv4), tight, 2s));
            const std::string hello = "LDV1 " + room + " R\n";
            CHECK(held.back().send(std::span(reinterpret_cast<const std::uint8_t*>(hello.data()), hello.size())));
        }
        std::this_thread::sleep_for(300ms);
        CHECK(relay_say(tight, "LDV1 " + room + " R\n", 1s) == "fermé");     // salon plein.
        CHECK(relay_say(tight, "LDV1 " + room + " S\n", 1s) == "OK\n");      // l'autre rôle est apparié.
    }
    // Le verrou : aucune adresse d'Internet, d'aucun côté.
    const auto far = IpAddress::parse("203.0.113.9").value();
    CHECK(!check_reach(far) && check_reach(IpAddress::parse("192.168.1.4").value()));
    CHECK(!Relay().start(far, Port{0}));
    CHECK(!relay_dial(far, port, room, false, 100ms, nullptr));
    auto config = local(to.path);
    config.relay = far;
    config.relay_port = port;
    CHECK(!Receiver(config).start());
    Ticket ticket{far, port, generate_invite_code().value().text};
    const auto begin = std::chrono::steady_clock::now();
    CHECK(!Sender(quick()).send(ticket, {from.path / "gros.bin"}));
    CHECK(std::chrono::steady_clock::now() - begin < 1s);                   // refus, pas délai réseau.
}

void bench(std::uint64_t megabytes) {
    Folder from("src"), to("dst");
    {
        std::ofstream out(from.path / "b.bin", std::ios::binary);
        const auto chunk = noise(8 * 1024 * 1024, 11);
        for (std::uint64_t i = 0; i < megabytes / 8; ++i) out.write(reinterpret_cast<const char*>(chunk.data()), static_cast<std::streamsize>(chunk.size()));
    }
    for (const unsigned streams : {1u, 2u, 4u, 6u}) for (int turn = 0; turn < 2; ++turn) {
        Receiver receiver(local(to.path));
        auto ticket = receiver.start().value();
        auto options = quick();
        options.streams = streams;
        auto sent = Sender(options).send(ticket, {from.path / "b.bin"});
        std::printf("bench flux=%u essai=%d %s %.0f Mo/s\n", streams, turn + 1, sent ? "ok" : sent.error().message.c_str(),
            sent ? sent.value().progress.bytes_per_second() / 1e6 : 0.0);
        std::error_code ec;
        for (const auto& f : receiver.status().files) fs::remove(f.path, ec);
    }
}
} // namespace

int main(int argc, char** argv) {
    if (argc == 3 && std::strcmp(argv[1], "--bench") == 0) { bench(std::strtoull(argv[2], nullptr, 10)); return 0; }
    const std::pair<const char*, void (*)()> cases[] = {{"chemins", paths}, {"tickets", tickets}, {"dossier", folder_round_trip},
        {"refus", refusals}, {"reprise", resume_after_cut}, {"relance", automatic_retry}, {"reprise-piegee", poisoned_resume}, {"debit-annulation", cancel_and_limit}, {"relais", relayed}};
    int bad = 0;
    for (const auto& [name, run] : cases) {
        const int before = failures;
        const auto begin = std::chrono::steady_clock::now();
        run();
        std::printf("%s %s (%.1f s)\n", failures == before ? "PASS" : "FAIL", name, std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
        std::fflush(stdout);
        if (failures != before) ++bad;
    }
    std::printf("transfer: %zu cases, %d checks, %d failures (%d failed cases)\n", std::size(cases), checks, failures, bad);
    return failures == 0 ? 0 : 1;
}
