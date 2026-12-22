#pragma once
// LDEVLINK237 — engine/transfer/secure_pipe.hpp — lecture/écriture complètes sur
// un canal TLS 1.3 non bloquant, avec délai d'inactivité et annulation. Le délai
// court entre deux octets, pas sur la durée totale : un gros fichier sur une
// connexion lente n'est jamais coupé tant que quelque chose avance.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <span>

#include "../net/transport.hpp"
#include "../platform/socket.hpp"

namespace plpt::transfer {

class SecurePipe {
public:
    SecurePipe(std::unique_ptr<net::ITransportChannel> channel, std::chrono::milliseconds stall,
        const std::atomic<bool>* cancelled = nullptr)
        : channel_(std::move(channel)), stall_(stall), cancelled_(cancelled) {}
    Result<void> write(std::span<const std::uint8_t> data) { return pump(data.size(), [&](std::size_t done) {
        return channel_->send(data.subspan(done, std::min<std::size_t>(data.size() - done, 256 * 1024))); }, true); }
    Result<void> read(std::span<std::uint8_t> out) { return pump(out.size(), [&](std::size_t done) {
        return channel_->receive(out.subspan(done)); }, false); }
    net::TransportInfo info() const { return channel_->info(); }
    void set_stall(std::chrono::milliseconds stall) { stall_ = stall; }
    void set_cancel(const std::atomic<bool>* cancelled) { cancelled_ = cancelled; }
    void close() { channel_->close(); }

private:
    template <typename Step> Result<void> pump(std::size_t total, Step step, bool writing) {
        std::size_t done = 0;
        auto last = std::chrono::steady_clock::now();
        while (done < total) {
            if (cancelled_ != nullptr && cancelled_->load(std::memory_order_relaxed))
                return Result<void>::failure({ErrorCode::Cancelled, "transfert annulé", "canal"});
            auto moved = step(done);
            if (moved) {
                done += moved.value();
                last = std::chrono::steady_clock::now();
                continue;
            }
            if (moved.error().code != ErrorCode::WouldBlock) return Result<void>::failure(moved.error());
            if (std::chrono::steady_clock::now() - last > stall_)
                return Result<void>::failure({ErrorCode::TimedOut, "la connexion ne répond plus", "canal"});
            PollEntry entry;
            entry.socket = static_cast<NativeSocket>(channel_->descriptor());
            entry.want_read = !writing;
            entry.want_write = writing;
            if (auto polled = poll_sockets(std::span(&entry, 1), std::chrono::milliseconds(200)); !polled)
                return Result<void>::failure(polled.error());
        }
        return Result<void>::success();
    }
    std::unique_ptr<net::ITransportChannel> channel_;
    std::chrono::milliseconds stall_;
    const std::atomic<bool>* cancelled_;
};

} // namespace plpt::transfer
