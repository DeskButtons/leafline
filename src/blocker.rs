//! Small ad and tracker filter. A listed domain also covers all of its subdomains.
use std::ffi::{c_char, CStr};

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

fn blocked(url: &str) -> bool {
    let Some((scheme, rest)) = url.split_once("://") else { return false };
    if !matches!(scheme, "http" | "https" | "ws" | "wss") { return false; }
    let end = rest.find(['/', '?', '#']).unwrap_or(rest.len());
    let (authority, path) = rest.split_at(end);
    let host = authority.rsplit('@').next().unwrap_or("");
    let host = host.split(':').next().unwrap_or("").trim_end_matches('.').to_ascii_lowercase();
    let path = path.split(['?', '#']).next().unwrap_or("");
    DOMAINS.iter().any(|d| within(&host, d))
        || PATHS.iter().any(|(d, p)| within(&host, d)
            && path.strip_prefix(p).is_some_and(|r| r.is_empty() || p.ends_with('/') || r.starts_with('/')))
}

#[no_mangle]
pub extern "C" fn should_block(url: *const c_char) -> i32 {
    blocked(&unsafe { CStr::from_ptr(url) }.to_string_lossy()) as i32
}
