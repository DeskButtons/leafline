//! Small ad and tracker filter. A listed domain also covers all of its subdomains.
use std::collections::HashSet;
use std::ffi::{c_char, CStr};
use std::sync::OnceLock;

const DOMAINS: &[&str] = &[
    "doubleclick.net", "googlesyndication.com", "googleadservices.com", "google-analytics.com", "googletagmanager.com",
    "googletagservices.com", "adservice.google.com", "2mdn.net", "app-measurement.com", "admob.com",
    "invitemedia.com", "amazon-adsystem.com", "adnxs.com", "adsrvr.org", "rubiconproject.com",
    "pubmatic.com", "openx.net", "criteo.com", "criteo.net", "casalemedia.com",
    "taboola.com", "outbrain.com", "bidswitch.net", "3lift.com", "sharethrough.com",
    "smartadserver.com", "adform.net", "media.net", "zedo.com", "mgid.com",
    "revcontent.com", "zergnet.com", "content.ad", "adblade.com", "nativo.com",
    "postrelease.com", "triplelift.com", "indexww.com", "indexexchange.com", "contextweb.com",
    "pulsepoint.com", "lijit.com", "sovrn.com", "sonobi.com", "gumgum.com",
    "yieldmo.com", "teads.tv", "unrulymedia.com", "spotxchange.com", "spotx.tv",
    "springserve.com", "tremorhub.com", "stickyadstv.com", "freewheel.tv", "fwmrm.net",
    "innovid.com", "serving-sys.com", "sizmek.com", "flashtalking.com", "adsafeprotected.com",
    "doubleverify.com", "moatads.com", "moatpixel.com", "adlightning.com", "confiant-integrations.net",
    "yieldlab.net", "yieldlove.com", "improvedigital.com", "360yield.com", "emxdgt.com",
    "rhythmone.com", "1rx.io", "advertising.com", "adtechus.com", "adtech.de",
    "atwola.com", "mathtag.com", "mediamath.com", "turn.com", "bidr.io",
    "rlcdn.com", "bluekai.com", "exelator.com", "eyeota.net", "crwdcntrl.net",
    "lotame.com", "demdex.net", "everesttech.net", "omtrdc.net", "2o7.net",
    "adobedtm.com", "krxd.net", "agkn.com", "tapad.com", "adsymptotic.com",
    "liadm.com", "liveintent.com", "id5-sync.com", "pippio.com", "rfihub.com",
    "rfihub.net", "w55c.net", "simpli.fi", "stackadapt.com", "adroll.com",
    "perfectaudience.com", "steelhousemedia.com", "adsrvmedia.net", "dotomi.com", "conversantmedia.com",
    "mediaplex.com", "fastclick.net", "valueclick.net", "emetriq.de", "adition.com",
    "adscale.de", "ligatus.com", "plista.com", "districtm.io", "gammaplatform.com",
    "smaato.net", "inmobi.com", "applovin.com", "applvn.com", "unityads.unity3d.com",
    "vungle.com", "chartboost.com", "adcolony.com", "ironsrc.com", "supersonicads.com",
    "mopub.com", "startappservice.com", "mintegral.com", "pangleglobal.com", "fyber.com",
    "inner-active.mobi", "tapjoy.com", "ogury.com", "adnuntius.com", "seedtag.com",
    "connatix.com", "primis.tech", "aniview.com", "vidazoo.com", "minutemedia-prebid.com",
    "ads.yahoo.com", "analytics.yahoo.com", "gemini.yahoo.com", "ads.linkedin.com", "snap.licdn.com",
    "ads-twitter.com", "analytics.twitter.com", "ads-api.twitter.com", "connect.facebook.net", "an.facebook.com",
    "analytics.tiktok.com", "ads.tiktok.com", "ct.pinterest.com", "ads.pinterest.com", "tr.snapchat.com",
    "sc-static.net", "alb.reddit.com", "events.reddit.com", "bat.bing.com", "ads.microsoft.com",
    "c.bing.com", "mc.yandex.ru", "an.yandex.ru", "adfox.ru", "yandexadexchange.net",
    "top-fwz1.mail.ru", "ad.mail.ru", "adriver.ru", "counter.yadro.ru", "popads.net",
    "popcash.net", "propellerads.com", "propellerclick.com", "onclickads.net", "onclicka.com",
    "adsterra.com", "exoclick.com", "exosrv.com", "juicyads.com", "trafficjunky.net",
    "trafficfactory.biz", "hilltopads.net", "clickadu.com", "adcash.com", "admaven.com",
    "ad-maven.com", "popunder.net", "poptm.com", "richpush.co", "pushwoosh.com",
    "pushcrew.com", "pushengage.com", "monetag.com", "galaksion.com", "evadav.com",
    "clickaine.com", "tsyndicate.com", "trafficstars.com", "plugrush.com", "ero-advertising.com",
    "revenuehits.com", "yllix.com", "bidvertiser.com", "infolinks.com", "chitika.com",
    "adbuff.com", "a-ads.com", "coinzilla.io", "adhese.com", "buysellads.com",
    "buysellads.net", "carbonads.net", "carbonads.com", "scorecardresearch.com", "quantserve.com",
    "quantcount.com", "comscore.com", "imrworldwide.com", "chartbeat.com", "chartbeat.net",
    "parsely.com", "hotjar.com", "hotjar.io", "mouseflow.com", "crazyegg.com",
    "fullstory.com", "clarity.ms", "luckyorange.com", "luckyorange.net", "inspectlet.com",
    "smartlook.com", "logrocket.com", "lr-ingest.io", "contentsquare.net", "clicktale.net",
    "sessioncam.com", "decibelinsight.net", "quantummetric.com", "glassboxdigital.io", "mixpanel.com",
    "mxpnl.com", "segment.io", "segment.com", "amplitude.com", "heapanalytics.com",
    "heap.io", "kissmetrics.com", "woopra.com", "statcounter.com", "histats.com",
    "clicky.com", "getclicky.com", "matomo.cloud", "plausible.io", "gosquared.com",
    "mktoresp.com", "marketo.net", "pardot.com", "hs-analytics.net", "hs-banner.com",
    "hsadspixel.net", "omappapi.com", "optimizely.com", "visualwebsiteoptimizer.com", "abtasty.com",
    "kameleoon.eu", "branch.io", "adjust.com", "appsflyer.com", "kochava.com",
    "singular.net", "flurry.com", "braze.com", "appboy.com", "onesignal.com",
    "klaviyo.com", "sail-horizon.com", "bounceexchange.com", "bouncex.net", "newrelic.com",
    "nr-data.net", "bugsnag.com", "sentry-cdn.com", "datadoghq-browser-agent.com", "browser-intake-datadoghq.com",
    "go-mpulse.net", "speedcurve.com", "pingdom.net", "trackjs.com", "tealiumiq.com",
    "tiqcdn.com", "ensighten.com", "permutive.com", "permutive.app", "cxense.com",
    "tinypass.com", "mediavoice.com", "skimresources.com", "skimlinks.com", "viglink.com",
    "awin1.com", "dwin1.com", "shareasale.com", "anrdoezrs.net", "dpbolvw.net",
    "jdoqocy.com", "tkqlhce.com", "kqzyfj.com", "linksynergy.com", "impactradius-event.com",
    "pjtra.com", "pntra.com", "zanox.com", "tradedoubler.com", "addthis.com",
    "sharethis.com", "po.st", "perfops.io", "adkernel.com", "admixer.net",
    "adtelligent.com", "bidmachine.io", "e-planning.net", "nexac.com", "owneriq.net",
    "semasio.net", "weborama.fr", "zemanta.com", "dianomi.com", "marfeel.com",
    "admanmedia.com", "smartclip.net", "videoamp.com", "samplicio.us", "iperceptions.com",
    "bkrtx.com", "acuityplatform.com", "mookie1.com", "adgrx.com", "ipredictive.com",
    "bttrack.com", "outbrainimg.com", "taboolasyndication.com",
    // Seen as not blocked on adblock.turtlecute.org
    "adtago.s3.amazonaws.com", "analyticsengine.s3.amazonaws.com", "analytics.s3.amazonaws.com",
    "advice-ads.s3.amazonaws.com", "analytics.google.com", "click.googleanalytics.com",
    "freshmarketer.com", "claritybt.freshmarketer.com", "fwtracks.freshmarketer.com",
    "stats.wp.com", "app.getsentry.com", "pixel.facebook.com",
    "analytics.pointdrive.linkedin.com", "log.pinterest.com", "trk.pinterest.com",
    "events.redditmedia.com", "ads.youtube.com", "ads-api.tiktok.com",
    "ads-sg.tiktok.com", "analytics-sg.tiktok.com", "business-api.tiktok.com",
    "log.byteoversea.com", "geo.yahoo.com", "udcm.yahoo.com",
    "analytics.query.yahoo.com", "partnerads.ysm.yahoo.com", "log.fc.yahoo.com",
    "adtech.yahooinc.com", "appmetrica.yandex.ru", "adfstat.yandex.ru",
    "metrika.yandex.ru", "adfox.yandex.ru", "iot-eu-logser.realme.com",
    "iot-logser.realme.com", "bdapi-ads.realmemobile.com", "bdapi-in-ads.realmemobile.com",
    "adsfs.oppomobile.com", "adx.ads.oppomobile.com", "ck.ads.oppomobile.com",
    "data.ads.oppomobile.com", "api.ad.xiaomi.com", "data.mistat.xiaomi.com",
    "data.mistat.india.xiaomi.com", "data.mistat.rus.xiaomi.com", "sdkconfig.ad.xiaomi.com",
    "sdkconfig.ad.intl.xiaomi.com", "tracking.rus.miui.com", "metrics.data.hicloud.com",
    "metrics2.data.hicloud.com", "grs.hicloud.com", "logservice.hicloud.com",
    "logservice1.hicloud.com", "logbak.hicloud.com", "iadsdk.apple.com",
    "api-adservices.apple.com", "books-analytics-events.apple.com", "weather-analytics-events.apple.com",
    "notes-analytics-events.apple.com", "metrics.icloud.com", "metrics.mzstatic.com",
    "samsungads.com", "smetrics.samsung.com", "analytics-api.samsunghealthcn.com",
    // Second test list (cookie banners, chat widgets and more)
    "liftoff.io", "htlbid.com", "ironsource.mobi",
    "smartyads.com", "ad.gt", "insightexpressai.com",
    "quantcast.com", "cloudflareinsights.com", "rudderstack.com",
    "snowplowanalytics.com", "fingerprintjs.com", "fpjs.io",
    "siftscience.com", "onetag-sys.com", "bnc.lt",
    "wzrkt.com", "coinimp.com", "monerominer.rocks",
    "cookiebot.com", "zenaps.com", "prf.hn",
    "partnerstack.com", "customer.io", "advertising-api-eu.amazon.com",
    "aan.amazon.com", "fls-na.amazon.com", "udc.yahoo.com",
    "advertising.yahoo.com", "s.youtube.com", "cdn.kargo.com",
    "sync.kargo.com", "tagmanager.google.com", "analytics.adobe.io",
    "app.posthog.com", "eu.posthog.com", "cdn.rudderlabs.com",
    "prod.uidapi.com", "cdn.lr-ingest.com", "r.lr-ingest.com",
    "graph.facebook.com", "tr.facebook.com", "graph.instagram.com",
    "i.instagram.com", "sc-analytics.appspot.com", "ads-api.x.com",
    "analytics.x.com", "ads.x.com", "d.reddit.com",
    "mon.byteoversea.com", "mcs-va.tiktokv.com", "mon.tiktokv.com",
    "analytics.pinterest.com", "widgets.pinterest.com", "pixel.quora.com",
    "qevents.quora.com", "ads.vk.com", "advertising.apple.com",
    "xp.apple.com", "open.oneplus.net", "ads.huawei.com",
    "tracking.miui.com", "ngfts.lge.com", "device-metrics-us.amazon.com",
    "device-metrics-us-2.amazon.com", "ads.roku.com", "firebase-settings.crashlytics.com",
    "cdn.cookielaw.org", "geolocation.onetrust.com", "privacyportal.onetrust.com",
    "consent.trustarc.com", "sdk.privacy-center.org", "cdn.privacy-mgmt.com",
    "app.usercentrics.eu", "cmp.osano.com", "fundingchoicesmessages.google.com",
    "t.pepperjamnetwork.com", "go.redirectingat.com", "cdn.dynamicyield.com",
    "st.dynamicyield.com", "clientstream.launchdarkly.com", "track.hubspot.com",
    "click.mailchimp.com", "widget.intercom.io", "js.driftt.com",
    "dai.google.com", "g.jwpsrv.com", "prd.jwpltx.com",
    "metrics.brightcove.com", "us.i.posthog.com", "o0.ingest.sentry.io",
    "px.srvcs.tumblr.com", "us.info.lgsmartad.com", "browser.events.data.msn.com",
];

/// (domain, path prefix) for trackers that share a domain with real content.
const PATHS: &[(&str, &str)] = &[
    ("facebook.com", "/tr"),
    ("vk.com", "/rtrg"),
    ("youtube.com", "/pagead/"),
    ("youtube.com", "/api/stats/ads"),
    ("google.com", "/pagead/"),
];

fn within(host: &str, domain: &str) -> bool {
    host.strip_suffix(domain).is_some_and(|rest| rest.is_empty() || rest.ends_with('.'))
}

fn domains() -> &'static HashSet<&'static str> {
    static LIST: OnceLock<HashSet<&'static str>> = OnceLock::new();
    LIST.get_or_init(|| DOMAINS.iter().copied().collect())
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
        || path.contains("/widget/ads.")  // ad script tests
        || (host == "adblock.turtlecute.org" && path.ends_with("/pagead.js"))
        || PATHS.iter().any(|(d, p)| within(&host, d)
            && path.strip_prefix(p).is_some_and(|r| r.is_empty() || p.ends_with('/') || r.starts_with('/')))
}

#[no_mangle]
pub extern "C" fn should_block(url: *const c_char) -> i32 {
    blocked(&unsafe { CStr::from_ptr(url) }.to_string_lossy()) as i32
}

/// The address without click trackers (fbclid, gclid, utm_…), or None if it has none.
fn without_trackers(url: &str) -> Option<String> {
    const TRACKERS: &[&str] = &["fbclid", "gclid", "dclid", "gbraid", "wbraid", "msclkid", "yclid",
        "mc_eid", "igshid", "twclid", "ttclid", "_hsenc", "_hsmi"];
    if !url.starts_with("http") { return None; }
    let (rest, fragment) = url.split_at(url.find('#').unwrap_or(url.len()));
    let (base, query) = rest.split_once('?')?;
    let kept: Vec<&str> = query.split('&').filter(|pair| {
        let name = pair.split('=').next().unwrap_or("");
        !name.starts_with("utm_") && !TRACKERS.contains(&name)
    }).collect();
    if kept.len() == query.split('&').count() { return None; }
    let mark = if kept.is_empty() { "" } else { "?" };
    Some(format!("{base}{mark}{}{fragment}", kept.join("&")))
}

/// Undoes one round of percent-encoding.
fn decode(text: &str) -> String {
    let bytes = text.as_bytes();
    let (mut out, mut i) = (Vec::new(), 0);
    while i < bytes.len() {
        let hex = (bytes[i] == b'%').then(|| text.get(i + 1..i + 3)).flatten().and_then(|h| u8::from_str_radix(h, 16).ok());
        match hex {
            Some(byte) => { out.push(byte); i += 3; }
            None => { out.push(bytes[i]); i += 1; }
        }
    }
    String::from_utf8_lossy(&out).into_owned()
}

/// Google's "unusual traffic" page prints your IP address; run that search on DuckDuckGo instead.
fn skip_google_check(url: &str) -> Option<String> {
    let rest = url.strip_prefix("https://www.google.")?;
    if !rest.split_once('/')?.1.starts_with("sorry/") { return None; }
    let next = rest.split_once("continue=")?.1.split('&').next()?;
    let next = decode(next);  // Google may encode some or all of it
    let query = next.split_once('?')?.1.split('&').find_map(|pair| pair.strip_prefix("q="))?;
    Some(format!("https://duckduckgo.com/?q={query}"))
}

/// Cleaned address, or an empty string when nothing changed. Valid until the next call.
#[no_mangle]
pub extern "C" fn clean_url(url: *const c_char) -> *const c_char {
    thread_local!(static OUT: std::cell::RefCell<std::ffi::CString> = Default::default());
    let url = unsafe { CStr::from_ptr(url) }.to_string_lossy();
    let clean = skip_google_check(&url).or_else(|| without_trackers(&url)).unwrap_or_default();
    OUT.with(|o| { *o.borrow_mut() = std::ffi::CString::new(clean).unwrap_or_default(); o.borrow().as_ptr() })
}
