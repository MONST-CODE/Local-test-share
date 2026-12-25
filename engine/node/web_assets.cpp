// DEVSKY — engine/node/web_assets.cpp — interface embarquée dans l'exécutable :
// un seul fichier à copier, rien à installer à côté. Les chemins de .incbin sont
// relatifs à la racine du dépôt, d'où les scripts de construction compilent.
#include "node.hpp"

#ifdef _WIN32
#define LDV_SECTION ".section .rdata,\"dr\"\n"
#define LDV_SECTION_END ".text\n"
#else
#define LDV_SECTION ".section .rodata\n"
#define LDV_SECTION_END ".section .note.GNU-stack,\"\",@progbits\n.text\n"
#endif
#define LDV_EMBED(symbol, file) \
    __asm__(LDV_SECTION ".globl ldv_" #symbol "\n.globl ldv_" #symbol "_end\nldv_" #symbol ":\n.incbin \"" file "\"\nldv_" #symbol "_end:\n.byte 0\n" LDV_SECTION_END); \
    extern "C" const char ldv_##symbol[]; \
    extern "C" const char ldv_##symbol##_end[];

LDV_EMBED(index, "web/index.html")
LDV_EMBED(css, "web/app.css")
LDV_EMBED(app, "web/app.js")
LDV_EMBED(kit, "web/kit.js")
LDV_EMBED(netjs, "web/net.js")
LDV_EMBED(theme, "web/theme.js")
LDV_EMBED(settings, "web/settings.js")
LDV_EMBED(status, "web/status.js")
LDV_EMBED(poll, "web/poll.js")
LDV_EMBED(call, "web/call.js")
LDV_EMBED(more, "web/more.js")
LDV_EMBED(menus, "web/menus.js")
LDV_EMBED(secret, "web/secret.js")
LDV_EMBED(icon, "web/icon.svg")
LDV_EMBED(manifest, "web/app.webmanifest")

namespace plpt::node {
namespace {
std::string_view span_of(const char* begin, const char* end) { return {begin, static_cast<std::size_t>(end - begin)}; }
}
std::span<const WebAsset> web_assets() {
    static const WebAsset assets[] = {
        {"/index.html", "text/html; charset=utf-8", span_of(ldv_index, ldv_index_end)},
        {"/app.css", "text/css; charset=utf-8", span_of(ldv_css, ldv_css_end)},
        {"/app.js", "text/javascript; charset=utf-8", span_of(ldv_app, ldv_app_end)},
        {"/kit.js", "text/javascript; charset=utf-8", span_of(ldv_kit, ldv_kit_end)},
        {"/net.js", "text/javascript; charset=utf-8", span_of(ldv_netjs, ldv_netjs_end)},
        {"/call.js", "text/javascript; charset=utf-8", span_of(ldv_call, ldv_call_end)},
        {"/more.js", "text/javascript; charset=utf-8", span_of(ldv_more, ldv_more_end)},
        {"/menus.js", "text/javascript; charset=utf-8", span_of(ldv_menus, ldv_menus_end)},
        {"/secret.js", "text/javascript; charset=utf-8", span_of(ldv_secret, ldv_secret_end)},
        {"/theme.js", "text/javascript; charset=utf-8", span_of(ldv_theme, ldv_theme_end)},
        {"/settings.js", "text/javascript; charset=utf-8", span_of(ldv_settings, ldv_settings_end)},
        {"/status.js", "text/javascript; charset=utf-8", span_of(ldv_status, ldv_status_end)},
        {"/poll.js", "text/javascript; charset=utf-8", span_of(ldv_poll, ldv_poll_end)},
        {"/icon.svg", "image/svg+xml", span_of(ldv_icon, ldv_icon_end)},
        {"/app.webmanifest", "application/manifest+json", span_of(ldv_manifest, ldv_manifest_end)},
    };
    return assets;
}
} // namespace plpt::node
