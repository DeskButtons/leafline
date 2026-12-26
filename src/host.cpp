// Win32 window and WebView2 hosting. All decisions are made in Rust (main.rs).
#define UNICODE
#include <windows.h>
#include <wrl.h>
#include <map>
#include <string>
#include "WebView2.h"

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

extern "C" void core_event(const char* msg);
extern "C" int should_block(const char* url);  // blocker.rs

struct View { ComPtr<ICoreWebView2Controller> ctl; ComPtr<ICoreWebView2> web; std::wstring url;
    ULONGLONG seen = 0; bool asleep = false; int scroll = 0; std::wstring script; int gen = 0; };

static HWND g_wnd;
static ComPtr<ICoreWebView2Environment> g_env;
static View g_ui;
static std::map<int, View> g_tabs;
static int g_active = 0;
static std::wstring g_html;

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
            if (should_block(utf8(field(json, L"url")).c_str()))
                w->CallDevToolsProtocolMethod(L"Fetch.failRequest",
                    (params + L",\"errorReason\":\"BlockedByClient\"}").c_str(), nullptr);
            else
                w->CallDevToolsProtocolMethod(L"Fetch.continueRequest", (params + L"}").c_str(), nullptr);
            return S_OK;
        }).Get(), &t);
    web->CallDevToolsProtocolMethod(L"Fetch.enable", L"{}", nullptr);
}

static void layout() {
    RECT r; GetClientRect(g_wnd, &r);
    LONG side = MulDiv(240, GetDpiForWindow(g_wnd), 96);
    if (g_ui.ctl) g_ui.ctl->put_Bounds({0, 0, side, r.bottom});
    for (auto& [id, v] : g_tabs) {
        if (!v.ctl) continue;
        v.ctl->put_Bounds({side, 0, r.right, r.bottom});
        v.ctl->put_IsVisible(id == g_active);
    }
}

#include "features.h"

static void shortcuts(ICoreWebView2Controller* ctl) {
    EventRegistrationToken t;
    ctl->add_AcceleratorKeyPressed(Callback<ICoreWebView2AcceleratorKeyPressedEventHandler>(
        [](ICoreWebView2Controller*, ICoreWebView2AcceleratorKeyPressedEventArgs* a) -> HRESULT {
            COREWEBVIEW2_KEY_EVENT_KIND kind; UINT key;
            a->get_KeyEventKind(&kind); a->get_VirtualKey(&key);
            if (kind != COREWEBVIEW2_KEY_EVENT_KIND_KEY_DOWN || !(GetKeyState(VK_CONTROL) & 0x8000)) return S_OK;
            if ((GetKeyState(VK_SHIFT) & 0x8000) && (key == 'H' || key == 'R')) {
                a->put_Handled(TRUE); PostMessageW(g_wnd, WM_APP + 1, key, 0); return S_OK;
            }
            const char* cmd = key == 'T' ? "new" : key == 'W' ? "closecur" : key == 'L' ? "focus" : nullptr;
            if (cmd) { a->put_Handled(TRUE); PostMessageW(g_wnd, WM_APP, 0, (LPARAM)cmd); }
            return S_OK;
        }).Get(), &t);
}

static void watch(int id, ICoreWebView2* web) {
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
        [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* a) -> HRESULT {
            LPWSTR s = nullptr; a->get_Uri(&s);
            a->put_Handled(TRUE);
            if (s) emit(std::wstring(L"popup ") + s);
            CoTaskMemFree(s); return S_OK;
        }).Get(), &t);
}

static void create(int id) {
    g_env->CreateCoreWebView2Controller(g_wnd, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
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
            attach_features(id);
            v.web->Navigate(v.url.c_str());
            layout();
            return S_OK;
        }).Get());
}

extern "C" void host_open(int id, const char* url) {
    g_tabs[id].url = wide(url);
    g_tabs[id].seen = GetTickCount64();
    create(id);
}

extern "C" void host_show(int id) {
    auto old = g_tabs.find(g_active);
    if (old != g_tabs.end()) old->second.seen = GetTickCount64();  // idle time starts now
    g_active = id;
    wake(id);
    layout();
}

extern "C" void host_close(int id) {
    auto it = g_tabs.find(id);
    if (it == g_tabs.end()) return;
    if (it->second.ctl) it->second.ctl->Close();
    g_tabs.erase(it);
    mark_sleeping();
}

extern "C" void host_navigate(int id, const char* url) {
    View& v = g_tabs[id];
    v.url = wide(url);
    if (v.web) v.web->Navigate(v.url.c_str());
}

extern "C" void host_action(int id, int action) {
    auto& web = g_tabs[id].web;
    if (!web) return;
    if (action == 0) web->GoBack(); else if (action == 1) web->GoForward(); else web->Reload();
}

extern "C" void host_ui(const char* json) {
    if (g_ui.web) g_ui.web->PostWebMessageAsJson(wide(json).c_str());
}

extern "C" void host_focus_address() {
    if (!g_ui.web) return;
    g_ui.ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    g_ui.web->ExecuteScript(L"a.focus();a.select()", nullptr);
}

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
                    if (SUCCEEDED(a->TryGetWebMessageAsString(&s)) && s) emit(s);
                    CoTaskMemFree(s); return S_OK;
                }).Get(), &t);
            shortcuts(ctl);
            layout();
            g_ui.web->NavigateToString(g_html.c_str());
            return S_OK;
        }).Get());
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_SIZE && w != SIZE_MINIMIZED) { layout(); return 0; }
    if (m == WM_APP) { core_event((const char*)l); return 0; }
    if (m == WM_APP + 1) { page_tool(w); return 0; }
    if (m == WM_TIMER) { sleep_tabs(); return 0; }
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
    // Icon resource 1 comes from leafline.rc.
    wc.hIcon = (HICON)LoadImageW(wc.hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON,
        GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
    wc.hIconSm = (HICON)LoadImageW(wc.hInstance, MAKEINTRESOURCEW(1), IMAGE_ICON,
        GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
    RegisterClassExW(&wc);
    g_wnd = CreateWindowW(wc.lpszClassName, L"Leafline", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT, 1280, 800, nullptr, nullptr, wc.hInstance, nullptr);
    ShowWindow(g_wnd, SW_SHOWDEFAULT);
    SetTimer(g_wnd, 1, 30000, nullptr);

    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(nullptr, wide(data_dir).c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [](HRESULT res, ICoreWebView2Environment* env) -> HRESULT {
                if (FAILED(res) || !env) return res;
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
