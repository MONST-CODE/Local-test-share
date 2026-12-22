// LDEVLINK237 — engine/node/local_services.cpp
#include "local_services.hpp"

#include <algorithm>
#include <map>
#include <set>

#include "../platform/native.hpp"

namespace plpt::node {
namespace {

std::string bare(std::string name) {
    for (char& c : name) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    if (name.size() > 4 && name.ends_with(".exe")) name.resize(name.size() - 4);
    return name;
}
bool one_of(const std::string& name, std::initializer_list<std::string_view> all) { return std::find(all.begin(), all.end(), name) != all.end(); }

bool data_process(const std::string& n) {
    return one_of(n, {"postgres", "postmaster", "mysqld", "mariadbd", "mongod", "mongos", "redis-server", "memurai", "valkey-server", "sqlservr", "oracle", "memcached",
        "rabbitmq-server", "epmd", "erl", "beam.smp", "elasticsearch", "cassandra", "influxd", "clickhouse-server", "etcd", "nats-server"});
}
bool web_process(const std::string& n) {
    return n.starts_with("node") || n.starts_with("python") || n.starts_with("php") || n.starts_with("ruby") || n.starts_with("java") || n.starts_with("dotnet") ||
        one_of(n, {"bun", "deno", "go", "cargo", "nginx", "httpd", "caddy", "uvicorn", "gunicorn", "hugo", "devlink-demo", "devlink-demo-service", "demo_service"});
}
bool shell(const std::string& n) { return one_of(n, {"cmd", "powershell", "pwsh", "bash", "sh", "zsh", "fish", "conhost", "mintty", "make"}); }
// Au-dessus : le bureau, l'éditeur ou le système, pas le projet.
bool boundary(const std::string& n) {
    return one_of(n, {"explorer", "windowsterminal", "openconsole", "code", "cursor", "devenv", "idea64", "webstorm64", "services", "svchost", "wininit", "winlogon", "system",
        "systemd", "init", "login", "sshd", "tmux", "screen", "gnome-terminal-", "konsole", "xterm", "claude", "sihost", "taskhostw"});
}

} // namespace

bool is_data_port(std::uint16_t p) {
    static const std::set<std::uint16_t> ports = {22, 23, 25, 135, 139, 445, 1433, 1521, 2375, 2376, 2379, 2380, 3306, 3389, 4369, 5432, 5433, 5005, 5672, 5678, 5900, 5984, 5985, 6379,
        6380, 7000, 7001, 9042, 9200, 9222, 9300, 11211, 15672, 25672, 26257, 27017, 27018, 27019, 33060};
    // Débogueurs (Node 9229 et suivants, Python 5678, Java 5005, Chrome 9222) : s'y
    // connecter équivaut à exécuter du code sur cet ordinateur.
    return ports.count(p) != 0 || (p >= 9229 && p <= 9239);
}

std::vector<LocalService> group_services(const Inventory& inventory, const std::vector<std::uint16_t>& ignore) {
    std::map<std::uint32_t, const ProcessRecord*> by_pid;
    for (const auto& p : inventory.processes.records) by_pid[p.pid.value] = &p;
    // Racine du projet : le plus haut ancêtre « de développement » avant le terminal.
    // « npm run dev » lance node -> cmd -> node : les interpréteurs sont traversés
    // mais ne deviennent jamais la racine.
    const auto root_of = [&](std::uint32_t pid) {
        std::uint32_t root = 0;
        std::set<std::uint32_t> seen;
        for (std::uint64_t born = ~std::uint64_t{0}; seen.insert(pid).second;) {
            const auto found = by_pid.find(pid);
            if (found == by_pid.end()) break;
            const ProcessRecord& p = *found->second;
            // Un parent né APRÈS son enfant est un numéro de processus réutilisé.
            if (p.start_time_ticks != 0 && born != 0 && p.start_time_ticks > born) break;
            if (p.start_time_ticks != 0) born = p.start_time_ticks;
            const std::string name = bare(p.image_name);
            if (boundary(name)) break;
            if (!shell(name)) root = pid;
            pid = p.ppid.value;
        }
        return root;
    };
    std::map<std::uint16_t, LocalService> found;
    for (const auto& s : inventory.sockets.records) {
        const std::uint16_t port = s.local.port.value;
        if (s.protocol != TransportProtocol::Tcp || s.state != SocketState::Listening || port == 0) continue;
        if (std::find(ignore.begin(), ignore.end(), port) != ignore.end() || found.count(port) != 0) continue;
        LocalService item;
        item.port = port;
        item.pid = s.owner_pid ? s.owner_pid->value : 0;
        if (const auto p = by_pid.find(item.pid); p != by_pid.end()) item.process = p->second->image_name;
        const std::string name = bare(item.process);
        item.kind = data_process(name) || is_data_port(port) ? "data" : web_process(name) ? "web" : "other";
        item.group = root_of(item.pid);
        found.emplace(port, std::move(item));
    }
    for (const auto& s : inventory.sockets.records) {
        if (s.protocol != TransportProtocol::Tcp || !s.owner_pid || (s.state != SocketState::Established && s.state != SocketState::Connected)) continue;
        if (s.remote.address != "127.0.0.1" && s.remote.address != "::1" && s.remote.address != "::ffff:127.0.0.1") continue;
        const std::uint16_t target = s.remote.port.value;
        if (found.count(target) == 0 || found.count(s.local.port.value) != 0) continue;
        for (auto& [port, item] : found) if (item.pid == s.owner_pid->value && port != target && std::find(item.uses.begin(), item.uses.end(), target) == item.uses.end()) item.uses.push_back(target);
    }
    std::vector<LocalService> out;
    for (auto& [port, item] : found) out.push_back(std::move(item));
    return out;
}

Result<std::vector<LocalService>> scan_local_services(const std::vector<std::uint16_t>& ignore) {
    NativeProcessEnumerator processes;
    NativeSocketTableProvider sockets;
    auto seen = observe(processes, sockets);
    if (!seen) return Result<std::vector<LocalService>>::failure(seen.error());
    return Result<std::vector<LocalService>>::success(group_services(seen.value(), ignore));
}

} // namespace plpt::node
