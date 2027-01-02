// Split view and Settings. Included by host.cpp.
static void sidebar_state() {
    if (!g_ui.web) return;
    nav_state();
    InvalidateRect(g_wnd, nullptr, TRUE);
    g_ui.web->ExecuteScript((L"window.lf&&lf(" + std::to_wstring(setting("light")) + L"," +
        std::to_wstring(setting("compact")) + L"," + std::to_wstring(g_split != 0) + L"," + std::to_wstring(private_window()) + L")").c_str(), nullptr);
}

static void settings_state() {
    if (!g_settings.web) return;
    std::wstring json = wide(settings_json());
    json.pop_back();  // add the one fact only C++ knows
    json += g_ubol_id.empty() ? L",\"ubol\":false}" : L",\"ubol\":true}";
    if (private_window()) json.insert(json.size() - 1, L",\"private\":true");
    wchar_t exe[MAX_PATH] = L"";
    WIN32_FILE_ATTRIBUTE_DATA info{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    if (GetFileAttributesExW(exe, GetFileExInfoStandard, &info))  // size of leafline.exe for the About page
        json.insert(json.size() - 1, L",\"size\":" + std::to_wstring(info.nFileSizeLow / 1024));
    std::ifstream manifest(ubol_folder() + L"\\manifest.json", std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(manifest)), std::istreambuf_iterator<char>()), version;
    size_t at = text.find("\"version\""), from = at == std::string::npos ? at : text.find('"', at + 9);
    for (size_t i = from == std::string::npos ? text.size() : from + 1; i < text.size() && (isdigit((unsigned char)text[i]) || text[i] == '.'); ++i)
        version += text[i];
    if (!version.empty()) json.insert(json.size() - 1, L",\"ubolVersion\":\"" + wide(version.c_str()) + L"\"");
    g_settings.web->PostWebMessageAsJson(json.c_str());
}

static void split_with(int id) {
    if (!g_tabs.count(id)) return;
    if (id == g_active) {  // split the current tab with a neighbour, or with a new tab
        int other = 0;
        for (auto& [k, v] : g_tabs) if (k != g_active) { other = k; if (k > g_active) break; }
        if (!other) { g_split = g_active; emit(L"new"); sidebar_state(); return; }
        id = other;
    }
    g_split = id;
    wake(id);
    layout();
    sidebar_state();
}

static void ui_message(const std::wstring& m);

static void history_state() {
    if (g_settings.web) g_settings.web->PostWebMessageAsJson(wide(history_json()).c_str());
}

static void toggle_settings() {
    g_show_settings = !g_show_settings;
    if (!g_show_settings || g_settings.ctl) {
        layout(); settings_state();
        if (!g_show_settings) focus_tab();
        return;
    }
    if (g_settings_loading) return;
    g_settings_loading = true;
    g_env->CreateCoreWebView2Controller(g_wnd, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
        [](HRESULT hr, ICoreWebView2Controller* ctl) -> HRESULT {
            g_settings_loading = false;
            if (FAILED(hr) || !ctl) return hr;
            g_settings.ctl = ctl;
            ctl->get_CoreWebView2(&g_settings.web);
            EventRegistrationToken t;
            g_settings.web->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                [](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* a) -> HRESULT {
                    LPWSTR s = nullptr;
                    if (SUCCEEDED(a->TryGetWebMessageAsString(&s)) && s) ui_message(s);
                    CoTaskMemFree(s); return S_OK;
                }).Get(), &t);
            shortcuts(ctl);
            layout();
            g_settings.web->NavigateToString(wide(settings_html()).c_str());
            return S_OK;
        }).Get());
}

// Redraws open new tab pages in the current colors.
static void redraw_new_tabs() {
    for (auto& [id, v] : g_tabs)
        if (v.web && source(v.web.Get()) == L"about:blank") v.web->NavigateToString(new_tab_page().c_str());
}

static void set(const std::string& key, const std::string& value) {
    setting_set(key.c_str(), value.c_str());
    if (key == "theme") redraw_new_tabs();
    if (key == "darken")
        for (auto& [id, v] : g_tabs) if (v.web) apply_darken(v.web.Get());
    if (key == "blocker")
        for (auto& [id, v] : g_tabs) if (v.web) apply_blocker(v.web.Get());
    layout(); sidebar_state(); settings_state();
}

// Messages from the sidebar and Settings only. Anything unknown goes to Rust.
// Makes native popup menus follow the theme. Windows has no documented call for this
// (uxtheme ordinals 135 and 136, Windows 10 1903+); if missing, menus simply stay light.
static void theme_menus() {
    static HMODULE ux = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!ux) return;
    auto mode = (int(WINAPI*)(int))GetProcAddress(ux, MAKEINTRESOURCEA(135));
    auto flush = (void(WINAPI*)())GetProcAddress(ux, MAKEINTRESOURCEA(136));
    if (mode) mode(setting("light") ? 3 : 2);  // 2 = dark, 3 = light
    if (flush) flush();
}

// Native popup, so it isn't clipped by a narrow sidebar.
static void back_menu() {
    if (private_window()) return;  // no history there
    std::wstring text = wide(history_recent());
    std::vector<std::wstring> urls;
    theme_menus();
    theme_menus();
    HMENU menu = CreatePopupMenu();
    for (size_t start = 0, end; (end = text.find(L'\n', start)) != std::wstring::npos; start = end + 1) {
        std::wstring line = text.substr(start, end - start);
        size_t tab = line.find(L'\t');
        urls.push_back(line.substr(0, tab));
        std::wstring label = tab == std::wstring::npos || tab + 1 == line.size() ? urls.back() : line.substr(tab + 1);
        if (label.size() > 60) label = label.substr(0, 57) + L"...";
        for (size_t i = 0; (i = label.find(L'&', i)) != std::wstring::npos; i += 2) label.insert(i, 1, L'&');
        AppendMenuW(menu, MF_STRING, urls.size(), label.c_str());
    }
    POINT p; GetCursorPos(&p);
    int pick = urls.empty() ? 0 : TrackPopupMenu(menu, TPM_RETURNCMD, p.x, p.y, 0, g_wnd, nullptr);
    DestroyMenu(menu);
    if (pick) emit(L"go " + urls[pick - 1]);
}

// Right-click menu for a tab. Native, so the compact sidebar can't clip it.
static void tab_menu(int id) {
    auto it = g_tabs.find(id);
    if (it == g_tabs.end()) return;
    theme_menus();
    theme_menus();
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, 1, L"Open in Split View");
    std::string address = it->second.web ? utf8(source(it->second.web.Get())) : utf8(it->second.url);
    AppendMenuW(menu, float_blocked(address.c_str()) ? MF_STRING | MF_CHECKED : MF_STRING, 5, L"Don't Float Videos Here");
    AppendMenuW(menu, MF_STRING, 2, it->second.muted ? L"Unmute Tab" : L"Mute Tab");
    AppendMenuW(menu, MF_STRING, 4, it->second.pinned ? L"Unpin Tab" : L"Pin Tab");
    AppendMenuW(menu, it->second.pinned ? MF_STRING | MF_GRAYED : MF_STRING, 3, L"Close Tab");
    POINT p; GetCursorPos(&p);
    int pick = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, g_wnd, nullptr);
    DestroyMenu(menu);
    it = g_tabs.find(id);  // the tab may have gone while the menu was open
    if (it == g_tabs.end()) return;
    if (pick == 1) split_with(id);
    else if (pick == 2) { it->second.muted = !it->second.muted; apply_mute(it->second); mark_audio(); }
    else if (pick == 3) emit(L"close " + std::to_wstring(id));
    else if (pick == 5) { setting_set("floatsite", address.c_str()); settings_state(); }
    else if (pick == 4) emit(L"pin " + std::to_wstring(id));
}

// Extension support was removed. %APPDATA%\Leafline\extensions is left alone in case it returns.

static void load_ubol() {
    std::wstring folder = ubol_folder();
    ComPtr<ICoreWebView2_13> web13; ComPtr<ICoreWebView2Profile> profile; ComPtr<ICoreWebView2Profile7> p7;
    if (folder.empty() || !g_ui.web || FAILED(g_ui.web.As(&web13)) || FAILED(web13->get_Profile(&profile)) || FAILED(profile.As(&p7))) return;
    p7->AddBrowserExtension(folder.c_str(), Callback<ICoreWebView2ProfileAddBrowserExtensionCompletedHandler>(
        [](HRESULT hr, ICoreWebView2BrowserExtension* extension) -> HRESULT {
            LPWSTR id = nullptr;
            if (SUCCEEDED(hr) && extension && SUCCEEDED(extension->get_Id(&id)) && id) g_ubol_id = id;
            CoTaskMemFree(id);
            settings_state();
            return S_OK;
        }).Get());
}

static void reg_set(const std::wstring& key, const wchar_t* name, const std::wstring& value) {
    RegSetKeyValueW(HKEY_CURRENT_USER, key.c_str(), name, REG_SZ, value.c_str(), (DWORD)((value.size() + 1) * sizeof(wchar_t)));
}

// Lists Leafline in Windows' Default apps, for this user only. Windows lets only you pick the default.
static void register_browser() {
    wchar_t exe[MAX_PATH] = L"";
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring quoted = L"\"" + std::wstring(exe) + L"\"";
    for (const wchar_t* type : {L"Software\\Classes\\LeaflineDoc", L"Software\\Classes\\LeaflineURL"}) {
        reg_set(type, nullptr, L"Leafline");
        reg_set(std::wstring(type) + L"\\DefaultIcon", nullptr, quoted + L",0");
        reg_set(std::wstring(type) + L"\\shell\\open\\command", nullptr, quoted + L" \"%1\"");
    }
    std::wstring app = L"Software\\Clients\\StartMenuInternet\\Leafline", can = app + L"\\Capabilities";
    reg_set(app, nullptr, L"Leafline");
    reg_set(app + L"\\shell\\open\\command", nullptr, quoted);
    reg_set(can, L"ApplicationName", L"Leafline");
    reg_set(can, L"ApplicationDescription", L"A small web browser");
    reg_set(can + L"\\StartMenu", L"StartMenuInternet", L"Leafline");
    for (const wchar_t* ext : {L".htm", L".html", L".pdf", L".svg", L".txt", L".png", L".jpg", L".jpeg", L".gif", L".webp", L".mp3", L".mp4"})
        reg_set(can + L"\\FileAssociations", ext, L"LeaflineDoc");
    for (const wchar_t* scheme : {L"http", L"https"}) reg_set(can + L"\\URLAssociations", scheme, L"LeaflineURL");
    reg_set(L"Software\\RegisteredApplications", L"Leafline", can);
    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
}

static void ui_message(const std::wstring& m) {
    if (m == L"settings") toggle_settings();
    else if (m == L"state") settings_state();
    else if (m == L"ready") { emit(m); g_ready = true; load_ubol(); sidebar_state(); mark_sleeping(); mark_audio(); mark_icons(); mark_loading(); }
    else if (m == L"unsplit") { g_split = 0; layout(); sidebar_state(); }
    else if (m.rfind(L"tabmenu ", 0) == 0) PostMessageW(g_wnd, WM_APP + 3, _wtoi(m.c_str() + 8), 0);
    else if (m == L"winmin") ShowWindow(g_wnd, SW_MINIMIZE);
    else if (m == L"winmax") ShowWindow(g_wnd, IsZoomed(g_wnd) ? SW_RESTORE : SW_MAXIMIZE);
    else if (m == L"winclose") PostMessageW(g_wnd, WM_CLOSE, 0, 0);
    else if (m == L"recent") PostMessageW(g_wnd, WM_APP + 2, 0, 0);  // no menu loop inside a WebView event
    else if (m == L"stop") {
        auto it = g_tabs.find(g_active);
        if (it != g_tabs.end() && it->second.web) it->second.web->Stop();
    }
    else if (m == L"bookmarks" || m.rfind(L"bm_del ", 0) == 0) {
        if (m[2] == L'_') bookmark_toggle(utf8(m.substr(7)).c_str(), "");  // it exists, so this removes it
        if (g_settings.web) g_settings.web->PostWebMessageAsJson(wide(bookmarks_json()).c_str());
    }
    else if (m == L"ubol") {
        if (!g_ubol_id.empty()) emit(L"extpage chrome-extension://" + g_ubol_id + L"/dashboard.html");
    }
    else if (m == L"history") history_state();
    else if (m.rfind(L"history_del ", 0) == 0) { history_del(utf8(m.substr(12)).c_str()); history_state(); }
    else if (m == L"history_clear") { history_clear(); history_state(); }
    else if (m.rfind(L"open ", 0) == 0) {  // from a private tab it stays private, as in Chrome
        auto it = g_tabs.find(g_active);
        emit((it != g_tabs.end() && it->second.secret ? L"ppopup " : L"popup ") + m.substr(5));
    }
    else if (m.rfind(L"mute ", 0) == 0) {
        auto it = g_tabs.find(_wtoi(m.c_str() + 5));
        if (it != g_tabs.end()) { it->second.muted = !it->second.muted; apply_mute(it->second); mark_audio(); }
    }
    else if (m == L"downloads") {  // WebView2's own download list, shown over the active page
        if (g_show_settings) toggle_settings();
        auto it = g_tabs.find(g_active);
        ComPtr<ICoreWebView2_9> web9;
        if (it != g_tabs.end() && it->second.web && SUCCEEDED(it->second.web.As(&web9))) web9->OpenDefaultDownloadDialog();
    }
    else if (m == L"sleepnow") sleep_tabs(true);
    else if (m == L"default") {
        register_browser();
        ShellExecuteW(g_wnd, L"open", L"ms-settings:defaultapps", nullptr, nullptr, SW_SHOWNORMAL);
    }
    else if (m.rfind(L"wipe ", 0) == 0 && m.size() == 9) {  // four flags: passwords, history, zoom, cookies and cache
        int kinds = 0;
        if (m[5] == L'1') kinds |= COREWEBVIEW2_BROWSING_DATA_KINDS_PASSWORD_AUTOSAVE;
        if (m[6] == L'1') {
            kinds |= COREWEBVIEW2_BROWSING_DATA_KINDS_BROWSING_HISTORY;
            history_clear();
            emit(L"forget");  // closed tabs too
        }
        if (m[7] == L'1') {
            zoom_clear();
            for (auto& [id, v] : g_tabs) {
                v.zoom = 1.0;
                if (v.ctl) v.ctl->put_ZoomFactor(1.0);
            }
        }
        if (m[8] == L'1') kinds |= COREWEBVIEW2_BROWSING_DATA_KINDS_ALL_SITE | COREWEBVIEW2_BROWSING_DATA_KINDS_DISK_CACHE;
        ComPtr<ICoreWebView2_13> web13; ComPtr<ICoreWebView2Profile> profile; ComPtr<ICoreWebView2Profile2> p2;
        if (kinds && g_ui.web && SUCCEEDED(g_ui.web.As(&web13)) && SUCCEEDED(web13->get_Profile(&profile)) && SUCCEEDED(profile.As(&p2)))
            p2->ClearBrowsingData((COREWEBVIEW2_BROWSING_DATA_KINDS)kinds, nullptr);
    } else if (m.rfind(L"set ", 0) == 0) {
        std::string rest = utf8(m.substr(4));
        size_t space = rest.find(' ');
        if (space != std::string::npos) set(rest.substr(0, space), rest.substr(space + 1));
    } else emit(m);
}

static void zoom(WPARAM key) {
    auto it = g_tabs.find(g_active);
    if (g_show_settings || it == g_tabs.end() || !it->second.ctl) return;
    double z = 1.0;
    it->second.ctl->get_ZoomFactor(&z);
    if (key == VK_OEM_PLUS || key == VK_ADD) z = z < 2.9 ? z + 0.1 : 3.0;
    else if (key == VK_OEM_MINUS || key == VK_SUBTRACT) z = z > 0.6 ? z - 0.1 : 0.5;
    else z = 1.0;
    it->second.zoom = z;
    it->second.ctl->put_ZoomFactor(z);
    if (!it->second.secret) zoom_set(utf8(source(it->second.web.Get())).c_str(), z);
}

static void bookmark_page() {
    auto it = g_tabs.find(g_active);
    if (g_show_settings || it == g_tabs.end() || !it->second.web) return;
    LPWSTR title = nullptr; it->second.web->get_DocumentTitle(&title);
    std::string url = utf8(source(it->second.web.Get()));
    if (url.rfind("http", 0) == 0)
        note(bookmark_toggle(url.c_str(), utf8(title ? title : L"").c_str()) ? L"Bookmarked" : L"Bookmark removed");
    CoTaskMemFree(title);
}

// Ctrl+O: shows a PDF, picture, text, audio or video file in a new tab.
static void open_file() {
    ComPtr<IFileOpenDialog> dialog; ComPtr<IShellItem> item;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return;
    PWSTR path = nullptr;
    if (FAILED(dialog->Show(g_wnd)) || FAILED(dialog->GetResult(&item)) || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) return;
    emit(std::wstring(L"file ") + path);
    CoTaskMemFree(path);
}

static void command(WPARAM key) {
    if (key == 'H' || key == 'R') { if (!g_show_settings) page_tool(key); }
    else if (key == VK_OEM_PLUS || key == VK_ADD || key == VK_OEM_MINUS || key == VK_SUBTRACT || key == '0' || key == VK_NUMPAD0) zoom(key);
    else if (key >= '1' && key <= '9') emit(L"nth " + std::to_wstring(key - '0'));
    else if (key == 'O') open_file();
    else if (key == 'D') bookmark_page();
    else if (key == 'F') float_video(g_active, true);
    else if (key == 'P') screenshot();
    else if (key == 'S') set("compact", setting("compact") ? "0" : "1");
    else if (key == VK_OEM_COMMA) toggle_settings();
    else if (key == 'N') { if (g_split) ui_message(L"unsplit"); else split_with(g_active); }
}
