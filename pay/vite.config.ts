import { defineConfig } from "vite";

// Builds the wallet script into the static site (site/pay/), where
// site/index.html loads it. The site itself has no build step.
export default defineConfig({
  base: "./",
  define: { global: "globalThis" },
  build: {
    outDir: "../site/pay",
    emptyOutDir: true,
    target: "es2022",
    rollupOptions: {
      input: "src/main.ts",
      output: { entryFileNames: "pay.js", chunkFileNames: "[name].js", assetFileNames: "pay[extname]" },
    },
  },
});
