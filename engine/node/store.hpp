#pragma once
// DEVSKY — engine/node/store.hpp — la messagerie elle-même, sans réseau.
//
// Tout changement est un ÉVÉNEMENT : validé, écrit dans le journal, puis appliqué.
// Au démarrage, relire le journal reconstruit l'état. Une coupure de courant ne
// peut perdre que la ligne en cours d'écriture, jamais abîmer les précédentes.
//
// `rev` augmente à chaque changement visible : un téléphone qui revient après
// une coupure demande « tout depuis rev N » et ne télécharge que la différence.
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

#include "../core/result.hpp"
#include "json.hpp"
#include "vault.hpp"

namespace plpt::node {

using UserId = std::uint64_t;
using ConversationId = std::uint64_t;
using MessageId = std::uint64_t;

inline constexpr std::size_t kMaxTextBytes = 8000;
inline constexpr std::size_t kMaxUsers = 500;
inline constexpr std::size_t kMaxMembers = 256;
inline constexpr std::uint64_t kMaxFileBytes = std::uint64_t{4} << 30; // 4 Gio par pièce jointe.

inline constexpr std::size_t kMaxAboutBytes = 400;
inline constexpr std::size_t kMaxPollText = 800;       // question ou choix, en octets.
inline constexpr std::size_t kMaxPollOptions = 10;
inline constexpr std::size_t kMaxStatusBytes = 1500;
inline constexpr std::size_t kMaxStatuses = 30;       // par personne, en même temps.
inline constexpr std::uint64_t kMaxStatusPhoto = std::uint64_t{4} << 20;
inline constexpr std::int64_t kStatusMs = 24LL * 3600 * 1000;
inline constexpr std::size_t kMaxPhotoBytes = 40000; // une photo de profil arrive dans un seul message.
inline constexpr std::size_t kMaxPins = 20;           // messages épinglés par conversation.
inline constexpr std::size_t kMaxSaved = 1000;        // messages enregistrés par personne.
inline constexpr std::int64_t kMinTtlMs = 5000, kMaxTtlMs = 31LL * 24 * 3600 * 1000; // messages éphémères.

struct Device {              // un appareil connecté au compte.
    std::string name;        // « Chrome sur Android », déduit du navigateur.
    std::int64_t added = 0, seen = 0;
};

struct User {
    UserId id = 0;
    std::string name;
    int color = 0;
    bool owner = false;      // installe le nœud, invite, partage ses applications.
    bool removed = false;
    bool hidden = false;     // ne montre pas sa présence, et ne voit pas celle des autres.
    std::string about;
    std::uint64_t photo = 0; // pièce jointe sans conversation.
    std::map<std::string, Device> tokens;  // SHA-256 hexadécimal du jeton -> appareil.
    std::set<UserId> blocked;
    std::set<MessageId> saved; // « Messages enregistrés » : visibles de cette personne seule.
    std::uint64_t rev = 0;
};

struct Membership {
    bool admin = false; MessageId from = 0; MessageId read = 0; bool muted = false;
    bool pinned = false, archived = false; // rangement personnel de la liste.
    std::string key, device;               // conversation secrète : clé publique et appareil de ce membre.
};

struct Conversation {
    ConversationId id = 0;
    bool group = false;
    std::string title;       // vide pour une discussion à deux.
    std::map<UserId, Membership> members;
    bool secret = false;     // chiffrée de bout en bout entre deux appareils : le nœud ne lit rien.
    bool locked = false;     // groupe d'annonces : seuls les administrateurs écrivent.
    std::string about;       // description du groupe.
    std::int64_t ttl = 0;    // messages éphémères : durée de vie en millisecondes, 0 = jamais.
    std::vector<MessageId> pins;
    std::uint64_t rev = 0;
    std::vector<MessageId> messages;
};

struct Message {
    MessageId id = 0;
    ConversationId conversation = 0;
    UserId sender = 0;       // 0 = information du système.
    std::string client_id;   // choisi par l'appareil : un renvoi ne crée pas de doublon.
    std::string kind;        // text, code, file, poll, share, feedback, call, info
    std::string text;
    MessageId reply = 0;
    std::uint64_t file = 0;
    Json meta;
    std::int64_t at = 0, edited = 0;
    bool deleted = false;
    std::map<std::string, std::set<UserId>> reactions;
    std::map<UserId, std::uint32_t> votes; // sondage : un bit par choix coché.
    std::int64_t ttl = 0;                      // effacé à at + ttl.
    std::uint64_t rev = 0;
};

struct Attachment {
    std::uint64_t id = 0;
    std::string name, mime;
    std::uint64_t size = 0;
    UserId owner = 0;
    ConversationId conversation = 0;
    bool complete = false;
    std::uint64_t base = 0;  // fichier transféré : mêmes octets que la pièce `base`, sans copie.
};

// Un statut : un texte ou une photo, visible 24 heures. Son public est fixé à l'envoi.
struct Status {
    struct View { std::int64_t at = 0; std::uint64_t rev = 0; bool quiet = false; };
    std::uint64_t id = 0;
    UserId user = 0;
    std::string client_id, text;
    int color = 0;
    std::uint64_t file = 0;
    std::int64_t at = 0;
    std::set<UserId> except;       // personnes à qui l'auteur ne le montre pas.
    std::map<UserId, View> views;
    bool deleted = false;
    std::uint64_t rev = 0;
};

class Store {
public:
    // `clock` : millisecondes depuis 1970, injectable pour les tests.
    explicit Store(std::function<std::int64_t()> clock);
    ~Store();
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;

    // Dossier vide = mémoire seule (tests).
    Result<void> open(const std::filesystem::path& folder);
    std::size_t skipped_lines() const { return skipped_; }
    const std::filesystem::path& folder() const { return folder_; }

    // --- comptes ---
    Result<UserId> add_user(std::string_view name, bool owner);
    Result<std::string> issue_token(UserId user, std::string_view device = {}); // rendu une seule fois, jamais stocké en clair.
    UserId user_of_token(std::string_view token) const;
    Result<void> revoke_token(std::string_view token);
    static std::string device_key(std::string_view token);          // empreinte complète, usage interne.
    bool device_known(UserId user, const std::string& key) const;
    void touch_device(UserId user, const std::string& key, std::string_view name);
    Json devices(UserId user, const std::string& current) const;    // identifiants raccourcis.
    Result<void> revoke_device(UserId user, std::string_view short_id);
    Result<void> revoke_others(UserId user, const std::string& current);
    Result<void> remove_user(UserId actor, UserId target);
    Result<void> rename_user(UserId user, std::string_view name, int color);
    Result<void> set_about(UserId user, std::string_view about);
    Result<void> set_photo(UserId user, std::span<const std::uint8_t> image); // vide = la retirer.
    Result<void> set_hidden(UserId user, bool hidden);
    Result<void> set_muted(UserId user, ConversationId id, bool muted);
    Result<void> set_blocked(UserId user, UserId other, bool blocked);
    Result<void> place(UserId user, ConversationId id, bool pinned, bool archived); // épingler, archiver.
    Result<void> save(UserId user, MessageId id, bool on);
    Json saved(UserId user) const;
    const User* user(UserId id) const;
    UserId owner() const;

    // --- conversations ---
    Result<ConversationId> direct(UserId a, UserId b);
    Result<ConversationId> create_group(UserId creator, std::string_view title, const std::vector<UserId>& members);
    Result<void> rename_group(UserId actor, ConversationId id, std::string_view title);
    Result<void> set_member(UserId actor, ConversationId id, UserId member, bool present, bool admin);
    // Groupe : description, annonces, éphémères. À deux : éphémères seulement.
    Result<void> configure(UserId actor, ConversationId id, const Json& settings);
    // Conversation secrète : ouverte par un appareil, acceptée par un appareil de l'autre.
    Result<ConversationId> open_secret(UserId a, UserId b, std::string_view device, std::string_view key);
    Result<void> accept_secret(UserId user, ConversationId id, std::string_view device, std::string_view key);
    bool member(ConversationId id, UserId user) const;
    const Conversation* conversation(ConversationId id) const;

    // --- messages ---
    struct Draft { ConversationId conversation = 0; std::string client_id, kind, text; MessageId reply = 0; std::uint64_t file = 0; Json meta; std::string device; UserId forwarded = 0; };
    Result<MessageId> post(UserId sender, Draft draft);
    // Messages fabriqués par le nœud lui-même (partage, appel, information).
    Result<MessageId> post_system(UserId sender, ConversationId conversation, std::string_view kind, std::string_view text, Json meta);
    Result<void> set_meta(MessageId id, Json meta);
    Result<void> edit(UserId actor, MessageId id, std::string_view text, std::string_view device = {});
    Result<void> erase(UserId actor, MessageId id);
    Result<void> react(UserId actor, MessageId id, std::string_view emoji, bool on);
    Result<void> vote(UserId actor, MessageId id, std::int64_t option, bool on);
    Result<void> close_poll(UserId actor, MessageId id);
    Result<void> mark_read(UserId user, ConversationId conversation, MessageId upto);
    Result<void> pin(UserId actor, MessageId id, bool on);
    Result<MessageId> forward(UserId actor, MessageId id, ConversationId to, std::string_view client_id);
    // Messages éphémères échus : effacés pour tout le monde. Rend leur nombre.
    std::size_t expire_messages();
    std::int64_t next_expiry() const { return timers_.empty() ? 0 : timers_.begin()->first; }
    const Message* message(MessageId id) const;
    // Au démarrage : messages d'un type dont les métadonnées portent « on ».
    std::vector<MessageId> live(std::string_view kind) const;
    bool can_see(UserId user, const Message& message) const;

    // --- statuts ---
    struct StatusDraft { std::string client_id, text; int color = 0; std::uint64_t file = 0; std::vector<UserId> except; };
    Result<std::uint64_t> post_status(UserId user, StatusDraft draft);
    Result<void> erase_status(UserId user, std::uint64_t id);
    Result<void> view_status(UserId user, std::uint64_t id);
    Json statuses(UserId viewer, std::uint64_t since = 0) const; // ce qui est visible et a changé.
    std::size_t expire();                                         // oublie les statuts finis et leurs photos.

    // --- pièces jointes ---
    Result<std::uint64_t> declare_file(UserId owner, ConversationId conversation, std::string_view name, std::string_view mime, std::uint64_t size);
    Result<void> complete_file(UserId owner, std::uint64_t id);
    const Attachment* file(std::uint64_t id) const;
    std::filesystem::path file_path(std::uint64_t id) const;
    // Clé de chiffrement des octets de ce fichier sur le disque ; vide = en clair (ancien fichier).
    std::optional<FileKey> file_key(std::uint64_t id) const;
    std::string_view protection() const { return vault_.protection(); }
    bool can_read_file(UserId user, const Attachment& file) const;
    // « Données et stockage » : ce que cette personne peut voir, rien de plus.
    Json files(UserId user, std::string_view kind, bool mine, MessageId before, std::size_t count) const;
    Json usage(UserId user) const;
    struct Disk { std::uint64_t journal = 0, files = 0, free = 0; };
    Disk disk() const;
    // Efface les envois abandonnés depuis un jour. Ne touche à aucun fichier encore lisible.
    std::uint64_t clean();

    // --- sauvegarde ---
    // Le journal est en ajout seul : ses `journal` premiers octets ne changeront plus.
    struct Snapshot { std::uint64_t journal = 0; std::map<std::uint64_t, std::uint64_t> files; Vault vault; }; // fichier -> taille ; clé à copier.
    Snapshot snapshot() const;
    struct Summary { std::string owner; std::size_t people = 0, messages = 0, missing = 0; std::int64_t last = 0; };
    static Result<Summary> inspect(const std::filesystem::path& folder); // lecture seule.

    // --- lecture ---
    std::uint64_t rev() const { return rev_; }
    // Tout ce que `user` peut voir et qui a changé depuis `since` (0 = premier accès).
    // `ids` liste toujours les conversations encore accessibles : celles qu'on a
    // quittées disparaissent de l'appareil sans message particulier.
    Json sync(UserId user, std::uint64_t since) const;
    Json history(UserId user, ConversationId conversation, MessageId before, std::size_t count) const;
    Json search(UserId user, ConversationId conversation, std::string_view query, std::size_t count) const;
    Json to_json(const Message& message) const;
    Json to_json(const Conversation& conversation, UserId viewer) const;
    static Json to_json(const User& user);

private:
    Result<void> commit(const Json& event, bool durable = true);
    bool apply(const Json& event);
    // Lecture du journal : ce qui a été vu, pour chiffrer un ancien journal en clair.
    struct Replay { std::size_t clear = 0, locked = 0; bool keep = false; std::vector<std::string> kept; };
    std::uint64_t replay(const std::filesystem::path& journal, Replay* seen = nullptr); // rend la longueur utile.
    std::set<std::uint64_t> used_files() const;
    bool can_see_status(UserId viewer, const Status& status) const;
    Result<void> check_post(UserId sender, const Draft& draft) const;
    Result<void> check_secret(UserId sender, const Conversation& c, std::string_view device) const;
    std::uint64_t physical(std::uint64_t id) const;
    void release(std::uint64_t file);  // efface les octets si plus aucun message ne les porte.
    Result<void> encrypt_old_files();
    std::function<std::int64_t()> clock_;
    std::filesystem::path folder_;
    struct Journal;
    std::unique_ptr<Journal> journal_;
    std::size_t skipped_ = 0;
    std::uint64_t rev_ = 0;
    std::uint64_t next_ = 1;       // un seul compteur pour toutes les identités.
    std::map<UserId, User> users_;
    std::map<std::string, UserId, std::less<>> tokens_;
    std::map<ConversationId, Conversation> conversations_;
    std::map<std::pair<UserId, UserId>, ConversationId> directs_;
    std::map<MessageId, Message> messages_;
    std::map<std::uint64_t, MessageId> by_rev_; // dernier changement -> message : une reprise ne relit pas tout.
    std::map<std::pair<UserId, std::string>, MessageId> client_ids_;
    std::map<std::uint64_t, Attachment> files_;
    std::map<std::uint64_t, Status> statuses_;
    std::set<std::pair<std::int64_t, MessageId>> timers_; // messages éphémères, par échéance.
    Vault vault_;
};

} // namespace plpt::node
