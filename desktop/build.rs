mod icons;
use std::{env, path::PathBuf, process::Command};

fn main() {
    let out = PathBuf::from(env::var_os("OUT_DIR").unwrap());

    let system = env::var("CARGO_CFG_TARGET_OS").unwrap();
    if system == "windows" && env::var("CARGO_CFG_TARGET_ENV").unwrap() == "msvc" {
        println!("cargo:rerun-if-changed=icons.rs");
        println!("cargo:rerun-if-changed=assets/Airstep.ico");
        let res = out.join("app.res");
        std::fs::write(&res, icons::resources()).unwrap();
        println!("cargo:rustc-link-arg={}", res.display());
    }
    if system != "macos" { return; }
    let arch = match env::var("CARGO_CFG_TARGET_ARCH").unwrap().as_str() {
        "aarch64" => "arm64",
        "x86_64" => "x86_64",
        _ => panic!("unsupported architecture"),
    };
    let mut archive = Command::new("ar");
    archive.arg("rcs").arg(out.join("libpanel.a"));
    for module in ["panel", "vision", "realtime", "live_peer", "keychain"] {
        let object = out.join(format!("{module}.o"));
        let source = format!("src/{module}.m");
        println!("cargo:rerun-if-changed={source}");
        let mut clang = Command::new("clang");
        if env::var_os("CARGO_FEATURE_NATIVE_TEST").is_some() {
            clang.arg("-DAIR_E2E_TEST");
            println!("cargo:rerun-if-changed=tests/native.inc");
            println!("cargo:rerun-if-changed=tests/latency.inc");
        }
        assert!(clang
            .args(["-arch", arch, "-mmacosx-version-min=12.0", "-fobjc-arc", "-fmodules",
                   "-Wall", "-Wextra", "-c", &source, "-o"])
            .arg(&object).status().unwrap().success());
        archive.arg(object);
    }
    assert!(archive.status().unwrap().success());
    println!("cargo:rerun-if-changed=src/settings.h");
    println!("cargo:rerun-if-changed=src/instruments.h");
    println!("cargo:rerun-if-changed=src/airbar.h");
    println!("cargo:rerun-if-changed=src/media.h");
    println!("cargo:rerun-if-changed=src/stream.h");
    println!("cargo:rerun-if-changed=src/feedback.h");
    println!("cargo:rerun-if-changed=src/voice.h");
    println!("cargo:rerun-if-changed=src/open.h");
    println!("cargo:rerun-if-changed=src/drive.h");
    println!("cargo:rerun-if-changed=src/input.h");
    println!("cargo:rerun-if-changed=src/trash.h");
    println!("cargo:rerun-if-changed=src/computer.h");
    println!("cargo:rerun-if-changed=src/target.h");
    println!("cargo:rerun-if-changed=src/screen.h");
    println!("cargo:rerun-if-changed=src/spaces.h");
    println!("cargo:rerun-if-changed=src/frames.h");
    println!("cargo:rerun-if-changed=src/companion.h");
    println!("cargo:rustc-link-arg=-Wl,-weak_framework,ScreenCaptureKit");
    for framework in ["WebKit", "VideoToolbox", "CoreMedia", "CoreVideo", "QuartzCore", "Carbon", "ApplicationServices", "AVFoundation", "AVFAudio", "Speech", "Vision", "Security"] {
        println!("cargo:rustc-link-lib=framework={framework}");
    }
    println!("cargo:rustc-link-lib=framework=ImageIO");
    println!("cargo:rustc-link-lib=framework=CoreGraphics");
    println!("cargo:rustc-link-search=native={}", out.display());
    println!("cargo:rustc-link-lib=static=panel");
    println!("cargo:rustc-link-lib=framework=AppKit");
    println!("cargo:rustc-link-lib=framework=Foundation");
    println!("cargo:rustc-link-lib=objc");
}
