#pragma once
// DevLink — engine/media/jpeg_decoder.hpp — guest-side frame decoder (ADR-018).
// Windows: Windows Imaging Component (OS codec, patched by Windows Update), with
// the in-tree portable codec (jpeg_codec.hpp) as fallback if WIC is missing.
// Other platforms: the in-tree portable baseline decoder (no third-party code).
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "../core/result.hpp"
#include "jpeg_codec.hpp"

namespace plpt::media {

// One decoder per thread (it owns COM state on Windows). Not thread-safe.
class JpegDecoder {
public:
    JpegDecoder();
    ~JpegDecoder();
    JpegDecoder(const JpegDecoder&) = delete;
    JpegDecoder& operator=(const JpegDecoder&) = delete;

    static bool available();
    // Decodes and verifies the result is exactly expected_width x expected_height.
    Result<void> decode(std::span<const std::uint8_t> jpeg, std::uint32_t expected_width,
        std::uint32_t expected_height, DecodedImage& out);

    struct Impl;

private:
    std::unique_ptr<Impl> impl_;
};

} // namespace plpt::media
