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

    let runner_name = if cfg!(windows) { "bsx-lua-run.exe" } else { "bsx-lua-run" };
    let mut found_runner = false;
    for rel in [
        format!("build/bsx/lua/Release/{runner_name}"),
        format!("build/bsx/lua/Debug/{runner_name}"),
        format!("bsx/bin/{runner_name}"),
    ] {
        let cand = repo.join(&rel);
        println!("cargo:rerun-if-changed={}", cand.display());
        if cand.is_file() {
            let dst_dir = res_root.join("bsx/bin");
            let _ = std::fs::create_dir_all(&dst_dir);
            let _ = std::fs::copy(&cand, dst_dir.join(runner_name));
            found_runner = true;
            break;
        }
    }
    if !found_runner {
        println!(
            "cargo:warning={runner_name} was not found; Offline Test in CDAL Studio will require choosing a CDAL SDK folder or building bsx_lua_run"
        );
        if std::env::var("CDAL_REQUIRE_LUA_RUNNER").ok().as_deref() == Some("1") {
            panic!("CDAL_REQUIRE_LUA_RUNNER=1 is set and {runner_name} was not found");
        }
    }

    // Companion and the game must come from the same overlay build.
    println!("cargo:rerun-if-env-changed=CDAL_REQUIRE_OVERLAY_SNAP");
    let snap = "bsx-overlay-snap.exe";
    let paths = [
        repo.join("build/bsx/overlay/Release").join(snap),
        repo.join("build/bsx/overlay/Debug").join(snap),
        repo.join("bsx/bin").join(snap),
    ];
    for path in &paths {
        println!("cargo:rerun-if-changed={}", path.display());
    }
    let dest = res_root.join("bsx/bin").join(snap);
    if let Some(path) = paths.iter().find(|p| p.is_file()) {
        std::fs::create_dir_all(dest.parent().unwrap()).expect("prepare preview renderer directory");
        std::fs::copy(path, &dest).expect("bundle BSX preview renderer");
        let notice = path.with_file_name("bsx-overlay-snap-LICENSE.txt");
        println!("cargo:rerun-if-changed={}", notice.display());
        if notice.is_file() {
            std::fs::copy(&notice, dest.with_file_name("bsx-overlay-snap-LICENSE.txt"))
                .expect("bundle ImGui notice for BSX preview renderer");
        } else if std::env::var("CDAL_REQUIRE_OVERLAY_SNAP").as_deref() == Ok("1") {
            panic!("Rebuild bsx_overlay_snap to package its ImGui notice");
        }
    } else {
        if dest.exists() {
            std::fs::remove_file(dest).expect("remove stale generated preview renderer");
        }
        if std::env::var("CDAL_REQUIRE_OVERLAY_SNAP").as_deref() == Ok("1") {
            panic!("Build bsx_overlay_snap before packaging Companion");
        }
        println!("cargo:warning=Native UI Designer preview requires bsx_overlay_snap or an SDK with it");
    }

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
