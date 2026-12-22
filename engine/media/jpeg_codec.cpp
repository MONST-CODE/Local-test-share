// DevLink — engine/media/jpeg_codec.cpp — codec JPEG portable maison (ITU T.81).
// Aucune dépendance : en-têtes standard C++ uniquement.
#include "jpeg_codec.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <string>

namespace plpt::media {
namespace {

// Position naturelle (ligne*8+colonne) du k-ième coefficient en ordre zigzag.
constexpr std::array<std::uint8_t, 64> kZigzag = {
    0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

// Table cosinus partagée par la DCT directe et inverse :
// c[x][u] = C(u)/2 · cos((2x+1)uπ/16), C(0) = 1/√2, sinon 1.
struct CosTable {
    float c[8][8];
    CosTable() {
        const double pi = 3.14159265358979323846;
        for (int x = 0; x < 8; ++x)
            for (int u = 0; u < 8; ++u) {
                const double cu = u == 0 ? 1.0 / std::sqrt(2.0) : 1.0;
                c[x][u] = static_cast<float>(cu / 2.0 * std::cos((2.0 * x + 1.0) * u * pi / 16.0));
            }
    }
};
const CosTable& cos_table() {
    static const CosTable table;
    return table;
}

// Arrondi en ligne (std::lround est un appel de bibliothèque : trop lent par pixel).
inline std::uint8_t clamp_u8(float v) {
    if (!(v > 0.0f)) return 0;          // inclut NaN
    if (v >= 254.5f) return 255;
    return static_cast<std::uint8_t>(static_cast<int>(v + 0.5f));
}
inline std::uint8_t clamp_u8i(int v) { return static_cast<std::uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v)); }

Error violation(const std::string& what) { return Error{ErrorCode::ProtocolViolation, what, "jpeg"}; }
Error unsupported(const std::string& what) { return Error{ErrorCode::Unsupported, what, "jpeg"}; }

// ---------------------------------------------------------------------------
// Décodage
// ---------------------------------------------------------------------------

struct HuffmanTable {
    bool defined = false;
    // Accès rapide sur 9 bits : longueur 0 = code plus long (chemin lent).
    std::array<std::uint8_t, 512> fast_length{};
    std::array<std::uint8_t, 512> fast_value{};
    std::array<std::int32_t, 18> maxcode{};
    std::array<std::int32_t, 17> valoffset{};
    std::array<std::uint8_t, 256> values{};
};

Result<void> build_huffman(HuffmanTable& table, const std::uint8_t counts[16], std::span<const std::uint8_t> values) {
    table = HuffmanTable{};
    std::size_t total = 0;
    for (int i = 0; i < 16; ++i) total += counts[i];
    if (total > 256 || total != values.size()) return Result<void>::failure(violation("table Huffman incohérente"));
    std::copy(values.begin(), values.end(), table.values.begin());
    std::uint32_t code = 0;
    std::int32_t k = 0;
    for (int len = 1; len <= 16; ++len) {
        table.valoffset[len] = k - static_cast<std::int32_t>(code);
        for (int i = 0; i < counts[len - 1]; ++i) {
            // Vérifié AVANT d'écrire : une table hostile ne déborde jamais l'index rapide.
            if (code >= (1u << len)) return Result<void>::failure(violation("codes Huffman en surnombre"));
            if (len <= 9) {
                const std::uint32_t first = code << (9 - len);
                const std::uint32_t span = 1u << (9 - len);
                for (std::uint32_t j = 0; j < span; ++j) {
                    table.fast_length[first + j] = static_cast<std::uint8_t>(len);
                    table.fast_value[first + j] = table.values[static_cast<std::size_t>(k)];
                }
            }
            ++code;
            ++k;
        }
        if (code > (1u << len)) return Result<void>::failure(violation("codes Huffman en surnombre"));
        table.maxcode[len] = counts[len - 1] ? static_cast<std::int32_t>(code) - 1 : -1;
        code <<= 1;
    }
    table.maxcode[17] = 0x7FFFFFFF;
    table.defined = true;
    return Result<void>::success();
}

class BitReader {
public:
    BitReader(const std::uint8_t* data, std::size_t size, std::size_t pos) : data_(data), size_(size), pos_(pos) {}

    std::uint32_t peek(int n) { fill(); return acc_ >> (32 - n); }
    void skip(int n) { acc_ <<= n; bits_ -= n; }
    std::uint32_t get(int n) {
        if (n == 0) return 0;
        const auto v = peek(n);
        skip(n);
        return v;
    }
    // Octets fictifs (zéros) fournis après un marqueur ou la fin des données :
    // au-delà de la prélecture normale, le flux était tronqué.
    bool overrun() const { return padding_ > 8; }
    bool marker_hit() const { return marker_hit_; }
    std::uint8_t marker() const { return marker_; }
    std::size_t position() const { return pos_; }

    // Restart : on jette les bits de bourrage, on exige RSTn, on repart.
    bool restart(int expected) {
        acc_ = 0;
        bits_ = 0;
        padding_ = 0;
        if (!marker_hit_) {
            while (pos_ + 1 < size_ && !(data_[pos_] == 0xFF && data_[pos_ + 1] != 0x00 && data_[pos_ + 1] != 0xFF)) ++pos_;
            if (pos_ + 1 >= size_) return false;
            marker_ = data_[pos_ + 1];
        }
        marker_hit_ = false;
        if (marker_ != 0xD0 + (expected & 7)) return false;
        pos_ += 2;
        return true;
    }

    // Après le scan : position du prochain marqueur (0xFF xx).
    std::size_t next_marker_position() {
        if (marker_hit_) return pos_;
        std::size_t p = pos_;
        while (p + 1 < size_ && !(data_[p] == 0xFF && data_[p + 1] != 0x00 && data_[p + 1] != 0xFF &&
                                  !(data_[p + 1] >= 0xD0 && data_[p + 1] <= 0xD7))) ++p;
        return p;
    }

private:
    void fill() {
        while (bits_ <= 24) {
            std::uint32_t byte = 0;
            if (!marker_hit_ && pos_ < size_) {
                byte = data_[pos_];
                if (byte == 0xFF) {
                    const std::uint8_t next = pos_ + 1 < size_ ? data_[pos_ + 1] : 0xD9;
                    if (next == 0x00) {
                        pos_ += 2;
                    } else {
                        marker_hit_ = true;
                        marker_ = next;
                        byte = 0;
                        ++padding_;
                    }
                } else {
                    ++pos_;
                }
            } else {
                ++padding_;
            }
            acc_ |= byte << (24 - bits_);
            bits_ += 8;
        }
    }
    const std::uint8_t* data_;
    std::size_t size_;
    std::size_t pos_;
    std::uint32_t acc_ = 0;
    int bits_ = 0;
    int padding_ = 0;
    bool marker_hit_ = false;
    std::uint8_t marker_ = 0;
};

// Symbole Huffman, ou -1 si le code n'existe pas dans la table.
int decode_symbol(BitReader& br, const HuffmanTable& table) {
    const std::uint32_t p9 = br.peek(9);
    if (const int len = table.fast_length[p9]; len != 0) {
        br.skip(len);
        return table.fast_value[p9];
    }
    const std::uint32_t p16 = br.peek(16);
    for (int len = 10; len <= 16; ++len) {
        const auto code = static_cast<std::int32_t>(p16 >> (16 - len));
        if (code <= table.maxcode[len]) {
            const std::int32_t index = code + table.valoffset[len];
            if (index < 0 || index > 255) return -1;
            br.skip(len);
            return table.values[static_cast<std::size_t>(index)];
        }
    }
    return -1;
}

inline int extend(std::uint32_t v, int s) {
    return v < (1u << (s - 1)) ? static_cast<int>(v) - static_cast<int>((1u << s) - 1) : static_cast<int>(v);
}

struct Component {
    std::uint8_t id = 0;
    int h = 1, v = 1;
    int tq = 0;
    int td = 0, ta = 0;
    int dc_pred = 0;
    bool scanned = false;
    std::size_t stride = 0;      // largeur du plan (en échantillons)
    std::size_t plane_height = 0;
    std::vector<std::uint8_t> plane;
};

// Facteurs d'échelle AAN : aan[0] = 1, aan[k] = cos(kπ/16)·√2.
constexpr float kAan[8] = {1.0f, 1.387039845f, 1.306562965f, 1.175875602f,
                           1.0f, 0.785694958f, 0.541196100f, 0.275899379f};

// IDCT flottante rapide d'Arai-Agui-Nakajima (même algorithme que jidctflt de
// l'IJG) : 5 multiplications par passe de 8 points au lieu de 64, l'échelle
// AAN étant pré-appliquée aux coefficients. Les colonnes dont tous les AC sont
// nuls (cas majoritaire après quantification) sont traitées en une addition.
void idct_block(const int coef[64], std::uint8_t* out, std::size_t stride) {
    bool only_dc = true;
    for (int i = 1; i < 64 && only_dc; ++i) only_dc = coef[i] == 0;
    if (only_dc) {
        const std::uint8_t v = clamp_u8(static_cast<float>(coef[0]) / 8.0f + 128.0f);
        for (int y = 0; y < 8; ++y) std::memset(out + y * stride, v, 8);
        return;
    }
    float ws[64];
    // Passe 1 : colonnes.
    for (int c = 0; c < 8; ++c) {
        const auto in = [&](int k) { return static_cast<float>(coef[k * 8 + c]) * kAan[k] * kAan[c]; };
        if (coef[8 + c] == 0 && coef[16 + c] == 0 && coef[24 + c] == 0 && coef[32 + c] == 0 &&
            coef[40 + c] == 0 && coef[48 + c] == 0 && coef[56 + c] == 0) {
            const float dc = in(0);
            for (int k = 0; k < 8; ++k) ws[k * 8 + c] = dc;
            continue;
        }
        float tmp0 = in(0), tmp1 = in(2), tmp2 = in(4), tmp3 = in(6);
        float tmp10 = tmp0 + tmp2, tmp11 = tmp0 - tmp2;
        float tmp13 = tmp1 + tmp3, tmp12 = (tmp1 - tmp3) * 1.414213562f - tmp13;
        tmp0 = tmp10 + tmp13; tmp3 = tmp10 - tmp13; tmp1 = tmp11 + tmp12; tmp2 = tmp11 - tmp12;
        const float t4 = in(1), t5 = in(3), t6 = in(5), t7 = in(7);
        const float z13 = t6 + t5, z10 = t6 - t5, z11 = t4 + t7, z12 = t4 - t7;
        const float tmp7 = z11 + z13;
        tmp11 = (z11 - z13) * 1.414213562f;
        const float z5 = (z10 + z12) * 1.847759065f;
        tmp10 = z5 - z12 * 1.082392200f;
        tmp12 = z5 - z10 * 2.613125930f;
        const float tmp6 = tmp12 - tmp7, tmp5 = tmp11 - tmp6, tmp4 = tmp10 - tmp5;
        ws[0 * 8 + c] = tmp0 + tmp7; ws[7 * 8 + c] = tmp0 - tmp7;
        ws[1 * 8 + c] = tmp1 + tmp6; ws[6 * 8 + c] = tmp1 - tmp6;
        ws[2 * 8 + c] = tmp2 + tmp5; ws[5 * 8 + c] = tmp2 - tmp5;
        ws[3 * 8 + c] = tmp3 + tmp4; ws[4 * 8 + c] = tmp3 - tmp4;
    }
    // Passe 2 : lignes, puis division par 8 et décalage de niveau.
    for (int r = 0; r < 8; ++r) {
        const float* w = ws + r * 8;
        float tmp10 = w[0] + w[4], tmp11 = w[0] - w[4];
        float tmp13 = w[2] + w[6], tmp12 = (w[2] - w[6]) * 1.414213562f - tmp13;
        const float tmp0 = tmp10 + tmp13, tmp3 = tmp10 - tmp13, tmp1 = tmp11 + tmp12, tmp2 = tmp11 - tmp12;
        const float z13 = w[5] + w[3], z10 = w[5] - w[3], z11 = w[1] + w[7], z12 = w[1] - w[7];
        const float tmp7 = z11 + z13;
        tmp11 = (z11 - z13) * 1.414213562f;
        const float z5 = (z10 + z12) * 1.847759065f;
        tmp10 = z5 - z12 * 1.082392200f;
        tmp12 = z5 - z10 * 2.613125930f;
        const float tmp6 = tmp12 - tmp7, tmp5 = tmp11 - tmp6, tmp4 = tmp10 - tmp5;
        std::uint8_t* o = out + static_cast<std::size_t>(r) * stride;
        constexpr float k = 0.125f;
        o[0] = clamp_u8((tmp0 + tmp7) * k + 128.0f); o[7] = clamp_u8((tmp0 - tmp7) * k + 128.0f);
        o[1] = clamp_u8((tmp1 + tmp6) * k + 128.0f); o[6] = clamp_u8((tmp1 - tmp6) * k + 128.0f);
        o[2] = clamp_u8((tmp2 + tmp5) * k + 128.0f); o[5] = clamp_u8((tmp2 - tmp5) * k + 128.0f);
        o[3] = clamp_u8((tmp3 + tmp4) * k + 128.0f); o[4] = clamp_u8((tmp3 - tmp4) * k + 128.0f);
    }
}

class Decoder {
public:
    Decoder(std::span<const std::uint8_t> data, const JpegDecodeLimits& limits) : data_(data), limits_(limits) {}

    Result<void> run(DecodedImage& out) {
        if (data_.size() < 4 || data_[0] != 0xFF || data_[1] != 0xD8) return fail(violation("signature JPEG absente"));
        std::size_t pos = 2;
        for (int guard = 0; guard < 4096; ++guard) {
            if (pos >= data_.size()) return fail(violation("fin de flux avant EOI"));
            if (data_[pos] != 0xFF) return fail(violation("marqueur attendu"));
            while (pos < data_.size() && data_[pos] == 0xFF) ++pos;
            if (pos >= data_.size()) return fail(violation("marqueur tronqué"));
            const std::uint8_t marker = data_[pos++];
            if (marker == 0xD9) return finish(out);
            if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) continue;
            if (pos + 2 > data_.size()) return fail(violation("longueur de segment tronquée"));
            const std::size_t length = (static_cast<std::size_t>(data_[pos]) << 8) | data_[pos + 1];
            if (length < 2 || pos + length > data_.size()) return fail(violation("segment hors du flux"));
            const auto seg = data_.subspan(pos + 2, length - 2);
            Result<void> r = Result<void>::success();
            switch (marker) {
            case 0xC0: case 0xC1: r = parse_sof(seg); break;
            case 0xC2: return fail(unsupported("JPEG progressif non pris en charge"));
            case 0xC3: case 0xC5: case 0xC6: case 0xC7: case 0xC9: case 0xCA: case 0xCB:
            case 0xCD: case 0xCE: case 0xCF:
                return fail(unsupported("variante JPEG non prise en charge (sans perte, hiérarchique ou arithmétique)"));
            case 0xC4: r = parse_dht(seg); break;
            case 0xDB: r = parse_dqt(seg); break;
            case 0xDD: r = parse_dri(seg); break;
            case 0xDC: return fail(unsupported("marqueur DNL non pris en charge"));
            case 0xEE: parse_adobe(seg); break;
            case 0xDA: {
                r = parse_sos(seg);
                if (!r) return r;
                auto scanned = decode_scan(pos + length);
                if (!scanned) return fail(scanned.error());
                pos = scanned.value();
                continue;
            }
            default: break; // APPn, COM et autres : ignorés.
            }
            if (!r) return r;
            pos += length;
        }
        return fail(violation("trop de segments"));
    }

private:
    static Result<void> fail(Error e) { return Result<void>::failure(std::move(e)); }

    Result<void> parse_dqt(std::span<const std::uint8_t> s) {
        std::size_t i = 0;
        while (i < s.size()) {
            const int pq = s[i] >> 4, tq = s[i] & 15;
            ++i;
            if (tq > 3 || pq > 1) return fail(violation("table de quantification invalide"));
            const std::size_t need = pq ? 128 : 64;
            if (i + need > s.size()) return fail(violation("table de quantification tronquée"));
            for (int k = 0; k < 64; ++k)
                qt_[tq][k] = pq ? static_cast<std::uint16_t>((s[i + 2 * k] << 8) | s[i + 2 * k + 1]) : s[i + k];
            qt_defined_[tq] = true;
            i += need;
        }
        return Result<void>::success();
    }

    Result<void> parse_dht(std::span<const std::uint8_t> s) {
        std::size_t i = 0;
        while (i < s.size()) {
            if (i + 17 > s.size()) return fail(violation("table Huffman tronquée"));
            const int tc = s[i] >> 4, th = s[i] & 15;
            if (tc > 1 || th > 3) return fail(violation("classe ou identifiant Huffman invalide"));
            std::uint8_t counts[16];
            std::size_t total = 0;
            for (int k = 0; k < 16; ++k) { counts[k] = s[i + 1 + k]; total += counts[k]; }
            i += 17;
            if (i + total > s.size()) return fail(violation("valeurs Huffman tronquées"));
            if (auto b = build_huffman(tc ? ac_[th] : dc_[th], counts, s.subspan(i, total)); !b) return b;
            i += total;
        }
        return Result<void>::success();
    }

    Result<void> parse_dri(std::span<const std::uint8_t> s) {
        if (s.size() != 2) return fail(violation("DRI invalide"));
        restart_interval_ = (s[0] << 8) | s[1];
        return Result<void>::success();
    }

    void parse_adobe(std::span<const std::uint8_t> s) {
        if (s.size() >= 12 && std::memcmp(s.data(), "Adobe", 5) == 0) {
            adobe_ = true;
            adobe_transform_ = s[11];
        }
    }

    Result<void> parse_sof(std::span<const std::uint8_t> s) {
        if (frame_seen_) return fail(violation("plusieurs SOF"));
        if (s.size() < 6) return fail(violation("SOF tronqué"));
        if (s[0] != 8) return fail(unsupported("précision JPEG non 8 bits"));
        height_ = (static_cast<std::uint32_t>(s[1]) << 8) | s[2];
        width_ = (static_cast<std::uint32_t>(s[3]) << 8) | s[4];
        const int nf = s[5];
        if (width_ == 0 || height_ == 0) return fail(violation("dimensions JPEG nulles"));
        if (width_ > limits_.max_width || height_ > limits_.max_height) {
            return Result<void>::failure(Error{ErrorCode::TooLarge, "dimensions JPEG au-delà des bornes", "jpeg"});
        }
        if (nf != 1 && nf != 3) return fail(unsupported("nombre de composantes non pris en charge (1 ou 3)"));
        if (s.size() != 6u + 3u * static_cast<unsigned>(nf)) return fail(violation("SOF de taille incohérente"));
        components_.resize(static_cast<std::size_t>(nf));
        for (int c = 0; c < nf; ++c) {
            auto& comp = components_[static_cast<std::size_t>(c)];
            comp.id = s[6 + 3 * c];
            comp.h = s[7 + 3 * c] >> 4;
            comp.v = s[7 + 3 * c] & 15;
            comp.tq = s[8 + 3 * c];
            if (comp.h < 1 || comp.h > 4 || comp.v < 1 || comp.v > 4 || comp.tq > 3)
                return fail(violation("composante JPEG invalide"));
            for (int o = 0; o < c; ++o)
                if (components_[static_cast<std::size_t>(o)].id == comp.id) return fail(violation("identifiant de composante dupliqué"));
            hmax_ = std::max(hmax_, comp.h);
            vmax_ = std::max(vmax_, comp.v);
        }
        mcux_ = (width_ + 8u * hmax_ - 1) / (8u * hmax_);
        mcuy_ = (height_ + 8u * vmax_ - 1) / (8u * vmax_);
        for (auto& comp : components_) {
            comp.stride = static_cast<std::size_t>(mcux_) * comp.h * 8;
            comp.plane_height = static_cast<std::size_t>(mcuy_) * comp.v * 8;
            comp.plane.assign(comp.stride * comp.plane_height, 0);
        }
        frame_seen_ = true;
        return Result<void>::success();
    }

    Result<void> parse_sos(std::span<const std::uint8_t> s) {
        if (!frame_seen_) return fail(violation("SOS avant SOF"));
        if (s.empty()) return fail(violation("SOS tronqué"));
        const int ns = s[0];
        if (ns < 1 || ns > static_cast<int>(components_.size()) || s.size() != 4u + 2u * static_cast<unsigned>(ns))
            return fail(violation("SOS de taille incohérente"));
        scan_.clear();
        int blocks_per_mcu = 0;
        for (int i = 0; i < ns; ++i) {
            const std::uint8_t id = s[1 + 2 * i];
            auto it = std::find_if(components_.begin(), components_.end(), [&](const Component& c) { return c.id == id; });
            if (it == components_.end()) return fail(violation("composante de scan inconnue"));
            if (std::find(scan_.begin(), scan_.end(), &*it) != scan_.end()) return fail(violation("composante répétée dans le scan"));
            it->td = s[2 + 2 * i] >> 4;
            it->ta = s[2 + 2 * i] & 15;
            if (it->td > 3 || it->ta > 3 || !dc_[it->td].defined || !ac_[it->ta].defined)
                return fail(violation("table Huffman du scan absente"));
            if (!qt_defined_[it->tq]) return fail(violation("table de quantification absente"));
            blocks_per_mcu += it->h * it->v;
            scan_.push_back(&*it);
        }
        if (ns > 1 && blocks_per_mcu > 10) return fail(violation("MCU de plus de 10 blocs"));
        const std::size_t tail = 1 + 2 * static_cast<std::size_t>(ns);
        if (s[tail] != 0 || s[tail + 1] != 63 || s[tail + 2] != 0)
            return fail(unsupported("scan non séquentiel (progressif)"));
        return Result<void>::success();
    }

    Result<void> decode_block(BitReader& br, Component& comp, std::uint8_t* out) {
        int coef[64] = {};
        const auto& q = qt_[comp.tq];
        const int t = decode_symbol(br, dc_[comp.td]);
        if (t < 0 || t > 11) return fail(violation("code DC invalide"));
        const int diff = t ? extend(br.get(t), t) : 0;
        comp.dc_pred += diff;
        coef[0] = comp.dc_pred * q[0];
        for (int k = 1; k < 64;) {
            const int rs = decode_symbol(br, ac_[comp.ta]);
            if (rs < 0) return fail(violation("code AC invalide"));
            const int r = rs >> 4, size = rs & 15;
            if (size == 0) {
                if (r != 15) break; // EOB
                k += 16;
                continue;
            }
            if (size > 10) return fail(violation("amplitude AC invalide"));
            k += r;
            if (k > 63) return fail(violation("coefficient hors du bloc"));
            coef[kZigzag[static_cast<std::size_t>(k)]] = extend(br.get(size), size) * q[static_cast<std::size_t>(k)];
            ++k;
        }
        if (br.overrun()) return fail(violation("flux entropique tronqué"));
        idct_block(coef, out, comp.stride);
        return Result<void>::success();
    }

    Result<std::size_t> decode_scan(std::size_t start) {
        BitReader br(data_.data(), data_.size(), start);
        for (auto* c : scan_) c->dc_pred = 0;
        const bool interleaved = scan_.size() > 1;
        std::uint32_t units_x, units_y;
        if (interleaved) {
            units_x = mcux_;
            units_y = mcuy_;
        } else {
            const auto* c = scan_[0];
            const std::uint32_t cw = (width_ * static_cast<std::uint32_t>(c->h) + hmax_ - 1) / hmax_;
            const std::uint32_t ch = (height_ * static_cast<std::uint32_t>(c->v) + vmax_ - 1) / vmax_;
            units_x = (cw + 7) / 8;
            units_y = (ch + 7) / 8;
        }
        std::uint32_t todo = restart_interval_;
        int next_rst = 0;
        for (std::uint32_t my = 0; my < units_y; ++my) {
            for (std::uint32_t mx = 0; mx < units_x; ++mx) {
                if (restart_interval_ != 0) {
                    if (todo == 0) {
                        if (!br.restart(next_rst++)) return Result<std::size_t>::failure(violation("marqueur RST attendu"));
                        for (auto* c : scan_) c->dc_pred = 0;
                        todo = restart_interval_;
                    }
                    --todo;
                }
                if (interleaved) {
                    for (auto* c : scan_)
                        for (int by = 0; by < c->v; ++by)
                            for (int bx = 0; bx < c->h; ++bx) {
                                const std::size_t px = (static_cast<std::size_t>(mx) * c->h + bx) * 8;
                                const std::size_t py = (static_cast<std::size_t>(my) * c->v + by) * 8;
                                if (auto r = decode_block(br, *c, c->plane.data() + py * c->stride + px); !r)
                                    return Result<std::size_t>::failure(r.error());
                            }
                } else {
                    auto* c = scan_[0];
                    const std::size_t px = static_cast<std::size_t>(mx) * 8, py = static_cast<std::size_t>(my) * 8;
                    if (auto r = decode_block(br, *c, c->plane.data() + py * c->stride + px); !r)
                        return Result<std::size_t>::failure(r.error());
                }
            }
        }
        for (auto* c : scan_) c->scanned = true;
        return Result<std::size_t>::success(br.next_marker_position());
    }

    Result<void> finish(DecodedImage& out) {
        if (!frame_seen_) return fail(violation("EOI sans image"));
        for (const auto& c : components_)
            if (!c.scanned) return fail(violation("composante jamais décodée"));
        DecodedImage image;
        image.width = width_;
        image.height = height_;
        image.rgba.resize(static_cast<std::size_t>(width_) * height_ * 4);
        const bool rgb = components_.size() == 3 && adobe_ && adobe_transform_ == 0;
        // Suréchantillonnage chroma interpolé (bilinéaire centré, équivalent du
        // « fancy upsampling » de libjpeg) : chaque composante est ramenée à la
        // pleine résolution AVANT la conversion de couleurs. Mesuré : +2 à +3 dB
        // en 4:2:0 sur image naturelle face au plus-proche-voisin.
        std::vector<std::uint8_t> full[3];
        for (std::size_t i = 0; i < components_.size(); ++i) {
            const auto& c = components_[i];
            if (c.h == hmax_ && c.v == vmax_) continue; // déjà pleine résolution
            const std::size_t cw = (static_cast<std::size_t>(width_) * static_cast<std::size_t>(c.h) + hmax_ - 1) / hmax_;
            const std::size_t ch = (static_cast<std::size_t>(height_) * static_cast<std::size_t>(c.v) + vmax_ - 1) / vmax_;
            // Position source en 1/256 d'échantillon : (x + ½)·h/hmax − ½.
            const auto axis = [](std::uint32_t n, int f, int fmax, std::size_t extent, std::vector<std::uint32_t>& i0,
                                  std::vector<std::uint32_t>& i1, std::vector<std::uint32_t>& w) {
                i0.resize(n); i1.resize(n); w.resize(n);
                for (std::uint32_t k = 0; k < n; ++k) {
                    long long pos = (static_cast<long long>(2 * k + 1) * f * 256) / (2 * fmax) - 128;
                    if (pos < 0) pos = 0;
                    std::size_t lo = static_cast<std::size_t>(pos >> 8);
                    std::uint32_t frac = static_cast<std::uint32_t>(pos & 255);
                    if (lo >= extent - 1) { lo = extent - 1; frac = 0; }
                    i0[k] = static_cast<std::uint32_t>(lo);
                    i1[k] = static_cast<std::uint32_t>(std::min(lo + 1, extent - 1));
                    w[k] = frac;
                }
            };
            std::vector<std::uint32_t> x0, x1, wx, y0, y1, wy;
            axis(width_, c.h, hmax_, cw, x0, x1, wx);
            axis(height_, c.v, vmax_, ch, y0, y1, wy);
            full[i].resize(static_cast<std::size_t>(width_) * height_);
            for (std::uint32_t y = 0; y < height_; ++y) {
                const std::uint8_t* ra = c.plane.data() + y0[y] * c.stride;
                const std::uint8_t* rb = c.plane.data() + y1[y] * c.stride;
                const std::uint32_t fy = wy[y];
                std::uint8_t* out_row = full[i].data() + static_cast<std::size_t>(y) * width_;
                for (std::uint32_t x = 0; x < width_; ++x) {
                    const std::uint32_t fx = wx[x];
                    const std::uint32_t top = ra[x0[x]] * (256 - fx) + ra[x1[x]] * fx;
                    const std::uint32_t bottom = rb[x0[x]] * (256 - fx) + rb[x1[x]] * fx;
                    out_row[x] = static_cast<std::uint8_t>((top * (256 - fy) + bottom * fy + 32768) >> 16);
                }
            }
        }
        // Toutes les composantes sont désormais en pleine résolution : accès direct.
        for (std::uint32_t y = 0; y < height_; ++y) {
            const std::uint8_t* rows[3] = {};
            for (std::size_t i = 0; i < components_.size(); ++i) {
                const auto& c = components_[i];
                rows[i] = full[i].empty() ? c.plane.data() + static_cast<std::size_t>(y) * c.stride
                                          : full[i].data() + static_cast<std::size_t>(y) * width_;
            }
            std::uint8_t* dst = image.rgba.data() + static_cast<std::size_t>(y) * width_ * 4;
            if (components_.size() == 1) {
                for (std::uint32_t x = 0; x < width_; ++x, dst += 4) {
                    dst[0] = dst[1] = dst[2] = rows[0][x];
                    dst[3] = 255;
                }
            } else if (rgb) {
                for (std::uint32_t x = 0; x < width_; ++x, dst += 4) {
                    dst[0] = rows[0][x]; dst[1] = rows[1][x]; dst[2] = rows[2][x]; dst[3] = 255;
                }
            } else {
                const std::uint8_t* py = rows[0];
                const std::uint8_t* pb = rows[1];
                const std::uint8_t* pr = rows[2];
                for (std::uint32_t x = 0; x < width_; ++x, dst += 4) {
                    // JFIF, virgule fixe 16 bits.
                    const int Y = (py[x] << 16) + 32768;
                    const int cb = pb[x] - 128;
                    const int cr = pr[x] - 128;
                    dst[0] = clamp_u8i((Y + 91881 * cr) >> 16);
                    dst[1] = clamp_u8i((Y - 22554 * cb - 46802 * cr) >> 16);
                    dst[2] = clamp_u8i((Y + 116130 * cb) >> 16);
                    dst[3] = 255;
                }
            }
        }
        out = std::move(image);
        return Result<void>::success();
    }

    std::span<const std::uint8_t> data_;
    JpegDecodeLimits limits_;
    std::uint16_t qt_[4][64] = {};
    bool qt_defined_[4] = {};
    HuffmanTable dc_[4], ac_[4];
    std::vector<Component> components_;
    std::vector<Component*> scan_;
    std::uint32_t width_ = 0, height_ = 0, mcux_ = 0, mcuy_ = 0;
    int hmax_ = 1, vmax_ = 1;
    std::uint32_t restart_interval_ = 0;
    bool frame_seen_ = false;
    bool adobe_ = false;
    std::uint8_t adobe_transform_ = 1;
};

// ---------------------------------------------------------------------------
// Encodage (baseline, tables de l'annexe K)
// ---------------------------------------------------------------------------

constexpr std::uint8_t kLumaQuant[64] = {
    16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55,
    14, 13, 16, 24, 40, 57, 69, 56, 14, 17, 22, 29, 51, 87, 80, 62,
    18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64, 81, 104, 113, 92,
    49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99};
constexpr std::uint8_t kChromaQuant[64] = {
    17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99,
    24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99};

constexpr std::uint8_t kDcLumaBits[16] = {0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0};
constexpr std::uint8_t kDcChromaBits[16] = {0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0};
constexpr std::uint8_t kDcValues[12] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
constexpr std::uint8_t kAcLumaBits[16] = {0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d};
constexpr std::uint8_t kAcLumaValues[162] = {
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07,
    0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0,
    0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28,
    0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49,
    0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69,
    0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89,
    0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7,
    0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5,
    0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2,
    0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
    0xf9, 0xfa};
constexpr std::uint8_t kAcChromaBits[16] = {0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77};
constexpr std::uint8_t kAcChromaValues[162] = {
    0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71,
    0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0,
    0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26,
    0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48,
    0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68,
    0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
    0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5,
    0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3,
    0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda,
    0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
    0xf9, 0xfa};

struct EncodeTable {
    std::uint16_t code[256] = {};
    std::uint8_t size[256] = {};
};

EncodeTable make_encode_table(const std::uint8_t bits[16], const std::uint8_t* values) {
    EncodeTable t;
    std::uint16_t code = 0;
    int k = 0;
    for (int len = 1; len <= 16; ++len) {
        for (int i = 0; i < bits[len - 1]; ++i, ++k) {
            t.code[values[k]] = code++;
            t.size[values[k]] = static_cast<std::uint8_t>(len);
        }
        code = static_cast<std::uint16_t>(code << 1);
    }
    return t;
}

class BitWriter {
public:
    explicit BitWriter(std::vector<std::uint8_t>& out) : out_(out) {}
    void put(std::uint32_t value, int bits) {
        acc_ = (acc_ << bits) | (value & ((1u << bits) - 1));
        count_ += bits;
        while (count_ >= 8) {
            const auto byte = static_cast<std::uint8_t>(acc_ >> (count_ - 8));
            out_.push_back(byte);
            if (byte == 0xFF) out_.push_back(0x00);
            count_ -= 8;
        }
        acc_ &= (1u << count_) - 1;
    }
    void flush() {
        if (count_ > 0) put(0x7F, 8 - count_); // bourrage par des 1
    }
private:
    std::vector<std::uint8_t>& out_;
    std::uint32_t acc_ = 0;
    int count_ = 0;
};

inline int bit_length(int v) {
    int a = v < 0 ? -v : v, n = 0;
    while (a) { ++n; a >>= 1; }
    return n;
}

void encode_block(BitWriter& bw, const float in[64], const std::uint16_t q[64], int& pred,
    const EncodeTable& dc, const EncodeTable& ac) {
    const auto& t = cos_table().c;
    float tmp[64];
    for (int y = 0; y < 8; ++y)
        for (int u = 0; u < 8; ++u) {
            float s = 0;
            for (int x = 0; x < 8; ++x) s += t[x][u] * in[y * 8 + x];
            tmp[y * 8 + u] = s;
        }
    int zz[64];
    for (int k = 0; k < 64; ++k) {
        const int nat = kZigzag[static_cast<std::size_t>(k)];
        const int v = nat / 8, u = nat % 8;
        float s = 0;
        for (int y = 0; y < 8; ++y) s += t[y][v] * tmp[y * 8 + u];
        const int limit = k == 0 ? 2047 : 1023;
        zz[k] = std::clamp(static_cast<int>(std::lround(s / static_cast<float>(q[k]))), -limit, limit);
    }
    const int diff = std::clamp(zz[0] - pred, -2047, 2047);
    pred += diff;
    int s = bit_length(diff);
    bw.put(dc.code[s], dc.size[s]);
    if (s) bw.put(static_cast<std::uint32_t>(diff < 0 ? diff + (1 << s) - 1 : diff), s);
    int run = 0;
    for (int k = 1; k < 64; ++k) {
        if (zz[k] == 0) { ++run; continue; }
        while (run > 15) { bw.put(ac.code[0xF0], ac.size[0xF0]); run -= 16; }
        s = bit_length(zz[k]);
        const int sym = (run << 4) | s;
        bw.put(ac.code[sym], ac.size[sym]);
        bw.put(static_cast<std::uint32_t>(zz[k] < 0 ? zz[k] + (1 << s) - 1 : zz[k]), s);
        run = 0;
    }
    if (run > 0) bw.put(ac.code[0x00], ac.size[0x00]);
}

void put_u16(std::vector<std::uint8_t>& o, unsigned v) {
    o.push_back(static_cast<std::uint8_t>(v >> 8));
    o.push_back(static_cast<std::uint8_t>(v & 0xFF));
}

void put_dht(std::vector<std::uint8_t>& o, int cls_id, const std::uint8_t bits[16], const std::uint8_t* values, int n) {
    o.push_back(0xFF); o.push_back(0xC4);
    put_u16(o, static_cast<unsigned>(2 + 1 + 16 + n));
    o.push_back(static_cast<std::uint8_t>(cls_id));
    o.insert(o.end(), bits, bits + 16);
    o.insert(o.end(), values, values + n);
}

} // namespace

Result<void> decode_jpeg(std::span<const std::uint8_t> jpeg, DecodedImage& out, const JpegDecodeLimits& limits) {
    Decoder decoder(jpeg, limits);
    return decoder.run(out);
}

Result<std::vector<std::uint8_t>> encode_jpeg(std::span<const std::uint8_t> rgba, std::uint32_t width,
    std::uint32_t height, const JpegEncodeOptions& options) {
    using R = Result<std::vector<std::uint8_t>>;
    if (width == 0 || height == 0 || width > 65535 || height > 65535)
        return R::failure(Error{ErrorCode::InvalidArgument, "dimensions d'encodage invalides", "jpeg"});
    if (rgba.size() != static_cast<std::size_t>(width) * height * 4)
        return R::failure(Error{ErrorCode::InvalidArgument, "tampon RGBA de taille incohérente", "jpeg"});
    if (options.quality < 1 || options.quality > 100)
        return R::failure(Error{ErrorCode::InvalidArgument, "qualité JPEG hors de 1..100", "jpeg"});

    const int scale = options.quality < 50 ? 5000 / options.quality : 200 - 2 * options.quality;
    std::uint16_t qy[64], qc[64]; // ordre zigzag
    for (int k = 0; k < 64; ++k) {
        const int nat = kZigzag[static_cast<std::size_t>(k)];
        qy[k] = static_cast<std::uint16_t>(std::clamp((kLumaQuant[nat] * scale + 50) / 100, 1, 255));
        qc[k] = static_cast<std::uint16_t>(std::clamp((kChromaQuant[nat] * scale + 50) / 100, 1, 255));
    }
    const bool sub = options.subsampling == ChromaSubsampling::Yuv420;
    const int ys = sub ? 2 : 1; // blocs Y par MCU sur chaque axe
    const std::uint32_t mcu = 8u * static_cast<std::uint32_t>(ys);
    const std::uint32_t mcux = (width + mcu - 1) / mcu, mcuy = (height + mcu - 1) / mcu;

    std::vector<std::uint8_t> o;
    o.reserve(static_cast<std::size_t>(width) * height / 4 + 1024);
    o.push_back(0xFF); o.push_back(0xD8);
    const std::uint8_t jfif[] = {0xFF, 0xE0, 0x00, 0x10, 'J', 'F', 'I', 'F', 0x00, 0x01, 0x01, 0x00, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00};
    o.insert(o.end(), std::begin(jfif), std::end(jfif));
    o.push_back(0xFF); o.push_back(0xDB); put_u16(o, 2 + 2 * 65);
    o.push_back(0x00); for (int k = 0; k < 64; ++k) o.push_back(static_cast<std::uint8_t>(qy[k]));
    o.push_back(0x01); for (int k = 0; k < 64; ++k) o.push_back(static_cast<std::uint8_t>(qc[k]));
    o.push_back(0xFF); o.push_back(0xC0); put_u16(o, 8 + 3 * 3);
    o.push_back(8); put_u16(o, height); put_u16(o, width); o.push_back(3);
    o.push_back(1); o.push_back(static_cast<std::uint8_t>((ys << 4) | ys)); o.push_back(0);
    o.push_back(2); o.push_back(0x11); o.push_back(1);
    o.push_back(3); o.push_back(0x11); o.push_back(1);
    put_dht(o, 0x00, kDcLumaBits, kDcValues, 12);
    put_dht(o, 0x10, kAcLumaBits, kAcLumaValues, 162);
    put_dht(o, 0x01, kDcChromaBits, kDcValues, 12);
    put_dht(o, 0x11, kAcChromaBits, kAcChromaValues, 162);
    if (options.restart_interval) {
        o.push_back(0xFF); o.push_back(0xDD); put_u16(o, 4); put_u16(o, options.restart_interval);
    }
    o.push_back(0xFF); o.push_back(0xDA); put_u16(o, 12); o.push_back(3);
    o.push_back(1); o.push_back(0x00);
    o.push_back(2); o.push_back(0x11);
    o.push_back(3); o.push_back(0x11);
    o.push_back(0); o.push_back(63); o.push_back(0);

    static const EncodeTable dcy = make_encode_table(kDcLumaBits, kDcValues);
    static const EncodeTable acy = make_encode_table(kAcLumaBits, kAcLumaValues);
    static const EncodeTable dcc = make_encode_table(kDcChromaBits, kDcValues);
    static const EncodeTable acc = make_encode_table(kAcChromaBits, kAcChromaValues);

    auto pixel = [&](std::uint32_t x, std::uint32_t y, float& Y, float& Cb, float& Cr) {
        x = std::min(x, width - 1);
        y = std::min(y, height - 1);
        const std::uint8_t* p = rgba.data() + (static_cast<std::size_t>(y) * width + x) * 4;
        const float r = p[0], g = p[1], b = p[2];
        Y = 0.299f * r + 0.587f * g + 0.114f * b;
        Cb = -0.168736f * r - 0.331264f * g + 0.5f * b + 128.0f;
        Cr = 0.5f * r - 0.418688f * g - 0.081312f * b + 128.0f;
    };

    BitWriter bw(o);
    int py = 0, pcb = 0, pcr = 0;
    std::uint32_t todo = options.restart_interval;
    int rst = 0;
    float yb[64], cbb[64], crb[64];
    float Y[16][16], Cb[16][16], Cr[16][16];
    for (std::uint32_t my = 0; my < mcuy; ++my) {
        for (std::uint32_t mx = 0; mx < mcux; ++mx) {
            if (options.restart_interval) {
                if (todo == 0) {
                    bw.flush();
                    o.push_back(0xFF);
                    o.push_back(static_cast<std::uint8_t>(0xD0 + (rst++ & 7)));
                    py = pcb = pcr = 0;
                    todo = options.restart_interval;
                }
                --todo;
            }
            for (std::uint32_t yy = 0; yy < mcu; ++yy)
                for (std::uint32_t xx = 0; xx < mcu; ++xx)
                    pixel(mx * mcu + xx, my * mcu + yy, Y[yy][xx], Cb[yy][xx], Cr[yy][xx]);
            for (int by = 0; by < ys; ++by)
                for (int bx = 0; bx < ys; ++bx) {
                    for (int y = 0; y < 8; ++y)
                        for (int x = 0; x < 8; ++x) yb[y * 8 + x] = Y[by * 8 + y][bx * 8 + x] - 128.0f;
                    encode_block(bw, yb, qy, py, dcy, acy);
                }
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x) {
                    if (sub) {
                        cbb[y * 8 + x] = (Cb[2 * y][2 * x] + Cb[2 * y][2 * x + 1] + Cb[2 * y + 1][2 * x] + Cb[2 * y + 1][2 * x + 1]) / 4.0f - 128.0f;
                        crb[y * 8 + x] = (Cr[2 * y][2 * x] + Cr[2 * y][2 * x + 1] + Cr[2 * y + 1][2 * x] + Cr[2 * y + 1][2 * x + 1]) / 4.0f - 128.0f;
                    } else {
                        cbb[y * 8 + x] = Cb[y][x] - 128.0f;
                        crb[y * 8 + x] = Cr[y][x] - 128.0f;
                    }
                }
            encode_block(bw, cbb, qc, pcb, dcc, acc);
            encode_block(bw, crb, qc, pcr, dcc, acc);
        }
    }
    bw.flush();
    o.push_back(0xFF); o.push_back(0xD9);
    return R::success(std::move(o));
}

} // namespace plpt::media
