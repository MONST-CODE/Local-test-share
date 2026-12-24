// DEVSKY — engine/node/backup.cpp
#include "backup.hpp"

#include <algorithm>
#include <charconv>
#include <fstream>
#include <vector>

#include "../transfer/random_file.hpp"
#include "../transfer/safe_path.hpp"

namespace plpt::node {
namespace fs = std::filesystem;
using transfer::RandomFile;
namespace {

constexpr const char* kFolder = "DEVSKY-sauvegarde", *kOldFolder = "LDEVLINK237-sauvegarde";
constexpr const char* kMarker = "a-restaurer.txt";
constexpr std::size_t kChunk = 1 << 20;

template <typename T = void> Result<T> refuse(const char* text) { return Result<T>::failure({ErrorCode::IoError, text, "sauvegarde"}); }
Result<void> ok() { return Result<void>::success(); }

// Copie vers un nom provisoire, puis renomme : une coupure ne laisse jamais un
// fichier à moitié écrit sous son vrai nom.
Result<void> copy(const fs::path& from, const fs::path& to, std::uint64_t size, const std::atomic<bool>& stop, std::atomic<std::uint64_t>* done) {
    auto in = RandomFile::open_read(from);
    if (!in) return refuse("Un fichier à sauvegarder est illisible.");
    fs::path draft = to;
    draft += ".partiel";
    {
        auto out = RandomFile::open_write(draft);
        if (!out || !out.value().resize(0)) return refuse("Écriture impossible à cet endroit. Le disque est-il protégé ou débranché ?");
        std::vector<std::uint8_t> chunk(static_cast<std::size_t>(std::min<std::uint64_t>(size, kChunk)));
        for (std::uint64_t at = 0; at < size;) {
            if (stop) return refuse("Copie interrompue.");
            const auto part = std::span(chunk).first(static_cast<std::size_t>(std::min<std::uint64_t>(size - at, chunk.size())));
            if (!in.value().read_at(at, part)) return refuse("Un fichier à sauvegarder est illisible.");
            if (!out.value().write_at(at, part)) return refuse("Écriture interrompue. Le disque est peut-être plein ou débranché.");
            at += part.size();
            if (done) *done += part.size();
        }
        if (!out.value().flush()) return refuse("Écriture interrompue. Le disque est peut-être plein ou débranché.");
    }
    std::error_code ec;
    fs::rename(draft, to, ec);
    return ec ? refuse("Écriture impossible à cet endroit.") : ok();
}

bool same_bytes(const fs::path& a, const fs::path& b, std::uint64_t size) {
    auto x = RandomFile::open_read(a), y = RandomFile::open_read(b);
    if (!x || !y) return false;
    std::vector<std::uint8_t> p(kChunk), q(kChunk);
    for (std::uint64_t at = 0; at < size;) {
        const auto n = static_cast<std::size_t>(std::min<std::uint64_t>(size - at, kChunk));
        if (!x.value().read_at(at, std::span(p).first(n)) || !y.value().read_at(at, std::span(q).first(n))) return false;
        if (!std::equal(p.begin(), p.begin() + static_cast<std::ptrdiff_t>(n), q.begin())) return false;
        at += n;
    }
    return true;
}

// Les deux premières lignes contiennent l'empreinte aléatoire du premier appareil :
// deux groupes différents ne peuvent pas avoir les mêmes.
std::string beginning(const fs::path& journal) {
    std::ifstream in(journal, std::ios::binary);
    std::string a, b;
    std::getline(in, a);
    std::getline(in, b);
    return b.empty() ? std::string() : a + "\n" + b;
}

std::uint64_t file_id(const fs::path& path) { // « 12.lfe » (chiffré) ou « 12.bin » -> 12 ; autre nom -> 0.
    const std::string name = transfer::path_to_utf8(path.filename());
    std::uint64_t id = 0;
    const auto [end, bad] = std::from_chars(name.data(), name.data() + name.size(), id);
    const std::string_view rest(end, static_cast<std::size_t>(name.data() + name.size() - end));
    return bad == std::errc{} && (rest == ".lfe" || rest == ".bin") ? id : 0;
}

// Nom du fichier tel qu'il est rangé dans les données : chiffré depuis ADR-022.
std::string stored_name(const fs::path& data, std::uint64_t id) {
    std::error_code ec;
    const std::string sealed = std::to_string(id) + ".lfe";
    return fs::exists(data / "fichiers" / sealed, ec) ? sealed : std::to_string(id) + ".bin";
}

constexpr const char* kKey = "cle.ldv";

constexpr const char* kIdentity[] = {"certificat.der", "cle-privee.der"};

Result<void> copy_identity(const fs::path& from, const fs::path& to, const std::atomic<bool>& stop) {
    for (const char* name : kIdentity) {
        std::error_code ec;
        const auto size = fs::file_size(from / name, ec);
        if (ec) continue; // jamais ouvert au réseau : rien à garder.
        if (auto done = copy(from / name, to / name, size, stop, nullptr); !done) return done;
#ifndef _WIN32
        fs::permissions(to / name, fs::perms::owner_read | fs::perms::owner_write, ec);
#endif
    }
    return ok();
}

} // namespace

fs::path backup_home(const fs::path& chosen) {
    const fs::path clean = chosen.has_filename() ? chosen : chosen.parent_path();
    if (clean.filename() == kFolder || clean.filename() == kOldFolder) return clean;
    std::error_code ec; // sauvegarde faite avant le changement de nom : on continue dedans.
    return !fs::exists(chosen / kFolder, ec) && fs::is_directory(chosen / kOldFolder, ec) ? chosen / kOldFolder : chosen / kFolder;
}

Result<void> check_backup_place(const fs::path& data, const fs::path& chosen) {
    std::error_code ec;
    if (chosen.empty() || !chosen.is_absolute() || !fs::is_directory(chosen, ec)) return refuse("Ce dossier n'existe pas. Exemple : E:\\ pour une clé USB.");
    // Une sauvegarde rangée dans les données disparaîtrait avec elles.
    const fs::path inside = fs::weakly_canonical(data, ec), home = fs::weakly_canonical(backup_home(chosen), ec);
    const auto within = [](const fs::path& a, const fs::path& b) { return std::mismatch(a.begin(), a.end(), b.begin(), b.end()).first == a.end(); };
    if (ec || within(inside, home) || within(home, inside)) return refuse("Choisis un autre endroit que le dossier des messages, de préférence un autre disque.");
    return ok();
}

Result<BackupDone> write_backup(const fs::path& data, const Store::Snapshot& what, const fs::path& home, const std::atomic<bool>& stop, std::atomic<std::uint64_t>& done) {
    using R = Result<BackupDone>;
    std::error_code ec;
    const fs::path journal = home / "journal.jsonl", files = home / "fichiers";
    if (fs::exists(journal, ec)) {
        const auto there = fs::file_size(journal, ec);
        if (ec || beginning(journal) != beginning(data / "journal.jsonl")) return refuse<BackupDone>("Ce dossier contient déjà la sauvegarde d'un autre groupe. Choisis-en un autre.");
        if (there > what.journal) return refuse<BackupDone>("La sauvegarde de ce dossier est plus récente que tes messages actuels. Elle n'a pas été remplacée.");
        // Même origine, mais deux ordinateurs ont continué chacun de leur côté.
        if (!same_bytes(data / "journal.jsonl", journal, there)) return refuse<BackupDone>("Cette sauvegarde contient d'autres messages, écrits séparément depuis un autre ordinateur. Choisis un autre dossier.");
    }
    fs::create_directories(files, ec);
    if (ec) return refuse<BackupDone>("Écriture impossible à cet endroit. Le disque est-il protégé ou débranché ?");
#ifndef _WIN32
    fs::permissions(home, fs::perms::owner_all, ec);
#endif
    BackupDone out;
    std::vector<std::pair<std::uint64_t, std::uint64_t>> todo;
    std::uint64_t need = what.journal;
    for (const auto& [id, size] : what.files) {
        const std::string name = stored_name(data, id);
        if (const auto there = fs::file_size(files / name, ec); !ec && there == size) { ++out.files; continue; }
        if (const auto here = fs::file_size(data / "fichiers" / name, ec); ec || here != size) continue; // déjà perdu ici.
        todo.push_back({id, size});
        need += size;
    }
    if (const auto space = fs::space(home, ec); !ec && space.available < need + (std::uint64_t{8} << 20)) return refuse<BackupDone>("Il n'y a pas assez de place à cet endroit.");
    for (const auto& [id, size] : todo) {
        const std::string name = stored_name(data, id);
        if (auto put = copy(data / "fichiers" / name, files / name, size, stop, &done); !put) {
            if (!stop && !fs::exists(data / "fichiers" / name, ec)) continue; // supprimé entre-temps par son auteur.
            return R::failure(put.error());
        }
        ++out.files; ++out.copied; out.bytes += size;
    }
    if (auto put = copy_identity(data, home, stop); !put) return R::failure(put.error());
    // La clé voyage avec la sauvegarde : sans elle, rien ne se relirait sur un autre ordinateur.
    if (auto put = what.vault.export_key(home); !put) return R::failure(put.error());
    // Le journal en dernier : il ne parle que de fichiers déjà copiés. L'ancien reste à côté.
    const fs::path fresh = home / "journal.nouveau";
    if (auto put = copy(data / "journal.jsonl", fresh, what.journal, stop, &done); !put) return R::failure(put.error());
    if (!same_bytes(data / "journal.jsonl", fresh, what.journal)) return refuse<BackupDone>("La copie relue est différente. Ce disque est peut-être abîmé.");
    if (fs::exists(journal, ec)) fs::rename(journal, home / "journal-precedent.jsonl", ec);
    fs::rename(fresh, journal, ec);
    if (ec) return refuse<BackupDone>("Écriture impossible à cet endroit.");
    // Un fichier supprimé pour tout le monde ne doit pas survivre dans la copie.
    std::vector<fs::path> old;
    for (fs::directory_iterator it(files, ec), end; !ec && it != end; it.increment(ec))
        if (const auto id = file_id(it->path()); id != 0 && (what.files.count(id) == 0 || it->path().filename() != transfer::path_from_utf8(stored_name(data, id)))) old.push_back(it->path());
    for (const auto& path : old) fs::remove(path, ec);
    return R::success(out);
}

Result<Store::Summary> inspect_backup(const fs::path& home) {
    std::error_code ec;
    if (!fs::is_regular_file(home / "journal.jsonl", ec)) return refuse<Store::Summary>("Aucune sauvegarde DEVSKY dans ce dossier.");
    auto found = Store::inspect(home);
    if (!found) return found;
    if (found.value().owner.empty()) return refuse<Store::Summary>("Cette sauvegarde est vide ou abîmée.");
    return found;
}

Result<void> ask_restore(const fs::path& data, const fs::path& home) {
    std::ofstream out(data / kMarker, std::ios::binary | std::ios::trunc);
    out << transfer::path_to_utf8(home);
    out.close();
    return out ? ok() : refuse("Demande impossible à enregistrer.");
}

std::string apply_restore(const fs::path& data, std::int64_t now) {
    std::error_code ec;
    if (data.empty() || !fs::exists(data / kMarker, ec)) return {};
    auto lock = RandomFile::open_lock(data / "en-cours");
    if (!lock) return {}; // un autre programme tient ces données : Store::open le dira.
    std::string text;
    { std::ifstream in(data / kMarker, std::ios::binary); std::getline(in, text); }
    fs::remove(data / kMarker, ec); // une seule tentative : un échec ne doit pas bloquer chaque démarrage.
    const fs::path home = transfer::path_from_utf8(text), work = data / "restauration";
    const std::string kept = " Tes messages actuels n'ont pas changé.";
    const auto found = inspect_backup(home);
    if (!found) return "Restauration impossible : " + found.error().message + kept;
    const std::atomic<bool> never{false};
    fs::remove_all(work, ec); // reste d'un essai coupé ; ce dossier n'appartient qu'à nous.
    fs::create_directories(work / "fichiers", ec);
    const auto give_up = [&](const std::string& why) { std::error_code e; fs::remove_all(work, e); return "Restauration impossible : " + why + kept; };
    if (ec) return give_up("écriture refusée.");
    for (fs::directory_iterator it(home / "fichiers", ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code one;
        const auto size = it->file_size(one);
        if (one || file_id(it->path()) == 0) continue;
        if (auto put = copy(it->path(), work / "fichiers" / it->path().filename(), size, never, nullptr); !put) return give_up(put.error().message);
    }
    if (auto put = copy_identity(home, work, never); !put) return give_up(put.error().message);
    if (const auto key = fs::file_size(home / kKey, ec); !ec)
        if (auto put = copy(home / kKey, work / kKey, key, never, nullptr); !put) return give_up(put.error().message);
    const auto size = fs::file_size(home / "journal.jsonl", ec);
    if (auto put = copy(home / "journal.jsonl", work / "journal.jsonl", ec ? 0 : size, never, nullptr); !put) return give_up(put.error().message);
    if (const auto again = Store::inspect(work); !again || again.value().messages != found.value().messages) return give_up("la copie relue est différente.");
    // Tout est prêt et vérifié : on met l'ancien de côté, puis on installe.
    const fs::path aside = data / ("avant-restauration-" + std::to_string(now));
    fs::create_directories(aside, ec);
    const char* names[] = {"fichiers", kIdentity[0], kIdentity[1], kKey, "journal.jsonl"};
    std::vector<const char*> moved;
    const auto undo = [&] { for (const char* name : moved) { std::error_code e; if (fs::exists(data / name, e)) fs::rename(data / name, work / name, e); fs::rename(aside / name, data / name, e); } };
    for (const char* name : names) {
        if (!fs::exists(data / name, ec)) continue;
        fs::rename(data / name, aside / name, ec);
        if (ec) { undo(); return give_up("un fichier est utilisé par un autre programme."); }
        moved.push_back(name);
    }
    for (const char* name : names) {
        if (!fs::exists(work / name, ec)) continue;
        fs::rename(work / name, data / name, ec);
        if (ec) { undo(); return give_up("un fichier est utilisé par un autre programme."); }
    }
    fs::remove_all(work, ec);
    return "Sauvegarde restaurée. Les messages d'avant sont gardés dans « " + transfer::path_to_utf8(aside.filename()) + " ».";
}

} // namespace plpt::node
