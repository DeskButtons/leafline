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

/// One line of adblock.txt. Anything unsupported gives None and is ignored.
fn parse_line(line: &str) -> Option<String> {
    let line = line.trim_start_matches('\u{feff}').trim();
    if line.starts_with('!') { return None; }
    let mut words = line.split('#').next()?.split_whitespace();
    let (first, second) = (words.next()?, words.next());
    let domain = match second {
        Some(d) if first == "0.0.0.0" || first == "127.0.0.1" => d,
        Some(_) => return None,
        None => match first.strip_prefix("||") {
            Some(rule) => rule.strip_suffix('^')?,
            None => first,
        },
    };
    let valid = domain.contains('.')
        && domain.bytes().all(|b| b.is_ascii_alphanumeric() || matches!(b, b'.' | b'-' | b'_'))
        && domain.parse::<std::net::Ipv4Addr>().is_err();
    valid.then(|| domain.to_ascii_lowercase())
}

/// adblock.txt, read once: next to the .exe first, otherwise in %APPDATA%\Leafline.
fn user_domains() -> &'static HashSet<String> {
    static LIST: OnceLock<HashSet<String>> = OnceLock::new();
    LIST.get_or_init(|| {
        let beside = env::current_exe().ok().and_then(|p| Some(p.parent()?.join("adblock.txt")));
        let appdata = env::var_os("APPDATA").map(|p| PathBuf::from(p).join("Leafline").join("adblock.txt"));
        let bytes = [beside, appdata].into_iter().flatten().find_map(|p| fs::read(p).ok());
        bytes.map(|b| String::from_utf8_lossy(&b).lines().filter_map(parse_line).collect())
            .unwrap_or_default()
    })
}

/// Checks the host and each parent domain against the user's list.
fn user_blocked(host: &str) -> bool {
    let list = user_domains();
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
    DOMAINS.iter().any(|d| within(&host, d))
        || user_blocked(&host)
        || PATHS.iter().any(|(d, p)| within(&host, d)
            && path.strip_prefix(p).is_some_and(|r| r.is_empty() || p.ends_with('/') || r.starts_with('/')))
}

#[no_mangle]
pub extern "C" fn should_block(url: *const c_char) -> i32 {
    blocked(&unsafe { CStr::from_ptr(url) }.to_string_lossy()) as i32
}
