import { defineConfig } from "vite";
import { svelte } from "@sveltejs/vite-plugin-svelte";

// Tauri expects a fixed port and no clearing of its own output.
export default defineConfig({
  plugins: [svelte()],
  clearScreen: false,
  // fs.allow: the translations are in studio/locales, next to this app (src/lib/i18n.svelte.ts).
  server: { port: 1420, strictPort: true, watch: { ignored: ["**/src-tauri/**"] }, fs: { allow: ["..", "../../bsx/overlay/layouts"] } },
  build: { target: "es2022", minify: "esbuild", sourcemap: false, chunkSizeWarningLimit: 400 },
});
