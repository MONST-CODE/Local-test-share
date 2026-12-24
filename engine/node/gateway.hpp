#pragma once
// LDEVLINK237 — engine/node/gateway.hpp — passerelle de partage d'une application.
//
// Les invités ouvrent UNE adresse. L'application partagée peut elle-même appeler
// d'autres ports (« http://localhost:5400/api ») : sur le téléphone de l'invité,
// « localhost » désigne le téléphone, donc l'appel échouerait. La passerelle
// ajoute à chaque page un petit script qui réécrit ces appels vers
// « /__ldv/p/5400/… » ; elle les transmet au bon port, si le propriétaire l'a
// autorisé. Un port inconnu est signalé au propriétaire, jamais ouvert seul.
//
// L'accès passe par un ticket à usage unique échangé contre un cookie HttpOnly
// propre à ce partage ; ce cookie n'est jamais transmis à l'application.
#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>

#include "http.hpp"

namespace plpt::node {

class Gateway {
public:
    struct Feedback { std::uint64_t user = 0; std::string text, page, screen; int level = 0; };
    struct Config {
        IpAddress address;
        std::shared_ptr<TlsIdentity> identity;  // nul seulement sur la boucle locale (tests).
        std::uint16_t main_port = 0;
        std::string name;
        std::function<void(std::uint16_t)> on_wanted;       // port demandé, pas encore autorisé.
        std::function<bool(const Feedback&)> on_feedback;
        std::function<bool(std::uint64_t)> still_allowed;   // l'invité a-t-il toujours accès ?
    };
    explicit Gateway(Config config);
    ~Gateway();
    Gateway(const Gateway&) = delete;
    Gateway& operator=(const Gateway&) = delete;
    Result<void> start();
    void stop();
    // L'ordinateur a changé de réseau : même partage, nouvelle adresse. Invalide = réseau perdu.
    Result<void> move(const IpAddress& address);
    Port port() const { std::lock_guard lock(mutex_); return port_; }
    std::uint16_t main_port() const { return config_.main_port; }
    // Adresse personnelle, valable une fois pendant une minute.
    Result<std::string> open_url(std::uint64_t user);
    void allow(std::uint16_t port, bool on);
    std::set<std::uint16_t> allowed() const;
    std::set<std::uint16_t> wanted() const;
    std::size_t guests() const;
private:
    struct Pass { std::uint64_t user = 0; std::chrono::steady_clock::time_point until; };
    void serve(Stream& stream);
    bool forward(Stream& stream, HttpReader& reader, HttpHead& request, std::uint16_t port, const std::string& path);
    std::uint64_t session_of(const HttpHead& request) const;
    std::string origin() const;
    Result<void> listen(Port wanted); // moving_ tenu.
    Config config_;           // seule l'adresse change, serveur arrêté et sous mutex_.
    Port port_{};
    std::string cookie_;
    mutable std::mutex mutex_;
    std::mutex moving_;       // un seul arrêt ou déménagement à la fois.
    bool closed_ = false;
    std::map<std::string, Pass> tickets_, sessions_;
    std::set<std::uint16_t> allowed_, wanted_;
    HttpServer server_;
};

// Exposées pour les tests : elles lisent du texte venu du réseau.
std::string adapt_policy(std::string_view policy, std::string& nonce);
bool leaks_project(std::string_view target);

} // namespace plpt::node
