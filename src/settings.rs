//! %APPDATA%\Leafline\settings.json and the data behind the Settings view.
use std::{cell::RefCell, collections::BTreeMap, ffi::{c_char, CStr, CString}, fs, path::PathBuf};

const DEFAULTS: [(&str, &str); 6] =
    [("engine", "duckduckgo"), ("theme", "dark"), ("sleep", "300"), ("compact", "0"), ("blocker", "1"), ("awake", "")];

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

pub fn home_url() -> String {
    match get("engine").as_str() {
        "google" => "https://www.google.com/",
        "brave" => "https://search.brave.com/",
        "startpage" => "https://www.startpage.com/",
        _ => "https://duckduckgo.com/",
    }.into()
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
    let Some(host) = crate::hidden::host(&unsafe { text(url) }) else { return 0 };
    get("awake").split_whitespace()
        .any(|d| host.strip_suffix(d).is_some_and(|rest| rest.is_empty() || rest.ends_with('.'))) as i32
}

#[no_mangle]
pub extern "C" fn setting_set(key: *const c_char, value: *const c_char) {
    let (key, value) = unsafe { (text(key), text(value)) };
    if key == "clear" { crate::hidden::clear(&value); return; }
    let list = key == "awake";  // space-separated domains
    let safe = value.bytes().all(|b| b.is_ascii_alphanumeric() || (list && matches!(b, b'.' | b'-' | b' ')));
    if !safe || !DEFAULTS.iter().any(|d| d.0 == key) { return; }
    SET.with(|s| s.borrow_mut().insert(key, value));
    let _ = fs::write(file(), format!("{{{}}}", body()));
}

#[no_mangle]
pub extern "C" fn settings_json() -> *const c_char {
    let json = format!("{{{},\"hidden\":[{}]}}", body(), crate::hidden::domains());
    OUT.with(|o| { *o.borrow_mut() = CString::new(json).unwrap_or_default(); o.borrow().as_ptr() })
}

#[no_mangle]
pub extern "C" fn settings_html() -> *const c_char {
    concat!(include_str!("settings.html"), "\0").as_ptr().cast()
}
