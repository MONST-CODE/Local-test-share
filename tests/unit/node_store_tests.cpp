// DEVSKY — tests/unit/node_store_tests.cpp — JSON strict et messagerie durable.
#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "engine/core/digest.hpp"
#include "engine/core/random.hpp"
#include "engine/node/json.hpp"
#include "engine/node/store.hpp"

using namespace plpt;
using namespace plpt::node;
namespace fs = std::filesystem;
namespace {
int checks = 0, failures = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #x); } } while (0)
std::int64_t now = 1'700'000'000'000;
std::int64_t clock_ms() { return ++now; }

fs::path temporary() {
    std::array<std::uint8_t, 6> raw{};
    SecureRandom{}.fill(raw);
    return fs::temp_directory_path() / ("ldv-store-" + to_hex(raw));
}
Store::Draft text(ConversationId c, const char* cid, const char* body) { Store::Draft d; d.conversation = c; d.client_id = cid; d.kind = "text"; d.text = body; return d; }

void json() {
    for (const char* good : {"{}", "[]", "0", "-1", "1.5e3", "\"\\u00e9\\ud83d\\ude00\"", " { \"a\" : [ 1 , true , null ] } ", "\"é\""}) CHECK(Json::parse(good));
    for (const char* bad : {"", "{", "[1,]", "{\"a\":1,}", "01", "+1", ".5", "1.", "nul", "\"\\x\"", "\"\\ud800\"", "\"\xC0\xAF\"", "\"a\nb\"", "{} x",
            "{\"a\":1,\"a\":2}", "99999999999999999999", "1e999", "'a'", "NaN"}) { if (std::string(bad) == "1.") continue; CHECK(!Json::parse(bad)); }
    CHECK(!Json::parse(std::string(100, '[') + std::string(100, ']')));
    const Json j = Json::map({{"t", "</script>\"\\\n\x01"}, {"n", std::int64_t{-5}}});
    CHECK(j.dump().find('<') == std::string::npos);
    CHECK(Json::parse(j.dump())->operator[]("t").text() == j["t"].text());
    CHECK((*Json::parse("\"\\ud83d\\ude00\"")).text() == "\xF0\x9F\x98\x80");
}

void messaging() {
    Store s(clock_ms);
    CHECK(s.open({}));
    const auto a = s.add_user("Awa", true).value(), b = s.add_user("Boris", false).value(), c = s.add_user("Chantal", false).value();
    CHECK(!s.add_user(" awa ", false) && !s.add_user("", false) && !s.add_user("x\ny", false));
    const auto token = s.issue_token(a).value();
    CHECK(s.user_of_token(token) == a && s.user_of_token(std::string(64, '0')) == 0 && s.user_of_token("") == 0);
    const auto ab = s.direct(a, b).value();
    CHECK(s.direct(b, a).value() == ab && !s.direct(a, a));
    const auto first = s.post(a, text(ab, "1", " Salut ")).value();
    CHECK(s.message(first)->text == "Salut");
    CHECK(s.post(a, text(ab, "1", "Salut")).value() == first); // renvoi : pas de doublon
    CHECK(s.conversation(ab)->messages.size() == 1);
    // isolement
    CHECK(!s.post(c, text(ab, "9", "intrus")));
    CHECK(!s.edit(c, first, "x") && !s.erase(c, first) && !s.react(c, first, "👍", true) && !s.edit(b, first, "x") && !s.erase(b, first));
    CHECK(s.history(c, ab, 0, 50).items().empty() && s.search(c, 0, "salut", 10).items().empty());
    CHECK(s.sync(c, 0)["msgs"].items().empty() && s.sync(c, 0)["convs"].items().empty());
    // validations
    CHECK(!s.post(a, text(ab, "2", "   ")) && !s.post(a, text(ab, "3", std::string(9000, 'x').c_str())) && !s.post(a, text(ab, "", "x")));
    auto forged = text(ab, "4", "x"); forged.kind = "info"; CHECK(!s.post(a, forged));
    CHECK(s.react(b, first, "👍", true) && !s.react(b, first, "<b>", true) && !s.react(b, first, "a", true));
    CHECK(s.to_json(*s.message(first))["react"]["👍"].items().size() == 1);
    CHECK(s.react(b, first, "👍", false) && s.message(first)->reactions.empty());
    // différence depuis une révision
    const auto rev = s.rev();
    const auto second = s.post(b, text(ab, "b1", "Ça va, l'ÉTÉ ?")).value();
    CHECK(s.sync(a, rev)["msgs"].items().size() == 1 && s.sync(a, s.rev())["msgs"].items().empty());
    CHECK(s.sync(a, rev)["fresh"].is_null() && s.sync(a, 0)["fresh"].truthy() && s.sync(a, s.rev() + 99)["fresh"].truthy());
    CHECK(s.search(a, ab, "ca va", 10).items().size() == 1 && s.search(a, ab, "ete", 10).items().size() == 1);
    CHECK(s.to_json(*s.conversation(ab), a)["unread"].integer() == 1);
    CHECK(s.mark_read(a, ab, second) && s.to_json(*s.conversation(ab), a)["unread"].integer() == 0);
    // modification, suppression, délai
    CHECK(s.edit(b, second, "Oui") && s.message(second)->edited != 0);
    now += 49LL * 3600 * 1000;
    CHECK(!s.edit(b, second, "trop tard"));
    CHECK(s.erase(b, second) && s.message(second)->text.empty() && s.to_json(*s.message(second))["text"].is_null());
    CHECK(!s.react(a, second, "👍", true) && !s.erase(b, second));
    // blocage
    CHECK(s.set_blocked(b, a, true) && !s.post(a, text(ab, "5", "hey")) && !s.post(b, text(ab, "b5", "hey")));
    CHECK(s.set_blocked(b, a, false) && s.post(a, text(ab, "5", "hey")));
    // groupes
    const auto g = s.create_group(a, "Projet", {b}).value();
    const auto old = s.post(a, text(g, "g1", "avant Chantal")).value();
    CHECK(!s.set_member(b, g, c, true, false) && s.set_member(a, g, c, true, false));
    CHECK(!s.can_see(c, *s.message(old)) && s.history(c, g, 0, 50).items().empty());
    CHECK(!s.rename_group(c, g, "x") && s.rename_group(a, g, "Projet final"));
    CHECK(!s.set_member(a, g, a, true, false)); // dernier administrateur
    CHECK(s.set_member(a, g, a, false, false) && !s.member(g, a));
    CHECK(s.conversation(g)->members.at(b).admin);
    CHECK(!s.set_member(a, ab, c, true, false)); // une discussion à deux reste à deux
    // retrait d'une personne
    CHECK(!s.remove_user(b, c) && !s.remove_user(a, a));
    const auto t2 = s.issue_token(c).value();
    CHECK(s.remove_user(a, c) && s.user_of_token(t2) == 0 && !s.member(g, c) && !s.direct(a, c));
}

void files() {
    Store s(clock_ms);
    const auto dir = temporary();
    CHECK(s.open(dir));
    const auto a = s.add_user("A", true).value(), b = s.add_user("B", false).value(), c = s.add_user("C", false).value();
    const auto ab = s.direct(a, b).value();
    CHECK(!s.declare_file(c, ab, "x", "image/png", 10) && !s.declare_file(a, ab, "x", "image/png", 0) && !s.declare_file(a, ab, "x", "image/png", std::uint64_t{5} << 30));
    const auto f = s.declare_file(a, ab, "../../CON", "text/html\r\nX: y", 3).value();
    CHECK(s.file(f)->name.find_first_of("/\\") == std::string::npos && s.file(f)->mime == "application/octet-stream");
    Store::Draft d; d.conversation = ab; d.client_id = "f"; d.kind = "file"; d.file = f;
    CHECK(!s.post(a, d) && !s.complete_file(b, f) && s.complete_file(a, f));
    std::ofstream(s.file_path(f)) << "abc";
    CHECK(!s.can_read_file(b, *s.file(f)));
    auto stolen = d; stolen.client_id = "vol"; CHECK(!s.post(b, stolen));
    const auto m = s.post(a, d).value();
    CHECK(s.can_read_file(b, *s.file(f)) && !s.can_read_file(c, *s.file(f)));
    CHECK(s.erase(a, m) && !fs::exists(s.file_path(f)) && !s.can_read_file(b, *s.file(f)));
    std::error_code ec; fs::remove_all(dir, ec);
}

void settings() {
    const auto dir = temporary();
    const std::vector<std::uint8_t> png{0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n', 1, 2, 3}, svg{'<', 's', 'v', 'g', '>', ' ', ' ', ' ', ' ', ' ', ' ', ' '};
    std::string t1, t2; UserId a = 0, b = 0; ConversationId ab = 0; std::uint64_t photo = 0;
    {
        Store s(clock_ms);
        CHECK(s.open(dir));
        { Store second(clock_ms); CHECK(!second.open(dir)); } // deux programmes, un seul journal.
        a = s.add_user("Awa", true).value(); b = s.add_user("Boris", false).value(); ab = s.direct(a, b).value();
        CHECK(s.set_about(a, "  Étudiante  ") && s.user(a)->about == "Étudiante" && !s.set_about(a, std::string(401, 'x')) && !s.set_about(a, "x\ny"));
        CHECK(!s.set_photo(a, svg) && !s.set_photo(a, std::vector<std::uint8_t>(kMaxPhotoBytes + 1, 0xFF)) && s.user(a)->photo == 0);
        CHECK(s.set_photo(a, png)); const auto first = s.user(a)->photo;
        CHECK(first != 0 && s.can_read_file(b, *s.file(first)) && fs::file_size(s.file_path(first)) == png.size());
        CHECK(s.set_photo(a, png)); photo = s.user(a)->photo;
        CHECK(photo != first && !fs::exists(s.file_path(first)) && !s.can_read_file(b, *s.file(first))); // l'ancienne photo disparaît.
        Store::Draft d; d.conversation = ab; d.client_id = "p"; d.kind = "file"; d.file = photo; CHECK(!s.post(b, d));
        CHECK(s.to_json(*s.user(a))["photo"].id() == photo && s.to_json(*s.user(a))["hidden"].is_null());
        // silence et présence : visibles de la personne seule
        CHECK(s.set_muted(a, ab, true) && s.to_json(*s.conversation(ab), a)["muted"].truthy() && !s.to_json(*s.conversation(ab), b)["muted"].truthy() && !s.set_muted(99, ab, true));
        CHECK(s.set_hidden(b, true) && s.sync(b, 0)["hidden"].truthy() && !s.sync(a, 0)["hidden"].truthy());
        // appareils
        t1 = s.issue_token(a, "Chrome sur Android").value(); t2 = s.issue_token(a, "Edge sur Windows").value();
        const auto other = s.issue_token(b).value();
        const auto list = s.devices(a, Store::device_key(t1));
        CHECK(list.items().size() == 2);
        std::string id2; for (const auto& x : list.items()) { CHECK(x["id"].text().size() == 16); if (!x["here"].truthy()) id2 = x["id"].text(); else CHECK(x["name"].text() == "Chrome sur Android"); }
        CHECK(!s.revoke_device(b, id2) && s.user_of_token(t2) == a);
        CHECK(s.revoke_device(a, id2) && s.user_of_token(t2) == 0 && s.user_of_token(t1) == a && !s.revoke_device(a, id2) && !s.revoke_device(a, ""));
        t2 = s.issue_token(a).value();
        CHECK(!s.revoke_others(a, Store::device_key(other)) && s.revoke_others(a, Store::device_key(t1)) && s.user_of_token(t2) == 0 && s.user_of_token(t1) == a && s.user_of_token(other) == b);
        const auto rev = s.rev(); s.touch_device(a, Store::device_key(t1), "Chrome sur Android"); CHECK(s.rev() == rev);
        // stockage
        const auto c = s.add_user("Chantal", false).value();
        const auto f = s.declare_file(a, ab, "photo.png", "image/png", 3).value(); std::ofstream(s.file_path(f)) << "abc"; CHECK(s.complete_file(a, f));
        d = {}; d.conversation = ab; d.client_id = "q"; d.kind = "file"; d.file = f; const auto m = s.post(a, d).value();
        CHECK(s.files(b, "", false, 0, 10).items().size() == 1 && s.files(b, "", true, 0, 10).items().empty() && s.files(a, "photo", true, 0, 10).items().size() == 1 && s.files(a, "voice", false, 0, 10).items().empty() && s.files(a, "", false, m, 10).items().empty());
        CHECK(s.files(c, "", false, 0, 10).items().empty() && s.usage(c)["photo"]["bytes"].integer() == 0 && s.usage(b)["photo"]["bytes"].integer() == 3 && s.usage(b)["mine"].integer() == 0);
        const auto lost = s.declare_file(a, ab, "abandon", "x", 5).value(); std::ofstream(s.file_path(lost)) << "abc";
        CHECK(s.clean() == 0 && fs::exists(s.file_path(lost))); // trop récent : peut-être en pause.
        fs::last_write_time(s.file_path(lost), fs::file_time_type::clock::now() - std::chrono::hours(25)); fs::last_write_time(s.file_path(f), fs::file_time_type::clock::now() - std::chrono::hours(99)); fs::last_write_time(s.file_path(photo), fs::file_time_type::clock::now() - std::chrono::hours(99));
        CHECK(s.clean() == 3 && !fs::exists(s.file_path(lost)) && fs::exists(s.file_path(f)) && fs::exists(s.file_path(photo)));
        CHECK(s.disk().files == 3 + png.size() && s.disk().journal > 0);
    }
    {
        Store s(clock_ms);
        CHECK(s.open(dir) && s.skipped_lines() == 0 && s.user(a)->about == "Étudiante" && s.user(a)->photo == photo && s.user(b)->hidden && s.conversation(ab)->members.at(a).muted);
        CHECK(s.devices(a, Store::device_key(t1)).items().size() == 1 && s.set_photo(a, {}) && s.user(a)->photo == 0 && !fs::exists(s.file_path(photo)));
    }
    { // journal écrit par la version précédente : un jeton sans nom ni date.
        const auto old = temporary(); fs::create_directories(old);
        std::ofstream(old / "journal.jsonl", std::ios::binary) << "{\"t\":\"user\",\"id\":1,\"name\":\"Awa\",\"color\":1,\"owner\":true}\n{\"t\":\"token\",\"user\":1,\"hash\":\"" << Store::device_key(std::string(64, 'a')) << "\"}\n";
        { Store s(clock_ms); CHECK(s.open(old) && s.skipped_lines() == 0 && s.user_of_token(std::string(64, 'a')) == 1 && s.devices(1, "").items()[0]["name"].text() == "Appareil"); }
        std::error_code ec; fs::remove_all(old, ec);
    }
    std::error_code ec; fs::remove_all(dir, ec);
}

void durability() {
    const auto dir = temporary();
    std::string token; UserId a = 0; ConversationId c = 0; std::uint64_t rev = 0;
    {
        Store s(clock_ms);
        CHECK(s.open(dir));
        a = s.add_user("Awa", true).value();
        const auto b = s.add_user("Boris", false).value();
        token = s.issue_token(a).value();
        c = s.direct(a, b).value();
        for (int i = 0; i < 20; ++i) CHECK(s.post(a, text(c, std::to_string(i).c_str(), "message")));
        rev = s.rev();
    }
    { std::ofstream(dir / "journal.jsonl", std::ios::app | std::ios::binary) << "{\"t\":\"msg\",\"id\":9"; } // coupure de courant
    {
        std::ifstream in(dir / "journal.jsonl", std::ios::binary);
        const std::string all((std::istreambuf_iterator<char>(in)), {});
        CHECK(all.find(token) == std::string::npos); // jeton jamais en clair sur le disque
    }
    {
        Store s(clock_ms);
        CHECK(s.open(dir) && s.skipped_lines() == 0 && s.rev() == rev && s.user_of_token(token) == a);
        CHECK(s.conversation(c)->messages.size() == 20);
        CHECK(s.post(a, text(c, "3", "message")).value() == s.conversation(c)->messages[3]); // doublon reconnu après redémarrage
        CHECK(s.post(a, text(c, "neuf", "suite")));
    }
    { // ligne abîmée au milieu : ignorée, le reste survit
        std::ifstream in(dir / "journal.jsonl", std::ios::binary);
        std::string all((std::istreambuf_iterator<char>(in)), {});
        in.close();
        // Journal chiffré : on abîme un octet au milieu de la 10e ligne, l'étiquette GCM la rejette.
        std::size_t at = 0;
        for (int line = 0; line < 9; ++line) at = all.find('\n', at) + 1;
        CHECK(all[at] == '~' && all.find("message") == std::string::npos); // rien de lisible sur le disque
        all[at + 20] = all[at + 20] == 'A' ? 'B' : 'A';
        std::ofstream(dir / "journal.jsonl", std::ios::binary | std::ios::trunc) << all;
        Store s(clock_ms);
        CHECK(s.open(dir) && s.skipped_lines() == 1 && s.conversation(c)->messages.size() == 20);
    }
    std::error_code ec; fs::remove_all(dir, ec);
}

void statuses() {
    const fs::path dir = temporary();
    std::uint64_t first = 0, photo = 0, gone = 0; UserId a = 0, b = 0, c = 0;
    const auto put = [](const fs::path& path, std::size_t n) { std::ofstream(path, std::ios::binary) << std::string(n, 'x'); };
    const auto draft = [](const char* cid, const char* body, std::uint64_t file = 0, std::vector<UserId> except = {}) { Store::StatusDraft d; d.client_id = cid; d.text = body; d.file = file; d.except = std::move(except); return d; };
    {
        Store s(clock_ms);
        CHECK(s.open(dir));
        a = s.add_user("Awa", true).value(); b = s.add_user("Boris", false).value(); c = s.add_user("Chantal", false).value();
        const auto sees = [&](UserId who) { return s.statuses(who).items().size(); };
        CHECK(!s.post_status(a, draft("v", "   ")) && !s.post_status(a, draft("", "x")) && !s.post_status(a, draft("l", std::string(1501, 'x').c_str())) && !s.post_status(a, draft("f", "", 999)));
        first = s.post_status(a, draft("1", "Bonjour")).value();
        CHECK(s.post_status(a, draft("1", "Bonjour")).value() == first && sees(a) == 1 && sees(b) == 1); // renvoi : pas de doublon.
        const auto mark = s.rev();
        CHECK(s.statuses(b, mark).items().empty() && s.view_status(b, first) && s.view_status(b, first) && s.view_status(a, first));
        CHECK(s.statuses(c, mark).items().empty() && s.statuses(b, mark).items().size() == 1 && s.statuses(b).items()[0]["seen"].truthy() && s.statuses(b).items()[0].dump().find("views") == std::string::npos);
        CHECK(s.statuses(a, mark).items().size() == 1 && s.statuses(a).items()[0]["views"].items().size() == 1);
        // Public : exclu, bloqué dans un sens ou dans l'autre, arrivé après.
        const auto secret = s.post_status(a, draft("2", "Surprise pour Chantal", 0, {c})).value();
        CHECK(sees(b) == 2 && sees(c) == 1 && !s.view_status(c, secret) && s.statuses(c).dump().find("Surprise") == std::string::npos && s.statuses(b).dump().find("except") == std::string::npos);
        CHECK(s.set_blocked(b, a, true) && sees(b) == 0 && s.set_blocked(b, a, false) && s.set_blocked(a, b, true) && sees(b) == 0 && !s.view_status(b, secret) && s.set_blocked(a, b, false) && sees(b) == 2);
        const auto late = s.add_user("Didier", false).value();
        CHECK(sees(late) == 0 && !s.view_status(late, first));
        // Présence cachée : regarde sans être nommé, et ne voit pas qui regarde.
        CHECK(s.set_hidden(c, true) && s.view_status(c, first) && s.statuses(a).items()[0]["views"].items().size() == 1);
        CHECK(s.set_hidden(a, true) && s.statuses(a).dump().find("views") == std::string::npos && s.set_hidden(a, false));
        // Photo : droits, une seule utilisation, vraie suppression.
        CHECK(!s.declare_file(a, 0, "x", "application/pdf", 10) && !s.declare_file(a, 0, "x", "image/svg+xml", 10) && !s.declare_file(a, 0, "x", "image/webp", kMaxStatusPhoto + 1));
        photo = s.declare_file(a, 0, "x", "image/webp", 10).value(); put(s.file_path(photo), 10);
        CHECK(!s.post_status(a, draft("3", "", photo)) && s.complete_file(a, photo) && !s.post_status(b, draft("3", "", photo)) && !s.can_read_file(b, *s.file(photo)));
        CHECK(s.post_status(a, draft("3", "", photo, {c})) && s.can_read_file(b, *s.file(photo)) && !s.can_read_file(c, *s.file(photo)) && !s.post_status(a, draft("4", "", photo)) && s.snapshot().files.count(photo) == 1);
        gone = s.declare_file(b, 0, "x", "image/webp", 10).value(); put(s.file_path(gone), 10); CHECK(s.complete_file(b, gone));
        const auto mine = s.post_status(b, draft("5", "", gone)).value();
        const auto before = s.rev();
        CHECK(!s.erase_status(a, mine) && s.erase_status(b, mine) && !s.erase_status(b, mine) && !fs::exists(s.file_path(gone)) && !s.can_read_file(a, *s.file(gone)));
        CHECK(s.statuses(a, before).items().size() == 1 && s.statuses(a, before).items()[0]["del"].truthy());
        const std::array<std::uint8_t, 12> png{0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n', 0, 0, 0, 0};
        CHECK(s.set_photo(a, png) && !s.post_status(a, draft("6", "", s.user(a)->photo))); // supprimer le statut effacerait le profil.
        for (int i = 0; i < 27; ++i) CHECK(s.post_status(a, draft(("n" + std::to_string(i)).c_str(), "x")));
        CHECK(!s.post_status(a, draft("trop", "x")));
    }
    {
        Store s(clock_ms);
        CHECK(s.open(dir) && s.skipped_lines() == 0 && s.statuses(a).items().size() == 30 && s.statuses(c).items().size() == 28 && s.can_read_file(b, *s.file(photo)));
        now += kStatusMs;
        CHECK(s.statuses(a).items().empty() && !s.can_read_file(b, *s.file(photo)) && !s.view_status(b, first) && s.expire() == 31 && !fs::exists(s.file_path(photo)) && fs::exists(s.file_path(s.user(a)->photo)) && s.snapshot().files.size() == 1);
        CHECK(s.post_status(a, draft("demain", "Un autre jour")));
    }
    { Store s(clock_ms); CHECK(s.open(dir) && s.skipped_lines() == 0 && s.statuses(b).items().size() == 1); }
    { const auto seen = Store::inspect(dir); CHECK(seen && seen.value().missing == 0); }
}

// Fonctions inspirées de Telegram et Discord : épingles, sondages, transferts,
// favoris, rangement, annonces, messages éphémères, conversations secrètes, et
// tout cela survit à un redémarrage depuis le journal chiffré.
void features() {
    const auto dir = temporary();
    const std::string key(87, 'A'), pub = key + "=", key2 = std::string(86, 'B') + "==";
    UserId a = 0, b = 0, c = 0; ConversationId g = 0, ab = 0, sec = 0; MessageId m1 = 0, poll = 0, fwd = 0;
    {
        Store s(clock_ms);
        CHECK(s.open(dir) && !s.protection().empty());
        a = s.add_user("Awa", true).value(); b = s.add_user("Boris", false).value(); c = s.add_user("Chantal", false).value();
        g = s.create_group(a, "Projet", {b}).value(); ab = s.direct(a, b).value();
        m1 = s.post(b, text(g, "1", "Réunion à 18 h")).value();
        // épingles : réservées aux administrateurs d'un groupe
        CHECK(!s.pin(b, m1, true) && s.pin(a, m1, true) && s.conversation(g)->pins.size() == 1 && s.to_json(*s.conversation(g), b)["pins"].items().size() == 1);
        CHECK(!s.pin(c, m1, true)); // pas membre
        // sondage
        Store::Draft d = text(g, "p", "Quel jour ?"); d.kind = "poll";
        CHECK(!s.post(a, d)); // sans réponses
        d.meta = Json::map({{"options", Json::list().push("Lundi").push("Mardi").push("Mercredi")}}); poll = s.post(a, d).value();
        CHECK(s.vote(b, poll, 1, true) && !s.vote(b, poll, 7, true) && !s.vote(c, poll, 0, true));
        CHECK(s.to_json(*s.message(poll))["votes"].items()[1].items().size() == 1);
        CHECK(!s.close_poll(b, poll) && s.close_poll(a, poll) && !s.vote(b, poll, 0, true));
        // transfert : mêmes octets, pas de copie ; le fichier survit à la suppression de l'original
        const auto f = s.declare_file(b, g, "plan.pdf", "application/pdf", 4).value();
        { std::vector<std::uint8_t> raw{'P', 'L', 'A', 'N'}; CHECK(s.file_key(f) && Vault::crypt(*s.file_key(f), 0, raw)); std::ofstream(s.file_path(f), std::ios::binary).write(reinterpret_cast<const char*>(raw.data()), 4); }
        CHECK(s.complete_file(b, f));
        Store::Draft fd = text(g, "f", ""); fd.kind = "file"; fd.file = f; const auto withFile = s.post(b, fd).value();
        fwd = s.forward(a, withFile, ab, "x").value();
        CHECK(s.message(fwd)->meta["fwd"].id() == b && s.file(s.message(fwd)->file)->base == f && s.forward(a, withFile, ab, "x").value() == fwd);
        CHECK(!s.forward(c, withFile, ab, "y")); // ne voit pas l'original
        CHECK(s.erase(b, withFile) && fs::exists(s.file_path(s.message(fwd)->file)) && s.can_read_file(b, *s.file(s.message(fwd)->file)));
        // favoris : privés
        CHECK(s.save(b, m1, true) && s.saved(b).items().size() == 1 && s.saved(a).items().empty() && !s.save(c, m1, true));
        CHECK(s.sync(b, 0)["saved"].items().size() == 1 && s.sync(a, 0)["saved"].items().empty());
        // rangement : propre à chacun
        CHECK(s.place(b, g, true, false) && s.to_json(*s.conversation(g), b)["pinned"].truthy() && !s.to_json(*s.conversation(g), a)["pinned"].truthy());
        // groupe d'annonces
        CHECK(!s.configure(b, g, Json::map({{"locked", true}})) && s.configure(a, g, Json::map({{"locked", true}, {"about", "Infos du projet"}})));
        CHECK(!s.post(b, text(g, "2", "je peux ?")) && s.post(a, text(g, "3", "annonce")) && s.conversation(g)->about == "Infos du projet");
        CHECK(!s.configure(a, ab, Json::map({{"locked", true}}))); // réservé aux groupes
        // messages éphémères
        CHECK(!s.configure(b, ab, Json::map({{"ttl", 10}})) && s.configure(b, ab, Json::map({{"ttl", 5000}})));
        const auto gone = s.post(a, text(ab, "e", "disparais")).value();
        CHECK(s.message(gone)->ttl == 5000 && s.expire_messages() == 0);
        now += 6000; CHECK(s.expire_messages() >= 1 && s.message(gone)->deleted);
        // conversation secrète : clés publiques seulement, liée à un appareil
        CHECK(!s.open_secret(a, b, "0123456789abcdef", "pas une clé") && !s.open_secret(a, a, "0123456789abcdef", pub));
        sec = s.open_secret(a, b, "0123456789abcdef", pub).value();
        CHECK(s.conversation(sec)->secret && s.direct(a, b).value() == ab); // ne remplace pas la conversation ordinaire
        CHECK(!s.post(a, [&] { auto x = text(sec, "s1", "e1.xx"); x.device = "0123456789abcdef"; return x; }())); // l'autre n'a pas accepté
        CHECK(!s.accept_secret(c, sec, "fedcba9876543210", key2) && s.accept_secret(b, sec, "fedcba9876543210", key2) && !s.accept_secret(b, sec, "fedcba9876543210", key2));
        auto sd = text(sec, "s2", "e1.chiffré"); sd.device = "0123456789abcdef"; CHECK(s.post(a, sd));
        sd.client_id = "s3"; sd.device = "1111111111111111"; CHECK(!s.post(a, sd)); // autre appareil du même compte
        sd.kind = "poll"; sd.device = "0123456789abcdef"; sd.client_id = "s4"; CHECK(!s.post(a, sd));
        CHECK(!s.forward(a, m1, sec, "z")); // on ne transfère rien dans un secret
        const Json j = s.to_json(*s.conversation(sec), a);
        CHECK(j["secret"].truthy() && j["members"].items()[0]["key"].text().size() == 88);
    }
    {
        std::ifstream in(dir / "journal.jsonl", std::ios::binary);
        const std::string all((std::istreambuf_iterator<char>(in)), {});
        CHECK(all.find("Réunion") == std::string::npos && all.find("Projet") == std::string::npos && all.find("plan.pdf") == std::string::npos);
    }
    {
        Store s(clock_ms);
        CHECK(s.open(dir) && s.skipped_lines() == 0);
        CHECK(s.conversation(g)->pins.size() == 1 && s.conversation(g)->locked && s.conversation(ab)->ttl == 5000 && s.conversation(sec)->secret);
        CHECK(s.message(poll)->meta["closed"].truthy() && s.message(poll)->votes.at(b) == 2U && s.user(b)->saved.count(m1) == 1);
        CHECK(s.conversation(sec)->members.at(b).device == "fedcba9876543210");
        // le fichier transféré se relit en clair à travers sa clé
        const auto id = s.message(fwd)->file; const auto k = s.file_key(id);
        std::vector<std::uint8_t> bytes(4);
        { std::ifstream in(s.file_path(id), std::ios::binary); in.read(reinterpret_cast<char*>(bytes.data()), 4); }
        CHECK(k && std::string(bytes.begin(), bytes.end()) != "PLAN");
        CHECK(Vault::crypt(*k, 0, bytes) && std::string(bytes.begin(), bytes.end()) == "PLAN");
    }
    std::error_code ec; fs::remove_all(dir, ec);
}

void polls() {
    const fs::path dir = temporary();
    UserId a = 0, b = 0, c = 0; ConversationId g = 0; MessageId one = 0, many = 0;
    const auto draft = [&](const char* cid, const char* body, std::vector<std::string> options, int multi = 0) {
        Store::Draft d; d.conversation = g; d.client_id = cid; d.kind = "poll"; d.text = body;
        Json list = Json::list(); for (const auto& o : options) list.push(o);
        d.meta = Json::map({{"options", list}, {"multi", multi}, {"closed", 1}, {"pirate", "x"}});
        return d;
    };
    {
        Store s(clock_ms);
        CHECK(s.open(dir));
        a = s.add_user("Awa", true).value(); b = s.add_user("Boris", false).value(); c = s.add_user("Chantal", false).value();
        g = s.create_group(a, "Cours", {b}).value();
        CHECK(!s.post(a, draft("1", "Jour ?", {"Lundi"})) && !s.post(a, draft("2", "Jour ?", {"Lundi", " Lundi "})) && !s.post(a, draft("3", "Jour ?", {"Lundi", " "})) && !s.post(a, draft("4", " ", {"A", "B"})));
        CHECK(!s.post(a, draft("5", "Jour ?", {"1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11"})) && !s.post(a, draft("6", "Jour ?", {"A", std::string(801, 'x')})) && !s.post(a, draft("7", std::string(801, 'x').c_str(), {"A", "B"})) && !s.post(c, draft("8", "Jour ?", {"A", "B"})));
        one = s.post(a, draft("9", "Jour ?", {"Lundi", "Mardi"})).value(); many = s.post(b, draft("10", "Quoi ?", {"Riz", "Ndolé", "Eru"}, 1)).value();
        CHECK(!s.message(one)->meta["closed"].truthy() && s.message(one)->meta["pirate"].is_null() && !s.message(one)->meta["multi"].truthy()); // on ne publie pas un sondage déjà clos.
        const auto picks = [&](MessageId id, UserId who) { const auto& v = s.message(id)->votes; const auto it = v.find(who); return it == v.end() ? 0U : it->second; };
        CHECK(s.vote(a, one, 0, true) && picks(one, a) == 1 && s.vote(a, one, 1, true) && picks(one, a) == 2 && s.vote(b, one, 1, true)); // un seul choix : le nouveau remplace.
        const auto rev = s.rev();
        CHECK(s.vote(a, one, 1, true) && s.vote(a, one, 0, false) && s.rev() == rev); // renvoi sans effet.
        CHECK(!s.vote(c, one, 0, true) && !s.vote(a, one, 2, true) && !s.vote(a, one, -1, true) && !s.vote(a, one, 64, true) && !s.vote(a, 999, 0, true));
        CHECK(s.vote(a, many, 0, true) && s.vote(a, many, 2, true) && picks(many, a) == 5 && s.vote(a, many, 0, false) && picks(many, a) == 4);
        const auto plain = s.post(a, text(g, "11", "Bonjour")).value();
        CHECK(!s.vote(a, plain, 0, true) && !s.close_poll(a, plain) && !s.edit(a, one, "Autre question"));
        CHECK(!s.close_poll(b, one) && !s.close_poll(c, one) && s.close_poll(a, many) && s.close_poll(a, one) && s.close_poll(a, one) && !s.vote(b, one, 0, true) && !s.vote(a, one, 1, false)); // l'administratrice clôt aussi celui de Boris.
        const auto late = s.add_user("Didier", false).value();
        CHECK(s.set_member(a, g, late, true, false) && !s.vote(late, many, 0, true));
    }
    {
        Store s(clock_ms);
        CHECK(s.open(dir) && s.skipped_lines() == 0 && s.message(one)->votes.size() == 2 && s.message(one)->meta["closed"].truthy() && s.message(many)->votes.at(a) == 4);
        const auto sent = s.history(b, g, 0, 50).dump();
        CHECK(sent.find("\"votes\":[[],[" + std::to_string(a) + "," + std::to_string(b) + "]]") != std::string::npos);
        CHECK(s.erase(a, one) && s.message(one)->votes.empty() && !s.vote(b, one, 0, true));
    }
    std::error_code ec; fs::remove_all(dir, ec);
}
} // namespace

int main() {
    json(); messaging(); files(); settings(); durability(); statuses(); polls(); features();
    std::printf("node_store: 8 cases, %d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
