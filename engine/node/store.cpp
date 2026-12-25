// DEVSKY — engine/node/store.cpp
#include "store.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <system_error>

#include "../core/digest.hpp"
#include "../core/random.hpp"
#include "../core/text.hpp"
#include "../transfer/random_file.hpp"
#include "../transfer/safe_path.hpp"

namespace plpt::node {
namespace fs = std::filesystem;
namespace {

constexpr std::size_t kSyncMessages = 400;    // au-delà : instantané plutôt que différence.
constexpr std::size_t kFirstMessages = 30;    // par conversation au premier accès.
constexpr std::int64_t kEditWindowMs = 48LL * 3600 * 1000;

template <typename T> Result<T> refuse(ErrorCode code, const char* text) { return Result<T>::failure({code, text, "messagerie"}); }
Result<void> ok() { return Result<void>::success(); }

std::string trimmed(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\n' || text.front() == '\t')) text.remove_prefix(1);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\n' || text.back() == '\t')) text.remove_suffix(1);
    return std::string(text);
}

Result<std::string> clean_name(std::string_view raw, std::size_t max) {
    const std::string name = trimmed(raw);
    if (name.empty()) return refuse<std::string>(ErrorCode::InvalidArgument, "Le nom est vide.");
    if (name.size() > max) return refuse<std::string>(ErrorCode::TooLarge, "Le nom est trop long.");
    if (!valid_text(name) || name.find('\n') != std::string::npos || name.find('\t') != std::string::npos)
        return refuse<std::string>(ErrorCode::InvalidArgument, "Le nom contient un caractère interdit.");
    return Result<std::string>::success(name);
}

std::string hash_token(std::string_view token) {
    const auto bytes = std::span(reinterpret_cast<const std::uint8_t*>(token.data()), token.size());
    auto hash = digest(DigestAlgorithm::Sha256, bytes);
    return hash ? to_hex(hash.value()) : std::string();
}

// Recherche sans casse ni accents français courants : « ete » trouve « Été ».
std::string folded(std::string_view text) {
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto c = static_cast<unsigned char>(text[i]);
        if (c >= 'A' && c <= 'Z') { out.push_back(static_cast<char>(c + 32)); continue; }
        if (c == 0xC3 && i + 1 < text.size()) {
            const unsigned d = static_cast<unsigned char>(text[i + 1]) & 0x5Fu; // majuscule et minuscule confondues
            const char base = (d <= 0x05) ? 'a' : d == 0x07 ? 'c' : (d >= 0x08 && d <= 0x0B) ? 'e' : (d >= 0x0C && d <= 0x0F) ? 'i'
                : d == 0x11 ? 'n' : (d >= 0x12 && d <= 0x16) ? 'o' : (d >= 0x19 && d <= 0x1C) ? 'u' : '\0';
            if (base != '\0') { out.push_back(base); ++i; continue; }
        }
        out.push_back(static_cast<char>(c));
    }
    return out;
}

// Seuls trois formats d'image, reconnus à leurs premiers octets : pas de SVG, donc
// pas de script.
std::string_view image_mime(std::span<const std::uint8_t> d) {
    const auto at = [&](std::size_t i, std::string_view s) { return d.size() >= i + s.size() && std::equal(s.begin(), s.end(), d.begin() + static_cast<std::ptrdiff_t>(i), [](char a, std::uint8_t b) { return static_cast<std::uint8_t>(a) == b; }); };
    if (at(0, "\x89PNG\r\n\x1a\n")) return "image/png";
    if (at(0, "\xFF\xD8\xFF")) return "image/jpeg";
    if (at(0, "RIFF") && at(8, "WEBP")) return "image/webp";
    return {};
}
std::string_view file_kind(const Message& m, const Attachment& f) {
    if (m.meta["voice"].truthy()) return "voice";
    return f.mime.starts_with("image/") ? "photo" : "file";
}
constexpr std::int64_t kSeenEveryMs = 3600 * 1000;

bool client_kind(std::string_view kind) { return kind == "text" || kind == "code" || kind == "file" || kind == "feedback" || kind == "poll"; }

// Clé publique ECDH P-256 brute en base64 (65 octets -> 88 caractères), appareil : 16 chiffres hexadécimaux.
bool public_key(std::string_view k) {
    return k.size() == 88 && std::all_of(k.begin(), k.end(), [](char c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' || c == '/' || c == '='; });
}
bool device_id(std::string_view d) { return d.size() == 16 && std::all_of(d.begin(), d.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }); }

std::string lasting(std::int64_t ms) {
    const auto n = [](std::int64_t v, const char* one, const char* many) { return std::to_string(v) + " " + (v > 1 ? many : one); };
    const std::int64_t s = ms / 1000;
    if (s % (7 * 86400) == 0) return n(s / (7 * 86400), "semaine", "semaines");
    if (s % 86400 == 0) return n(s / 86400, "jour", "jours");
    if (s % 3600 == 0) return n(s / 3600, "heure", "heures");
    if (s % 60 == 0) return n(s / 60, "minute", "minutes");
    return n(s, "seconde", "secondes");
}

} // namespace

struct Store::Journal {
    transfer::RandomFile lock;
    transfer::RandomFile file;
    std::uint64_t end = 0;
};

Store::Store(std::function<std::int64_t()> clock) : clock_(std::move(clock)) {}
Store::~Store() = default;

Result<void> Store::open(const fs::path& folder) {
    if (folder.empty()) return ok();
    std::error_code ec;
    fs::create_directories(folder / "fichiers", ec);
    if (ec) return Result<void>::failure({ErrorCode::IoError, "dossier de données impossible à créer", "messagerie", ec.value()});
#ifndef _WIN32
    fs::permissions(folder, fs::perms::owner_all, ec); // Windows : le profil est déjà privé.
#endif
    // Deux programmes sur le même journal l'abîmeraient : le second s'arrête ici.
    auto lock = transfer::RandomFile::open_lock(folder / "en-cours");
    if (!lock) return refuse<void>(ErrorCode::InvalidState, "DEVSKY est déjà ouvert avec ces données. Utilise la fenêtre ouverte, ou ferme-la d'abord.");
    auto vault = Vault::open(folder);
    if (!vault) return Result<void>::failure(vault.error());
    vault_ = vault.value();
    folder_ = folder;
    const fs::path path = folder / "journal.jsonl", old = folder / "journal.jsonl.old", fresh = folder / "journal.jsonl.new";
    if (!fs::exists(path, ec) && fs::exists(old, ec)) fs::rename(old, path, ec); // chiffrement interrompu : on reprend l'ancien.
    Replay seen;
    seen.keep = vault_.on();
    std::uint64_t good = replay(path, &seen);
    if (seen.locked != 0) return refuse<void>(ErrorCode::Unsupported, "Les messages sont chiffrés, mais OpenSSL est introuvable à côté du programme.");
    // Données d'une version sans chiffrement : tout est réécrit chiffré, une seule fois.
    if (vault_.on() && seen.clear != 0) {
        {
            std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
            for (const auto& line : seen.kept) {
                const std::string sealed = vault_.seal_line(line);
                if (sealed.empty()) return refuse<void>(ErrorCode::Internal, "Chiffrement du journal impossible.");
                out << sealed << '\n';
            }
            if (!out.flush()) return refuse<void>(ErrorCode::IoError, "Chiffrement du journal impossible : disque plein ?");
        }
        fs::rename(path, old, ec);
        if (!ec) fs::rename(fresh, path, ec);
        if (ec) return Result<void>::failure({ErrorCode::IoError, "journal impossible à remplacer", "messagerie", ec.value()});
        fs::remove(old, ec);
        good = fs::file_size(path, ec);
    }
    seen.kept.clear();
    auto file = transfer::RandomFile::open_write(path);
    if (!file) return Result<void>::failure(file.error());
    if (auto cut = file.value().resize(good); !cut) return cut;
    journal_ = std::make_unique<Journal>();
    journal_->lock = std::move(lock).value();
    journal_->file = std::move(file).value();
    journal_->end = good;
    (void)expire();
    return encrypt_old_files();
}

// Fichiers reçus avant le chiffrement : réécrits chiffrés à côté, puis l'original
// est effacé. Une coupure au milieu laisse l'original, qui fait foi : on recommence.
Result<void> Store::encrypt_old_files() {
    if (!vault_.on()) return ok();
    std::error_code ec;
    std::vector<fs::path> old;
    for (fs::directory_iterator it(folder_ / "fichiers", ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension() == ".bin") old.push_back(it->path());
    std::vector<std::uint8_t> chunk(1 << 20);
    for (const auto& from : old) {
        const std::string stem = transfer::path_to_utf8(from.stem());
        std::uint64_t id = 0;
        if (std::from_chars(stem.data(), stem.data() + stem.size(), id).ec != std::errc{} || id == 0) continue;
        const fs::path to = fs::path(from).replace_extension(".lfe");
        const auto size = fs::file_size(from, ec);
        if (ec) continue;
        {
            auto in = transfer::RandomFile::open_read(from);
            auto out = transfer::RandomFile::open_write(to);
            if (!in || !out || !out.value().resize(size)) return refuse<void>(ErrorCode::IoError, "Chiffrement des fichiers impossible.");
            const FileKey key = vault_.file_key(id);
            for (std::uint64_t at = 0; at < size;) {
                const auto part = std::span(chunk).first(static_cast<std::size_t>(std::min<std::uint64_t>(chunk.size(), size - at)));
                if (!in.value().read_at(at, part) || !Vault::crypt(key, at, part) || !out.value().write_at(at, part)) return refuse<void>(ErrorCode::IoError, "Chiffrement des fichiers impossible.");
                at += part.size();
            }
            if (!out.value().flush()) return refuse<void>(ErrorCode::IoError, "Chiffrement des fichiers impossible.");
        }
        fs::remove(from, ec);
    }
    return ok();
}

std::uint64_t Store::replay(const fs::path& path, Replay* seen) {
    std::uint64_t good = 0;
    std::ifstream in(path, std::ios::binary);
    std::string line;
    while (std::getline(in, line)) {
        if (in.eof()) break; // pas de fin de ligne : écriture interrompue, ignorée puis recouverte.
        good += line.size() + 1;
        std::optional<std::string> plain;
        if (Vault::sealed_line(line)) {
            if (!vault_.on()) { if (seen != nullptr) ++seen->locked; ++skipped_; continue; }
            if (!(plain = vault_.open_line(line))) { ++skipped_; continue; } // ligne modifiée ou abîmée : rejetée.
        } else if (seen != nullptr) ++seen->clear;
        const auto event = Json::parse(plain ? *plain : line);
        if (!event || !apply(*event)) { ++skipped_; continue; }
        if (seen != nullptr && seen->keep) seen->kept.push_back(plain ? std::move(*plain) : line);
    }
    return good;
}

Result<void> Store::commit(const Json& event, bool durable) {
    if (journal_) {
        const std::string sealed = vault_.seal_line(event.dump());
        if (sealed.empty()) return refuse<void>(ErrorCode::Internal, "chiffrement impossible");
        const std::string line = sealed + "\n";
        if (auto put = journal_->file.write_at(journal_->end, std::span(reinterpret_cast<const std::uint8_t*>(line.data()), line.size())); !put) return put;
        if (durable) if (auto flushed = journal_->file.flush(); !flushed) return flushed;
        journal_->end += line.size();
    }
    if (!apply(event)) return refuse<void>(ErrorCode::Internal, "événement incohérent");
    return ok();
}

// Applique un événement. Rend faux s'il est incohérent (journal abîmé) : rien
// n'est alors modifié. Les droits ont été vérifiés AVANT l'écriture.
bool Store::apply(const Json& e) {
    const std::string_view t = e["t"].text();
    const std::uint64_t id = e["id"].id();
    const auto conversation_at = [&](std::uint64_t key) { return conversations_.find(key); };
    if (t == "user") {
        if (id == 0 || users_.count(id) != 0) return false;
        User u;
        u.rev = rev_ + 1;
        u.id = id; u.name = e["name"].text(); u.color = static_cast<int>(e["color"].integer()); u.owner = e["owner"].truthy();
        users_.emplace(id, std::move(u));
    } else if (t == "token") {
        const auto u = users_.find(e["user"].id());
        if (u == users_.end()) return false;
        const std::string hash(e["hash"].text());
        if (e["off"].truthy()) { u->second.tokens.erase(hash); tokens_.erase(hash); }
        else { u->second.tokens[hash] = {std::string(e["name"].text()), e["at"].integer(), e["at"].integer()}; tokens_[hash] = u->first; }
        return true; // rien de visible pour les autres.
    } else if (t == "seen") {
        const auto u = users_.find(e["user"].id());
        if (u == users_.end()) return false;
        const auto d = u->second.tokens.find(std::string(e["hash"].text()));
        if (d == u->second.tokens.end()) return false;
        d->second.seen = e["at"].integer();
        if (!e["name"].text().empty()) d->second.name = e["name"].text();
        return true;
    } else if (t == "about" || t == "photo" || t == "hide") {
        const auto u = users_.find(id);
        if (u == users_.end()) return false;
        if (t == "about") u->second.about = e["text"].text();
        else if (t == "hide") u->second.hidden = e["on"].truthy();
        else {
            if (e["file"].id() != 0 && files_.count(e["file"].id()) == 0) return false;
            u->second.photo = e["file"].id();
        }
        u->second.rev = rev_ + 1;
    } else if (t == "mute") {
        const auto c = conversation_at(id);
        if (c == conversations_.end()) return false;
        const auto m = c->second.members.find(e["who"].id());
        if (m == c->second.members.end()) return false;
        m->second.muted = e["on"].truthy();
        c->second.rev = rev_ + 1;
    } else if (t == "rename") {
        const auto u = users_.find(id);
        if (u == users_.end()) return false;
        u->second.name = e["name"].text();
        u->second.color = static_cast<int>(e["color"].integer());
        u->second.rev = rev_ + 1;
    } else if (t == "removed") {
        const auto u = users_.find(id);
        if (u == users_.end()) return false;
        for (const auto& [hash, device] : u->second.tokens) tokens_.erase(hash);
        u->second.tokens.clear();
        u->second.removed = true;
        u->second.rev = rev_ + 1;
        for (auto& [key, c] : conversations_) if (c.group && c.members.erase(id) != 0) c.rev = rev_ + 1;
    } else if (t == "block") {
        const auto u = users_.find(id);
        if (u == users_.end()) return false;
        if (e["on"].truthy()) u->second.blocked.insert(e["who"].id()); else u->second.blocked.erase(e["who"].id());
        return true;
    } else if (t == "conv") {
        if (id == 0 || conversations_.count(id) != 0) return false;
        Conversation c;
        c.id = id; c.group = e["group"].truthy(); c.title = e["title"].text(); c.secret = !c.group && e["secret"].truthy();
        for (const auto& m : e["members"].items()) {
            if (users_.count(m.id()) == 0) return false;
            c.members[m.id()].admin = c.group && m.id() == e["by"].id();
        }
        if (!c.group) {
            if (c.members.size() != 2) return false;
            if (c.secret) {
                const auto by = c.members.find(e["by"].id());
                if (by == c.members.end()) return false;
                by->second.key = e["key"].text(); by->second.device = e["dev"].text();
            } else directs_[{c.members.begin()->first, c.members.rbegin()->first}] = id;
        }
        c.rev = rev_ + 1;
        conversations_.emplace(id, std::move(c));
    } else if (t == "title" || t == "member") {
        const auto c = conversation_at(id);
        if (c == conversations_.end()) return false;
        if (t == "title") c->second.title = e["title"].text();
        else if (!e["on"].truthy()) c->second.members.erase(e["who"].id());
        else {
            if (users_.count(e["who"].id()) == 0) return false;
            const auto [m, fresh] = c->second.members.try_emplace(e["who"].id());
            m->second.admin = e["admin"].truthy();
            // Un nouveau venu ne lit pas ce qui s'est dit avant lui.
            if (fresh) m->second.from = m->second.read = c->second.messages.empty() ? 0 : c->second.messages.back();
        }
        c->second.rev = rev_ + 1;
    } else if (t == "msg") {
        const auto c = conversation_at(e["conv"].id());
        if (id == 0 || c == conversations_.end() || messages_.count(id) != 0) return false;
        Message m;
        m.id = id; m.conversation = c->first; m.sender = e["from"].id(); m.client_id = e["cid"].text(); m.kind = e["kind"].text();
        m.text = e["text"].text(); m.reply = e["reply"].id(); m.file = e["file"].id(); m.meta = e["meta"]; m.at = e["at"].integer(); m.rev = rev_ + 1;
        m.ttl = std::max<std::int64_t>(0, e["ttl"].integer());
        if (m.ttl != 0) timers_.insert({m.at + m.ttl, id});
        c->second.messages.push_back(id);
        c->second.rev = rev_ + 1;
        const auto member = c->second.members.find(m.sender);
        if (member != c->second.members.end()) member->second.read = id;
        if (!m.client_id.empty()) client_ids_[{m.sender, m.client_id}] = id;
        by_rev_[m.rev] = id;
        messages_.emplace(id, std::move(m));
    } else if (t == "edit" || t == "del" || t == "react" || t == "meta" || t == "vote") {
        const auto m = messages_.find(id);
        if (m == messages_.end()) return false;
        if (t == "edit") { m->second.text = e["text"].text(); m->second.edited = e["at"].integer(); }
        else if (t == "meta") m->second.meta = e["meta"];
        else if (t == "del") {
            m->second.deleted = true;
            m->second.text.clear(); m->second.meta = Json(); m->second.file = 0; m->second.reactions.clear(); m->second.votes.clear();
            if (m->second.ttl != 0) timers_.erase({m->second.at + m->second.ttl, id});
            if (const auto c = conversation_at(m->second.conversation); c != conversations_.end()) {
                auto& pins = c->second.pins;
                if (const auto p = std::find(pins.begin(), pins.end(), id); p != pins.end()) { pins.erase(p); c->second.rev = rev_ + 1; }
            }
        } else if (t == "vote") {
            const auto picks = static_cast<std::uint32_t>(e["picks"].integer());
            if (picks != 0) m->second.votes[e["who"].id()] = picks; else m->second.votes.erase(e["who"].id());
        } else {
            const std::string emoji(e["emoji"].text());
            auto& who = m->second.reactions[emoji];
            if (e["on"].truthy()) who.insert(e["who"].id()); else who.erase(e["who"].id());
            if (who.empty()) m->second.reactions.erase(emoji);
        }
        by_rev_.erase(m->second.rev);
        m->second.rev = rev_ + 1;
        by_rev_[m->second.rev] = id;
    } else if (t == "read") {
        const auto c = conversation_at(id);
        if (c == conversations_.end()) return false;
        const auto m = c->second.members.find(e["who"].id());
        if (m == c->second.members.end()) return false;
        m->second.read = std::max(m->second.read, e["upto"].id());
        c->second.rev = rev_ + 1;
    } else if (t == "status") {
        if (id == 0 || statuses_.count(id) != 0 || users_.count(e["who"].id()) == 0) return false;
        Status s;
        s.id = id; s.user = e["who"].id(); s.client_id = e["cid"].text(); s.text = e["text"].text(); s.color = static_cast<int>(e["color"].integer());
        s.file = e["file"].id(); s.at = e["at"].integer(); s.rev = rev_ + 1;
        for (const auto& who : e["except"].items()) s.except.insert(who.id());
        statuses_.emplace(id, std::move(s));
    } else if (t == "unstatus" || t == "view") {
        const auto s = statuses_.find(id);
        if (s == statuses_.end()) return false;
        if (t == "view") s->second.views[e["who"].id()] = {e["at"].integer(), rev_ + 1, e["quiet"].truthy()};
        else { s->second.deleted = true; s->second.text.clear(); s->second.file = 0; s->second.views.clear(); s->second.rev = rev_ + 1; }
    } else if (t == "pin") {
        const auto m = messages_.find(id);
        if (m == messages_.end()) return false;
        const auto c = conversation_at(m->second.conversation);
        if (c == conversations_.end()) return false;
        auto& pins = c->second.pins;
        pins.erase(std::remove(pins.begin(), pins.end(), id), pins.end());
        if (e["on"].truthy()) pins.push_back(id);
        c->second.rev = rev_ + 1;
    } else if (t == "place" || t == "accept") {
        const auto c = conversation_at(id);
        if (c == conversations_.end()) return false;
        const auto m = c->second.members.find(e["who"].id());
        if (m == c->second.members.end()) return false;
        if (t == "place") { m->second.pinned = e["pin"].truthy(); m->second.archived = e["arch"].truthy(); }
        else { m->second.key = e["key"].text(); m->second.device = e["dev"].text(); }
        c->second.rev = rev_ + 1;
    } else if (t == "conf") {
        const auto c = conversation_at(id);
        if (c == conversations_.end()) return false;
        c->second.about = e["about"].text();
        c->second.locked = e["locked"].truthy();
        c->second.ttl = std::max<std::int64_t>(0, e["ttl"].integer());
        c->second.rev = rev_ + 1;
    } else if (t == "save") {
        const auto u = users_.find(id);
        if (u == users_.end()) return false;
        if (e["on"].truthy()) u->second.saved.insert(e["msg"].id()); else u->second.saved.erase(e["msg"].id());
    } else if (t == "file") {
        if (id == 0 || files_.count(id) != 0) return false;
        files_[id] = {id, std::string(e["name"].text()), std::string(e["mime"].text()), static_cast<std::uint64_t>(e["size"].integer()),
            e["by"].id(), e["conv"].id(), false, e["base"].id()};
    } else if (t == "filed") {
        const auto f = files_.find(id);
        if (f == files_.end()) return false;
        f->second.complete = true;
    } else {
        return false;
    }
    next_ = std::max(next_, id + 1);
    ++rev_;
    return true;
}

// --- comptes ---------------------------------------------------------------

Result<UserId> Store::add_user(std::string_view name, bool owner_user) {
    auto clean = clean_name(name, 48);
    if (!clean) return Result<UserId>::failure(clean.error());
    if (users_.size() >= kMaxUsers) return refuse<UserId>(ErrorCode::CapacityExceeded, "Ce groupe est complet.");
    const std::string wanted = folded(clean.value());
    for (const auto& [key, u] : users_) if (!u.removed && folded(u.name) == wanted)
        return refuse<UserId>(ErrorCode::AlreadyExists, "Ce nom est déjà pris. Ajoute par exemple l'initiale de ton nom de famille.");
    const UserId id = next_;
    if (auto done = commit(Json::map({{"t", "user"}, {"id", id}, {"name", clean.value()}, {"color", static_cast<int>(id % 8)}, {"owner", owner_user}})); !done)
        return Result<UserId>::failure(done.error());
    return Result<UserId>::success(id);
}

Result<std::string> Store::issue_token(UserId id, std::string_view device) {
    const User* u = user(id);
    if (u == nullptr || u->removed) return refuse<std::string>(ErrorCode::NotFound, "Compte introuvable.");
    if (u->tokens.size() >= 20) return refuse<std::string>(ErrorCode::CapacityExceeded, "Trop d'appareils sur ce compte.");
    std::array<std::uint8_t, 32> raw{};
    if (!SecureRandom{}.fill(raw)) return refuse<std::string>(ErrorCode::PlatformError, "Aléa indisponible.");
    const std::string token = to_hex(raw), hash = hash_token(token);
    if (hash.empty()) return refuse<std::string>(ErrorCode::PlatformError, "Empreinte indisponible.");
    if (auto done = commit(Json::map({{"t", "token"}, {"user", id}, {"hash", hash}, {"name", valid_text(device) ? device.substr(0, 60) : std::string_view()}, {"at", clock_()}})); !done) return Result<std::string>::failure(done.error());
    return Result<std::string>::success(token);
}

UserId Store::user_of_token(std::string_view token) const {
    if (token.size() != 64) return 0;
    // On cherche l'empreinte, pas le jeton : le temps de recherche ne dit rien du secret.
    const auto found = tokens_.find(hash_token(token));
    return found == tokens_.end() ? 0 : found->second;
}

Result<void> Store::revoke_token(std::string_view token) {
    const UserId id = user_of_token(token);
    if (id == 0) return refuse<void>(ErrorCode::NotFound, "Appareil inconnu.");
    return commit(Json::map({{"t", "token"}, {"user", id}, {"hash", hash_token(token)}, {"off", true}}));
}

std::string Store::device_key(std::string_view token) { return token.size() == 64 ? hash_token(token) : std::string(); }
bool Store::device_known(UserId id, const std::string& key) const { const User* u = user(id); return u != nullptr && u->tokens.count(key) != 0; }
void Store::touch_device(UserId id, const std::string& key, std::string_view name) {
    if (!device_known(id, key)) return;
    const Device& d = user(id)->tokens.at(key);
    const std::string_view kept = valid_text(name) ? name.substr(0, 60) : std::string_view();
    if (clock_() - d.seen < kSeenEveryMs && (kept.empty() || d.name == kept)) return; // une écriture par heure au plus.
    (void)commit(Json::map({{"t", "seen"}, {"user", id}, {"hash", key}, {"name", kept}, {"at", clock_()}}), false);
}
Json Store::devices(UserId id, const std::string& current) const {
    Json out = Json::list();
    if (const User* u = user(id)) for (const auto& [key, d] : u->tokens)
        out.push(Json::map({{"id", key.substr(0, 16)}, {"name", d.name.empty() ? std::string("Appareil") : d.name}, {"added", d.added}, {"seen", d.seen}, {"here", key == current}}));
    return out;
}
Result<void> Store::revoke_device(UserId id, std::string_view short_id) {
    const User* u = user(id);
    if (u != nullptr && short_id.size() == 16) for (const auto& [key, d] : u->tokens) if (key.starts_with(short_id))
        return commit(Json::map({{"t", "token"}, {"user", id}, {"hash", key}, {"off", true}}));
    return refuse<void>(ErrorCode::NotFound, "Cet appareil est déjà déconnecté.");
}
Result<void> Store::revoke_others(UserId id, const std::string& current) {
    if (!device_known(id, current)) return refuse<void>(ErrorCode::NotFound, "Appareil inconnu.");
    std::vector<std::string> keys;
    for (const auto& [key, d] : user(id)->tokens) if (key != current) keys.push_back(key);
    for (const auto& key : keys) if (auto done = commit(Json::map({{"t", "token"}, {"user", id}, {"hash", key}, {"off", true}})); !done) return done;
    return ok();
}

Result<void> Store::remove_user(UserId actor, UserId target) {
    const User *a = user(actor), *b = user(target);
    if (a == nullptr || b == nullptr || b->removed) return refuse<void>(ErrorCode::NotFound, "Compte introuvable.");
    if (!a->owner || b->owner) return refuse<void>(ErrorCode::PermissionDenied, "Seule la personne qui a installé DEVSKY peut faire cela.");
    return commit(Json::map({{"t", "removed"}, {"id", target}}));
}

Result<void> Store::rename_user(UserId id, std::string_view name, int color) {
    auto clean = clean_name(name, 48);
    if (!clean) return Result<void>::failure(clean.error());
    if (user(id) == nullptr) return refuse<void>(ErrorCode::NotFound, "Compte introuvable.");
    const std::string wanted = folded(clean.value());
    for (const auto& [key, u] : users_) if (key != id && !u.removed && folded(u.name) == wanted) return refuse<void>(ErrorCode::AlreadyExists, "Ce nom est déjà pris.");
    return commit(Json::map({{"t", "rename"}, {"id", id}, {"name", clean.value()}, {"color", std::clamp(color, 0, 7)}}));
}

Result<void> Store::set_about(UserId id, std::string_view raw) {
    const std::string about = trimmed(raw);
    if (user(id) == nullptr) return refuse<void>(ErrorCode::NotFound, "Compte introuvable.");
    if (about.size() > kMaxAboutBytes || !valid_text(about) || about.find('\n') != std::string::npos) return refuse<void>(ErrorCode::InvalidArgument, "La présentation est trop longue ou contient un caractère interdit.");
    if (about == user(id)->about) return ok();
    return commit(Json::map({{"t", "about"}, {"id", id}, {"text", about}}));
}

Result<void> Store::set_photo(UserId id, std::span<const std::uint8_t> image) {
    const User* u = user(id);
    if (u == nullptr) return refuse<void>(ErrorCode::NotFound, "Compte introuvable.");
    const std::uint64_t old = u->photo;
    std::uint64_t fresh = 0;
    if (!image.empty()) {
        const std::string_view mime = image_mime(image);
        if (mime.empty() || image.size() > kMaxPhotoBytes) return refuse<void>(ErrorCode::InvalidArgument, "Cette image ne peut pas servir de photo de profil.");
        fresh = next_;
        // Le fichier d'abord : le journal ne cite jamais une photo absente.
        if (!folder_.empty()) {
            auto out = transfer::RandomFile::open_write(file_path(fresh));
            if (!out) return Result<void>::failure(out.error());
            if (auto cut = out.value().resize(image.size()); !cut) return cut;
            std::vector<std::uint8_t> bytes(image.begin(), image.end());
            if (const auto key = file_key(fresh); key && !Vault::crypt(*key, 0, bytes)) return refuse<void>(ErrorCode::Internal, "chiffrement impossible");
            if (auto put = out.value().write_at(0, bytes); !put) return put;
            if (auto flushed = out.value().flush(); !flushed) return flushed;
        }
        if (auto done = commit(Json::map({{"t", "file"}, {"id", fresh}, {"by", id}, {"name", "photo"}, {"mime", mime}, {"size", static_cast<std::uint64_t>(image.size())}}), false); !done) return done;
        if (auto done = commit(Json::map({{"t", "filed"}, {"id", fresh}}), false); !done) return done;
    } else if (old == 0) return ok();
    if (auto done = commit(Json::map({{"t", "photo"}, {"id", id}, {"file", fresh}})); !done) return done;
    if (old != 0 && !folder_.empty()) { std::error_code ec; fs::remove(file_path(old), ec); }
    return ok();
}

Result<void> Store::set_hidden(UserId id, bool hidden) {
    if (user(id) == nullptr) return refuse<void>(ErrorCode::NotFound, "Compte introuvable.");
    return user(id)->hidden == hidden ? ok() : commit(Json::map({{"t", "hide"}, {"id", id}, {"on", hidden}}));
}

Result<void> Store::set_muted(UserId who, ConversationId id, bool muted) {
    if (!member(id, who)) return refuse<void>(ErrorCode::NotFound, "Conversation introuvable.");
    return conversation(id)->members.at(who).muted == muted ? ok() : commit(Json::map({{"t", "mute"}, {"id", id}, {"who", who}, {"on", muted}}));
}

Result<void> Store::set_blocked(UserId id, UserId other, bool blocked) {
    if (id == other || user(id) == nullptr || user(other) == nullptr) return refuse<void>(ErrorCode::InvalidArgument, "Compte introuvable.");
    return commit(Json::map({{"t", "block"}, {"id", id}, {"who", other}, {"on", blocked}}));
}

const User* Store::user(UserId id) const { const auto f = users_.find(id); return f == users_.end() ? nullptr : &f->second; }
UserId Store::owner() const { for (const auto& [id, u] : users_) if (u.owner && !u.removed) return id; return 0; }

// --- conversations -----------------------------------------------------------

Result<ConversationId> Store::direct(UserId a, UserId b) {
    const User *x = user(a), *y = user(b);
    if (x == nullptr || y == nullptr || a == b || x->removed || y->removed) return refuse<ConversationId>(ErrorCode::NotFound, "Cette personne n'est plus là.");
    const auto existing = directs_.find({std::min(a, b), std::max(a, b)});
    if (existing != directs_.end()) return Result<ConversationId>::success(existing->second);
    const ConversationId id = next_;
    Json members = Json::list();
    members.push(a).push(b);
    if (auto done = commit(Json::map({{"t", "conv"}, {"id", id}, {"group", false}, {"by", a}, {"members", members}})); !done)
        return Result<ConversationId>::failure(done.error());
    return Result<ConversationId>::success(id);
}

Result<ConversationId> Store::create_group(UserId creator, std::string_view title, const std::vector<UserId>& wanted) {
    auto clean = clean_name(title, 80);
    if (!clean) return Result<ConversationId>::failure(clean.error());
    std::set<UserId> all(wanted.begin(), wanted.end());
    all.insert(creator);
    if (all.size() > kMaxMembers) return refuse<ConversationId>(ErrorCode::TooLarge, "Trop de membres.");
    Json members = Json::list();
    for (const UserId id : all) {
        const User* u = user(id);
        if (u == nullptr || u->removed) return refuse<ConversationId>(ErrorCode::NotFound, "Un des membres n'existe plus.");
        members.push(id);
    }
    const ConversationId id = next_;
    if (auto done = commit(Json::map({{"t", "conv"}, {"id", id}, {"group", true}, {"title", clean.value()}, {"by", creator}, {"members", members}})); !done)
        return Result<ConversationId>::failure(done.error());
    return Result<ConversationId>::success(id);
}

Result<void> Store::rename_group(UserId actor, ConversationId id, std::string_view title) {
    const Conversation* c = conversation(id);
    if (c == nullptr || !member(id, actor) || !c->group) return refuse<void>(ErrorCode::NotFound, "Groupe introuvable.");
    if (!c->members.at(actor).admin) return refuse<void>(ErrorCode::PermissionDenied, "Seul un administrateur du groupe peut le renommer.");
    auto clean = clean_name(title, 80);
    if (!clean) return Result<void>::failure(clean.error());
    return commit(Json::map({{"t", "title"}, {"id", id}, {"title", clean.value()}}));
}

Result<void> Store::set_member(UserId actor, ConversationId id, UserId who, bool present, bool admin) {
    const Conversation* c = conversation(id);
    if (c == nullptr || !member(id, actor) || !c->group) return refuse<void>(ErrorCode::NotFound, "Groupe introuvable.");
    const bool leaving = !present && actor == who;
    if (!leaving && !c->members.at(actor).admin) return refuse<void>(ErrorCode::PermissionDenied, "Seul un administrateur du groupe peut faire cela.");
    const User* u = user(who);
    if (u == nullptr || (present && u->removed)) return refuse<void>(ErrorCode::NotFound, "Cette personne n'existe plus.");
    if (!present && c->members.count(who) == 0) return refuse<void>(ErrorCode::NotFound, "Cette personne n'est pas dans le groupe.");
    if (present && c->members.size() >= kMaxMembers && c->members.count(who) == 0) return refuse<void>(ErrorCode::CapacityExceeded, "Le groupe est complet.");
    // Un groupe garde toujours un administrateur : le plus ancien membre prend le relais.
    const auto admins = std::count_if(c->members.begin(), c->members.end(), [](const auto& m) { return m.second.admin; });
    UserId heir = 0;
    if (c->members.count(who) != 0 && c->members.at(who).admin && admins == 1 && (!present || !admin)) {
        if (present) return refuse<void>(ErrorCode::InvalidState, "Nomme d'abord un autre administrateur.");
        for (const auto& [key, m] : c->members) if (key != who) { heir = key; break; }
    }
    if (heir != 0) if (auto done = commit(Json::map({{"t", "member"}, {"id", id}, {"who", heir}, {"on", true}, {"admin", true}})); !done) return done;
    return commit(Json::map({{"t", "member"}, {"id", id}, {"who", who}, {"on", present}, {"admin", present && admin}}));
}

bool Store::member(ConversationId id, UserId who) const { const Conversation* c = conversation(id); return c != nullptr && c->members.count(who) != 0; }
const Conversation* Store::conversation(ConversationId id) const { const auto f = conversations_.find(id); return f == conversations_.end() ? nullptr : &f->second; }

// --- messages ----------------------------------------------------------------

Result<void> Store::check_post(UserId sender, const Draft& d) const {
    const Conversation* c = conversation(d.conversation);
    if (c == nullptr || c->members.count(sender) == 0) return refuse<void>(ErrorCode::NotFound, "Conversation introuvable.");
    if (d.text.size() > kMaxTextBytes) return refuse<void>(ErrorCode::TooLarge, "Message trop long. Envoie-le plutôt en fichier.");
    if (!valid_text(d.text)) return refuse<void>(ErrorCode::InvalidArgument, "Le message contient un caractère illisible.");
    if (!c->group) for (const auto& [other, m] : c->members) {
        const User *me = user(sender), *you = user(other);
        if (other == sender) continue;
        if (you->removed) return refuse<void>(ErrorCode::NotFound, "Cette personne n'est plus là.");
        if (me->blocked.count(other) != 0) return refuse<void>(ErrorCode::PermissionDenied, "Tu as bloqué cette personne. Débloque-la pour lui écrire.");
        // Le blocage subi n'est pas révélé avec précision.
        if (you->blocked.count(sender) != 0) return refuse<void>(ErrorCode::PermissionDenied, "Ce message ne peut pas être remis.");
    }
    if (d.reply != 0) {
        const Message* m = message(d.reply);
        if (m == nullptr || m->conversation != d.conversation || !can_see(sender, *m)) return refuse<void>(ErrorCode::NotFound, "Le message cité n'existe plus.");
    }
    return ok();
}

Result<MessageId> Store::post(UserId sender, Draft d) {
    if (d.client_id.empty() || d.client_id.size() > 64 || !valid_text(d.client_id)) return refuse<MessageId>(ErrorCode::InvalidArgument, "Identifiant d'envoi absent.");
    // Même envoi répété après une coupure : même réponse, aucun doublon.
    if (const auto seen = client_ids_.find({sender, d.client_id}); seen != client_ids_.end()) return Result<MessageId>::success(seen->second);
    if (!client_kind(d.kind)) return refuse<MessageId>(ErrorCode::InvalidArgument, "Type de message inconnu.");
    if (auto checked = check_post(sender, d); !checked) return Result<MessageId>::failure(checked.error());
    const Conversation& conv = conversations_.at(d.conversation);
    if (conv.group && conv.locked && !conv.members.at(sender).admin) return refuse<MessageId>(ErrorCode::PermissionDenied, "Seuls les administrateurs écrivent dans ce groupe.");
    if (conv.secret) {
        if (auto checked = check_secret(sender, conv, d.device); !checked) return Result<MessageId>::failure(checked.error());
        if (d.kind != "text" && d.kind != "file") return refuse<MessageId>(ErrorCode::InvalidArgument, "Type de message inconnu.");
        d.meta = Json(); // tout ce qui décrit le message voyage chiffré dans le texte.
    }
    if (d.kind == "file" || (d.kind == "feedback" && d.file != 0)) {
        const Attachment* f = file(d.file);
        if (f == nullptr || !f->complete || f->owner != sender || f->conversation != d.conversation) return refuse<MessageId>(ErrorCode::NotFound, "La pièce jointe n'est pas arrivée en entier.");
    } else {
        d.file = 0;
    }
    if (d.kind != "file") {
        if (trimmed(d.text).empty()) return refuse<MessageId>(ErrorCode::InvalidArgument, "Le message est vide.");
    }
    if (d.kind != "code") d.text = trimmed(d.text);
    // Métadonnées : on ne garde que les champs connus, bornés.
    Json meta;
    const auto keep_text = [&](const char* key, std::size_t max) {
        const auto v = d.meta[key].text();
        if (!v.empty() && v.size() <= max && valid_text(v)) meta.set(key, v);
    };
    const auto keep_int = [&](const char* key, std::int64_t max) {
        const auto v = d.meta[key].integer(-1);
        if (v >= 0 && v <= max) meta.set(key, v);
    };
    if (d.kind == "code") keep_text("lang", 24);
    if (d.kind == "text") keep_text("status", 240); // réponse à un statut : son début, pour s'y retrouver.
    if (d.kind == "file") { keep_int("w", 20000); keep_int("h", 20000); keep_int("ms", 3600000); keep_int("voice", 1); }
    if (d.kind == "poll") {
        if (d.text.size() > kMaxPollText) return refuse<MessageId>(ErrorCode::InvalidArgument, "La question est trop longue.");
        Json options = Json::list();
        std::set<std::string> known;
        for (const auto& one : d.meta["options"].items()) {
            const std::string option = trimmed(one.text());
            if (option.empty() || option.size() > kMaxPollText || !valid_text(option)) return refuse<MessageId>(ErrorCode::InvalidArgument, "Un choix du sondage est vide ou trop long.");
            if (!known.insert(option).second) return refuse<MessageId>(ErrorCode::InvalidArgument, "Deux choix du sondage sont identiques.");
            if (known.size() > kMaxPollOptions) return refuse<MessageId>(ErrorCode::InvalidArgument, "Un sondage a dix choix au maximum.");
            options.push(option);
        }
        if (known.size() < 2) return refuse<MessageId>(ErrorCode::InvalidArgument, "Un sondage demande au moins deux choix.");
        meta = Json::map({{"options", std::move(options)}});
        keep_int("multi", 1);
    }
    if (d.kind == "feedback") { keep_text("app", 80); keep_text("page", 200); keep_text("screen", 40); keep_int("level", 3); }
    if (d.forwarded != 0) meta.set("fwd", d.forwarded);
    const MessageId id = next_;
    Json e = Json::map({{"t", "msg"}, {"id", id}, {"conv", d.conversation}, {"from", sender}, {"cid", d.client_id}, {"kind", d.kind}, {"text", d.text}, {"at", clock_()}});
    if (conv.ttl != 0) e.set("ttl", conv.ttl);
    if (d.reply != 0) e.set("reply", d.reply);
    if (d.file != 0) e.set("file", d.file);
    if (!meta.is_null()) e.set("meta", meta);
    if (auto done = commit(e); !done) return Result<MessageId>::failure(done.error());
    return Result<MessageId>::success(id);
}

Result<MessageId> Store::post_system(UserId sender, ConversationId conv, std::string_view kind, std::string_view text, Json meta) {
    if (conversation(conv) == nullptr) return refuse<MessageId>(ErrorCode::NotFound, "Conversation introuvable.");
    if (sender != 0) { Draft d; d.conversation = conv; d.text = text; if (auto checked = check_post(sender, d); !checked) return Result<MessageId>::failure(checked.error()); }
    const MessageId id = next_;
    Json e = Json::map({{"t", "msg"}, {"id", id}, {"conv", conv}, {"from", sender}, {"kind", kind}, {"text", text}, {"at", clock_()}});
    if (!meta.is_null()) e.set("meta", std::move(meta));
    if (const std::int64_t ttl = conversation(conv)->ttl; ttl != 0 && kind != "call" && kind != "share") e.set("ttl", ttl);
    if (auto done = commit(e); !done) return Result<MessageId>::failure(done.error());
    return Result<MessageId>::success(id);
}

Result<void> Store::set_meta(MessageId id, Json meta) {
    const Message* m = message(id);
    if (m == nullptr || m->deleted) return refuse<void>(ErrorCode::NotFound, "Message introuvable.");
    return commit(Json::map({{"t", "meta"}, {"id", id}, {"meta", std::move(meta)}}));
}

Result<void> Store::edit(UserId actor, MessageId id, std::string_view text, std::string_view device) {
    const Message* m = message(id);
    if (m == nullptr || m->deleted || !can_see(actor, *m)) return refuse<void>(ErrorCode::NotFound, "Message introuvable.");
    if (const Conversation& c = conversations_.at(m->conversation); c.secret) if (auto checked = check_secret(actor, c, device); !checked) return checked;
    if (m->sender != actor || (m->kind != "text" && m->kind != "code" && m->kind != "file")) return refuse<void>(ErrorCode::PermissionDenied, "Tu ne peux modifier que tes propres messages.");
    if (clock_() - m->at > kEditWindowMs) return refuse<void>(ErrorCode::Expired, "Ce message a plus de deux jours : il ne peut plus être modifié.");
    const std::string clean = m->kind == "code" ? std::string(text) : trimmed(text);
    if (clean.size() > kMaxTextBytes || !valid_text(clean) || (m->kind != "file" && trimmed(clean).empty())) return refuse<void>(ErrorCode::InvalidArgument, "Texte vide ou trop long.");
    return commit(Json::map({{"t", "edit"}, {"id", id}, {"text", clean}, {"at", clock_()}}));
}

Result<void> Store::erase(UserId actor, MessageId id) {
    const Message* m = message(id);
    if (m == nullptr || m->deleted || !can_see(actor, *m)) return refuse<void>(ErrorCode::NotFound, "Message introuvable.");
    const Conversation& c = conversations_.at(m->conversation);
    if (m->sender != actor && !(c.group && c.members.at(actor).admin)) return refuse<void>(ErrorCode::PermissionDenied, "Tu ne peux supprimer que tes propres messages.");
    const std::uint64_t attached = m->file;
    if (auto done = commit(Json::map({{"t", "del"}, {"id", id}})); !done) return done;
    // Le journal garde l'événement d'origine ; le fichier, lui, disparaît vraiment.
    release(attached);
    return ok();
}

Result<void> Store::react(UserId actor, MessageId id, std::string_view emoji, bool on) {
    const Message* m = message(id);
    if (m == nullptr || m->deleted || !can_see(actor, *m)) return refuse<void>(ErrorCode::NotFound, "Message introuvable.");
    const bool ascii = std::any_of(emoji.begin(), emoji.end(), [](char c) { return static_cast<unsigned char>(c) <= 0x20; });
    if (emoji.empty() || emoji.size() > 32 || ascii || static_cast<unsigned char>(emoji.front()) < 0x80 || !valid_text(emoji)) return refuse<void>(ErrorCode::InvalidArgument, "Réaction inconnue.");
    if (on && m->reactions.size() >= 12 && m->reactions.count(std::string(emoji)) == 0) return refuse<void>(ErrorCode::CapacityExceeded, "Trop de réactions différentes.");
    return commit(Json::map({{"t", "react"}, {"id", id}, {"who", actor}, {"emoji", emoji}, {"on", on}}), false);
}

Result<void> Store::check_secret(UserId sender, const Conversation& c, std::string_view device) const {
    for (const auto& [id, m] : c.members) if (m.key.empty()) return refuse<void>(ErrorCode::InvalidState, "La conversation secrète attend que l'autre personne l'ouvre sur son appareil.");
    if (c.members.at(sender).device != device) return refuse<void>(ErrorCode::PermissionDenied, "Cette conversation secrète est liée à un autre de tes appareils : elle ne s'ouvre que là-bas.");
    return ok();
}

Result<void> Store::pin(UserId actor, MessageId id, bool on) {
    const Message* m = message(id);
    if (m == nullptr || m->deleted || !can_see(actor, *m) || m->kind == "info" || m->kind == "call") return refuse<void>(ErrorCode::NotFound, "Message introuvable.");
    const Conversation& c = conversations_.at(m->conversation);
    if (c.group && !c.members.at(actor).admin) return refuse<void>(ErrorCode::PermissionDenied, "Dans un groupe, seuls les administrateurs épinglent.");
    const bool has = std::find(c.pins.begin(), c.pins.end(), id) != c.pins.end();
    if (has == on) return ok();
    if (on && c.pins.size() >= kMaxPins) return refuse<void>(ErrorCode::CapacityExceeded, "20 messages épinglés au plus. Détache-en un d'abord.");
    return commit(Json::map({{"t", "pin"}, {"id", id}, {"on", on}}));
}

Result<void> Store::vote(UserId actor, MessageId id, std::int64_t option, bool on) {
    const Message* m = message(id);
    if (m == nullptr || m->deleted || m->kind != "poll" || !can_see(actor, *m)) return refuse<void>(ErrorCode::NotFound, "Sondage introuvable.");
    if (m->meta["closed"].truthy()) return refuse<void>(ErrorCode::PermissionDenied, "Ce sondage est clos.");
    if (option < 0 || option >= static_cast<std::int64_t>(m->meta["options"].items().size())) return refuse<void>(ErrorCode::InvalidArgument, "Ce choix n'existe pas.");
    const auto had = m->votes.find(actor);
    const std::uint32_t before = had == m->votes.end() ? 0 : had->second, bit = std::uint32_t{1} << option;
    const std::uint32_t after = !on ? before & ~bit : m->meta["multi"].truthy() ? before | bit : bit;
    if (after == before) return ok(); // renvoi : rien à écrire.
    return commit(Json::map({{"t", "vote"}, {"id", id}, {"who", actor}, {"picks", static_cast<std::uint64_t>(after)}}));
}

Result<void> Store::close_poll(UserId actor, MessageId id) {
    const Message* m = message(id);
    if (m == nullptr || m->deleted || m->kind != "poll" || !can_see(actor, *m)) return refuse<void>(ErrorCode::NotFound, "Sondage introuvable.");
    const Conversation& c = conversations_.at(m->conversation);
    if (m->sender != actor && !(c.group && c.members.at(actor).admin)) return refuse<void>(ErrorCode::PermissionDenied, "Seul l'auteur ou un administrateur peut clore ce sondage.");
    if (m->meta["closed"].truthy()) return ok();
    Json meta = m->meta;
    meta.set("closed", 1);
    return set_meta(id, std::move(meta));
}

Result<MessageId> Store::forward(UserId actor, MessageId id, ConversationId to, std::string_view client_id) {
    if (const auto seen = client_ids_.find({actor, std::string(client_id)}); seen != client_ids_.end()) return Result<MessageId>::success(seen->second);
    const Message* m = message(id);
    if (m == nullptr || m->deleted || !can_see(actor, *m)) return refuse<MessageId>(ErrorCode::NotFound, "Message introuvable.");
    if (m->kind != "text" && m->kind != "code" && m->kind != "file" && m->kind != "poll") return refuse<MessageId>(ErrorCode::InvalidArgument, "Ce message ne peut pas être transféré.");
    const Conversation* target = conversation(to);
    if (conversations_.at(m->conversation).secret || (target != nullptr && target->secret)) return refuse<MessageId>(ErrorCode::PermissionDenied, "Un message secret ne se transfère pas, et on ne transfère rien dans une conversation secrète.");
    Draft d;
    d.conversation = to; d.client_id = client_id; d.kind = m->kind; d.text = m->text;
    d.meta = m->meta; d.forwarded = m->meta["fwd"].id() != 0 ? m->meta["fwd"].id() : m->sender;
    if (auto checked = check_post(actor, d); !checked) return Result<MessageId>::failure(checked.error());
    if (target->group && target->locked && !target->members.at(actor).admin) return refuse<MessageId>(ErrorCode::PermissionDenied, "Seuls les administrateurs écrivent dans ce groupe.");
    if (m->kind == "file") {
        const Attachment* f = file(m->file);
        if (f == nullptr || !f->complete) return refuse<MessageId>(ErrorCode::NotFound, "La pièce jointe n'est plus disponible.");
        const std::uint64_t copy = next_;
        // Mêmes octets sur le disque, pas de copie : un fichier de 4 Go se transfère instantanément.
        if (auto done = commit(Json::map({{"t", "file"}, {"id", copy}, {"by", actor}, {"conv", to}, {"name", f->name}, {"mime", f->mime}, {"size", f->size}, {"base", physical(f->id)}}), false); !done) return Result<MessageId>::failure(done.error());
        if (auto done = commit(Json::map({{"t", "filed"}, {"id", copy}}), false); !done) return Result<MessageId>::failure(done.error());
        d.file = copy;
    }
    return post(actor, std::move(d));
}

std::size_t Store::expire_messages() {
    std::size_t done = 0;
    const std::int64_t now = clock_();
    while (!timers_.empty() && timers_.begin()->first <= now) {
        const MessageId id = timers_.begin()->second;
        const Message* m = message(id);
        if (m == nullptr || m->deleted) { timers_.erase(timers_.begin()); continue; }
        const std::uint64_t attached = m->file;
        if (!commit(Json::map({{"t", "del"}, {"id", id}}))) break;
        release(attached);
        ++done;
    }
    return done;
}

Result<void> Store::configure(UserId actor, ConversationId id, const Json& settings) {
    const Conversation* c = conversation(id);
    if (c == nullptr || c->members.count(actor) == 0) return refuse<void>(ErrorCode::NotFound, "Conversation introuvable.");
    const std::string about = settings["about"].is_text() ? trimmed(settings["about"].text()) : c->about;
    const bool locked = settings["locked"].type() == Json::Type::Bool ? settings["locked"].truthy() : c->locked;
    const std::int64_t ttl = settings["ttl"].type() == Json::Type::Int ? settings["ttl"].integer() : c->ttl;
    if (c->group && !c->members.at(actor).admin) return refuse<void>(ErrorCode::PermissionDenied, "Seul un administrateur du groupe peut changer ses réglages.");
    if (!c->group && (about != c->about || locked != c->locked)) return refuse<void>(ErrorCode::InvalidArgument, "Réglage réservé aux groupes.");
    if (about.size() > 300 || !valid_text(about)) return refuse<void>(ErrorCode::InvalidArgument, "La description fait 300 caractères au plus.");
    if (ttl != 0 && (ttl < kMinTtlMs || ttl > kMaxTtlMs)) return refuse<void>(ErrorCode::InvalidArgument, "Durée impossible pour les messages éphémères.");
    if (about == c->about && locked == c->locked && ttl == c->ttl) return ok();
    const bool timer = ttl != c->ttl;
    if (auto done = commit(Json::map({{"t", "conf"}, {"id", id}, {"about", about}, {"locked", locked}, {"ttl", ttl}})); !done) return done;
    if (timer) (void)post_system(0, id, "info", user(actor)->name + (ttl == 0 ? " a désactivé les messages éphémères." : " a activé les messages éphémères : effacés après " + lasting(ttl) + "."), {});
    return ok();
}

Result<ConversationId> Store::open_secret(UserId a, UserId b, std::string_view device, std::string_view key) {
    const User *x = user(a), *y = user(b);
    if (x == nullptr || y == nullptr || a == b || x->removed || y->removed) return refuse<ConversationId>(ErrorCode::NotFound, "Cette personne n'est plus là.");
    if (!public_key(key) || !device_id(device)) return refuse<ConversationId>(ErrorCode::InvalidArgument, "Clé de chiffrement invalide.");
    if (x->blocked.count(b) != 0 || y->blocked.count(a) != 0) return refuse<ConversationId>(ErrorCode::PermissionDenied, "Impossible d'ouvrir une conversation secrète avec cette personne.");
    std::size_t mine = 0;
    for (const auto& [cid, c] : conversations_) if (c.secret && c.members.count(a) != 0) ++mine;
    if (mine >= 50) return refuse<ConversationId>(ErrorCode::CapacityExceeded, "Trop de conversations secrètes. Supprime d'abord les anciennes.");
    const ConversationId id = next_;
    Json members = Json::list();
    members.push(a).push(b);
    if (auto done = commit(Json::map({{"t", "conv"}, {"id", id}, {"group", false}, {"secret", true}, {"by", a}, {"members", members}, {"key", key}, {"dev", device}})); !done)
        return Result<ConversationId>::failure(done.error());
    return Result<ConversationId>::success(id);
}

Result<void> Store::accept_secret(UserId who, ConversationId id, std::string_view device, std::string_view key) {
    const Conversation* c = conversation(id);
    if (c == nullptr || !c->secret || c->members.count(who) == 0) return refuse<void>(ErrorCode::NotFound, "Conversation introuvable.");
    if (!c->members.at(who).key.empty()) return refuse<void>(ErrorCode::AlreadyExists, "Cette conversation secrète est déjà ouverte sur un de tes appareils.");
    if (!public_key(key) || !device_id(device)) return refuse<void>(ErrorCode::InvalidArgument, "Clé de chiffrement invalide.");
    return commit(Json::map({{"t", "accept"}, {"id", id}, {"who", who}, {"key", key}, {"dev", device}}));
}

Result<void> Store::place(UserId who, ConversationId id, bool pinned, bool archived) {
    if (!member(id, who)) return refuse<void>(ErrorCode::NotFound, "Conversation introuvable.");
    const Membership& m = conversation(id)->members.at(who);
    if (m.pinned == pinned && m.archived == archived) return ok();
    return commit(Json::map({{"t", "place"}, {"id", id}, {"who", who}, {"pin", pinned}, {"arch", archived}}), false);
}

Result<void> Store::save(UserId who, MessageId id, bool on) {
    const User* u = user(who);
    const Message* m = message(id);
    if (u == nullptr || m == nullptr || m->deleted || !can_see(who, *m)) return refuse<void>(ErrorCode::NotFound, "Message introuvable.");
    if ((u->saved.count(id) != 0) == on) return ok();
    if (on && u->saved.size() >= kMaxSaved) return refuse<void>(ErrorCode::CapacityExceeded, "1000 messages enregistrés au plus.");
    return commit(Json::map({{"t", "save"}, {"id", who}, {"msg", id}, {"on", on}}), false);
}

Json Store::saved(UserId who) const {
    Json out = Json::list();
    if (const User* u = user(who)) for (auto it = u->saved.rbegin(); it != u->saved.rend(); ++it)
        if (const Message* m = message(*it); m != nullptr && !m->deleted && can_see(who, *m)) out.push(to_json(*m));
    return out;
}

Result<void> Store::mark_read(UserId who, ConversationId conv, MessageId upto) {
    const Conversation* c = conversation(conv);
    if (c == nullptr || c->members.count(who) == 0) return refuse<void>(ErrorCode::NotFound, "Conversation introuvable.");
    if (c->messages.empty()) return ok();
    upto = std::min(upto, c->messages.back());
    if (upto <= c->members.at(who).read) return ok();
    return commit(Json::map({{"t", "read"}, {"id", conv}, {"who", who}, {"upto", upto}}), false);
}

const Message* Store::message(MessageId id) const { const auto f = messages_.find(id); return f == messages_.end() ? nullptr : &f->second; }
std::vector<MessageId> Store::live(std::string_view kind) const {
    std::vector<MessageId> out;
    for (const auto& [id, m] : messages_) if (m.kind == kind && !m.deleted && m.meta["on"].truthy()) out.push_back(id);
    return out;
}
bool Store::can_see(UserId who, const Message& m) const {
    const Conversation* c = conversation(m.conversation);
    if (c == nullptr) return false;
    const auto found = c->members.find(who);
    return found != c->members.end() && m.id > found->second.from;
}

// --- statuts --------------------------------------------------------------------

Result<std::uint64_t> Store::post_status(UserId who, StatusDraft d) {
    using R = Result<std::uint64_t>;
    if (user(who) == nullptr) return refuse<std::uint64_t>(ErrorCode::NotFound, "Compte introuvable.");
    if (d.client_id.empty() || d.client_id.size() > 64 || !valid_text(d.client_id)) return refuse<std::uint64_t>(ErrorCode::InvalidArgument, "Identifiant d'envoi absent.");
    std::size_t live = 0;
    for (const auto& [id, s] : statuses_) if (s.user == who) {
        if (s.client_id == d.client_id) return R::success(id); // renvoi après une coupure.
        if (d.file != 0 && s.file == d.file) return refuse<std::uint64_t>(ErrorCode::InvalidArgument, "Cette photo est déjà dans un statut.");
        if (!s.deleted && clock_() - s.at < kStatusMs) ++live;
    }
    if (live >= kMaxStatuses) return refuse<std::uint64_t>(ErrorCode::CapacityExceeded, "Tu as déjà 30 statuts en ligne. Supprime-en un d'abord.");
    d.text = trimmed(d.text);
    if (d.text.size() > kMaxStatusBytes || !valid_text(d.text)) return refuse<std::uint64_t>(ErrorCode::InvalidArgument, "Ce statut est trop long ou contient un caractère illisible.");
    if (d.file != 0) {
        const Attachment* f = file(d.file);
        if (f == nullptr || !f->complete || f->owner != who || f->conversation != 0 || user(who)->photo == f->id) return refuse<std::uint64_t>(ErrorCode::NotFound, "La photo n'est pas arrivée en entier.");
    } else if (d.text.empty()) return refuse<std::uint64_t>(ErrorCode::InvalidArgument, "Le statut est vide.");
    const std::uint64_t id = next_;
    Json except = Json::list();
    for (const UserId other : std::set<UserId>(d.except.begin(), d.except.end())) if (other != who && user(other) != nullptr) except.push(other);
    Json e = Json::map({{"t", "status"}, {"id", id}, {"who", who}, {"cid", d.client_id}, {"text", d.text}, {"color", std::clamp(d.color, 0, 7)}, {"at", clock_()}, {"except", except}});
    if (d.file != 0) e.set("file", d.file);
    if (auto done = commit(e); !done) return R::failure(done.error());
    return R::success(id);
}

bool Store::can_see_status(UserId viewer, const Status& s) const {
    const User *me = user(viewer), *author = user(s.user);
    if (me == nullptr || me->removed || author == nullptr || author->removed || clock_() - s.at >= kStatusMs) return false;
    if (viewer == s.user) return true;
    // Une personne arrivée après l'envoi ne faisait pas partie du public choisi.
    return viewer < s.id && s.except.count(viewer) == 0 && me->blocked.count(s.user) == 0 && author->blocked.count(viewer) == 0;
}

Result<void> Store::erase_status(UserId who, std::uint64_t id) {
    const auto s = statuses_.find(id);
    if (s == statuses_.end() || s->second.deleted || s->second.user != who) return refuse<void>(ErrorCode::NotFound, "Ce statut n'existe plus.");
    const std::uint64_t photo = s->second.file;
    if (auto done = commit(Json::map({{"t", "unstatus"}, {"id", id}})); !done) return done;
    if (photo != 0 && !folder_.empty()) { std::error_code ec; fs::remove(file_path(photo), ec); }
    return ok();
}

Result<void> Store::view_status(UserId who, std::uint64_t id) {
    const auto s = statuses_.find(id);
    if (s == statuses_.end() || s->second.deleted || !can_see_status(who, s->second)) return refuse<void>(ErrorCode::NotFound, "Ce statut n'existe plus.");
    if (who == s->second.user || s->second.views.count(who) != 0) return ok();
    // Qui cache sa présence regarde sans être nommé.
    return commit(Json::map({{"t", "view"}, {"id", id}, {"who", who}, {"at", clock_()}, {"quiet", user(who)->hidden}}), false);
}

Json Store::statuses(UserId viewer, std::uint64_t since) const {
    Json out = Json::list();
    for (const auto& [id, s] : statuses_) {
        if (!can_see_status(viewer, s)) continue;
        const auto mine = s.views.find(viewer);
        bool changed = s.rev > since || (mine != s.views.end() && mine->second.rev > since);
        if (viewer == s.user) for (const auto& [who, v] : s.views) changed = changed || v.rev > since;
        if (!changed) continue;
        if (s.deleted) { if (since != 0) out.push(Json::map({{"id", id}, {"del", true}})); continue; }
        // `left` plutôt qu'une date : l'horloge d'un téléphone est souvent fausse.
        Json one = Json::map({{"id", id}, {"user", s.user}, {"color", s.color}, {"at", s.at}, {"left", std::min(kStatusMs, s.at + kStatusMs - clock_())}});
        if (!s.text.empty()) one.set("text", s.text);
        if (const Attachment* f = file(s.file)) one.set("file", Json::map({{"id", f->id}, {"mime", f->mime}, {"size", f->size}}));
        if (mine != s.views.end()) one.set("seen", true);
        if (viewer == s.user) {
            if (!s.except.empty()) one.set("except", static_cast<std::uint64_t>(s.except.size()));
            if (!user(viewer)->hidden) { // règle réciproque, comme pour « en ligne ».
                Json views = Json::list();
                for (const auto& [who, v] : s.views) if (!v.quiet) views.push(Json::map({{"user", who}, {"at", v.at}}));
                one.set("views", std::move(views));
            }
        }
        out.push(std::move(one));
    }
    return out;
}

std::size_t Store::expire() {
    std::size_t gone = 0;
    for (auto it = statuses_.begin(); it != statuses_.end();) {
        if (clock_() - it->second.at < kStatusMs) { ++it; continue; }
        if (it->second.file != 0 && !folder_.empty()) { std::error_code ec; fs::remove(file_path(it->second.file), ec); }
        it = statuses_.erase(it);
        ++gone;
    }
    return gone;
}

// --- pièces jointes ------------------------------------------------------------

Result<std::uint64_t> Store::declare_file(UserId owner_id, ConversationId conv, std::string_view name, std::string_view mime, std::uint64_t size) {
    if (conv == 0) { // photo d'un statut : pas de conversation.
        if (user(owner_id) == nullptr || (mime != "image/webp" && mime != "image/jpeg" && mime != "image/png")) return refuse<std::uint64_t>(ErrorCode::InvalidArgument, "Un statut accepte seulement une photo.");
        if (size > kMaxStatusPhoto) return refuse<std::uint64_t>(ErrorCode::TooLarge, "Cette photo est trop lourde pour un statut.");
    } else if (!member(conv, owner_id)) return refuse<std::uint64_t>(ErrorCode::NotFound, "Conversation introuvable.");
    if (size == 0) return refuse<std::uint64_t>(ErrorCode::InvalidArgument, "Ce fichier est vide.");
    if (size > kMaxFileBytes) return refuse<std::uint64_t>(ErrorCode::TooLarge, "Fichier trop grand pour une conversation. Utilise l'envoi direct du volet Code.");
    std::string clean(name);
    std::replace(clean.begin(), clean.end(), '/', '_');
    if (!transfer::validate_relative_path(clean)) clean = "fichier"; // nom hostile : remplacé, pas interprété.
    const bool mime_ok = mime.size() <= 100 && !mime.empty() && std::all_of(mime.begin(), mime.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '/' || c == '-' || c == '+' || c == '.'; });
    std::error_code ec;
    if (!folder_.empty()) if (const auto space = fs::space(folder_, ec); !ec && space.available < size + (std::uint64_t{256} << 20))
        return refuse<std::uint64_t>(ErrorCode::CapacityExceeded, "Plus assez de place sur l'ordinateur qui héberge le groupe.");
    const std::uint64_t id = next_;
    if (auto done = commit(Json::map({{"t", "file"}, {"id", id}, {"by", owner_id}, {"conv", conv}, {"name", clean},
            {"mime", mime_ok ? mime : std::string_view("application/octet-stream")}, {"size", size}}), false); !done)
        return Result<std::uint64_t>::failure(done.error());
    return Result<std::uint64_t>::success(id);
}

Result<void> Store::complete_file(UserId owner_id, std::uint64_t id) {
    const Attachment* f = file(id);
    if (f == nullptr || f->owner != owner_id) return refuse<void>(ErrorCode::NotFound, "Fichier introuvable.");
    if (f->complete) return ok();
    return commit(Json::map({{"t", "filed"}, {"id", id}}));
}

const Attachment* Store::file(std::uint64_t id) const { const auto f = files_.find(id); return f == files_.end() ? nullptr : &f->second; }
std::uint64_t Store::physical(std::uint64_t id) const { const Attachment* f = file(id); return f != nullptr && f->base != 0 ? f->base : id; }
// « .lfe » : chiffré. « .bin » : écrit en clair par une version précédente, pas encore converti.
fs::path Store::file_path(std::uint64_t id) const {
    const fs::path base = folder_ / "fichiers" / std::to_string(physical(id));
    fs::path plain = base; plain += ".bin";
    std::error_code ec;
    if (!vault_.on() || fs::exists(plain, ec)) return plain;
    fs::path sealed = base; sealed += ".lfe";
    return sealed;
}
std::optional<FileKey> Store::file_key(std::uint64_t id) const {
    if (!vault_.on() || file_path(id).extension() != ".lfe") return std::nullopt;
    return vault_.file_key(physical(id));
}
void Store::release(std::uint64_t attached) {
    if (attached == 0 || folder_.empty()) return;
    const std::uint64_t p = physical(attached);
    for (const auto& [id, m] : messages_) if (!m.deleted && m.file != 0 && physical(m.file) == p) return; // transféré ailleurs : on garde.
    std::error_code ec;
    fs::remove(file_path(attached), ec);
}

bool Store::can_read_file(UserId who, const Attachment& f) const {
    if (!f.complete) return false;
    if (f.conversation == 0) { // photo de profil : visible du groupe tant qu'elle est en service.
        for (const auto& [id, s] : statuses_) if (s.file == f.id) return !s.deleted && can_see_status(who, s);
        const User *me = user(who), *u = user(f.owner);
        return me != nullptr && !me->removed && u != nullptr && u->photo == f.id;
    }
    const Conversation* c = conversation(f.conversation);
    if (c == nullptr || c->members.count(who) == 0) return false;
    // Lisible seulement si un message visible et non supprimé le porte encore.
    for (auto it = c->messages.rbegin(); it != c->messages.rend() && *it > f.id; ++it) {
        const Message& m = messages_.at(*it);
        if (m.file == f.id) return can_see(who, m);
    }
    return false;
}

Json Store::files(UserId who, std::string_view kind, bool mine, MessageId before, std::size_t count) const {
    Json out = Json::list();
    for (auto it = before == 0 ? messages_.rbegin() : std::make_reverse_iterator(messages_.lower_bound(before)); it != messages_.rend() && out.items().size() < count; ++it) {
        const Message& m = it->second;
        const Attachment* f = m.deleted || m.file == 0 ? nullptr : file(m.file);
        if (f == nullptr || (mine && m.sender != who) || !can_see(who, m) || (!kind.empty() && file_kind(m, *f) != kind)) continue;
        out.push(to_json(m));
    }
    return out;
}

Json Store::usage(UserId who) const {
    std::map<std::string_view, std::pair<std::uint64_t, std::uint64_t>> by{{"photo", {}}, {"voice", {}}, {"file", {}}};
    std::uint64_t mine = 0;
    for (const auto& [id, m] : messages_) {
        const Attachment* f = m.deleted || m.file == 0 ? nullptr : file(m.file);
        if (f == nullptr || !can_see(who, m)) continue;
        auto& [n, bytes] = by[file_kind(m, *f)];
        ++n; bytes += f->size;
        if (m.sender == who) mine += f->size;
    }
    Json out = Json::map({{"mine", mine}});
    for (const auto& [kind, v] : by) out.set(std::string(kind), Json::map({{"n", v.first}, {"bytes", v.second}}));
    return out;
}

Store::Disk Store::disk() const {
    Disk d;
    if (folder_.empty()) return d;
    std::error_code ec;
    d.journal = journal_ ? journal_->end : 0;
    for (fs::directory_iterator it(folder_ / "fichiers", ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code one;
        if (const auto size = it->file_size(one); !one) d.files += size;
    }
    if (const auto space = fs::space(folder_, ec); !ec) d.free = space.available;
    return d;
}

std::set<std::uint64_t> Store::used_files() const {
    std::set<std::uint64_t> used;
    for (const auto& [id, m] : messages_) if (!m.deleted && m.file != 0) used.insert(physical(m.file));
    for (const auto& [id, u] : users_) if (u.photo != 0) used.insert(u.photo);
    for (const auto& [id, s] : statuses_) if (s.file != 0) used.insert(s.file);
    return used;
}

Store::Snapshot Store::snapshot() const {
    Snapshot out;
    out.journal = journal_ ? journal_->end : 0;
    out.vault = vault_;
    for (const auto id : used_files()) if (const Attachment* f = file(id); f != nullptr && f->complete) out.files[id] = f->size;
    return out;
}

Result<Store::Summary> Store::inspect(const fs::path& folder) {
    Store s([] { return std::int64_t{0}; });
    s.folder_ = folder;
    auto vault = Vault::open(folder, false); // une sauvegarde ne reçoit jamais de clé neuve.
    if (!vault) return Result<Summary>::failure(vault.error());
    s.vault_ = vault.value();
    Replay seen;
    if (s.replay(folder / "journal.jsonl", &seen) == 0) return refuse<Summary>(ErrorCode::NotFound, "Cette sauvegarde est vide ou abîmée.");
    if (seen.locked != 0) return refuse<Summary>(ErrorCode::NotFound, s.vault_.on() ? "Cette sauvegarde est abîmée." : "Cette sauvegarde est chiffrée, mais sa clé « cle.ldv » manque à côté.");
    s.statuses_.clear(); // finis pour la plupart : leurs photos ne manquent à personne.
    Summary out;
    for (const auto& [id, u] : s.users_) { if (!u.removed) ++out.people; if (u.owner) out.owner = u.name; }
    for (const auto& [id, m] : s.messages_) if (!m.deleted) { ++out.messages; out.last = std::max(out.last, m.at); }
    for (const auto& [id, size] : s.snapshot().files) { std::error_code ec; if (const auto there = fs::file_size(s.file_path(id), ec); ec || there != size) ++out.missing; }
    return Result<Summary>::success(std::move(out));
}

std::uint64_t Store::clean() {
    if (folder_.empty()) return 0;
    const auto used = used_files();
    std::uint64_t freed = 0;
    for (const auto& [id, f] : files_) {
        if (f.base != 0 || used.count(id) != 0) continue;
        std::error_code ec;
        const fs::path path = file_path(id);
        const auto size = fs::file_size(path, ec);
        if (ec) continue;
        const auto age = fs::file_time_type::clock::now() - fs::last_write_time(path, ec);
        if (ec || age < std::chrono::hours(24)) continue; // peut-être un envoi en pause.
        if (fs::remove(path, ec) && !ec) freed += size;
    }
    return freed;
}

// --- lecture ---------------------------------------------------------------------

Json Store::to_json(const User& u) {
    Json j = Json::map({{"id", u.id}, {"name", u.name}, {"color", u.color}});
    if (u.owner) j.set("owner", true);
    if (!u.about.empty()) j.set("about", u.about);
    if (u.photo != 0) j.set("photo", u.photo);
    if (u.removed) j.set("gone", true);
    return j;
}

Json Store::to_json(const Message& m) const {
    Json j = Json::map({{"id", m.id}, {"conv", m.conversation}, {"from", m.sender}, {"at", m.at}, {"rev", m.rev}});
    if (m.deleted) return j.set("del", true);
    j.set("kind", m.kind);
    if (!m.text.empty()) j.set("text", m.text);
    if (!m.client_id.empty()) j.set("cid", m.client_id);
    if (m.reply != 0) j.set("reply", m.reply);
    if (m.edited != 0) j.set("edited", m.edited);
    if (!m.meta.is_null()) j.set("meta", m.meta);
    if (const Attachment* f = file(m.file)) j.set("file", Json::map({{"id", f->id}, {"name", f->name}, {"mime", f->mime}, {"size", f->size}}));
    if (!m.reactions.empty()) {
        Json all = Json::map();
        for (const auto& [emoji, who] : m.reactions) { Json ids = Json::list(); for (const UserId id : who) ids.push(id); all.set(emoji, std::move(ids)); }
        j.set("react", std::move(all));
    }
    if (!m.votes.empty()) {
        Json all = Json::list();
        for (std::size_t i = 0; i < m.meta["options"].items().size(); ++i) {
            Json ids = Json::list();
            for (const auto& [who, picks] : m.votes) if ((picks >> i & 1U) != 0) ids.push(who);
            all.push(std::move(ids));
        }
        j.set("votes", std::move(all));
    }
    if (m.ttl != 0) j.set("ttl", m.ttl);
    return j;
}

Json Store::to_json(const Conversation& c, UserId viewer) const {
    Json members = Json::list();
    for (const auto& [id, m] : c.members) {
        Json one = Json::map({{"id", id}, {"read", m.read}});
        if (m.admin) one.set("admin", true);
        if (c.secret && !m.key.empty()) one.set("key", m.key).set("dev", m.device);
        members.push(std::move(one));
    }
    Json j = Json::map({{"id", c.id}, {"group", c.group}, {"members", members}, {"rev", c.rev}});
    if (c.group) j.set("title", c.title);
    if (c.secret) j.set("secret", true);
    if (c.locked) j.set("locked", true);
    if (!c.about.empty()) j.set("about", c.about);
    if (c.ttl != 0) j.set("ttl", c.ttl);
    if (!c.pins.empty()) { Json pins = Json::list(); for (const MessageId p : c.pins) pins.push(p); j.set("pins", std::move(pins)); }
    const auto me = c.members.find(viewer);
    if (me != c.members.end()) {
        std::int64_t unread = 0;
        for (auto it = c.messages.rbegin(); it != c.messages.rend() && *it > me->second.read && unread < 1000; ++it) {
            const Message& m = messages_.at(*it);
            if (m.sender != viewer && !m.deleted) ++unread;
        }
        j.set("unread", unread);
        if (me->second.muted) j.set("muted", true);
        if (me->second.pinned) j.set("pinned", true);
        if (me->second.archived) j.set("archived", true);
    }
    return j;
}

Json Store::sync(UserId who, std::uint64_t since) const {
    Json out = Json::map({{"rev", rev_}});
    Json people = Json::list(), conversations = Json::list(), messages = Json::list(), ids = Json::list();
    const User* me = user(who);
    Json blocked = Json::list();
    if (me != nullptr) for (const UserId id : me->blocked) blocked.push(id);
    std::vector<const Message*> changed;
    if (since > rev_) since = 0; // journal reparti de zéro : l'appareil recharge tout.
    if (since != 0) for (auto it = by_rev_.upper_bound(since); it != by_rev_.end() && changed.size() <= kSyncMessages; ++it)
        if (const Message& m = messages_.at(it->second); can_see(who, m)) changed.push_back(&m);
    const bool fresh = since == 0 || changed.size() > kSyncMessages;
    for (const auto& [id, c] : conversations_) {
        if (c.members.count(who) == 0) continue;
        ids.push(id);
        if (fresh || c.rev > since) conversations.push(to_json(c, who));
        if (!fresh) continue;
        const std::size_t from = c.messages.size() > kFirstMessages ? c.messages.size() - kFirstMessages : 0;
        for (std::size_t i = from; i < c.messages.size(); ++i) if (const Message& m = messages_.at(c.messages[i]); can_see(who, m)) messages.push(to_json(m));
    }
    for (const auto& [id, u] : users_) if (fresh || u.rev > since) people.push(to_json(u));
    out.set("ids", std::move(ids));
    if (fresh) out.set("fresh", true); else for (const Message* m : changed) messages.push(to_json(*m));
    out.set("users", std::move(people)).set("convs", std::move(conversations)).set("msgs", std::move(messages)).set("blocked", std::move(blocked));
    if (Json status = statuses(who, fresh ? 0 : since); !status.items().empty()) out.set("status", std::move(status));
    if (me != nullptr && me->hidden) out.set("hidden", true);
    if (me != nullptr) { Json saved = Json::list(); for (const MessageId id : me->saved) saved.push(id); out.set("saved", std::move(saved)); }
    return out;
}

Json Store::history(UserId who, ConversationId conv, MessageId before, std::size_t count) const {
    Json out = Json::list();
    const Conversation* c = conversation(conv);
    if (c == nullptr || c->members.count(who) == 0) return out;
    auto end = before == 0 ? c->messages.end() : std::lower_bound(c->messages.begin(), c->messages.end(), before);
    auto begin = end - static_cast<std::ptrdiff_t>(std::min<std::size_t>(count, static_cast<std::size_t>(end - c->messages.begin())));
    for (; begin != end; ++begin) if (const Message& m = messages_.at(*begin); can_see(who, m)) out.push(to_json(m));
    return out;
}

Json Store::search(UserId who, ConversationId conv, std::string_view query, std::size_t count) const {
    Json out = Json::list();
    const std::string wanted = folded(trimmed(query));
    if (wanted.size() < 2) return out;
    for (auto it = messages_.rbegin(); it != messages_.rend() && out.items().size() < count; ++it) {
        const Message& m = it->second;
        if (m.deleted || (conv != 0 && m.conversation != conv) || !can_see(who, m)) continue;
        const Attachment* f = file(m.file);
        if (folded(m.text).find(wanted) != std::string::npos || (f != nullptr && folded(f->name).find(wanted) != std::string::npos)) out.push(to_json(m));
    }
    return out;
}

} // namespace plpt::node
