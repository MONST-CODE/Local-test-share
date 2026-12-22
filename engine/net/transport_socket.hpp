#pragma once
// DevLink — engine/net/transport_socket.hpp
// Détails socket partagés par les deux fabriques de transport (clair et TLS).
// En-tête INTERNE : il n'expose aucun contrat public, seulement des primitives
// système minces et honnêtes (errno/WSAGetLastError remontés tels quels).
#include <chrono>
#include <cstdint>
#include <string>
#include <utility>

#include "../core/result.hpp"
#include "../platform/socket.hpp"

#ifdef _WIN32
#include "../platform/windows/winsock.hpp"
#else
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace plpt::net::detail {

#ifdef _WIN32
using socket_t = SOCKET;
inline constexpr socket_t kInvalidSocket = INVALID_SOCKET;
#else
using socket_t = int;
inline constexpr socket_t kInvalidSocket = -1;
#endif

inline int socket_error() {
#ifdef _WIN32
    return static_cast<int>(WSAGetLastError());
#else
    return errno;
#endif
}

inline std::string socket_error_text(int code) {
#ifdef _WIN32
    return "winsock error " + std::to_string(code);
#else
    return std::string("errno ") + std::to_string(code) + " (" + std::strerror(code) + ")";
#endif
}

// Mode non bloquant : contrat v2 des canaux adoptés (wrap_*), utilisé par les
// boucles de poll du plan de contrôle. Echec = faux, errno/WSA conservés.
inline bool set_socket_nonblocking(socket_t fd, bool enabled) {
#ifdef _WIN32
    u_long mode = enabled ? 1ul : 0ul;
    return ::ioctlsocket(fd, FIONBIO, &mode) == 0;
#else
    const int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags < 0) return false;
    const int wanted = enabled ? (flags | O_NONBLOCK) : (flags & ~O_NONBLOCK);
    return ::fcntl(fd, F_SETFL, wanted) == 0;
#endif
}

// Délais bloquants temporaires (poignée de main sur descripteur adopté) ;
// ms == 0 rend le descripteur à nouveau sans délai.
inline bool set_socket_timeouts_ms(socket_t fd, std::uint32_t ms) {
#ifdef _WIN32
    const DWORD value = ms;
    return ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&value), sizeof(value)) == 0 &&
        ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&value), sizeof(value)) == 0;
#else
    timeval tv{};
    tv.tv_sec = static_cast<time_t>(ms / 1000u);
    tv.tv_usec = static_cast<suseconds_t>((ms % 1000u) * 1000u);
    return ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv)) == 0 &&
        ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv)) == 0;
#endif
}

inline bool would_block_error(int code) {
#ifdef _WIN32
    return code == WSAEWOULDBLOCK;
#else
    return code == EAGAIN || code == EWOULDBLOCK;
#endif
}

inline void close_socket(socket_t fd) {
    if (fd == kInvalidSocket) return;
#ifdef _WIN32
    closesocket(fd);
#else
    ::close(fd);
#endif
}

// Délai maximal d'établissement TCP des fabriques : sans lui, un hôte LAN
// éteint bloque connect() ~21 s sous Windows (3 SYN) et jusqu'à 2 min sous Linux.
inline constexpr std::uint32_t kTransportConnectTimeoutMs = 5000;
// File d'attente du listener : 8 suffisait à un invité, pas à cinq invités qui
// rejoignent en même temps leur canal de contrôle et leur canal média.
inline constexpr int kTransportListenBacklog = 64;

// Options de canal communes aux deux fabriques : latence d'entrée minimale
// (Nagle coupé : un clic souris ne doit pas attendre l'ACK précédent) et
// détection noyau des pairs disparus (keepalive). Échec = erreur visible.
inline Result<void> tune_stream_socket(socket_t fd) {
    const int on = 1;
    if (::setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&on), sizeof(on)) != 0) {
        const int code = socket_error();
        return Result<void>::failure(Error{ErrorCode::PlatformError, socket_error_text(code), "TCP_NODELAY", code});
    }
    return ::plpt::apply_tcp_keepalive(static_cast<::plpt::NativeSocket>(fd), true, ::plpt::KeepAlivePolicy{});
}

// Écoute TCP sur `bind_address` (IPv4 ou IPv6 littéral ; port 0 = éphémère,
// port réel rendu via *out_port). Pas de SO_REUSEADDR : un port encore en
// TIME_WAIT doit échouer visiblement. Sous Windows, SO_EXCLUSIVEADDRUSE empêche
// un autre processus de subtiliser le port du plan de contrôle.
inline Result<socket_t> make_tcp_listener(const std::string& bind_address, std::uint16_t* out_port) {
    auto address = ::plpt::IpAddress::parse(bind_address);
    if (!address) {
        return Result<socket_t>::failure(Error{ErrorCode::InvalidArgument, "adresse de lien invalide : " + bind_address, "transport", 0});
    }
    auto created = ::plpt::Socket::create(TransportProtocol::Tcp, address.value().family);
    if (!created) return Result<socket_t>::failure(created.error());
    ::plpt::Socket listener = std::move(created).value();
    if (auto exclusive = listener.set_exclusive_bind(true); !exclusive) return Result<socket_t>::failure(exclusive.error());
    if (address.value().family == IpFamily::Ipv6) {
        // Une adresse IPv6 explicite ne capte jamais l'IPv4 en douce.
        if (auto v6 = listener.set_ipv6_only(true); !v6) return Result<socket_t>::failure(v6.error());
    }
    if (auto bound = listener.bind(address.value(), Port{0}); !bound) return Result<socket_t>::failure(bound.error());
    if (auto listening = listener.listen(kTransportListenBacklog); !listening) return Result<socket_t>::failure(listening.error());
    auto port = listener.bound_port();
    if (!port) return Result<socket_t>::failure(port.error());
    if (out_port) *out_port = port.value().value;
    return Result<socket_t>::success(static_cast<socket_t>(listener.release()));
}

// Connexion TCP bornée dans le temps (kTransportConnectTimeoutMs) : initiation
// non bloquante + attente + SO_ERROR, puis descripteur rendu BLOQUANT (contrat
// v2 : connect() livre un canal bloquant), Nagle coupé, keepalive actif.
inline Result<socket_t> make_tcp_connection(const std::string& address, std::uint16_t port,
    std::uint32_t timeout_ms = kTransportConnectTimeoutMs) {
    auto target = ::plpt::IpAddress::parse(address);
    if (!target || target.value().is_any()) {
        return Result<socket_t>::failure(Error{ErrorCode::InvalidArgument, "adresse de connexion invalide : " + address, "transport", 0});
    }
    if (port == 0) {
        return Result<socket_t>::failure(Error{ErrorCode::InvalidArgument, "port de connexion nul", "transport", 0});
    }
    auto created = ::plpt::Socket::create(TransportProtocol::Tcp, target.value().family);
    if (!created) return Result<socket_t>::failure(created.error());
    ::plpt::Socket socket = std::move(created).value();
    if (auto nb = socket.set_nonblocking(true); !nb) return Result<socket_t>::failure(nb.error());
    auto connected = ::plpt::connect_with_timeout(socket, target.value(), Port{port}, std::chrono::milliseconds(timeout_ms));
    if (!connected) {
        Error error = connected.error();
        if (error.code != ErrorCode::TimedOut && error.code != ErrorCode::InvalidArgument) error.code = ErrorCode::Disconnected;
        error.context = "connect " + target.value().display(Port{port});
        return Result<socket_t>::failure(error);
    }
    if (auto blocking = socket.set_nonblocking(false); !blocking) return Result<socket_t>::failure(blocking.error());
    const auto fd = static_cast<socket_t>(socket.release());
    if (auto tuned = tune_stream_socket(fd); !tuned) {
        close_socket(fd);
        return Result<socket_t>::failure(tuned.error());
    }
    return Result<socket_t>::success(fd);
}

inline Result<socket_t> accept_one(socket_t listener) {
    const socket_t fd = ::accept(listener, nullptr, nullptr);
    if (fd == kInvalidSocket) {
        const int code = socket_error();
        return Result<socket_t>::failure(Error{ErrorCode::Disconnected, socket_error_text(code), "accept", code});
    }
#ifdef _WIN32
    ::SetHandleInformation(reinterpret_cast<HANDLE>(fd), HANDLE_FLAG_INHERIT, 0);
#endif
    if (auto tuned = tune_stream_socket(fd); !tuned) {
        close_socket(fd);
        return Result<socket_t>::failure(tuned.error());
    }
    return Result<socket_t>::success(fd);
}

} // namespace plpt::net::detail
