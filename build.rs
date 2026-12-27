use std::{env, path::PathBuf};

fn main() {
    let root = PathBuf::from(env::var("CARGO_MANIFEST_DIR").unwrap());
    let sdk = root.join("webview2/build/native");
    cc::Build::new()
        .cpp(true)
        .file("src/host.cpp")
        .include(sdk.join("include"))
        .flag("/std:c++17")
        .flag("/utf-8") // keeps non-ASCII text in the C++ files intact
        .flag("/EHsc")
        .compile("host");
    println!("cargo:rustc-link-search=native={}", sdk.join("x64").display());
    println!("cargo:rustc-link-lib=static=WebView2LoaderStatic");
    for lib in ["user32", "ole32", "shell32", "advapi32", "version", "shlwapi", "gdi32", "uuid"] {
        println!("cargo:rustc-link-lib={lib}");
    }
    println!("cargo:rerun-if-changed=src/host.cpp");
    embed_resource::compile("leafline.rc", embed_resource::NONE).manifest_optional().unwrap();
    println!("cargo:rerun-if-changed=leafline.ico");
}
