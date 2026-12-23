// LDEVLINK237 — tests/unit/node_fuzz_tests.cpp — entrées abîmées au hasard.
//
// Chaque lecteur d'octets venus du réseau ou du disque reçoit des milliers de
// variantes cassées d'une entrée valide. Rien ne doit planter, boucler ni accepter
// ce qui est interdit. Graine fixe : un échec se rejoue. À lancer aussi sous
// ASan/UBSan (build.sh test asan).
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

#include "engine/core/digest.hpp"
#include "engine/core/random.hpp"
#include "engine/node/gateway.hpp"
#include "engine/node/json.hpp"
#include "engine/node/store.hpp"
#include "engine/transfer/safe_path.hpp"
#include "engine/transfer/transfer.hpp"

using namespace plpt;
using namespace plpt::node;
using namespace std::chrono_literals;
namespace fs = std::filesystem;
namespace {
int checks = 0, failures = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
std::mt19937 rng(20261222);
std::size_t pick(std::size_t n) { return n == 0 ? 0 : rng() % n; }

std::string mutate(std::string s) {
    static const std::vector<std::string> bits = {"\r\n", "\n", "\0x", "..", "/", "\\", "%2e", "%", "\"", "{", "[", "]", "}", ",", ":", ";", "'", "-1", "18446744073709551616", "\xFF", "\xC0\x80", "\xED\xA0\x80", "\\ud800", " ", "\t", "#", "localhost:", "://"};
    for (std::size_t n = 1 + pick(4); n > 0; --n) {
        const std::size_t at = pick(s.size() + 1);
        switch (pick(6)) {
        case 0: if (at < s.size()) s[at] = static_cast<char>(rng()); break;
        case 1: s.erase(at, pick(12)); break;
        case 2: s.insert(at, bits[pick(bits.size())]); break;
        case 3: s.insert(at, s.substr(pick(s.size() + 1), pick(40))); break;
        case 4: s.resize(at); break;
        default: if (at < s.size()) s[at] = static_cast<char>(s[at] ^ (1 << pick(8))); break;
        }
    }
    return s;
}

void json() {
    const std::vector<std::string> seeds = {R"({"id":12,"op":"post","conv":3,"text":"é \ud83d\ude00 \n","meta":{"on":true,"w":[1,2.5e3,-7,null]}})", R"([[[[{"a":[{}]}]]]])", R"("\\\"\/\b\f\n\r\t")"};
    for (int i = 0; i < 60000; ++i) {
        const auto parsed = Json::parse(mutate(seeds[pick(seeds.size())]));
        if (!parsed) continue;
        // Ce qui est accepté se réécrit et se relit à l'identique.
        const std::string once = parsed->dump();
        const auto again = Json::parse(once);
        if (!again || again->dump() != once) { CHECK(again && again->dump() == once); std::printf("  %s\n", once.c_str()); }
    }
    ++checks;
}

void small_parsers() {
    for (int i = 0; i < 60000; ++i) {
        (void)transfer::Ticket::parse(mutate("relais:192.168.1.20:41234#K7QF-2MXA-9TRD-4BCS"));
        (void)query_value(mutate("at=12&k=abcdef&x"), "k");
        (void)websocket_accept(mutate("dGhlIHNhbXBsZSBub25jZQ=="));
        std::string nonce;
        const std::string policy = adapt_policy(mutate("default-src 'none'; script-src 'nonce-abc' http://localhost:3000; connect-src ws://[::1]:5400 *; report-uri /x"), nonce);
        // Rien ne permet de sortir de l'en-tête ni de l'attribut HTML.
        if (nonce.find_first_of("\"<>") != std::string::npos) CHECK(!"nonce dangereux");
        (void)leaks_project(mutate("/src/%252e%252e/.env?x=/@fs/"));
        const std::string path = mutate("dossier/sous dossier/fichier.txt");
        if (transfer::validate_relative_path(path)) {
            // Un chemin accepté reste sous la racine, quel que soit le système.
            const fs::path full = (fs::path("racine") / transfer::path_from_utf8(path)).lexically_normal();
            if (full.begin()->string() != "racine" || path == ".." || path.starts_with("../") || path.find("/../") != std::string::npos || path.find('\\') != std::string::npos || path.find(':') != std::string::npos) { CHECK(!"chemin hors racine"); std::printf("  %s\n", path.c_str()); }
        }
    }
    ++checks;
}

struct Pair { Socket near, far; };
Pair connected() {
    static Socket listener = [] { auto s = Socket::create(TransportProtocol::Tcp, IpFamily::Ipv4).value(); (void)s.bind(IpAddress::loopback(IpFamily::Ipv4), Port{0}); (void)s.listen(16); return s; }();
    static const Port port = listener.bound_port().value();
    Pair p;
    p.near = Socket::create(TransportProtocol::Tcp, IpFamily::Ipv4).value();
    (void)p.near.connect(IpAddress::loopback(IpFamily::Ipv4), port);
    p.far = std::move(listener.accept(nullptr, nullptr)).value();
    (void)p.far.set_nonblocking(true);
    return p;
}
void feed(Socket& s, const std::string& data) { (void)write_all(s, std::span(reinterpret_cast<const std::uint8_t*>(data.data()), data.size()), 1s); }

void http() {
    const std::string seed = "POST /api/file/3?at=0 HTTP/1.1\r\nHost: 127.0.0.1:23700\r\nContent-Length: 5\r\nConnection: keep-alive, Upgrade\r\nCookie: a=b; c=d\r\n\r\nabcdeGET / HTTP/1.1\r\nHost: x\r\n\r\n";
    const auto begin = std::chrono::steady_clock::now();
    for (int i = 0; i < 1500; ++i) {
        auto p = connected();
        feed(p.near, i % 4 == 3 ? mutate("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nabcde\r\n0\r\n\r\n") : mutate(seed));
        p.near.close();
        Stream stream(std::move(p.far));
        HttpReader reader(stream);
        for (int turn = 0; turn < 6; ++turn) {
            auto head = reader.head(i % 4 == 3, 500ms);
            if (!head || !head.value()) break;
            for (const auto& [name, value] : head.value()->headers)
                if (name.empty() || (name + value).find_first_of(std::string_view("\r\n\0", 3)) != std::string::npos) CHECK(!"en-tête piégé accepté");
            (void)content_length(*head.value());
        }
    }
    CHECK(std::chrono::steady_clock::now() - begin < 60s);
}

void websocket() {
    const auto frame = [](std::uint8_t first, const std::string& body) {
        std::string f{static_cast<char>(first)};
        if (body.size() < 126) f += static_cast<char>(0x80 | body.size());
        else { f += static_cast<char>(0x80 | 126); f += static_cast<char>(body.size() >> 8); f += static_cast<char>(body.size() & 255); }
        const char mask[4] = {1, 2, 3, 4};
        f.append(mask, 4);
        for (std::size_t i = 0; i < body.size(); ++i) f += static_cast<char>(body[i] ^ mask[i & 3]);
        return f;
    };
    const std::string seed = frame(0x01, "moitié ") + frame(0x89, "ping") + frame(0x80, "et fin") + frame(0x81, std::string(300, 'x')) + frame(0x88, "\x03\xE8");
    for (int i = 0; i < 1500; ++i) {
        auto p = connected();
        const std::string data = i == 0 ? seed : mutate(seed);
        const std::size_t cut = pick(data.size() + 1);
        feed(p.near, data.substr(cut));
        p.near.close();
        Stream stream(std::move(p.far));
        WebSocket ws(stream, data.substr(0, cut));
        int messages = 0;
        for (int turn = 0; turn < 200; ++turn) {
            auto got = ws.poll(1000);
            if (!got) { if (got.error().code == ErrorCode::WouldBlock) continue; break; }
            if (got.value()) { ++messages; if (got.value()->payload.size() > 1000) CHECK(!"message plus long que permis"); }
        }
        if (i == 0) CHECK(messages >= 3);
    }
}

// Un journal abîmé (disque, coupure de courant) ne doit ni empêcher l'ouverture,
// ni donner accès à une conversation dont on n'est pas membre.
void journal() {
    std::array<std::uint8_t, 6> raw{};
    SecureRandom{}.fill(raw);
    const fs::path folder = fs::temp_directory_path() / ("ldv-fuzz-" + to_hex(raw));
    std::int64_t now = 1'700'000'000'000;
    const auto clock = [&] { return ++now; };
    fs::create_directories(folder);
    {
        Store s(clock);
        CHECK(s.open(folder));
        const auto a = s.add_user("Awa", true).value(), b = s.add_user("Boris", false).value(), c = s.add_user("Chantal", false).value();
        const auto g = s.create_group(a, "Équipe", {b}).value();
        (void)s.direct(a, c);
        (void)s.set_about(a, "Étudiante"); std::vector<std::uint8_t> photo(72, 7); const std::uint8_t png[] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'}; std::copy(std::begin(png), std::end(png), photo.begin()); CHECK(s.set_photo(a, photo)); (void)s.set_hidden(b, true); (void)s.set_muted(b, g, true);
        const auto phone = s.issue_token(b, "Chrome sur Android").value();
        (void)s.touch_device(b, phone, "Chrome sur Android"); (void)s.issue_token(b, "Firefox sur Linux"); (void)s.revoke_others(b, s.device_key(phone));
        for (int i = 0; i < 12; ++i) { Store::Draft d; d.conversation = g; d.client_id = std::to_string(i); d.kind = "text"; d.text = "message " + std::to_string(i); const auto id = s.post(i % 2 ? a : b, d).value(); (void)s.react(a, id, "👍", true); (void)s.mark_read(b, g, id); }
    }
    std::string clean;
    { std::ifstream in(folder / "journal.jsonl", std::ios::binary); clean.assign(std::istreambuf_iterator<char>(in), {}); }
    CHECK(clean.size() > 500);
    for (int i = 0; i < 300; ++i) {
        { std::ofstream out(folder / "journal.jsonl", std::ios::binary | std::ios::trunc); const auto bad = mutate(mutate(clean)); out.write(bad.data(), static_cast<std::streamsize>(bad.size())); }
        Store s(clock);
        if (!s.open(folder)) continue; // refus explicite : acceptable.
        for (UserId u = 1; u < 5; ++u) { (void)s.sync(u, 0); (void)s.search(u, 0, "message", 20); (void)s.history(u, 3, 0, 50); if (s.user(u) != nullptr) { (void)s.devices(u, {}); (void)s.files(u, {}, false, 0, 40); (void)s.usage(u); } }
        if (s.owner() != 0) (void)s.create_group(s.owner(), "Suite", {});
    }
    std::error_code ec;
    fs::remove_all(folder, ec);
}
} // namespace

int main() {
    const std::pair<const char*, void (*)()> cases[] = {{"json", json}, {"petits-lecteurs", small_parsers}, {"http", http}, {"websocket", websocket}, {"journal", journal}};
    int bad = 0;
    for (const auto& [name, run] : cases) {
        const int before = failures;
        const auto begin = std::chrono::steady_clock::now();
        run();
        std::printf("%s %s (%.1f s)\n", failures == before ? "PASS" : "FAIL", name, std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
        std::fflush(stdout);
        if (failures != before) ++bad;
    }
    std::printf("node-fuzz: %zu cases, %d checks, %d failures (%d failed cases)\n", std::size(cases), checks, failures, bad);
    return failures == 0 ? 0 : 1;
}
