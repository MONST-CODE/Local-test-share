#pragma once
// LDEVLINK237 — engine/node/json.hpp — JSON strict et borné pour le nœud local.
// Lecture : UTF-8 validé, profondeur limitée, aucun octet après la valeur.
// Écriture : « < » est échappé, une chaîne ne peut donc jamais fermer une balise.
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace plpt::node {

class Json {
public:
    enum class Type : std::uint8_t { Null, Bool, Int, Real, Text, List, Map };
    using Member = std::pair<std::string, Json>;

    Json() = default;
    Json(bool value) : type_(Type::Bool), int_(value ? 1 : 0) {}
    Json(int value) : type_(Type::Int), int_(value) {}
    Json(unsigned value) : type_(Type::Int), int_(value) {}
    Json(std::int64_t value) : type_(Type::Int), int_(value) {}
    Json(std::uint64_t value) : type_(Type::Int), int_(static_cast<std::int64_t>(value)) {}
    Json(double value) : type_(Type::Real), real_(value) {}
    Json(const char* value) : type_(Type::Text), text_(value) {}
    Json(std::string_view value) : type_(Type::Text), text_(value) {}
    Json(std::string value) : type_(Type::Text), text_(std::move(value)) {}
    static Json list() { Json j; j.type_ = Type::List; return j; }
    static Json map() { Json j; j.type_ = Type::Map; return j; }
    static Json map(std::initializer_list<Member> members) { Json j = map(); j.map_ = members; return j; }

    Type type() const { return type_; }
    bool is_map() const { return type_ == Type::Map; }
    bool is_list() const { return type_ == Type::List; }
    bool is_text() const { return type_ == Type::Text; }
    bool is_null() const { return type_ == Type::Null; }

    // Accès tolérants : type inattendu = valeur neutre. La validation métier suit.
    const Json& operator[](std::string_view key) const;
    std::string_view text() const { return type_ == Type::Text ? std::string_view(text_) : std::string_view(); }
    std::int64_t integer(std::int64_t fallback = 0) const { return type_ == Type::Int ? int_ : fallback; }
    std::uint64_t id() const { return type_ == Type::Int && int_ > 0 ? static_cast<std::uint64_t>(int_) : 0; }
    bool truthy() const { return (type_ == Type::Bool || type_ == Type::Int) && int_ != 0; }
    const std::vector<Json>& items() const { return list_; }
    const std::vector<Member>& members() const { return map_; }

    Json& set(std::string key, Json value);
    Json& push(Json value) { type_ = Type::List; list_.push_back(std::move(value)); return *this; }

    std::string dump() const;
    static std::optional<Json> parse(std::string_view text);

private:
    void write(std::string& out) const;
    Type type_ = Type::Null;
    std::int64_t int_ = 0;
    double real_ = 0;
    std::string text_;
    std::vector<Json> list_;
    std::vector<Member> map_;
};

} // namespace plpt::node
