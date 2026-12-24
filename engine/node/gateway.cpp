// LDEVLINK237 — engine/node/gateway.cpp
#include "gateway.hpp"

#include <algorithm>
#include <charconv>

#include "../core/digest.hpp"
#include "../core/random.hpp"
#include "../core/text.hpp"
#include "json.hpp"

namespace plpt::node {
using namespace std::chrono_literals;
namespace {

constexpr auto kIdle = 60s;       // connexion ouverte sans requête.
constexpr auto kAnswer = 120s;    // l'application locale peut être lente (compilation à la demande).
constexpr std::size_t kInjectWindow = 64 * 1024;
constexpr std::string_view kPrefix = "/__ldv/";

// Exécuté dans la page partagée. Ne lit rien d'elle : il ne fait que changer
// l'adresse des appels vers localhost, et proposer « Signaler un problème ».
constexpr std::string_view kShim = R"JS((()=>{'use strict';if(window.__ldv)return;window.__ldv=1;
const L=/^(localhost|127\.0\.0\.1|0\.0\.0\.0|\[::1\])$/i,here=location;
const map=(u,ws)=>{try{const x=new URL(u,document.baseURI);if(!L.test(x.hostname))return null;
if(L.test(here.hostname)&&x.port===here.port)return null;
const p=x.port||(/^(https|wss):$/.test(x.protocol)?'443':'80');
return (ws?(here.protocol==='https:'?'wss://':'ws://')+here.host:here.origin)+'/__ldv/p/'+p+x.pathname+x.search+x.hash}catch{return null}};
const F=window.fetch;window.fetch=function(i,o){try{if(i instanceof Request){const m=map(i.url);if(m)i=new Request(m,i)}else{const m=map(String(i));if(m)i=m}}catch{}return F.call(this,i,o)};
const O=XMLHttpRequest.prototype.open;XMLHttpRequest.prototype.open=function(m,u,...r){return O.call(this,m,map(String(u))||u,...r)};
const wrap=(N,ws)=>{const C=window[N];if(!C)return;window[N]=new Proxy(C,{construct(T,a,n){const m=map(String(a[0]),ws);if(m)a[0]=m;return Reflect.construct(T,a,n)}})};
wrap('WebSocket',1);wrap('EventSource',0);
if(navigator.sendBeacon){const B=navigator.sendBeacon.bind(navigator);navigator.sendBeacon=(u,d)=>B(map(String(u))||u,d)}
const fix=e=>{if(e.nodeType!==1)return;for(const a of['src','href','action','poster']){const v=e.getAttribute(a);if(v&&/^(https?:)?\/\//i.test(v)){const m=map(v);if(m)e.setAttribute(a,m)}}};
const tree=n=>{if(n.nodeType!==1)return;fix(n);n.querySelectorAll('[src],[href],[action],[poster]').forEach(fix)};
new MutationObserver(l=>{for(const m of l){if(m.type==='attributes')fix(m.target);else m.addedNodes.forEach(tree)}}).observe(document,{childList:true,subtree:true,attributes:true,attributeFilter:['src','href','action','poster']});
if(window.top!==window)return;
addEventListener('DOMContentLoaded',()=>{const h=document.createElement('div');h.style.cssText='all:initial;position:fixed;right:12px;bottom:12px;z-index:2147483647';
const r=h.attachShadow({mode:'closed'}),c=new CSSStyleSheet();c.replaceSync(`:host{color-scheme:light dark}*{box-sizing:border-box;font:500 15px/1.4 system-ui,sans-serif}
button{min-height:44px;border:0;border-radius:22px;padding:0 16px;background:#965936;color:#fff;cursor:pointer}button:focus-visible,textarea:focus-visible{outline:3px solid #D08A5B;outline-offset:2px}
form{width:min(320px,calc(100vw - 24px));padding:16px;border-radius:16px;background:#FFF;color:#1C1210;box-shadow:0 8px 32px #0004}
textarea{width:100%;min-height:88px;margin:8px 0 12px;padding:10px;border:1px solid #B9A79C;border-radius:10px;background:#FAF3EC;color:#1C1210;resize:vertical}
div{display:flex;gap:8px;justify-content:flex-end}.q{background:transparent;color:#6E5A50}[hidden]{display:none!important}p{margin:0;color:#6E5A50}`);r.adoptedStyleSheets=[c];// permis même quand l'application interdit les styles en ligne.
r.innerHTML=`<button id=o>Signaler</button><form hidden><label for=t>Qu’est-ce qui ne va pas ?</label><textarea id=t maxlength=2000 required></textarea><p role=status id=s></p><div><button type=button class=q id=x>Fermer</button><button>Envoyer</button></div></form>`;
const $=i=>r.getElementById(i),f=r.querySelector('form'),show=v=>{f.hidden=!v;$('o').hidden=v;(v?$('t'):$('o')).focus()};
$('o').onclick=()=>show(1);$('x').onclick=()=>show(0);r.addEventListener('keydown',e=>{e.stopPropagation();if(e.key==='Escape')show(0)});
f.onsubmit=async e=>{e.preventDefault();$('s').textContent='Envoi…';try{const a=await F('/__ldv/feedback',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({text:$('t').value,page:here.pathname+here.search,screen:innerWidth+' × '+innerHeight})});if(!a.ok)throw 0;$('t').value='';$('s').textContent='Merci, c’est envoyé.';setTimeout(()=>{$('s').textContent='';show(0)},1200)}catch{$('s').textContent='Pas envoyé. Vérifie ta connexion et réessaie.'}};
document.documentElement.append(h)});
})();)JS";
// La politique de sécurité (CSP) de l'application partagée reste en vigueur. Deux
// ajustements seulement : ses adresses « localhost:5400 » passent désormais par
// nous, et notre script d'aiguillage doit pouvoir se charger.
} // namespace
std::string adapt_policy(std::string_view policy, std::string& nonce) {
    std::string out;
    bool has_script = false;
    std::string fallback;
    while (!policy.empty()) {
        const auto semi = policy.find(';');
        std::string_view rest = policy.substr(0, semi);
        policy = semi == std::string_view::npos ? std::string_view() : policy.substr(semi + 1);
        std::string name, sources;
        bool self = false;
        while (!rest.empty()) {
            while (!rest.empty() && rest.front() == ' ') rest.remove_prefix(1);
            const auto space = rest.find(' ');
            std::string word(rest.substr(0, space));
            rest = space == std::string_view::npos ? std::string_view() : rest.substr(space + 1);
            if (word.empty()) continue;
            if (name.empty()) { name = word; for (char& c : name) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32); continue; }
            if (word.starts_with("'nonce-") && word.size() > 8 && word.find_first_of("\"<>") == std::string::npos) nonce = word.substr(7, word.size() - 8);
            std::string_view bare = word;
            if (const auto scheme = bare.find("://"); scheme != std::string_view::npos) bare.remove_prefix(scheme + 3);
            const auto colon = bare.rfind(':');
            const std::string_view host = colon != std::string_view::npos && bare.back() != ']' ? bare.substr(0, colon) : bare;
            if (host == "localhost" || host == "127.0.0.1" || host == "0.0.0.0" || host == "[::1]") word = "'self'";
            if (word == "'none'" && (name == "script-src" || name == "script-src-elem")) continue;
            if (word == "'self'") { if (self) continue; self = true; }
            sources += " " + word;
        }
        if (name.empty() || name == "upgrade-insecure-requests" || name == "report-uri" || name == "report-to") continue;
        if (name == "script-src" || name == "script-src-elem") { has_script = true; if (!self) sources += " 'self'"; }
        if (name == "default-src") fallback = sources;
        if (!out.empty()) out += "; ";
        out += name + sources;
    }
    if (!has_script && !fallback.empty() && fallback.find("'self'") == std::string::npos) out += "; script-src" + (fallback == " 'none'" ? std::string() : fallback) + " 'self'";
    return out;
}
namespace {

std::string page(std::string_view title, std::string_view text) {
    return "<!doctype html><html lang=fr><meta charset=utf-8><meta name=viewport content='width=device-width'><title>LDEVLINK237</title>"
        "<style>body{margin:0;min-height:100vh;display:grid;place-items:center;background:#17100E;color:#FAF0E6;font:17px/1.5 system-ui,sans-serif}"
        "main{max-width:26rem;padding:24px}h1{font-size:1.4rem;margin:0 0 8px}p{margin:0;color:#B9A79C}</style><main><h1>" + std::string(title) + "</h1><p>" + std::string(text) + "</p></main></html>";
}
constexpr std::string_view kPageHeaders = "Cache-Control: no-store\r\nContent-Security-Policy: default-src 'none'; style-src 'unsafe-inline'\r\n";

std::string random_id() {
    std::array<std::uint8_t, 32> raw{};
    return SecureRandom{}.fill(raw) ? to_hex(raw) : std::string();
}

bool local_name(std::string_view host) { return host == "localhost" || host == "127.0.0.1" || host == "0.0.0.0" || host == "[::1]"; }

// « http://localhost:5400/x » -> (5400, "/x"). Port 0 = ce n'est pas une adresse locale.
std::pair<std::uint16_t, std::string> local_url(std::string_view url) {
    const bool tls = url.starts_with("https://");
    if (!tls && !url.starts_with("http://")) return {0, {}};
    url.remove_prefix(tls ? 8 : 7);
    const auto slash = url.find_first_of("/?#");
    std::string_view authority = url.substr(0, slash);
    std::string rest(slash == std::string_view::npos ? "/" : url.substr(slash));
    if (rest[0] != '/') rest.insert(rest.begin(), '/');
    std::uint16_t port = tls ? 443 : 80;
    if (const auto colon = authority.rfind(':'); colon != std::string_view::npos && authority.back() != ']') {
        const auto digits = authority.substr(colon + 1);
        const auto [stop, error] = std::from_chars(digits.data(), digits.data() + digits.size(), port);
        if (error != std::errc{} || stop != digits.data() + digits.size()) return {0, {}};
        authority = authority.substr(0, colon);
    }
    return local_name(authority) ? std::pair{port, rest} : std::pair{std::uint16_t{0}, std::string()};
}

std::string lowered(std::string_view s) { std::string o(s); for (char& c : o) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32); return o; }

// Chemins par lesquels un serveur de développement livre les fichiers du projet
// lui-même : secrets, dépôt Git, cartes de sources, lecture du disque de Vite.
// Décodé deux fois : certains serveurs décodent encore après nous.
} // namespace
bool leaks_project(std::string_view target) {
    std::string path(target.substr(0, target.find('?')));
    for (int pass = 0; pass < 2; ++pass) {
        std::string next;
        const auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
        for (std::size_t i = 0; i < path.size(); ++i) {
            if (path[i] == '%' && i + 2 < path.size() && hex(path[i + 1]) >= 0 && hex(path[i + 2]) >= 0) { next.push_back(static_cast<char>(hex(path[i + 1]) * 16 + hex(path[i + 2]))); i += 2; }
            else next.push_back(path[i] == '\\' ? '/' : path[i]);
        }
        path = lowered(next);
    }
    if (path.ends_with(".map") || path.starts_with("/@fs/") || path.find("/@fs/") != std::string::npos) return true;
    for (std::size_t at = path.find("/."); at != std::string::npos; at = path.find("/.", at + 1)) {
        const std::string_view rest = std::string_view(path).substr(at + 1);
        if (!rest.starts_with(".well-known/") && !rest.starts_with(".vite/")) return true; // « .. » compris.
    }
    return false;
}
namespace {

// Corps d'une réponse, quel que soit son cadrage, livré par morceaux.
class Body {
public:
    Body(HttpReader& reader, const HttpHead& head, bool none) : reader_(reader) {
        chunked_ = head.has_token("transfer-encoding", "chunked");
        const auto length = content_length(head);
        if (none) left_ = 0;
        else if (!chunked_ && head.count("content-length") != 0) { valid_ = static_cast<bool>(length); left_ = length ? length.value() : 0; }
        else if (!chunked_) until_close_ = true;
        done_ = !chunked_ && !until_close_ && left_ == 0;
    }
    bool valid() const { return valid_; }
    bool done() const { return done_; }
    bool until_close() const { return until_close_; }
    Result<std::size_t> read(std::span<std::uint8_t> out) {
        if (done_) return Result<std::size_t>::success(0);
        if (chunked_ && left_ == 0) {
            auto line = reader_.line(1024, kAnswer);
            if (!line) return Result<std::size_t>::failure(line.error());
            const std::string text = line.value().substr(0, line.value().find(';'));
            std::uint64_t size = 0;
            const auto [stop, error] = std::from_chars(text.data(), text.data() + text.size(), size, 16);
            if (text.empty() || error != std::errc{} || (stop != text.data() + text.size() && *stop != ' ')) return bad();
            if (size == 0) {
                for (;;) { auto trailer = reader_.line(8192, kAnswer); if (!trailer) return Result<std::size_t>::failure(trailer.error()); if (trailer.value().empty()) break; }
                done_ = true;
                return Result<std::size_t>::success(0);
            }
            left_ = size;
        }
        auto got = reader_.read(until_close_ ? out : out.first(static_cast<std::size_t>(std::min<std::uint64_t>(out.size(), left_))), kAnswer);
        if (!got) return got;
        if (got.value() == 0) { done_ = true; return until_close_ ? got : bad(); }
        if (!until_close_) left_ -= got.value();
        if (chunked_ && left_ == 0) { auto crlf = reader_.line(2, kAnswer); if (!crlf || !crlf.value().empty()) return bad(); }
        if (!chunked_ && !until_close_ && left_ == 0) done_ = true;
        return got;
    }
private:
    static Result<std::size_t> bad() { return Result<std::size_t>::failure({ErrorCode::ProtocolViolation, "corps invalide", "passerelle"}); }
    HttpReader& reader_;
    bool chunked_ = false, until_close_ = false, done_ = false, valid_ = true;
    std::uint64_t left_ = 0;
};

// Après un « Upgrade », les octets passent tels quels dans les deux sens.
void splice(Stream& a, Stream& b, const std::atomic<bool>& stop, const std::function<bool()>& allowed) {
    std::array<std::uint8_t, 32 * 1024> chunk;
    auto checked = std::chrono::steady_clock::now();
    while (!stop) {
        if (std::chrono::steady_clock::now() - checked > 5s) { if (!allowed()) return; checked = std::chrono::steady_clock::now(); }
        bool moved = false;
        for (Stream* from : {&a, &b}) {
            Stream& to = from == &a ? b : a;
            auto got = from->try_read(chunk);
            if (!got) { if (got.error().code == ErrorCode::WouldBlock) continue; return; }
            if (got.value() == 0 || !to.write(std::span(chunk).first(got.value()), 20s)) return;
            moved = true;
        }
        if (moved) continue;
        PollEntry p[2];
        p[0].socket = a.native(); p[1].socket = b.native();
        p[0].want_read = p[1].want_read = true;
        if (!poll_sockets(p, 200ms) || p[0].failed || p[1].failed) return;
    }
}

} // namespace

Gateway::Gateway(Config config) : config_(std::move(config)) { allowed_.insert(config_.main_port); }
Gateway::~Gateway() { stop(); }

std::string Gateway::origin() const { return (config_.identity ? "https://" : "http://") + config_.address.display(port_); }

Result<void> Gateway::start() {
    const std::string id = random_id();
    if (id.empty()) return Result<void>::failure({ErrorCode::PlatformError, "aléa indisponible", "passerelle"});
    cookie_ = (config_.identity ? "__Host-ldv-" : "ldv-") + id.substr(0, 12);
    std::lock_guard moving(moving_);
    return listen(Port{0});
}
Result<void> Gateway::listen(Port wanted) {
    const auto handler = [this](Stream& stream, const IpAddress&) { serve(stream); };
    auto bound = server_.start(config_.address, wanted, config_.identity, handler);
    if (!bound && wanted.value != 0) bound = server_.start(config_.address, Port{0}, config_.identity, handler);
    if (!bound) return Result<void>::failure(bound.error());
    std::lock_guard lock(mutex_);
    port_ = bound.value();
    return Result<void>::success();
}
void Gateway::stop() {
    std::lock_guard moving(moving_);
    closed_ = true;
    server_.stop();
}
Result<void> Gateway::move(const IpAddress& address) {
    std::lock_guard moving(moving_);
    if (closed_) return Result<void>::success();
    server_.stop();
    if (!address.valid()) return Result<void>::success();
    { std::lock_guard lock(mutex_); config_.address = address; }
    return listen(port_);
}

Result<std::string> Gateway::open_url(std::uint64_t user) {
    const std::string ticket = random_id();
    if (ticket.empty()) return Result<std::string>::failure({ErrorCode::PlatformError, "aléa indisponible", "passerelle"});
    std::lock_guard lock(mutex_);
    const auto now = std::chrono::steady_clock::now();
    std::erase_if(tickets_, [&](const auto& t) { return t.second.until < now; });
    if (tickets_.size() >= 500) return Result<std::string>::failure({ErrorCode::RateLimited, "Trop d'ouvertures en attente. Réessaie dans une minute.", "passerelle"});
    tickets_[ticket] = {user, now + 60s};
    return Result<std::string>::success(origin() + "/__ldv/open?k=" + ticket);
}
void Gateway::allow(std::uint16_t port, bool on) {
    std::lock_guard lock(mutex_);
    if (port == config_.main_port || port == 0) return;
    if (on) { allowed_.insert(port); wanted_.erase(port); } else allowed_.erase(port);
}
std::set<std::uint16_t> Gateway::allowed() const { std::lock_guard lock(mutex_); return allowed_; }
std::set<std::uint16_t> Gateway::wanted() const { std::lock_guard lock(mutex_); return wanted_; }
std::size_t Gateway::guests() const { std::lock_guard lock(mutex_); std::set<std::uint64_t> all; for (const auto& [k, s] : sessions_) all.insert(s.user); return all.size(); }

std::uint64_t Gateway::session_of(const HttpHead& request) const {
    std::lock_guard lock(mutex_);
    for (const auto& [name, value] : request.headers) {
        if (name != "cookie") continue;
        std::string_view rest = value;
        while (!rest.empty()) {
            const auto semi = rest.find(';');
            std::string_view one = rest.substr(0, semi);
            while (!one.empty() && one.front() == ' ') one.remove_prefix(1);
            if (one.size() == cookie_.size() + 1 + 64 && one.starts_with(cookie_) && one[cookie_.size()] == '=')
                if (const auto found = sessions_.find(std::string(one.substr(cookie_.size() + 1))); found != sessions_.end()) return found->second.user;
            if (semi == std::string_view::npos) break;
            rest.remove_prefix(semi + 1);
        }
    }
    return 0;
}

void Gateway::serve(Stream& stream) {
    HttpReader reader(stream);
    const std::string host = config_.address.display(port_);
    for (;;) {
        auto got = reader.head(false, kIdle);
        if (!got || !got.value()) {
            if (!got && got.error().code != ErrorCode::TimedOut && got.error().code != ErrorCode::Disconnected && got.error().code != ErrorCode::Cancelled)
                (void)stream.write(http_response(400, "text/plain", "requete invalide", {}, false), 5s);
            return;
        }
        HttpHead request = std::move(*got.value());
        const auto reply = [&](int status, std::string_view type, const std::string& body, std::string_view extra, bool keep) {
            return static_cast<bool>(stream.write(http_response(status, type, body, extra, keep), 20s)) && keep;
        };
        // Un autre nom d'hôte signifie qu'un site tiers a fait pointer son nom ici (DNS rebinding).
        if (request.header("host") != host) { reply(421, "text/plain", "hote inconnu", {}, false); return; }
        if (request.path == "/__ldv/open") {
            const std::string ticket = query_value(request.query, "k"), session = random_id();
            std::uint64_t user = 0;
            {
                std::lock_guard lock(mutex_);
                if (const auto found = tickets_.find(ticket); found != tickets_.end()) {
                    if (found->second.until > std::chrono::steady_clock::now()) user = found->second.user;
                    tickets_.erase(found);
                }
                if (user != 0 && sessions_.size() < 2000) sessions_[session] = {user, {}};
            }
            if (user == 0 || session.empty()) { reply(403, "text/html; charset=utf-8", page("Ce lien a déjà servi", "Retourne dans la conversation et touche de nouveau « Ouvrir »."), kPageHeaders, false); return; }
            const std::string extra = "Set-Cookie: " + cookie_ + "=" + session + "; Path=/; HttpOnly; SameSite=Strict" + (config_.identity ? "; Secure" : "") + "\r\nCache-Control: no-store\r\n";
            // Page intermédiaire et non redirection : SameSite=Strict est alors envoyé dès la première requête.
            const std::string body = "<!doctype html><meta charset=utf-8><meta http-equiv=refresh content='0;url=/'><title>Ouverture</title>";
            if (!reply(200, "text/html; charset=utf-8", body, extra, true)) return;
            continue;
        }
        const std::uint64_t user = session_of(request);
        if (user == 0 || (config_.still_allowed && !config_.still_allowed(user))) {
            reply(403, "text/html; charset=utf-8", page("Accès réservé aux invités", "Ouvre cette application depuis la conversation LDEVLINK237."), kPageHeaders, false);
            return;
        }
        // Une page d'un autre site ne peut pas agir au nom de l'invité.
        const std::string_view from = request.header("origin");
        if (!from.empty() && from != origin() && (request.method != "GET" || request.has_token("connection", "upgrade"))) {
            reply(403, "text/plain", "origine refusee", {}, false);
            return;
        }
        if (request.path == "/__ldv/shim.js") {
            if (!reply(200, "text/javascript; charset=utf-8", std::string(kShim), "Cache-Control: private, max-age=3600\r\n", true)) return;
            continue;
        }
        if (request.path == "/__ldv/feedback") {
            const auto length = content_length(request);
            if (request.method != "POST" || !length || length.value() == 0 || length.value() > 16384) { reply(400, "text/plain", "invalide", {}, false); return; }
            std::string body(static_cast<std::size_t>(length.value()), '\0');
            for (std::size_t at = 0; at < body.size();) {
                auto part = reader.read(std::span(reinterpret_cast<std::uint8_t*>(body.data()) + at, body.size() - at), 20s);
                if (!part || part.value() == 0) return;
                at += part.value();
            }
            const auto json = Json::parse(body);
            const bool good = json && config_.on_feedback && config_.on_feedback({user, std::string((*json)["text"].text()), std::string((*json)["page"].text()),
                std::string((*json)["screen"].text()), 0});
            if (!reply(good ? 204 : 400, {}, {}, {}, true)) return;
            continue;
        }
        std::uint16_t port = config_.main_port;
        std::string path = request.target;
        if (path.starts_with(kPrefix)) {
            if (!path.starts_with("/__ldv/p/")) { reply(404, "text/plain", "inconnu", {}, false); return; }
            const std::size_t begin = 9, end = std::min(path.find_first_of("/?", begin), path.size());
            std::uint16_t asked = 0;
            const auto [stop, error] = std::from_chars(path.data() + begin, path.data() + end, asked);
            if (error != std::errc{} || stop != path.data() + end || asked == 0) { reply(404, "text/plain", "port invalide", {}, false); return; }
            port = asked;
            path = path.substr(end);
            if (path.empty() || path[0] != '/') path.insert(path.begin(), '/');
            bool open = false, fresh = false;
            {
                std::lock_guard lock(mutex_);
                open = allowed_.count(port) != 0;
                if (!open && wanted_.size() < 32) fresh = wanted_.insert(port).second;
            }
            if (!open) {
                if (fresh && config_.on_wanted) config_.on_wanted(port);
                reply(403, "text/plain; charset=utf-8", "Ce service n'est pas encore autorisé par la personne qui partage.", {}, false);
                return;
            }
        }
        if (leaks_project(path)) { reply(403, "text/plain; charset=utf-8", "Les fichiers du projet ne sont pas partagés.", {}, false); return; }
        if (!forward(stream, reader, request, port, path)) return;
    }
}

// Rend vrai si la connexion de l'invité peut servir une autre requête.
bool Gateway::forward(Stream& stream, HttpReader& reader, HttpHead& request, std::uint16_t port, const std::string& path) {
    const auto refuse = [&](int status, std::string_view title, std::string_view text) {
        (void)stream.write(http_response(status, "text/html; charset=utf-8", page(title, text), kPageHeaders, false), 5s);
        return false;
    };
    const bool chunked_upload = request.count("transfer-encoding") != 0;
    const auto length = content_length(request);
    if (!length || chunked_upload) return refuse(400, "Envoi non pris en charge", "L'envoi n'annonce pas clairement sa taille.");

    // Serveurs de développement : certains n'écoutent que sur ::1, d'autres que sur 127.0.0.1.
    std::unique_ptr<Stream> up;
    for (const IpFamily family : {IpFamily::Ipv4, IpFamily::Ipv6}) {
        auto made = Socket::create(TransportProtocol::Tcp, family);
        if (!made) continue;
        Socket socket = std::move(made).value();
        (void)socket.set_nonblocking(true);
        if (!connect_with_timeout(socket, IpAddress::loopback(family), Port{port}, 1500ms)) continue;
        (void)socket.set_no_delay(true);
        up = std::make_unique<Stream>(std::move(socket));
        break;
    }
    if (!up) return refuse(502, "L'application ne répond pas", "Elle est peut-être arrêtée. Préviens la personne qui la partage.");
    up->set_stop(&server_.stopping());

    const bool upgrade = request.has_token("connection", "upgrade") && !request.header("upgrade").empty();
    const std::string local_host = "localhost:" + std::to_string(port), main_origin = "http://localhost:" + std::to_string(config_.main_port);
    HttpHead out = request;
    for (const char* hop : {"connection", "keep-alive", "proxy-connection", "te", "trailer", "host", "accept-encoding", "x-forwarded-for", "x-forwarded-host", "forwarded"}) out.remove(hop);
    if (!upgrade) out.remove("upgrade");
    out.set("host", local_host);
    out.set("accept-encoding", "identity"); // la page doit rester lisible pour y ajouter le script.
    out.set("connection", upgrade ? "Upgrade" : "close");
    // L'application croit être ouverte depuis localhost, comme d'habitude.
    if (!out.header("origin").empty()) out.set("origin", main_origin);
    if (const std::string referer(out.header("referer")); referer.starts_with(origin())) out.set("referer", main_origin + referer.substr(origin().size()));
    // Nos cookies (ce partage et les autres) ne regardent pas l'application.
    std::string cookies;
    for (const auto& [name, value] : request.headers) if (name == "cookie") {
        std::string_view rest = value;
        while (!rest.empty()) {
            const auto semi = rest.find(';');
            std::string_view one = rest.substr(0, semi);
            while (!one.empty() && one.front() == ' ') one.remove_prefix(1);
            if (!one.empty() && !one.starts_with("__Host-ldv-") && !one.starts_with("ldv-")) { if (!cookies.empty()) cookies += "; "; cookies += one; }
            if (semi == std::string_view::npos) break;
            rest.remove_prefix(semi + 1);
        }
    }
    out.remove("cookie");
    if (!cookies.empty()) out.set("cookie", cookies);
    std::string head = request.method + " " + path + " HTTP/1.1\r\n";
    for (const auto& [name, value] : out.headers) head += name + ": " + value + "\r\n";
    head += "\r\n";
    if (!up->write(head, 20s)) return refuse(502, "L'application a coupé la connexion", "Réessaie.");
    std::array<std::uint8_t, 32 * 1024> chunk;
    for (std::uint64_t left = length.value(); left != 0;) {
        auto got = reader.read(std::span(chunk).first(static_cast<std::size_t>(std::min<std::uint64_t>(chunk.size(), left))), 60s);
        if (!got || got.value() == 0) return false;
        if (!up->write(std::span<const std::uint8_t>(chunk).first(got.value()), 60s)) return refuse(502, "L'application a coupé la connexion", "Réessaie.");
        left -= got.value();
    }

    HttpReader answer(*up);
    HttpHead response;
    do {
        auto got = answer.head(true, kAnswer);
        if (!got || !got.value()) return refuse(502, "Réponse illisible", "Ce service ne parle pas le langage du web. Ce n'est peut-être pas une application à partager.");
        response = std::move(*got.value());
    } while (response.status >= 100 && response.status < 200 && response.status != 101);

    const auto send_head = [&](const HttpHead& h) {
        std::string text = h.start + "\r\n";
        for (const auto& [name, value] : h.headers) text += name + ": " + value + "\r\n";
        return static_cast<bool>(stream.write(text + "\r\n", 20s));
    };
    if (response.status == 101) {
        if (!upgrade || !send_head(response)) return false;
        const std::string early = answer.take_buffered(), sent = reader.take_buffered();
        if (!stream.write(early, 20s) || !up->write(sent, 20s)) return false;
        const std::uint64_t user = session_of(request);
        splice(stream, *up, server_.stopping(), [&] { return (!config_.still_allowed || config_.still_allowed(user)) && allowed().count(port) != 0; });
        return false;
    }

    // Réponse : adresses « localhost » ramenées à la passerelle.
    std::string nonce;
    const std::string prefix = port == config_.main_port ? std::string() : "/__ldv/p/" + std::to_string(port);
    for (auto& [name, value] : response.headers) {
        if (name == "location") {
            if (const auto [target, rest] = local_url(value); target != 0) value = (target == config_.main_port ? "" : "/__ldv/p/" + std::to_string(target)) + rest;
            else if (value.starts_with("/") && !value.starts_with("//")) value = prefix + value;
        } else if (name == "content-security-policy") {
            value = adapt_policy(value, nonce);
        } else if (name == "access-control-allow-origin" && value != "*") {
            value = origin();
        } else if (name == "set-cookie") {
            std::string kept;
            for (std::size_t at = 0; at <= value.size();) {
                const auto semi = std::min(value.find(';', at), value.size());
                std::string part = value.substr(at, semi - at);
                part.erase(0, part.find_first_not_of(' ') == std::string::npos ? part.size() : part.find_first_not_of(' '));
                const std::string low = lowered(part);
                if (low.starts_with("domain=")) part.clear();
                else if (low.starts_with("path=") && !prefix.empty()) part = "Path=" + prefix + "/";
                if (!part.empty()) { if (!kept.empty()) kept += "; "; kept += part; }
                at = semi + 1;
            }
            value = kept;
        }
    }
    std::erase_if(response.headers, [](const auto& h) { return h.first == "set-cookie" && (h.second.starts_with("__Host-ldv-") || h.second.starts_with("ldv-")); });
    const bool no_body = request.method == "HEAD" || response.status == 204 || response.status == 304;
    Body body(answer, response, no_body);
    if (!body.valid()) return refuse(502, "Réponse illisible", "La longueur annoncée est incohérente.");
    const bool html = !no_body && lowered(response.header("content-type")).starts_with("text/html") && response.header("content-encoding").empty();
    for (const char* hop : {"connection", "keep-alive", "proxy-authenticate", "upgrade", "trailer"}) response.remove(hop);
    response.remove("transfer-encoding");
    response.start = "HTTP/1.1 " + std::to_string(response.status) + " " + (response.start.size() > 13 ? response.start.substr(13) : "");
    const bool rechunk = !no_body && (html || response.count("content-length") == 0);
    if (rechunk) { response.remove("content-length"); response.set("transfer-encoding", "chunked"); }
    if (html) { response.remove("etag"); response.remove("last-modified"); response.set("cache-control", "no-store"); }
    if (!send_head(response)) return false;
    const auto put = [&](std::string_view data) {
        if (data.empty()) return true;
        if (!rechunk) return static_cast<bool>(stream.write(data, 60s));
        char size[20];
        const auto end = std::to_chars(size, size + sizeof(size), data.size(), 16).ptr;
        std::string framed(size, end);
        framed += "\r\n";
        framed += data;
        framed += "\r\n";
        return static_cast<bool>(stream.write(framed, 60s));
    };
    const std::string tag = "<script" + (nonce.empty() ? std::string() : " nonce=\"" + nonce + "\"") + " src=\"/__ldv/shim.js\"></script>";
    std::string held;
    bool injected = !html;
    while (!body.done()) {
        auto got = body.read(chunk);
        if (!got) return false; // l'invité voit une réponse tronquée, jamais une réponse faussement complète.
        std::string_view data(reinterpret_cast<const char*>(chunk.data()), got.value());
        if (injected) { if (!put(data)) return false; continue; }
        held += data;
        const std::string low = lowered(held);
        std::size_t at = low.find("<head");
        if (at != std::string::npos && at + 5 < low.size() && low[at + 5] != '>' && low[at + 5] != ' ' && low[at + 5] != '\n') at = std::string::npos; // <header>
        if (at != std::string::npos) at = low.find('>', at);
        if (at == std::string::npos && held.size() < kInjectWindow && !body.done()) continue;
        if (at == std::string::npos) { const auto doctype = low.find("<!doctype"); at = doctype == std::string::npos ? std::string::npos : low.find('>', doctype); }
        held.insert(at == std::string::npos ? 0 : at + 1, tag);
        injected = true;
        if (!put(held)) return false;
        held.clear();
    }
    if (!held.empty() && !put(tag + held)) return false;
    if (rechunk && !stream.write(std::string_view("0\r\n\r\n"), 20s)) return false;
    return !request.has_token("connection", "close");
}

} // namespace plpt::node
