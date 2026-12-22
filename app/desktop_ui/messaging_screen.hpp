#pragma once
// LDEVLINK237 — app/desktop_ui/messaging_screen.hpp
// Messagerie de groupe entre développeurs, dans l'esprit de Discord :
//   colonne 1 : salons textuels (#général, #frontend…) avec non-lus et mentions,
//               messages privés, carte « vous » ;
//   colonne 2 : fil du salon (messages groupés par auteur, avatars, réponses,
//               réactions, mentions surlignées, blocs de code, épinglés,
//               « X est en train d'écrire… »), compositeur avec @autocomplétion,
//               Entrée pour envoyer, Ctrl+Entrée pour une nouvelle ligne,
//               ↑ pour modifier son dernier message, Échap pour annuler ;
//   colonne 3 : membres en ligne / hors ligne, clic = message privé.
// L'écran ne fabrique rien : il affiche l'instantané du moteur (l'hôte est
// l'autorité) et n'émet que des commandes.
#include <imgui.h>
#include <imgui_internal.h> // ClearActiveID : recharger le compositeur pendant l'édition

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "design_system/components.hpp"
#include "design_system/themes.hpp"
#include "design_system/typography.hpp"
#include "engine/net/chat.hpp"
#include "engine/net/chat_hub.hpp"

namespace devlink::ui::chat {

// Réactions rapides : symboles du plan de base, rendus par la police de
// symboles fusionnée (les emoji couleur exigeraient FreeType).
inline constexpr const char* kReactionPalette[] = {
    "\xE2\x9C\x94", "\xE2\x9D\xA4", "\xE2\x98\x85", "\xE2\x98\xBA", "\xE2\x98\xB9", "\xE2\x9A\xA1",
    "\xE2\x98\x95", "\xE2\x9C\xA8", "\xE2\x9D\x93", "\xE2\x9C\x8B", "\xE2\x99\xAB", "\xE2\x98\x80"};

struct Member {
    std::uint64_t id = 0;
    std::string name;
    bool online = false;
    bool host = false;
    bool self = false;
};

struct Model {
    bool available = false;
    bool host_side = false;
    std::uint64_t self = 0;
    std::uint64_t revision = 0;
    std::string self_name;
    std::string session_name;
    std::string history_note;                          // hôte : état réel de l'historique
    std::vector<plpt::net::ChannelInfo> channels;
    std::vector<plpt::net::ChannelMessage> messages;   // triés par identifiant
    std::vector<plpt::net::TypingEntry> typing;
    std::vector<plpt::net::ChatLine> legacy;           // privés + événements système
    std::vector<Member> members;
};

struct Actions {
    std::function<bool(std::uint32_t, std::string, std::uint64_t)> post_channel;
    std::function<bool(plpt::net::ChannelActionKind, std::uint64_t, std::string)> act;
    std::function<bool(std::uint32_t)> typing;
    std::function<bool(std::uint64_t, std::string)> post_direct;
    std::function<bool(std::string, std::string, bool)> create_channel; // vide côté invité
    std::function<void(std::string)> notify;
};

struct UiState {
    std::uint32_t channel = plpt::net::kGeneralChannel;
    std::uint64_t dm_peer = 0;                         // 0 = vue salon
    std::map<std::uint32_t, std::uint64_t> last_read;  // dernier identifiant lu par salon
    std::map<std::uint64_t, std::size_t> dm_read;      // messages privés lus par pair
    std::uint64_t reply_to = 0;
    std::uint64_t editing = 0;
    std::uint64_t action_target = 0;
    bool open_react = false;
    bool open_delete = false;
    bool open_pins = false;
    bool open_new_channel = false;
    std::uint64_t highest_seen = 0;
    std::size_t legacy_seen = 0;
    bool primed = false;
    bool focus_input = false;
    bool scroll_to_bottom = true;
    char input[4097] = "";
    char new_channel[33] = "";
    char new_topic[161] = "";
    bool new_channel_host_only = false;
    std::chrono::steady_clock::time_point last_typing{};
    std::string previous_input;
    // Recherche dans tous les salons et saut vers un message.
    char search[96] = "";
    bool open_search = false;
    std::uint64_t jump_to = 0;            // message à centrer à la prochaine image
    std::uint64_t flash = 0;              // message mis en évidence après un saut
    double flash_until = 0.0;
    // Compteurs pour l'onglet « Messagerie » (calculés par watch()).
    std::size_t total_unread = 0;
    std::size_t total_mentions = 0;
};

// ---------------------------------------------------------------------------
// Outils
// ---------------------------------------------------------------------------
inline ImU32 user_color(std::uint64_t id) {
    static constexpr std::uint32_t palette[] = {0xE0A96D, 0x7FB685, 0x6FA8DC, 0xC27BA0,
        0xE57373, 0xE6C35C, 0x76A5AF, 0xB4A7D6, 0xD98C5F, 0x93C47D};
    const auto hex = palette[(id * 2654435761u) % (sizeof(palette) / sizeof(palette[0]))];
    return ImGui::ColorConvertFloat4ToU32(hex_to_imvec4(hex));
}

inline std::string initials(const std::string& name) {
    std::string out;
    bool take = true;
    for (std::size_t i = 0; i < name.size() && out.size() < 8;) {
        const auto c = static_cast<unsigned char>(name[i]);
        const std::size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
        if (name[i] == ' ' || name[i] == '-' || name[i] == '_') { take = true; ++i; continue; }
        if (take) {
            std::string glyph = name.substr(i, len);
            if (len == 1 && c >= 'a' && c <= 'z') glyph[0] = static_cast<char>(c - 32);
            out += glyph;
            take = false;
            if (out.size() >= 2 && len == 1) break;
        }
        i += len;
    }
    return out.empty() ? std::string("?") : out;
}

inline std::tm local_tm(std::uint64_t wall_ms) {
    const std::time_t t = static_cast<std::time_t>(wall_ms / 1000);
    std::tm out{};
#ifdef _WIN32
    localtime_s(&out, &t);
#else
    localtime_r(&t, &out);
#endif
    return out;
}

inline std::string clock_text(std::uint64_t wall_ms) {
    if (wall_ms < 1000000000000ull) return {}; // horloge non murale : pas d'heure inventée
    const auto tm = local_tm(wall_ms);
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%02d:%02d", tm.tm_hour, tm.tm_min);
    return buffer;
}

inline std::string day_label(std::uint64_t wall_ms) {
    if (wall_ms < 1000000000000ull) return {};
    const auto tm = local_tm(wall_ms);
    const auto now_ms = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count());
    const auto today = local_tm(now_ms);
    const auto yesterday = local_tm(now_ms - 86400000ull);
    const auto same = [](const std::tm& a, const std::tm& b) { return a.tm_year == b.tm_year && a.tm_yday == b.tm_yday; };
    if (same(tm, today)) return "Aujourd'hui";
    if (same(tm, yesterday)) return "Hier";
    char buffer[24];
    std::snprintf(buffer, sizeof(buffer), "%02d/%02d/%04d", tm.tm_mday, tm.tm_mon + 1, tm.tm_year + 1900);
    return buffer;
}

inline std::string excerpt(std::string_view body, std::size_t max_bytes = 80) {
    std::string out;
    for (std::size_t i = 0; i < body.size() && out.size() < max_bytes; ++i)
        out.push_back(body[i] == '\n' ? ' ' : body[i]);
    if (out.size() < body.size()) {
        while (!out.empty() && (static_cast<unsigned char>(out.back()) & 0xC0) == 0x80) out.pop_back();
        if (!out.empty() && static_cast<unsigned char>(out.back()) >= 0xC0) out.pop_back();
        out += "\xE2\x80\xA6";
    }
    return out;
}

inline const Member* find_member(const Model& m, std::uint64_t id) {
    for (const auto& member : m.members) if (member.id == id) return &member;
    return nullptr;
}

inline bool mentions_me(const plpt::net::ChannelMessage& message, std::uint64_t self) {
    if (message.deleted || message.sender.value == self) return false;
    if (message.mentions_everyone) return true;
    return std::any_of(message.mentions.begin(), message.mentions.end(),
        [&](plpt::ParticipantId id) { return id.value == self; });
}

inline const plpt::net::ChannelInfo* find_channel(const Model& m, std::uint32_t id) {
    for (const auto& c : m.channels) if (c.id == id) return &c;
    return nullptr;
}

inline const plpt::net::ChannelMessage* find_message(const Model& m, std::uint64_t id) {
    const auto it = std::lower_bound(m.messages.begin(), m.messages.end(), id,
        [](const plpt::net::ChannelMessage& msg, std::uint64_t v) { return msg.id < v; });
    return it != m.messages.end() && it->id == id ? &*it : nullptr;
}

inline bool is_dm_with(const plpt::net::ChatLine& line, std::uint64_t self, std::uint64_t peer) {
    return line.direct && ((line.sender.value == self && line.recipient.value == peer) ||
                           (line.sender.value == peer && line.recipient.value == self));
}

// Bord droit de la zone de contenu de la fenêtre courante (hors barre de défilement).
inline float content_right() {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    return window->WorkRect.Max.x;
}

struct Unread { std::size_t messages = 0; std::size_t mentions = 0; };

inline Unread channel_unread(const UiState& ui, const Model& m, std::uint32_t channel) {
    Unread u;
    const auto it = ui.last_read.find(channel);
    const std::uint64_t read = it == ui.last_read.end() ? 0 : it->second;
    for (const auto& msg : m.messages) {
        if (msg.channel != channel || msg.id <= read || msg.deleted || msg.sender.value == m.self) continue;
        ++u.messages;
        if (mentions_me(msg, m.self)) ++u.mentions;
    }
    return u;
}

inline std::size_t dm_total(const Model& m, std::uint64_t peer) {
    return static_cast<std::size_t>(std::count_if(m.legacy.begin(), m.legacy.end(),
        [&](const plpt::net::ChatLine& l) { return is_dm_with(l, m.self, peer); }));
}

inline std::size_t dm_unread(const UiState& ui, const Model& m, std::uint64_t peer) {
    const auto total = dm_total(m, peer);
    const auto it = ui.dm_read.find(peer);
    const std::size_t read = it == ui.dm_read.end() ? 0 : it->second;
    return total > read ? total - read : 0;
}

// Pastille de compteur (rouge = mention, discrète = non-lus).
inline void count_badge(ImDrawList* draw, ImVec2 right_center, std::size_t count, bool urgent) {
    if (count == 0) return;
    const auto& c = theme_colors();
    char text[8];
    std::snprintf(text, sizeof(text), "%zu", count > 99 ? std::size_t{99} : count);
    const ImVec2 size = ImGui::CalcTextSize(text);
    const float w = std::max(size.x + 10.0f, size.y + 4.0f);
    const ImVec2 a{right_center.x - w, right_center.y - size.y * 0.5f - 2.0f};
    const ImVec2 b{right_center.x, right_center.y + size.y * 0.5f + 2.0f};
    draw->AddRectFilled(a, b, ImGui::ColorConvertFloat4ToU32(urgent ? c.status_error : c.button_hovered), 9.0f);
    draw->AddText(ImVec2{a.x + (w - size.x) * 0.5f, a.y + 2.0f}, IM_COL32(255, 255, 255, 255), text);
}

inline void avatar(ImDrawList* draw, ImVec2 center, float radius, std::uint64_t id, const std::string& name,
    int presence /* -1 aucun, 0 hors ligne, 1 en ligne */) {
    draw->AddCircleFilled(center, radius, user_color(id), 32);
    const std::string text = initials(name);
    ImFont* font = current_fonts().card_title ? current_fonts().card_title : ImGui::GetFont();
    const float size = radius * 0.95f;
    const ImVec2 ts = font->CalcTextSizeA(size, 1000.0f, 0.0f, text.c_str());
    draw->AddText(font, size, ImVec2{center.x - ts.x * 0.5f, center.y - ts.y * 0.5f}, IM_COL32(255, 255, 255, 240), text.c_str());
    if (presence >= 0) {
        const auto& c = theme_colors();
        const ImVec2 dot{center.x + radius * 0.72f, center.y + radius * 0.72f};
        draw->AddCircleFilled(dot, radius * 0.36f, ImGui::ColorConvertFloat4ToU32(c.surface), 16);
        draw->AddCircleFilled(dot, radius * 0.24f,
            ImGui::ColorConvertFloat4ToU32(presence ? c.status_success : c.text_disabled), 16);
    }
}

// Texte riche à la Discord : retour à la ligne mot par mot, mentions @nom en
// pastille (accentuée si elle vous vise), liens http(s) soulignés et copiés
// d'un clic. Aucune ouverture de navigateur automatique (sécurité).
inline void rich_text(std::string_view text, float wrap_x, const std::vector<Member>* members, std::uint64_t self) {
    const auto& c = theme_colors();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    const float size = ImGui::GetFontSize();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float line_h = ImGui::GetTextLineHeight();
    const float gap = 3.0f;
    float x = origin.x, y = origin.y;
    const ImU32 text_color = ImGui::GetColorU32(ImGuiCol_Text);
    const auto newline = [&] { x = origin.x; y += line_h + gap; };
    const auto width_of = [&](std::string_view t) { return font->CalcTextSizeA(size, 1e9f, 0.0f, t.data(), t.data() + t.size()).x; };
    const auto emit = [&](std::string_view token, ImU32 color, int kind /*0 texte, 1 mention, 2 mention vous, 3 lien*/) {
        float w = width_of(token);
        const bool space = token == " ";
        if (x + w > wrap_x && x > origin.x) {
            newline();
            if (space) return;
        }
        // Mot plus long que la ligne : découpé à une frontière de caractère UTF-8.
        while (w > wrap_x - origin.x && token.size() > 1) {
            std::size_t cut = token.size();
            while (cut > 1 && width_of(token.substr(0, cut)) > wrap_x - x) {
                --cut;
                while (cut > 1 && (static_cast<unsigned char>(token[cut]) & 0xC0) == 0x80) --cut;
            }
            draw->AddText(font, size, ImVec2{x, y}, color, token.data(), token.data() + cut);
            token.remove_prefix(cut);
            newline();
            w = width_of(token);
        }
        if (kind == 1 || kind == 2) {
            const ImVec4 tint = kind == 2 ? c.status_warning : c.status_info;
            draw->AddRectFilled(ImVec2{x - 2.0f, y - 1.0f}, ImVec2{x + w + 2.0f, y + line_h + 1.0f},
                ImGui::ColorConvertFloat4ToU32(ImVec4(tint.x, tint.y, tint.z, 0.22f)), 4.0f);
        }
        draw->AddText(font, size, ImVec2{x, y}, color, token.data(), token.data() + token.size());
        if (kind == 3) {
            const ImVec2 a{x, y}, b{x + w, y + line_h};
            if (ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(a, b)) {
                draw->AddLine(ImVec2{a.x, b.y - 1.0f}, ImVec2{b.x, b.y - 1.0f}, color);
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ImGui::SetTooltip("Cliquer pour copier le lien");
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) ImGui::SetClipboardText(std::string(token).c_str());
            }
        }
        x += w;
    };
    // Mentions possibles, plus long nom d'abord (comme le moteur).
    std::vector<const Member*> order;
    if (members) for (const auto& m : *members) if (!m.name.empty()) order.push_back(&m);
    std::sort(order.begin(), order.end(), [](const Member* a, const Member* b) { return a->name.size() > b->name.size(); });
    const auto starts_with_ci = [&](std::size_t pos, std::string_view word) {
        if (pos + word.size() > text.size()) return false;
        for (std::size_t k = 0; k < word.size(); ++k)
            if (std::tolower(static_cast<unsigned char>(text[pos + k])) != std::tolower(static_cast<unsigned char>(word[k]))) return false;
        const std::size_t end = pos + word.size();
        return end == text.size() || !(std::isalnum(static_cast<unsigned char>(text[end])) || text[end] == '_' ||
                                       static_cast<unsigned char>(text[end]) >= 0x80);
    };
    std::size_t i = 0;
    while (i < text.size()) {
        const char ch = text[i];
        if (ch == '\n') { newline(); ++i; continue; }
        if (ch == ' ') { emit(" ", text_color, 0); ++i; continue; }
        if (ch == '@' && (i == 0 || text[i - 1] == ' ' || text[i - 1] == '\n')) {
            bool matched = false;
            for (const char* all : {"tous", "everyone", "here"}) {
                if (starts_with_ci(i + 1, all)) {
                    const std::size_t len = 1 + std::string_view(all).size();
                    emit(text.substr(i, len), ImGui::ColorConvertFloat4ToU32(c.status_warning), 2);
                    i += len; matched = true; break;
                }
            }
            if (!matched) {
                for (const auto* m : order) {
                    if (starts_with_ci(i + 1, m->name)) {
                        const std::size_t len = 1 + m->name.size();
                        const bool me = m->id == self;
                        emit(text.substr(i, len), ImGui::ColorConvertFloat4ToU32(me ? c.status_warning : c.status_info), me ? 2 : 1);
                        i += len; matched = true; break;
                    }
                }
            }
            if (matched) continue;
        }
        std::size_t end = i;
        while (end < text.size() && text[end] != ' ' && text[end] != '\n') ++end;
        if (end == i) ++end;
        const std::string_view word = text.substr(i, end - i);
        const bool link = word.rfind("http://", 0) == 0 || word.rfind("https://", 0) == 0;
        emit(word, link ? ImGui::ColorConvertFloat4ToU32(c.status_info) : text_color, link ? 3 : 0);
        i = end;
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2{std::max(1.0f, wrap_x - origin.x), y + line_h - origin.y});
}

// Texte avec blocs ```code``` rendus en police monospace sur fond distinct.
inline void message_body(std::string_view body, float wrap_x, const std::vector<Member>* members = nullptr, std::uint64_t self = 0) {
    const auto& c = theme_colors();
    std::size_t pos = 0;
    bool code = false;
    while (pos <= body.size()) {
        const auto fence = body.find("```", pos);
        std::string_view part = body.substr(pos, fence == std::string_view::npos ? std::string_view::npos : fence - pos);
        if (code) {
            // Première ligne d'un bloc = langage éventuel (```cpp) : ignorée à l'affichage.
            if (const auto nl = part.find('\n'); nl != std::string_view::npos && part.substr(0, nl).find(' ') == std::string_view::npos)
                part.remove_prefix(nl + 1);
            while (!part.empty() && part.back() == '\n') part.remove_suffix(1);
            ImGui::PushFont(current_fonts().code ? current_fonts().code : ImGui::GetFont());
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            const float width = std::max(80.0f, wrap_x - origin.x);
            const ImVec2 text_size = ImGui::CalcTextSize(part.data(), part.data() + part.size(), false, width - 16.0f);
            ImGui::GetWindowDrawList()->AddRectFilled(origin, ImVec2{origin.x + width, origin.y + text_size.y + 12.0f},
                ImGui::ColorConvertFloat4ToU32(c.badge_bg), 6.0f);
            ImGui::GetWindowDrawList()->AddRect(origin, ImVec2{origin.x + width, origin.y + text_size.y + 12.0f},
                ImGui::ColorConvertFloat4ToU32(c.border), 6.0f);
            ImGui::SetCursorScreenPos(ImVec2{origin.x + 8.0f, origin.y + 6.0f});
            ImGui::PushTextWrapPos(wrap_x - 8.0f);
            ImGui::TextColored(c.accent_light, "%.*s", static_cast<int>(part.size()), part.data());
            ImGui::PopTextWrapPos();
            ImGui::PopFont();
            ImGui::SetCursorScreenPos(ImVec2{origin.x, origin.y + text_size.y + 16.0f});
            ImGui::Dummy(ImVec2{0, 0});
        } else {
            while (!part.empty() && part.front() == '\n') part.remove_prefix(1);
            while (!part.empty() && part.back() == '\n') part.remove_suffix(1);
            if (!part.empty()) rich_text(part, wrap_x, members, self);
        }
        if (fence == std::string_view::npos) break;
        pos = fence + 3;
        code = !code;
    }
}

inline bool small_button(const char* label, const char* tooltip, bool active = false) {
    const auto& c = theme_colors();
    ImGui::PushStyleColor(ImGuiCol_Button, active ? ImVec4(c.accent_primary.x, c.accent_primary.y, c.accent_primary.z, 0.45f) : c.surface_elevated);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, c.button_hovered);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, c.button_active);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(7.0f, 3.0f));
    if (active) ImGui::PushStyleColor(ImGuiCol_Border, c.accent_light);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, active ? 1.0f : 0.0f);
    const bool clicked = ImGui::Button(label);
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(active ? 4 : 3);
    if (tooltip && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tooltip);
    return clicked;
}

inline void section_header(const char* text) {
    ImGui::Spacing();
    ImGui::PushFont(current_fonts().small ? current_fonts().small : ImGui::GetFont());
    ImGui::TextColored(theme_colors().text_disabled, "%s", text);
    ImGui::PopFont();
}

// ---------------------------------------------------------------------------
// Veille (appelée à chaque image, onglet visible ou non) : notifications de
// mention et de message privé, sans jamais dupliquer.
// ---------------------------------------------------------------------------
inline void watch(UiState& ui, const Model& m, const Actions& a, bool visible) {
    if (!m.available) return;
    std::uint64_t highest = ui.highest_seen;
    for (const auto& msg : m.messages) highest = std::max(highest, msg.id);
    if (!ui.primed) {
        ui.highest_seen = highest;
        ui.legacy_seen = m.legacy.size();
        ui.primed = true;
        return;
    }
    for (auto it = m.messages.rbegin(); it != m.messages.rend() && it->id > ui.highest_seen; ++it) {
        const bool here = visible && ui.dm_peer == 0 && ui.channel == it->channel;
        if (!here && mentions_me(*it, m.self) && a.notify) {
            const auto* ch = find_channel(m, it->channel);
            a.notify("@ " + it->sender_name + " vous mentionne dans #" + (ch ? ch->name : std::string("?")) +
                " : " + excerpt(it->body, 60));
        }
    }
    ui.highest_seen = highest;
    if (m.legacy.size() > ui.legacy_seen) {
        for (std::size_t i = ui.legacy_seen; i < m.legacy.size(); ++i) {
            const auto& line = m.legacy[i];
            if (!line.direct || line.sender.value == m.self) continue;
            const bool here = visible && ui.dm_peer == line.sender.value;
            if (!here && a.notify) a.notify("Message privé de " + line.sender_name + " : " + excerpt(line.body, 60));
        }
    }
    ui.legacy_seen = m.legacy.size();
    // Totaux pour l'onglet : non-lus de tous les salons et messages privés, hors
    // conversation actuellement affichée.
    ui.total_unread = ui.total_mentions = 0;
    for (const auto& channel : m.channels) {
        if (visible && ui.dm_peer == 0 && ui.channel == channel.id) continue;
        const Unread u = channel_unread(ui, m, channel.id);
        ui.total_unread += u.messages;
        ui.total_mentions += u.mentions;
    }
    for (const auto& member : m.members) {
        if (member.self || (visible && ui.dm_peer == member.id)) continue;
        const auto n = dm_unread(ui, m, member.id);
        ui.total_unread += n;
        ui.total_mentions += n; // un message privé vous vise toujours
    }
}

// Recherche insensible à la casse (ASCII) dans le corps des messages.
inline bool contains_ci(std::string_view haystack, std::string_view needle) {
    if (needle.empty()) return false;
    const auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(), [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    });
    return it != haystack.end();
}

// ---------------------------------------------------------------------------
// Colonne 1 : salons et messages privés
// ---------------------------------------------------------------------------
inline void render_sidebar(UiState& ui, const Model& m, const Actions& a) {
    const auto& c = theme_colors();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImGui::PushFont(current_fonts().card_title ? current_fonts().card_title : ImGui::GetFont());
    ImGui::TextColored(c.text_primary, "%s", m.session_name.empty() ? "Session" : m.session_name.c_str());
    ImGui::PopFont();
    ImGui::PushFont(current_fonts().small ? current_fonts().small : ImGui::GetFont());
    ImGui::TextColored(c.text_disabled, "LDEVLINK237 \xC2\xB7 %zu membre%s", m.members.size(), m.members.size() > 1 ? "s" : "");
    if (!m.history_note.empty()) {
        ImGui::TextColored(c.text_disabled, "\xE2\x8C\x9B historique");
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", m.history_note.c_str());
    }
    ImGui::PopFont();
    ImGui::Separator();

    section_header("SALONS TEXTUELS");
    if (a.create_channel) {
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 14.0f);
        if (ImGui::SmallButton("+##new_channel")) { ui.open_new_channel = true; }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Créer un salon");
    }
    const float width = ImGui::GetContentRegionAvail().x;
    for (const auto& channel : m.channels) {
        const bool selected = ui.dm_peer == 0 && ui.channel == channel.id;
        const Unread u = selected ? Unread{} : channel_unread(ui, m, channel.id);
        ImGui::PushID(static_cast<int>(channel.id));
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImGui::PushStyleColor(ImGuiCol_Header, c.button_default);
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, c.button_hovered);
        if (ImGui::Selectable("##ch", selected, 0, ImVec2(width, 26.0f))) {
            ui.channel = channel.id;
            ui.dm_peer = 0;
            ui.reply_to = ui.editing = 0;
            ui.scroll_to_bottom = true;
            ui.focus_input = true;
        }
        ImGui::PopStyleColor(2);
        if (ImGui::IsItemHovered() && !channel.topic.empty()) ImGui::SetTooltip("%s", channel.topic.c_str());
        const bool bright = selected || u.messages > 0;
        const ImU32 color = ImGui::ColorConvertFloat4ToU32(bright ? c.text_primary : c.text_secondary);
        const char* sigil = channel.host_only ? "\xE2\x9A\x91 " : "#  ";  // ⚑ annonces
        draw->AddText(ImVec2{origin.x + 8.0f, origin.y + 5.0f}, ImGui::ColorConvertFloat4ToU32(c.text_disabled), sigil);
        draw->AddText(ImVec2{origin.x + 28.0f, origin.y + 5.0f}, color, channel.name.c_str());
        if (u.messages > 0 && !selected)
            draw->AddCircleFilled(ImVec2{origin.x + 2.0f, origin.y + 13.0f}, 3.0f, ImGui::ColorConvertFloat4ToU32(c.text_primary));
        count_badge(draw, ImVec2{origin.x + width - 6.0f, origin.y + 13.0f}, u.mentions, true);
        ImGui::PopID();
    }

    section_header("MESSAGES PRIVÉS");
    bool any_dm = false;
    for (const auto& member : m.members) {
        if (member.self) continue;
        any_dm = true;
        const bool selected = ui.dm_peer == member.id;
        const std::size_t unread = selected ? 0 : dm_unread(ui, m, member.id);
        ImGui::PushID(static_cast<int>(member.id) + 100000);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImGui::PushStyleColor(ImGuiCol_Header, c.button_default);
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, c.button_hovered);
        if (ImGui::Selectable("##dm", selected, 0, ImVec2(width, 30.0f))) {
            ui.dm_peer = member.id;
            ui.reply_to = ui.editing = 0;
            ui.scroll_to_bottom = true;
            ui.focus_input = true;
        }
        ImGui::PopStyleColor(2);
        avatar(draw, ImVec2{origin.x + 16.0f, origin.y + 15.0f}, 11.0f, member.id, member.name, member.online ? 1 : 0);
        const std::string label = member.host ? "\xE2\x99\x9B " + member.name : member.name;
        draw->AddText(ImVec2{origin.x + 34.0f, origin.y + 7.0f},
            ImGui::ColorConvertFloat4ToU32(unread ? c.text_primary : (member.online ? c.text_secondary : c.text_disabled)), label.c_str());
        count_badge(draw, ImVec2{origin.x + width - 6.0f, origin.y + 15.0f}, unread, true);
        ImGui::PopID();
    }
    if (!any_dm) {
        ImGui::PushFont(current_fonts().small ? current_fonts().small : ImGui::GetFont());
        ImGui::TextColored(c.text_disabled, "Personne d'autre pour l'instant.");
        ImGui::PopFont();
    }

    // Carte « vous », ancrée en bas.
    const float card_h = 46.0f;
    const float bottom = ImGui::GetWindowPos().y + ImGui::GetWindowHeight() - card_h - 6.0f;
    if (ImGui::GetCursorScreenPos().y < bottom) {
        const ImVec2 a0{ImGui::GetWindowPos().x + 6.0f, bottom};
        const ImVec2 a1{ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - 6.0f, bottom + card_h};
        draw->AddRectFilled(a0, a1, ImGui::ColorConvertFloat4ToU32(c.background), 8.0f);
        avatar(draw, ImVec2{a0.x + 22.0f, a0.y + card_h * 0.5f}, 14.0f, m.self, m.self_name, 1);
        draw->AddText(ImVec2{a0.x + 44.0f, a0.y + 7.0f}, ImGui::ColorConvertFloat4ToU32(c.text_primary), m.self_name.c_str());
        draw->AddText(ImVec2{a0.x + 44.0f, a0.y + 25.0f}, ImGui::ColorConvertFloat4ToU32(c.status_success),
            m.host_side ? "en ligne \xC2\xB7 hôte" : "en ligne \xC2\xB7 invité");
    }

    // Création d'un salon (hôte).
    if (ui.open_new_channel) { ImGui::OpenPopup("Créer un salon"); ui.open_new_channel = false; }
    if (ImGui::BeginPopupModal("Créer un salon", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        text_muted("Nom en minuscules ; les espaces deviennent des tirets.");
        ImGui::SetNextItemWidth(320.0f);
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        const bool enter = ImGui::InputTextWithHint("##name", "ex. base-de-données", ui.new_channel, sizeof(ui.new_channel),
            ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::SetNextItemWidth(320.0f);
        ImGui::InputTextWithHint("##topic", "Sujet (facultatif)", ui.new_topic, sizeof(ui.new_topic));
        ImGui::Checkbox("Salon d'annonces (seul l'hôte publie)", &ui.new_channel_host_only);
        if (auto preview = plpt::net::normalize_channel_name(ui.new_channel)) {
            ImGui::TextColored(c.text_disabled, "Aperçu : #%s", preview.value().c_str());
        }
        ImGui::Spacing();
        if (button_primary("Créer") || enter) {
            if (a.create_channel && a.create_channel(ui.new_channel, ui.new_topic, ui.new_channel_host_only)) {
                if (a.notify) a.notify("Salon demandé au moteur de session");
                ui.new_channel[0] = ui.new_topic[0] = '\0';
                ui.new_channel_host_only = false;
                ImGui::CloseCurrentPopup();
            }
        }
        ImGui::SameLine();
        if (button_secondary("Annuler") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

// ---------------------------------------------------------------------------
// Colonne 2 : fil
// ---------------------------------------------------------------------------
inline void typing_line(const Model& m, std::uint32_t channel) {
    std::vector<std::string> names;
    for (const auto& t : m.typing)
        if (t.channel == channel && t.participant.value != m.self) names.push_back(t.name);
    ImGui::PushFont(current_fonts().small ? current_fonts().small : ImGui::GetFont());
    if (names.empty()) {
        ImGui::TextUnformatted(" ");
    } else {
        const int dots = static_cast<int>(ImGui::GetTime() * 3.0) % 3 + 1;
        std::string who;
        if (names.size() == 1) who = names[0] + " est en train d'écrire";
        else if (names.size() == 2) who = names[0] + " et " + names[1] + " écrivent";
        else who = "Plusieurs personnes écrivent";
        who.append(static_cast<std::size_t>(dots), '.');
        ImGui::TextColored(theme_colors().text_secondary, "%s", who.c_str());
    }
    ImGui::PopFont();
}

// Une ligne de message de salon. Rend vrai si la souris la survole.
inline void message_row(UiState& ui, const Model& m, const Actions& a, const plpt::net::ChannelMessage& msg,
    bool header, bool can_moderate) {
    const auto& c = theme_colors();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float left = ImGui::GetWindowPos().x + ImGui::GetStyle().WindowPadding.x;
    const float right = content_right();
    const float gutter = 56.0f;
    ImGui::PushID(static_cast<int>(msg.id & 0x7FFFFFFF));
    ImDrawListSplitter splitter;
    splitter.Split(draw, 2);
    splitter.SetCurrentChannel(draw, 1);
    const ImVec2 start = ImGui::GetCursorScreenPos();
    if (header) ImGui::Dummy(ImVec2{0, 8.0f});

    if (msg.reply_to != 0) {
        const auto* parent = find_message(m, msg.reply_to);
        ImGui::SetCursorScreenPos(ImVec2{left + gutter, ImGui::GetCursorScreenPos().y});
        ImGui::PushFont(current_fonts().small ? current_fonts().small : ImGui::GetFont());
        const ImVec2 p = ImGui::GetCursorScreenPos();
        draw->AddBezierCubic(ImVec2{left + 22.0f, p.y + 14.0f}, ImVec2{left + 22.0f, p.y + 6.0f},
            ImVec2{left + 28.0f, p.y + 6.0f}, ImVec2{left + gutter - 6.0f, p.y + 6.0f},
            ImGui::ColorConvertFloat4ToU32(c.border), 2.0f);
        if (parent) {
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(user_color(parent->sender.value)), "@%s", parent->sender_name.c_str());
            ImGui::SameLine();
            ImGui::TextColored(c.text_secondary, "%s", parent->deleted ? "message supprimé" : excerpt(parent->body, 70).c_str());
        } else {
            ImGui::TextColored(c.text_disabled, "réponse à un message plus ancien");
        }
        ImGui::PopFont();
    }

    if (header) {
        const ImVec2 p{left + gutter, ImGui::GetCursorScreenPos().y};
        avatar(draw, ImVec2{left + 22.0f, p.y + 17.0f}, 17.0f, msg.sender.value, msg.sender_name, -1);
        ImGui::SetCursorScreenPos(p);
        ImGui::PushFont(current_fonts().card_title ? current_fonts().card_title : ImGui::GetFont());
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(user_color(msg.sender.value)), "%s", msg.sender_name.c_str());
        ImGui::PopFont();
        const auto* member = find_member(m, msg.sender.value);
        if (member && member->host) {
            ImGui::SameLine();
            ImGui::PushFont(current_fonts().small ? current_fonts().small : ImGui::GetFont());
            status_pill("HÔTE", c.accent_light);
            ImGui::PopFont();
        }
        ImGui::SameLine();
        ImGui::PushFont(current_fonts().small ? current_fonts().small : ImGui::GetFont());
        ImGui::TextColored(c.text_disabled, "%s", clock_text(msg.sent_ms).c_str());
        if (msg.pinned) { ImGui::SameLine(); ImGui::TextColored(c.status_warning, "\xE2\x9A\x91 épinglé"); }
        ImGui::PopFont();
    }

    ImGui::SetCursorScreenPos(ImVec2{left + gutter, ImGui::GetCursorScreenPos().y});
    ImGui::BeginGroup();
    if (msg.deleted) {
        ImGui::TextColored(c.text_disabled, "Message supprimé");
    } else {
        ImGui::PushStyleColor(ImGuiCol_Text, c.text_primary);
        message_body(msg.body, right - 12.0f, &m.members, m.self);
        ImGui::PopStyleColor();
        if (msg.edited_ms != 0) {
            ImGui::PushFont(current_fonts().small ? current_fonts().small : ImGui::GetFont());
            ImGui::TextColored(c.text_disabled, "(modifié)");
            ImGui::PopFont();
        }
    }
    // Réactions : puce par symbole, surlignée si vous avez réagi ; clic = basculer.
    if (!msg.deleted && !msg.reactions.empty()) {
        for (const auto& reaction : msg.reactions) {
            const bool mine = std::any_of(reaction.users.begin(), reaction.users.end(),
                [&](plpt::ParticipantId id) { return id.value == m.self; });
            std::string tip;
            for (const auto& u : reaction.users) {
                const auto* who = find_member(m, u.value);
                if (!tip.empty()) tip += ", ";
                tip += who ? who->name : std::string("?");
            }
            const std::string label = reaction.emoji + " " + std::to_string(reaction.users.size()) + "##r" + reaction.emoji;
            if (small_button(label.c_str(), tip.c_str(), mine) && a.act)
                a.act(mine ? plpt::net::ChannelActionKind::ReactRemove : plpt::net::ChannelActionKind::ReactAdd, msg.id, reaction.emoji);
            ImGui::SameLine();
        }
        if (small_button("+##more", "Ajouter une réaction")) { ui.action_target = msg.id; ui.open_react = true; }
    }
    ImGui::EndGroup();
    ImGui::Dummy(ImVec2{0, 2.0f});
    const ImVec2 end = ImGui::GetCursorScreenPos();

    const ImVec2 r0{left - 4.0f, start.y};
    const ImVec2 r1{right, end.y};
    const bool hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && ImGui::IsMouseHoveringRect(r0, r1, false);
    splitter.SetCurrentChannel(draw, 0);
    if (ui.flash == msg.id && ImGui::GetTime() < ui.flash_until) {
        // Pulsation après un saut depuis la recherche.
        const float t = static_cast<float>(ui.flash_until - ImGui::GetTime()) / 2.0f;
        draw->AddRectFilled(r0, r1, ImGui::ColorConvertFloat4ToU32(ImVec4(c.status_info.x, c.status_info.y, c.status_info.z, 0.30f * t)));
        draw->AddRectFilled(r0, ImVec2{r0.x + 3.0f, r1.y}, ImGui::ColorConvertFloat4ToU32(c.status_info));
    } else if (mentions_me(msg, m.self)) {
        draw->AddRectFilled(r0, r1, ImGui::ColorConvertFloat4ToU32(ImVec4(c.status_warning.x, c.status_warning.y, c.status_warning.z, 0.10f)));
        draw->AddRectFilled(r0, ImVec2{r0.x + 3.0f, r1.y}, ImGui::ColorConvertFloat4ToU32(c.status_warning));
    } else if (ui.reply_to == msg.id || ui.editing == msg.id) {
        draw->AddRectFilled(r0, r1, ImGui::ColorConvertFloat4ToU32(ImVec4(c.accent_primary.x, c.accent_primary.y, c.accent_primary.z, 0.16f)));
        draw->AddRectFilled(r0, ImVec2{r0.x + 3.0f, r1.y}, ImGui::ColorConvertFloat4ToU32(c.accent_light));
    } else if (hovered) {
        draw->AddRectFilled(r0, r1, ImGui::ColorConvertFloat4ToU32(c.surface_elevated));
    }
    if (hovered && !header) {
        const std::string t = clock_text(msg.sent_ms);
        ImFont* small = current_fonts().small ? current_fonts().small : ImGui::GetFont();
        draw->AddText(small, small->LegacySize, ImVec2{left + 4.0f, start.y + 3.0f}, ImGui::ColorConvertFloat4ToU32(c.text_disabled), t.c_str());
    }
    splitter.Merge(draw);

    // Barre d'actions au survol, posée sur le coin haut-droit (comme Discord).
    if (hovered && !msg.deleted) {
        const bool own = msg.sender.value == m.self;
        float w = 4 * 30.0f + (own ? 60.0f : 0.0f) + (can_moderate ? 60.0f : 0.0f);
        ImGui::SetCursorScreenPos(ImVec2{r1.x - w - 8.0f, std::max(start.y - 12.0f, ImGui::GetWindowPos().y + 2.0f)});
        ImGui::BeginGroup();
        if (small_button("\xE2\x9C\x94##q1", "Réagir \xE2\x9C\x94") && a.act) a.act(plpt::net::ChannelActionKind::ReactAdd, msg.id, kReactionPalette[0]);
        ImGui::SameLine(0, 2);
        if (small_button("\xE2\x98\xBA+##react", "Ajouter une réaction")) { ui.action_target = msg.id; ui.open_react = true; }
        ImGui::SameLine(0, 2);
        if (small_button("\xE2\x86\xA9##reply", "Répondre")) { ui.reply_to = msg.id; ui.editing = 0; ui.focus_input = true; }
        if (own) {
            ImGui::SameLine(0, 2);
            if (small_button("\xE2\x9C\x8E##edit", "Modifier")) {
                ui.editing = msg.id;
                ui.reply_to = 0;
                std::snprintf(ui.input, sizeof(ui.input), "%s", msg.body.c_str());
                ui.focus_input = true;
            }
        }
        if (can_moderate) {
            ImGui::SameLine(0, 2);
            if (small_button(msg.pinned ? "\xE2\x9A\x90##pin" : "\xE2\x9A\x91##pin", msg.pinned ? "Désépingler" : "Épingler") && a.act)
                a.act(msg.pinned ? plpt::net::ChannelActionKind::Unpin : plpt::net::ChannelActionKind::Pin, msg.id, {});
        }
        if (own || can_moderate) {
            ImGui::SameLine(0, 2);
            if (small_button("\xE2\x9C\x96##del", "Supprimer")) { ui.action_target = msg.id; ui.open_delete = true; }
        }
        ImGui::EndGroup();
        ImGui::SetCursorScreenPos(end);
        ImGui::Dummy(ImVec2{0, 0});
    }
    ImGui::PopID();
}

inline void day_separator(const std::string& label) {
    if (label.empty()) return;
    const auto& c = theme_colors();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    ImGui::Dummy(ImVec2{0, 6.0f});
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float left = ImGui::GetWindowPos().x + ImGui::GetStyle().WindowPadding.x;
    const float right = content_right();
    const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
    const float mid = (left + right) * 0.5f;
    const ImU32 line = ImGui::ColorConvertFloat4ToU32(c.border);
    draw->AddLine(ImVec2{left, p.y + ts.y * 0.5f}, ImVec2{mid - ts.x * 0.5f - 10.0f, p.y + ts.y * 0.5f}, line);
    draw->AddLine(ImVec2{mid + ts.x * 0.5f + 10.0f, p.y + ts.y * 0.5f}, ImVec2{right, p.y + ts.y * 0.5f}, line);
    draw->AddText(ImVec2{mid - ts.x * 0.5f, p.y}, ImGui::ColorConvertFloat4ToU32(c.text_disabled), label.c_str());
    ImGui::Dummy(ImVec2{0, ts.y + 4.0f});
}

inline void new_messages_separator() {
    const auto& c = theme_colors();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float left = ImGui::GetWindowPos().x + ImGui::GetStyle().WindowPadding.x;
    const float right = content_right();
    const ImU32 red = ImGui::ColorConvertFloat4ToU32(c.status_error);
    draw->AddLine(ImVec2{left, p.y + 6.0f}, ImVec2{right - 60.0f, p.y + 6.0f}, red);
    draw->AddRectFilled(ImVec2{right - 58.0f, p.y}, ImVec2{right, p.y + 13.0f}, red, 3.0f);
    ImFont* small = current_fonts().small ? current_fonts().small : ImGui::GetFont();
    draw->AddText(small, small->LegacySize * 0.9f, ImVec2{right - 52.0f, p.y}, IM_COL32(255, 255, 255, 255), "NOUVEAU");
    ImGui::Dummy(ImVec2{0, 14.0f});
}

// Saisie : Entrée envoie, Ctrl+Entrée = nouvelle ligne, ↑ modifie le dernier
// message, Échap annule ; @ propose les membres. Rend vrai si soumis.
inline bool composer(UiState& ui, const Model& m, const char* placeholder, bool enabled, const char* disabled_reason,
    std::uint64_t last_own_message, const std::function<void()>& on_typing) {
    const auto& c = theme_colors();
    if (!enabled) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, c.surface_elevated);
        ImGui::BeginChild("##ro", ImVec2(0, 44.0f), ImGuiChildFlags_None);
        ImGui::SetCursorPos(ImVec2{14.0f, 13.0f});
        ImGui::TextColored(c.text_disabled, "\xE2\x9A\x91  %s", disabled_reason);
        ImGui::EndChild();
        ImGui::PopStyleColor();
        return false;
    }
    // Autocomplétion @mention sur le dernier mot.
    std::string text(ui.input);
    const auto cut = text.find_last_of(" \n");
    const std::string token = text.substr(cut == std::string::npos ? 0 : cut + 1);
    if (token.size() >= 1 && token[0] == '@') {
        const std::string prefix = token.substr(1);
        int shown = 0;
        for (const auto& member : m.members) {
            if (member.self || shown >= 6) continue;
            bool match = prefix.size() <= member.name.size();
            for (std::size_t i = 0; match && i < prefix.size(); ++i)
                match = std::tolower(static_cast<unsigned char>(prefix[i])) == std::tolower(static_cast<unsigned char>(member.name[i]));
            if (!match) continue;
            if (shown++ > 0) ImGui::SameLine();
            const std::string label = "@" + member.name + "##mention" + std::to_string(member.id);
            if (small_button(label.c_str(), "Mentionner")) {
                std::string next = text.substr(0, cut == std::string::npos ? 0 : cut + 1) + "@" + member.name + " ";
                std::snprintf(ui.input, sizeof(ui.input), "%s", next.c_str());
                ui.focus_input = true;
            }
        }
        if (m.host_side) {
            const std::string everyone = "tous";
            if (everyone.rfind(prefix, 0) == 0) {
                if (shown++ > 0) ImGui::SameLine();
                if (small_button("@tous##mention_all", "Notifier tout le monde (hôte)")) {
                    std::string next = text.substr(0, cut == std::string::npos ? 0 : cut + 1) + "@tous ";
                    std::snprintf(ui.input, sizeof(ui.input), "%s", next.c_str());
                    ui.focus_input = true;
                }
            }
        }
    }

    std::size_t lines = 1;
    for (const char* p = ui.input; *p; ++p) lines += *p == '\n';
    const float line_h = ImGui::GetTextLineHeight();
    const float height = std::clamp(line_h * static_cast<float>(lines) + 22.0f, 46.0f, 160.0f);
    const float send_w = 112.0f;
    if (ui.focus_input) { ImGui::SetKeyboardFocusHere(); ui.focus_input = false; }
    ImGui::PushStyleColor(ImGuiCol_FrameBg, c.surface_elevated);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(14.0f, 11.0f));
    const bool submitted = ImGui::InputTextMultiline("##composer", ui.input, sizeof(ui.input),
        ImVec2(ImGui::GetContentRegionAvail().x - send_w - 8.0f, height),
        ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_CtrlEnterForNewLine);
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    const bool active = ImGui::IsItemActive();
    if (ui.input[0] == '\0' && !active) {
        const ImVec2 r = ImGui::GetItemRectMin();
        ImGui::GetWindowDrawList()->AddText(ImVec2{r.x + 14.0f, r.y + 11.0f},
            ImGui::ColorConvertFloat4ToU32(c.text_disabled), placeholder);
    }
    if (active && ui.input[0] == '\0' && ImGui::IsKeyPressed(ImGuiKey_UpArrow) && last_own_message != 0) {
        if (const auto* own = find_message(m, last_own_message)) {
            ui.editing = own->id;
            ui.reply_to = 0;
            std::snprintf(ui.input, sizeof(ui.input), "%s", own->body.c_str());
            ImGui::ClearActiveID();
            ui.focus_input = true;
        }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape) && (ui.editing || ui.reply_to)) {
        if (ui.editing) ui.input[0] = '\0';
        ui.editing = ui.reply_to = 0;
    }
    if (ui.previous_input != ui.input) {
        ui.previous_input = ui.input;
        const auto now = std::chrono::steady_clock::now();
        if (ui.input[0] != '\0' && now - ui.last_typing > std::chrono::milliseconds(2500)) {
            ui.last_typing = now;
            if (on_typing) on_typing();
        }
    }
    ImGui::SameLine();
    const bool clicked = button_primary(ui.editing ? "Enregistrer" : "Envoyer \xE2\x9E\xA4", ImVec2(send_w, height));
    ImGui::PushFont(current_fonts().small ? current_fonts().small : ImGui::GetFont());
    ImGui::TextColored(c.text_disabled,
        "Entrée : envoyer  \xC2\xB7  Ctrl+Entrée : nouvelle ligne  \xC2\xB7  \xE2\x86\x91 : modifier votre dernier message  \xC2\xB7  @ : mentionner  \xC2\xB7  ``` : bloc de code");
    ImGui::PopFont();
    return submitted || clicked;
}

inline void render_channel(UiState& ui, const Model& m, const Actions& a) {
    const auto& c = theme_colors();
    const auto* channel = find_channel(m, ui.channel);
    if (!channel && !m.channels.empty()) { ui.channel = m.channels.front().id; channel = &m.channels.front(); }
    if (!channel) {
        empty_state("Salons en cours de chargement", "L'hôte publie la liste des salons dès votre admission.");
        return;
    }
    // En-tête : # nom — sujet · épinglés
    std::size_t pinned = 0;
    for (const auto& msg : m.messages) pinned += (msg.channel == channel->id && msg.pinned) ? 1 : 0;
    ImGui::PushFont(current_fonts().section_title ? current_fonts().section_title : ImGui::GetFont());
    ImGui::TextColored(c.text_disabled, channel->host_only ? "\xE2\x9A\x91" : "#");
    ImGui::SameLine();
    ImGui::TextColored(c.text_primary, "%s", channel->name.c_str());
    ImGui::PopFont();
    if (!channel->topic.empty()) {
        ImGui::SameLine();
        ImGui::TextColored(c.text_disabled, "|");
        ImGui::SameLine();
        ImGui::TextColored(c.text_secondary, "%s", channel->topic.c_str());
    }
    ImGui::SameLine(ImGui::GetContentRegionAvail().x + ImGui::GetCursorPosX() - 236.0f);
    if (small_button("\xE2\x8C\x95 Rechercher", "Rechercher dans tous les salons (Ctrl+F)") ||
        (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F) && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)))
        ui.open_search = true;
    ImGui::SameLine();
    const std::string pin_label = "\xE2\x9A\x91 Épinglés (" + std::to_string(pinned) + ")";
    if (small_button(pin_label.c_str(), "Messages épinglés de ce salon")) ui.open_pins = true;
    ImGui::Separator();

    // Fil
    const float composer_h = 120.0f + (ui.reply_to || ui.editing ? 28.0f : 0.0f);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0, 0, 0, 0));
    ImGui::BeginChild("##feed", ImVec2(0, -composer_h), ImGuiChildFlags_None);
    // Fil compact : les messages successifs d'un même auteur se lisent d'un bloc.
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 3.0f));
    std::uint64_t read = ui.last_read.count(channel->id) ? ui.last_read[channel->id] : 0;
    const plpt::net::ChannelMessage* previous = nullptr;
    std::string previous_day;
    bool shown_new = false, any = false;
    std::uint64_t last_own = 0, highest = read;
    // Événements système dans #général (arrivées, départs), intercalés à l'heure.
    std::vector<const plpt::net::ChatLine*> events;
    if (channel->id == plpt::net::kGeneralChannel)
        for (const auto& line : m.legacy) if (line.system) events.push_back(&line);
    std::size_t next_event = 0;
    const auto flush_events = [&](std::uint64_t until_ms) {
        while (next_event < events.size() && events[next_event]->sent_ms <= until_ms) {
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 56.0f);
            ImGui::PushFont(current_fonts().small ? current_fonts().small : ImGui::GetFont());
            ImGui::TextColored(c.status_success, "\xE2\x86\x92");
            ImGui::SameLine();
            ImGui::TextColored(c.text_secondary, "%s", events[next_event]->body.c_str());
            ImGui::SameLine();
            ImGui::TextColored(c.text_disabled, "%s", clock_text(events[next_event]->sent_ms).c_str());
            ImGui::PopFont();
            ++next_event;
            previous = nullptr;
        }
    };
    if (std::none_of(m.messages.begin(), m.messages.end(), [&](const auto& msg) { return msg.channel == channel->id; })) {
        ImGui::Dummy(ImVec2{0, 30.0f});
        ImGui::PushFont(current_fonts().hero_title ? current_fonts().hero_title : ImGui::GetFont());
        ImGui::TextColored(c.text_primary, "Bienvenue dans #%s !", channel->name.c_str());
        ImGui::PopFont();
        text_muted(channel->topic.empty() ? "C'est le début de ce salon." : channel->topic);
        text_muted("Dites bonjour à l'équipe, partagez un lien, un extrait de code entre ``` ou mentionnez quelqu'un avec @.");
    }
    for (const auto& msg : m.messages) {
        if (msg.channel != channel->id) continue;
        flush_events(msg.sent_ms);
        any = true;
        const std::string day = day_label(msg.sent_ms);
        if (day != previous_day) { day_separator(day); previous_day = day; previous = nullptr; }
        if (!shown_new && read != 0 && msg.id > read && msg.sender.value != m.self) { new_messages_separator(); shown_new = true; }
        const bool header = !previous || previous->sender != msg.sender || msg.reply_to != 0 || previous->deleted ||
            msg.sent_ms < previous->sent_ms || msg.sent_ms - previous->sent_ms > 7 * 60 * 1000;
        if (ui.jump_to == msg.id) {
            ImGui::SetScrollHereY(0.35f);
            ui.jump_to = 0;
            ui.flash = msg.id;
            ui.flash_until = ImGui::GetTime() + 2.0;
        }
        message_row(ui, m, a, msg, header, m.host_side);
        previous = &msg;
        if (msg.sender.value == m.self && !msg.deleted) last_own = msg.id;
        highest = std::max(highest, msg.id);
    }
    flush_events(~0ull);
    (void)any;
    // Suivi du bas : on colle au dernier message sauf si l'utilisateur remonte.
    const bool flashing = ui.flash != 0 && ImGui::GetTime() < ui.flash_until;
    if (!flashing && (ui.scroll_to_bottom || ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 30.0f)) ImGui::SetScrollHereY(1.0f);
    ui.scroll_to_bottom = false;
    // Lu dès qu'affiché et que la fenêtre a le focus.
    if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) || ImGui::IsWindowHovered())
        ui.last_read[channel->id] = highest;
    else if (!ui.last_read.count(channel->id)) ui.last_read[channel->id] = highest;

    // Popups contextuels (au niveau du fil, identifiants stables).
    ImGui::PopStyleVar(); // ItemSpacing du fil
    if (ui.open_react) { ImGui::OpenPopup("##react_palette"); ui.open_react = false; }
    if (ImGui::BeginPopup("##react_palette")) {
        int i = 0;
        for (const char* emoji : kReactionPalette) {
            if (i++ % 6 != 0) ImGui::SameLine();
            ImGui::PushFont(current_fonts().section_title ? current_fonts().section_title : ImGui::GetFont());
            if (ImGui::Button(emoji, ImVec2(36, 36)) && a.act) {
                a.act(plpt::net::ChannelActionKind::ReactAdd, ui.action_target, emoji);
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopFont();
        }
        ImGui::EndPopup();
    }
    if (ui.open_delete) { ImGui::OpenPopup("Supprimer le message"); ui.open_delete = false; }
    if (ImGui::BeginPopupModal("Supprimer le message", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        if (const auto* target = find_message(m, ui.action_target)) {
            text_muted("Ce message sera effacé pour tout le monde :");
            ImGui::TextColored(c.text_primary, "%s : %s", target->sender_name.c_str(), excerpt(target->body, 90).c_str());
        }
        ImGui::Spacing();
        if (button_danger("Supprimer") && a.act) {
            a.act(plpt::net::ChannelActionKind::Delete, ui.action_target, {});
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (button_secondary("Annuler") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    ImGui::EndChild();
    ImGui::PopStyleColor();

    if (ui.open_pins) { ImGui::OpenPopup("##pins"); ui.open_pins = false; }
    if (ImGui::BeginPopup("##pins")) {
        text_card_title("Messages épinglés");
        bool none = true;
        for (const auto& msg : m.messages) {
            if (msg.channel != channel->id || !msg.pinned) continue;
            none = false;
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(user_color(msg.sender.value)), "%s", msg.sender_name.c_str());
            ImGui::SameLine();
            ImGui::TextColored(c.text_disabled, "%s", clock_text(msg.sent_ms).c_str());
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 420.0f);
            ImGui::TextUnformatted(msg.body.c_str());
            ImGui::PopTextWrapPos();
            ImGui::Separator();
        }
        if (none) text_muted("Aucun message épinglé. L'hôte épingle depuis la barre d'actions d'un message.");
        ImGui::EndPopup();
    }

    if (ui.open_search) {
        ImGui::OpenPopup("##search");
        ui.open_search = false;
    }
    ImGui::SetNextWindowSize(ImVec2(520.0f, 0.0f));
    if (ImGui::BeginPopup("##search")) {
        text_card_title("Rechercher dans les salons");
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##q", "mot, nom, extrait de code\xE2\x80\xA6", ui.search, sizeof(ui.search));
        const std::string_view query(ui.search);
        std::size_t shown = 0, found = 0;
        if (query.size() >= 2) {
            ImGui::BeginChild("##results", ImVec2(0, 320.0f), ImGuiChildFlags_None);
            for (auto it = m.messages.rbegin(); it != m.messages.rend(); ++it) {
                const auto& msg = *it;
                if (msg.deleted || !(contains_ci(msg.body, query) || contains_ci(msg.sender_name, query))) continue;
                ++found;
                if (shown >= 50) continue;
                ++shown;
                const auto* ch = find_channel(m, msg.channel);
                ImGui::PushID(static_cast<int>(msg.id & 0x7FFFFFFF));
                const std::string head = "#" + (ch ? ch->name : std::string("?")) + "  \xC2\xB7  " + msg.sender_name + "  \xC2\xB7  " + clock_text(msg.sent_ms);
                if (ImGui::Selectable("##hit", false, 0, ImVec2(0, 40.0f))) {
                    ui.channel = msg.channel;
                    ui.dm_peer = 0;
                    ui.jump_to = msg.id;
                    ImGui::CloseCurrentPopup();
                }
                const ImVec2 r = ImGui::GetItemRectMin();
                ImGui::GetWindowDrawList()->AddText(ImVec2{r.x + 6.0f, r.y + 2.0f}, ImGui::ColorConvertFloat4ToU32(c.text_disabled), head.c_str());
                const std::string body = excerpt(msg.body, 90);
                ImGui::GetWindowDrawList()->AddText(ImVec2{r.x + 6.0f, r.y + 20.0f}, ImGui::ColorConvertFloat4ToU32(c.text_primary), body.c_str());
                ImGui::PopID();
            }
            ImGui::EndChild();
            ImGui::TextColored(c.text_disabled, found == 0 ? "Aucun résultat." : "%zu résultat%s%s", found, found > 1 ? "s" : "",
                found > shown ? " (50 plus récents affichés)" : "");
        } else {
            text_muted("Tapez au moins deux caractères. Entrée inutile : les résultats suivent la saisie.");
        }
        ImGui::EndPopup();
    }

    // Bandeau réponse / modification
    if (ui.reply_to || ui.editing) {
        const auto* target = find_message(m, ui.reply_to ? ui.reply_to : ui.editing);
        ImGui::PushFont(current_fonts().small ? current_fonts().small : ImGui::GetFont());
        if (ui.reply_to)
            ImGui::TextColored(c.text_secondary, "\xE2\x86\xA9 Réponse à %s : %s", target ? target->sender_name.c_str() : "?",
                target ? excerpt(target->body, 60).c_str() : "");
        else
            ImGui::TextColored(c.status_warning, "\xE2\x9C\x8E Modification de votre message (Échap pour annuler)");
        ImGui::SameLine();
        if (ImGui::SmallButton("\xE2\x9C\x96##cancel_context")) {
            if (ui.editing) ui.input[0] = '\0';
            ui.reply_to = ui.editing = 0;
        }
        ImGui::PopFont();
    }
    typing_line(m, channel->id);
    const bool can_post = !channel->host_only || m.host_side;
    const std::string placeholder = "Envoyer un message dans #" + channel->name;
    const std::uint32_t channel_id = channel->id;
    if (composer(ui, m, placeholder.c_str(), can_post, "Seul l'hôte publie dans ce salon d'annonces. Vous pouvez réagir aux messages.",
            last_own, [&] { if (a.typing) a.typing(channel_id); })) {
        std::string body(ui.input);
        while (!body.empty() && (body.back() == '\n' || body.back() == ' ')) body.pop_back();
        if (body.empty()) return;
        bool ok = false;
        if (ui.editing) ok = a.act && a.act(plpt::net::ChannelActionKind::Edit, ui.editing, body);
        else ok = a.post_channel && a.post_channel(channel_id, body, ui.reply_to);
        if (ok) {
            ui.input[0] = '\0';
            ui.reply_to = ui.editing = 0;
            ui.scroll_to_bottom = true;
        } else if (a.notify) {
            a.notify("Envoi refusé localement (session fermée ou file pleine)");
        }
        ui.focus_input = true;
    }
}

inline void render_direct(UiState& ui, const Model& m, const Actions& a) {
    const auto& c = theme_colors();
    const auto* peer = find_member(m, ui.dm_peer);
    if (!peer) { ui.dm_peer = 0; return; }
    ImGui::PushFont(current_fonts().section_title ? current_fonts().section_title : ImGui::GetFont());
    ImGui::TextColored(c.text_disabled, "@");
    ImGui::SameLine();
    ImGui::TextColored(c.text_primary, "%s", peer->name.c_str());
    ImGui::PopFont();
    ImGui::SameLine();
    ImGui::TextColored(peer->online ? c.status_success : c.text_disabled, peer->online ? "\xE2\x97\x8F en ligne" : "\xE2\x97\x8B hors ligne");
    ImGui::SameLine();
    ImGui::TextColored(c.text_disabled, "\xC2\xB7 l'hôte relaie les messages privés (pas de chiffrement de bout en bout entre invités)");
    ImGui::Separator();
    ImGui::BeginChild("##dm_feed", ImVec2(0, -96.0f), ImGuiChildFlags_None);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f, 3.0f));
    const plpt::net::ChatLine* previous = nullptr;
    std::size_t count = 0;
    const float left = ImGui::GetWindowPos().x + ImGui::GetStyle().WindowPadding.x;
    for (const auto& line : m.legacy) {
        if (!is_dm_with(line, m.self, ui.dm_peer)) continue;
        ++count;
        const bool header = !previous || previous->sender != line.sender;
        if (header) {
            ImGui::Dummy(ImVec2{0, 6.0f});
            const ImVec2 p = ImGui::GetCursorScreenPos();
            avatar(ImGui::GetWindowDrawList(), ImVec2{left + 22.0f, p.y + 17.0f}, 17.0f, line.sender.value, line.sender_name, -1);
            ImGui::SetCursorScreenPos(ImVec2{left + 56.0f, p.y});
            ImGui::PushFont(current_fonts().card_title ? current_fonts().card_title : ImGui::GetFont());
            ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(user_color(line.sender.value)), "%s", line.sender_name.c_str());
            ImGui::PopFont();
            ImGui::SameLine();
            ImGui::TextColored(c.text_disabled, "%s", clock_text(line.sent_ms).c_str());
        }
        ImGui::SetCursorScreenPos(ImVec2{left + 56.0f, ImGui::GetCursorScreenPos().y});
        ImGui::BeginGroup();
        message_body(line.body, content_right() - 12.0f, &m.members, m.self);
        ImGui::EndGroup();
        previous = &line;
    }
    if (count == 0) {
        ImGui::Dummy(ImVec2{0, 30.0f});
        const ImVec2 p = ImGui::GetCursorScreenPos();
        avatar(ImGui::GetWindowDrawList(), ImVec2{p.x + 36.0f, p.y + 36.0f}, 34.0f, peer->id, peer->name, peer->online ? 1 : 0);
        ImGui::Dummy(ImVec2{0, 80.0f});
        ImGui::PushFont(current_fonts().hero_title ? current_fonts().hero_title : ImGui::GetFont());
        ImGui::TextColored(c.text_primary, "%s", peer->name.c_str());
        ImGui::PopFont();
        text_muted("C'est le début de votre conversation privée avec " + peer->name + ".");
    }
    if (ui.scroll_to_bottom || ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 30.0f) ImGui::SetScrollHereY(1.0f);
    ui.scroll_to_bottom = false;
    ui.dm_read[ui.dm_peer] = count;
    ImGui::PopStyleVar();
    ImGui::EndChild();
    const std::string placeholder = "Message privé à @" + peer->name;
    if (composer(ui, m, placeholder.c_str(), peer->online, "Ce membre est hors ligne : les messages privés exigent qu'il soit connecté.",
            0, {})) {
        std::string body(ui.input);
        while (!body.empty() && (body.back() == '\n' || body.back() == ' ')) body.pop_back();
        if (!body.empty() && a.post_direct && a.post_direct(ui.dm_peer, body)) {
            ui.input[0] = '\0';
            ui.scroll_to_bottom = true;
        }
        ui.focus_input = true;
    }
}

// ---------------------------------------------------------------------------
// Colonne 3 : membres
// ---------------------------------------------------------------------------
inline void render_members(UiState& ui, const Model& m) {
    const auto& c = theme_colors();
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const float width = ImGui::GetContentRegionAvail().x;
    for (int online = 1; online >= 0; --online) {
        std::size_t n = 0;
        for (const auto& member : m.members) n += member.online == (online == 1) ? 1 : 0;
        if (n == 0) continue;
        const std::string title = std::string(online ? "EN LIGNE \xE2\x80\x94 " : "HORS LIGNE \xE2\x80\x94 ") + std::to_string(n);
        section_header(title.c_str());
        for (const auto& member : m.members) {
            if (member.online != (online == 1)) continue;
            ImGui::PushID(static_cast<int>(member.id) + 200000);
            const ImVec2 origin = ImGui::GetCursorScreenPos();
            if (ImGui::Selectable("##member", false, 0, ImVec2(width, 36.0f)) && !member.self) {
                ui.dm_peer = member.id;
                ui.scroll_to_bottom = true;
                ui.focus_input = true;
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(member.self ? "C'est vous" : "Clic : message privé");
            avatar(draw, ImVec2{origin.x + 18.0f, origin.y + 18.0f}, 14.0f, member.id, member.name, online);
            const ImU32 name_color = online ? user_color(member.id) : ImGui::ColorConvertFloat4ToU32(c.text_disabled);
            draw->AddText(ImVec2{origin.x + 40.0f, origin.y + (member.host ? 3.0f : 10.0f)}, name_color, member.name.c_str());
            ImFont* small = current_fonts().small ? current_fonts().small : ImGui::GetFont();
            if (member.host)
                draw->AddText(small, small->LegacySize, ImVec2{origin.x + 40.0f, origin.y + 20.0f},
                    ImGui::ColorConvertFloat4ToU32(c.accent_light), "\xE2\x99\x9B hôte de la session");
            const bool typing = std::any_of(m.typing.begin(), m.typing.end(),
                [&](const plpt::net::TypingEntry& t) { return t.participant.value == member.id; });
            if (typing)
                draw->AddText(small, small->LegacySize, ImVec2{origin.x + width - 34.0f, origin.y + 10.0f},
                    ImGui::ColorConvertFloat4ToU32(c.text_secondary), "\xE2\x9C\x8E\xE2\x80\xA6");
            ImGui::PopID();
        }
    }
}

// ---------------------------------------------------------------------------
// Écran complet
// ---------------------------------------------------------------------------
inline void render(UiState& ui, const Model& m, const Actions& a) {
    const auto& c = theme_colors();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float height = std::max(420.0f, avail.y - 4.0f);
    const float sidebar_w = std::clamp(avail.x * 0.19f, 200.0f, 270.0f);
    const float members_w = avail.x > 1100.0f ? std::clamp(avail.x * 0.16f, 180.0f, 240.0f) : 0.0f;
    const float center_w = avail.x - sidebar_w - members_w - (members_w > 0 ? 16.0f : 8.0f);

    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 10.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f, 12.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.panel);
    ImGui::BeginChild("##chat_sidebar", ImVec2(sidebar_w, height), ImGuiChildFlags_AlwaysUseWindowPadding);
    render_sidebar(ui, m, a);
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::SameLine(0, 8.0f);

    ImGui::PushStyleColor(ImGuiCol_ChildBg, c.surface);
    ImGui::BeginChild("##chat_center", ImVec2(center_w, height), ImGuiChildFlags_AlwaysUseWindowPadding);
    if (ui.dm_peer != 0) render_direct(ui, m, a);
    else render_channel(ui, m, a);
    ImGui::EndChild();
    ImGui::PopStyleColor();

    if (members_w > 0) {
        ImGui::SameLine(0, 8.0f);
        ImGui::PushStyleColor(ImGuiCol_ChildBg, c.panel);
        ImGui::BeginChild("##chat_members", ImVec2(members_w, height), ImGuiChildFlags_AlwaysUseWindowPadding);
        render_members(ui, m);
        ImGui::EndChild();
        ImGui::PopStyleColor();
    }
    ImGui::PopStyleVar(2);
}

} // namespace devlink::ui::chat
