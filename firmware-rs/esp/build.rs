use std::path::Path;
use std::{env, fs};

/// The Xtensa kernels of the C++ firmware (src/*.S), for `global_asm!` in
/// src/hwsha.rs: what the C preprocessor did for them, done here (they only
/// use `#include "sdkconfig.h"`, one `#if` around the whole file, which
/// src/hwsha.rs replaces with `#[cfg]`, and plain numeric `#define`s).
fn kernels() {
    let src = Path::new(&env::var("CARGO_MANIFEST_DIR").unwrap()).join("../../src");
    let out = Path::new(&env::var("OUT_DIR").unwrap()).to_path_buf();
    for name in ["hw_sha_classic", "hw_sha_fill", "sw_sha_prefilter"] {
        let path = src.join(format!("{name}.S"));
        println!("cargo::rerun-if-changed={}", path.display());
        let text = fs::read_to_string(&path).unwrap_or_else(|e| panic!("{}: {e}", path.display()));
        let mut defines: Vec<(String, String)> = Vec::new();
        let mut asm = String::with_capacity(text.len());
        for line in text.lines() {
            let directive = line.trim_start();
            if let Some(rest) = directive.strip_prefix("#define") {
                let mut parts = rest.split_whitespace();
                let (Some(key), Some(value), None) = (parts.next(), parts.next(), parts.next()) else {
                    panic!("{name}.S: unsupported #define: {line}");
                };
                defines.push((key.into(), value.into()));
                asm.push('\n');
                continue;
            }
            if directive.starts_with('#') {
                // #include, #if, #endif: the file's guard, now a #[cfg].
                asm.push('\n');
                continue;
            }
            asm.push_str(&substitute(line, &defines));
            asm.push('\n');
        }
        fs::write(out.join(format!("{name}.s")), asm).unwrap();
    }
}

/// `line` with every identifier that is a `#define` replaced by its value.
fn substitute(line: &str, defines: &[(String, String)]) -> String {
    if defines.is_empty() {
        return line.into();
    }
    let mut out = String::with_capacity(line.len());
    let mut word = String::new();
    let ident = |c: char| c.is_ascii_alphanumeric() || c == '_';
    let flush = |word: &mut String, out: &mut String| {
        match defines.iter().find(|(k, _)| k == word) {
            Some((_, v)) => out.push_str(v),
            None => out.push_str(word),
        }
        word.clear();
    };
    for c in line.chars() {
        if ident(c) {
            word.push(c);
        } else {
            flush(&mut word, &mut out);
            out.push(c);
        }
    }
    flush(&mut word, &mut out);
    out
}

/// The build day as C's __DATE__ ("Nov  9 2026"): the oldest time the
/// pool's job time may set the clock to (esp/src/main.rs).
fn build_date() {
    let secs = env::var("SOURCE_DATE_EPOCH").ok().and_then(|s| s.parse::<i64>().ok()).unwrap_or_else(|| {
        std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map(|d| d.as_secs() as i64).unwrap_or(0)
    });
    // Howard Hinnant's civil_from_days.
    let z = secs.div_euclid(86400) + 719468;
    let era = z.div_euclid(146097);
    let doe = z - era * 146097;
    let yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let day = doy - (153 * mp + 2) / 5 + 1;
    let month = if mp < 10 { mp + 3 } else { mp - 9 };
    let year = yoe + era * 400 + if month <= 2 { 1 } else { 0 };
    const MONTHS: [&str; 12] = ["Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"];
    println!("cargo:rustc-env=BDL_BUILD_DATE={} {day:>2} {year}", MONTHS[(month - 1) as usize]);
}

fn compat_env() -> String {
    println!("cargo:rerun-if-env-changed=BDL_COMPAT_ENV");
    if let Ok(value) = env::var("BDL_COMPAT_ENV") {
        if value.is_empty() || !value.bytes().all(|b| b.is_ascii_lowercase() || b.is_ascii_digit() || b == b'-') {
            panic!("BDL_COMPAT_ENV must be a lowercase board environment name");
        }
        return value;
    }
    let feature = |name: &str| env::var_os(format!("CARGO_FEATURE_{name}")).is_some();
    if feature("GAMMA601") {
        "bitaxe-gamma-601".into()
    } else if feature("NERDNOS") {
        "nerdnos".into()
    } else if feature("M5STICKC_PLUS2") {
        "m5stickc-plus2".into()
    } else if feature("M5STACK") {
        if env::var("TARGET").is_ok_and(|target| target.contains("esp32s3")) {
            "m5stack-s3".into()
        } else {
            "m5stack-esp32".into()
        }
    } else if feature("LILYGO_T_DISPLAY_S3") {
        "lilygo-t-display-s3".into()
    } else if feature("LILYGO_T_DISPLAY") {
        "lilygo-t-display".into()
    } else if feature("CYD") {
        "esp32-2432s028r".into()
    } else {
        let target = env::var("TARGET").unwrap_or_default();
        let mcu = env::var("MCU").unwrap_or_default();
        if target.contains("esp32s3") || mcu == "esp32s3" {
            "esp32s3-headless".into()
        } else if target.contains("esp32s2") || mcu == "esp32s2" {
            "esp32s2-headless".into()
        } else if target.contains("esp32c3") || mcu == "esp32c3" {
            "esp32c3-headless".into()
        } else {
            "esp32-headless".into()
        }
    }
}

fn main() {
    build_date();
    println!("cargo:rustc-env=BDL_COMPAT_ENV={}", compat_env());
    // The chip cfgs esp-idf-sys passes on (esp32, esp32s3...).
    println!("cargo::rustc-check-cfg=cfg(esp32, esp32s2, esp32s3, esp32c3)");
    kernels();
    embuild::espidf::sysenv::output();
}
