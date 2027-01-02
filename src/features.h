// Tab sleeping, element hider and reader mode. Included by host.cpp.
extern "C" const char* hidden_script(const char* url);
extern "C" void hidden_change(const char* url, const char* selector, int add);
static void create(int id);

static const wchar_t* PICKER = LR"js((()=>{
if(window.__lfStop)return window.__lfStop();
window.__lfReaderClose&&window.__lfReaderClose();
const box=document.createElement('div');let el;
box.style.cssText='position:fixed;pointer-events:none;z-index:2147483647;outline:2px solid #6fcf97;background:#6fcf9733';
document.documentElement.append(box);
const path=e=>{const p=[];for(;e&&e!==document.body;e=e.parentElement){
 if(e.id){p.unshift('#'+CSS.escape(e.id));return p.join('>')}
 let n=1;for(let s=e;s=s.previousElementSibling;)if(s.localName===e.localName)n++;
 p.unshift(CSS.escape(e.localName)+':nth-of-type('+n+')')}
 return 'body>'+p.join('>')};
const over=e=>{el=e.target;const r=el.getBoundingClientRect();
 Object.assign(box.style,{left:r.left+'px',top:r.top+'px',width:r.width+'px',height:r.height+'px'})};
const block=e=>{e.preventDefault();e.stopImmediatePropagation()};
const stop=window.__lfStop=()=>{box.remove();delete window.__lfStop;
 removeEventListener('mouseover',over,true);removeEventListener('click',click,true);
 removeEventListener('keydown',key,true);removeEventListener('mousedown',block,true)};
const key=e=>{if(e.key==='Escape'){block(e);stop()}};
const click=e=>{block(e);const t=e.target;stop();
 if(t===document.body||t===document.documentElement)return;
 const sel=path(t);chrome.webview.postMessage('hide\n'+sel);
 const toast=document.createElement('div'),b=document.createElement('button');
 toast.textContent='Element hidden';b.textContent='Undo';
 toast.style.cssText='position:fixed;left:20px;bottom:20px;z-index:2147483647;padding:12px 16px;border-radius:8px;background:#1d2a22;color:#e6efe8;font:14px Segoe UI,sans-serif';
 b.style.cssText='margin-left:14px;border:0;background:none;color:#6fcf97;font:inherit;cursor:pointer';
 b.onclick=()=>{chrome.webview.postMessage('undo\n'+sel);toast.remove()};
 toast.append(b);document.documentElement.append(toast);setTimeout(()=>toast.remove(),5000)};
addEventListener('mouseover',over,true);addEventListener('click',click,true);
addEventListener('keydown',key,true);addEventListener('mousedown',block,true);
})())js";

static const wchar_t* READER = LR"js((()=>{
if(window.__lfReader)return window.__lfReaderClose();
window.__lfStop&&window.__lfStop();
const len=e=>[...e.querySelectorAll(':scope>p')].reduce((n,p)=>n+p.innerText.length,0);
let src=document.querySelector('article')||document.querySelector('main');
if(!src||src.innerText.length<500)src=[...document.querySelectorAll('div,section')].sort((a,b)=>len(b)-len(a))[0]||document.body;
const video=/(^|\.)youtube\.com$/.test(location.hostname)&&/^\/(watch|shorts)/.test(location.pathname);
if(video||[...src.querySelectorAll('p')].reduce((n,p)=>n+p.innerText.trim().length,0)<400){
 document.getElementById('__lfNone')?.remove();
 const t=document.createElement('lf-toast');t.id='__lfNone';t.textContent='No article found on this page';
 t.style.cssText='all:initial!important;position:fixed!important;left:20px!important;bottom:20px!important;z-index:2147483647!important;padding:12px 16px!important;border-radius:8px!important;background:#1d2a22!important;color:#e6efe8!important;font:14px Segoe UI,sans-serif!important';
 document.documentElement.append(t);setTimeout(()=>t.remove(),3000);return}
const body=src.cloneNode(true);
body.querySelectorAll('script,style,iframe,nav,aside,form,button,input,footer,svg').forEach(e=>e.remove());
body.querySelectorAll('*').forEach(e=>[...e.attributes].forEach(a=>{if(/^(on|style|class)/i.test(a.name))e.removeAttribute(a.name)}));
const host=document.createElement('lf-reader'),root=host.attachShadow({mode:'open'}),css=new CSSStyleSheet();
// Inline !important, because a site's own CSS resets would otherwise override :host and leave it see-through.
host.style.cssText='all:initial!important;display:block!important;position:fixed!important;inset:0!important;z-index:2147483647!important;overflow:auto!important;overscroll-behavior:contain!important;color-scheme:dark!important;background:#1d2a22!important;color:#e6efe8!important;font:19px/1.7 Georgia,serif!important';
css.replaceSync('main{max-width:680px;margin:auto;padding:48px 24px}img,video{max-width:100%;height:auto}a{color:#6fcf97}h1,h2,h3{line-height:1.3}pre{overflow:auto}');
root.adoptedStyleSheets=[css];
const page=document.createElement('main'),h=document.createElement('h1');
h.textContent=document.title;if(!body.querySelector('h1'))page.append(h);
page.append(body);root.append(page);document.documentElement.append(host);
const doc=document.documentElement,old=doc.style.overflow,priority=doc.style.getPropertyPriority('overflow');
doc.style.setProperty('overflow','hidden','important');
const esc=e=>{if(e.key==='Escape'){e.preventDefault();e.stopImmediatePropagation();window.__lfReaderClose()}};
window.__lfReaderClose=()=>{host.remove();removeEventListener('keydown',esc,true);
 doc.style.setProperty('overflow',old,priority);delete window.__lfReader;delete window.__lfReaderClose};
addEventListener('keydown',esc,true);
window.__lfReader=host;host.tabIndex=0;host.focus();
})())js";

// Sends the IDs of sleeping tabs to the sidebar.
static void mark_sleeping() {
    if (!g_ui.web) return;
    std::wstring ids;
    for (auto& [id, v] : g_tabs)
        if (v.asleep) ids += std::to_wstring(id) + L",";
    g_ui.web->ExecuteScript((L"window.lfSleep&&lfSleep([" + ids + L"])").c_str(), nullptr);
}

static std::wstring source(ICoreWebView2* web) {
    LPWSTR s = nullptr; web->get_Source(&s);
    std::wstring out = s ? s : L"";
    CoTaskMemFree(s);
    return out;
}

static std::wstring rules_for(const std::wstring& url) { return wide(hidden_script(utf8(url).c_str())); }

// Registers the page's hide rules to run before the next document is drawn.
static void prepare_rules(int id, const std::wstring& url) {
    auto found = g_tabs.find(id);
    if (found == g_tabs.end() || !found->second.web) return;
    View& v = found->second;
    if (!v.script.empty()) v.web->RemoveScriptToExecuteOnDocumentCreated(v.script.c_str());
    v.script.clear();
    int gen = ++v.gen;
    v.web->AddScriptToExecuteOnDocumentCreated(rules_for(url).c_str(),
        Callback<ICoreWebView2AddScriptToExecuteOnDocumentCreatedCompletedHandler>(
            [id, gen](HRESULT hr, LPCWSTR script) -> HRESULT {
                auto it = g_tabs.find(id);
                if (FAILED(hr) || it == g_tabs.end() || !it->second.web) return S_OK;
                if (it->second.gen == gen) it->second.script = script;
                else it->second.web->RemoveScriptToExecuteOnDocumentCreated(script);
                return S_OK;
            }).Get());
}

// Short message in the sidebar; clicking it opens the Downloads folder.
static int g_downloads = 0;

static void note(const wchar_t* text) {
    if (g_ui.web) g_ui.web->ExecuteScript((std::wstring(L"window.lfNote&&lfNote('") + text + L"'," + (g_downloads ? L"false" : L"true") + L")").c_str(), nullptr);
}

static void watch_downloads(ICoreWebView2* web) {
    ComPtr<ICoreWebView2> base(web);
    ComPtr<ICoreWebView2_4> web4;
    if (FAILED(base.As(&web4))) return;
    EventRegistrationToken t;
    web4->add_DownloadStarting(Callback<ICoreWebView2DownloadStartingEventHandler>(
        [](ICoreWebView2*, ICoreWebView2DownloadStartingEventArgs* a) -> HRESULT {
            ComPtr<ICoreWebView2DownloadOperation> op;
            if (FAILED(a->get_DownloadOperation(&op))) return S_OK;
            ++g_downloads;
            note(L"Downloading\u2026");
            EventRegistrationToken t;
            op->add_StateChanged(Callback<ICoreWebView2StateChangedEventHandler>(
                [](ICoreWebView2DownloadOperation* d, IUnknown*) -> HRESULT {
                    COREWEBVIEW2_DOWNLOAD_STATE state;
                    d->get_State(&state);
                    if (state != COREWEBVIEW2_DOWNLOAD_STATE_IN_PROGRESS && g_downloads > 0) --g_downloads;
                    if (state == COREWEBVIEW2_DOWNLOAD_STATE_COMPLETED) note(L"Download complete");
                    if (state == COREWEBVIEW2_DOWNLOAD_STATE_INTERRUPTED) note(L"Download stopped");
                    return S_OK;
                }).Get(), &t);
            return S_OK;
        }).Get(), &t);
}

// Sends the IDs of tabs playing sound to the sidebar.
static void mark_audio() {
    if (!g_ui.web) return;
    std::wstring ids, muted;
    for (auto& [id, v] : g_tabs) {
        if (v.audio) ids += std::to_wstring(id) + L",";
        if (v.muted) muted += std::to_wstring(id) + L",";
    }
    g_ui.web->ExecuteScript((L"window.lfAudio&&lfAudio([" + ids + L"],[" + muted + L"])").c_str(), nullptr);
}

static void apply_mute(View& v) {
    ComPtr<ICoreWebView2_8> web8;
    if (v.web && SUCCEEDED(v.web.As(&web8))) web8->put_IsMuted(v.muted);
}

static void watch_audio_and_zoom(int id, ICoreWebView2* web) {
    EventRegistrationToken t;
    web->add_SourceChanged(Callback<ICoreWebView2SourceChangedEventHandler>(
        [id](ICoreWebView2* w, ICoreWebView2SourceChangedEventArgs*) -> HRESULT {
            auto it = g_tabs.find(id);
            if (it == g_tabs.end() || !it->second.ctl) return S_OK;
            it->second.ctl->put_ZoomFactor(zoom_get(utf8(source(w)).c_str()));
            return S_OK;
        }).Get(), &t);
    ComPtr<ICoreWebView2> base(web);
    ComPtr<ICoreWebView2_8> web8;
    if (FAILED(base.As(&web8))) return;
    web8->add_IsDocumentPlayingAudioChanged(Callback<ICoreWebView2IsDocumentPlayingAudioChangedEventHandler>(
        [id](ICoreWebView2* w, IUnknown*) -> HRESULT {
            auto it = g_tabs.find(id);
            ComPtr<ICoreWebView2> from(w);
            ComPtr<ICoreWebView2_8> w8;
            BOOL playing = FALSE;
            if (it == g_tabs.end() || FAILED(from.As(&w8))) return S_OK;
            w8->get_IsDocumentPlayingAudio(&playing);
            it->second.audio = playing;
            mark_audio();
            return S_OK;
        }).Get(), &t);
}

// Greys out Back and Forward when the active tab has nowhere to go.
static void nav_state() {
    if (!g_ui.web) return;
    BOOL back = FALSE, forward = FALSE;
    auto it = g_tabs.find(g_active);
    if (it != g_tabs.end() && it->second.web) {
        it->second.web->get_CanGoBack(&back);
        it->second.web->get_CanGoForward(&forward);
    }
    g_ui.web->ExecuteScript((L"window.lfNav&&lfNav(" + std::to_wstring(back) + L"," + std::to_wstring(forward) + L")").c_str(), nullptr);
}

static void mark_icons() {
    if (!g_ui.web) return;
    std::wstring js = L"window.lfIcons&&lfIcons({";
    for (auto& [id, v] : g_tabs) {
        if (v.icon.empty() || v.secret) continue;
        js += std::to_wstring(id) + L":'";
        for (wchar_t c : v.icon) {  // the address comes from the page, so escape it
            if (c == L'\'' || c == L'\\') js += L'\\';
            if (c >= 32 && c != 0x2028 && c != 0x2029) js += c;
        }
        js += L"',";
    }
    g_ui.web->ExecuteScript((js + L"})").c_str(), nullptr);
}

static void mark_loading() {
    if (!g_ui.web) return;
    std::wstring ids;
    for (auto& [id, v] : g_tabs)
        if (v.loading) ids += std::to_wstring(id) + L",";
    g_ui.web->ExecuteScript((L"window.lfLoad&&lfLoad([" + ids + L"])").c_str(), nullptr);
}

static void set_loading(int id, bool loading) {
    auto it = g_tabs.find(id);
    if (it == g_tabs.end()) return;
    it->second.loading = loading;
    mark_loading();
}

static void watch_chrome(int id, ICoreWebView2* web) {
    EventRegistrationToken t;
    web->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
        [id](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs*) -> HRESULT {
            set_loading(id, true); return S_OK;
        }).Get(), &t);
    web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
        [id](ICoreWebView2*, ICoreWebView2NavigationCompletedEventArgs*) -> HRESULT {
            set_loading(id, false); return S_OK;
        }).Get(), &t);
    web->add_HistoryChanged(Callback<ICoreWebView2HistoryChangedEventHandler>(
        [](ICoreWebView2*, IUnknown*) -> HRESULT { nav_state(); return S_OK; }).Get(), &t);
    ComPtr<ICoreWebView2> base(web);
    ComPtr<ICoreWebView2_15> web15;
    if (FAILED(base.As(&web15))) return;
    web15->add_FaviconChanged(Callback<ICoreWebView2FaviconChangedEventHandler>(
        [id](ICoreWebView2* w, IUnknown*) -> HRESULT {
            auto it = g_tabs.find(id);
            ComPtr<ICoreWebView2> from(w);
            ComPtr<ICoreWebView2_15> w15;
            if (it == g_tabs.end() || FAILED(from.As(&w15))) return S_OK;
            LPWSTR s = nullptr; w15->get_FaviconUri(&s);
            it->second.icon = s ? s : L"";
            CoTaskMemFree(s);
            mark_icons();
            if (!it->second.icon.empty() && !it->second.secret) emit(L"icon " + std::to_wstring(id) + L" " + it->second.icon);  // saved for pinned tabs
            return S_OK;
        }).Get(), &t);
}

// Saves what is visible in the active tab as a PNG in Downloads.
static void screenshot() {
    auto it = g_tabs.find(g_active);
    if (it == g_tabs.end() || !it->second.web) return;
    PWSTR folder = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &folder))) { CoTaskMemFree(folder); return; }
    SYSTEMTIME now; GetLocalTime(&now);
    wchar_t name[64];
    swprintf_s(name, L"\\Leafline-%04d%02d%02d-%02d%02d%02d-%03d.png", now.wYear, now.wMonth, now.wDay,
        now.wHour, now.wMinute, now.wSecond, now.wMilliseconds);
    std::wstring path = std::wstring(folder) + name;
    CoTaskMemFree(folder);
    ComPtr<IStream> file;
    if (FAILED(SHCreateStreamOnFileEx(path.c_str(), STGM_CREATE | STGM_WRITE, FILE_ATTRIBUTE_NORMAL, TRUE, nullptr, &file))) {
        note(L"Screenshot failed"); return;
    }
    it->second.web->CapturePreview(COREWEBVIEW2_CAPTURE_PREVIEW_IMAGE_FORMAT_PNG, file.Get(),
        Callback<ICoreWebView2CapturePreviewCompletedHandler>([file](HRESULT hr) -> HRESULT {
            note(SUCCEEDED(hr) ? L"Screenshot saved" : L"Screenshot failed"); return S_OK;
        }).Get());
}

// Floating video: a playing video follows you in a small window when you leave its tab.
// Scripts use only single quotes, so they can sit inside the JSON as they are.
static void run_as_user(int id, const wchar_t* script) {
    auto it = g_tabs.find(id);
    if (it == g_tabs.end() || !it->second.web) return;
    std::wstring params = L"{\"userGesture\":true,\"expression\":\"" + std::wstring(script) + L"\"}";
    it->second.web->CallDevToolsProtocolMethod(L"Runtime.evaluate", params.c_str(), nullptr);
}

// `manual` is Ctrl+Shift+P: it works on any video, ignores the settings, and toggles.
static void float_video(int id, bool manual) {
    auto it = g_tabs.find(id);
    if (it == g_tabs.end() || !it->second.web) return;
    if (!manual && (!setting("float") || float_blocked(utf8(source(it->second.web.Get())).c_str()))) return;
    std::wstring script = manual
        ? L"(()=>{if(document.pictureInPictureElement){document.exitPictureInPicture();return}"
          L"const v=[...document.querySelectorAll('video')].sort((a,b)=>b.offsetWidth-a.offsetWidth)[0];"
          L"if(v)v.requestPictureInPicture().catch(()=>{})})()"
        : L"(()=>{if(document.pictureInPictureElement)return;"
          L"const v=[...document.querySelectorAll('video')].find(v=>!v.paused&&!v.muted&&v.offsetWidth>200);"
          L"if(v)v.requestPictureInPicture().then(()=>window.__lfPip=true).catch(()=>{})})()";
    run_as_user(id, script.c_str());
}

// Brings back only a window that float_video opened.
static void land_video(int id) {
    run_as_user(id, L"(()=>{if(window.__lfPip&&document.pictureInPictureElement)document.exitPictureInPicture();window.__lfPip=false})()");
}

// The new tab page: one centred address box.
static std::wstring new_tab_page() {
    bool light = setting("light") != 0, secret = private_window() != 0;
    std::wstring bg = secret ? (light ? L"#fcfbff" : L"#1e1830") : (light ? L"#fbfbfb" : L"#1b1b1b");
    std::wstring box = secret ? (light ? L"#eee9fb" : L"#2a2140") : (light ? L"#eeeeee" : L"#222222");
    std::wstring ink = light ? L"#222222" : L"#e8e8e8";
    return L"<!doctype html><meta charset='utf-8'><title>New Tab</title><style>:root{color-scheme:" +
        std::wstring(light ? L"only light" : L"dark") + L"}body{margin:0;height:100vh;display:grid;place-items:center;background:" + bg +
        L"}input{width:min(420px,70vw);padding:12px 16px;border:0;border-radius:10px;outline:0;font:14px Segoe UI,sans-serif;background:" +
        box + L";color:" + ink + L"}</style><input placeholder='Enter a web address' autofocus spellcheck='false' "
        L"onkeydown=\"if(event.key==='Enter'&&value.trim())chrome.webview.postMessage('go\\n'+value)\">";
}

static void load(View& v) {
    if (v.url == L"about:blank") v.web->NavigateToString(new_tab_page().c_str());
    else v.web->Navigate(v.url.c_str());
}

static void attach_features(int id) {
    auto found = g_tabs.find(id);
    if (found == g_tabs.end() || !found->second.web) return;
    ICoreWebView2* web = found->second.web.Get();
    EventRegistrationToken t;
    watch_downloads(web);
    watch_audio_and_zoom(id, web);
    apply_mute(found->second);  // a woken tab stays muted
    watch_chrome(id, web);
    web->add_NavigationStarting(Callback<ICoreWebView2NavigationStartingEventHandler>(
        [id](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* a) -> HRESULT {
            LPWSTR s = nullptr; a->get_Uri(&s);
            auto it = g_tabs.find(id);
            if (s && it != g_tabs.end() && it->second.web && (setting("blocker") || it->second.secret || wcsstr(s, L"/sorry/"))) {
                std::wstring clean = wide(clean_url(utf8(s).c_str()));
                if (!clean.empty()) {  // start again without the trackers
                    a->put_Cancel(TRUE);
                    it->second.web->Navigate(clean.c_str());
                    CoTaskMemFree(s); return S_OK;
                }
            }
            if (s) prepare_rules(id, s);
            CoTaskMemFree(s); return S_OK;
        }).Get(), &t);
    ComPtr<ICoreWebView2> base(web);
    ComPtr<ICoreWebView2_2> web2;
    if (SUCCEEDED(base.As(&web2)))
        web2->add_DOMContentLoaded(Callback<ICoreWebView2DOMContentLoadedEventHandler>(
            [](ICoreWebView2* w, ICoreWebView2DOMContentLoadedEventArgs*) -> HRESULT {
                w->ExecuteScript(rules_for(source(w)).c_str(), nullptr); return S_OK;
            }).Get(), &t);
    web->add_NavigationCompleted(Callback<ICoreWebView2NavigationCompletedEventHandler>(
        [id](ICoreWebView2* w, ICoreWebView2NavigationCompletedEventArgs*) -> HRESULT {
            auto it = g_tabs.find(id);
            if (it == g_tabs.end()) return S_OK;
            int& y = it->second.scroll;
            if (y > 0) w->ExecuteScript((L"window.scrollTo(0," + std::to_wstring(y) + L")").c_str(), nullptr);
            y = 0; return S_OK;
        }).Get(), &t);
    // Pages may only add or undo hide rules for their own address; they cannot send browser commands.
    web->add_WebMessageReceived(Callback<ICoreWebView2WebMessageReceivedEventHandler>(
        [id](ICoreWebView2* w, ICoreWebView2WebMessageReceivedEventArgs* a) -> HRESULT {
            LPWSTR s = nullptr;
            if (SUCCEEDED(a->TryGetWebMessageAsString(&s)) && s) {
                std::wstring m = s;
                // Only the new tab page may ask to go somewhere.
                if (m.rfind(L"go\n", 0) == 0 && id == g_active && source(w) == L"about:blank") emit(L"go " + m.substr(3));
                bool add = m.rfind(L"hide\n", 0) == 0;
                if (add || m.rfind(L"undo\n", 0) == 0) {
                    std::wstring url = source(w);
                    hidden_change(utf8(url).c_str(), utf8(m.substr(5)).c_str(), add);
                    w->ExecuteScript(rules_for(url).c_str(), nullptr);
                }
            }
            CoTaskMemFree(s); return S_OK;
        }).Get(), &t);
}

static void sleep_tabs(bool now) {
    ULONGLONG limit = setting("sleep") * 1000ULL;
    if (!now && !limit) return;
    for (auto& [key, v] : g_tabs) {
        int id = key;
        if (id == g_active || id == g_split || v.pinned || v.secret || !v.web || (!now && GetTickCount64() - v.seen < limit)) continue;
        ComPtr<ICoreWebView2_8> web8;
        BOOL audio = FALSE;
        if (SUCCEEDED(v.web.As(&web8))) web8->get_IsDocumentPlayingAudio(&audio);
        if (audio || keep_awake(utf8(source(v.web.Get())).c_str())) continue;
        ULONGLONG seen = v.seen;
        v.web->ExecuteScript(L"Math.round(window.scrollY)", Callback<ICoreWebView2ExecuteScriptCompletedHandler>(
            [id, seen](HRESULT, LPCWSTR result) -> HRESULT {
                auto it = g_tabs.find(id);
                if (it == g_tabs.end() || id == g_active || id == g_split || it->second.pinned || !it->second.web || it->second.seen != seen) return S_OK;
                View& t = it->second;
                t.scroll = result ? _wtoi(result) : 0;
                t.url = source(t.web.Get());
                t.ctl->get_ZoomFactor(&t.zoom);
                t.ctl->Close(); t.ctl.Reset(); t.web.Reset();
                t.script.clear();
                t.asleep = true;
                t.loading = false;
                mark_sleeping();
                return S_OK;
            }).Get());
    }
}

static void wake(int id) {
    auto it = g_tabs.find(id);
    if (it == g_tabs.end() || !it->second.asleep) return;
    it->second.asleep = false;
    create(id);
    mark_sleeping();
}

// The private window reuses the page tools with the greens swapped for purples.
static std::wstring themed(std::wstring script) {
    if (!private_window()) return script;
    const wchar_t* colors[][2] = {{L"#1d2a22", L"#2a2140"}, {L"#6fcf97", L"#b9a5ff"}, {L"#e6efe8", L"#eee8ff"}};
    for (auto& c : colors)
        for (size_t i; (i = script.find(c[0])) != std::wstring::npos;) script.replace(i, 7, c[1]);
    return script;
}

static void page_tool(WPARAM key) {
    auto it = g_tabs.find(g_active);
    if (it == g_tabs.end() || !it->second.web) return;
    it->second.ctl->MoveFocus(COREWEBVIEW2_MOVE_FOCUS_REASON_PROGRAMMATIC);
    it->second.web->ExecuteScript(themed(key == 'H' ? PICKER : READER).c_str(), nullptr);
}
