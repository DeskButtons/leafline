#![windows_subsystem = "windows"]
//! Browser logic: tabs, address resolution, session. Windows and web views live in host.cpp.
use std::{cell::RefCell, ffi::{c_char, CStr, CString}, fs, path::PathBuf};

extern "C" {
    fn host_run(data_dir: *const c_char, ui_html: *const c_char) -> i32;
    fn host_open(id: i32, url: *const c_char);
    fn host_show(id: i32);
    fn host_close(id: i32);
    fn host_navigate(id: i32, url: *const c_char);
    fn host_action(id: i32, action: i32); // 0 back, 1 forward, 2 reload
    fn host_ui(json: *const c_char);
    fn host_focus_address();
}

mod blocker;
mod hidden;
mod settings;
mod store;

struct Tab { id: i32, url: String, title: String }

#[derive(Default)]
struct State { tabs: Vec<Tab>, active: i32, next: i32, closed: Vec<String> }

thread_local!(static STATE: RefCell<State> = RefCell::new(State::default()));

fn c(s: &str) -> CString { CString::new(s.replace('\0', "")).unwrap() }

fn data_dir() -> PathBuf {
    let dir = PathBuf::from(std::env::var("APPDATA").unwrap_or_else(|_| ".".into())).join("Leafline");
    let _ = fs::create_dir_all(&dir);
    dir
}

/// Turns address-bar text into a URL, falling back to a search.
fn resolve(input: &str) -> String {
    let s = input.trim();
    let lower = s.to_ascii_lowercase();
    if let Some((bang, query)) = s.split_once(' ') {
        let base = match bang.to_ascii_lowercase().as_str() {
            "yt" => Some("https://www.youtube.com/results?search_query="),
            "gh" => Some("https://github.com/search?q="),
            "st" => Some("https://store.steampowered.com/search/?term="),
            _ => None,
        };
        if let Some(base) = base { return format!("{base}{}", encode(query.trim())); }
    }
    if lower.starts_with("http://") || lower.starts_with("https://") { return s.into(); }
    if !s.contains(' ') {
        if lower.starts_with("localhost") { return format!("http://{s}"); }
        if s.contains('.') { return format!("https://{s}"); }
    }
    settings::search_url(&encode(s))
}

fn encode(s: &str) -> String {
    s.bytes().map(|b| match b {
        b'a'..=b'z' | b'A'..=b'Z' | b'0'..=b'9' | b'-' | b'_' | b'.' => (b as char).to_string(),
        _ => format!("%{b:02X}"),
    }).collect()
}

fn json_str(s: &str) -> String {
    let body: String = s.chars().map(|ch| match ch {
        '"' => "\\\"".into(),
        '\\' => "\\\\".into(),
        ch if (ch as u32) < 0x20 => format!("\\u{:04x}", ch as u32),
        ch => ch.to_string(),
    }).collect();
    format!("\"{body}\"")
}

/// Redraws the sidebar and saves the session.
fn sync() {
    let (json, session) = STATE.with(|s| {
        let s = s.borrow();
        let tabs: Vec<String> = s.tabs.iter().map(|t| format!(
            "{{\"id\":{},\"title\":{},\"url\":{}}}", t.id, json_str(&t.title), json_str(&t.url))).collect();
        let urls: Vec<&str> = s.tabs.iter().map(|t| t.url.as_str()).collect();
        (format!("{{\"active\":{},\"tabs\":[{}]}}", s.active, tabs.join(",")), urls.join("\n"))
    });
    unsafe { host_ui(c(&json).as_ptr()) };
    let _ = fs::write(data_dir().join("session.txt"), session);
}

fn open(url: &str) {
    let id = STATE.with(|s| {
        let mut s = s.borrow_mut();
        s.next += 1;
        let id = s.next;
        s.tabs.push(Tab { id, url: url.into(), title: "New tab".into() });
        s.active = id;
        id
    });
    unsafe { host_open(id, c(url).as_ptr()); host_show(id); }
}

fn select(id: i32) {
    STATE.with(|s| s.borrow_mut().active = id);
    unsafe { host_show(id) };
}

fn close(id: i32) {
    let next = STATE.with(|s| {
        let mut s = s.borrow_mut();
        let i = s.tabs.iter().position(|t| t.id == id)?;
        let url = s.tabs.remove(i).url;
        if url.starts_with("http") { s.closed.push(url); }
        if s.closed.len() > 25 { s.closed.remove(0); }
        if s.tabs.is_empty() { return Some(None); }
        if s.active == id { s.active = s.tabs[i.min(s.tabs.len() - 1)].id; }
        Some(Some(s.active))
    });
    let Some(next) = next else { return };
    unsafe { host_close(id) };
    match next { Some(a) => unsafe { host_show(a) }, None => open(&settings::home_url()) }
}

#[no_mangle]
pub extern "C" fn core_event(msg: *const c_char) {
    let msg = unsafe { CStr::from_ptr(msg) }.to_string_lossy().into_owned();
    let (cmd, arg) = msg.split_once(' ').unwrap_or((&msg, ""));
    let active = STATE.with(|s| s.borrow().active);
    let num = arg.parse::<i32>().unwrap_or(0);
    match cmd {
        "ready" => {
            if STATE.with(|s| s.borrow().tabs.is_empty()) {
                let saved = fs::read_to_string(data_dir().join("session.txt")).unwrap_or_default();
                for url in saved.lines().filter(|l| l.starts_with("http")) { open(url); }
                if STATE.with(|s| s.borrow().tabs.is_empty()) { open(&settings::home_url()); }
            }
        }
        "new" => { open(&settings::home_url()); unsafe { host_focus_address() } }
        "popup" if arg.starts_with("http") => open(arg),
        "sel" => select(num),
        "extpage" if arg.starts_with("chrome-extension://") => open(arg),
        "reopen" => if let Some(url) = STATE.with(|s| s.borrow_mut().closed.pop()) { open(&url) },
        "forget" => STATE.with(|s| s.borrow_mut().closed.clear()),
        "close" => close(num),
        "closecur" => close(active),
        "focus" => unsafe { host_focus_address() },
        "go" if !arg.trim().is_empty() => unsafe { host_navigate(active, c(&resolve(arg)).as_ptr()) },
        "back" => unsafe { host_action(active, 0) },
        "forward" => unsafe { host_action(active, 1) },
        "reload" => unsafe { host_action(active, 2) },
        "url" | "title" => {
            let (id, value) = arg.split_once(' ').unwrap_or((arg, ""));
            let id: i32 = id.parse().unwrap_or(0);
            STATE.with(|s| if let Some(t) = s.borrow_mut().tabs.iter_mut().find(|t| t.id == id) {
                if cmd == "url" { t.url = value.into() } else {
                    t.title = value.into();
                    store::visit(&t.url, value);
                }
            });
        }
        _ => {}
    }
    sync();
}

fn main() {
    let dir = c(&data_dir().join("profile").to_string_lossy());
    let ui = c(include_str!("sidebar.html"));
    std::process::exit(unsafe { host_run(dir.as_ptr(), ui.as_ptr()) });
}
