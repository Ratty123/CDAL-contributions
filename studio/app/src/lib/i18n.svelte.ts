// Studio's translations (docs/maintainers/TRANSLATING.md). Catalogs are studio/locales/<lang>.json, shared with
// the Rust core. The key is the English text: t("Check") is "Check" in English. `{name}` is filled from values.
// tn() picks "<text>#one" for one of something where the language has that form (Intl.PluralRules).
// python/tests/test_translations.py checks that every t("...") and tn("...") here is in en.json.
import { invoke } from "@tauri-apps/api/core";

type Catalog = Record<string, string>;
const files = import.meta.glob("../../../locales/*.json", { eager: true, import: "default" }) as Record<string, Catalog>;
const catalogs: Record<string, Catalog> = {};
for (const [path, doc] of Object.entries(files)) catalogs[path.replace(/^.*\/([^/]+)\.json$/, "$1")] = doc;

/** Each language's name in itself, for Settings. */
export const LANGUAGE_NAMES: Record<string, string> = {
  en: "English", fr: "Français", de: "Deutsch", es: "Español", "zh-CN": "简体中文", ja: "日本語", ko: "한국어",
};
/** English first, then every other catalog. */
export const LANGUAGES: string[] = ["en", ...Object.keys(catalogs).filter((l) => l !== "en").sort()];

const current = $state({ code: "en" });

/** The language the system asks for, if Studio has it (zh-* is Simplified Chinese), else English. */
export function systemLanguage(): string {
  for (const want of navigator.languages ?? [navigator.language]) {
    const w = (want || "").toLowerCase();
    const hit = LANGUAGES.find((l) => l.toLowerCase() === w) ?? LANGUAGES.find((l) => l.split("-")[0].toLowerCase() === w.split("-")[0]);
    if (hit) return hit;
  }
  return "en";
}

/** Settings' choice, else the system language, else English. Tells the Rust core too. */
export function setLanguage(choice: string | null | undefined): void {
  const code = choice && LANGUAGES.includes(choice) ? choice : systemLanguage();
  current.code = code;
  document.documentElement.lang = code;
  invoke("set_language", { lang: code }).catch(() => {});
}

export function language(): string {
  return current.code;
}

function fill(text: string, values?: Record<string, string | number>): string {
  return values ? text.replace(/[{]([a-z_]+)[}]/g, (m, k) => (k in values ? String(values[k]) : m)) : text;
}

function lookup(key: string): string | undefined {
  return catalogs[current.code]?.[key];
}

/** `text` in the current language. */
export function t(text: string, values?: Record<string, string | number>): string {
  return fill(lookup(text) ?? catalogs.en?.[text] ?? text, values);
}

/** `text` for `n` of something: "<text>#one" when the language says n is "one", else `text`. {n} is filled. */
export function tn(text: string, n: number, values?: Record<string, string | number>): string {
  const form = new Intl.PluralRules(current.code).select(n);
  const key = `${text}#${form}`;
  const all = { n, ...values };
  return fill(lookup(key) ?? lookup(text) ?? catalogs.en?.[key] ?? catalogs.en?.[text] ?? text, all);
}

/** A translated text split around `{name}`, for a link or button in the middle of a sentence. */
export function around(text: string, name: string): [string, string] {
  const at = text.indexOf(`{${name}}`);
  return at < 0 ? [text, ""] : [text.slice(0, at), text.slice(at + name.length + 2)];
}
