// LDEVLINK237 — engine/net/chat_hub.cpp — salons de discussion (protocole 1.6).
#include "chat_hub.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

#include "wire.hpp"

namespace plpt::net {
namespace {

Error hub_error(ErrorCode code, std::string text) { return Error{code, std::move(text), "salons"}; }

char ascii_lower(char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c; }

bool name_char(unsigned char c) {
    // Lettres, chiffres, '_', '-', '.', et tout octet UTF-8 non ASCII (accents).
    return std::isalnum(c) || c == '_' || c == '-' || c == '.' || c >= 0x80;
}

constexpr std::uint64_t kPostWindowMs = 5000;
constexpr unsigned kPostsPerWindow = 8;
constexpr unsigned kActionsPerWindow = 24;
constexpr std::uint64_t kTypingIntervalMs = 2000;

} // namespace

Result<std::string> normalize_channel_name(std::string_view raw) {
    std::string out;
    bool dash = false;
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const auto c = static_cast<unsigned char>(raw[i]);
        if (i == 0 && c == '#') continue; // « #frontend » accepté
        if (c < 0x20 || c == 0x7F) return Result<std::string>::failure(hub_error(ErrorCode::InvalidArgument, "nom de salon invalide"));
        if (c == ' ' || c == '-' || c == '\t') {
            if (!out.empty() && !dash) { out.push_back('-'); dash = true; }
            continue;
        }
        if (!name_char(c)) continue; // ponctuation ignorée, comme Discord
        out.push_back(ascii_lower(static_cast<char>(c)));
        dash = false;
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    if (out.empty()) return Result<std::string>::failure(hub_error(ErrorCode::InvalidArgument, "nom de salon vide"));
    if (out.size() > kMaxChannelNameBytes) return Result<std::string>::failure(hub_error(ErrorCode::TooLarge, "nom de salon trop long (32 octets)"));
    auto checked = sanitize_name(out, kMaxChannelNameBytes);
    if (!checked) return Result<std::string>::failure(hub_error(ErrorCode::InvalidArgument, "nom de salon non UTF-8"));
    return Result<std::string>::success(std::move(out));
}

Result<std::string> sanitize_emoji(std::string_view raw) {
    auto clean = sanitize_name(raw, kMaxEmojiBytes);
    if (!clean) return Result<std::string>::failure(hub_error(ErrorCode::InvalidArgument, "réaction invalide"));
    for (const char c : clean.value())
        if (c == ' ' || c == '\t') return Result<std::string>::failure(hub_error(ErrorCode::InvalidArgument, "réaction invalide"));
    return clean;
}

std::vector<ParticipantId> resolve_mentions(std::string_view body, std::span<const ChatHub::Member> roster, bool& everyone) {
    everyone = false;
    std::vector<ParticipantId> found;
    // Plus long nom d'abord : « @Anne-Marie » ne doit pas mentionner « Anne ».
    std::vector<const ChatHub::Member*> order;
    for (const auto& m : roster) if (!m.name.empty()) order.push_back(&m);
    std::sort(order.begin(), order.end(), [](const auto* a, const auto* b) { return a->name.size() > b->name.size(); });
    auto matches_at = [&](std::size_t pos, std::string_view word) {
        if (pos + word.size() > body.size()) return false;
        for (std::size_t k = 0; k < word.size(); ++k)
            if (ascii_lower(body[pos + k]) != ascii_lower(word[k])) return false;
        const std::size_t end = pos + word.size();
        return end == body.size() || !name_char(static_cast<unsigned char>(body[end])) || body[end] == '.';
    };
    for (std::size_t i = 0; i < body.size(); ++i) {
        if (body[i] != '@') continue;
        if (i > 0 && name_char(static_cast<unsigned char>(body[i - 1]))) continue; // adresse e-mail
        const std::size_t at = i + 1;
        if (matches_at(at, "tous") || matches_at(at, "everyone") || matches_at(at, "here")) { everyone = true; continue; }
        for (const auto* m : order) {
            if (matches_at(at, m->name)) {
                if (std::find(found.begin(), found.end(), m->id) == found.end() && found.size() < kMaxMentions)
                    found.push_back(m->id);
                i = at + m->name.size() - 1;
                break;
            }
        }
    }
    return found;
}

ChatHub::ChatHub(bool default_channels) {
    if (!default_channels) {
        (void)create_channel("général", "Discussion libre de l'équipe", false);
        dirty_ = false; // salons par défaut : rien à sauvegarder tant que personne n'écrit
        return;
    }
    (void)create_channel("général", "Discussion libre de l'équipe", false);
    (void)create_channel("annonces", "Infos importantes de l'hôte — lecture seule", true);
    (void)create_channel("frontend", "UI, composants, CSS, accessibilité", false);
    (void)create_channel("backend", "API, base de données, services", false);
    (void)create_channel("bugs", "Anomalies trouvées pendant le test", false);
    (void)create_channel("revue-code", "Relectures, suggestions, PR", false);
    (void)create_channel("détente", "Hors sujet, pause café", false);
    for (auto& c : channels_) if (c.host_only) c.kind = ChannelKind::Announcements;
    dirty_ = false; // salons par défaut : rien à sauvegarder tant que personne n'écrit
}

const ChannelInfo* ChatHub::find_channel(std::uint32_t id) const {
    const auto it = std::find_if(channels_.begin(), channels_.end(), [&](const ChannelInfo& c) { return c.id == id; });
    return it == channels_.end() ? nullptr : &*it;
}

Result<ChannelInfo> ChatHub::create_channel(std::string_view name, std::string_view topic, bool host_only) {
    if (channels_.size() >= kMaxChannels) return Result<ChannelInfo>::failure(hub_error(ErrorCode::CapacityExceeded, "32 salons au plus"));
    auto normalized = normalize_channel_name(name);
    if (!normalized) return Result<ChannelInfo>::failure(normalized.error());
    for (const auto& c : channels_)
        if (c.name == normalized.value()) return Result<ChannelInfo>::failure(hub_error(ErrorCode::AlreadyExists, "ce salon existe déjà"));
    ChannelInfo info;
    info.id = next_channel_++;
    info.name = std::move(normalized).value();
    if (!topic.empty()) {
        auto clean = sanitize_name(topic, kMaxChannelTopicBytes);
        if (!clean) return Result<ChannelInfo>::failure(hub_error(ErrorCode::InvalidArgument, "sujet de salon invalide"));
        info.topic = std::move(clean).value();
    }
    info.host_only = host_only;
    info.kind = host_only ? ChannelKind::Announcements : ChannelKind::Text;
    channels_.push_back(info);
    dirty_ = true;
    return Result<ChannelInfo>::success(std::move(info));
}

Result<void> ChatHub::remove_channel(std::uint32_t id) {
    if (id == kGeneralChannel) return Result<void>::failure(hub_error(ErrorCode::PermissionDenied, "#général est permanent"));
    const auto it = std::find_if(channels_.begin(), channels_.end(), [&](const ChannelInfo& c) { return c.id == id; });
    if (it == channels_.end()) return Result<void>::failure(hub_error(ErrorCode::NotFound, "salon inconnu"));
    channels_.erase(it);
    history_.erase(id);
    dirty_ = true;
    return Result<void>::success();
}

bool ChatHub::rate_ok(std::map<ParticipantId, Window>& windows, ParticipantId who, std::uint64_t now_ms,
    unsigned limit, std::uint64_t window_ms) {
    auto& w = windows[who];
    if (now_ms < w.start_ms || now_ms - w.start_ms >= window_ms) w = Window{now_ms, 0};
    if (w.count >= limit) return false;
    ++w.count;
    return true;
}

Result<ChannelMessage> ChatHub::post(const Member& author, const ChannelPost& post, std::uint64_t now_ms,
    std::span<const Member> roster) {
    using R = Result<ChannelMessage>;
    const auto* channel = find_channel(post.channel);
    if (!channel) return R::failure(hub_error(ErrorCode::NotFound, "salon inconnu"));
    if (channel->host_only && !author.host) return R::failure(hub_error(ErrorCode::PermissionDenied, "seul l'hôte publie dans #" + channel->name));
    auto body = sanitize_chat_body(post.body);
    if (!body) return R::failure(body.error());
    if (post.reply_to != 0) {
        const auto* parent = find_message(post.reply_to);
        if (!parent || parent->channel != post.channel)
            return R::failure(hub_error(ErrorCode::NotFound, "message cité introuvable dans ce salon"));
    }
    if (!author.host && !rate_ok(post_rates_, author.id, now_ms, kPostsPerWindow, kPostWindowMs))
        return R::failure(hub_error(ErrorCode::RateLimited, "trop de messages : patientez quelques secondes"));
    ChannelMessage message;
    message.id = next_message_++;
    message.channel = post.channel;
    message.sender = author.id;
    message.sender_name = author.name;
    message.body = std::move(body).value();
    message.sent_ms = now_ms;
    message.reply_to = post.reply_to;
    message.mentions = resolve_mentions(message.body, roster, message.mentions_everyone);
    // @tous réservé à l'hôte : pas de notification de masse par un invité.
    if (!author.host) message.mentions_everyone = false;
    auto& log = history_[post.channel];
    log.push_back(message);
    while (log.size() > kMaxChannelHistory) log.pop_front();
    dirty_ = true;
    return R::success(std::move(message));
}

ChannelMessage* ChatHub::find_mutable(std::uint64_t id) {
    for (auto& [channel, log] : history_) {
        (void)channel;
        // Identifiants croissants : recherche dichotomique dans chaque salon.
        const auto it = std::lower_bound(log.begin(), log.end(), id, [](const ChannelMessage& m, std::uint64_t v) { return m.id < v; });
        if (it != log.end() && it->id == id) return &*it;
    }
    return nullptr;
}

const ChannelMessage* ChatHub::find_message(std::uint64_t id) const {
    return const_cast<ChatHub*>(this)->find_mutable(id);
}

Result<ChannelMessage> ChatHub::apply(const Member& actor, const ChannelAction& action, std::uint64_t now_ms,
    std::span<const Member> roster) {
    using R = Result<ChannelMessage>;
    auto* message = find_mutable(action.message_id);
    if (!message) return R::failure(hub_error(ErrorCode::NotFound, "message introuvable (trop ancien ?)"));
    if (!actor.host && !rate_ok(action_rates_, actor.id, now_ms, kActionsPerWindow, kPostWindowMs))
        return R::failure(hub_error(ErrorCode::RateLimited, "trop d'actions : patientez quelques secondes"));
    switch (action.kind) {
    case ChannelActionKind::ReactAdd:
    case ChannelActionKind::ReactRemove: {
        if (message->deleted) return R::failure(hub_error(ErrorCode::InvalidState, "message supprimé"));
        auto emoji = sanitize_emoji(action.text);
        if (!emoji) return R::failure(emoji.error());
        auto it = std::find_if(message->reactions.begin(), message->reactions.end(),
            [&](const ChannelReaction& r) { return r.emoji == emoji.value(); });
        if (action.kind == ChannelActionKind::ReactAdd) {
            if (it == message->reactions.end()) {
                if (message->reactions.size() >= kMaxReactionsPerMessage)
                    return R::failure(hub_error(ErrorCode::CapacityExceeded, "20 réactions différentes au plus"));
                message->reactions.push_back(ChannelReaction{emoji.value(), {}});
                it = message->reactions.end() - 1;
            }
            if (std::find(it->users.begin(), it->users.end(), actor.id) == it->users.end()) {
                if (it->users.size() >= kMaxReactorsPerReaction)
                    return R::failure(hub_error(ErrorCode::CapacityExceeded, "réaction saturée"));
                it->users.push_back(actor.id);
            }
        } else if (it != message->reactions.end()) {
            it->users.erase(std::remove(it->users.begin(), it->users.end(), actor.id), it->users.end());
            if (it->users.empty()) message->reactions.erase(it);
        }
        break;
    }
    case ChannelActionKind::Edit: {
        if (message->sender != actor.id) return R::failure(hub_error(ErrorCode::PermissionDenied, "seul l'auteur modifie son message"));
        if (message->deleted) return R::failure(hub_error(ErrorCode::InvalidState, "message supprimé"));
        auto body = sanitize_chat_body(action.text);
        if (!body) return R::failure(body.error());
        message->body = std::move(body).value();
        message->edited_ms = now_ms;
        message->mentions = resolve_mentions(message->body, roster, message->mentions_everyone);
        if (!actor.host) message->mentions_everyone = false;
        break;
    }
    case ChannelActionKind::Delete:
        if (message->sender != actor.id && !actor.host)
            return R::failure(hub_error(ErrorCode::PermissionDenied, "seul l'auteur ou l'hôte supprime un message"));
        message->deleted = true;
        message->body.clear();
        message->reactions.clear();
        message->mentions.clear();
        message->mentions_everyone = false;
        message->pinned = false;
        break;
    case ChannelActionKind::Pin:
    case ChannelActionKind::Unpin: {
        if (!actor.host) return R::failure(hub_error(ErrorCode::PermissionDenied, "seul l'hôte épingle"));
        if (message->deleted) return R::failure(hub_error(ErrorCode::InvalidState, "message supprimé"));
        if (action.kind == ChannelActionKind::Pin && !message->pinned) {
            std::size_t pinned = 0;
            for (const auto& m : history_[message->channel]) pinned += m.pinned ? 1 : 0;
            if (pinned >= kMaxPinnedPerChannel) return R::failure(hub_error(ErrorCode::CapacityExceeded, "50 messages épinglés au plus"));
        }
        message->pinned = action.kind == ChannelActionKind::Pin;
        break;
    }
    default:
        return R::failure(hub_error(ErrorCode::InvalidArgument, "action inconnue"));
    }
    dirty_ = true;
    return R::success(*message);
}

void note_typing(std::vector<TypingEntry>& entries, const TypingNotice& notice, std::uint64_t now_ms) {
    for (auto& e : entries)
        if (e.participant == notice.participant && e.channel == notice.channel) {
            e.name = notice.name;
            e.expires_ms = now_ms + kTypingDisplayMs;
            return;
        }
    if (entries.size() >= 64) entries.erase(entries.begin());
    entries.push_back(TypingEntry{notice.channel, notice.participant, notice.name, now_ms + kTypingDisplayMs});
}

bool prune_typing(std::vector<TypingEntry>& entries, std::uint64_t now_ms) {
    const auto before = entries.size();
    entries.erase(std::remove_if(entries.begin(), entries.end(), [&](const TypingEntry& e) { return e.expires_ms <= now_ms; }), entries.end());
    return entries.size() != before;
}

void clear_typing(std::vector<TypingEntry>& entries, ParticipantId who, std::uint32_t channel) {
    entries.erase(std::remove_if(entries.begin(), entries.end(),
        [&](const TypingEntry& e) { return e.participant == who && e.channel == channel; }), entries.end());
}

bool ChatHub::typing_allowed(ParticipantId who, std::uint64_t now_ms) {
    auto& last = typing_last_[who];
    if (last != 0 && now_ms >= last && now_ms - last < kTypingIntervalMs) return false;
    last = now_ms;
    return true;
}

std::vector<ChannelMessage> ChatHub::history(std::uint32_t channel, std::size_t max_messages) const {
    std::vector<ChannelMessage> out;
    const auto it = history_.find(channel);
    if (it == history_.end()) return out;
    const auto& log = it->second;
    const std::size_t skip = log.size() > max_messages ? log.size() - max_messages : 0;
    out.assign(log.begin() + static_cast<std::ptrdiff_t>(skip), log.end());
    return out;
}

std::vector<ChannelMessage> ChatHub::recent(std::size_t per_channel) const {
    std::vector<ChannelMessage> out;
    for (const auto& c : channels_) {
        auto part = history(c.id, per_channel);
        out.insert(out.end(), std::make_move_iterator(part.begin()), std::make_move_iterator(part.end()));
    }
    std::sort(out.begin(), out.end(), [](const ChannelMessage& a, const ChannelMessage& b) { return a.id < b.id; });
    return out;
}

std::size_t ChatHub::message_count() const {
    std::size_t n = 0;
    for (const auto& [id, log] : history_) { (void)id; n += log.size(); }
    return n;
}

void ChatHub::clear() {
    if (!history_.empty()) dirty_ = true;
    history_.clear();
    post_rates_.clear();
    action_rates_.clear();
    typing_last_.clear();
}

// ---------------------------------------------------------------------------
// Historique persistant
// ---------------------------------------------------------------------------
namespace {
// Chemin UTF-8 (noms d'utilisateur accentués sous Windows) sans u8path déprécié.
std::filesystem::path utf8_path(const std::string& text) {
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}
constexpr std::uint8_t kHistoryMagic[4] = {'L', 'D', 'H', '1'};
constexpr std::uint32_t kHistoryVersion = 1;
constexpr std::size_t kMaxHistoryFileBytes = 64u * 1024u * 1024u;
} // namespace

std::vector<std::uint8_t> ChatHub::serialize() const {
    PayloadWriter w;
    for (const auto b : kHistoryMagic) w.u8(b);
    w.u32(kHistoryVersion);
    w.u32(next_channel_);
    w.u64(next_message_);
    w.blob(encode(ChannelList{channels_}));
    std::uint32_t count = 0;
    for (const auto& [id, log] : history_) { (void)id; count += static_cast<std::uint32_t>(log.size()); }
    w.u32(count);
    for (const auto& [id, log] : history_) {
        (void)id;
        for (const auto& m : log) w.blob(encode(m));
    }
    return w.take();
}

Result<void> ChatHub::restore(std::span<const std::uint8_t> bytes) {
    const auto bad = [](const char* what) { return Result<void>::failure(Error{ErrorCode::ProtocolViolation, what, "historique"}); };
    if (bytes.size() > kMaxHistoryFileBytes) return bad("fichier d'historique trop volumineux");
    PayloadReader r(bytes);
    for (const auto b : kHistoryMagic) {
        auto v = r.u8();
        if (!v || v.value() != b) return bad("fichier d'historique non reconnu");
    }
    auto version = r.u32(); auto next_channel = r.u32(); auto next_message = r.u64();
    if (!version || !next_channel || !next_message) return bad("en-tête d'historique tronqué");
    if (version.value() != kHistoryVersion) {
        return Result<void>::failure(Error{ErrorCode::UnsupportedVersion, "version d'historique inconnue", "historique"});
    }
    auto list_bytes = r.blob(8192);
    if (!list_bytes) return bad("liste des salons tronquée");
    auto list = decode_channel_list(list_bytes.value());
    if (!list) return Result<void>::failure(list.error());
    bool general = false;
    for (const auto& ch : list.value().channels) {
        general = general || ch.id == kGeneralChannel;
        if (ch.id >= next_channel.value()) return bad("identifiant de salon incohérent");
    }
    if (!general) return bad("#général absent de l'historique");
    auto count = r.u32();
    if (!count) return bad("nombre de messages tronqué");
    if (count.value() > kMaxChannels * kMaxChannelHistory) return bad("trop de messages dans l'historique");
    std::map<std::uint32_t, std::deque<ChannelMessage>> history;
    for (std::uint32_t i = 0; i < count.value(); ++i) {
        auto blob = r.blob(32768);
        if (!blob) return bad("message tronqué");
        auto m = decode_channel_message(blob.value());
        if (!m) return Result<void>::failure(m.error());
        if (m.value().id >= next_message.value()) return bad("identifiant de message incohérent");
        const bool known = std::any_of(list.value().channels.begin(), list.value().channels.end(),
            [&](const ChannelInfo& c) { return c.id == m.value().channel; });
        if (!known) continue; // salon retiré : message ignoré
        auto& log = history[m.value().channel];
        if (!log.empty() && log.back().id >= m.value().id) return bad("ordre des messages incohérent");
        log.push_back(std::move(m).value());
        while (log.size() > kMaxChannelHistory) log.pop_front();
    }
    if (auto end = r.require_end(); !end) return end;
    // Tout est valide : bascule d'un bloc (jamais d'état à moitié restauré).
    channels_ = std::move(list.value().channels);
    history_ = std::move(history);
    next_channel_ = next_channel.value();
    next_message_ = next_message.value();
    post_rates_.clear();
    action_rates_.clear();
    typing_last_.clear();
    dirty_ = false;
    return Result<void>::success();
}

Result<void> save_history_file(const std::string& path, const ChatHub& hub) {
    namespace fs = std::filesystem;
    const auto fail = [&](const std::string& what) {
        return Result<void>::failure(Error{ErrorCode::IoError, what + " : " + path, "historique"});
    };
    std::error_code ec;
    const fs::path target = utf8_path(path);
    if (target.has_parent_path()) fs::create_directories(target.parent_path(), ec);
    if (ec) return fail("dossier d'historique impossible à créer");
    const auto bytes = hub.serialize();
    fs::path temp = target;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) return fail("écriture de l'historique impossible");
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!out) return fail("écriture de l'historique incomplète");
    }
    fs::rename(temp, target, ec); // atomique sur le même volume, remplace l'ancien
    if (ec) {
        fs::remove(temp, ec);
        return fail("remplacement de l'historique impossible");
    }
    return Result<void>::success();
}

Result<void> load_history_file(const std::string& path, ChatHub& hub) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path target = utf8_path(path);
    if (!fs::exists(target, ec)) return Result<void>::failure(Error{ErrorCode::NotFound, "aucun historique", "historique"});
    const auto size = fs::file_size(target, ec);
    if (ec || size > kMaxHistoryFileBytes)
        return Result<void>::failure(Error{ErrorCode::TooLarge, "fichier d'historique illisible ou trop volumineux", "historique"});
    std::ifstream in(target, std::ios::binary);
    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return hub.restore(bytes);
}

Result<void> erase_history_file(const std::string& path) {
    std::error_code ec;
    std::filesystem::remove(utf8_path(path), ec);
    if (ec) return Result<void>::failure(Error{ErrorCode::IoError, "suppression de l'historique impossible", "historique"});
    return Result<void>::success();
}

// ---------------------------------------------------------------------------
// Fil
// ---------------------------------------------------------------------------
namespace {
template <typename T> Result<T> truncated() { return Result<T>::failure(Error{ErrorCode::ProtocolViolation, "message de salon tronqué", "wire"}); }
template <typename T> Result<T> invalid(const char* what) { return Result<T>::failure(Error{ErrorCode::InvalidArgument, what, "wire"}); }
} // namespace

std::vector<std::uint8_t> encode(const ChannelList& list) {
    PayloadWriter w;
    w.u32(static_cast<std::uint32_t>(list.channels.size()));
    for (const auto& c : list.channels) {
        w.u32(c.id);
        w.text(c.name);
        w.text(c.topic);
        w.u8(static_cast<std::uint8_t>(c.kind));
        w.boolean(c.host_only);
    }
    return w.take();
}

Result<ChannelList> decode_channel_list(std::span<const std::uint8_t> data) {
    PayloadReader r(data);
    auto count = r.u32();
    if (!count) return truncated<ChannelList>();
    if (count.value() > kMaxChannels) return invalid<ChannelList>("trop de salons");
    ChannelList list;
    for (std::uint32_t i = 0; i < count.value(); ++i) {
        auto id = r.u32();
        auto name = r.text(kMaxChannelNameBytes);
        auto topic = r.text(kMaxChannelTopicBytes);
        auto kind = r.u8();
        auto host_only = r.boolean();
        if (!id || !name || !topic || !kind || !host_only) return truncated<ChannelList>();
        if (id.value() == 0 || kind.value() > 1 || name.value().empty() || !sanitize_name(name.value(), kMaxChannelNameBytes))
            return invalid<ChannelList>("salon invalide");
        if (!topic.value().empty() && !sanitize_name(topic.value(), kMaxChannelTopicBytes)) return invalid<ChannelList>("sujet invalide");
        list.channels.push_back(ChannelInfo{id.value(), std::move(name).value(), std::move(topic).value(),
            static_cast<ChannelKind>(kind.value()), host_only.value()});
    }
    if (auto end = r.require_end(); !end) return Result<ChannelList>::failure(end.error());
    return Result<ChannelList>::success(std::move(list));
}

std::vector<std::uint8_t> encode(const ChannelMessage& m) {
    PayloadWriter w;
    w.u64(m.id);
    w.u32(m.channel);
    w.u64(m.sender.value);
    w.text(m.sender_name);
    w.u64(m.sent_ms);
    w.u64(m.reply_to);
    w.u64(m.edited_ms);
    std::uint8_t flags = 0;
    if (m.deleted) flags |= 1;
    if (m.pinned) flags |= 2;
    if (m.mentions_everyone) flags |= 4;
    w.u8(flags);
    w.text(m.body);
    w.u8(static_cast<std::uint8_t>(std::min(m.mentions.size(), kMaxMentions)));
    for (std::size_t i = 0; i < m.mentions.size() && i < kMaxMentions; ++i) w.u64(m.mentions[i].value);
    w.u8(static_cast<std::uint8_t>(std::min(m.reactions.size(), kMaxReactionsPerMessage)));
    for (std::size_t i = 0; i < m.reactions.size() && i < kMaxReactionsPerMessage; ++i) {
        const auto& reaction = m.reactions[i];
        w.text(reaction.emoji);
        const auto n = std::min(reaction.users.size(), kMaxReactorsPerReaction);
        w.u8(static_cast<std::uint8_t>(n));
        for (std::size_t k = 0; k < n; ++k) w.u64(reaction.users[k].value);
    }
    return w.take();
}

Result<ChannelMessage> decode_channel_message(std::span<const std::uint8_t> data) {
    using R = Result<ChannelMessage>;
    PayloadReader r(data);
    ChannelMessage m;
    auto id = r.u64(); auto channel = r.u32(); auto sender = r.u64(); auto name = r.text(kMaxNameBytes);
    auto sent = r.u64(); auto reply = r.u64(); auto edited = r.u64(); auto flags = r.u8();
    auto body = r.text(kMaxChatBytes);
    if (!id || !channel || !sender || !name || !sent || !reply || !edited || !flags || !body) return truncated<ChannelMessage>();
    if (id.value() == 0 || channel.value() == 0 || (flags.value() & ~7u) != 0) return invalid<ChannelMessage>("message de salon invalide");
    m.id = id.value(); m.channel = channel.value(); m.sender = ParticipantId{sender.value()};
    m.sender_name = std::move(name).value(); m.sent_ms = sent.value(); m.reply_to = reply.value();
    m.edited_ms = edited.value();
    m.deleted = flags.value() & 1; m.pinned = flags.value() & 2; m.mentions_everyone = flags.value() & 4;
    m.body = std::move(body).value();
    if (m.deleted ? !m.body.empty() : (m.body.empty() || !sanitize_chat_body(m.body))) return invalid<ChannelMessage>("corps de message invalide");
    if (!m.sender_name.empty() && !sanitize_name(m.sender_name, kMaxNameBytes)) return invalid<ChannelMessage>("auteur invalide");
    auto mention_count = r.u8();
    if (!mention_count) return truncated<ChannelMessage>();
    if (mention_count.value() > kMaxMentions) return invalid<ChannelMessage>("trop de mentions");
    for (unsigned i = 0; i < mention_count.value(); ++i) {
        auto who = r.u64();
        if (!who) return truncated<ChannelMessage>();
        m.mentions.push_back(ParticipantId{who.value()});
    }
    auto reaction_count = r.u8();
    if (!reaction_count) return truncated<ChannelMessage>();
    if (reaction_count.value() > kMaxReactionsPerMessage) return invalid<ChannelMessage>("trop de réactions");
    for (unsigned i = 0; i < reaction_count.value(); ++i) {
        auto emoji = r.text(kMaxEmojiBytes);
        auto users = r.u8();
        if (!emoji || !users) return truncated<ChannelMessage>();
        if (!sanitize_emoji(emoji.value()) || users.value() == 0 || users.value() > kMaxReactorsPerReaction)
            return invalid<ChannelMessage>("réaction invalide");
        ChannelReaction reaction{std::move(emoji).value(), {}};
        for (unsigned k = 0; k < users.value(); ++k) {
            auto who = r.u64();
            if (!who) return truncated<ChannelMessage>();
            reaction.users.push_back(ParticipantId{who.value()});
        }
        m.reactions.push_back(std::move(reaction));
    }
    if (auto end = r.require_end(); !end) return R::failure(end.error());
    return R::success(std::move(m));
}

std::vector<std::uint8_t> encode(const ChannelPost& p) {
    PayloadWriter w;
    w.u32(p.channel);
    w.u64(p.reply_to);
    w.text(p.body);
    return w.take();
}

Result<ChannelPost> decode_channel_post(std::span<const std::uint8_t> data) {
    PayloadReader r(data);
    auto channel = r.u32(); auto reply = r.u64(); auto body = r.text(kMaxChatBytes);
    if (!channel || !reply || !body) return truncated<ChannelPost>();
    if (auto end = r.require_end(); !end) return Result<ChannelPost>::failure(end.error());
    if (channel.value() == 0) return invalid<ChannelPost>("salon nul");
    return Result<ChannelPost>::success(ChannelPost{channel.value(), reply.value(), std::move(body).value()});
}

std::vector<std::uint8_t> encode(const ChannelAction& a) {
    PayloadWriter w;
    w.u8(static_cast<std::uint8_t>(a.kind));
    w.u64(a.message_id);
    w.text(a.text);
    return w.take();
}

Result<ChannelAction> decode_channel_action(std::span<const std::uint8_t> data) {
    PayloadReader r(data);
    auto kind = r.u8(); auto id = r.u64(); auto text = r.text(kMaxChatBytes);
    if (!kind || !id || !text) return truncated<ChannelAction>();
    if (auto end = r.require_end(); !end) return Result<ChannelAction>::failure(end.error());
    if (kind.value() < 1 || kind.value() > 6 || id.value() == 0) return invalid<ChannelAction>("action de salon invalide");
    return Result<ChannelAction>::success(ChannelAction{static_cast<ChannelActionKind>(kind.value()), id.value(), std::move(text).value()});
}

std::vector<std::uint8_t> encode(const TypingNotice& t) {
    PayloadWriter w;
    w.u32(t.channel);
    w.u64(t.participant.value);
    w.text(t.name);
    return w.take();
}

Result<TypingNotice> decode_typing(std::span<const std::uint8_t> data) {
    PayloadReader r(data);
    auto channel = r.u32(); auto who = r.u64(); auto name = r.text(kMaxNameBytes);
    if (!channel || !who || !name) return truncated<TypingNotice>();
    if (auto end = r.require_end(); !end) return Result<TypingNotice>::failure(end.error());
    if (channel.value() == 0 || (!name.value().empty() && !sanitize_name(name.value(), kMaxNameBytes)))
        return invalid<TypingNotice>("notification de saisie invalide");
    return Result<TypingNotice>::success(TypingNotice{channel.value(), ParticipantId{who.value()}, std::move(name).value()});
}

} // namespace plpt::net
