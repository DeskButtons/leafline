// Unpacked Chromium extensions on the shared profile. Included by views.h.
static ComPtr<ICoreWebView2Profile7> extension_profile() {
    ComPtr<ICoreWebView2_13> web13; ComPtr<ICoreWebView2Profile> profile; ComPtr<ICoreWebView2Profile7> p7;
    if (g_ui.web && SUCCEEDED(g_ui.web.As(&web13)) && SUCCEEDED(web13->get_Profile(&profile))) profile.As(&p7);
    return p7;
}

static std::wstring ext_quote(const wchar_t* s) {
    std::wstring out = L"\"";
    for (; s && *s; ++s) {
        if (*s == L'"' || *s == L'\\') out += L'\\';
        out += *s < 32 ? L' ' : *s;
    }
    return out + L"\"";
}

static void ext_send(const std::wstring& items, const wchar_t* note) {
    if (g_settings.web)
        g_settings.web->PostWebMessageAsJson((L"{\"ext\":[" + items + L"],\"note\":" + ext_quote(note) + L"}").c_str());
}

// Runs `use` with the installed extensions, or tells Settings why it can't.
template <class F> static void with_extensions(F use) {
    auto profile = extension_profile();
    if (!profile || FAILED(profile->GetBrowserExtensions(Callback<ICoreWebView2ProfileGetBrowserExtensionsCompletedHandler>(
            [use](HRESULT hr, ICoreWebView2BrowserExtensionList* list) -> HRESULT {
                if (SUCCEEDED(hr) && list) use(list);
                else ext_send(L"", L"Couldn't read the extension list.");
                return S_OK;
            }).Get())))
        ext_send(L"", L"Extensions need a newer WebView2 Runtime. Please update it.");
}

static std::wstring ext_options(const std::wstring& id);

static void ext_list(std::wstring note) {
    with_extensions([note](ICoreWebView2BrowserExtensionList* list) {
        UINT count = 0; list->get_Count(&count);
        std::wstring items;
        for (UINT i = 0; i < count; ++i) {
            ComPtr<ICoreWebView2BrowserExtension> e;
            if (FAILED(list->GetValueAtIndex(i, &e))) continue;
            LPWSTR id = nullptr, name = nullptr; BOOL on = FALSE;
            e->get_Id(&id); e->get_Name(&name); e->get_IsEnabled(&on);
            items += (items.empty() ? L"" : L",") + std::wstring(L"{\"id\":") + ext_quote(id) +
                L",\"name\":" + ext_quote(name) + L",\"options\":" + (ext_options(id ? id : L"").empty() ? L"false" : L"true") +
                L",\"enabled\":" + (on ? L"true}" : L"false}");
            CoTaskMemFree(id); CoTaskMemFree(name);
        }
        ext_send(items, note.c_str());
    });
}

namespace fs = std::filesystem;
struct Installed { std::wstring folder, error; };

static fs::path ext_root() {
    wchar_t appdata[MAX_PATH] = L"";
    GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    return fs::path(appdata) / L"Leafline" / L"extensions";
}

// Each installed folder has a "<name>.id" file beside it, so an ID can be traced back to it.
static fs::path ext_folder(const std::wstring& id) {
    std::error_code ec;
    for (fs::directory_iterator it(ext_root(), ec), end; !ec && it != end; it.increment(ec)) {
        if (it->path().extension() != L".id") continue;
        std::wifstream file(it->path());
        std::wstring saved;
        if (std::getline(file, saved) && saved == id) return fs::path(it->path()).replace_extension();
    }
    return {};
}

static bool unzip(const fs::path& zip, const fs::path& to) {
    wchar_t system[MAX_PATH] = L"";
    GetSystemDirectoryW(system, MAX_PATH);  // full path, so no other tar.exe can be picked up
    std::wstring line = L"\"" + std::wstring(system) + L"\\tar.exe\" -xf \"" + zip.wstring() + L"\" -C \"" + to.wstring() + L"\"";
    STARTUPINFOW start{sizeof(start)};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(nullptr, &line[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &start, &process)) return false;
    WaitForSingleObject(process.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(process.hProcess, &code);
    CloseHandle(process.hThread); CloseHandle(process.hProcess);
    return code == 0;
}

// Runs on a worker thread: copying can take a while on a hard disk.
static Installed install(const fs::path& picked) {
    std::error_code ec;
    bool zipped = _wcsicmp(picked.extension().c_str(), L".zip") == 0;
    if (!zipped && _wcsicmp(picked.filename().c_str(), L"manifest.json") != 0)
        return {L"", L"Choose a .zip file, or the manifest.json inside a folder."};
    fs::path root = ext_root(), source = zipped ? picked : picked.parent_path(), temp;
    fs::create_directories(root, ec);
    std::wstring name = (zipped ? source.stem() : source.filename()).wstring();
    if (name.empty()) name = L"extension";
    if (zipped) {
        temp = root / (L"_new" + std::to_wstring(GetTickCount64()));
        fs::create_directories(temp, ec);
        if (!unzip(picked, temp)) { fs::remove_all(temp, ec); return {L"", L"Couldn't extract that zip."}; }
        source = temp;
        if (!fs::exists(source / L"manifest.json", ec)) {  // step into a single wrapper folder
            std::vector<fs::path> entries;
            for (fs::directory_iterator it(temp, ec), end; !ec && it != end; it.increment(ec)) entries.push_back(it->path());
            if (entries.size() == 1) source = entries[0];
        }
    }
    Installed result;
    if (!fs::exists(source / L"manifest.json", ec)) result.error = L"No manifest.json found in that extension.";
    else if ((root.wstring() + L"\\").rfind(source.wstring() + L"\\", 0) == 0) result.error = L"Choose the extension's own folder.";
    else {
        fs::path target = root / name;
        for (int n = 2; fs::exists(target, ec); ++n) target = root / (name + L"-" + std::to_wstring(n));
        fs::copy(source, target, fs::copy_options::recursive | fs::copy_options::skip_symlinks, ec);
        if (ec) { fs::remove_all(target, ec); result.error = L"Couldn't copy the extension."; }
        else result.folder = target.wstring();
    }
    if (!temp.empty()) fs::remove_all(temp, ec);
    return result;
}

static void ext_add() {
    if (!extension_profile()) { ext_list(L""); return; }
    ComPtr<IFileOpenDialog> dialog; ComPtr<IShellItem> item;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) return;
    COMDLG_FILTERSPEC filter{L"Extension (.zip or manifest.json)", L"*.zip;manifest.json"};
    dialog->SetFileTypes(1, &filter);
    dialog->SetTitle(L"Pick an extension .zip, or manifest.json in its folder");
    if (FAILED(dialog->Show(g_wnd)) || FAILED(dialog->GetResult(&item))) return;  // cancelled
    PWSTR path = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) return;
    fs::path picked = path;
    CoTaskMemFree(path);
    ext_list(L"Installing\x2026");
    std::thread([picked] {
        Installed* result = new Installed;
        try { *result = install(picked); }
        catch (...) { result->error = L"Couldn't install that extension."; }
        PostMessageW(g_wnd, WM_APP + 5, 0, (LPARAM)result);
    }).detach();
}

// Back on the UI thread: load the copy that now lives in Leafline's folder.
static void ext_installed(const Installed& result) {
    auto profile = extension_profile();
    if (result.folder.empty() || !profile) { ext_list(result.error); return; }
    fs::path folder = result.folder;
    profile->AddBrowserExtension(folder.c_str(), Callback<ICoreWebView2ProfileAddBrowserExtensionCompletedHandler>(
        [folder](HRESULT hr, ICoreWebView2BrowserExtension* added) -> HRESULT {
            std::error_code ec;
            LPWSTR id = nullptr;
            if (SUCCEEDED(hr) && added) added->get_Id(&id);
            if (id) std::wofstream(folder.wstring() + L".id") << id;
            else fs::remove_all(folder, ec);
            ext_list(id ? L"Added. Reload open pages to use it." : L"WebView2 couldn't load that extension.");
            CoTaskMemFree(id);
            return S_OK;
        }).Get());
}

// The extension's settings page from its manifest, or an empty string.
static std::wstring ext_options(const std::wstring& id) {
    fs::path folder = ext_folder(id);
    if (folder.empty()) return L"";
    std::ifstream file(folder / L"manifest.json", std::ios::binary);
    std::string json((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    auto value = [&json](const char* key, size_t from) -> std::string {
        size_t i = json.find(key, from);
        if (i == std::string::npos) return "";
        i = json.find_first_not_of(" \t\r\n:", i + strlen(key));
        if (i == std::string::npos || json[i] != '"') return "";
        std::string out;
        for (++i; i < json.size() && json[i] != '"'; ++i) {
            if (json[i] == '\\' && i + 1 < json.size()) ++i;
            out += json[i];
        }
        return out;
    };
    std::string page = value("\"options_page\"", 0);
    size_t ui = json.find("\"options_ui\"");
    if (page.empty() && ui != std::string::npos) page = value("\"page\"", ui);
    if (!page.empty() && page[0] == '/') page.erase(0, 1);
    return page.empty() ? L"" : wide(page.c_str());
}

// "add", "list", "on <id>", "off <id>", "del <id>" or "opt <id>"
static void ext_command(const std::wstring& command) {
    if (command == L"add") return ext_add();
    size_t space = command.find(L' ');
    if (space == std::wstring::npos) return ext_list(L"");
    std::wstring verb = command.substr(0, space), wanted = command.substr(space + 1);
    if (verb == L"opt") {  // the address is built here, never taken from the page
        std::wstring page = ext_options(wanted);
        if (!page.empty()) emit(L"extpage chrome-extension://" + wanted + L"/" + page);
        return;
    }
    with_extensions([verb, wanted](ICoreWebView2BrowserExtensionList* list) {
        UINT count = 0; list->get_Count(&count);
        for (UINT i = 0; i < count; ++i) {
            ComPtr<ICoreWebView2BrowserExtension> e;
            if (FAILED(list->GetValueAtIndex(i, &e))) continue;
            LPWSTR id = nullptr; e->get_Id(&id);
            bool match = id && wanted == id;
            CoTaskMemFree(id);
            if (!match) continue;
            if (verb == L"del")
                e->Remove(Callback<ICoreWebView2BrowserExtensionRemoveCompletedHandler>(
                    [wanted](HRESULT hr) -> HRESULT {
                        fs::path folder = ext_folder(wanted);
                        std::error_code ec;
                        if (SUCCEEDED(hr) && !folder.empty()) {
                            fs::remove_all(folder, ec);
                            fs::remove(folder.wstring() + L".id", ec);
                        }
                        ext_list(L""); return S_OK;
                    }).Get());
            else
                e->Enable(verb == L"on", Callback<ICoreWebView2BrowserExtensionEnableCompletedHandler>(
                    [](HRESULT) -> HRESULT { ext_list(L""); return S_OK; }).Get());
            return;
        }
        ext_list(L"");
    });
}
