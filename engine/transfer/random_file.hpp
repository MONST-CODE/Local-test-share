#pragma once
// LDEVLINK237 — engine/transfer/random_file.hpp — lectures et écritures à une
// position donnée (pread/pwrite, OVERLAPPED) : plusieurs flux se partagent le
// même fichier sans verrou ni position courante commune.
#include <cstdint>
#include <filesystem>
#include <span>
#include <utility>

#include "../core/result.hpp"

namespace plpt::transfer {

class RandomFile {
public:
    RandomFile() = default;
    ~RandomFile() { close(); }
    RandomFile(const RandomFile&) = delete;
    RandomFile& operator=(const RandomFile&) = delete;
    RandomFile(RandomFile&& other) noexcept : handle_(std::exchange(other.handle_, kNone)) {}
    RandomFile& operator=(RandomFile&& other) noexcept {
        if (this != &other) { close(); handle_ = std::exchange(other.handle_, kNone); }
        return *this;
    }
    static Result<RandomFile> open_read(const std::filesystem::path& path);
    static Result<RandomFile> open_write(const std::filesystem::path& path); // crée, ne tronque pas
    // Tient le fichier pour ce seul programme ; un second essai échoue tout de suite.
    static Result<RandomFile> open_lock(const std::filesystem::path& path);
    Result<void> read_at(std::uint64_t offset, std::span<std::uint8_t> out) const;
    Result<void> write_at(std::uint64_t offset, std::span<const std::uint8_t> data) const;
    Result<void> resize(std::uint64_t size) const;
    Result<void> flush() const; // sur le disque, pas seulement dans le cache.
    void close();
private:
    static constexpr std::intptr_t kNone = -1;
    explicit RandomFile(std::intptr_t handle) : handle_(handle) {}
    std::intptr_t handle_ = kNone;
};

} // namespace plpt::transfer
