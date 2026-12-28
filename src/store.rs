//! history.txt (url, tab, title) and zoom.txt (domain, tab, zoom) in %APPDATA%\Leafline.
use std::{cell::RefCell, ffi::{c_char, CStr, CString}, fs, io::Write, path::PathBuf};
use crate::{hidden::host, json_str};

thread_local! {
    static HISTORY: RefCell<Vec<String>> = RefCell::new(read("history.txt"));
    static ZOOM: RefCell<Vec<String>> = RefCell::new(read("zoom.txt"));
    static OUT: RefCell<CString> = RefCell::new(CString::default());
}

fn path(name: &str) -> PathBuf {
    PathBuf::from(std::env::var_os("APPDATA").unwrap_or_default()).join("Leafline").join(name)
}

fn read(name: &str) -> Vec<String> {
    fs::read_to_string(path(name)).unwrap_or_default().lines().map(String::from).collect()
}

/// Appends one line. The file is only rewritten now and then, to spare slow disks.
pub fn visit(url: &str, title: &str) {
    if !url.starts_with("http") { return; }
    HISTORY.with(|h| {
        let mut h = h.borrow_mut();
        if h.last().and_then(|l| l.split('\t').next()) == Some(url) { return; }
        let line = format!("{url}\t{}", title.replace(['\t', '\r', '\n'], " "));
        h.push(line.clone());
        if h.len() > 2200 {
            let extra = h.len() - 2000;
            h.drain(..extra);
            let _ = fs::write(path("history.txt"), h.join("\n") + "\n");
        } else if let Ok(mut f) = fs::OpenOptions::new().create(true).append(true).open(path("history.txt")) {
            let _ = writeln!(f, "{line}");
        }
    });
}

unsafe fn text(p: *const c_char) -> String { CStr::from_ptr(p).to_string_lossy().into_owned() }

#[no_mangle]
pub extern "C" fn history_json() -> *const c_char {
    let rows = HISTORY.with(|h| h.borrow().iter().rev().take(2000).map(|l| {
        let (url, title) = l.split_once('\t').unwrap_or((l, ""));
        format!("[{},{}]", json_str(url), json_str(title))
    }).collect::<Vec<_>>().join(","));
    OUT.with(|o| {
        *o.borrow_mut() = CString::new(format!("{{\"history\":[{rows}]}}")).unwrap_or_default();
        o.borrow().as_ptr()
    })
}

/// Removes one entry for each "url<tab>title" line given, newest first.
#[no_mangle]
pub extern "C" fn history_del(lines: *const c_char) {
    let lines = unsafe { text(lines) };
    HISTORY.with(|h| {
        let mut h = h.borrow_mut();
        for line in lines.split('\n') {
            if let Some(i) = h.iter().rposition(|l| l == line) { h.remove(i); }
        }
        let body: String = h.iter().map(|l| format!("{l}\n")).collect();
        let _ = fs::write(path("history.txt"), body);
    });
}

#[no_mangle]
pub extern "C" fn history_clear() {
    HISTORY.with(|h| h.borrow_mut().clear());
    let _ = fs::remove_file(path("history.txt"));
}

/// The 10 latest different pages as "url<tab>title" lines, for the Back button menu.
#[no_mangle]
pub extern "C" fn history_recent() -> *const c_char {
    let text = HISTORY.with(|h| {
        let (h, mut seen, mut out) = (h.borrow(), Vec::new(), String::new());
        for line in h.iter().rev() {
            let url = line.split('\t').next().unwrap_or("");
            if seen.contains(&url) { continue; }
            seen.push(url);
            out.push_str(line);
            out.push('\n');
            if seen.len() == 10 { break; }
        }
        out
    });
    OUT.with(|o| { *o.borrow_mut() = CString::new(text).unwrap_or_default(); o.borrow().as_ptr() })
}

#[no_mangle]
pub extern "C" fn zoom_get(url: *const c_char) -> f64 {
    let Some(domain) = host(&unsafe { text(url) }) else { return 1.0 };
    ZOOM.with(|z| z.borrow().iter().filter_map(|l| l.split_once('\t')).find(|(d, _)| *d == domain)
        .and_then(|(_, v)| v.parse().ok()).unwrap_or(1.0))
}

#[no_mangle]
pub extern "C" fn zoom_set(url: *const c_char, zoom: f64) {
    let Some(domain) = host(&unsafe { text(url) }) else { return };
    ZOOM.with(|z| {
        let mut z = z.borrow_mut();
        z.retain(|l| l.split('\t').next() != Some(domain.as_str()));
        if (zoom - 1.0).abs() > 0.01 { z.push(format!("{domain}\t{zoom:.2}")); }
        let _ = fs::write(path("zoom.txt"), z.join("\n"));
    });
}

#[no_mangle]
pub extern "C" fn store_clear() {
    history_clear();
    ZOOM.with(|z| z.borrow_mut().clear());
    let _ = fs::remove_file(path("zoom.txt"));
}

/// Adds the page to bookmarks.txt, or removes it if it is already there. Returns 1 when added.
#[no_mangle]
pub extern "C" fn bookmark_toggle(url: *const c_char, title: *const c_char) -> i32 {
    let (url, title) = unsafe { (text(url), text(title)) };
    if !url.starts_with("http") || url.contains(['\t', '\n']) { return 0; }
    let mut list = read("bookmarks.txt");
    let before = list.len();
    list.retain(|l| l.split('\t').next() != Some(url.as_str()));
    let added = list.len() == before;
    if added { list.push(format!("{url}\t{}", title.replace(['\t', '\r', '\n'], " "))); }
    let _ = fs::write(path("bookmarks.txt"), list.join("\n"));
    added as i32
}

#[no_mangle]
pub extern "C" fn bookmarks_json() -> *const c_char {
    let rows = read("bookmarks.txt").iter().map(|l| {
        let (url, title) = l.split_once('\t').unwrap_or((l, ""));
        format!("[{},{}]", json_str(url), json_str(title))
    }).collect::<Vec<_>>().join(",");
    OUT.with(|o| {
        *o.borrow_mut() = CString::new(format!("{{\"marks\":[{rows}]}}")).unwrap_or_default();
        o.borrow().as_ptr()
    })
}
