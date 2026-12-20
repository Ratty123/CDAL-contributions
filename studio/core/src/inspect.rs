//! A built mod (.asi or .dll) without its source. Studio can't port a binary, but it can say what the
//! mod uses: the byte patterns it keeps as text (many mods do) and the CDAL IDs they match, whether it
//! already loads cdal.dll, which hook library it carries, and where its source might be. Read-only.

use crate::i18n::tr;
use std::path::Path;

use regex::Regex;
use serde::Serialize;

use crate::catalog::Catalog;
use crate::{pe, scan, Error, Result};

/// Bigger than any mod; the game itself is far bigger, and it isn't a mod.
const MAX_SIZE: u64 = 64 << 20;
const MIN_STRING: usize = 6;

#[derive(Debug, Clone, Serialize)]
pub struct Inspection {
    pub file: String,
    pub size: u64,
    pub version: Option<String>,
    pub x64: bool,
    /// The DLLs it imports (cdal.dll means it already uses CDAL).
    pub imports: Vec<String>,
    pub uses_cdal: bool,
    /// Hook libraries it carries inside (MinHook, SafetyHook...), from the text they leave behind.
    pub hook_libraries: Vec<String>,
    /// It names CrimsonDesert.exe, so it probably checks the process it was loaded into.
    pub process_check: bool,
    /// Patterns and hook messages found in its text, matched against the catalog like a source scan.
    pub scan: scan::Report,
    /// GitHub, GitLab or Nexus Mods links in its text: often where the source is.
    pub links: Vec<String>,
    /// The name of its debug-symbols file (just the name, never the author's folder).
    pub pdb: Option<String>,
    /// Patterns whose CDAL IDs have no address on the newest game build: the mod's own search
    /// probably fails there too, so those features are likely broken on the current game.
    pub stale_patterns: usize,
    /// One sentence: what this means for porting.
    pub verdict: String,
    pub next_steps: Vec<String>,
}

/// Printable runs of at least MIN_STRING characters, ASCII and UTF-16LE, one per line.
pub fn strings(b: &[u8]) -> Vec<String> {
    let printable = |c: u8| c == b'\t' || (0x20..0x7F).contains(&c);
    let mut out = Vec::new();
    let mut cur = Vec::new();
    for &c in b {
        if printable(c) {
            cur.push(c);
        } else {
            if cur.len() >= MIN_STRING {
                out.push(String::from_utf8_lossy(&cur).into_owned());
            }
            cur.clear();
        }
    }
    if cur.len() >= MIN_STRING {
        out.push(String::from_utf8_lossy(&cur).into_owned());
    }
    // UTF-16LE (wide strings such as L"CrimsonDesert.exe"), at both byte alignments.
    for start in 0..2 {
        let mut cur = String::new();
        let mut i = start;
        while i + 1 < b.len() {
            let (lo, hi) = (b[i], b[i + 1]);
            if hi == 0 && printable(lo) {
                cur.push(lo as char);
            } else {
                if cur.len() >= MIN_STRING {
                    out.push(std::mem::take(&mut cur));
                }
                cur.clear();
            }
            i += 2;
        }
        if cur.len() >= MIN_STRING {
            out.push(cur);
        }
    }
    out
}

/// Hex digest lengths (MD5, SHA-1, SHA-256, SHA-512): hex of these lengths without a wildcard is a hash, not code.
const HASH_LENGTHS: [usize; 4] = [32, 40, 64, 128];
/// Bytes around a mask string where its byte array is looked for.
const MASK_REACH: usize = 1024;

/// At least 6 tokens and 4 fixed bytes of at least 4 different values: code, not padding or a counter.
fn plausible(tokens: &[Option<u8>]) -> bool {
    let fixed: Vec<u8> = tokens.iter().flatten().copied().collect();
    let distinct: std::collections::HashSet<u8> = fixed.iter().copied().collect();
    tokens.len() >= 6 && fixed.len() >= 4 && distinct.len() >= 4
}

/// Bytes that open or fill most x64 instructions (REX prefixes, mov, lea, call, jmp, jcc, ret, int3 ...).
const X64: [u8; 20] = [
    0x48, 0x4C, 0x49, 0x4D, 0x8B, 0x89, 0xE8, 0xE9, 0xFF, 0x0F, 0x83, 0xC3, 0xCC, 0x8D, 0x85, 0x74, 0x75, 0xEB, 0x33, 0xC7,
];
/// Tokens a no-space hex string without a wildcard needs (shorter ones are mostly ids and keys).
const NOSPACE_MIN: usize = 10;

/// Hex with no spaces is often something else (an id, a key, a colour table). It counts as code when it has a
/// wildcard, or has 10+ tokens of which a quarter are common x64 opcode bytes; never with a run of 7+ equal bytes.
fn code_like(tokens: &[Option<u8>]) -> bool {
    let (mut run, mut best) = (0usize, 0usize);
    for (k, t) in tokens.iter().enumerate() {
        run = if k > 0 && *t == tokens[k - 1] { run + 1 } else { 1 };
        best = best.max(run);
    }
    if best > 6 {
        return false;
    }
    if tokens.iter().any(|t| t.is_none()) {
        return true;
    }
    tokens.len() >= NOSPACE_MIN && tokens.iter().flatten().filter(|b| X64.contains(b)).count() * 4 >= tokens.len()
}

fn spaced(tokens: &[Option<u8>]) -> String {
    tokens.iter().map(|t| t.map_or("??".to_string(), |b| format!("{b:02X}"))).collect::<Vec<_>>().join(" ")
}

/// A raw byte array followed by a mask of numbers instead of a string: 0xFF or 0x01 for a fixed byte, 0 for a
/// wildcard. Both start on an 8-byte boundary, so the mask begins right after the array's length rounded up to 8.
fn numeric_masks(b: &[u8]) -> Vec<Vec<Option<u8>>> {
    let mut out = Vec::new();
    for s in (0..b.len()).step_by(8) {
        let v = b[s];
        if (v != 0xFF && v != 1) || s + 8 > b.len() || b[s..s + 8].iter().any(|&c| c != 0 && c != v) {
            continue;
        }
        let before = &b[s.saturating_sub(8)..s];
        if before.iter().any(|&c| c != 0) && before.iter().all(|&c| c == 0 || c == v) {
            continue; // the middle of a longer mask
        }
        let end = b[s..].iter().take(256).take_while(|&&c| c == 0 || c == v).count();
        let mask = &b[s..s + end];
        let n = mask.iter().rposition(|&c| c != 0).map_or(0, |k| k + 1);
        let mask = &mask[..n];
        let wild = mask.iter().filter(|&&c| c == 0).count();
        if n < 8 || wild == 0 || wild > n / 2 || s < n.div_ceil(8) * 8 {
            continue;
        }
        let at = s - n.div_ceil(8) * 8;
        let tokens: Vec<Option<u8>> = (0..n).map(|k| if mask[k] != 0 { Some(b[at + k]) } else { None }).collect();
        let fixed: Vec<u8> = tokens.iter().flatten().copied().collect();
        let distinct: std::collections::HashSet<u8> = fixed.iter().copied().collect();
        if fixed.len() >= 8 && distinct.len() >= 6 && fixed.iter().filter(|c| X64.contains(c)).count() * 4 >= fixed.len() {
            out.push(tokens);
        }
    }
    out
}

/// Byte patterns a mod keeps in other forms than spaced text, spaced, in this order: hex with no spaces
/// ("488B05????????"), backslash-x escapes written as text, and a raw byte array next to a mask string
/// ("xxx????xx", FindPattern style) or a mask of numbers. Same rules as find_patterns in python/cdal_tools/request.py.
pub fn binary_patterns(b: &[u8]) -> Vec<String> {
    type Res = (regex::bytes::Regex, regex::bytes::Regex, regex::bytes::Regex);
    static R: std::sync::OnceLock<Res> = std::sync::OnceLock::new();
    let (nospace, escaped, mask) = R.get_or_init(|| {
        (
            regex::bytes::Regex::new(r"(?:[0-9A-Fa-f]{2}|\?\?){6,}").unwrap(),
            regex::bytes::Regex::new(r"(?:\\x[0-9A-Fa-f]{2}){6,}").unwrap(),
            regex::bytes::Regex::new(r"[x?]{6,}").unwrap(),
        )
    });
    let hexval = |c: &[u8]| std::str::from_utf8(c).ok().and_then(|s| u8::from_str_radix(s, 16).ok());
    let mut found: Vec<Vec<Option<u8>>> = Vec::new();
    // No spaces: not inside a longer word, an even length, not the hex alphabet, not a hash's length unless it
    // has a wildcard.
    let word = |c: u8| c.is_ascii_alphanumeric() || c == b'?';
    for m in nospace.find_iter(b) {
        let (s, e) = (m.start(), m.end());
        if (s > 0 && word(b[s - 1])) || (e < b.len() && word(b[e])) {
            continue;
        }
        let t = m.as_bytes();
        let wild = t.windows(2).any(|w| w == b"??");
        if t.len() % 2 == 1 || t.to_ascii_lowercase().starts_with(b"0123456789abcdef")
            || (!wild && HASH_LENGTHS.contains(&t.len()))
        {
            continue;
        }
        let tokens: Vec<Option<u8>> = t.chunks(2).map(|c| if c == b"??" { None } else { hexval(c) }).collect();
        if code_like(&tokens) {
            found.push(tokens);
        }
    }
    for m in escaped.find_iter(b) {
        found.push(m.as_bytes().chunks(4).map(|c| hexval(&c[2..4])).collect());
    }
    // A mask of x and ? (both), not inside a word; its byte array is the nearest string literal of the same
    // length (a NUL before and after it) whose mask-x bytes are mostly not zero and that isn't printable text.
    let letter = |c: u8| c.is_ascii_alphabetic() || c == b'?';
    for m in mask.find_iter(b) {
        let (at, n, mk) = (m.start(), m.end() - m.start(), m.as_bytes());
        if (at > 0 && letter(b[at - 1])) || (m.end() < b.len() && letter(b[m.end()]))
            || !mk.contains(&b'x') || !mk.contains(&b'?')
        {
            continue;
        }
        let mut best: Option<usize> = None;
        let lo = at.saturating_sub(MASK_REACH).max(1);
        let hi = (at + MASK_REACH).min(b.len().saturating_sub(n + 1));
        for p in lo..hi {
            if p == at || b[p - 1] != 0 || b[p + n] != 0 || b[p] == 0 {
                continue;
            }
            let win = &b[p..p + n];
            if win.iter().all(|&c| (0x20..0x7f).contains(&c)) {
                continue;
            }
            let fixed: Vec<u8> = (0..n).filter(|&k| mk[k] == b'x').map(|k| win[k]).collect();
            if fixed.iter().filter(|&&c| c != 0).count() * 2 < fixed.len() {
                continue;
            }
            if best.map_or(true, |q| p.abs_diff(at) < q.abs_diff(at)) {
                best = Some(p);
            }
        }
        if let Some(p) = best {
            found.push((0..n).map(|k| if mk[k] == b'x' { Some(b[p + k]) } else { None }).collect());
        }
    }
    found.extend(numeric_masks(b));
    let mut out: Vec<String> = Vec::new();
    for t in found.iter().filter(|t| plausible(t)) {
        let s = spaced(t);
        if !out.contains(&s) {
            out.push(s);
        }
    }
    out
}

fn regexes() -> &'static (Regex, Regex) {
    static R: std::sync::OnceLock<(Regex, Regex)> = std::sync::OnceLock::new();
    R.get_or_init(|| {
        (
            Regex::new(r#"(?i)https?://(?:www\.)?(?:github\.com|gitlab\.com|codeberg\.org|nexusmods\.com)/[^\s"'<>()]+"#)
                .unwrap(),
            Regex::new(r"(?i)([^\\/:*?<>|]+\.pdb)$").unwrap(),
        )
    })
}

/// Reads a built mod and says what it uses.
pub fn inspect(cat: &Catalog, path: &Path) -> Result<Inspection> {
    let meta = std::fs::metadata(path).map_err(|e| Error::new(format!("{}: {e}", path.display())))?;
    if !meta.is_file() {
        return Err(Error::new(format!("{} isn't a file", path.display())));
    }
    if meta.len() > MAX_SIZE {
        return Err(Error::new(format!(
            "{} is {} MB, bigger than any mod. Choose the mod's .asi or .dll.",
            path.display(),
            meta.len() >> 20
        )));
    }
    let b = std::fs::read(path)?;
    let file = path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
    if file.eq_ignore_ascii_case(crate::doctor::EXE) {
        return Err(Error::new("That's the game itself. Choose a mod's .asi or .dll."));
    }
    let imports = pe::imports_bytes(&b).map_err(|e| {
        Error::new(format!(
            "{file} isn't a Windows DLL ({e}). Choose the mod's .asi or .dll, or the folder with its source."
        ))
    })?;
    let uses_cdal = imports.iter().any(|i| i.eq_ignore_ascii_case("cdal.dll"));
    let strs = strings(&b);
    let lower: Vec<String> = strs.iter().map(|s| s.to_lowercase()).collect();
    let has = |needle: &str| lower.iter().any(|s| s.contains(needle));

    let mut hook_libraries = Vec::new();
    for (name, needles) in [
        ("MinHook", &["mh_error_", "minhook", "mh_createhook"][..]),
        ("SafetyHook", &["safetyhook"][..]),
        ("Microsoft Detours", &["detourattach", "detours"][..]),
        ("PolyHook", &["polyhook"][..]),
        ("kiero (DirectX hooks)", &["kiero"][..]),
    ] {
        if needles.iter().any(|n| has(n)) || imports.iter().any(|i| i.to_lowercase().contains(&name.to_lowercase())) {
            hook_libraries.push(name.to_string());
        }
    }
    let process_check = has("crimsondesert.exe");

    // Every string on its own line, quoted and terminated with `;` so scan_plain does not join adjacent
    // extracted strings as C/C++ multiline string literals; then the patterns kept in other forms (no-space
    // hex, backslash-x escapes as text, byte array + mask string).
    let mut text: String = strs.iter().map(|s| format!("\"{}\";\n", s.replace('"', "'"))).collect();
    for p in binary_patterns(&b) {
        text.push_str(&format!("\"{p}\";\n"));
    }
    let mut report = scan::scan_plain(cat, &file, &text);
    // Line numbers in made-up text mean nothing; keep the order, drop repeats (in any case: "488b05" and "48 8B 05").
    let mut seen = std::collections::HashSet::new();
    report.patterns.retain(|p| seen.insert(p.pattern.to_uppercase()));
    report.values.clear(); // hex in a binary's text is rarely an address the mod uses
    report.dllmain.clear();
    report.game_check = process_check;
    let mut seen_hooks = std::collections::HashSet::new();
    report.hooks.retain(|h| seen_hooks.insert(h.what.clone()));

    let (link_re, pdb_re) = regexes();
    let mut links: Vec<String> = Vec::new();
    for s in &strs {
        for m in link_re.find_iter(s) {
            let l = m.as_str().trim_end_matches(['.', ',', ';']).to_string();
            if !links.contains(&l) {
                links.push(l);
            }
        }
    }
    links.truncate(10);
    let pdb = strs.iter().find_map(|s| pdb_re.captures(s.trim()).map(|c| c[1].to_string()));

    let matched = report.patterns.iter().filter(|p| !p.matches.is_empty()).count();
    let total = report.patterns.len();
    let stale_patterns = report
        .patterns
        .iter()
        .filter(|p| !p.matches.is_empty() && p.matches.iter().all(|m| m.status.is_none() || m.retired))
        .count();
    let latest = cat.latest().map(|b| b.build.clone()).unwrap_or_default();
    let stale_note = if stale_patterns > 0 {
        tr(
            " {stale_patterns} of them match only IDs that CDAL can't find on game build {latest}, so the mod's own search probably fails there too: those features are likely broken on the current game.",
            &[("stale_patterns", stale_patterns.to_string()), ("latest", latest.clone())],
        )
    } else {
        String::new()
    };
    let verdict = if uses_cdal {
        tr("This mod already uses CDAL: it loads cdal.dll. There is nothing to port; the Live log shows its hooks while you play.", &[])
    } else if total > 0 {
        tr("This mod finds the game's code with its own byte patterns: {total} found in the file, {matched} of them match CDAL IDs.{stale_note} A port is possible, and it needs the mod's source.", &[("total", (total).to_string()), ("matched", (matched).to_string()), ("stale_note", (stale_note).to_string())])
    } else {
        tr("No byte patterns are stored as text in this file. The mod may keep them as byte arrays, or use fixed addresses that break on every game update. A port needs the mod's source; the ID request tool finds the addresses it uses by running it in the game.", &[])
    };
    let mut next_steps = Vec::new();
    if !uses_cdal {
        let source = links.iter().find(|l| !l.to_lowercase().contains("nexusmods"));
        match source {
            Some(l) => next_steps.push(tr("The source may be at {l}. Studio's Get the source button (or cdal-studio fetch) downloads it and opens it for porting.", &[("l", (l).to_string())])),
            None => next_steps.push(
                tr("Find the source: the mod's Nexus page often links a GitHub repository. Otherwise ask the author for it.", &[]),
            ),
        }
        next_steps.push(
            tr("Without the source: run the ID request tool with this mod installed (docs/guides/REQUEST_IDS.md). It records the game addresses the mod uses and fills in the ID requests.", &[]),
        );
        next_steps.push(
            tr("A port of someone else's mod is fine for your own use. Publishing it needs the original author's permission.", &[]),
        );
    }
    Ok(Inspection {
        file,
        size: meta.len(),
        version: pe::file_version_bytes(&b),
        x64: pe::is_64bit(&b),
        imports,
        uses_cdal,
        hook_libraries,
        process_check,
        scan: report,
        links,
        pdb,
        stale_patterns,
        verdict,
        next_steps,
    })
}

#[cfg(test)]
pub(crate) mod tests {
    use super::*;

    /// studio/tests/pattern_forms.json is shared with python/tests/test_pattern_forms.py: both readers must give
    /// the same patterns for the same bytes.
    #[test]
    fn binary_patterns_match_the_python_reader() {
        let path = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("../tests/pattern_forms.json");
        let fixture: serde_json::Value = serde_json::from_str(&std::fs::read_to_string(path).unwrap()).unwrap();
        let hex = fixture["blob_hex"].as_str().unwrap();
        let blob: Vec<u8> = (0..hex.len()).step_by(2).map(|i| u8::from_str_radix(&hex[i..i + 2], 16).unwrap()).collect();
        let want: Vec<String> =
            fixture["patterns"].as_array().unwrap().iter().map(|p| p.as_str().unwrap().to_string()).collect();
        assert_eq!(binary_patterns(&blob), want);
    }

    /// A minimal 64-bit PE: one section with the import descriptors, their names and `extra` bytes.
    pub(crate) fn tiny_pe(imports: &[&str], extra: &[u8]) -> Vec<u8> {
        let mut b = vec![0u8; 0x200];
        b[0..2].copy_from_slice(b"MZ");
        b[0x3C..0x40].copy_from_slice(&0x40u32.to_le_bytes());
        b[0x40..0x44].copy_from_slice(b"PE\0\0");
        let coff = 0x44;
        b[coff..coff + 2].copy_from_slice(&0x8664u16.to_le_bytes());
        b[coff + 2..coff + 4].copy_from_slice(&1u16.to_le_bytes());
        b[coff + 16..coff + 18].copy_from_slice(&0xF0u16.to_le_bytes());
        let opt = 0x58;
        b[opt..opt + 2].copy_from_slice(&0x20Bu16.to_le_bytes());
        // Section data: descriptors, then names, then the extra bytes.
        let mut sec = vec![0u8; (imports.len() + 1) * 20];
        for (i, name) in imports.iter().enumerate() {
            let rva = 0x1000 + sec.len() as u32;
            sec.extend_from_slice(name.as_bytes());
            sec.push(0);
            sec[i * 20 + 12..i * 20 + 16].copy_from_slice(&rva.to_le_bytes());
            sec[i * 20..i * 20 + 4].copy_from_slice(&1u32.to_le_bytes());
        }
        sec.extend_from_slice(extra);
        let size = sec.len() as u32;
        b[opt + 56..opt + 60].copy_from_slice(&(0x1000 + size).to_le_bytes());
        b[opt + 112 + 8..opt + 112 + 12].copy_from_slice(&0x1000u32.to_le_bytes());
        b[opt + 112 + 12..opt + 112 + 16].copy_from_slice(&((imports.len() as u32 + 1) * 20).to_le_bytes());
        let s = opt + 0xF0;
        b[s..s + 6].copy_from_slice(b".rdata");
        b[s + 8..s + 12].copy_from_slice(&size.to_le_bytes());
        b[s + 12..s + 16].copy_from_slice(&0x1000u32.to_le_bytes());
        b[s + 16..s + 20].copy_from_slice(&size.to_le_bytes());
        b[s + 20..s + 24].copy_from_slice(&0x200u32.to_le_bytes());
        b.extend_from_slice(&sec);
        b
    }

    fn write(name: &str, bytes: &[u8]) -> std::path::PathBuf {
        // Both tests clean up their own directory and can run concurrently.
        let d = std::env::temp_dir().join(format!(
            "studio-inspect-{}-{:?}",
            std::process::id(),
            std::thread::current().id()
        ));
        std::fs::create_dir_all(&d).unwrap();
        let p = d.join(name);
        std::fs::write(&p, bytes).unwrap();
        p
    }

    #[test]
    fn reads_a_built_mod() {
        let cat = Catalog::embedded().unwrap();
        let id = cat
            .ids
            .iter()
            .find(|i| {
                !i.retired
                    && i.signatures
                        .iter()
                        .any(|s| !["rtti ", "str ", "wstr "].iter().any(|p| s.pattern.starts_with(p)))
            })
            .unwrap();
        let sig = id
            .signatures
            .iter()
            .find(|s| !["rtti ", "str ", "wstr "].iter().any(|p| s.pattern.starts_with(p)))
            .unwrap()
            .pattern
            .clone();
        let mut extra = Vec::new();
        extra.extend_from_slice(format!("\0{sig}\0").as_bytes());
        extra.extend_from_slice(b"\0MH_ERROR_ALREADY_CREATED\0see https://github.com/someone/MyMod.\0");
        extra.extend_from_slice(b"\0D:\\Users\\me\\repos\\MyMod\\x64\\Release\\MyMod.pdb\0");
        for c in "CrimsonDesert.exe".encode_utf16() {
            extra.extend_from_slice(&c.to_le_bytes());
        }
        extra.extend_from_slice(&[0, 0]);
        let p = write("MyMod.asi", &tiny_pe(&["KERNEL32.dll", "USER32.dll"], &extra));
        let r = inspect(&cat, &p).unwrap();
        assert_eq!(r.imports, vec!["KERNEL32.dll", "USER32.dll"]);
        assert!(!r.uses_cdal && r.x64 && r.process_check);
        assert_eq!(r.hook_libraries, vec!["MinHook"]);
        assert_eq!(r.links, vec!["https://github.com/someone/MyMod"]);
        assert_eq!(r.pdb.as_deref(), Some("MyMod.pdb"));
        assert!(
            r.scan.patterns.iter().any(|h| h.matches.iter().any(|m| m.id == id.id)),
            "{:?}",
            r.scan.patterns
        );
        assert!(r.next_steps[0].contains("github.com/someone/MyMod"));

        let p = write("Ported.asi", &tiny_pe(&["cdal.dll", "KERNEL32.dll"], b""));
        let r = inspect(&cat, &p).unwrap();
        assert!(r.uses_cdal && r.next_steps.is_empty());

        let p = write("notes.asi", b"just text");
        assert!(inspect(&cat, &p).is_err());
        std::fs::remove_dir_all(p.parent().unwrap()).ok();
    }

    #[test]
    fn adjacent_aob_strings_are_not_joined_together() {
        let cat = Catalog::embedded().unwrap();
        let picks: Vec<(u32, String)> = cat
            .ids
            .iter()
            .filter(|i| !i.retired)
            .filter_map(|i| {
                i.signatures
                    .iter()
                    .find(|s| !["rtti ", "str ", "wstr "].iter().any(|p| s.pattern.starts_with(p)))
                    .map(|s| (i.id, s.pattern.clone()))
            })
            .take(2)
            .collect();
        assert_eq!(picks.len(), 2);
        let mut extra = Vec::new();
        extra.push(0);
        extra.extend_from_slice(picks[0].1.as_bytes());
        extra.push(0);
        extra.extend_from_slice(picks[1].1.as_bytes());
        extra.push(0);
        let p = write("Adjacent.asi", &tiny_pe(&["KERNEL32.dll"], &extra));
        let r = inspect(&cat, &p).unwrap();
        let pats: Vec<&str> = r.scan.patterns.iter().map(|h| h.pattern.as_str()).collect();
        assert_eq!(pats.len(), 2, "adjacent .rdata strings must stay separate: {pats:?}");
        assert!(
            r.scan.patterns[0].matches.iter().any(|m| m.id == picks[0].0),
            "{:?}",
            r.scan.patterns[0]
        );
        assert!(
            r.scan.patterns[1].matches.iter().any(|m| m.id == picks[1].0),
            "{:?}",
            r.scan.patterns[1]
        );
        std::fs::remove_dir_all(p.parent().unwrap()).ok();
    }
}
