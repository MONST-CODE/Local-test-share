#pragma once
// DevLink — engine/media/jpeg_codec.hpp — codec JPEG portable maison (ITU T.81).
//
// Pourquoi : l'invité ne savait décoder les frames que via WIC (Windows). Ce
// codec, écrit dans le dépôt sans aucune bibliothèque tierce, débloque l'invité
// Linux et sert de référence indépendante dans les tests (croisé avec WIC).
//
// Périmètre volontairement strict (c'est ce que produit le compositeur hôte) :
//   - décodage : DCT séquentielle baseline/étendue 8 bits (SOF0/SOF1), Huffman,
//     1 ou 3 composantes, facteurs d'échantillonnage 1..4, intervalles de
//     restart, scans entrelacés ou non, tables 8 ou 16 bits, Adobe APP14 ;
//   - refus explicite (Unsupported) : progressif, sans perte, arithmétique,
//     12 bits, CMYK — jamais d'image fausse rendue en silence ;
//   - encodage : baseline 8 bits, tables Huffman standard (annexe K), qualité
//     1..100, 4:4:4 ou 4:2:0.
//
// Sécurité : toute longueur est vérifiée avant lecture, les dimensions sont
// bornées AVANT allocation, un flux tronqué ou un code Huffman invalide est une
// erreur (ProtocolViolation). Les entrées viennent d'un pair réseau.
#include <cstdint>
#include <span>
#include <vector>

#include "../core/result.hpp"

namespace plpt::media {

struct DecodedImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba; // RGBA8 serré, width*height*4
};

struct JpegDecodeLimits {
    std::uint32_t max_width = 4096;
    std::uint32_t max_height = 2160;
};

// Décode `jpeg` en RGBA8 (alpha = 255). `out` n'est modifié qu'en cas de succès.
Result<void> decode_jpeg(std::span<const std::uint8_t> jpeg, DecodedImage& out,
    const JpegDecodeLimits& limits = JpegDecodeLimits{});

enum class ChromaSubsampling : std::uint8_t { Yuv444 = 0, Yuv420 = 1 };

struct JpegEncodeOptions {
    int quality = 80;                                  // 1..100 (échelle libjpeg)
    ChromaSubsampling subsampling = ChromaSubsampling::Yuv420;
    std::uint16_t restart_interval = 0;                // en MCU ; 0 = aucun
};

// Encode une image RGBA8 serrée (width*height*4 octets ; alpha ignoré).
Result<std::vector<std::uint8_t>> encode_jpeg(std::span<const std::uint8_t> rgba,
    std::uint32_t width, std::uint32_t height, const JpegEncodeOptions& options = JpegEncodeOptions{});

} // namespace plpt::media
