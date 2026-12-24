// DEVSKY — engine/node/vault.cpp
#include "vault.hpp"

#include <algorithm>
#include <fstream>
#include <vector>

#include "../browser/cdp_json.hpp"
#include "../core/mac.hpp"
#include "../core/random.hpp"
#include "../net/transport.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace plpt::node {
namespace fs = std::filesystem;
namespace {

// Types opaques d'OpenSSL : seuls les pointeurs circulent.
struct CipherCtx;
struct Cipher;
struct Evp {
    CipherCtx* (*ctx_new)() = nullptr;
    void (*ctx_free)(CipherCtx*) = nullptr;
    const Cipher* (*gcm)() = nullptr;
    const Cipher* (*ctr)() = nullptr;
    int (*enc_init)(CipherCtx*, const Cipher*, void*, const unsigned char*, const unsigned char*) = nullptr;
    int (*enc_update)(CipherCtx*, unsigned char*, int*, const unsigned char*, int) = nullptr;
    int (*enc_final)(CipherCtx*, unsigned char*, int*) = nullptr;
    int (*dec_init)(CipherCtx*, const Cipher*, void*, const unsigned char*, const unsigned char*) = nullptr;
    int (*dec_update)(CipherCtx*, unsigned char*, int*, const unsigned char*, int) = nullptr;
    int (*dec_final)(CipherCtx*, unsigned char*, int*) = nullptr;
    int (*ctrl)(CipherCtx*, int, int, void*) = nullptr;
    bool ready = false;
};
constexpr int kGcmGetTag = 0x10, kGcmSetTag = 0x11;

const Evp& evp() {
    static const Evp api = [] {
        Evp e;
        const auto bind = [](auto& slot, const char* name) { slot = reinterpret_cast<std::remove_reference_t<decltype(slot)>>(net::openssl_symbol(name)); return slot != nullptr; };
        e.ready = bind(e.ctx_new, "EVP_CIPHER_CTX_new") && bind(e.ctx_free, "EVP_CIPHER_CTX_free") && bind(e.gcm, "EVP_aes_256_gcm") && bind(e.ctr, "EVP_aes_256_ctr")
            && bind(e.enc_init, "EVP_EncryptInit_ex") && bind(e.enc_update, "EVP_EncryptUpdate") && bind(e.enc_final, "EVP_EncryptFinal_ex")
            && bind(e.dec_init, "EVP_DecryptInit_ex") && bind(e.dec_update, "EVP_DecryptUpdate") && bind(e.dec_final, "EVP_DecryptFinal_ex") && bind(e.ctrl, "EVP_CIPHER_CTX_ctrl");
        return e;
    }();
    return api;
}

struct Ctx {
    CipherCtx* p = evp().ctx_new();
    ~Ctx() { if (p != nullptr) evp().ctx_free(p); }
    Ctx() = default;
    Ctx(const Ctx&) = delete;
    Ctx& operator=(const Ctx&) = delete;
};

std::array<std::uint8_t, 32> derive(const std::array<std::uint8_t, 32>& master, std::string_view label) {
    std::array<std::uint8_t, 32> out{};
    if (auto mac = hmac_sha256(master, std::span(reinterpret_cast<const std::uint8_t*>(label.data()), label.size())); mac && mac.value().size() == 32)
        std::copy(mac.value().begin(), mac.value().end(), out.begin());
    return out;
}

template <typename T> Result<T> fail(ErrorCode code, std::string text) { return Result<T>::failure({code, std::move(text), "coffre"}); }

#ifdef _WIN32
// DPAPI chargée à l'usage, depuis le dossier système seulement.
struct Blob { DWORD size; BYTE* data; };
using Protect = BOOL(WINAPI*)(Blob*, LPCWSTR, Blob*, PVOID, PVOID, DWORD, Blob*);
std::optional<std::vector<std::uint8_t>> dpapi(std::span<const std::uint8_t> in, bool protect) {
    static HMODULE lib = LoadLibraryExW(L"crypt32.dll", nullptr, 0x00000800 /* LOAD_LIBRARY_SEARCH_SYSTEM32 */);
    if (lib == nullptr) return std::nullopt;
    const auto fn = reinterpret_cast<Protect>(reinterpret_cast<void*>(GetProcAddress(lib, protect ? "CryptProtectData" : "CryptUnprotectData")));
    if (fn == nullptr) return std::nullopt;
    std::vector<std::uint8_t> copy(in.begin(), in.end());
    Blob source{static_cast<DWORD>(copy.size()), copy.data()}, out{0, nullptr};
    if (!fn(&source, protect ? L"DEVSKY" : nullptr, nullptr, nullptr, nullptr, 0x1 /* UI_FORBIDDEN */, &out)) return std::nullopt;
    std::vector<std::uint8_t> result(out.data, out.data + out.size);
    SecureZeroMemory(out.data, out.size);
    LocalFree(out.data);
    return result;
}
#endif

} // namespace

std::string base64_encode(std::span<const std::uint8_t> d) {
    static constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve((d.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < d.size(); i += 3) {
        const std::uint32_t n = static_cast<std::uint32_t>(d[i]) << 16 | (i + 1 < d.size() ? static_cast<std::uint32_t>(d[i + 1]) << 8 : 0u) | (i + 2 < d.size() ? d[i + 2] : 0u);
        out.push_back(kAlphabet[n >> 18 & 63]);
        out.push_back(kAlphabet[n >> 12 & 63]);
        out.push_back(i + 1 < d.size() ? kAlphabet[n >> 6 & 63] : '=');
        out.push_back(i + 2 < d.size() ? kAlphabet[n & 63] : '=');
    }
    return out;
}

namespace {
Result<void> write_key(const fs::path& path, std::span<const std::uint8_t> bytes) {
    const fs::path temp = fs::path(path).concat(".tmp");
    {
        std::ofstream file(temp, std::ios::binary | std::ios::trunc);
        file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!file.flush()) return fail<void>(ErrorCode::IoError, "Clé des données impossible à écrire.");
    }
    std::error_code ec;
#ifndef _WIN32
    fs::permissions(temp, fs::perms::owner_read | fs::perms::owner_write, ec);
#endif
    fs::rename(temp, path, ec);
    if (ec) return fail<void>(ErrorCode::IoError, "Clé des données impossible à enregistrer.");
    return Result<void>::success();
}

// Ce qui est écrit sur le disque pour une clé : DPAPI sous Windows, la clé seule ailleurs.
std::optional<std::vector<std::uint8_t>> protected_form(std::span<const std::uint8_t> key) {
#ifdef _WIN32
    const auto sealed = dpapi(key, true);
    if (!sealed) return std::nullopt;
    std::vector<std::uint8_t> out{'D', 'P', 'A', '1'};
    out.insert(out.end(), sealed->begin(), sealed->end());
#else
    std::vector<std::uint8_t> out{'R', 'A', 'W', '1'};
    out.insert(out.end(), key.begin(), key.end());
#endif
    return out;
}
} // namespace

Result<void> Vault::export_key(const fs::path& folder) const {
    if (!on_) return Result<void>::success();
    std::vector<std::uint8_t> out{'R', 'A', 'W', '1'};
    out.insert(out.end(), master_.begin(), master_.end());
    auto done = write_key(folder / "cle.ldv", out);
    std::fill(out.begin(), out.end(), 0);
    return done;
}

Result<Vault> Vault::open(const fs::path& folder, bool own) {
    Vault v;
    if (folder.empty() || !evp().ready) return Result<Vault>::success(v);
    const fs::path path = folder / "cle.ldv";
    std::vector<std::uint8_t> stored;
    {
        std::ifstream in(path, std::ios::binary);
        if (in) stored.assign(std::istreambuf_iterator<char>(in), {});
    }
    std::array<std::uint8_t, 32> key{};
    const std::string_view head = stored.size() >= 4 ? std::string_view(reinterpret_cast<const char*>(stored.data()), 4) : std::string_view();
    if (!stored.empty()) {
        const auto body = std::span<const std::uint8_t>(stored).subspan(std::min<std::size_t>(4, stored.size()));
        if (head == "RAW1" && body.size() == 32) {
            std::copy(body.begin(), body.end(), key.begin());
            v.protection_ = "fichier 0600";
#ifdef _WIN32
            if (own) { // restaurée depuis une sauvegarde : de nouveau liée à ce compte Windows.
                const auto out = protected_form(key);
                if (out && write_key(path, *out)) v.protection_ = "DPAPI";
            }
#endif
        }
#ifdef _WIN32
        else if (head == "DPA1") {
            const auto plain = dpapi(body, false);
            if (!plain || plain->size() != 32) return fail<Vault>(ErrorCode::PermissionDenied, "Ces données sont chiffrées pour un autre compte Windows. Ouvre DEVSKY depuis le compte qui l'a installé.");
            std::copy(plain->begin(), plain->end(), key.begin());
            v.protection_ = "DPAPI";
        }
#endif
        else return fail<Vault>(ErrorCode::InvalidState, "La clé des données est abîmée : les messages ne peuvent pas être relus.");
    } else if (!own) {
        return Result<Vault>::success(v); // sauvegarde d'une version sans chiffrement.
    } else {
        if (!SecureRandom{}.fill(key)) return fail<Vault>(ErrorCode::PlatformError, "Aléa indisponible.");
        const auto out = protected_form(key);
        if (!out) return fail<Vault>(ErrorCode::PlatformError, "Windows refuse de protéger la clé des données (DPAPI).");
        if (auto put = write_key(path, *out); !put) return Result<Vault>::failure(put.error());
#ifdef _WIN32
        v.protection_ = "DPAPI";
#else
        v.protection_ = "fichier 0600";
#endif
    }
    v.master_ = key;
    v.journal_ = derive(key, "devsky journal v1");
    std::fill(key.begin(), key.end(), 0);
    v.on_ = true;
    return Result<Vault>::success(v);
}

std::string Vault::seal_line(std::string_view plain) const {
    if (!on_) return std::string(plain);
    std::vector<std::uint8_t> out(12 + plain.size() + 16);
    if (!SecureRandom{}.fill(std::span(out).first(12))) return {};
    Ctx c;
    int n = 0, tail = 0;
    if (c.p == nullptr || evp().enc_init(c.p, evp().gcm(), nullptr, journal_.data(), out.data()) != 1
        || evp().enc_update(c.p, out.data() + 12, &n, reinterpret_cast<const unsigned char*>(plain.data()), static_cast<int>(plain.size())) != 1
        || evp().enc_final(c.p, out.data() + 12 + n, &tail) != 1 || evp().ctrl(c.p, kGcmGetTag, 16, out.data() + 12 + plain.size()) != 1) return {};
    return "~" + base64_encode(out);
}

std::optional<std::string> Vault::open_line(std::string_view line) const {
    if (!on_ || !sealed_line(line)) return std::nullopt;
    const auto raw = browser::cdp::base64_decode(line.substr(1), line.size());
    if (!raw || raw->size() < 12 + 16) return std::nullopt;
    const std::size_t size = raw->size() - 12 - 16;
    std::string out(size, '\0');
    std::array<std::uint8_t, 16> tag{};
    std::copy(raw->end() - 16, raw->end(), tag.begin());
    Ctx c;
    int n = 0, tail = 0;
    if (c.p == nullptr || evp().dec_init(c.p, evp().gcm(), nullptr, journal_.data(), raw->data()) != 1
        || evp().dec_update(c.p, reinterpret_cast<unsigned char*>(out.data()), &n, raw->data() + 12, static_cast<int>(size)) != 1
        || evp().ctrl(c.p, kGcmSetTag, 16, tag.data()) != 1 || evp().dec_final(c.p, reinterpret_cast<unsigned char*>(out.data()) + n, &tail) != 1) return std::nullopt;
    return out;
}

FileKey Vault::file_key(std::uint64_t physical) const { return derive(master_, "devsky fichier " + std::to_string(physical)); }

bool Vault::crypt(const FileKey& key, std::uint64_t offset, std::span<std::uint8_t> data) {
    if (data.empty()) return true;
    if (!evp().ready) return false;
    // Compteur de 128 bits : 8 octets nuls puis le numéro de bloc de 16 octets.
    std::array<std::uint8_t, 16> iv{};
    const std::uint64_t block = offset / 16;
    for (int i = 0; i < 8; ++i) iv[static_cast<std::size_t>(15 - i)] = static_cast<std::uint8_t>(block >> (8 * i));
    Ctx c;
    if (c.p == nullptr || evp().enc_init(c.p, evp().ctr(), nullptr, key.data(), iv.data()) != 1) return false;
    int n = 0;
    std::array<std::uint8_t, 16> skip{};
    if (const auto partial = static_cast<int>(offset % 16); partial != 0 && evp().enc_update(c.p, skip.data(), &n, skip.data(), partial) != 1) return false;
    for (std::size_t at = 0; at < data.size();) {
        const int part = static_cast<int>(std::min<std::size_t>(data.size() - at, 1 << 24));
        if (evp().enc_update(c.p, data.data() + at, &n, data.data() + at, part) != 1 || n != part) return false;
        at += static_cast<std::size_t>(part);
    }
    return true;
}

} // namespace plpt::node
