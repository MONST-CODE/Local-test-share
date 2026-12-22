#pragma once
// LDEVLINK237 — engine/net/chat_hub.hpp — messagerie de groupe entre développeurs
// (protocole 1.6), dans l'esprit d'un serveur Discord : des salons textuels
// (#général, #frontend, #backend, #bugs…), des réponses, des réactions emoji,
// des mentions @nom / @tous, l'édition et la suppression de ses messages,
// l'épinglage par l'hôte et l'indicateur « en train d'écrire ».
//
// Règles :
//   - l'hôte est l'AUTORITÉ : identifiants, horodatage, permissions, mentions
//     et état des réactions sont calculés ici, jamais crus du pair ;
//   - tout est borné (salons, historique, réactions, mentions, débit) : un
//     invité bavard ou malveillant ne fait croître ni la mémoire ni le trafic ;
//   - la logique ne touche aucun socket : elle est testée telle quelle et le
//     plan de contrôle (HostServer) ne fait que l'appeler et diffuser.
//   - rétention en mémoire, le temps de la session (ADR-019) : rien sur disque.
#include <cstdint>
#include <deque>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../core/result.hpp"
#include "../core/types.hpp"

namespace plpt::net {

inline constexpr std::size_t kMaxChannels = 32;
inline constexpr std::size_t kMaxChannelNameBytes = 32;
inline constexpr std::size_t kMaxChannelTopicBytes = 160;
inline constexpr std::size_t kMaxChannelHistory = 300;
inline constexpr std::size_t kMaxEmojiBytes = 32;
inline constexpr std::size_t kMaxReactionsPerMessage = 20;
inline constexpr std::size_t kMaxReactorsPerReaction = 64;
inline constexpr std::size_t kMaxMentions = 16;
inline constexpr std::size_t kMaxPinnedPerChannel = 50;
inline constexpr std::uint32_t kGeneralChannel = 1;

enum class ChannelKind : std::uint8_t { Text = 0, Announcements = 1 };

struct ChannelInfo {
    std::uint32_t id = 0;
    std::string name;          // normalisé : minuscules, chiffres, '-', '_' (≤ 32 octets)
    std::string topic;         // sujet affiché sous le titre du salon
    ChannelKind kind = ChannelKind::Text;
    bool host_only = false;    // seul l'hôte publie (annonces) ; tous réagissent
};

struct ChannelReaction {
    std::string emoji;                 // grappe UTF-8 courte, sans espace
    std::vector<ParticipantId> users;  // ordre d'arrivée, sans doublon
};

struct ChannelMessage {
    std::uint64_t id = 0;              // croissant, attribué par l'hôte
    std::uint32_t channel = 0;
    ParticipantId sender{};
    std::string sender_name;
    std::string body;
    std::uint64_t sent_ms = 0;         // horloge murale de l'hôte
    std::uint64_t reply_to = 0;        // 0 = pas une réponse
    std::uint64_t edited_ms = 0;       // 0 = jamais modifié
    bool deleted = false;              // corps effacé, place conservée (fil lisible)
    bool pinned = false;
    bool mentions_everyone = false;    // @tous / @everyone
    std::vector<ParticipantId> mentions;
    std::vector<ChannelReaction> reactions;
};

// Invité -> hôte : nouveau message dans un salon.
struct ChannelPost {
    std::uint32_t channel = 0;
    std::uint64_t reply_to = 0;
    std::string body;
};

enum class ChannelActionKind : std::uint8_t {
    ReactAdd = 1, ReactRemove = 2, Edit = 3, Delete = 4, Pin = 5, Unpin = 6
};

// Invité -> hôte : action sur un message existant.
struct ChannelAction {
    ChannelActionKind kind = ChannelActionKind::ReactAdd;
    std::uint64_t message_id = 0;
    std::string text;                  // emoji (réactions) ou nouveau corps (édition)
};

// « X est en train d'écrire… » : éphémère, jamais historisé.
// Invité -> hôte : seul `channel` compte ; hôte -> invités : tout est rempli.
struct TypingNotice {
    std::uint32_t channel = 0;
    ParticipantId participant{};
    std::string name;
};

// État « en train d'écrire » tenu par chaque extrémité ; purgé à expiration.
inline constexpr std::uint64_t kTypingDisplayMs = 6000;
struct TypingEntry {
    std::uint32_t channel = 0;
    ParticipantId participant{};
    std::string name;
    std::uint64_t expires_ms = 0;      // horloge monotone de l'extrémité locale
};
// Met à jour (ou ajoute) l'entrée de `notice` ; borné à 64 entrées.
void note_typing(std::vector<TypingEntry>& entries, const TypingNotice& notice, std::uint64_t now_ms);
// Retire les entrées expirées ; vrai si quelque chose a changé.
bool prune_typing(std::vector<TypingEntry>& entries, std::uint64_t now_ms);
// Un message posté par `who` efface son indicateur dans ce salon.
void clear_typing(std::vector<TypingEntry>& entries, ParticipantId who, std::uint32_t channel);

struct ChannelList {
    std::vector<ChannelInfo> channels;
};

// Normalisation à la Discord : « Front End ! » -> « front-end ». Refus si vide.
Result<std::string> normalize_channel_name(std::string_view raw);
Result<std::string> sanitize_emoji(std::string_view raw);

class ChatHub {
public:
    struct Member {
        ParticipantId id{};
        std::string name;
        bool host = false;
    };

    // Salons par défaut d'une équipe de développement.
    explicit ChatHub(bool default_channels = true);

    const std::vector<ChannelInfo>& channels() const { return channels_; }
    const ChannelInfo* find_channel(std::uint32_t id) const;
    const ChannelMessage* find_message(std::uint64_t id) const;

    Result<ChannelInfo> create_channel(std::string_view name, std::string_view topic, bool host_only);
    Result<void> remove_channel(std::uint32_t id); // #général est permanent

    Result<ChannelMessage> post(const Member& author, const ChannelPost& post, std::uint64_t now_ms,
        std::span<const Member> roster);
    Result<ChannelMessage> apply(const Member& actor, const ChannelAction& action, std::uint64_t now_ms,
        std::span<const Member> roster);

    // Débit du « en train d'écrire » : au plus une notification par 2 s et par membre.
    bool typing_allowed(ParticipantId who, std::uint64_t now_ms);

    std::vector<ChannelMessage> history(std::uint32_t channel, std::size_t max_messages) const;
    // Les `per_channel` derniers messages de chaque salon, triés par identifiant.
    std::vector<ChannelMessage> recent(std::size_t per_channel) const;
    std::size_t message_count() const;
    void clear();

    // ---- Historique persistant (fichier local de l'hôte) ----
    // Format « LDH1 » versionné : liste des salons puis messages, chacun encodé
    // avec le codec du fil (mêmes bornes à la relecture qu'une trame réseau).
    // Les messages privés ne sont JAMAIS persistés.
    std::vector<std::uint8_t> serialize() const;
    // Remplace l'état par celui du fichier ; refus si le fichier est invalide
    // (l'état courant est alors conservé intact).
    Result<void> restore(std::span<const std::uint8_t> bytes);
    // Vrai si un message, un salon ou une réaction a changé depuis le dernier
    // `mark_saved()` : l'hôte n'écrit sur disque que dans ce cas.
    bool dirty() const { return dirty_; }
    void mark_saved() { dirty_ = false; }

private:
    struct Window { std::uint64_t start_ms = 0; unsigned count = 0; };
    bool rate_ok(std::map<ParticipantId, Window>& windows, ParticipantId who, std::uint64_t now_ms,
        unsigned limit, std::uint64_t window_ms);
    ChannelMessage* find_mutable(std::uint64_t id);

    std::vector<ChannelInfo> channels_;
    std::map<std::uint32_t, std::deque<ChannelMessage>> history_;
    std::map<ParticipantId, Window> post_rates_;
    std::map<ParticipantId, Window> action_rates_;
    std::map<ParticipantId, std::uint64_t> typing_last_;
    std::uint32_t next_channel_ = 1;
    std::uint64_t next_message_ = 1;
    bool dirty_ = false;
};

// Lecture et écriture atomique (fichier temporaire puis renommage) de
// l'historique. Écrire un historique vide supprime le fichier.
Result<void> save_history_file(const std::string& path, const ChatHub& hub);
Result<void> load_history_file(const std::string& path, ChatHub& hub);
Result<void> erase_history_file(const std::string& path);

// Mentions résolues contre la liste réelle des membres (insensible à la casse,
// plus long nom d'abord). « @tous », « @everyone » et « @here » visent tout le monde.
std::vector<ParticipantId> resolve_mentions(std::string_view body, std::span<const ChatHub::Member> roster,
    bool& everyone);

// ---- Fil (protocole 1.6) : bornes vérifiées AVANT allocation. ----
std::vector<std::uint8_t> encode(const ChannelList&);
std::vector<std::uint8_t> encode(const ChannelMessage&);
std::vector<std::uint8_t> encode(const ChannelPost&);
std::vector<std::uint8_t> encode(const ChannelAction&);
std::vector<std::uint8_t> encode(const TypingNotice&);
Result<ChannelList> decode_channel_list(std::span<const std::uint8_t>);
Result<ChannelMessage> decode_channel_message(std::span<const std::uint8_t>);
Result<ChannelPost> decode_channel_post(std::span<const std::uint8_t>);
Result<ChannelAction> decode_channel_action(std::span<const std::uint8_t>);
Result<TypingNotice> decode_typing(std::span<const std::uint8_t>);

} // namespace plpt::net
