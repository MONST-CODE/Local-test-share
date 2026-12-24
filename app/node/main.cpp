// DEVSKY — app/node/main.cpp — le mode terminal : la messagerie locale, et
// l'envoi direct de fichiers depuis le terminal. Sous Windows, il fait partie du
// seul programme DEVSKY.exe (voir app/window/main.cpp) ; ailleurs, c'est `devsky`.
//
//   devsky --terminal            ouvre la messagerie de cet ordinateur (Windows : sans fenêtre)
//   devsky recevoir [dossier]    prépare une réception et affiche le ticket
//   devsky envoyer <ticket> <fichier ou dossier>…
//   devsky relais                relaie des envois (réseau local seulement, pour l'instant)
#include <algorithm>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#else
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "engine/core/product.hpp"
#include "engine/node/node.hpp"
#include "engine/transfer/relay.hpp"
#include "engine/transfer/transfer.hpp"

namespace fs = std::filesystem;
using namespace plpt;
using namespace std::chrono_literals;

namespace {
std::atomic<bool> quit{false};

fs::path from_utf8(const std::string& text) { return fs::path(std::u8string(text.begin(), text.end())); }
std::string to_utf8(const fs::path& path) { const auto text = path.u8string(); return {text.begin(), text.end()}; }

#ifdef _WIN32
std::string narrow(const wchar_t* text) {
    const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string out(static_cast<std::size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
    return out;
}
BOOL WINAPI on_console(DWORD) { quit = true; Sleep(4000); return TRUE; } // laisse le temps de fermer proprement.
#else
void on_signal(int) { quit = true; }
#endif

fs::path environment(const char* name) {
#ifdef _WIN32
    std::wstring key(name, name + std::char_traits<char>::length(name));
    const wchar_t* value = _wgetenv(key.c_str());
#else
    const char* value = std::getenv(name);
#endif
    return value ? fs::path(value) : fs::path();
}
fs::path home() {
#ifdef _WIN32
    return environment("USERPROFILE");
#else
    return environment("HOME");
#endif
}
// Le dossier d'avant le changement de nom (LDEVLINK237) est repris tel quel.
fs::path adopt(const fs::path& fresh, const fs::path& old) {
    std::error_code ec;
    if (!fs::exists(fresh, ec) && fs::is_directory(old, ec)) fs::rename(old, fresh, ec);
    return fresh;
}
fs::path data_folder() {
#ifdef _WIN32
    return adopt(environment("LOCALAPPDATA") / "DEVSKY", environment("LOCALAPPDATA") / "LDEVLINK237");
#else
    const fs::path base = environment("XDG_DATA_HOME"), root = base.empty() ? home() / ".local" / "share" : base;
    return adopt(root / "devsky", root / "ldevlink237");
#endif
}

void open_browser(const std::string& url) {
#ifdef _WIN32
    const std::wstring wide(url.begin(), url.end()); // adresse produite par nous : ASCII.
    ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
    const pid_t child = fork();
    if (child == 0) {
        if (fork() == 0) { execlp("xdg-open", "xdg-open", url.c_str(), static_cast<char*>(nullptr)); }
        _exit(0);
    }
    if (child > 0) { int status = 0; waitpid(child, &status, 0); }
#endif
}

void open_folder(const fs::path& folder) {
#ifdef _WIN32
    ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
#else
    open_browser(folder.string());
#endif
}

std::string human(double bytes) {
    char out[48];
    if (bytes >= 1e9) std::snprintf(out, sizeof out, "%.2f Go", bytes / 1e9);
    else if (bytes >= 1e6) std::snprintf(out, sizeof out, "%.1f Mo", bytes / 1e6);
    else std::snprintf(out, sizeof out, "%.0f Ko", bytes / 1e3);
    return out;
}
// Un nom reçu ne doit pas pouvoir piloter le terminal (séquences d'échappement).
std::string printable(std::string text) {
    for (char& c : text) if (static_cast<unsigned char>(c) < 32 || c == 127) c = '?';
    return text;
}
void show(const transfer::Progress& p) {
    const double part = p.total_bytes ? 100.0 * static_cast<double>(p.done_bytes) / static_cast<double>(p.total_bytes) : 0;
    std::printf("\r  %5.1f %%   %s sur %s   %s/s        ", part, human(static_cast<double>(p.done_bytes)).c_str(),
                human(static_cast<double>(p.total_bytes)).c_str(), human(p.bytes_per_second()).c_str());
    std::fflush(stdout);
}

int help() {
    std::printf(
        "DEVSKY %.*s\n\n"
        "  devsky                          ouvrir la messagerie (Windows : dans sa fenêtre)\n"
        "  devsky --terminal               ouvrir la messagerie depuis ce terminal, sans fenêtre\n"
        "  devsky recevoir [dossier]       préparer une réception et afficher un ticket\n"
        "  devsky envoyer <ticket> <...>   envoyer des fichiers ou des dossiers\n"
        "  devsky relais                   relayer des envois (mode en ligne verrouillé : réseau local)\n"
        "  devsky version\n\n"
        "Options de la messagerie\n"
        "  --donnees <dossier>    où garder les messages (défaut : dossier de l'utilisateur)\n"
        "  --port <n>             port local (défaut 23700 ; réseau : le suivant)\n"
        "  --adresse <ip>         adresse du réseau local à utiliser\n"
        "  --sans-navigateur      ne pas ouvrir le navigateur\n"
        "Options de l'envoi\n"
        "  --flux <1-16>          connexions en parallèle (défaut 4)\n"
        "  --economie             petits blocs, une seule connexion : réseau mobile\n"
        "  --limite <Mo/s>        plafonner le débit\n"
        "  --relais <ip:port>     recevoir par un relais au lieu d'une connexion directe\n",
        static_cast<int>(devlink::kProductVersion.size()), devlink::kProductVersion.data());
    return 0;
}
int fail(const std::string& text) { std::fprintf(stderr, "Erreur : %s\n", text.c_str()); return 1; }

struct Options {
    std::vector<std::string> words;
    fs::path data, web, follow;
    IpAddress address, relay;
    Port relay_port{};
    unsigned port = 23700, streams = 4;
    double limit = 0;
    bool browser = true, economy = false, yes = false;
};

int serve(const Options& o) {
    node::NodeConfig config;
    config.data = o.data.empty() ? data_folder() : o.data;
    const fs::path downloads = home() / "Downloads";
    std::error_code ec;
    config.downloads = o.data.empty() ? (fs::is_directory(downloads, ec) ? downloads : home()) / "DEVSKY" : o.data / "recus";
    config.lan = o.address;
    config.local_port = Port{static_cast<std::uint16_t>(o.port)};
    config.lan_port = Port{static_cast<std::uint16_t>(o.port ? o.port + 1 : 0)};
    config.web = o.web;
    if (!o.follow.empty()) {
        config.find_lan = [file = o.follow] {
            std::ifstream in(file);
            std::string text;
            in >> text;
            auto ip = IpAddress::parse(text);
            return ip ? ip.value() : IpAddress{};
        };
        config.watch_every = 200ms;
    }
    config.open_folder = open_folder;
    node::Node node(config);
    if (auto started = node.start(); !started) return fail(started.error().message);
    const std::string link = node.owner_link();
    std::printf("DEVSKY est ouvert.\n\n  Sur cet ordinateur : %s\n", link.c_str());
    if (const auto origin = node.lan_origin(); !origin.empty()) std::printf("  Sur le réseau      : %s\n  Empreinte          : %s\n", origin.c_str(), node.fingerprint().c_str());
    else std::printf("  Réseau local       : %s\n", node.lan_note().c_str());
    if (!node.start_note().empty()) std::printf("  Sauvegarde         : %s\n", node.start_note().c_str());
    std::printf("\nLe premier lien ouvre TON compte, une seule fois : ne l'envoie à personne.\nPour inviter, utilise « Inviter quelqu'un » dans l'application. Ctrl+C pour fermer.\n");
    std::fflush(stdout);
    if (o.browser) open_browser(link);
    while (!quit) std::this_thread::sleep_for(100ms);
    node.stop();
    return 0;
}

int receive(const Options& o) {
    transfer::ReceiverConfig config;
    config.folder = o.words.size() > 1 ? from_utf8(o.words[1]) : fs::current_path();
    config.bind = o.address;
    config.relay = o.relay;
    config.relay_port = o.relay_port;
    config.accept = [&](const transfer::Offer& offer) {
        std::printf("\n%s veut envoyer %zu fichier(s), %s :\n", printable(offer.sender).c_str(), offer.files.size(), human(static_cast<double>(offer.total_bytes())).c_str());
        for (std::size_t i = 0; i < std::min<std::size_t>(offer.files.size(), 10); ++i) std::printf("  %s\n", printable(offer.files[i].path).c_str());
        if (offer.files.size() > 10) std::printf("  … et %zu autres\n", offer.files.size() - 10);
        if (o.yes) return true;
        std::printf("Accepter ? [o/N] ");
        std::fflush(stdout);
        std::string answer;
        return std::getline(std::cin, answer) && !answer.empty() && (answer[0] == 'o' || answer[0] == 'O' || answer[0] == 'y');
    };
    transfer::Receiver receiver(config);
    auto ticket = receiver.start();
    if (!ticket) return fail(ticket.error().message);
    std::printf("En attente dans : %s\n\nSur l'autre ordinateur :\n\n  devsky envoyer %s <fichier>\n\n", to_utf8(config.folder).c_str(), ticket.value().text().c_str());
    std::fflush(stdout);
    bool finished = false;
    while (!quit && !(finished = receiver.wait_finished(200ms))) if (const auto s = receiver.status(); s.progress.moved_bytes) show(s.progress);
    const auto status = receiver.status();
    receiver.stop();
    if (!finished) return fail(status.last_error.empty() ? "réception arrêtée" : status.last_error);
    show(status.progress);
    std::printf("\nReçu et vérifié :\n");
    for (std::size_t i = 0; i < std::min<std::size_t>(status.files.size(), 20); ++i) std::printf("  %s\n", printable(to_utf8(status.files[i].path)).c_str());
    return 0;
}

int send(const Options& o) {
    if (o.words.size() < 3) return fail("il faut un ticket puis au moins un fichier");
    auto ticket = transfer::Ticket::parse(o.words[1]);
    if (!ticket) return fail(ticket.error().message);
    std::vector<fs::path> sources;
    for (std::size_t i = 2; i < o.words.size(); ++i) sources.push_back(from_utf8(o.words[i]));
    transfer::SendOptions options;
    options.streams = o.streams;
    options.economy = o.economy;
    options.bytes_per_second = static_cast<std::uint64_t>(o.limit * 1e6);
    transfer::Sender sender(options);
    std::atomic<bool> over{false};
    std::jthread screen([&] { while (!over) { if (quit) sender.cancel(); if (sender.progress().moved_bytes) show(sender.progress()); std::this_thread::sleep_for(200ms); } });
    std::printf("Connexion… la personne en face doit accepter.\n");
    auto sent = sender.send(ticket.value(), sources);
    over = true;
    screen.join();
    if (!sent) { std::printf("\n"); return fail(sent.error().message); }
    show(sent.value().progress);
    std::printf("\nEnvoyé et vérifié.\n");
    return 0;
}

int relay(const Options& o) {
    transfer::Relay relay;
    auto bind = resolve_bind_address(o.address, IpFamily::Ipv4);
    if (!bind) return fail(bind.error().message);
    auto port = relay.start(bind.value().address, Port{static_cast<std::uint16_t>(o.port == 23700 ? 23790 : o.port)});
    if (!port) return fail(port.error().message);
    std::printf("Relais ouvert sur %s (réseau local seulement).\nIl recopie des octets chiffrés qu'il ne peut pas lire. Ctrl+C pour fermer.\n", bind.value().address.display(port.value()).c_str());
    std::fflush(stdout);
    while (!quit) std::this_thread::sleep_for(100ms);
    relay.stop();
    const auto s = relay.stats();
    std::printf("%llu liaisons, %s relayés, %llu refus.\n", static_cast<unsigned long long>(s.pairs), human(static_cast<double>(s.bytes)).c_str(), static_cast<unsigned long long>(s.refused));
    return 0;
}

int run(const std::vector<std::string>& args) {
    Options o;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        const bool more = i + 1 < args.size();
        try {
            if (a == "--help" || a == "-h" || a == "aide" || a == "help") return help();
            else if (a == "--version" || a == "version") { std::printf("%.*s %.*s\n", static_cast<int>(devlink::kProductName.size()), devlink::kProductName.data(), static_cast<int>(devlink::kProductVersion.size()), devlink::kProductVersion.data()); return 0; }
            else if (a == "--sans-navigateur") o.browser = false;
            else if (a == "--terminal") {} // Windows : choisit ce mode plutôt que la fenêtre.
            else if (a == "--economie") o.economy = true;
            else if (a == "--oui") o.yes = true;
            else if (a == "--donnees" && more) o.data = from_utf8(args[++i]);
            else if (a == "--suivre" && more) o.follow = from_utf8(args[++i]); // tests : adresse lue dans un fichier.
            else if (a == "--web" && more) o.web = from_utf8(args[++i]);
            else if (a == "--port" && more) o.port = static_cast<unsigned>(std::stoul(args[++i]));
            else if (a == "--flux" && more) o.streams = static_cast<unsigned>(std::stoul(args[++i]));
            else if (a == "--limite" && more) o.limit = std::stod(args[++i]);
            else if (a == "--adresse" && more) { auto ip = IpAddress::parse(args[++i]); if (!ip) return fail(ip.error().message); o.address = ip.value(); }
            else if (a == "--relais" && more) { const std::string& where = args[++i]; const auto colon = where.rfind(':'); if (colon == std::string::npos) return fail("relais attendu : ip:port"); auto ip = IpAddress::parse(where.substr(0, colon)); const auto n = std::stoul(where.substr(colon + 1)); if (!ip || n == 0 || n > 65535) return fail("relais attendu : ip:port"); o.relay = ip.value(); o.relay_port = Port{static_cast<std::uint16_t>(n)}; }
            else if (a.starts_with("--")) return fail("option inconnue ou incomplète : " + a + " (voir « devsky aide »)");
            else o.words.push_back(a);
        } catch (const std::exception&) { return fail("valeur incorrecte pour " + a); }
    }
    if (o.port > 65534 || o.streams < 1 || o.streams > transfer::kMaxStreams || o.limit < 0 || o.limit > 1e6) return fail("valeur hors limites");
    const std::string verb = o.words.empty() ? "ouvrir" : o.words[0];
    if (verb == "ouvrir") return serve(o);
    if (verb == "recevoir" || verb == "receive") return receive(o);
    if (verb == "envoyer" || verb == "send") return send(o);
    if (verb == "relais") return relay(o);
    return fail("commande inconnue : " + verb + " (voir « devsky aide »)");
}
} // namespace

#ifdef _WIN32
int devsky_terminal() { // appelé par DEVSKY.exe (app/window/main.cpp).
    std::vector<std::string> args;
    SetConsoleOutputCP(CP_UTF8);
    int count = 0;
    if (LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &count)) { for (int i = 1; i < count; ++i) args.push_back(narrow(wide[i])); LocalFree(wide); }
    SetConsoleCtrlHandler(on_console, TRUE);
    return run(args);
}
#else
int main(int argc, char** argv) {
    std::vector<std::string> args;
    args.assign(argv + 1, argv + argc);
    std::signal(SIGINT, on_signal);
    std::signal(SIGTERM, on_signal);
    std::signal(SIGPIPE, SIG_IGN);
    return run(args);
}
#endif
