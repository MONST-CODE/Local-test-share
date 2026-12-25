// DEVSKY — app/window/main.cpp — l'application Windows.
//
// Le même nœud et la même interface que `devsky`, dans une vraie fenêtre :
// pas de terminal, pas d'onglet. La fermer la range près de l'horloge, pour que les
// proches restent joignables ; « Quitter » arrête tout. WebView2 (le moteur d'Edge,
// fourni avec Windows) dessine les pages. S'il manque, le navigateur prend le relais.
#include <winsock2.h>
#include <windows.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "engine/core/digest.hpp"
#include "engine/core/product.hpp"
#include "engine/node/node.hpp"

#if __has_include(<WebView2.h>)
#define LDV_WEBVIEW 1
#include <WebView2.h>
#include <wrl/client.h>
#endif

namespace fs = std::filesystem;
using namespace plpt;

namespace {
constexpr wchar_t kClass[] = L"DEVSKY.Fenetre";
constexpr UINT kTray = WM_APP + 1, kShow = WM_APP + 2, kQuit = WM_APP + 3;
constexpr UINT kMenuOpen = 1, kMenuQuit = 2;
constexpr COLORREF kDark = RGB(0x21, 0x18, 0x15), kLight = RGB(0xff, 0xff, 0xff);

std::wstring wide(std::string_view text) {
    if (text.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), n);
    return out;
}
std::string narrow(std::wstring_view text) {
    if (text.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), n, nullptr, nullptr);
    return out;
}
fs::path environment(const wchar_t* name) { const wchar_t* value = _wgetenv(name); return value ? fs::path(value) : fs::path(); }
void open_outside(const std::wstring& what) { ShellExecuteW(nullptr, L"open", what.c_str(), nullptr, nullptr, SW_SHOWNORMAL); }
// Un lien reçu ne peut lancer qu'une page web : jamais un programme ni un fichier.
void open_link(const std::wstring& url) { if (url.starts_with(L"https://") || url.starts_with(L"http://")) open_outside(url); }
template <std::size_t N> void put(wchar_t (&to)[N], std::wstring_view text) {
    std::size_t n = std::min(text.size(), N - 1);
    if (n > 0 && n < text.size() && text[n - 1] >= 0xD800 && text[n - 1] < 0xDC00) --n; // jamais une moitié d'émoji.
    text.copy(to, n);
    to[n] = 0;
}

#ifdef LDV_WEBVIEW
using Microsoft::WRL::ComPtr;
// Objet de rappel COM minimal. MinGW n'a pas __uuidof ici : l'IID est toujours donné.
template <class I, class... A>
class Callback final : public I {
public:
    Callback(const IID& iid, std::function<HRESULT(A...)> fn) : iid_(iid), fn_(std::move(fn)) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** out) override {
        if (out == nullptr) return E_POINTER;
        *out = IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, iid_) ? static_cast<I*>(this) : nullptr;
        if (*out == nullptr) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override { const ULONG left = --refs_; if (left == 0) delete this; return left; }
    HRESULT STDMETHODCALLTYPE Invoke(A... args) override { return fn_(args...); }
private:
    std::atomic<ULONG> refs_{1};
    IID iid_;
    std::function<HRESULT(A...)> fn_;
};
template <class I, class... A, class F> ComPtr<I> callback(const IID& iid, F fn) { ComPtr<I> p; p.Attach(new Callback<I, A...>(iid, std::move(fn))); return p; }
template <class T, class U> bool query(const ComPtr<U>& from, const IID& iid, ComPtr<T>& to) { return from && SUCCEEDED(from->QueryInterface(iid, reinterpret_cast<void**>(to.ReleaseAndGetAddressOf()))); }
std::wstring take(LPWSTR text) { std::wstring out = text ? text : L""; CoTaskMemFree(text); return out; }
using CreateEnvironment = HRESULT(STDAPICALLTYPE*)(PCWSTR, PCWSTR, ICoreWebView2EnvironmentOptions*, ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler*);
#endif

struct App {
    HWND hwnd = nullptr;
    std::unique_ptr<node::Node> node;
    fs::path data;
    std::wstring origin;
    NOTIFYICONDATAW tray{};
    UINT taskbar = 0;
    std::int64_t conversation = 0, unread = 0; // conversation de la dernière alerte.
    bool dark = false, browser = false, first = true, told = false, over = false;
    int reloads = 0;
#ifdef LDV_WEBVIEW
    ComPtr<ICoreWebView2Environment> environment;
    ComPtr<ICoreWebView2Controller> controller;
    ComPtr<ICoreWebView2> view;
#endif

    int scaled(int n) const { return MulDiv(n, static_cast<int>(GetDpiForWindow(hwnd)), 96); }
    void home() {
        const std::wstring link = wide(node->owner_link());
#ifdef LDV_WEBVIEW
        if (view) { view->Navigate(link.c_str()); return; }
#endif
        open_outside(link);
    }
    void show() {
        if (browser) { home(); return; }
        if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE); else ShowWindow(hwnd, SW_SHOW);
        SetForegroundWindow(hwnd);
        visible(true);
    }
    void visible(bool on) {
#ifdef LDV_WEBVIEW
        if (controller) controller->put_IsVisible(on ? TRUE : FALSE);
#else
        (void)on;
#endif
    }
    void focus() { // seulement quand Windows nous donne le clavier : jamais en redimensionnant.
#ifdef LDV_WEBVIEW
        if (controller) controller->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
#endif
    }
    void fit() {
#ifdef LDV_WEBVIEW
        RECT r{};
        GetClientRect(hwnd, &r);
        if (controller) controller->put_Bounds(r);
#endif
    }

    // --- près de l'horloge ---
    void add_tray() {
        tray.cbSize = sizeof tray;
        tray.hWnd = hwnd;
        tray.uID = 1;
        tray.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
        tray.uCallbackMessage = kTray;
        tray.hIcon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
        if (tray.hIcon == nullptr) tray.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        put(tray.szTip, tip());
        Shell_NotifyIconW(NIM_ADD, &tray);
        tray.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &tray);
    }
    std::wstring tip() const { return unread > 0 ? L"DEVSKY, " + std::to_wstring(unread) + (unread > 1 ? L" messages non lus" : L" message non lu") : std::wstring(L"DEVSKY"); }
    void balloon(const std::wstring& head, const std::wstring& body) {
        NOTIFYICONDATAW n = tray;
        n.uFlags = NIF_INFO | NIF_SHOWTIP;
        n.dwInfoFlags = NIIF_USER | NIIF_NOSOUND | NIIF_RESPECT_QUIET_TIME; // le son se règle dans l'application.
        put(n.szInfoTitle, head);
        put(n.szInfo, body);
        Shell_NotifyIconW(NIM_MODIFY, &n);
    }
    void menu(int x, int y) {
        HMENU m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, kMenuOpen, L"Ouvrir DEVSKY");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING, kMenuQuit, L"Quitter (le groupe sera hors ligne)");
        SetMenuDefaultItem(m, kMenuOpen, FALSE);
        SetForegroundWindow(hwnd); // sans quoi le menu resterait ouvert.
        const auto picked = TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, x, y, hwnd, nullptr);
        DestroyMenu(m);
        if (picked == static_cast<int>(kMenuOpen)) show();
        if (picked == static_cast<int>(kMenuQuit)) DestroyWindow(hwnd);
    }

    // --- place et thème retrouvés à la prochaine ouverture ---
    void remember() const {
        WINDOWPLACEMENT p{};
        p.length = sizeof p;
        if (browser || !GetWindowPlacement(hwnd, &p)) return;
        const RECT& r = p.rcNormalPosition;
        std::ofstream(data / "fenetre.txt", std::ios::trunc) << r.left << ' ' << r.top << ' ' << r.right << ' ' << r.bottom << ' ' << (p.showCmd == SW_SHOWMAXIMIZED || (p.flags & WPF_RESTORETOMAXIMIZED) ? 1 : 0) << ' ' << (dark ? 1 : 0) << '\n';
    }
    int recall() { // rend la commande d'affichage.
        long left = 0, top = 0, right = 0, bottom = 0;
        int big = 0, night = 0;
        std::ifstream in(data / "fenetre.txt");
        if (in >> left >> top >> right >> bottom >> big >> night) {
            first = false;
            dark = night != 0;
            const RECT r{left, top, right, bottom};
            // Écran débranché depuis : on revient à la place par défaut.
            if (right - left >= 300 && bottom - top >= 300 && right - left < 20000 && bottom - top < 20000 && MonitorFromRect(&r, MONITOR_DEFAULTTONULL) != nullptr) {
                WINDOWPLACEMENT p{};
                p.length = sizeof p;
                p.showCmd = SW_HIDE;
                p.rcNormalPosition = r;
                SetWindowPlacement(hwnd, &p);
                return big ? SW_SHOWMAXIMIZED : SW_SHOWNORMAL;
            }
        }
        MONITORINFO m{};
        m.cbSize = sizeof m;
        GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTOPRIMARY), &m);
        const int w = std::min<int>(scaled(1180), m.rcWork.right - m.rcWork.left), h = std::min<int>(scaled(780), m.rcWork.bottom - m.rcWork.top);
        SetWindowPos(hwnd, nullptr, m.rcWork.left + (m.rcWork.right - m.rcWork.left - w) / 2, m.rcWork.top + (m.rcWork.bottom - m.rcWork.top - h) / 2, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        return SW_SHOWNORMAL;
    }
    void paint_theme() {
        // Barre de titre assortie (attribut 20, Windows 10 2004 et plus ; ignoré avant).
        using Set = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
        static const HMODULE dwm = LoadLibraryExW(L"dwmapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        static const Set set = dwm ? reinterpret_cast<Set>(reinterpret_cast<void*>(GetProcAddress(dwm, "DwmSetWindowAttribute"))) : nullptr;
        const BOOL on = dark ? TRUE : FALSE;
        const COLORREF caption = dark ? kDark : kLight;
        if (set != nullptr) { set(hwnd, 20, &on, sizeof on); set(hwnd, 35, &caption, sizeof caption); }
#ifdef LDV_WEBVIEW
        ComPtr<ICoreWebView2Controller2> c2;
        if (query(controller, IID_ICoreWebView2Controller2, c2)) c2->put_DefaultBackgroundColor({255, GetRValue(caption), GetGValue(caption), GetBValue(caption)});
#endif
        InvalidateRect(hwnd, nullptr, TRUE);
    }

    void from_page(const node::Json& m) {
        const auto t = m["t"].text();
        if (t == "theme") { dark = m["dark"].truthy(); paint_theme(); }
        else if (t == "notify") { conversation = m["conv"].integer(); balloon(wide(m["head"].text()), wide(m["body"].text())); }
        else if (t == "unread") {
            unread = m["n"].integer();
            put(tray.szTip, tip());
            Shell_NotifyIconW(NIM_MODIFY, &tray);
            SetWindowTextW(hwnd, unread > 0 ? (L"(" + std::to_wstring(unread) + L") DEVSKY").c_str() : L"DEVSKY");
        } else if (t == "home") home();
    }

    void use_browser() { browser = true; ShowWindow(hwnd, SW_HIDE); home(); balloon(L"DEVSKY est ouvert dans ton navigateur", L"Pour une vraie fenêtre, installe « Microsoft Edge WebView2 Runtime ». Pour arrêter : clic droit sur cette icône, puis Quitter."); }

#ifdef LDV_WEBVIEW
    // Sur certaines machines, WebView2 ouvre parfois la page sans `chrome.webview` : les
    // alertes et le thème ne nous parviendraient plus. On le vérifie, et on recharge.
    void check_link() {
        auto told_us = callback<ICoreWebView2ExecuteScriptCompletedHandler, HRESULT, LPCWSTR>(IID_ICoreWebView2ExecuteScriptCompletedHandler, [this](HRESULT hr, LPCWSTR result) -> HRESULT {
            if (over || !view || FAILED(hr) || result == nullptr) return S_OK;
            const bool linked = std::wstring_view(result) == L"true";
            if (linked && reloads == 0) return S_OK;
            std::ofstream(data / "fenetre-lien.txt", std::ios::app) << (linked ? "lien retrouve apres " : "lien absent, essai ") << reloads << '\n';
            if (linked) reloads = 0;
            else if (reloads < 3) {
                // Un nouveau lien personnel, et une adresse différente : sinon WebView2 ne
                // changerait que l'ancre, et le premier lancement perdrait son accès.
                std::wstring link = wide(node->owner_link());
                if (const auto hash = link.find(L'#'); hash != std::wstring::npos) link.insert(hash, L"?essai=" + std::to_wstring(++reloads));
                view->Navigate(link.c_str());
            } // au-delà, la page utilise les alertes du navigateur.
            return S_OK;
        });
        view->ExecuteScript(L"!!(window.chrome&&window.chrome.webview)", told_us.Get());
    }
    bool ours(const std::wstring& url) const { return url.starts_with(origin + L"/"); }
    // Rangée près de l'horloge, la page reçoit encore les messages et prévient. Le moteur
    // lui retire sinon sa priorité : sur un PC chargé, elle pouvait ne plus répondre du tout.
    static void keep_awake() {
        const wchar_t* const name = L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS";
        const std::wstring wanted = L"--disable-renderer-backgrounding";
        std::wstring now;
        if (const DWORD size = GetEnvironmentVariableW(name, nullptr, 0); size > 0) {
            now.resize(size);
            now.resize(GetEnvironmentVariableW(name, now.data(), size));
        }
        if (now.find(wanted) == std::wstring::npos) SetEnvironmentVariableW(name, (now.empty() ? wanted : now + L" " + wanted).c_str());
    }
    bool create() {
        const HMODULE loader = LoadLibraryExW(L"WebView2Loader.dll", nullptr, LOAD_LIBRARY_SEARCH_APPLICATION_DIR);
        const auto make = loader ? reinterpret_cast<CreateEnvironment>(reinterpret_cast<void*>(GetProcAddress(loader, "CreateCoreWebView2EnvironmentWithOptions"))) : nullptr;
        if (make == nullptr) return false;
        keep_awake();
        auto done = callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, HRESULT, ICoreWebView2Environment*>(IID_ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler, [this](HRESULT hr, ICoreWebView2Environment* e) -> HRESULT {
            if (over) return S_OK;
            if (FAILED(hr) || e == nullptr) { use_browser(); return S_OK; }
            environment = e;
            auto made = callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, HRESULT, ICoreWebView2Controller*>(IID_ICoreWebView2CreateCoreWebView2ControllerCompletedHandler, [this](HRESULT hr2, ICoreWebView2Controller* c) -> HRESULT {
                if (over) { if (c) c->Close(); return S_OK; }
                if (FAILED(hr2) || c == nullptr || FAILED(c->get_CoreWebView2(view.ReleaseAndGetAddressOf()))) { use_browser(); return S_OK; }
                controller = c;
                wire();
                return S_OK;
            });
            if (FAILED(environment->CreateCoreWebView2Controller(hwnd, made.Get()))) use_browser();
            return S_OK;
        });
        return SUCCEEDED(make(nullptr, (data / "fenetre").c_str(), nullptr, done.Get()));
    }
    void wire() {
        ComPtr<ICoreWebView2Settings> s;
        if (SUCCEEDED(view->get_Settings(s.GetAddressOf()))) {
            s->put_IsWebMessageEnabled(TRUE);
            s->put_AreDevToolsEnabled(FALSE);
            s->put_IsStatusBarEnabled(FALSE);
            s->put_AreHostObjectsAllowed(FALSE);
            s->put_IsBuiltInErrorPageEnabled(FALSE);
            ComPtr<ICoreWebView2Settings2> s2;
            LPWSTR agent = nullptr;
            if (query(s, IID_ICoreWebView2Settings2, s2) && SUCCEEDED(s2->get_UserAgent(&agent))) s2->put_UserAgent((take(agent) + L" DEVSKY").c_str());
            ComPtr<ICoreWebView2Settings3> s3;
            if (query(s, IID_ICoreWebView2Settings3, s3)) s3->put_AreBrowserAcceleratorKeysEnabled(FALSE); // Ctrl+R ou Ctrl+P n'ont pas de sens ici.
        }
        EventRegistrationToken token{};
        view->add_NavigationStarting(callback<ICoreWebView2NavigationStartingEventHandler, ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*>(IID_ICoreWebView2NavigationStartingEventHandler, [this](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* a) -> HRESULT {
            LPWSTR raw = nullptr;
            a->get_Uri(&raw);
            const std::wstring url = take(raw);
            if (!ours(url)) { a->put_Cancel(TRUE); open_link(url); } // cette fenêtre n'affiche que notre interface.
            return S_OK;
        }).Get(), &token);
        view->add_NavigationCompleted(callback<ICoreWebView2NavigationCompletedEventHandler, ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*>(IID_ICoreWebView2NavigationCompletedEventHandler, [this](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs* a) -> HRESULT {
            BOOL good = FALSE;
            a->get_IsSuccess(&good);
            if (good) check_link();
            return S_OK;
        }).Get(), &token);
        view->add_NewWindowRequested(callback<ICoreWebView2NewWindowRequestedEventHandler, ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs*>(IID_ICoreWebView2NewWindowRequestedEventHandler, [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* a) -> HRESULT {
            LPWSTR raw = nullptr;
            BOOL clicked = FALSE;
            a->put_Handled(TRUE);
            a->get_Uri(&raw);
            a->get_IsUserInitiated(&clicked);
            const std::wstring url = take(raw);
            if (clicked) open_link(url);
            return S_OK;
        }).Get(), &token);
        view->add_PermissionRequested(callback<ICoreWebView2PermissionRequestedEventHandler, ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs*>(IID_ICoreWebView2PermissionRequestedEventHandler, [this](ICoreWebView2*, ICoreWebView2PermissionRequestedEventArgs* a) -> HRESULT {
            LPWSTR raw = nullptr;
            COREWEBVIEW2_PERMISSION_KIND kind{};
            a->get_Uri(&raw);
            a->get_PermissionKind(&kind);
            // Le micro et la caméra ne s'allument que sur un geste dans notre page.
            const bool yes = ours(take(raw)) && (kind == COREWEBVIEW2_PERMISSION_KIND_MICROPHONE || kind == COREWEBVIEW2_PERMISSION_KIND_CAMERA || kind == COREWEBVIEW2_PERMISSION_KIND_CLIPBOARD_READ || kind == COREWEBVIEW2_PERMISSION_KIND_NOTIFICATIONS);
            return a->put_State(yes ? COREWEBVIEW2_PERMISSION_STATE_ALLOW : COREWEBVIEW2_PERMISSION_STATE_DENY);
        }).Get(), &token);
        view->add_WebMessageReceived(callback<ICoreWebView2WebMessageReceivedEventHandler, ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs*>(IID_ICoreWebView2WebMessageReceivedEventHandler, [this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* a) -> HRESULT {
            LPWSTR from = nullptr, text = nullptr;
            a->get_Source(&from);
            a->get_WebMessageAsJson(&text);
            const bool good = ours(take(from));
            const std::wstring body = take(text);
            if (good && body.size() < 4096) if (const auto json = node::Json::parse(narrow(body)); json && json->is_map()) from_page(*json);
            return S_OK;
        }).Get(), &token);
        view->add_ProcessFailed(callback<ICoreWebView2ProcessFailedEventHandler, ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs*>(IID_ICoreWebView2ProcessFailedEventHandler, [this](ICoreWebView2*, ICoreWebView2ProcessFailedEventArgs* a) -> HRESULT {
            COREWEBVIEW2_PROCESS_FAILED_KIND kind{};
            a->get_ProcessFailedKind(&kind);
            if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_RENDER_PROCESS_EXITED) view->Reload();
            if (kind == COREWEBVIEW2_PROCESS_FAILED_KIND_BROWSER_PROCESS_EXITED) PostMessageW(hwnd, kShow, 1, 0); // tout le moteur est tombé : on le relance.
            return S_OK;
        }).Get(), &token);
        paint_theme();
        fit();
        visible(IsWindowVisible(hwnd) && !IsIconic(hwnd));
        if (GetFocus() == hwnd) focus();
        home();
    }
#else
    bool create() { return false; }
#endif
};
App* app = nullptr;

LRESULT CALLBACK window(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    if (app == nullptr || app->hwnd != hwnd) return DefWindowProcW(hwnd, message, w, l);
    if (message == app->taskbar && message != 0) { app->add_tray(); return 0; } // l'Explorateur a redémarré.
    switch (message) {
    case WM_SIZE: app->fit(); if (w == SIZE_MINIMIZED) app->visible(false); else if (IsWindowVisible(hwnd)) app->visible(true); return 0;
    case WM_SHOWWINDOW: if (w == FALSE) app->visible(false); break;
    case WM_SETFOCUS: app->focus(); return 0;
#ifdef LDV_WEBVIEW
    case WM_MOVE: if (app->controller) app->controller->NotifyParentWindowPositionChanged(); return 0;
#endif
    case WM_DPICHANGED: { const RECT* r = reinterpret_cast<const RECT*>(l); SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); return 0; }
    case WM_GETMINMAXINFO: { auto* m = reinterpret_cast<MINMAXINFO*>(l); m->ptMinTrackSize = {app->scaled(360), app->scaled(520)}; return 0; }
    case WM_ERASEBKGND: { RECT r{}; GetClientRect(hwnd, &r); SetDCBrushColor(reinterpret_cast<HDC>(w), app->dark ? kDark : kLight); FillRect(reinterpret_cast<HDC>(w), &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH))); return 1; }
    case WM_CLOSE:
        app->remember();
        ShowWindow(hwnd, SW_HIDE);
        if (app->first && !app->told) { app->told = true; app->conversation = 0; app->balloon(L"DEVSKY reste ouvert", L"Tes proches peuvent toujours t'écrire. Pour l'arrêter : clic droit sur cette icône, puis Quitter."); }
        return 0;
    case kTray:
        switch (LOWORD(l)) {
        case NIN_SELECT: case NIN_KEYSELECT: app->show(); return 0;
        case NIN_BALLOONUSERCLICK:
            app->show();
#ifdef LDV_WEBVIEW
            if (app->view && app->conversation != 0) app->view->PostWebMessageAsJson((L"{\"t\":\"open\",\"conv\":" + std::to_wstring(app->conversation) + L"}").c_str());
#endif
            return 0;
        case WM_CONTEXTMENU: app->menu(static_cast<short>(LOWORD(w)), static_cast<short>(HIWORD(w))); return 0;
        default: return 0;
        }
    case kShow:
#ifdef LDV_WEBVIEW
        if (w == 1) { app->view.Reset(); app->controller.Reset(); app->environment.Reset(); if (!app->create()) app->use_browser(); return 0; }
#endif
        app->show();
        return 0;
    case kQuit: DestroyWindow(hwnd); return 0;
    case WM_QUERYENDSESSION: return TRUE;
    case WM_ENDSESSION: if (w) { app->remember(); app->node->stop(); } return 0;
    case WM_DESTROY:
        app->over = true;
        app->remember();
        Shell_NotifyIconW(NIM_DELETE, &app->tray);
#ifdef LDV_WEBVIEW
        if (app->controller) app->controller->Close();
        app->view.Reset(); app->controller.Reset(); app->environment.Reset();
#endif
        PostQuitMessage(0);
        return 0;
    default: break;
    }
    return DefWindowProcW(hwnd, message, w, l);
}

int refuse(const std::wstring& text) { MessageBoxW(nullptr, text.c_str(), L"DEVSKY", MB_OK | MB_ICONWARNING); return 1; }
// Seules ces options gardent la fenêtre. Toute autre (« recevoir », « version »,
// « --terminal », « --sans-navigateur »…) choisit le mode terminal.
bool window_wanted() {
    int count = 0;
    LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (args == nullptr) return true;
    bool window = true;
    for (int i = 1; i < count && window; ++i) {
        const std::wstring a = args[i];
        if (a == L"--donnees" || a == L"--port" || a == L"--web" || a == L"--adresse") ++i;
        else if (a != L"--cache" && a != L"--fermer") window = false;
    }
    LocalFree(args);
    return window;
}

// Mode terminal depuis un programme fenêtré : on reprend la console qui l'a lancé
// (cmd, PowerShell), ou les tuyaux d'un programme qui l'a démarré.
void use_console() {
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (out != nullptr && out != INVALID_HANDLE_VALUE && GetFileType(out) != FILE_TYPE_UNKNOWN) return;
    if (!AttachConsole(ATTACH_PARENT_PROCESS) && !AllocConsole()) return;
    FILE* f = nullptr;
    (void)freopen_s(&f, "CONOUT$", "w", stdout);
    (void)freopen_s(&f, "CONOUT$", "w", stderr);
    (void)freopen_s(&f, "CONIN$", "r", stdin);
}
} // namespace

int devsky_terminal(); // app/node/main.cpp

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    if (!window_wanted()) { use_console(); return devsky_terminal(); }
    node::NodeConfig config;
    fs::path data;
    unsigned port = 23700;
    bool hidden = false, quit = false;
    int count = 0;
    if (LPWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count)) {
        for (int i = 1; i < count; ++i) {
            const std::wstring a = args[i];
            const bool more = i + 1 < count;
            if (a == L"--donnees" && more) data = args[++i];
            else if (a == L"--port" && more) port = static_cast<unsigned>(std::wcstoul(args[++i], nullptr, 10));
            else if (a == L"--web" && more) config.web = args[++i];
            else if (a == L"--adresse" && more) { auto ip = IpAddress::parse(narrow(args[++i])); if (ip) config.lan = ip.value(); }
            else if (a == L"--cache") hidden = true;   // démarre rangée près de l'horloge.
            else if (a == L"--fermer") quit = true;    // demande à la fenêtre ouverte de s'arrêter.
        }
        LocalFree(args);
    }
    const bool own = !data.empty();
    std::error_code ec;
    if (!own) { // le dossier d'avant le changement de nom (LDEVLINK237) est repris tel quel.
        data = environment(L"LOCALAPPDATA") / L"DEVSKY";
        if (const fs::path old = environment(L"LOCALAPPDATA") / L"LDEVLINK237"; !fs::exists(data, ec) && fs::is_directory(old, ec)) fs::rename(old, data, ec);
    }
    data = fs::absolute(data, ec);
    const fs::path home = environment(L"USERPROFILE"), downloads = home / L"Downloads";
    config.data = data;
    config.downloads = own ? data / L"recus" : (fs::is_directory(downloads, ec) ? downloads : home) / L"DEVSKY";
    config.local_port = Port{static_cast<std::uint16_t>(port > 65534 ? 23700 : port)};
    config.lan_port = Port{static_cast<std::uint16_t>(config.local_port.value ? config.local_port.value + 1 : 0)};
    config.open_folder = [](const fs::path& folder) { open_outside(folder.wstring()); };

    // Une seule fenêtre par dossier de données : la deuxième ouverture montre la première.
    const std::string key = narrow(data.wstring());
    auto hash = digest(DigestAlgorithm::Sha256, std::span(reinterpret_cast<const std::uint8_t*>(key.data()), key.size()));
    const std::wstring name = std::wstring(kClass) + L"." + wide(hash ? to_hex(hash.value()).substr(0, 16) : std::string("0"));
    const HANDLE single = CreateMutexW(nullptr, FALSE, (L"Local\\" + name).c_str());
    if (GetLastError() == ERROR_ALREADY_EXISTS || quit) {
        HWND other = nullptr;
        for (int i = 0; i < 50 && (other = FindWindowW(name.c_str(), nullptr)) == nullptr && !quit; ++i) Sleep(100); // elle démarre peut-être encore.
        if (other == nullptr) return quit ? 0 : 1;
        DWORD process = 0;
        GetWindowThreadProcessId(other, &process);
        AllowSetForegroundWindow(process);
        PostMessageW(other, quit ? kQuit : kShow, 0, 0);
        return 0;
    }
    SetCurrentProcessExplicitAppUserModelID(L"MONSTCODE.DEVSKY");
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return refuse(L"Windows n'a pas pu démarrer l'application.");

    App self;
    self.data = data;
    self.node = std::make_unique<node::Node>(config);
    if (auto started = self.node->start(); !started) return refuse(wide(started.error().message));
    self.origin = L"http://127.0.0.1:" + std::to_wstring(self.node->local_port().value);

    WNDCLASSEXW c{};
    c.cbSize = sizeof c;
    c.lpfnWndProc = window;
    c.hInstance = instance;
    c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    c.hIcon = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_SHARED));
    c.hIconSm = static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_SHARED));
    c.lpszClassName = name.c_str();
    if (RegisterClassExW(&c) == 0) return refuse(L"Windows n'a pas pu créer la fenêtre.");
    self.hwnd = CreateWindowExW(0, name.c_str(), L"DEVSKY", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1180, 780, nullptr, nullptr, instance, nullptr);
    if (self.hwnd == nullptr) return refuse(L"Windows n'a pas pu créer la fenêtre.");
    app = &self;
    self.taskbar = RegisterWindowMessageW(L"TaskbarCreated");
    const int command = self.recall();
    self.paint_theme();
    self.add_tray();
    if (!hidden) ShowWindow(self.hwnd, command);
    if (!self.create()) self.use_browser();

    MSG m{};
    while (GetMessageW(&m, nullptr, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    self.node->stop();
    app = nullptr;
    CoUninitialize();
    CloseHandle(single);
    return 0;
}
