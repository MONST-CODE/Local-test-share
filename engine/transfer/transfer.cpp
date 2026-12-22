// LDEVLINK237 — engine/transfer/transfer.cpp
#include "transfer.hpp"
#include "relay.hpp"

#include <algorithm>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <system_error>
#include <thread>

#include "../core/digest.hpp"
#include "../core/random.hpp"
#include "../core/secrets.hpp"
#include "../net/wire.hpp"
#include "random_file.hpp"
#include "safe_path.hpp"
#include "secure_pipe.hpp"

namespace plpt::transfer {
namespace fs = std::filesystem;
using namespace std::chrono_literals;
using net::PayloadReader;
using net::PayloadWriter;
namespace {

constexpr std::uint32_t kVersion = 1;
constexpr std::size_t kHash = 32;
constexpr std::size_t kIdBytes = 16;
constexpr std::size_t kMaxControlBytes = 16 * 1024 * 1024; // liste de 10 000 fichiers, carte des blocs.
constexpr const char* kWorkFolder = ".ldevlink237";

enum class Kind : std::uint8_t { Offer = 1, Join, Accept, Refuse, Block, StreamEnd, StreamAck, Commit, Done, Fail, Busy };

using Bytes = std::vector<std::uint8_t>;

template <typename T> Result<T> fail(ErrorCode code, std::string message) {
    return Result<T>::failure({code, std::move(message), "transfert"});
}
Result<void> ok() { return Result<void>::success(); }

net::TransportCredentials credentials(const std::string& code) { return {"ldevlink237-transfer-v1", code}; }

Result<void> send_message(SecurePipe& pipe, Kind kind, std::span<const std::uint8_t> payload = {}) {
    PayloadWriter head;
    head.u8(static_cast<std::uint8_t>(kind));
    head.u32(static_cast<std::uint32_t>(payload.size()));
    Bytes frame = head.take();
    frame.insert(frame.end(), payload.begin(), payload.end());
    return pipe.write(frame);
}

struct Message { Kind kind{}; Bytes payload; };

Result<Message> read_message(SecurePipe& pipe, std::size_t max_bytes) {
    std::array<std::uint8_t, 5> head{};
    if (auto got = pipe.read(head); !got) return Result<Message>::failure(got.error());
    PayloadReader reader(head);
    Message message;
    message.kind = static_cast<Kind>(reader.u8().value());
    const std::uint32_t size = reader.u32().value();
    if (size > max_bytes) return fail<Message>(ErrorCode::TooLarge, "message trop grand");
    message.payload.resize(size);
    if (auto got = pipe.read(message.payload); !got) return Result<Message>::failure(got.error());
    return Result<Message>::success(std::move(message));
}

Error error_from(const Message& message) {
    PayloadReader reader(message.payload);
    auto text = reader.text(400);
    // Fail et Busy sont passagers : l'expéditeur réessaie. Refuse est définitif.
    return {message.kind == Kind::Refuse ? ErrorCode::PermissionDenied : ErrorCode::IoError,
        text ? text.value() : "refus sans explication", "pair"};
}

void send_reason(SecurePipe& pipe, Kind kind, std::string_view text) {
    PayloadWriter writer;
    writer.text(text.substr(0, 400));
    (void)send_message(pipe, kind, writer.bytes()); // le pair est peut-être déjà parti.
}

// Correspondance bloc global -> (fichier, position). Calculée à l'identique des
// deux côtés à partir de l'offre : le fil ne transporte qu'un numéro de bloc.
struct Layout {
    std::uint32_t block_bytes = 0;
    std::vector<std::uint64_t> sizes;
    std::vector<std::uint32_t> first; // premier bloc de chaque fichier + total final.
    struct Place { std::size_t file; std::uint64_t offset; std::uint32_t size; };

    static Result<Layout> make(const Offer& offer) {
        Layout layout;
        layout.block_bytes = offer.block_bytes;
        std::uint64_t blocks = 0;
        for (const auto& file : offer.files) {
            layout.first.push_back(static_cast<std::uint32_t>(blocks));
            layout.sizes.push_back(file.size);
            blocks += file.size / offer.block_bytes + (file.size % offer.block_bytes != 0 ? 1 : 0);
            if (blocks > kMaxBlocks) return fail<Layout>(ErrorCode::TooLarge, "trop de blocs");
        }
        layout.first.push_back(static_cast<std::uint32_t>(blocks));
        return Result<Layout>::success(std::move(layout));
    }
    std::uint32_t count() const { return first.back(); }
    Place place(std::uint32_t block) const {
        const auto after = std::upper_bound(first.begin(), first.end(), block);
        const auto file = static_cast<std::size_t>(after - first.begin()) - 1;
        const std::uint64_t offset = std::uint64_t{block - first[file]} * block_bytes;
        return {file, offset, static_cast<std::uint32_t>(std::min<std::uint64_t>(block_bytes, sizes[file] - offset))};
    }
};

Bytes encode_offer(const Offer& offer, const std::string& id) {
    PayloadWriter writer;
    writer.u32(kVersion);
    writer.text(id);
    writer.text(offer.sender);
    writer.u32(offer.block_bytes);
    writer.u32(static_cast<std::uint32_t>(offer.files.size()));
    for (const auto& file : offer.files) { writer.text(file.path); writer.u64(file.size); writer.u64(file.stamp); }
    return writer.take();
}

struct DecodedOffer { Offer offer; std::string id; };

std::string folded(std::string text) { // même fichier pour Windows : casse ASCII ignorée.
    for (char& c : text) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return text;
}

Result<DecodedOffer> decode_offer(std::span<const std::uint8_t> payload) {
    using R = Result<DecodedOffer>;
    PayloadReader reader(payload);
    auto version = reader.u32();
    if (!version) return R::failure(version.error());
    if (version.value() != kVersion) return fail<DecodedOffer>(ErrorCode::UnsupportedVersion, "version de transfert différente");
    DecodedOffer out;
    auto id = reader.text(kIdBytes * 2);
    if (!id) return R::failure(id.error());
    if (id.value().size() != kIdBytes * 2) return fail<DecodedOffer>(ErrorCode::ProtocolViolation, "identifiant invalide");
    out.id = std::move(id).value();
    auto sender = reader.text(net::kMaxNameBytes);
    if (!sender) return R::failure(sender.error());
    auto name = net::sanitize_name(sender.value(), net::kMaxNameBytes);
    out.offer.sender = name ? name.value() : "inconnu";
    auto block = reader.u32();
    auto count = reader.u32();
    if (!block || !count) return fail<DecodedOffer>(ErrorCode::ProtocolViolation, "offre tronquée");
    if (block.value() < kMinBlockBytes || block.value() > kMaxBlockBytes)
        return fail<DecodedOffer>(ErrorCode::ProtocolViolation, "taille de bloc hors bornes");
    if (count.value() == 0 || count.value() > kMaxFiles) return fail<DecodedOffer>(ErrorCode::TooLarge, "nombre de fichiers hors bornes");
    out.offer.block_bytes = block.value();
    std::set<std::string> files, folders;
    std::uint64_t total = 0;
    for (std::uint32_t i = 0; i < count.value(); ++i) {
        auto path = reader.text(kMaxPathBytes);
        if (!path) return R::failure(path.error());
        if (auto valid = validate_relative_path(path.value()); !valid) return R::failure(valid.error());
        auto size = reader.u64();
        auto stamp = reader.u64();
        if (!size || !stamp) return fail<DecodedOffer>(ErrorCode::ProtocolViolation, "offre tronquée");
        if (size.value() > (std::uint64_t{1} << 50) - total) return fail<DecodedOffer>(ErrorCode::TooLarge, "taille totale déraisonnable");
        total += size.value();
        const std::string key = folded(path.value());
        if (key == kWorkFolder || key.rfind(std::string(kWorkFolder) + "/", 0) == 0)
            return fail<DecodedOffer>(ErrorCode::PermissionDenied, "nom réservé");
        if (!files.insert(key).second) return fail<DecodedOffer>(ErrorCode::ProtocolViolation, "fichier annoncé deux fois");
        for (std::size_t slash = key.find('/'); slash != std::string::npos; slash = key.find('/', slash + 1))
            folders.insert(key.substr(0, slash));
        out.offer.files.push_back({std::move(path).value(), size.value(), stamp.value()});
    }
    for (const auto& folder : folders) if (files.count(folder) != 0)
        return fail<DecodedOffer>(ErrorCode::ProtocolViolation, "un nom désigne un fichier et un dossier");
    if (auto end = reader.require_end(); !end) return R::failure(end.error());
    return R::success(std::move(out));
}

Result<Bytes> sha(std::span<const std::uint8_t> data) { return digest(DigestAlgorithm::Sha256, data); }

using net::block_tag;
using Tag = net::BlockTag;

// Applique `work` à chaque élément avec quelques fils ; s'arrête à la première erreur.
Result<void> parallel(std::size_t count, unsigned threads, const std::function<Result<void>(std::size_t)>& work) {
    std::atomic<std::size_t> next{0};
    std::atomic<bool> stop{false};
    std::mutex mutex;
    std::optional<Error> first;
    const auto body = [&] {
        for (std::size_t i; !stop && (i = next.fetch_add(1)) < count;) {
            if (auto done = work(i); !done) {
                stop = true;
                std::lock_guard lock(mutex);
                if (!first) first = done.error();
            }
        }
    };
    {
        std::vector<std::jthread> pool;
        for (unsigned i = 1; i < threads && i < count; ++i) pool.emplace_back(body);
        body();
    }
    return first ? Result<void>::failure(*first) : ok();
}

unsigned hashing_threads() { return std::clamp(std::thread::hardware_concurrency() / 2, 1u, 4u); }

// Empreinte de l'ensemble des blocs déjà présents, dans l'ordre : les deux côtés
// doivent tomber d'accord dessus avant qu'une reprise soit crue.
Result<Bytes> presence_root(const std::vector<bool>& have, const std::vector<Tag>& hashes) {
    Bytes all;
    for (std::size_t i = 0; i < have.size(); ++i) if (have[i]) all.insert(all.end(), hashes[i].begin(), hashes[i].end());
    return sha(all);
}

Bytes pack(const std::vector<bool>& bits) {
    Bytes out((bits.size() + 7) / 8);
    for (std::size_t i = 0; i < bits.size(); ++i) if (bits[i]) out[i / 8] = static_cast<std::uint8_t>(out[i / 8] | (1u << (i % 8)));
    return out;
}
std::vector<bool> unpack(std::span<const std::uint8_t> bytes, std::size_t count) {
    std::vector<bool> out(count);
    for (std::size_t i = 0; i < count; ++i) out[i] = ((bytes[i / 8] >> (i % 8)) & 1u) != 0;
    return out;
}

std::int64_t now_us() {
    return std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// Limiteur de débit partagé par tous les flux : chaque envoi réserve son créneau.
class Pacer {
public:
    explicit Pacer(std::uint64_t rate) : rate_(rate) {}
    void take(std::size_t bytes, const std::atomic<bool>& cancelled) {
        if (rate_ == 0) return;
        std::chrono::steady_clock::time_point slot;
        {
            std::lock_guard lock(mutex_);
            slot = next_ = std::max(next_, std::chrono::steady_clock::now());
            next_ += std::chrono::microseconds(static_cast<std::int64_t>(static_cast<double>(bytes) * 1e6 / static_cast<double>(rate_)));
        }
        while (!cancelled && std::chrono::steady_clock::now() < slot)
            std::this_thread::sleep_for(std::min<std::chrono::steady_clock::duration>(slot - std::chrono::steady_clock::now(), 100ms));
    }
private:
    std::uint64_t rate_;
    std::mutex mutex_;
    std::chrono::steady_clock::time_point next_{};
};

Result<std::unique_ptr<net::ITransportFactory>> tls() {
    net::TlsPolicy policy;
    policy.bulk = true; // SecurePipe relit toujours jusqu'à WouldBlock.
    auto factory = net::make_tls13_factory(policy);
    if (factory && !factory.value()->available())
        return fail<std::unique_ptr<net::ITransportFactory>>(ErrorCode::Unsupported,
            "chiffrement TLS 1.3 indisponible : " + std::string(factory.value()->unavailability_reason()));
    return factory;
}

} // namespace

// ---------------------------------------------------------------------------
// Ticket et offre
// ---------------------------------------------------------------------------

std::string Ticket::text() const { return (relayed ? "relais:" : "") + address.display(port) + "#" + code; }

Result<Ticket> Ticket::parse(std::string_view text) {
    while (!text.empty() && (text.back() == ' ' || text.back() == '\n' || text.back() == '\r')) text.remove_suffix(1);
    while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
    const bool relayed = text.starts_with("relais:");
    if (relayed) text.remove_prefix(7);
    const auto hash = text.find('#');
    if (hash == std::string_view::npos || text.size() > 128) return fail<Ticket>(ErrorCode::InvalidArgument, "ticket incomplet : adresse:port#CODE attendu");
    const std::string_view where = text.substr(0, hash);
    const auto colon = where.rfind(':');
    if (colon == std::string_view::npos) return fail<Ticket>(ErrorCode::InvalidArgument, "ticket sans port");
    std::string_view host = where.substr(0, colon);
    if (host.size() > 2 && host.front() == '[' && host.back() == ']') host = host.substr(1, host.size() - 2);
    std::uint32_t port = 0;
    for (const char c : where.substr(colon + 1)) {
        if (c < '0' || c > '9' || (port = port * 10 + static_cast<std::uint32_t>(c - '0')) > 65535)
            return fail<Ticket>(ErrorCode::InvalidArgument, "port invalide");
    }
    if (port == 0) return fail<Ticket>(ErrorCode::InvalidArgument, "port invalide");
    auto address = IpAddress::parse(host);
    if (!address) return Result<Ticket>::failure(address.error());
    auto code = decode_invite_code(text.substr(hash + 1));
    if (!code) return Result<Ticket>::failure(code.error());
    return Result<Ticket>::success({address.value(), Port{static_cast<std::uint16_t>(port)}, format_invite_code(code.value()), relayed});
}

std::uint64_t Offer::total_bytes() const {
    std::uint64_t total = 0;
    for (const auto& file : files) total += file.size;
    return total;
}

// ---------------------------------------------------------------------------
// Expéditeur
// ---------------------------------------------------------------------------

struct Sender::Plan {
    Offer offer;
    std::vector<fs::path> sources; // même ordre que offer.files.
    Layout layout;
    std::vector<RandomFile> open;
};

Progress Sender::progress() const {
    const auto started = started_us_.load();
    return {total_, done_, moved_, started == 0 ? 0.0 : static_cast<double>(now_us() - started) / 1e6};
}

namespace {
std::uint64_t stamp_of(const fs::path& path) {
    std::error_code ec;
    return static_cast<std::uint64_t>(fs::last_write_time(path, ec).time_since_epoch().count());
}

Result<void> collect(const std::vector<fs::path>& roots, Offer& offer, std::vector<fs::path>& sources) {
    const auto add = [&](const fs::path& path, std::string relative) -> Result<void> {
        if (auto valid = validate_relative_path(relative); !valid)
            return fail<void>(ErrorCode::InvalidArgument, "nom non transférable : " + relative);
        std::error_code ec;
        const auto size = fs::file_size(path, ec);
        if (ec) return fail<void>(ErrorCode::IoError, "fichier illisible : " + relative);
        if (offer.files.size() >= kMaxFiles) return fail<void>(ErrorCode::TooLarge, "plus de 10 000 fichiers : fais une archive");
        offer.files.push_back({std::move(relative), size, stamp_of(path)});
        sources.push_back(path);
        return ok();
    };
    for (const auto& root : roots) {
        std::error_code ec;
        const fs::path absolute = fs::weakly_canonical(root, ec);
        const std::string name = path_to_utf8(absolute.filename());
        if (fs::is_regular_file(absolute, ec)) {
            if (auto added = add(absolute, name); !added) return added;
        } else if (fs::is_directory(absolute, ec)) {
            // Les liens symboliques ne sont pas suivis : envoyer un dossier n'envoie
            // jamais ce qu'il y a en dehors.
            for (auto it = fs::recursive_directory_iterator(absolute, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
                if (it->is_symlink(ec) || !it->is_regular_file(ec)) continue;
                if (auto added = add(it->path(), name + "/" + path_to_utf8(it->path().lexically_relative(absolute))); !added) return added;
            }
            if (ec) return fail<void>(ErrorCode::IoError, "dossier illisible : " + name);
        } else {
            return fail<void>(ErrorCode::NotFound, "introuvable : " + path_to_utf8(root));
        }
    }
    if (offer.files.empty()) return fail<void>(ErrorCode::InvalidArgument, "aucun fichier à envoyer");
    return ok();
}
} // namespace

Result<SendReport> Sender::send(const Ticket& ticket, const std::vector<fs::path>& sources) {
    using R = Result<SendReport>;
    Plan plan;
    plan.offer.sender = options_.sender_name;
    if (auto listed = collect(sources, plan.offer, plan.sources); !listed) return R::failure(listed.error());
    // Bloc : petit sur réseau faible (une coupure perd peu), grand sinon (moins
    // d'empreintes et d'appels) ; doublé tant que l'envoi ferait trop de blocs.
    const std::uint64_t total = plan.offer.total_bytes();
    std::uint32_t block = options_.economy ? kMinBlockBytes : 1024 * 1024;
    while (block < kMaxBlockBytes && total / block + plan.offer.files.size() > kMaxBlocks / 4) block *= 2;
    plan.offer.block_bytes = block;
    auto layout = Layout::make(plan.offer);
    if (!layout) return R::failure(layout.error());
    plan.layout = std::move(layout).value();
    total_ = total;

    std::array<std::uint8_t, kIdBytes> raw{};
    if (!SecureRandom{}.fill(raw)) return fail<SendReport>(ErrorCode::PlatformError, "aléa indisponible");
    const std::string id = to_hex(raw);
    Result<SendReport> last = fail<SendReport>(ErrorCode::Internal, "aucun essai");
    for (unsigned n = 1; n <= std::max(1u, options_.attempts); ++n) {
        if (n > 1) for (unsigned waited = 0; waited < std::min(1000u << (n - 2), 8000u) && !cancelled_; waited += 50) std::this_thread::sleep_for(50ms);
        if (cancelled_) return fail<SendReport>(ErrorCode::Cancelled, "transfert annulé");
        last = attempt(ticket, plan, id);
        if (last) {
            last.value().attempts = n;
            return last;
        }
        const ErrorCode code = last.error().code;
        const bool transient = code == ErrorCode::Disconnected || code == ErrorCode::TimedOut || code == ErrorCode::IoError;
        if (!transient) return last;
    }
    return last;
}

Result<SendReport> Sender::attempt(const Ticket& ticket, Plan& plan, const std::string& transfer_id) {
    using R = Result<SendReport>;
    auto factory = tls();
    if (!factory) return R::failure(factory.error());
    if (auto reach = check_reach(ticket.address); !reach) return R::failure(reach.error());
    const auto secret = credentials(ticket.code);
    const std::string room = ticket.relayed ? relay_room(ticket.code) : std::string();
    const auto open_pipe = [&]() -> Result<SecurePipe> {
        Socket socket;
        if (ticket.relayed) {
            auto dialled = relay_dial(ticket.address, ticket.port, room, false, 15s, &cancelled_);
            if (!dialled) return Result<SecurePipe>::failure(dialled.error());
            socket = std::move(dialled).value();
        } else {
            auto made = Socket::create(TransportProtocol::Tcp, ticket.address.family);
            if (!made) return Result<SecurePipe>::failure(made.error());
            socket = std::move(made).value();
            if (auto nb = socket.set_nonblocking(true); !nb) return Result<SecurePipe>::failure(nb.error());
            if (auto joined = connect_with_timeout(socket, ticket.address, ticket.port, 5s); !joined)
                return fail<SecurePipe>(ErrorCode::Disconnected, "destinataire injoignable : " + joined.error().message);
        }
        (void)socket.set_no_delay(true);
        (void)socket.set_send_buffer(1024 * 1024);
        auto channel = factory.value()->wrap_client(static_cast<net::TransportDescriptor>(socket.release()), secret, 8000);
        if (!channel) return Result<SecurePipe>::failure(channel.error());
        return Result<SecurePipe>::success(SecurePipe(std::move(channel).value(), options_.stall, &cancelled_));
    };

    auto opened = open_pipe();
    if (!opened) return R::failure(opened.error());
    SecurePipe control = std::move(opened).value();
    if (auto sent = send_message(control, Kind::Offer, encode_offer(plan.offer, transfer_id)); !sent) return R::failure(sent.error());
    control.set_stall(options_.answer_wait);
    auto answer = read_message(control, kMaxControlBytes);
    if (!answer) return R::failure(answer.error());
    if (answer.value().kind != Kind::Accept) return R::failure(error_from(answer.value()));
    control.set_stall(options_.stall);

    // Reprise : on ne croit la carte du destinataire que si nos propres octets
    // donnent la même empreinte. Sinon (fichier modifié), tout est renvoyé.
    const std::uint32_t count = plan.layout.count();
    PayloadReader reader(answer.value().payload);
    auto packed = reader.blob(count / 8 + 1);
    auto root = reader.blob(kHash);
    auto key = reader.blob(sizeof(Tag));
    if (!packed || !root || !key || key.value().size() != sizeof(Tag) || packed.value().size() != (count + 7) / 8) return fail<SendReport>(ErrorCode::ProtocolViolation, "réponse invalide");
    std::vector<bool> have = unpack(packed.value(), count);

    if (plan.open.empty()) for (const auto& source : plan.sources) {
        // Un descripteur par fichier : borné par kMaxFiles, ouvert avant l'envoi
        // pour qu'un fichier devenu illisible échoue tôt.
        if (plan.sources.size() > 256) break; // au-delà : ouverture à la demande.
        auto file = RandomFile::open_read(source);
        if (!file) return R::failure({ErrorCode::NotFound, "illisible : " + path_to_utf8(source.filename()), "transfert", file.error().native_code});
        plan.open.push_back(std::move(file).value());
    }
    const auto read_block = [&](std::uint32_t block, Bytes& buffer) -> Result<void> {
        const auto place = plan.layout.place(block);
        buffer.resize(place.size);
        if (!plan.open.empty()) return plan.open[place.file].read_at(place.offset, buffer);
        auto file = RandomFile::open_read(plan.sources[place.file]);
        if (!file) return Result<void>::failure(file.error());
        return file.value().read_at(place.offset, buffer);
    };
    std::vector<std::uint32_t> present;
    for (std::uint32_t i = 0; i < count; ++i) if (have[i]) present.push_back(i);
    if (!present.empty()) {
        std::vector<Tag> hashes(count);
        Tag tag_key{};
        std::copy(key.value().begin(), key.value().end(), tag_key.begin());
        auto hashed = parallel(present.size(), hashing_threads(), [&](std::size_t i) -> Result<void> {
            if (cancelled_) return fail<void>(ErrorCode::Cancelled, "transfert annulé");
            Bytes buffer;
            if (auto got = read_block(present[i], buffer); !got) return got;
            auto value = block_tag(tag_key, present[i], buffer);
            if (!value) return Result<void>::failure(value.error());
            hashes[present[i]] = value.value();
            return ok();
        });
        if (!hashed) return R::failure(hashed.error());
        auto mine = presence_root(have, hashes);
        if (!mine) return R::failure(mine.error());
        if (!constant_time_equals(std::span<const std::uint8_t>(mine.value()), root.value())) have.assign(count, false);
    }
    std::vector<std::uint32_t> missing;
    std::uint64_t resumed = 0;
    for (std::uint32_t i = 0; i < count; ++i) { if (have[i]) resumed += plan.layout.place(i).size; else missing.push_back(i); }
    done_ = resumed;
    moved_ = 0;
    started_us_ = now_us();

    // Flux de données : chacun prend le prochain bloc manquant.
    const unsigned streams = options_.economy ? 1u
        : static_cast<unsigned>(std::min<std::size_t>(std::clamp(options_.streams, 1u, kMaxStreams), missing.size()));
    std::atomic<std::size_t> next{0};
    Pacer pacer(options_.bytes_per_second);
    if (!missing.empty()) {
        auto moved = parallel(streams, streams, [&](std::size_t) -> Result<void> {
            auto piped = open_pipe();
            if (!piped) return Result<void>::failure(piped.error());
            SecurePipe pipe = std::move(piped).value();
            PayloadWriter join;
            join.text(transfer_id);
            if (auto sent = send_message(pipe, Kind::Join, join.bytes()); !sent) return sent;
            Bytes buffer;
            for (std::size_t i; (i = next.fetch_add(1)) < missing.size();) {
                if (auto got = read_block(missing[i], buffer); !got)
                    return fail<void>(ErrorCode::InvalidState, "un fichier a changé ou disparu pendant l'envoi");
                PayloadWriter head;
                head.u8(static_cast<std::uint8_t>(Kind::Block));
                head.u32(static_cast<std::uint32_t>(4 + buffer.size()));
                head.u32(missing[i]);
                if (auto sent = pipe.write(head.bytes()); !sent) return sent;
                // Écrit par tranches quand le débit est limité : pas d'à-coups d'un bloc entier.
                const std::size_t slice = options_.bytes_per_second == 0 ? buffer.size() : std::size_t{16 * 1024};
                for (std::size_t at = 0; at < buffer.size(); at += slice) {
                    const std::size_t part = std::min(slice, buffer.size() - at);
                    pacer.take(part, cancelled_);
                    if (auto sent = pipe.write(std::span<const std::uint8_t>(buffer).subspan(at, part)); !sent) return sent;
                    moved_ += part;
                    done_ += part;
                }
            }
            if (auto sent = send_message(pipe, Kind::StreamEnd); !sent) return sent;
            auto ack = read_message(pipe, 1024);
            if (!ack) return Result<void>::failure(ack.error());
            if (ack.value().kind != Kind::StreamAck) return Result<void>::failure(error_from(ack.value()));
            return ok();
        });
        if (!moved) return R::failure(moved.error());
    }
    for (std::size_t i = 0; i < plan.sources.size(); ++i) {
        std::error_code ec;
        if (fs::file_size(plan.sources[i], ec) != plan.offer.files[i].size || ec || stamp_of(plan.sources[i]) != plan.offer.files[i].stamp)
            return fail<SendReport>(ErrorCode::InvalidState, "« " + plan.offer.files[i].path + " » a été modifié pendant l'envoi : relance l'envoi");
    }
    if (auto sent = send_message(control, Kind::Commit); !sent) return R::failure(sent.error());
    control.set_stall(options_.answer_wait); // vidage des caches disque d'en face.
    auto done = read_message(control, 1024);
    if (!done) return R::failure(done.error());
    if (done.value().kind != Kind::Done) return R::failure(error_from(done.value()));
    SendReport report;
    report.progress = progress();
    report.resumed_bytes = resumed;
    return R::success(report);
}

// ---------------------------------------------------------------------------
// Destinataire
// ---------------------------------------------------------------------------

struct Receiver::Impl {
    // Un envoi en cours. Les flux ne touchent `have`/`hashes` que sous `mutex`,
    // et n'écrivent que dans le bloc qu'ils ont réservé.
    struct Active {
        std::string id, key;
        Offer offer;
        Layout layout;
        std::vector<fs::path> parts;
        std::mutex mutex;
        std::vector<bool> have, busy;
        std::vector<Tag> hashes;
        Tag tag_key{};              // aléatoire, conservée avec l'état de reprise.
        std::chrono::steady_clock::time_point saved = std::chrono::steady_clock::now();
        std::atomic<std::uint64_t> done{0}, moved{0};
        std::atomic<std::int64_t> started_us{0}, ended_us{0};
        std::atomic<bool> abandoned{false}; // coupe tous les canaux de cet envoi.
        unsigned streams = 0;               // flux vivants, protégé par Impl::mutex.
    };
    struct Connection { std::jthread thread; std::shared_ptr<std::atomic<bool>> over; };

    ReceiverConfig config;
    std::string code;
    Socket listener;
    std::unique_ptr<net::ITransportFactory> factory;
    std::atomic<bool> stopping{false};
    mutable std::mutex mutex;
    std::condition_variable changed;
    std::shared_ptr<Active> active;
    std::string accepted_id;    // déjà accepté par l'humain : une reprise ne redemande pas.
    std::string offering;       // envoi en cours d'accord ou de préparation.
    ReceiverStatus result;
    std::deque<Connection> connections;
    std::jthread acceptor;

    fs::path state_path(const Active& a) const { return config.folder / kWorkFolder / (a.key + ".state"); }

    void note(std::string text) {
        std::lock_guard lock(mutex);
        result.last_error = std::move(text);
    }

    // État de reprise : écrit à côté puis renommé. Aucune confiance requise à la
    // relecture : les blocs annoncés présents sont revérifiés sur le disque.
    void save_state(Active& a) {
        PayloadWriter writer;
        {
            std::lock_guard lock(a.mutex);
            writer.u32(kVersion);
            writer.blob(a.tag_key);
            writer.blob(pack(a.have));
            for (std::size_t i = 0; i < a.have.size(); ++i) if (a.have[i]) for (const auto byte : a.hashes[i]) writer.u8(byte);
            a.saved = std::chrono::steady_clock::now();
        }
        const fs::path target = state_path(a), temporary = fs::path(target).concat(".tmp");
        {
            std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(writer.bytes().data()), static_cast<std::streamsize>(writer.bytes().size()));
            if (!out) return; // au pire, la reprise repart de plus loin.
        }
        std::error_code ec;
        fs::rename(temporary, target, ec);
    }

    void load_state(Active& a) {
        std::ifstream in(state_path(a), std::ios::binary);
        if (!in) return;
        const Bytes bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        PayloadReader reader(bytes);
        auto version = reader.u32();
        auto key = reader.blob(sizeof(Tag));
        auto packed = reader.blob(a.layout.count() / 8 + 1);
        if (!version || version.value() != kVersion || !key || key.value().size() != sizeof(Tag) || !packed || packed.value().size() != (a.layout.count() + 7) / 8) return;
        std::vector<bool> claimed = unpack(packed.value(), a.layout.count());
        std::vector<std::uint32_t> blocks;
        for (std::uint32_t i = 0; i < a.layout.count(); ++i) if (claimed[i]) blocks.push_back(i);
        if (reader.remaining() != blocks.size() * sizeof(Tag)) return;
        const std::span<const std::uint8_t> stored = std::span(bytes).subspan(bytes.size() - blocks.size() * sizeof(Tag));
        std::copy(key.value().begin(), key.value().end(), a.tag_key.begin());
        (void)parallel(blocks.size(), hashing_threads(), [&](std::size_t i) -> Result<void> {
            if (stopping) return ok();
            const auto place = a.layout.place(blocks[i]);
            auto file = RandomFile::open_read(a.parts[place.file]);
            Bytes buffer(place.size);
            if (!file || !file.value().read_at(place.offset, buffer)) return ok(); // absent : sera renvoyé.
            auto hash = block_tag(a.tag_key, blocks[i], buffer);
            if (!hash || !std::equal(hash.value().begin(), hash.value().end(), stored.begin() + static_cast<std::ptrdiff_t>(i * sizeof(Tag)))) return ok();
            std::lock_guard lock(a.mutex);
            a.have[blocks[i]] = true;
            a.hashes[blocks[i]] = hash.value();
            a.done += place.size;
            return ok();
        });
    }

    Result<std::shared_ptr<Active>> prepare(DecodedOffer decoded) {
        using R = Result<std::shared_ptr<Active>>;
        auto a = std::make_shared<Active>();
        // Identité de reprise : même liste, mêmes tailles, mêmes dates, mêmes blocs.
        DecodedOffer same = decoded;
        same.offer.sender.clear();
        auto key = sha(encode_offer(same.offer, std::string()));
        if (!key) return R::failure(key.error());
        a->id = std::move(decoded.id);
        a->key = to_hex(std::span(key.value()).first(16));
        a->offer = std::move(decoded.offer);
        auto layout = Layout::make(a->offer);
        if (!layout) return R::failure(layout.error());
        a->layout = std::move(layout).value();
        a->have.assign(a->layout.count(), false);
        a->busy.assign(a->layout.count(), false);
        a->hashes.resize(a->layout.count());
        if (!SecureRandom{}.fill(a->tag_key)) return fail<std::shared_ptr<Active>>(ErrorCode::PlatformError, "aléa indisponible");
        if (auto made = create_parents(config.folder, std::string(kWorkFolder) + "/x"); !made) return R::failure(made.error());
        for (std::size_t i = 0; i < a->offer.files.size(); ++i)
            a->parts.push_back(config.folder / kWorkFolder / (a->key + "-" + std::to_string(i) + ".part"));
        load_state(*a);
        std::error_code ec;
        const auto space = fs::space(config.folder, ec);
        const std::uint64_t needed = a->offer.total_bytes() - a->done;
        if (!ec && space.available < needed + 64 * 1024 * 1024)
            return fail<std::shared_ptr<Active>>(ErrorCode::CapacityExceeded, "pas assez d'espace libre chez le destinataire");
        for (std::size_t i = 0; i < a->parts.size(); ++i) {
            auto file = RandomFile::open_write(a->parts[i]);
            if (!file) return R::failure(file.error());
            if (auto sized = file.value().resize(a->offer.files[i].size); !sized) return R::failure(sized.error());
        }
        return R::success(std::move(a));
    }

    void serve_offer(SecurePipe& pipe, const Message& first) {
        auto decoded = decode_offer(first.payload);
        if (!decoded) {
            note("offre refusée : " + decoded.error().message);
            send_reason(pipe, Kind::Refuse, decoded.error().message);
            return;
        }
        const Offer offer = decoded.value().offer;
        const std::string id = decoded.value().id;
        bool known = false;
        {
            std::unique_lock lock(mutex);
            // Même envoi qui revient après une coupure : l'ancien essai est peut-être
            // encore en train d'attendre un pair muet. On le coupe et on attend que
            // ses flux aient fini d'écrire avant de reprendre les mêmes fichiers.
            if (active != nullptr && active->id == id) active->abandoned = true;
            const bool idle = changed.wait_for(lock, 5s, [&] { return stopping || (offering.empty() && active == nullptr); });
            const bool used = stopping || (result.finished && !config.keep_open);
            if (!idle || used) {
                lock.unlock();
                if (used) send_reason(pipe, Kind::Refuse, "ce ticket a déjà servi");
                else send_reason(pipe, Kind::Busy, "ce ticket reçoit déjà un autre envoi");
                return;
            }
            offering = id;
            known = accepted_id == id;
        }
        struct Release {
            Impl& impl;
            ~Release() { { std::lock_guard lock(impl.mutex); impl.offering.clear(); } impl.changed.notify_all(); }
        };
        std::shared_ptr<Active> a;
        Bytes root;
        {
            const Release release{*this};
            std::string why;
            if (config.max_bytes != 0 && offer.total_bytes() > config.max_bytes) why = "envoi plus grand que la limite du destinataire";
            else if (!known && (!config.accept || !config.accept(offer))) why = "le destinataire a refusé";
            if (why.empty()) {
                auto prepared = prepare(std::move(decoded).value());
                if (!prepared) why = prepared.error().message; else a = std::move(prepared).value();
            }
            if (why.empty()) {
                auto computed = presence_root(a->have, a->hashes);
                if (!computed) why = computed.error().message; else root = std::move(computed).value();
            }
            if (!why.empty()) {
                note(why);
                send_reason(pipe, Kind::Refuse, why);
                return;
            }
            a->started_us = now_us();
            std::lock_guard lock(mutex);
            active = a;
            accepted_id = id;
        }
        pipe.set_cancel(&a->abandoned);
        PayloadWriter answer;
        answer.blob(pack(a->have));
        answer.blob(root);
        answer.blob(a->tag_key);
        Result<void> outcome = send_message(pipe, Kind::Accept, answer.bytes());
        for (std::uint64_t seen = a->moved; outcome;) {
            // Le canal de contrôle attend « Commit » pendant que les flux travaillent :
            // tant que des octets arrivent, son silence est normal.
            auto message = read_message(pipe, 1024);
            if (message && message.value().kind == Kind::Commit) { outcome = finish(*a); break; }
            if (message) { outcome = fail<void>(ErrorCode::ProtocolViolation, "message inattendu"); break; }
            if (message.error().code == ErrorCode::TimedOut && a->moved != seen) { seen = a->moved; continue; }
            outcome = Result<void>::failure(message.error());
        }
        if (!outcome) {
            note(outcome.error().message);
            send_reason(pipe, Kind::Fail, outcome.error().message);
            a->abandoned = true;
        }
        {
            std::unique_lock lock(mutex);
            changed.wait(lock, [&] { return a->streams == 0; }); // chaque flux est borné par `abandoned`.
            if (active == a) active.reset();
        }
        if (!outcome) save_state(*a);
        changed.notify_all();
        if (outcome) (void)send_message(pipe, Kind::Done);
    }

    Result<void> finish(Active& a) {
        {
            // Les flux ont été acquittés ; on attend qu'ils aient refermé leurs fichiers.
            std::unique_lock lock(mutex);
            if (!changed.wait_for(lock, 10s, [&] { return a.streams == 0; }))
                return fail<void>(ErrorCode::ProtocolViolation, "envoi validé alors que des flux écrivent encore");
        }
        {
            std::lock_guard lock(a.mutex);
            if (std::find(a.have.begin(), a.have.end(), false) != a.have.end())
                return fail<void>(ErrorCode::ProtocolViolation, "des blocs manquent");
        }
        std::vector<ReceivedFile> files;
        // Un dossier déjà présent n'est pas mélangé : « projet » devient « projet (2) ».
        std::map<std::string, std::string> renamed;
        for (std::size_t i = 0; i < a.parts.size(); ++i) {
            std::string relative = a.offer.files[i].path;
            const auto slash = relative.find('/');
            if (slash != std::string::npos) {
                const std::string top = relative.substr(0, slash);
                auto found = renamed.find(top);
                if (found == renamed.end())
                    found = renamed.emplace(top, path_to_utf8(unused_name(config.folder / path_from_utf8(top)).filename())).first;
                relative = found->second + relative.substr(slash);
            }
            {
                auto file = RandomFile::open_write(a.parts[i]);
                if (!file) return Result<void>::failure(file.error());
                if (auto flushed = file.value().flush(); !flushed) return flushed;
            }
            if (auto made = create_parents(config.folder, relative); !made) return made;
            const fs::path target = unused_name(config.folder / path_from_utf8(relative));
            std::error_code ec;
            fs::rename(a.parts[i], target, ec);
            if (ec) return Result<void>::failure({ErrorCode::IoError, "rangement impossible : " + relative, "transfert", ec.value()});
            mark_from_network(target);
            files.push_back({a.offer.files[i].path, target, a.offer.files[i].size});
        }
        a.ended_us = now_us();
        std::error_code ec;
        fs::remove(state_path(a), ec);
        fs::remove(config.folder / kWorkFolder, ec); // ne réussit que s'il est vide.
        std::lock_guard lock(mutex);
        result.finished = true;
        result.last_error.clear();
        result.files.insert(result.files.end(), files.begin(), files.end());
        result.progress = progress_of(a);
        accepted_id.clear();
        return ok();
    }

    static Progress progress_of(const Active& a) {
        const auto end = a.ended_us.load() != 0 ? a.ended_us.load() : now_us();
        return {a.offer.total_bytes(), a.done, a.moved, static_cast<double>(end - a.started_us) / 1e6};
    }

    Result<void> serve_stream(SecurePipe& pipe, Active& a) {
        std::map<std::size_t, RandomFile> files;
        Bytes buffer;
        std::array<std::uint8_t, 5> head{};
        std::array<std::uint8_t, 4> block_head{};
        for (;;) {
            if (auto got = pipe.read(head); !got) return got;
            PayloadReader reader(head);
            const auto kind = static_cast<Kind>(reader.u8().value());
            const std::uint32_t size = reader.u32().value();
            if (kind == Kind::StreamEnd && size == 0) return send_message(pipe, Kind::StreamAck);
            if (kind != Kind::Block || size < block_head.size()) return fail<void>(ErrorCode::ProtocolViolation, "bloc attendu");
            if (auto got = pipe.read(block_head); !got) return got;
            PayloadReader block_reader(block_head);
            const std::uint32_t block = block_reader.u32().value();
            if (block >= a.layout.count()) return fail<void>(ErrorCode::ProtocolViolation, "bloc hors limites");
            const auto place = a.layout.place(block);
            if (size - block_head.size() != place.size) return fail<void>(ErrorCode::ProtocolViolation, "taille de bloc fausse");
            {
                std::lock_guard lock(a.mutex);
                if (a.busy[block]) return fail<void>(ErrorCode::ProtocolViolation, "bloc envoyé deux fois");
                a.busy[block] = true;
                if (a.have[block]) { a.have[block] = false; a.done -= place.size; } // l'expéditeur a tout repris.
            }
            buffer.resize(place.size);
            if (auto got = pipe.read(buffer); !got) return got;
            auto hash = block_tag(a.tag_key, block, buffer);
            if (!hash) return Result<void>::failure(hash.error());
            auto file = files.find(place.file);
            if (file == files.end()) {
                if (files.size() >= 32) files.clear(); // un dossier de 10 000 fichiers ne garde pas 10 000 descripteurs.
                auto opened = RandomFile::open_write(a.parts[place.file]);
                if (!opened) return Result<void>::failure(opened.error());
                file = files.emplace(place.file, std::move(opened).value()).first;
            }
            if (auto put = file->second.write_at(place.offset, buffer); !put) return put;
            bool save = false;
            {
                std::lock_guard lock(a.mutex);
                a.hashes[block] = hash.value();
                a.have[block] = true;
                save = std::chrono::steady_clock::now() - a.saved > 2s;
                if (save) a.saved = std::chrono::steady_clock::now();
            }
            a.done += place.size;
            a.moved += place.size;
            if (save) save_state(a);
        }
    }

    void serve_join(SecurePipe& pipe, const Message& first) {
        PayloadReader reader(first.payload);
        auto id = reader.text(kIdBytes * 2);
        std::shared_ptr<Active> a;
        {
            std::lock_guard lock(mutex);
            if (id && active != nullptr && !active->abandoned && active->id == id.value() && active->streams < kMaxStreams) {
                a = active;
                ++a->streams;
            }
        }
        if (!a) { send_reason(pipe, Kind::Refuse, "aucun envoi accepté ne correspond"); return; }
        pipe.set_cancel(&a->abandoned);
        if (auto served = serve_stream(pipe, *a); !served) {
            note(served.error().message);
            send_reason(pipe, Kind::Fail, served.error().message);
        }
        { std::lock_guard lock(mutex); --a->streams; }
        changed.notify_all();
    }

    void serve(Socket socket) {
        (void)socket.set_no_delay(true);
        auto channel = factory->wrap_server(static_cast<net::TransportDescriptor>(socket.release()), credentials(code), 8000);
        if (!channel) {
            // Mauvais code, scanner de ports, pair muet : aucun octet applicatif lu.
            std::lock_guard lock(mutex);
            ++result.refused_handshakes;
            return;
        }
        SecurePipe pipe(std::move(channel).value(), config.stall, &stopping);
        auto first = read_message(pipe, kMaxControlBytes);
        if (!first) return;
        if (first.value().kind == Kind::Offer) serve_offer(pipe, first.value());
        else if (first.value().kind == Kind::Join) serve_join(pipe, first.value());
        else send_reason(pipe, Kind::Refuse, "message inattendu");
    }

    std::vector<std::jthread> callers;

    void spawn(Socket socket) {
        std::lock_guard lock(mutex);
        if (stopping) return;
        std::erase_if(connections, [](const Connection& c) { return c.over->load(); });
        if (connections.size() >= kMaxStreams + 8) return; // au-delà : connexion fermée aussitôt.
        auto over = std::make_shared<std::atomic<bool>>(false);
        connections.push_back({std::jthread([this, over, moved = std::move(socket)]() mutable {
            serve(std::move(moved));
            *over = true;
        }), over});
    }

    void accept_loop() {
        while (!stopping) {
            PollEntry entry;
            entry.socket = listener.native();
            entry.want_read = true;
            if (auto polled = poll_sockets(std::span(&entry, 1), 200ms); !polled || !entry.readable) continue;
            auto socket = listener.accept(nullptr, nullptr);
            if (socket) spawn(std::move(socket).value());
        }
    }
};

Receiver::Receiver(ReceiverConfig config) : impl_(std::make_unique<Impl>()) { impl_->config = std::move(config); }
Receiver::~Receiver() { stop(); }

Result<Ticket> Receiver::start() {
    Impl& self = *impl_;
    if (self.factory) return fail<Ticket>(ErrorCode::InvalidState, "réception déjà ouverte");
    std::error_code ec;
    self.config.folder = fs::weakly_canonical(self.config.folder, ec);
    if (!fs::is_directory(self.config.folder, ec)) return fail<Ticket>(ErrorCode::NotFound, "dossier de réception introuvable");
    auto factory = tls();
    if (!factory) return Result<Ticket>::failure(factory.error());
    auto code = generate_invite_code();
    if (!code) return Result<Ticket>::failure(code.error());
    self.code = code.value().text;
    Ticket ticket;
    ticket.code = self.code;
    ticket.address = IpAddress::loopback(IpFamily::Ipv4);
    const bool relayed = self.config.relay_port.value != 0;
    if (relayed) {
        if (auto reach = check_reach(self.config.relay); !reach) return Result<Ticket>::failure(reach.error());
        ticket.relayed = true;
        ticket.address = self.config.relay;
        ticket.port = self.config.relay_port;
    } else {
        auto bind = resolve_bind_address(self.config.bind, IpFamily::Ipv4);
        if (!bind) return Result<Ticket>::failure(bind.error());
        if (auto reach = check_reach(bind.value().address); !reach) return Result<Ticket>::failure(reach.error());
        auto socket = Socket::create(TransportProtocol::Tcp, bind.value().address.family);
        if (!socket) return Result<Ticket>::failure(socket.error());
        self.listener = std::move(socket).value();
        if (auto r = self.listener.set_exclusive_bind(true); !r) return Result<Ticket>::failure(r.error());
        if (auto r = self.listener.bind(bind.value().address, self.config.port); !r) return Result<Ticket>::failure(r.error());
        if (auto r = self.listener.listen(); !r) return Result<Ticket>::failure(r.error());
        if (auto r = self.listener.set_nonblocking(true); !r) return Result<Ticket>::failure(r.error());
        auto port = self.listener.bound_port();
        if (!port) return Result<Ticket>::failure(port.error());
        ticket.address = bind.value().address;
        ticket.port = port.value();
    }
    self.factory = std::move(factory).value();
    if (relayed) {
        // Quatre appels en attente : le contrôle et les flux d'un envoi arrivent ensemble.
        for (int i = 0; i < 4; ++i) self.callers.emplace_back([&self, room = relay_room(self.code)] {
            while (!self.stopping) {
                auto socket = relay_dial(self.config.relay, self.config.relay_port, room, true, 60s, &self.stopping);
                if (socket) { self.spawn(std::move(socket).value()); continue; }
                if (self.stopping) break;
                self.note(socket.error().message);
                for (int k = 0; k < 10 && !self.stopping; ++k) std::this_thread::sleep_for(100ms);
            }
        });
    } else {
        self.acceptor = std::jthread([&self] { self.accept_loop(); });
    }
    return Result<Ticket>::success(std::move(ticket));
}

void Receiver::stop() {
    Impl& self = *impl_;
    self.stopping = true;
    if (self.acceptor.joinable()) self.acceptor.join();
    self.callers.clear();
    std::deque<Impl::Connection> connections;
    {
        std::lock_guard lock(self.mutex);
        if (self.active) self.active->abandoned = true;
        connections.swap(self.connections);
    }
    self.changed.notify_all();
    connections.clear(); // jthread : attend chaque connexion.
    self.listener.close();
}


bool Receiver::wait_finished(std::chrono::milliseconds timeout) {
    std::unique_lock lock(impl_->mutex);
    return impl_->changed.wait_for(lock, timeout, [&] { return impl_->result.finished && !impl_->active; });
}

ReceiverStatus Receiver::status() const {
    std::lock_guard lock(impl_->mutex);
    ReceiverStatus out = impl_->result;
    if (impl_->active) out.progress = Impl::progress_of(*impl_->active);
    return out;
}

} // namespace plpt::transfer
