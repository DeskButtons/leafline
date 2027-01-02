#![windows_subsystem = "windows"]
//! Browser logic: tabs, address resolution, session. Windows and web views live in host.cpp.
use std::{cell::RefCell, ffi::{c_char, CStr, CString}, fs, path::PathBuf};

extern "C" {
    fn host_run(data_dir: *const c_char, ui_html: *const c_char) -> i32;
    fn host_open(id: i32, url: *const c_char);
    fn host_private(id: i32);
    fn host_forward(url: *const c_char) -> i32;
    fn host_open_asleep(id: i32, url: *const c_char);
    fn host_show(id: i32);
    fn host_close(id: i32);
    fn host_pin(id: i32, pinned: i32);
    fn host_navigate(id: i32, url: *const c_char);
    fn host_action(id: i32, action: i32); // 0 back, 1 forward, 2 reload
    fn host_ui(json: *const c_char);
    fn host_focus_address();
}

mod blocker;
mod hidden;
mod settings;
mod store;

/// A local page drawn by host.cpp.
const NEW_TAB: &str = "about:blank";

struct Tab { id: i32, url: String, title: String, icon: String, pinned: bool, private: bool }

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
    if lower.starts_with("file:") { return s.into(); }
    if let Some(url) = file_url(s) { return url; }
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
            "{{\"id\":{},\"title\":{},\"url\":{},\"icon\":{},\"pinned\":{},\"private\":{}}}",
            t.id, json_str(&t.title), json_str(&t.url), json_str(&t.icon), t.pinned, t.private)).collect();
        let urls: Vec<String> = s.tabs.iter().filter(|t| !t.pinned && !t.private)
            .map(|t| format!("{}\t{}", t.url, t.title.replace(['\t', '\r', '\n'], " "))).collect();
        (format!("{{\"active\":{},\"tabs\":[{}]}}", s.active, tabs.join(",")), urls.join("\n"))
    });
    unsafe { host_ui(c(&json).as_ptr()) };
    if !private_mode() && !extra_window() {  // only the first window saves tabs
        save_pins();
        let _ = fs::write(data_dir().join("session.txt"), session);
    }
}

fn open(url: &str) { open_tab(url, false) }

/// True in the separate purple window, started with --private. It saves no tabs.
fn private_mode() -> bool { std::env::args().any(|a| a == "--private") }

/// An extra normal window from Ctrl+N. The first window owns the saved tabs.
fn extra_window() -> bool { std::env::args().any(|a| a == "--window") }

/// The file or link Windows asked us to open, as an address.
fn argument_url() -> Option<String> {
    let arg = file_argument()?;
    if arg.starts_with("http://") || arg.starts_with("https://") { Some(arg) } else { file_url(&arg) }
}

/// The file Windows passed in, as with "Open with".
fn file_argument() -> Option<String> { std::env::args().skip(1).find(|a| !a.starts_with("--")) }

/// "C:\a b.pdf" becomes file:///C:/a%20b.pdf. None if the text isn't a Windows path.
fn file_url(input: &str) -> Option<String> {
    let path = input.trim().trim_matches('"').replace('\\', "/");
    let drive = path.as_bytes().get(1..3) == Some(b":/");
    let prefix = if drive { "file:///" } else if path.starts_with("//") { "file:" } else { return None };
    let encoded: String = path.bytes().map(|b| match b {
        b'a'..=b'z' | b'A'..=b'Z' | b'0'..=b'9' | b'/' | b':' | b'-' | b'_' | b'.' | b'~' => (b as char).to_string(),
        _ => format!("%{b:02X}"),
    }).collect();
    Some(format!("{prefix}{encoded}"))
}

fn new_window(flag: &str) {
    if let Ok(exe) = std::env::current_exe() { let _ = std::process::Command::new(exe).arg(flag).spawn(); }
}

#[no_mangle]
pub extern "C" fn private_window() -> i32 { private_mode() as i32 }

fn open_tab(url: &str, private: bool) {
    let private = private || private_mode();
    let id = STATE.with(|s| {
        let mut s = s.borrow_mut();
        s.next += 1;
        let id = s.next;
        s.tabs.push(Tab { id, url: url.into(), title: "New tab".into(), icon: String::new(), pinned: false, private });
        s.active = id;
        id
    });
    unsafe {
        if private { host_private(id) }  // must come before the web view is created
        host_open(id, c(url).as_ptr());
        host_show(id);
    }
}

fn select(id: i32) {
    STATE.with(|s| s.borrow_mut().active = id);
    unsafe { host_show(id) };
}

/// Pins or unpins a tab. Pinned tabs stay together at the top of the list.
fn pin(id: i32) {
    let pinned = STATE.with(|s| {
        let mut s = s.borrow_mut();
        let i = s.tabs.iter().position(|t| t.id == id)?;
        let mut tab = s.tabs.remove(i);
        tab.pinned = !tab.pinned;
        let pinned = tab.pinned;
        let at = s.tabs.iter().filter(|t| t.pinned).count();
        s.tabs.insert(at, tab);
        Some(pinned)
    });
    if let Some(p) = pinned { unsafe { host_pin(id, p as i32) } }
}

/// Adds a saved tab without loading it. It loads the first time it is shown.
fn restore_tab(url: &str, title: &str, icon: &str, pinned: bool) {
    // Web pages, opened files and the new tab page can all be restored.
    if !(url.starts_with("http") || url.starts_with("file:") || url == NEW_TAB) { return; }
    let id = STATE.with(|s| {
        let mut s = s.borrow_mut();
        s.next += 1;
        let id = s.next;
        let title = if title.is_empty() { url } else { title };
        s.tabs.push(Tab { id, url: url.into(), title: title.into(), icon: icon.into(), pinned, private: false });
        s.active = id;
        id
    });
    unsafe {
        host_open_asleep(id, c(url).as_ptr());
        if pinned { host_pin(id, 1) }
    }
}

/// Restores pinned.txt, then session.txt. Only the last tab is loaded right away.
fn restore() {
    let read = |name| fs::read_to_string(data_dir().join(name)).unwrap_or_default();
    for (file, pinned) in [("pinned.txt", true), ("session.txt", false)] {
        for line in read(file).lines() {
            let mut parts = line.split('\t');
            let url = parts.next().unwrap_or("");
            restore_tab(url, parts.next().unwrap_or(""), parts.next().unwrap_or(""), pinned);
        }
    }
    let active = STATE.with(|s| s.borrow().active);
    if active != 0 { unsafe { host_show(active) } }
}

/// Writes pinned.txt only when it changes, to spare slow disks.
fn save_pins() {
    thread_local!(static LAST: RefCell<Option<String>> = RefCell::new(None));
    let clean = |s: &str| s.replace(['\t', '\r', '\n'], " ");
    let text: String = STATE.with(|s| s.borrow().tabs.iter().filter(|t| t.pinned)
        .map(|t| format!("{}\t{}\t{}\n", clean(&t.url), clean(&t.title), clean(&t.icon))).collect());
    LAST.with(|last| {
        if last.borrow().as_ref() != Some(&text) {
            let _ = fs::write(data_dir().join("pinned.txt"), &text);
            *last.borrow_mut() = Some(text);
        }
    });
}

fn close(id: i32) {
    let next = STATE.with(|s| {
        let mut s = s.borrow_mut();
        let i = s.tabs.iter().position(|t| t.id == id)?;
        if s.tabs[i].pinned { return None; }  // unpin first
        let tab = s.tabs.remove(i);
        let url = tab.url;
        if !tab.private && url.starts_with("http") { s.closed.push(url); }
        if s.closed.len() > 25 { s.closed.remove(0); }
        if s.tabs.is_empty() { return Some(None); }
        if s.active == id { s.active = s.tabs[i.min(s.tabs.len() - 1)].id; }
        Some(Some(s.active))
    });
    let Some(next) = next else { return };
    unsafe { host_close(id) };
    match next { Some(a) => unsafe { host_show(a) }, None => open(NEW_TAB) }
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
                if !private_mode() && !extra_window() { restore(); }
                if let Some(url) = argument_url() { open(&url); }
                if STATE.with(|s| s.borrow().tabs.is_empty()) { open(NEW_TAB); }
            }
        }
        "new" => {  // from a private tab, the new one is private too
            let private = STATE.with(|s| s.borrow().tabs.iter().any(|t| t.id == active && t.private));
            open_tab(NEW_TAB, private);
        }
        "popup" if arg.starts_with("http") => open(arg),
        "sel" => select(num),
        "extpage" if arg.starts_with("chrome-extension://") => open(arg),
        "nth" => {  // Ctrl+1 to Ctrl+8 by position, Ctrl+9 for the last tab
            let id = STATE.with(|s| {
                let s = s.borrow();
                let tab = if num == 9 { s.tabs.last() } else { s.tabs.get((num as usize).wrapping_sub(1)) };
                tab.map(|t| t.id)
            });
            if let Some(id) = id { select(id) }
        }
        "pin" => pin(num),
        "private" => new_window("--private"),
        "window" => new_window("--window"),
        "file" => open(&resolve(arg)),
        "ppopup" if arg.starts_with("http") => open_tab(arg, true),
        "reopen" => if let Some(url) = STATE.with(|s| s.borrow_mut().closed.pop()) { open(&url) },
        "forget" => STATE.with(|s| s.borrow_mut().closed.clear()),
        "close" => close(num),
        "closecur" => close(active),
        "focus" => unsafe { host_focus_address() },
        "go" if !arg.trim().is_empty() => unsafe { host_navigate(active, c(&resolve(arg)).as_ptr()) },
        "back" => unsafe { host_action(active, 0) },
        "forward" => unsafe { host_action(active, 1) },
        "reload" => unsafe { host_action(active, 2) },
        "url" | "title" | "icon" => {
            let (id, value) = arg.split_once(' ').unwrap_or((arg, ""));
            let id: i32 = id.parse().unwrap_or(0);
            STATE.with(|s| if let Some(t) = s.borrow_mut().tabs.iter_mut().find(|t| t.id == id) {
                if cmd == "url" { t.url = value.into() } else if cmd == "icon" { t.icon = value.into() } else {
                    t.title = value.into();
                    if !t.private { store::visit(&t.url, value); }
                }
            });
        }
        _ => {}
    }
    sync();
}

fn main() {
    // Already running? Hand the file or link to that window and stop.
    if !private_mode() && !extra_window() {
        if let Some(url) = argument_url() {
            if unsafe { host_forward(c(&url).as_ptr()) } != 0 { return; }
        }
    }
    let dir = c(&data_dir().join(if private_mode() { "private-profile" } else { "profile" }).to_string_lossy());
    let ui = c(include_str!("sidebar.html"));
    std::process::exit(unsafe { host_run(dir.as_ptr(), ui.as_ptr()) });
}
