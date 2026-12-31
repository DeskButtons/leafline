//! %APPDATA%\Leafline\settings.json and the data behind the Settings view.
use std::{cell::RefCell, collections::BTreeMap, ffi::{c_char, CStr, CString}, fs, path::PathBuf};

const DEFAULTS: [(&str, &str); 10] =
    [("engine", "duckduckgo"), ("theme", "dark"), ("sleep", "300"), ("compact", "0"), ("blocker", "1"), ("awake", ""),
     ("darken", "0"), ("confirmquit", "0"), ("float", "1"), ("nofloat", "")]; // float: 0 off, 1 tabs, 2 tabs and apps

fn file() -> PathBuf {
    PathBuf::from(std::env::var_os("APPDATA").unwrap_or_default()).join("Leafline").join("settings.json")
}

fn load() -> BTreeMap<String, String> {
    let mut map: BTreeMap<String, String> = DEFAULTS.iter().map(|(k, v)| (k.to_string(), v.to_string())).collect();
    let text = fs::read_to_string(file()).unwrap_or_default();
    let words: Vec<&str> = text.split('"').skip(1).step_by(2).collect();
    for pair in words.chunks_exact(2) { map.insert(pair[0].into(), pair[1].into()); }
    map
}

thread_local! {
    static SET: RefCell<BTreeMap<String, String>> = RefCell::new(load());
    static OUT: RefCell<CString> = RefCell::new(CString::default());
}

fn get(key: &str) -> String { SET.with(|s| s.borrow().get(key).cloned().unwrap_or_default()) }

fn body() -> String {
    SET.with(|s| s.borrow().iter().map(|(k, v)| format!("\"{k}\":\"{v}\"")).collect::<Vec<_>>().join(","))
}

pub fn search_url(q: &str) -> String {
    let base = match get("engine").as_str() {
        "google" => "https://www.google.com/search?q=",
        "brave" => "https://search.brave.com/search?q=",
        "startpage" => "https://www.startpage.com/sp/search?query=",
        _ => "https://duckduckgo.com/?q=",
    };
    format!("{base}{q}")
}

unsafe fn text(p: *const c_char) -> String { CStr::from_ptr(p).to_string_lossy().into_owned() }

/// Number for C++: sleep seconds, or 1/0 for compact, blocker and light theme.
#[no_mangle]
pub extern "C" fn setting(key: *const c_char) -> i32 {
    let key = unsafe { text(key) };
    if key == "light" { return (get("theme") == "light") as i32; }
    get(&key).parse().unwrap_or(0)
}

/// 1 if the page's domain, or a parent of it, is on the keep-awake list.
#[no_mangle]
pub extern "C" fn keep_awake(url: *const c_char) -> i32 {
    listed("awake", &unsafe { text(url) })
}

#[no_mangle]
pub extern "C" fn float_blocked(url: *const c_char) -> i32 {
    listed("nofloat", &unsafe { text(url) })
}

fn listed(key: &str, url: &str) -> i32 {
    let Some(host) = crate::hidden::host(url) else { return 0 };
    get(key).split_whitespace()
        .any(|d| host.strip_suffix(d).is_some_and(|rest| rest.is_empty() || rest.ends_with('.'))) as i32
}

/// Re-reads settings.json, which another Leafline window may have changed. Returns 1 if it had.
#[no_mangle]
pub extern "C" fn settings_reload() -> i32 {
    let new = load();
    SET.with(|s| {
        let mut s = s.borrow_mut();
        let changed = *s != new;
        *s = new;
        changed as i32
    })
}

#[no_mangle]
pub extern "C" fn setting_set(key: *const c_char, value: *const c_char) {
    let (key, value) = unsafe { (text(key), text(value)) };
    settings_reload(); // so another window's changes are not overwritten
    if key == "clear" { crate::hidden::clear(&value); return; }
    let (key, value) = if key == "floatsite" {  // turn floating off or on for this page's site
        let Some(host) = crate::hidden::host(&value) else { return };
        let mut sites: Vec<String> = get("nofloat").split_whitespace().map(String::from).collect();
        let before = sites.len();
        sites.retain(|s| *s != host);
        if sites.len() == before { sites.push(host); }
        ("nofloat".to_string(), sites.join(" "))
    } else { (key, value) };
    let list = key == "awake" || key == "nofloat";  // space-separated domains
    let safe = value.bytes().all(|b| b.is_ascii_alphanumeric() || (list && matches!(b, b'.' | b'-' | b' ')));
    if !safe || !DEFAULTS.iter().any(|d| d.0 == key) { return; }
    SET.with(|s| s.borrow_mut().insert(key, value));
    let _ = fs::write(file(), format!("{{{}}}", body()));
}

#[no_mangle]
pub extern "C" fn settings_json() -> *const c_char {
    let json = format!("{{{},\"version\":\"{}\",\"hidden\":[{}]}}",
        body(), env!("CARGO_PKG_VERSION"), crate::hidden::domains());
    OUT.with(|o| { *o.borrow_mut() = CString::new(json).unwrap_or_default(); o.borrow().as_ptr() })
}

#[no_mangle]
pub extern "C" fn settings_html() -> *const c_char {
    concat!(include_str!("settings.html"), "\0").as_ptr().cast()
}
