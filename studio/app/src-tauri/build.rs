use std::path::{Path, PathBuf};

fn copy_dir_filtered_inner(src: &Path, dst: &Path, inside_data: bool) {
    let Ok(entries) = std::fs::read_dir(src) else {
        return;
    };
    let _ = std::fs::create_dir_all(dst);
    for entry in entries.flatten() {
        let p = entry.path();
        let name = entry.file_name();
        let n = name.to_string_lossy();
        if n == ".git" || n.ends_with(".tmp") || n.ends_with(".zip") {
            continue;
        }
        if p.is_dir() {
            if n.eq_ignore_ascii_case("data") {
                copy_dir_filtered_inner(&p, &dst.join(&name), true);
                continue;
            }
            if inside_data
                && !n.eq_ignore_ascii_case("catalogs")
                && !n.eq_ignore_ascii_case("presets")
            {
                continue;
            }
            copy_dir_filtered_inner(&p, &dst.join(&name), false);
        } else if p.is_file() && !inside_data {
            let target = dst.join(&name);
            let needs_copy = match (std::fs::metadata(&p), std::fs::metadata(&target)) {
                (Ok(sm), Ok(tm)) => {
                    sm.len() != tm.len()
                        || sm.modified().ok() > tm.modified().ok()
                }
                _ => true,
            };
            if needs_copy {
                let _ = std::fs::copy(&p, &target);
            }
        }
    }
}

fn copy_dir_filtered(src: &Path, dst: &Path) {
    copy_dir_filtered_inner(src, dst, false);
}

// A release must use both helpers from its own Release build. A local
// developer build may also use Debug or an SDK. Never reuse a previous copy.
fn bundle_tool(repo: &Path, bins: &Path, project: &str, name: &str, flag: &str, notice: Option<&str>) {
    println!("cargo:rerun-if-env-changed={flag}");
    let required = std::env::var(flag).as_deref() == Ok("1");
    let build = repo.join("build/bsx").join(project);
    let mut dirs = vec![build.join("Release")];
    if !required {
        dirs.extend([build.join("Debug"), repo.join("bsx/bin")]);
    }
    for dir in &dirs {
        println!("cargo:rerun-if-changed={}", dir.join(name).display());
    }
    let source = dirs.iter().find(|dir| dir.join(name).is_file());
    for file in std::iter::once(name).chain(notice) {
        let dest = bins.join(file);
        if let Some(path) = source.map(|dir| dir.join(file)) {
            println!("cargo:rerun-if-changed={}", path.display());
            if path.is_file() {
                std::fs::copy(&path, &dest).unwrap_or_else(|e| panic!("cannot bundle {file}: {e}"));
                continue;
            }
        }
        if dest.exists() {
            std::fs::remove_file(&dest).expect("remove obsolete Designer resource");
        }
        if required {
            panic!("{flag}=1 requires {} in build/bsx/{project}/Release", file);
        }
        println!("cargo:warning=Missing optional Designer resource {file}");
    }
}

fn main() {
    let manifest = PathBuf::from(std::env::var("CARGO_MANIFEST_DIR").unwrap());
    let repo = manifest.join("../../..");
    let res_root = manifest.join("resources");
    let _ = std::fs::create_dir_all(res_root.join("bsx/lua/types"));

    let types_src = repo.join("bsx/lua/types/bsx.lua");
    println!("cargo:rerun-if-changed={}", types_src.display());
    if types_src.is_file() {
        let _ = std::fs::copy(&types_src, res_root.join("bsx/lua/types/bsx.lua"));
    }

    let examples_src = repo.join("bsx/lua/examples");
    let examples_dst = res_root.join("bsx/lua/examples");
    println!("cargo:rerun-if-changed={}", examples_src.display());
    if examples_src.is_dir() {
        if examples_dst.exists() {
            let _ = std::fs::remove_dir_all(&examples_dst);
        }
        copy_dir_filtered(&examples_src, &examples_dst);
    }

    let cookbook_src = repo.join("bsx/lua/cookbook");
    let cookbook_dst = res_root.join("bsx/lua/cookbook");
    println!("cargo:rerun-if-changed={}", cookbook_src.display());
    if cookbook_src.is_dir() {
        if cookbook_dst.exists() {
            let _ = std::fs::remove_dir_all(&cookbook_dst);
        }
        copy_dir_filtered(&cookbook_src, &cookbook_dst);
    }

    let bins = res_root.join("bsx/bin");
    std::fs::create_dir_all(&bins).expect("prepare Designer tools directory");
    let runner = if cfg!(windows) { "bsx-lua-run.exe" } else { "bsx-lua-run" };
    bundle_tool(&repo, &bins, "lua", runner, "CDAL_REQUIRE_LUA_RUNNER", None);
    bundle_tool(
        &repo,
        &bins,
        "overlay",
        "bsx-overlay-snap.exe",
        "CDAL_REQUIRE_OVERLAY_SNAP",
        Some("bsx-overlay-snap-LICENSE.txt"),
    );

    // The stdio server is built first for release installers. Keep local app-only builds possible.
    println!("cargo:rerun-if-env-changed=CDAL_DESIGNER_CLI");
    let cli = res_root.join("bsx/bin/cdal-studio.exe");
    if let Some(src) = std::env::var_os("CDAL_DESIGNER_CLI") {
        let path = PathBuf::from(src);
        println!("cargo:rerun-if-changed={}", path.display());
        std::fs::create_dir_all(cli.parent().unwrap()).expect("prepare Designer MCP directory");
        std::fs::copy(path, &cli).expect("bundle Designer MCP server");
    } else if cli.is_file() {
        std::fs::remove_file(cli).expect("remove stale generated MCP server");
    }

    let license_src = repo.join("LICENSE");
    println!("cargo:rerun-if-changed={}", license_src.display());
    if license_src.is_file() {
        let _ = std::fs::copy(&license_src, res_root.join("LICENSE"));
    }
    let notices_src = repo.join("THIRD_PARTY_NOTICES.md");
    println!("cargo:rerun-if-changed={}", notices_src.display());
    if notices_src.is_file() {
        let _ = std::fs::copy(&notices_src, res_root.join("THIRD_PARTY_NOTICES.md"));
    }

    // The window, taskbar and installer icons are compiled into the exe; rebuild it when only they change.
    println!("cargo:rerun-if-changed=icons");
    println!("cargo:rerun-if-changed=tauri.conf.json");
    tauri_build::build()
}
