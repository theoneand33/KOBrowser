import { expect, test } from "bun:test";
import { mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import { pathToFileURL } from "node:url";

// Run the same script constants that ShellView sends to the isolated world.
// This fixture exercises them offline, without a running e-reader or web server.
test("turn pages in the document and reader, then restore the document", async () => {
  const dir = mkdtempSync(tmpdir() + "/kobrowser-reader-");
  try {
    const chrome = Bun.which("google-chrome") ?? Bun.which("chromium");
    if (!chrome) throw Error("Install Chromium or Google Chrome for the reader test");
    const source = await Bun.file(import.meta.dir + "/../content/shell/browser/reading.h").text();
    const script = (name: string) => {
      const marker = name + '[] = uR"JS(';
      const start = source.indexOf(marker);
      expect(start).toBeGreaterThan(0);
      return source.slice(start + marker.length, source.indexOf(')JS"', start));
    };
    const extract = script("kReader");
    const reader = extract + "(false)";
    const page = script("kTurnPage");
    const path = dir + "/reader.html";
    await Bun.write(path, `<!doctype html>
      <nav>Navigation</nav><article>${"<p>Article text</p>".repeat(140)}</article>
      <script>
      ${page}(1);
      const original = scrollY;
      ${reader};
      const dialog = document.querySelector("dialog");
      const article = dialog.open && dialog.innerText.includes("Article text") &&
                      !dialog.innerText.includes("Navigation");
      ${page}(1);
      const down = dialog.scrollTop;
      ${page}(-1);
      const up = dialog.scrollTop;
      ${reader};
      const restored = !dialog.isConnected && scrollY === original;
      ${page}(-1);
      const atTop = scrollY === 0;
      const content = document.querySelector("article");
      const literal = "Tūī <img src=x onerror=alert(1)> & kōwhai";
      content.textContent = literal;
      const html = ${extract}(true);
      const copy = new DOMParser().parseFromString(html, "text/html");
      const safe = copy.body.textContent === literal &&
                   !copy.querySelector("script, img, nav") &&
                   copy.querySelector("meta[http-equiv]").content.includes("default-src 'none'");
      content.textContent = "x".repeat(450001);
      const overflow = ${extract}(true);
      const fallback = !overflow && document.querySelector("dialog").textContent.length === 450001;
      document.body.textContent = JSON.stringify(
          [original > 0, article, down > 0, up === 0, restored, atTop, safe, fallback]);
      </script>`);
    const result = Bun.spawnSync([chrome, "--headless", "--no-sandbox",
      "--disable-gpu", "--js-flags=--jitless", "--user-data-dir=" + dir + "/profile",
      "--window-size=632,795", "--dump-dom", pathToFileURL(path).href]);
    expect(result.exitCode).toBe(0);
    expect(result.stdout.toString()).toContain("[true,true,true,true,true,true,true,true]");
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
// Headless Chromium runs jitless and lays out a 450 kB overflow article;
// on CI runners that takes several seconds, past bun's 5 s default.
}, 30_000);
