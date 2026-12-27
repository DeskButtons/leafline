//! Saved element-hiding rules: %APPDATA%\Leafline\hidden.json as {"domain":["selector"]}.
use std::{cell::RefCell, collections::BTreeMap, ffi::{c_char, CStr, CString}, fs, path::PathBuf};

type Rules = BTreeMap<String, Vec<String>>;

thread_local! {
    static RULES: RefCell<Rules> = RefCell::new(parse(&fs::read_to_string(file()).unwrap_or_default()));
    static OUT: RefCell<CString> = RefCell::new(CString::default());
}

fn file() -> PathBuf {
    PathBuf::from(std::env::var_os("APPDATA").unwrap_or_default()).join("Leafline").join("hidden.json")
}

fn quote(s: &str) -> String {
    let mut out = String::from("\"");
    for c in s.chars() {
        match c {
            '"' | '\\' => { out.push('\\'); out.push(c) }
            c if (c as u32) < 32 || c == '\u{2028}' || c == '\u{2029}' => out.push(' '),
            c => out.push(c),
        }
    }
    out + "\""
}

/// Reads only the shape written by `save`: a string before ':' is a domain.
fn parse(text: &str) -> Rules {
    let (mut rules, mut key) = (Rules::new(), String::new());
    let mut chars = text.chars().peekable();
    while let Some(c) = chars.next() {
        if c != '"' { continue; }
        let mut s = String::new();
        while let Some(c) = chars.next() {
            match c { '"' => break, '\\' => s.extend(chars.next()), c => s.push(c) }
        }
        while chars.peek().is_some_and(|c| c.is_whitespace()) { chars.next(); }
        if chars.peek() == Some(&':') { key = s } else { rules.entry(key.clone()).or_default().push(s) }
    }
    rules
}

fn save(rules: &Rules) {
    let body: Vec<String> = rules.iter().map(|(d, list)| {
        format!("{}:[{}]", quote(d), list.iter().map(|s| quote(s)).collect::<Vec<_>>().join(","))
    }).collect();
    let _ = fs::write(file(), format!("{{{}}}", body.join(",\n")));
}

pub(crate) fn host(url: &str) -> Option<String> {
    let (scheme, rest) = url.split_once("://")?;
    if scheme != "http" && scheme != "https" { return None; }
    let authority = rest.split(['/', '?', '#']).next()?;
    Some(authority.rsplit('@').next()?.split(':').next()?.to_ascii_lowercase())
}

unsafe fn text(p: *const c_char) -> String { CStr::from_ptr(p).to_string_lossy().into_owned() }

/// Script that applies the page's rules. The pointer is valid until the next call.
#[no_mangle]
pub extern "C" fn hidden_script(url: *const c_char) -> *const c_char {
    let domain = host(&unsafe { text(url) }).unwrap_or_default();
    let css: String = RULES.with(|r| r.borrow().get(&domain).map(|list|
        list.iter().map(|s| format!("{s}{{display:none!important}}")).collect()).unwrap_or_default());
    // Built-in cosmetic rule for the ad block test page.
    let css = if domain == "adblock.turtlecute.org" { css + ".adbox.banner_ads.adsbox,.textads{display:none!important}" } else { css };
    let js = format!("(()=>{{if(location.hostname!=={})return;let s=window.__lfSheet;\
        if(!s){{s=window.__lfSheet=new CSSStyleSheet();document.adoptedStyleSheets=[...document.adoptedStyleSheets,s]}}\
        s.replaceSync({})}})()", quote(&domain), quote(&css));
    OUT.with(|o| { *o.borrow_mut() = CString::new(js.replace('\0', "")).unwrap_or_default(); o.borrow().as_ptr() })
}

#[no_mangle]
pub extern "C" fn hidden_change(url: *const c_char, selector: *const c_char, add: i32) {
    let (Some(domain), sel) = (host(&unsafe { text(url) }), unsafe { text(selector) }) else { return };
    // Selectors come from web pages, so refuse anything that could add other CSS.
    if sel.is_empty() || sel.len() > 500 || sel.contains(['{', '}', '<', ';', '@']) { return; }
    RULES.with(|r| {
        let mut r = r.borrow_mut();
        let list = r.entry(domain).or_default();
        let found = list.iter().position(|s| *s == sel);
        match (add != 0, found) {
            (true, None) => list.push(sel),
            (false, Some(i)) => { list.remove(i); }
            _ => return,
        }
        save(&r);
    });
}

/// Domains with rules, as JSON strings for the Settings view.
pub fn domains() -> String {
    RULES.with(|r| r.borrow().iter().filter(|(_, l)| !l.is_empty()).map(|(d, _)| quote(d)).collect::<Vec<_>>().join(","))
}

pub fn clear(domain: &str) {
    RULES.with(|r| { let mut r = r.borrow_mut(); if r.remove(domain).is_some() { save(&r) } });
}
