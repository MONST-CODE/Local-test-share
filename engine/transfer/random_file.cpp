// LDEVLINK237 — engine/transfer/random_file.cpp
#include "random_file.hpp"

#include <algorithm>

#ifdef _WIN32
#include <windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace plpt::transfer {
namespace {
template <typename T> Result<T> io(const char* what) {
#ifdef _WIN32
    const auto code = static_cast<std::int64_t>(::GetLastError());
#else
    const auto code = static_cast<std::int64_t>(errno);
#endif
    return Result<T>::failure({ErrorCode::IoError, what, "fichier", code});
}
#ifdef _WIN32
HANDLE native(std::intptr_t handle) { return reinterpret_cast<HANDLE>(handle); }
OVERLAPPED at(std::uint64_t offset) {
    OVERLAPPED position{};
    position.Offset = static_cast<DWORD>(offset);
    position.OffsetHigh = static_cast<DWORD>(offset >> 32);
    return position;
}
#endif
constexpr std::size_t kMaxIo = std::size_t{1} << 30;
} // namespace

Result<RandomFile> RandomFile::open_read(const std::filesystem::path& path) {
#ifdef _WIN32
    const HANDLE file = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return io<RandomFile>("ouverture en lecture impossible");
    return Result<RandomFile>::success(RandomFile(reinterpret_cast<std::intptr_t>(file)));
#else
    const int file = ::open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0) return io<RandomFile>("ouverture en lecture impossible");
    return Result<RandomFile>::success(RandomFile(file));
#endif
}

Result<RandomFile> RandomFile::open_write(const std::filesystem::path& path) {
#ifdef _WIN32
    const HANDLE file = ::CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) return io<RandomFile>("ouverture en écriture impossible");
    return Result<RandomFile>::success(RandomFile(reinterpret_cast<std::intptr_t>(file)));
#else
    const int file = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (file < 0) return io<RandomFile>("ouverture en écriture impossible");
    return Result<RandomFile>::success(RandomFile(file));
#endif
}

Result<RandomFile> RandomFile::open_lock(const std::filesystem::path& path) {
#ifdef _WIN32
    const HANDLE file = ::CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) return io<RandomFile>("fichier déjà réservé");
    return Result<RandomFile>::success(RandomFile(reinterpret_cast<std::intptr_t>(file)));
#else
    const int file = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (file < 0) return io<RandomFile>("fichier de réservation impossible");
    RandomFile held(file);
    if (::flock(file, LOCK_EX | LOCK_NB) != 0) return io<RandomFile>("fichier déjà réservé");
    return Result<RandomFile>::success(std::move(held));
#endif
}

Result<void> RandomFile::read_at(std::uint64_t offset, std::span<std::uint8_t> out) const {
    while (!out.empty()) {
        const std::size_t want = std::min(out.size(), kMaxIo);
#ifdef _WIN32
        OVERLAPPED position = at(offset);
        DWORD got = 0;
        if (!::ReadFile(native(handle_), out.data(), static_cast<DWORD>(want), &got, &position)) return io<void>("lecture impossible");
#else
        const ssize_t got = ::pread(static_cast<int>(handle_), out.data(), want, static_cast<off_t>(offset));
        if (got < 0) { if (errno == EINTR) continue; return io<void>("lecture impossible"); }
#endif
        if (got == 0) return Result<void>::failure({ErrorCode::IoError, "le fichier a raccourci pendant la lecture", "fichier"});
        out = out.subspan(static_cast<std::size_t>(got));
        offset += static_cast<std::uint64_t>(got);
    }
    return Result<void>::success();
}

Result<void> RandomFile::write_at(std::uint64_t offset, std::span<const std::uint8_t> data) const {
    while (!data.empty()) {
        const std::size_t want = std::min(data.size(), kMaxIo);
#ifdef _WIN32
        OVERLAPPED position = at(offset);
        DWORD put = 0;
        if (!::WriteFile(native(handle_), data.data(), static_cast<DWORD>(want), &put, &position)) return io<void>("écriture impossible (disque plein ?)");
#else
        const ssize_t put = ::pwrite(static_cast<int>(handle_), data.data(), want, static_cast<off_t>(offset));
        if (put < 0) { if (errno == EINTR) continue; return io<void>("écriture impossible (disque plein ?)"); }
#endif
        if (put == 0) return Result<void>::failure({ErrorCode::IoError, "écriture nulle", "fichier"});
        data = data.subspan(static_cast<std::size_t>(put));
        offset += static_cast<std::uint64_t>(put);
    }
    return Result<void>::success();
}

Result<void> RandomFile::resize(std::uint64_t size) const {
#ifdef _WIN32
    LARGE_INTEGER end{};
    end.QuadPart = static_cast<LONGLONG>(size);
    if (!::SetFilePointerEx(native(handle_), end, nullptr, FILE_BEGIN) || !::SetEndOfFile(native(handle_)))
        return io<void>("réservation de l'espace impossible");
#else
    if (::ftruncate(static_cast<int>(handle_), static_cast<off_t>(size)) != 0) return io<void>("réservation de l'espace impossible");
#endif
    return Result<void>::success();
}

Result<void> RandomFile::flush() const {
#ifdef _WIN32
    if (!::FlushFileBuffers(native(handle_))) return io<void>("synchronisation impossible");
#else
    if (::fsync(static_cast<int>(handle_)) != 0) return io<void>("synchronisation impossible");
#endif
    return Result<void>::success();
}

void RandomFile::close() {
    if (handle_ == kNone) return;
#ifdef _WIN32
    ::CloseHandle(native(handle_));
#else
    ::close(static_cast<int>(handle_));
#endif
    handle_ = kNone;
}

} // namespace plpt::transfer
