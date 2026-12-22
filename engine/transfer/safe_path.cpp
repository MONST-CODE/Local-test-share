// LDEVLINK237 — engine/transfer/safe_path.cpp
#include "safe_path.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <system_error>

#include "../core/text.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace plpt::transfer {
namespace fs = std::filesystem;
namespace {

Result<void> refuse(const char* why) {
    return Result<void>::failure({ErrorCode::PermissionDenied, why, "chemin recu"});
}

bool reserved_name(std::string_view component) {
    std::string stem(component.substr(0, component.find('.')));
    while (!stem.empty() && stem.back() == ' ') stem.pop_back();
    std::transform(stem.begin(), stem.end(), stem.begin(),
        [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    static constexpr std::array<std::string_view, 6> kNames{"CON", "PRN", "AUX", "NUL", "CONIN$", "CONOUT$"};
    if (std::find(kNames.begin(), kNames.end(), stem) != kNames.end()) return true;
    if (stem.rfind("COM", 0) != 0 && stem.rfind("LPT", 0) != 0) return false;
    const std::string_view rest = std::string_view(stem).substr(3);
    // Windows réserve aussi les exposants ¹ ² ³ (UTF-8 : C2 B9, C2 B2, C2 B3).
    return (rest.size() == 1 && rest[0] >= '0' && rest[0] <= '9') ||
        rest == "\xC2\xB9" || rest == "\xC2\xB2" || rest == "\xC2\xB3";
}

bool is_link(const fs::path& path) {
#ifdef _WIN32
    // Couvre aussi les jonctions, que std::filesystem ne dit pas être des liens.
    const DWORD attributes = ::GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
    std::error_code ec;
    return fs::is_symlink(fs::symlink_status(path, ec));
#endif
}

} // namespace

fs::path path_from_utf8(std::string_view text) {
    return fs::path(std::u8string(text.begin(), text.end()));
}
std::string path_to_utf8(const fs::path& path) {
    const std::u8string text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}

Result<void> validate_relative_path(std::string_view path) {
    if (path.empty() || path.size() > kMaxPathBytes) return refuse("chemin vide ou trop long");
    if (!valid_text(path)) return refuse("chemin illisible");
    std::size_t depth = 0, start = 0;
    while (start <= path.size()) {
        const std::size_t slash = std::min(path.find('/', start), path.size());
        const std::string_view part = path.substr(start, slash - start);
        if (part.empty() || part.size() > kMaxComponentBytes) return refuse("nom vide ou trop long");
        if (part == "." || part == "..") return refuse("remontée de dossier");
        if (part.back() == '.' || part.back() == ' ' || part.front() == ' ') return refuse("nom ambigu");
        for (const unsigned char c : part) {
            if (c < 0x20 || c == 0x7F || std::string_view("\\:*?\"<>|").find(static_cast<char>(c)) != std::string_view::npos)
                return refuse("caractère interdit");
        }
        // Caractères de direction Unicode : « photo[RLO]gpj.exe » s'affiche « photoexe.jpg ».
        for (std::size_t i = 0; i + 2 < part.size(); ++i) {
            const auto a = static_cast<unsigned char>(part[i]), b = static_cast<unsigned char>(part[i + 1]),
                c = static_cast<unsigned char>(part[i + 2]);
            if (a == 0xE2 && ((b == 0x80 && ((c >= 0xAA && c <= 0xAE) || c == 0x8E || c == 0x8F)) ||
                    (b == 0x81 && c >= 0xA6 && c <= 0xA9)))
                return refuse("caractère de direction trompeur");
        }
        if (reserved_name(part)) return refuse("nom réservé par Windows");
        if (++depth > kMaxPathDepth) return refuse("trop de sous-dossiers");
        start = slash + 1;
    }
    return Result<void>::success();
}

fs::path unused_name(const fs::path& wanted) {
    std::error_code ec;
    if (!fs::exists(fs::symlink_status(wanted, ec))) return wanted;
    const fs::path parent = wanted.parent_path();
    const std::string stem = path_to_utf8(wanted.stem()), extension = path_to_utf8(wanted.extension());
    for (unsigned n = 2;; ++n) {
        fs::path candidate = parent / path_from_utf8(stem + " (" + std::to_string(n) + ")" + extension);
        if (!fs::exists(fs::symlink_status(candidate, ec))) return candidate;
    }
}

Result<void> create_parents(const fs::path& root, std::string_view relative) {
    fs::path current = root;
    std::size_t start = 0;
    for (;;) {
        const std::size_t slash = relative.find('/', start);
        if (slash == std::string_view::npos) return Result<void>::success();
        current /= path_from_utf8(relative.substr(start, slash - start));
        std::error_code ec;
        fs::create_directory(current, ec);
        if (is_link(current)) return refuse("dossier remplacé par un lien");
        if (!fs::is_directory(current, ec)) {
            return Result<void>::failure({ErrorCode::IoError, "dossier impossible à créer", "chemin recu", ec.value()});
        }
        start = slash + 1;
    }
}

void mark_from_network(const fs::path& path) {
#ifdef _WIN32
    const std::wstring stream = path.wstring() + L":Zone.Identifier";
    const HANDLE file = ::CreateFileW(stream.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return; // FAT32/exFAT : pas de flux, rien à marquer.
    static constexpr char kText[] = "[ZoneTransfer]\r\nZoneId=3\r\n";
    DWORD written = 0;
    ::WriteFile(file, kText, sizeof(kText) - 1, &written, nullptr);
    ::CloseHandle(file);
#else
    (void)path;
#endif
}

} // namespace plpt::transfer
