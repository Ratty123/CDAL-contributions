// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
import type { UiSkinBridgeResponse } from "./api";

// Only the surrounding BSX chrome follows the game. A slow read cannot
// overwrite a new game selection, a theme override, or an unmounted canvas.
export function followGameTheme(
  read: () => Promise<string | null>,
  apply: (theme: string) => void,
) {
  let stopped = false, reading = false;
  let previous: string | undefined;
  let timer: ReturnType<typeof setTimeout> | undefined;
  async function check() {
    clearTimeout(timer);
    if (stopped || reading || document.hidden) return;
    reading = true;
    try {
      const next = await read();
      if (!stopped && next && next !== previous && !document.hidden) {
        previous = next;
        apply(next);
      }
    } catch {
      // The game can be replacing the INI. Keep the last good color.
    } finally {
      reading = false;
      if (!stopped && !document.hidden) timer = setTimeout(check, 1000);
    }
  }
  window.addEventListener("focus", check);
  document.addEventListener("visibilitychange", check);
  void check();
  return () => {
    stopped = true;
    clearTimeout(timer);
    window.removeEventListener("focus", check);
    document.removeEventListener("visibilitychange", check);
  };
}

// Older Lua bridges know custom_ui_push but not ui_skin_push. BSX Overlay
// watches the same file that Save skin writes. Only offer that route after
// the validated, atomic save succeeds, and never call it an acknowledgement.
export function skinPublisher() {
  let fileOnlyGame: string | null = null;
  return async function publish(
    game: string | null,
    save: (folder: string) => Promise<string>,
    push: () => Promise<UiSkinBridgeResponse>,
    current: () => boolean,
  ) {
    if (game) {
      await save(game);
      if (!current()) return {via:"stale"} as const;
      if (fileOnlyGame === game) return {via:"file"} as const;
    }
    try {
      const result = await push();
      if (!result.ok) throw new Error(result.error || "BSX rejected the skin.");
      return {via:"bridge"} as const;
    } catch (e) {
      const message = e instanceof Error ? e.message : String(e);
      if (message.trim() === "unknown op: ui_skin_push") {
        if (!game) throw new Error("Choose your game folder so BSX Overlay can reload this skin from disk.");
        fileOnlyGame = game;
        return {via:"file"} as const;
      }
      if (!game) throw e;
      return {via:"saved", error:message} as const;
    }
  };
}
