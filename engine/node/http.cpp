// LDEVLINK237 — engine/node/http.cpp
#include "http.hpp"

#ifdef _WIN32
#include <winsock2.h>
#else
#include <sys/socket.h>
#endif

#include <algorithm>
#include <charconv>
#include <cstring>
#include <fstream>

#include "../core/digest.hpp"
#include "../net/transport.hpp"

namespace plpt::node {
namespace fs = std::filesystem;
using namespace std::chrono_literals;
namespace {

constexpr std::size_t kMaxHead = 32 * 1024;
constexpr std::size_t kMaxClients = 256;
constexpr std::size_t kMaxPerPeer = 64;

template <typename T> Result<T> fail(ErrorCode code, std::string text) { return Result<T>::failure({code, std::move(text), "web"}); }
Result<void> ok() { return Result<void>::success(); }

// Fonctions OpenSSL 3 utilisées ici, prises dans la bibliothèque déjà chargée par
// le transport. Types opaques volontairement réduits à void*.
struct Ssl {
    void* (*pkey_keygen)(void*, const char*, const char*, ...) = nullptr;
    void* (*x509_new)() = nullptr;
    void (*x509_free)(void*) = nullptr;
    void (*pkey_free)(void*) = nullptr;
    int (*x509_set_version)(void*, long) = nullptr;
    void* (*x509_get_serial)(void*) = nullptr;
    int (*integer_set)(void*, long) = nullptr;
    void* (*x509_not_before)(void*) = nullptr;
    void* (*x509_not_after)(void*) = nullptr;
    void* (*gmtime_adj)(void*, long) = nullptr;
    int (*x509_set_pubkey)(void*, void*) = nullptr;
    void* (*x509_subject)(void*) = nullptr;
    int (*x509_set_issuer)(void*, void*) = nullptr;
    int (*name_add)(void*, const char*, int, const unsigned char*, int, int, int) = nullptr;
    void* (*ext_conf)(void*, void*, int, const char*) = nullptr;
    int (*x509_add_ext)(void*, void*, int) = nullptr;
    void (*ext_free)(void*) = nullptr;
    int (*x509_sign)(void*, void*, const void*) = nullptr;
    const void* (*sha256)() = nullptr;
    int (*i2d_x509)(void*, unsigned char**) = nullptr;
    int (*i2d_key)(void*, unsigned char**) = nullptr;
    void* (*d2i_x509)(void**, const unsigned char**, long) = nullptr;
    void* (*d2i_key)(void**, const unsigned char**, long) = nullptr;
    int (*cmp_current_time)(const void*) = nullptr;
    void* (*server_method)() = nullptr;
    void* (*ctx_new)(const void*) = nullptr;
    void (*ctx_free)(void*) = nullptr;
    long (*ctx_ctrl)(void*, int, long, void*) = nullptr;
    int (*use_cert)(void*, void*) = nullptr;
    int (*use_key)(void*, void*) = nullptr;
    void* (*ssl_new)(void*) = nullptr;
    void (*ssl_free)(void*) = nullptr;
    int (*set_fd)(void*, int) = nullptr;
    int (*accept)(void*) = nullptr;
    int (*read_ex)(void*, void*, std::size_t, std::size_t*) = nullptr;
    int (*write_ex)(void*, const void*, std::size_t, std::size_t*) = nullptr;
    int (*get_error)(const void*, int) = nullptr;
    int (*pending)(const void*) = nullptr;
    int (*shutdown)(void*) = nullptr;
    void (*clear_errors)() = nullptr;
    std::string failure;
    bool good = false;
};

const Ssl& ssl_api() {
    static const Ssl api = [] {
        Ssl s;
        std::string reason;
        if (!net::tls13_runtime_available(&reason)) { s.failure = reason; return s; }
        const auto bind = [&](auto& target, const char* name) {
            void* symbol = net::openssl_symbol(name);
            if (symbol == nullptr) { s.failure = std::string("fonction OpenSSL absente : ") + name; return; }
            static_assert(sizeof(target) == sizeof(symbol));
            std::memcpy(&target, &symbol, sizeof(symbol));
        };
        bind(s.pkey_keygen, "EVP_PKEY_Q_keygen"); bind(s.x509_new, "X509_new"); bind(s.x509_free, "X509_free"); bind(s.pkey_free, "EVP_PKEY_free");
        bind(s.x509_set_version, "X509_set_version"); bind(s.x509_get_serial, "X509_get_serialNumber"); bind(s.integer_set, "ASN1_INTEGER_set");
        bind(s.x509_not_before, "X509_getm_notBefore"); bind(s.x509_not_after, "X509_getm_notAfter"); bind(s.gmtime_adj, "X509_gmtime_adj");
        bind(s.x509_set_pubkey, "X509_set_pubkey"); bind(s.x509_subject, "X509_get_subject_name"); bind(s.x509_set_issuer, "X509_set_issuer_name");
        bind(s.name_add, "X509_NAME_add_entry_by_txt"); bind(s.ext_conf, "X509V3_EXT_conf_nid"); bind(s.x509_add_ext, "X509_add_ext");
        bind(s.ext_free, "X509_EXTENSION_free"); bind(s.x509_sign, "X509_sign"); bind(s.sha256, "EVP_sha256");
        bind(s.i2d_x509, "i2d_X509"); bind(s.i2d_key, "i2d_PrivateKey"); bind(s.d2i_x509, "d2i_X509"); bind(s.d2i_key, "d2i_AutoPrivateKey");
        bind(s.cmp_current_time, "X509_cmp_current_time");
        bind(s.server_method, "TLS_server_method"); bind(s.ctx_new, "SSL_CTX_new"); bind(s.ctx_free, "SSL_CTX_free"); bind(s.ctx_ctrl, "SSL_CTX_ctrl");
        bind(s.use_cert, "SSL_CTX_use_certificate"); bind(s.use_key, "SSL_CTX_use_PrivateKey"); bind(s.ssl_new, "SSL_new"); bind(s.ssl_free, "SSL_free");
        bind(s.set_fd, "SSL_set_fd"); bind(s.accept, "SSL_accept"); bind(s.read_ex, "SSL_read_ex"); bind(s.write_ex, "SSL_write_ex");
        bind(s.get_error, "SSL_get_error"); bind(s.pending, "SSL_pending"); bind(s.shutdown, "SSL_shutdown"); bind(s.clear_errors, "ERR_clear_error");
        s.good = s.failure.empty();
        return s;
    }();
    return api;
}

std::vector<std::uint8_t> read_file(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
bool write_private(const fs::path& path, const std::vector<std::uint8_t>& data) {
    { std::ofstream(path, std::ios::binary | std::ios::trunc); }
    std::error_code ec;
#ifndef _WIN32
    fs::permissions(path, fs::perms::owner_read | fs::perms::owner_write, ec); // avant d'y écrire la clé.
#endif
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
    return static_cast<bool>(out);
}
template <typename F> std::vector<std::uint8_t> der(F encode, void* object) {
    const int size = encode(object, nullptr);
    if (size <= 0) return {};
    std::vector<std::uint8_t> out(static_cast<std::size_t>(size));
    unsigned char* cursor = out.data();
    encode(object, &cursor);
    return out;
}

std::string lower(std::string_view text) {
    std::string out(text);
    for (char& c : out) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    return out;
}
std::string_view trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    return s;
}
bool token_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || std::string_view("!#$%&'*+-.^_`|~").find(c) != std::string_view::npos;
}

} // namespace

// --- certificat --------------------------------------------------------------

Result<std::shared_ptr<TlsIdentity>> TlsIdentity::load_or_create(const fs::path& folder, const std::vector<std::string>& addresses) {
    using R = Result<std::shared_ptr<TlsIdentity>>;
    const Ssl& s = ssl_api();
    if (!s.good) return fail<std::shared_ptr<TlsIdentity>>(ErrorCode::Unsupported, "HTTPS indisponible : " + s.failure);
    struct Pair { const Ssl& s; void* key = nullptr; void* cert = nullptr; ~Pair() { if (key) s.pkey_free(key); if (cert) s.x509_free(cert); } } pair{s};
    const fs::path cert_path = folder / "certificat.der", key_path = folder / "cle-privee.der";
    if (!folder.empty()) {
        const auto cert = read_file(cert_path), key = read_file(key_path);
        const unsigned char *c = cert.data(), *k = key.data();
        if (!cert.empty()) pair.cert = s.d2i_x509(nullptr, &c, static_cast<long>(cert.size()));
        if (!key.empty()) pair.key = s.d2i_key(nullptr, &k, static_cast<long>(key.size()));
        const bool expired = pair.cert != nullptr && s.cmp_current_time(s.x509_not_after(pair.cert)) <= 0;
        if (pair.cert == nullptr || pair.key == nullptr || expired) {
            if (pair.cert) s.x509_free(pair.cert);
            if (pair.key) s.pkey_free(pair.key);
            pair.cert = pair.key = nullptr;
        }
    }
    if (pair.cert == nullptr) {
        pair.key = s.pkey_keygen(nullptr, nullptr, "EC", "P-256");
        pair.cert = s.x509_new();
        if (pair.key == nullptr || pair.cert == nullptr) return fail<std::shared_ptr<TlsIdentity>>(ErrorCode::PlatformError, "création du certificat impossible");
        s.x509_set_version(pair.cert, 2);
        const auto now = std::chrono::system_clock::now().time_since_epoch();
        s.integer_set(s.x509_get_serial(pair.cert), static_cast<long>(std::chrono::duration_cast<std::chrono::seconds>(now).count() & 0x7FFFFFFF));
        s.gmtime_adj(s.x509_not_before(pair.cert), -86400L);
        s.gmtime_adj(s.x509_not_after(pair.cert), 820L * 86400); // iOS refuse au-delà de 825 jours.
        s.x509_set_pubkey(pair.cert, pair.key);
        void* name = s.x509_subject(pair.cert);
        constexpr int kUtf8 = 0x1000;
        s.name_add(name, "CN", kUtf8, reinterpret_cast<const unsigned char*>("LDEVLINK237 local"), -1, -1, 0);
        s.x509_set_issuer(pair.cert, name);
        std::string san = "DNS:localhost";
        for (const auto& address : addresses) san += ",IP:" + address;
        for (const auto& [nid, value] : {std::pair<int, std::string>{85, san}, {87, "critical,CA:FALSE"}, {126, "serverAuth"}}) {
            void* extension = s.ext_conf(nullptr, nullptr, nid, value.c_str());
            if (extension == nullptr) return fail<std::shared_ptr<TlsIdentity>>(ErrorCode::PlatformError, "extension de certificat refusée : " + value);
            s.x509_add_ext(pair.cert, extension, -1);
            s.ext_free(extension);
        }
        if (s.x509_sign(pair.cert, pair.key, s.sha256()) == 0) return fail<std::shared_ptr<TlsIdentity>>(ErrorCode::PlatformError, "signature du certificat impossible");
        if (!folder.empty() && (!write_private(key_path, der(s.i2d_key, pair.key)) || !write_private(cert_path, der(s.i2d_x509, pair.cert))))
            return fail<std::shared_ptr<TlsIdentity>>(ErrorCode::IoError, "enregistrement du certificat impossible");
    }
    std::shared_ptr<TlsIdentity> out(new TlsIdentity());
    auto print = digest(DigestAlgorithm::Sha256, der(s.i2d_x509, pair.cert));
    if (!print) return R::failure(print.error());
    out->fingerprint_ = to_hex(print.value());
    out->context_ = s.ctx_new(s.server_method());
    constexpr int kSetMinProto = 123, kMode = 33;
    constexpr long kPartialWrite = 1, kMovingBuffer = 2, kReleaseBuffers = 16;
    if (out->context_ == nullptr || s.ctx_ctrl(out->context_, kSetMinProto, net::kTls13Version, nullptr) != 1 ||
        s.use_cert(out->context_, pair.cert) != 1 || s.use_key(out->context_, pair.key) != 1)
        return fail<std::shared_ptr<TlsIdentity>>(ErrorCode::PlatformError, "configuration HTTPS refusée");
    s.ctx_ctrl(out->context_, kMode, kPartialWrite | kMovingBuffer | kReleaseBuffers, nullptr);
    return R::success(std::move(out));
}

TlsIdentity::~TlsIdentity() { if (context_ != nullptr) ssl_api().ctx_free(context_); }

// --- flux ----------------------------------------------------------------------

void Stream::finish() {
    if (ssl_ != nullptr) { ssl_api().clear_errors(); ssl_api().shutdown(ssl_); }
#ifdef _WIN32
    (void)::shutdown(static_cast<SOCKET>(socket_.native()), SD_SEND);
#else
    (void)::shutdown(static_cast<int>(socket_.native()), SHUT_WR);
#endif
    std::array<std::uint8_t, 32 * 1024> trash;
    // Une ligne lente finit d'envoyer un corps refusé avant de lire la réponse : on
    // l'écoute tant qu'elle parle, vingt secondes au plus.
    const auto deadline = std::chrono::steady_clock::now() + 20s;
    auto heard = std::chrono::steady_clock::now();
    for (std::size_t total = 0; total < 16 * 1024 * 1024 && std::chrono::steady_clock::now() < deadline && std::chrono::steady_clock::now() - heard < 2s && !(stop_ && *stop_);) {
        auto got = socket_.receive(trash); // octets bruts : leur contenu n'intéresse plus personne.
        if (got) { if (got.value() == 0) return; total += got.value(); heard = std::chrono::steady_clock::now(); continue; }
        if (got.error().code != ErrorCode::WouldBlock) return;
        PollEntry p;
        p.socket = socket_.native();
        p.want_read = true;
        if (!poll_sockets(std::span(&p, 1), 200ms) || p.failed) return;
    }
}

Stream::~Stream() {
    if (ssl_ == nullptr) return;
    ssl_api().clear_errors();
    ssl_api().shutdown(ssl_);
    ssl_api().ssl_free(ssl_);
}

Result<void> Stream::wait(bool write, std::chrono::steady_clock::time_point deadline) {
    for (;;) {
        if (stop_ != nullptr && *stop_) return fail<void>(ErrorCode::Cancelled, "arrêt du serveur");
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        if (left <= 0ms) return fail<void>(ErrorCode::TimedOut, "connexion muette");
        PollEntry entry;
        entry.socket = socket_.native();
        entry.want_read = !write;
        entry.want_write = write;
        if (auto polled = poll_sockets(std::span(&entry, 1), std::min<std::chrono::milliseconds>(left, 200ms)); !polled) return Result<void>::failure(polled.error());
        if (entry.failed) return fail<void>(ErrorCode::Disconnected, "connexion coupée");
        if (entry.readable || entry.writable) return ok();
    }
}

Result<void> Stream::handshake(const TlsIdentity& identity, std::chrono::milliseconds timeout) {
    const Ssl& s = ssl_api();
    ssl_ = s.ssl_new(identity.context());
    // OpenSSL attend un int ; les descripteurs Windows y tiennent (garantie documentée).
    if (ssl_ == nullptr || s.set_fd(ssl_, static_cast<int>(socket_.native())) != 1) return fail<void>(ErrorCode::PlatformError, "TLS indisponible");
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;) {
        s.clear_errors();
        const int rc = s.accept(ssl_);
        if (rc == 1) return ok();
        const int why = s.get_error(ssl_, rc);
        if (why != 2 && why != 3) return fail<void>(ErrorCode::ProtocolViolation, "poignée de main TLS refusée");
        if (auto waited = wait(why == 3, deadline); !waited) return waited;
    }
}

bool Stream::pending() const { return ssl_ != nullptr && ssl_api().pending(ssl_) > 0; }

Result<std::size_t> Stream::try_read(std::span<std::uint8_t> out) {
    if (ssl_ == nullptr) return socket_.receive(out);
    const Ssl& s = ssl_api();
    s.clear_errors();
    std::size_t got = 0;
    const int rc = s.read_ex(ssl_, out.data(), out.size(), &got);
    if (rc == 1) return Result<std::size_t>::success(got);
    const int why = s.get_error(ssl_, rc);
    if (why == 6) return Result<std::size_t>::success(0);
    want_write_ = why == 3;
    return fail<std::size_t>(why == 2 || why == 3 ? ErrorCode::WouldBlock : ErrorCode::Disconnected, "lecture");
}

Result<std::size_t> Stream::try_write(std::span<const std::uint8_t> data) {
    if (ssl_ == nullptr) return socket_.send(data);
    const Ssl& s = ssl_api();
    s.clear_errors();
    std::size_t put = 0;
    const int rc = s.write_ex(ssl_, data.data(), data.size(), &put);
    if (rc == 1) return Result<std::size_t>::success(put);
    const int why = s.get_error(ssl_, rc);
    return fail<std::size_t>(why == 2 || why == 3 ? ErrorCode::WouldBlock : ErrorCode::Disconnected, "écriture");
}

Result<std::size_t> Stream::read(std::span<std::uint8_t> out, std::chrono::milliseconds timeout) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    for (;;) {
        want_write_ = false;
        auto got = try_read(out);
        if (got || got.error().code != ErrorCode::WouldBlock) return got;
        if (auto waited = wait(want_write_, deadline); !waited) return Result<std::size_t>::failure(waited.error());
    }
}

Result<void> Stream::write(std::span<const std::uint8_t> data, std::chrono::milliseconds stall) {
    while (!data.empty()) {
        auto put = try_write(data.first(std::min<std::size_t>(data.size(), 256 * 1024)));
        if (put) { data = data.subspan(put.value()); continue; }
        if (put.error().code != ErrorCode::WouldBlock) return Result<void>::failure(put.error());
        if (auto waited = wait(true, std::chrono::steady_clock::now() + stall); !waited) return waited;
    }
    return ok();
}
Result<void> Stream::write(std::string_view text, std::chrono::milliseconds stall) {
    return write(std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()), stall);
}

// --- HTTP ------------------------------------------------------------------------

std::string_view HttpHead::header(std::string_view name) const { for (const auto& [n, v] : headers) if (n == name) return v; return {}; }
std::size_t HttpHead::count(std::string_view name) const {
    return static_cast<std::size_t>(std::count_if(headers.begin(), headers.end(), [&](const auto& h) { return h.first == name; }));
}
bool HttpHead::has_token(std::string_view name, std::string_view token) const {
    for (const auto& [n, v] : headers) if (n == name) {
        std::string_view rest = v;
        while (!rest.empty()) {
            const auto comma = rest.find(',');
            if (lower(trim(rest.substr(0, comma))) == token) return true;
            if (comma == std::string_view::npos) break;
            rest.remove_prefix(comma + 1);
        }
    }
    return false;
}
void HttpHead::remove(std::string_view name) { std::erase_if(headers, [&](const auto& h) { return h.first == name; }); }
void HttpHead::set(std::string name, std::string value) { remove(name); headers.emplace_back(std::move(name), std::move(value)); }

Result<bool> HttpReader::fill(std::chrono::milliseconds timeout) {
    std::array<std::uint8_t, 16 * 1024> chunk;
    auto got = stream_.read(chunk, timeout);
    if (!got) return Result<bool>::failure(got.error());
    buffer_.append(reinterpret_cast<const char*>(chunk.data()), got.value());
    return Result<bool>::success(got.value() != 0);
}

Result<std::optional<HttpHead>> HttpReader::head(bool response, std::chrono::milliseconds timeout) {
    using R = Result<std::optional<HttpHead>>;
    using Head = std::optional<HttpHead>;
    const auto deadline = std::chrono::steady_clock::now() + timeout; // pour TOUT l'en-tête : un client au goutte-à-goutte est coupé.
    std::size_t end;
    while ((end = buffer_.find("\r\n\r\n")) == std::string::npos) {
        if (buffer_.size() > kMaxHead) return fail<Head>(ErrorCode::TooLarge, "en-tête trop grand");
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now());
        auto more = fill(std::max<std::chrono::milliseconds>(left, 1ms));
        if (!more) return R::failure(more.error());
        if (!more.value()) return buffer_.empty() ? R::success(std::nullopt) : fail<Head>(ErrorCode::Disconnected, "requête tronquée");
    }
    if (end > kMaxHead) return fail<Head>(ErrorCode::TooLarge, "en-tête trop grand");
    const std::string raw = buffer_.substr(0, end);
    buffer_.erase(0, end + 4);
    HttpHead head;
    std::size_t at = raw.find("\r\n");
    head.start = raw.substr(0, at);
    for (const char c : head.start) if (static_cast<unsigned char>(c) < 0x20 || c == 0x7F) return fail<Head>(ErrorCode::ProtocolViolation, "première ligne invalide");
    while (at != std::string::npos) {
        const std::size_t next = raw.find("\r\n", at + 2);
        const std::string_view line = std::string_view(raw).substr(at + 2, next == std::string::npos ? std::string::npos : next - at - 2);
        at = next;
        const auto colon = line.find(':');
        // Repli de ligne, espace avant « : », CR/LF/NUL isolé : refusés, jamais devinés.
        if (colon == 0 || colon == std::string_view::npos || !std::all_of(line.begin(), line.begin() + static_cast<std::ptrdiff_t>(colon), token_char))
            return fail<Head>(ErrorCode::ProtocolViolation, "en-tête invalide");
        const std::string_view value = trim(line.substr(colon + 1));
        for (const char c : value) if ((static_cast<unsigned char>(c) < 0x20 && c != '\t') || c == 0x7F) return fail<Head>(ErrorCode::ProtocolViolation, "en-tête invalide");
        if (head.headers.size() >= 100) return fail<Head>(ErrorCode::TooLarge, "trop d'en-têtes");
        head.headers.emplace_back(lower(line.substr(0, colon)), std::string(value));
    }
    if (response) {
        if (head.start.size() < 12 || head.start.rfind("HTTP/1.", 0) != 0) return fail<Head>(ErrorCode::ProtocolViolation, "réponse invalide");
        std::from_chars(head.start.data() + 9, head.start.data() + 12, head.status);
        if (head.status < 100 || head.status > 599) return fail<Head>(ErrorCode::ProtocolViolation, "statut invalide");
    } else {
        const auto a = head.start.find(' '), b = head.start.rfind(' ');
        if (a == std::string::npos || b == a || head.start.substr(b + 1) != "HTTP/1.1" || !std::all_of(head.start.begin(), head.start.begin() + static_cast<std::ptrdiff_t>(a), token_char))
            return fail<Head>(ErrorCode::ProtocolViolation, "requête invalide");
        head.method = head.start.substr(0, a);
        head.target = head.start.substr(a + 1, b - a - 1);
        if (head.target.empty() || head.target[0] != '/' || head.target.find(' ') != std::string::npos) return fail<Head>(ErrorCode::ProtocolViolation, "adresse invalide");
        const auto mark = head.target.find('?');
        head.path = head.target.substr(0, mark);
        if (mark != std::string::npos) head.query = head.target.substr(mark + 1);
        if (head.count("host") != 1) return fail<Head>(ErrorCode::ProtocolViolation, "Host absent ou répété");
    }
    return R::success(std::move(head));
}

Result<std::size_t> HttpReader::read(std::span<std::uint8_t> out, std::chrono::milliseconds timeout) {
    if (buffer_.empty()) return stream_.read(out, timeout);
    const std::size_t n = std::min(out.size(), buffer_.size());
    std::memcpy(out.data(), buffer_.data(), n);
    buffer_.erase(0, n);
    return Result<std::size_t>::success(n);
}

Result<std::string> HttpReader::line(std::size_t max, std::chrono::milliseconds timeout) {
    std::size_t end;
    while ((end = buffer_.find("\r\n")) == std::string::npos) {
        if (buffer_.size() > max) return fail<std::string>(ErrorCode::TooLarge, "ligne trop longue");
        auto more = fill(timeout);
        if (!more) return Result<std::string>::failure(more.error());
        if (!more.value()) return fail<std::string>(ErrorCode::Disconnected, "flux tronqué");
    }
    std::string out = buffer_.substr(0, end);
    buffer_.erase(0, end + 2);
    return Result<std::string>::success(std::move(out));
}

Result<std::uint64_t> content_length(const HttpHead& head) {
    const std::size_t n = head.count("content-length");
    if (n == 0) return Result<std::uint64_t>::success(0);
    const std::string_view text = head.header("content-length");
    std::uint64_t value = 0;
    const auto [stop, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (n != 1 || head.count("transfer-encoding") != 0 || text.empty() || error != std::errc{} || stop != text.data() + text.size())
        return fail<std::uint64_t>(ErrorCode::ProtocolViolation, "longueur ambiguë");
    return Result<std::uint64_t>::success(value);
}

std::string query_value(std::string_view query, std::string_view key) {
    while (!query.empty()) {
        const auto amp = query.find('&');
        const std::string_view part = query.substr(0, amp);
        const auto eq = part.find('=');
        if (part.substr(0, eq) == key && eq != std::string_view::npos) return std::string(part.substr(eq + 1));
        if (amp == std::string_view::npos) break;
        query.remove_prefix(amp + 1);
    }
    return {};
}

std::string http_response(int status, std::string_view type, std::string_view body, std::string_view extra, bool keep_alive) {
    static const std::map<int, std::string_view> names = {{200, "OK"}, {204, "No Content"}, {206, "Partial Content"}, {302, "Found"}, {304, "Not Modified"}, {400, "Bad Request"},
        {401, "Unauthorized"}, {403, "Forbidden"}, {404, "Not Found"}, {405, "Method Not Allowed"}, {409, "Conflict"}, {413, "Content Too Large"},
        {416, "Range Not Satisfiable"}, {421, "Misdirected Request"}, {429, "Too Many Requests"}, {502, "Bad Gateway"}, {503, "Service Unavailable"}};
    const auto name = names.find(status);
    std::string out = "HTTP/1.1 " + std::to_string(status) + " " + std::string(name == names.end() ? "Status" : name->second) + "\r\n";
    if (status != 304 && status != 204) out += "Content-Length: " + std::to_string(body.size()) + "\r\n";
    if (!type.empty()) { out += "Content-Type: "; out += type; out += "\r\n"; }
    out += "X-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer\r\n";
    if (!keep_alive) out += "Connection: close\r\n";
    out += extra;
    out += "\r\n";
    out += body;
    return out;
}

// --- serveur ------------------------------------------------------------------------

Result<Port> HttpServer::start(const IpAddress& address, Port port, std::shared_ptr<TlsIdentity> identity, Handler handler) {
    stop_ = false; // le même serveur peut rouvrir ailleurs après stop().
    if (!identity && !address.is_loopback()) return fail<Port>(ErrorCode::PermissionDenied, "le réseau local exige HTTPS");
    auto made = Socket::create(TransportProtocol::Tcp, address.family);
    if (!made) return Result<Port>::failure(made.error());
    listener_ = std::move(made).value();
    if (auto r = listener_.set_exclusive_bind(true); !r) return Result<Port>::failure(r.error());
#ifndef _WIN32
    // Après un redémarrage, POSIX garde le port en TIME_WAIT : sans cette option, le
    // nœud changerait de port et les liens déjà donnés ne marcheraient plus. Elle n'y
    // permet pas à un autre programme de prendre un port en écoute.
    if (auto r = listener_.set_address_reuse(true); !r) return Result<Port>::failure(r.error());
#endif
    if (auto r = listener_.bind(address, port); !r) return Result<Port>::failure(r.error());
    if (auto r = listener_.listen(128); !r) return Result<Port>::failure(r.error());
    if (auto r = listener_.set_nonblocking(true); !r) return Result<Port>::failure(r.error());
    auto bound = listener_.bound_port();
    if (!bound) return bound;
    identity_ = std::move(identity);
    handler_ = std::move(handler);
    acceptor_ = std::jthread([this] { loop(); });
    return bound;
}

void HttpServer::loop() {
    while (!stop_) {
        PollEntry entry;
        entry.socket = listener_.native();
        entry.want_read = true;
        if (auto polled = poll_sockets(std::span(&entry, 1), 200ms); !polled || !entry.readable) continue;
        IpAddress peer;
        Port peer_port;
        auto accepted = listener_.accept(&peer, &peer_port);
        if (!accepted) continue;
        std::erase_if(clients_, [](const Client& c) { return c.over->load(); });
        const auto same = static_cast<std::size_t>(std::count_if(clients_.begin(), clients_.end(), [&](const Client& c) { return c.peer == peer.text; }));
        if (clients_.size() >= kMaxClients || same >= kMaxPerPeer) continue; // fermée aussitôt.
        auto over = std::make_shared<std::atomic<bool>>(false);
        clients_.push_back({std::jthread([this, over, peer, socket = std::move(accepted).value()]() mutable {
            (void)socket.set_nonblocking(true);
            (void)socket.set_no_delay(true);
            (void)socket.set_keepalive(true);
            {
                Stream stream(std::move(socket));
                stream.set_stop(&stop_);
                if (!identity_ || stream.handshake(*identity_, 10s)) { handler_(stream, peer); stream.finish(); }
            }
            *over = true;
        }), over, peer.text});
    }
}

void HttpServer::stop() {
    stop_ = true;
    if (acceptor_.joinable()) acceptor_.join();
    clients_.clear();
    listener_.close();
}

// --- WebSocket ------------------------------------------------------------------------

Result<std::string> websocket_accept(std::string_view key) {
    if (key.size() != 24) return fail<std::string>(ErrorCode::ProtocolViolation, "clé WebSocket invalide");
    const std::string text = std::string(key) + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11";
    auto hash = digest(DigestAlgorithm::Sha1, std::span(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
    if (!hash) return Result<std::string>::failure(hash.error());
    static constexpr char kTable[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    const auto& h = hash.value();
    for (std::size_t i = 0; i < h.size(); i += 3) {
        const std::uint32_t v = (std::uint32_t{h[i]} << 16) | (i + 1 < h.size() ? std::uint32_t{h[i + 1]} << 8 : 0) | (i + 2 < h.size() ? h[i + 2] : 0);
        for (int k = 0; k < 4; ++k) out.push_back(i + static_cast<std::size_t>(k) > h.size() ? '=' : kTable[(v >> (18 - 6 * k)) & 63]);
    }
    return Result<std::string>::success(out);
}

Result<std::optional<WsFrame>> WebSocket::parse(std::size_t max_bytes) {
    using R = Result<std::optional<WsFrame>>;
    using F = std::optional<WsFrame>;
    for (;;) {
        const auto at = [&](std::size_t i) { return static_cast<unsigned char>(buffer_[i]); };
        if (buffer_.size() < 2) return R::success(std::nullopt);
        const bool fin = (at(0) & 0x80) != 0;
        const std::uint8_t opcode = at(0) & 0x0F;
        if ((at(0) & 0x70) != 0 || (at(1) & 0x80) == 0) return fail<F>(ErrorCode::ProtocolViolation, "trame WebSocket invalide");
        std::uint64_t size = at(1) & 0x7F;
        std::size_t head = 2;
        if (size >= 126) {
            const std::size_t extra = size == 126 ? 2 : 8;
            if (buffer_.size() < 2 + extra) return R::success(std::nullopt);
            size = 0;
            for (std::size_t i = 0; i < extra; ++i) size = (size << 8) | at(2 + i);
            head += extra;
        }
        if (size > max_bytes || message_.size() + size > max_bytes) return fail<F>(ErrorCode::TooLarge, "message trop grand");
        const bool control = opcode >= 8;
        if (control && (!fin || size > 125)) return fail<F>(ErrorCode::ProtocolViolation, "trame de contrôle invalide");
        if (buffer_.size() < head + 4 + size) return R::success(std::nullopt);
        std::string payload = buffer_.substr(head + 4, static_cast<std::size_t>(size));
        for (std::size_t i = 0; i < payload.size(); ++i) payload[i] = static_cast<char>(payload[i] ^ buffer_[head + (i & 3)]);
        buffer_.erase(0, head + 4 + static_cast<std::size_t>(size));
        if (control) return R::success(WsFrame{opcode, std::move(payload)});
        if ((opcode == 0) == (opcode_ == 0) || opcode > 2) return fail<F>(ErrorCode::ProtocolViolation, "suite de trames invalide");
        if (opcode != 0) opcode_ = opcode;
        message_ += payload;
        if (fin) { WsFrame out{opcode_, std::move(message_)}; message_.clear(); opcode_ = 0; return R::success(std::move(out)); }
    }
}

Result<std::optional<WsFrame>> WebSocket::poll(std::size_t max_bytes) {
    for (;;) {
        auto frame = parse(max_bytes);
        if (!frame || frame.value()) return frame;
        std::array<std::uint8_t, 16 * 1024> chunk;
        auto got = stream_.try_read(chunk);
        if (!got) {
            if (got.error().code == ErrorCode::WouldBlock) return Result<std::optional<WsFrame>>::success(std::nullopt);
            return Result<std::optional<WsFrame>>::failure(got.error());
        }
        if (got.value() == 0) return fail<std::optional<WsFrame>>(ErrorCode::Disconnected, "fermé");
        buffer_.append(reinterpret_cast<const char*>(chunk.data()), got.value());
    }
}

Result<void> WebSocket::send(std::uint8_t opcode, std::string_view payload) {
    std::string frame;
    frame.push_back(static_cast<char>(0x80 | opcode));
    if (payload.size() < 126) frame.push_back(static_cast<char>(payload.size()));
    else {
        const int extra = payload.size() < 65536 ? 2 : 8;
        frame.push_back(static_cast<char>(extra == 2 ? 126 : 127));
        for (int i = extra - 1; i >= 0; --i) frame.push_back(static_cast<char>((static_cast<std::uint64_t>(payload.size()) >> (8 * i)) & 0xFF));
    }
    frame += payload;
    return stream_.write(frame, 20s);
}

} // namespace plpt::node
