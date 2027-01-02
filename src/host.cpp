// Win32 window and WebView2 hosting. All decisions are made in Rust (main.rs).
#define UNICODE
#include <windows.h>
#include <wrl.h>
#include <map>
#include <string>
#include <vector>
#include <fstream>
#include <shellapi.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <shlwapi.h>
#include "WebView2.h"
#include "WebView2EnvironmentOptions.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

extern "C" void core_event(const char* msg);
extern "C" int should_block(const char* url);  // blocker.rs

struct View { ComPtr<ICoreWebView2Controller> ctl; ComPtr<ICoreWebView2> web; std::wstring url;
    ULONGLONG seen = 0; bool asleep = false; int scroll = 0; std::wstring script; int gen = 0; double zoom = 1.0; bool audio = false; std::wstring icon; bool loading = false, muted = false, pinned = false, secret = false; };

static HWND g_wnd;
static ComPtr<ICoreWebView2Environment> g_env;
static View g_ui;
static std::map<int, View> g_tabs;
static int g_active = 0;
static std::wstring g_html;
extern "C" int private_window();
static std::wstring g_ubol_id;
static bool g_ready = false;  // true once tabs can be opened
static const ULONG_PTR OPEN_MESSAGE = 0x4C454146;  // set once uBlock Origin Lite has loaded

// The optional "ubol" folder beside leafline.exe, or an empty string if it isn't there.
static std::wstring ubol_folder() {
    if (private_window()) return L"";  // no extensions there
    wchar_t exe[MAX_PATH] = L"";
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring folder = exe;
    folder = folder.substr(0, folder.find_last_of(L'\\') + 1) + L"ubol";
    return GetFileAttributesW((folder + L"\\manifest.json").c_str()) == INVALID_FILE_ATTRIBUTES ? L"" : folder;
}
static View g_settings;
static int g_split = 0;
static bool g_show_settings = false, g_settings_loading = false;
extern "C" int setting(const char* key);
extern "C" void setting_set(const char* key, const char* value);
extern "C" const char* settings_json();
extern "C" const char* settings_html();
extern "C" const char* history_json();
extern "C" double zoom_get(const char* url);
extern "C" void zoom_set(const char* url, double zoom);
extern "C" void zoom_clear();
extern "C" void history_del(const char* lines);
extern "C" void history_clear();
extern "C" int settings_reload();
extern "C" const char* clean_url(const char* url);
extern "C" int bookmark_toggle(const char* url, const char* title);
extern "C" const char* bookmarks_json();
extern "C" const char* history_recent();
extern "C" int keep_awake(const char* url);
extern "C" int float_blocked(const char* url);

static std::wstring wide(const char* s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s, -1, &w[0], n);
    w.resize(n - 1);
    return w;
}

static std::string utf8(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    std::string s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &s[0], n, nullptr, nullptr);
    s.resize(n - 1);
    return s;
}

static void emit(const std::wstring& w) { core_event(utf8(w).c_str()); }

// Reads one string value from DevTools JSON.
static std::wstring field(const std::wstring& json, const std::wstring& name) {
    std::wstring key = L"\"" + name + L"\":\"", out;
    size_t i = json.find(key);
    if (i == std::wstring::npos) return out;
    for (i += key.size(); i < json.size() && json[i] != L'"'; ++i) {
        if (json[i] == L'\\' && i + 1 < json.size()) ++i;
        out += json[i];
    }
    return out;
}

// Pauses each request and makes blocked ones fail like a network error, so no reply reaches the page.
static void apply_blocker(ICoreWebView2* web) {  // no DevTools traffic while the blocker is off
    web->CallDevToolsProtocolMethod(setting("blocker") ? L"Fetch.enable" : L"Fetch.disable", L"{}", nullptr);
}

// Chromium's automatic dark mode, for pages that have no dark look of their own.
static void apply_darken(ICoreWebView2* web) {
    web->CallDevToolsProtocolMethod(L"Emulation.setAutoDarkModeOverride",
        setting("darken") ? L"{\"enabled\":true}" : L"{\"enabled\":false}", nullptr);
}

// Edge's built-in password saving: on for normal tabs, off for private ones.
static void apply_passwords(ICoreWebView2* web, bool secret) {
    ComPtr<ICoreWebView2> base(web);
    ComPtr<ICoreWebView2_13> web13; ComPtr<ICoreWebView2Profile> profile; ComPtr<ICoreWebView2Profile6> p6;
    if (SUCCEEDED(base.As(&web13)) && SUCCEEDED(web13->get_Profile(&profile)) && SUCCEEDED(profile.As(&p6)))
        p6->put_IsPasswordAutosaveEnabled(secret ? FALSE : TRUE);
}

static void block_ads(ICoreWebView2* web) {
    ComPtr<ICoreWebView2DevToolsProtocolEventReceiver> paused;
    if (FAILED(web->GetDevToolsProtocolEventReceiver(L"Fetch.requestPaused", &paused))) return;
    EventRegistrationToken t;
    paused->add_DevToolsProtocolEventReceived(Callback<ICoreWebView2DevToolsProtocolEventReceivedEventHandler>(
        [](ICoreWebView2* w, ICoreWebView2DevToolsProtocolEventReceivedEventArgs* a) -> HRESULT {
            LPWSTR raw = nullptr;
            if (FAILED(a->get_ParameterObjectAsJson(&raw)) || !raw) return S_OK;
            std::wstring json = raw;
            CoTaskMemFree(raw);
            std::wstring params = L"{\"requestId\":\"" + field(json, L"requestId") + L"\"";
            if (setting("blocker") && should_block(utf8(field(json, L"url")).c_str()))
                w->CallDevToolsProtocolMethod(L"Fetch.failRequest",
                    (params + L",\"errorReason\":\"BlockedByClient\"}").c_str(), nullptr);
            else
                w->CallDevToolsProtocolMethod(L"Fetch.continueRequest", (params + L"}").c_str(), nullptr);
            return S_OK;
        }).Get(), &t);
    apply_blocker(web);
}

static void layout() {
    RECT r; GetClientRect(g_wnd, &r);
    UINT dpi = GetDpiForWindow(g_wnd);
    LONG top = IsZoomed(g_wnd) ? 0 : MulDiv(4, dpi, 96);  // bare strip for resizing from the top
    LONG side = MulDiv(setting("compact") ? 56 : 240, dpi, 96), mid = (side + r.right) / 2, line = MulDiv(1, dpi, 96);
    if (g_ui.ctl) g_ui.ctl->put_Bounds({0, top, side, r.bottom});
    if (g_settings.ctl) {
        g_settings.ctl->put_Bounds({side, top, r.right, r.bottom});
        g_settings.ctl->put_IsVisible(g_show_settings);
    }
    for (auto& [id, v] : g_tabs) {
        if (!v.ctl) continue;
        bool right = id == g_split;
        v.ctl->put_Bounds({right ? mid + line : side, top, g_split && !right ? mid - line : r.right, r.bottom});
        v.ctl->put_IsVisible(!g_show_settings && (id == g_active || right));
    }
}

#include "features.h"

static void shortcuts(ICoreWebView2Controller* ctl) {
    EventRegistrationToken t;
    ctl->add_AcceleratorKeyPressed(Callback<ICoreWebView2AcceleratorKeyPressedEventHandler>(
        [](ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs* a) -> HRESULT {
            COREWEBVIEW2_KEY_EVENT_KIND kind; UINT key;
            a->get_KeyEventKind(&kind); a->get_VirtualKey(&key);
            if ((kind != COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN && kind != COREWEBVIEW2_KEY_EVENT_KIND_SYSTEM_KEY_DOWN) || !(GetKeyState(VK_CONTROL) & 0x8000)) return S_OK;
            if (key == VK_OEM_PLUS || key == VK_ADD || key == VK_OEM_MINUS || key == VK_SUBTRACT || key == '0' || key == VK_NUMPAD0) {
                a->put_Handled(TRUE); PostMessageW(g_wnd, WM_APP + 1, key, 0); return S_OK;
            }
            bool shift = GetKeyState(VK_SHIFT) & 0x8000, alt = GetKeyState(VK_MENU) & 0x8000;
            if (key == 'P' && shift) {
                a->put_Handled(TRUE); PostMessageW(g_wnd, WM_APP + 1, 'F', 0); return S_OK;
            }
            if (key == 'N' && !shift && !alt) {
                a->put_Handled(TRUE); PostMessageW(g_wnd, WM_APP, 0, (LPARAM)"window"); return S_OK;
            }
            if (key == 'N' && shift && !alt) {
                a->put_Handled(TRUE); PostMessageW(g_wnd, WM_APP, 0, (LPARAM)"private"); return S_OK;
            }
            if (key == 'O' && !shift && !alt) {
                a->put_Handled(TRUE); PostMessageW(g_wnd, WM_APP + 1, 'O', 0); return S_OK;
            }
            if (key == 'D' && !shift && !alt) {
                a->put_Handled(TRUE); PostMessageW(g_wnd, WM_APP + 1, 'D', 0); return S_OK;
            }
            if (key >= '1' && key <= '9' && !shift && !alt) {  // not AltGr, which types symbols
                a->put_Handled(TRUE); PostMessageW(g_wnd, WM_APP + 1, key, 0); return S_OK;
            }
            if (key == 'S' && shift) {
                a->put_Handled(TRUE); PostMessageW(g_wnd, WM_APP + 1, 'P', 0); return S_OK;
            }
            if (key == VK_OEM_COMMA || (key == 'S' && !shift) || (key == 'N' && alt)) {
                a->put_Handled(TRUE); PostMessageW(g_wnd, WM_APP + 1, key, 0); return S_OK;
            }
            if ((GetKeyState(VK_SHIFT) & 0x8000) && (key == 'H' || key == 'R')) {
                a->put_Handled(TRUE); PostMessageW(g_wnd, WM_APP + 1, key, 0); return S_OK;
            }
            const char* cmd = key == 'T' ? (shift ? "reopen" : "new") : key == 'W' ? "closecur" : key == 'L' ? "focus" : nullptr;
            if (cmd) { a->put_Handled(TRUE); PostMessageW(g_wnd, WM_APP, 0, (LPARAM)cmd); }
            return S_OK;
        }).Get(), &t);
}

static void watch(int id, ICoreWebView2* web) {  // popups of private tabs stay private
    EventRegistrationToken t;
    web->add_SourceChanged(Callback<ICoreWebView2SourceChangedEventHandler>(
        [id](ICoreWebView2* w, ICoreWebView2SourceChangedEventArgs*) -> HRESULT {
            LPWSTR s = nullptr; w->get_Source(&s);
            if (s) emit(L"url " + std::to_wstring(id) + L" " + s);
            CoTaskMemFree(s); return S_OK;
        }).Get(), &t);
    web->add_DocumentTitleChanged(Callback<ICoreWebView2DocumentTitleChangedEventHandler>(
        [id](ICoreWebView2* w, IUnknown*) -> HRESULT {
            LPWSTR s = nullptr; w->get_DocumentTitle(&s);
            if (s) emit(L"title " + std::to_wstring(id) + L" " + s);
            CoTaskMemFree(s); return S_OK;
        }).Get(), &t);
    web->add_NewWindowRequested(Callback<ICoreWebView2NewWindowRequestedEventHandler>(
        [id](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* a) -> HRESULT {
            LPWSTR s = nullptr; a->get_Uri(&s);
            a->put_Handled(TRUE);
            if (s) emit(std::wstring(g_tabs.count(id) && g_tabs[id].secret ? L"ppopup " : L"popup ") + s);
            CoTaskMemFree(s); return S_OK;
        }).Get(), &t);
}

static void sidebar_state();

// Gives the keyboard back to the page after Settings closes, so shortcuts keep working.
static void focus_tab() {
    auto it = g_tabs.find(g_active);
    ICoreWebView2Controller* ctl = it != g_tabs.end() && it->second.ctl ? it->second.ctl.Get() : g_ui.ctl.Get();
    if (ctl) ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
}

static void create(int id) {
    auto done = Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
        [id](HRESULT hr, ICoreWebView2Controller* ctl) -> HRESULT {
            if (FAILED(hr) || !ctl) return hr;
            auto it = g_tabs.find(id);
            if (it == g_tabs.end()) { ctl->Close(); return S_OK; }  // closed while loading
            View& v = it->second;
            v.ctl = ctl;
            ctl->get_CoreWebView2(&v.web);
            watch(id, v.web.Get());
            shortcuts(ctl);
            block_ads(v.web.Get());
            apply_passwords(v.web.Get(), v.secret);
            if (setting("darken")) apply_darken(v.web.Get());
            attach_features(id);
            ctl->put_ZoomFactor(v.zoom);
            load(v);
            layout();
            if (id == g_active && v.url == L"about:blank" && !g_show_settings) focus_tab();
            static bool started = false;  // once, so a new tab never steals the address bar's focus
            if (!started && id == g_active) { started = true; focus_tab(); }
            return S_OK;
        });
    if (!g_tabs[id].secret) { g_env->CreateCoreWebView2Controller(g_wnd, done.Get()); return; }
    ComPtr<ICoreWebView2Environment10> env10; ComPtr<ICoreWebView2ControllerOptions> options;
    if (SUCCEEDED(g_env.As(&env10)) && SUCCEEDED(env10->CreateCoreWebView2ControllerOptions(&options)) &&
        SUCCEEDED(options->put_IsInPrivateModeEnabled(TRUE)))
        env10->CreateCoreWebView2ControllerWithOptions(g_wnd, options.Get(), done.Get());
    else  // never fall back to a normal tab
        MessageBoxW(g_wnd, L"Private tabs need a newer WebView2 Runtime.", L"Leafline", MB_ICONINFORMATION);
}

// Sends an address to a running Leafline window. Returns 0 if there is none.
extern "C" int host_forward(const char* url) {
    std::wstring text = wide(url);
    COPYDATASTRUCT data{OPEN_MESSAGE, (DWORD)((text.size() + 1) * sizeof(wchar_t)), (void*)text.c_str()};
    for (int attempt = 0; attempt < 20; ++attempt, Sleep(500)) {  // it may still be starting
        HWND other = FindWindowW(L"Leafline", L"Leafline");
        if (!other) return 0;
        DWORD process = 0; GetWindowThreadProcessId(other, &process);
        AllowSetForegroundWindow(process);
        if (SendMessageW(other, WM_COPYDATA, 0, (LPARAM)&data)) {
            if (IsIconic(other)) ShowWindow(other, SW_RESTORE);
            SetForegroundWindow(other);
            return 1;
        }
    }
    return 0;
}

extern "C" void host_private(int id) { g_tabs[id].secret = true; }

// A restored tab: no web view until it is first shown.
extern "C" void host_open_asleep(int id, const char* url) {
    View& v = g_tabs[id];
    v.url = wide(url);
    v.seen = GetTickCount64();
    v.asleep = true;
}

extern "C" void host_open(int id, const char* url) {
    g_tabs[id].url = wide(url);
    g_tabs[id].seen = GetTickCount64();
    create(id);
}

extern "C" void host_show(int id) {
    int left = g_active;
    auto old = g_tabs.find(g_active);
    if (old != g_tabs.end()) old->second.seen = GetTickCount64();  // idle time starts now
    if (id == g_split) g_split = g_tabs.count(g_active) && g_active != id ? g_active : 0;
    g_active = id;
    if (left != id && left != g_split) float_video(left, false);  // before it gets hidden
    land_video(id);
    bool was_settings = g_show_settings;
    g_show_settings = false;
    wake(id);
    sidebar_state();
    layout();
    if (was_settings) focus_tab();
}

extern "C" void host_pin(int id, int pinned) {
    auto it = g_tabs.find(id);
    if (it != g_tabs.end()) it->second.pinned = pinned != 0;
}

extern "C" void host_close(int id) {
    auto it = g_tabs.find(id);
    if (it == g_tabs.end()) return;
    if (it->second.ctl) it->second.ctl->Close();
    g_tabs.erase(it);
    if (id == g_split) { g_split = 0; sidebar_state(); }
    mark_sleeping();
}

extern "C" void host_navigate(int id, const char* url) {
    auto it = g_tabs.find(id);
    if (it == g_tabs.end()) return;
    View& v = it->second;
    v.url = wide(url);
    if (v.web) v.web->Navigate(v.url.c_str());
}

extern "C" void host_action(int id, int action) {
    auto it = g_tabs.find(id);
    if (it == g_tabs.end() || !it->second.web) return;
    auto& web = it->second.web;
    if (action == 0) web->GoBack(); else if (action == 1) web->GoForward(); else web->Reload();
}

extern "C" void host_ui(const char* json) {
    if (g_ui.web) g_ui.web->PostWebMessageAsJson(wide(json).c_str());
}

extern "C" void host_focus_address() {
    if (!g_ui.web || !g_ui.ctl) return;
    g_ui.ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    g_ui.web->ExecuteScript(L"a.focus();a.select()", nullptr);
}

#include "views.h"

static void start_ui() {
    g_env->CreateCoreWebView2Controller(g_wnd, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
        [](HRESULT hr, ICoreWebView2Controller* ctl) -> HRESULT {
            if (FAILED(hr) || !ctl) return hr;
            g_ui.ctl = ctl;
            ctl->get_CoreWebView2(&g_ui.web);
            EventRegistrationToken t;
            // Only the sidebar can send commands; web pages cannot.
            g_ui.web->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                [](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* a) -> HRESULT {
                    LPWSTR s = nullptr;
                    if (SUCCEEDED(a->TryGetWebMessageAsString(&s)) && s) ui_message(s);
                    CoTaskMemFree(s); return S_OK;
                }).Get(), &t);
            shortcuts(ctl);
            ComPtr<ICoreWebView2Settings> prefs; ComPtr<ICoreWebView2Settings9> prefs9;
            if (SUCCEEDED(g_ui.web->get_Settings(&prefs)) && SUCCEEDED(prefs.As(&prefs9)))
                prefs9->put_IsNonClientRegionSupportEnabled(TRUE);  // lets the sidebar drag the window
            layout();
            g_ui.web->NavigateToString(g_html.c_str());
            return S_OK;
        }).Get());
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCALCSIZE && w) {  // drop the title bar, keep the side and bottom resize borders
        RECT& r = ((NCCALCSIZE_PARAMS*)l)->rgrc[0];
        LONG top = r.top;
        LRESULT res = DefWindowProcW(h, m, w, l);
        UINT dpi = GetDpiForWindow(h);
        r.top = top + (IsZoomed(h) ? GetSystemMetricsForDpi(SM_CYSIZEFRAME, dpi) + GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi) : 0);
        return res;
    }
    if (m == WM_NCHITTEST) {
        LRESULT hit = DefWindowProcW(h, m, w, l);
        POINT p{(short)LOWORD(l), (short)HIWORD(l)};
        ScreenToClient(h, &p);
        RECT r; GetClientRect(h, &r);
        int edge = MulDiv(8, GetDpiForWindow(h), 96);
        if (hit == HTCLIENT && !IsZoomed(h) && p.y < edge / 2)
            return p.x < edge ? HTTOPLEFT : p.x > r.right - edge ? HTTOPRIGHT : HTTOP;
        return hit;
    }
    if (m == WM_ERASEBKGND) {  // the strip and split divider follow the theme
        RECT r; GetClientRect(h, &r);
        HBRUSH brush = CreateSolidBrush(private_window() ? (setting("light") ? RGB(221, 211, 247) : RGB(42, 33, 64)) : setting("light") ? RGB(213, 228, 216) : RGB(29, 42, 34));
        FillRect((HDC)w, &r, brush);
        DeleteObject(brush);
        return 1;
    }
    if (m == WM_SIZE && w != SIZE_MINIMIZED) { layout(); return 0; }
    if (m == WM_APP) { core_event((const char*)l); return 0; }
    if (m == WM_APP + 2) { back_menu(); return 0; }
    if (m == WM_APP + 3) { tab_menu((int)w); return 0; }
    if (m == WM_SETFOCUS) { focus_tab(); return 0; }  // also after Alt+Tab or a click on the frame
    if (m == WM_ACTIVATEAPP && setting("float") == 2) {  // leaving or returning to Leafline
        if (w) land_video(g_active); else float_video(g_active, false);
    }
    if (m == WM_CLOSE && setting("confirmquit") &&
        MessageBoxW(h, L"Close Leafline?", L"Leafline", MB_OKCANCEL | MB_ICONQUESTION) != IDOK) return 0;
    if (m == WM_ACTIVATE && LOWORD(w) != WA_INACTIVE && settings_reload()) {  // changed in another window
        for (auto& [id, v] : g_tabs) {
            if (!v.web) continue;
            apply_blocker(v.web.Get());
            apply_darken(v.web.Get());
        }
        redraw_new_tabs(); layout(); sidebar_state(); settings_state();
    }
    if (m == WM_COPYDATA) {
        auto* data = (COPYDATASTRUCT*)l;
        if (!g_ready || data->dwData != OPEN_MESSAGE || data->cbData < sizeof(wchar_t)) return FALSE;
        std::wstring url((const wchar_t*)data->lpData, data->cbData / sizeof(wchar_t) - 1);
        if (url.rfind(L"http", 0) == 0 || url.rfind(L"file:", 0) == 0)  // WebView2 can't be called from here
            PostMessageW(g_wnd, WM_APP + 4, 0, (LPARAM)new std::wstring(L"file " + url));
        return TRUE;
    }
    if (m == WM_APP + 4) {
        std::wstring* command = (std::wstring*)l;
        emit(*command);
        delete command;
        return 0;
    }
    if (m == WM_APP + 1) { command(w); return 0; }
    if (m == WM_TIMER) { sleep_tabs(false); return 0; }
    if (m == WM_DESTROY) { PostQuitMessage(0); return 0; }
    return DefWindowProcW(h, m, w, l);
}

extern "C" int host_run(const char* data_dir, const char* ui_html) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    g_html = wide(ui_html);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = proc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"Leafline";
    int icon = private_window() ? 2 : 1;  // purple for the private window
    if (icon == 2) SetCurrentProcessExplicitAppUserModelID(L"Leafline.Private");  // its own taskbar button
    wc.hbrBackground = (HBRUSH)(COLOR_APPWORKSPACE + 1);  // split divider
    // Icon resource 1 comes from leafline.rc.
    wc.hIcon = (HICON)LoadImageW(wc.hInstance, MAKEINTRESOURCEW(icon), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
    wc.hIconSm = (HICON)LoadImageW(wc.hInstance, MAKEINTRESOURCEW(icon), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    RegisterClassExW(&wc);
    g_wnd = CreateWindowW(wc.lpszClassName, private_window() ? L"Leafline (Private)" : L"Leafline", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 1280, 800, nullptr, nullptr, wc.hInstance, nullptr);
    SetWindowPos(g_wnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    ShowWindow(g_wnd, SW_SHOWDEFAULT);
    SetTimer(g_wnd, 1, 30000, nullptr);

    auto env_options = Microsoft::WRL::Make<CoreWebView2EnvironmentOptions>();
    env_options->put_AdditionalBrowserArguments(L"--enable-features=ParallelDownloading");
    ComPtr<ICoreWebView2EnvironmentOptions6> options6;
    if (!ubol_folder().empty() && SUCCEEDED(env_options.As(&options6))) options6->put_AreBrowserExtensionsEnabled(TRUE);
    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, wide(data_dir).c_str(), env_options.Get(),
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [](HRESULT res, ICoreWebView2Environment* env) -> HRESULT {
                if (FAILED(res) || !env) {
                    MessageBoxW(g_wnd, L"WebView2 could not start. Update or reinstall the Microsoft Edge WebView2 Runtime.", L"Leafline", MB_ICONERROR);
                    PostQuitMessage(1);
                    return res;
                }
                g_env = env;
                start_ui();
                return S_OK;
            }).Get());
    if (FAILED(hr)) {
        MessageBoxW(g_wnd, L"Install the Microsoft Edge WebView2 Runtime, then open Leafline again.", L"Leafline", MB_ICONERROR);
        return 1;
    }
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return 0;
}
