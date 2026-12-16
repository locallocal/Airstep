use std::{env, path::PathBuf, process::Command};

fn main() {
    if env::var("CARGO_CFG_TARGET_OS").unwrap() != "macos" { return; }
    let out = PathBuf::from(env::var_os("OUT_DIR").unwrap());
    let object = out.join("panel.o");
    let arch = match env::var("CARGO_CFG_TARGET_ARCH").unwrap().as_str() {
        "aarch64" => "arm64",
        "x86_64" => "x86_64",
        _ => panic!("unsupported architecture"),
    };
    let mut clang = Command::new("clang");
    if env::var_os("CARGO_FEATURE_NATIVE_TEST").is_some() {
        clang.arg("-DAIR_E2E_TEST");
        println!("cargo:rerun-if-changed=tests/native.inc");
    }
    assert!(clang
        .args(["-arch", arch, "-mmacosx-version-min=12.0", "-fobjc-arc", "-fmodules",
               "-Wall", "-Wextra", "-c", "src/panel.m", "-o"])
        .arg(&object).status().unwrap().success());
    assert!(Command::new("ar").arg("rcs").arg(out.join("libpanel.a"))
            .arg(&object).status().unwrap().success());
    println!("cargo:rerun-if-changed=src/panel.m");
    println!("cargo:rustc-link-search=native={}", out.display());
    println!("cargo:rustc-link-lib=static=panel");
    println!("cargo:rustc-link-lib=framework=AppKit");
    println!("cargo:rustc-link-lib=framework=Foundation");
    println!("cargo:rustc-link-lib=objc");
}
