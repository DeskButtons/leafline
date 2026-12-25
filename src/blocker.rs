//! Small ad and tracker filter. A listed domain also covers all of its subdomains.
use std::collections::HashSet;
use std::ffi::{c_char, CStr};
use std::{env, fs, path::PathBuf, sync::OnceLock};

const DOMAINS: &[&str] = &[
    "doubleclick.net", "googlesyndication.com", "googleadservices.com", "google-analytics.com",
    "googletagmanager.com", "googletagservices.com", "adservice.google.com", "amazon-adsystem.com",
    "adnxs.com", "adsrvr.org", "rubiconproject.com", "pubmatic.com", "openx.net", "criteo.com",
    "criteo.net", "casalemedia.com", "taboola.com", "outbrain.com", "scorecardresearch.com",
    "quantserve.com", "hotjar.com", "mixpanel.com", "segment.io", "fullstory.com", "clarity.ms",
    "moatads.com", "adform.net", "smartadserver.com", "sharethrough.com", "3lift.com",
    "bidswitch.net", "media.net", "zedo.com", "popads.net", "propellerads.com", "adsterra.com",
    "exoclick.com", "mgid.com", "revcontent.com", "bat.bing.com", "connect.facebook.net",
    "analytics.tiktok.com", "ads-twitter.com", "ads.linkedin.com", "mc.yandex.ru",
];

/// (domain, path prefix) for trackers that share a domain with real content.
const PATHS: &[(&str, &str)] = &[
    ("facebook.com", "/tr"),
    ("youtube.com", "/pagead/"),
    ("youtube.com", "/api/stats/ads"),
    ("google.com", "/pagead/"),
];

fn within(host: &str, domain: &str) -> bool {
    host.strip_suffix(domain).is_some_and(|rest| rest.is_empty() || rest.ends_with('.'))
}

/// Reads the domain from one adblock.txt line. Unsupported rules give None.
fn parse_line(line: &str) -> Option<String> {
    let line = line.trim_start_matches('\u{feff}').trim();
    if line.starts_with('!') { return None; }
    let mut rule = line.split('#').next().unwrap_or("").trim();
    for prefix in ["0.0.0.0", "127.0.0.1"] {
        if let Some(rest) = rule.strip_prefix(prefix) {
            if rest.starts_with(char::is_whitespace) { rule = rest.trim_start(); }
        }
    }
    let rule = rule.strip_prefix("||").unwrap_or(rule);
    let rule = rule.strip_suffix('^').unwrap_or(rule);
    let domain = rule.strip_prefix("*.").unwrap_or(rule);
    let valid = domain.contains('.')
        && domain.bytes().all(|b| b.is_ascii_alphanumeric() || matches!(b, b'.' | b'-' | b'_'))
        && domain.parse::<std::net::Ipv4Addr>().is_err();
    valid.then(|| domain.to_ascii_lowercase())
}

/// Built once: every built-in domain first, then adblock.txt (next to the .exe, else %APPDATA%\Leafline).
fn domains() -> &'static HashSet<String> {
    static LIST: OnceLock<HashSet<String>> = OnceLock::new();
    LIST.get_or_init(|| {
        let mut set: HashSet<String> = DOMAINS.iter().map(|d| d.to_string()).collect();
        let beside = env::current_exe().ok().and_then(|p| Some(p.parent()?.join("adblock.txt")));
        let appdata = env::var_os("APPDATA").map(|p| PathBuf::from(p).join("Leafline").join("adblock.txt"));
        if let Some(bytes) = [beside, appdata].into_iter().flatten().find_map(|p| fs::read(p).ok()) {
            set.extend(String::from_utf8_lossy(&bytes).lines().filter_map(parse_line));
        }
        set
    })
}

/// True if the host or any parent domain is listed (ad.doubleclick.net matches doubleclick.net).
fn listed(host: &str) -> bool {
    let list = domains();
    std::iter::successors(Some(host), |h| h.split_once('.').map(|(_, parent)| parent))
        .any(|h| list.contains(h))
}

fn blocked(url: &str) -> bool {
    let Some((scheme, rest)) = url.split_once("://") else { return false };
    if !matches!(scheme, "http" | "https" | "ws" | "wss") { return false; }
    let end = rest.find(['/', '?', '#']).unwrap_or(rest.len());
    let (authority, path) = rest.split_at(end);
    let host = authority.rsplit('@').next().unwrap_or("");
    let host = host.split(':').next().unwrap_or("").trim_end_matches('.').to_ascii_lowercase();
    let path = path.split(['?', '#']).next().unwrap_or("");
    listed(&host)
        || PATHS.iter().any(|(d, p)| within(&host, d)
            && path.strip_prefix(p).is_some_and(|r| r.is_empty() || p.ends_with('/') || r.starts_with('/')))
}

#[no_mangle]
pub extern "C" fn should_block(url: *const c_char) -> i32 {
    blocked(&unsafe { CStr::from_ptr(url) }.to_string_lossy()) as i32
}
