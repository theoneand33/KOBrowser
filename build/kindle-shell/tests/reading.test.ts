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
      const article = dialog.open && dialog.textContent.includes("Article text") &&
                      !dialog.textContent.includes("Navigation");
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
      "--disable-gpu", "--js-flags=--no-turbofan", "--user-data-dir=" + dir + "/profile",
      "--window-size=632,795", "--dump-dom", pathToFileURL(path).href]);
    expect(result.exitCode).toBe(0);
    expect(result.stdout.toString()).toContain("[true,true,true,true,true,true,true,true]");
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
// Headless Chromium lays out a 450 kB overflow article;
// on CI runners that takes several seconds, past bun's 5 s default.
}, 30_000);

test("paging through a long article in the reader shows every line", async () => {
  const dir = mkdtempSync(tmpdir() + "/kobrowser-reader-");
  try {
    const chrome = Bun.which("google-chrome") ?? Bun.which("chromium");
    if (!chrome) throw Error("Install Chromium or Google Chrome for the reader test");
    const source = await Bun.file(import.meta.dir + "/../content/shell/browser/reading.h").text();
    const script = (name: string) => source.split(name + '[] = uR"JS(')[1].split(')JS"')[0];
    await Bun.write(dir + "/long.html", `<!doctype html><article></article><script>
      // Lines of very different lengths, so the height guesses are wrong.
      const lines = Array.from({length: 900}, (_, i) => "#" + i + "# " + "word ".repeat(i * 37 % 90));
      document.querySelector("article").innerText = lines.join("\\n");
      const frame = () => new Promise(r => requestAnimationFrame(() => requestAnimationFrame(r)));
      const check = async () => {
        ${script("kReader")}(false);
        const dialog = document.querySelector("dialog");
        const same = dialog.textContent === document.querySelector("article").innerText.trim();
        // Position in the whole text of the character at the given height.
        const at = y => {
          const caret = document.caretPositionFromPoint(24, y);
          let before = 0;
          for (const block of dialog.children) {
            if (block.contains(caret.offsetNode)) return before + caret.offset;
            before += block.textContent.length;
          }
          return -1;
        };
        await frame();
        let turns = 0, gaps = 0, bottom = 0;
        for (let last = -1; dialog.scrollTop !== last && turns < 500; turns++) {
          last = dialog.scrollTop;
          const top = turns ? at(2) : 0;
          if (top < 0 || top > bottom) gaps++;
          bottom = at(dialog.clientHeight - 24);
          ${script("kTurnPage")}(1);
          await frame();
        }
        const end = dialog.lastChild.getBoundingClientRect().bottom <= dialog.clientHeight;
        return JSON.stringify({same, blocks: dialog.children.length > 5, turns: turns > 20, gaps, end});
      };
      </script>`);
    // --dump-dom draws no frames, and blocks are laid out as they are drawn.
    const browser = Bun.spawn([chrome, "--headless", "--no-sandbox", "--disable-gpu",
      "--js-flags=--no-turbofan", "--user-data-dir=" + dir + "/profile", "--window-size=632,795",
      "--remote-debugging-port=0", pathToFileURL(dir + "/long.html").href], { stderr: "ignore" });
    try {
      let port = "";
      while (!port) {
        await Bun.sleep(50);
        port = (await Bun.file(dir + "/profile/DevToolsActivePort").text().catch(() => "")).split("\n")[0];
      }
      let page;
      while (!page) {
        const targets = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json() as
          { url: string; webSocketDebuggerUrl: string }[];
        page = targets.find(t => t.url.endsWith("/long.html"));
      }
      const socket = new WebSocket(page.webSocketDebuggerUrl);
      await new Promise((resolve, reject) => { socket.onopen = resolve; socket.onerror = reject; });
      const evaluate = async (expression: string) => {
        const reply = new Promise<string>(resolve => socket.onmessage = ({ data }) => resolve(String(data)));
        socket.send(JSON.stringify({ id: 1, method: "Runtime.evaluate",
          params: { expression, awaitPromise: true, returnByValue: true } }));
        return JSON.parse(await reply).result;
      };
      while ((await evaluate("typeof check")).result.value !== "function") await Bun.sleep(50);
      const { result, exceptionDetails } = await evaluate("check()");
      expect(exceptionDetails).toBeUndefined();
      expect(JSON.parse(result.value)).toEqual({ same: true, blocks: true, turns: true, gaps: 0, end: true });
    } finally {
      browser.kill();
      await browser.exited;
    }
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
}, 30_000);

test("turn pages in an app that scrolls a panel under a floating reply box", async () => {
  const dir = mkdtempSync(tmpdir() + "/kobrowser-reader-");
  try {
    const chrome = Bun.which("google-chrome") ?? Bun.which("chromium");
    if (!chrome) throw Error("Install Chromium or Google Chrome for the reader test");
    const source = await Bun.file(import.meta.dir + "/../content/shell/browser/reading.h").text();
    const page = source.split('kTurnPage[] = uR"JS(')[1].split(')JS"')[0];
    const path = dir + "/app.html";
    await Bun.write(path, `<!doctype html>
      <style>
        html, body { margin: 0; height: 100%; overflow: hidden }
        #chat { position: absolute; inset: 0; overflow-y: auto }
        #chat pre { height: 100px; overflow: auto; margin: 0 }
        #reply { position: absolute; inset: auto 0 0; height: 150px }
      </style>
      <div id="chat">${"<pre>" + "code\n".repeat(50) + "</pre>"}</div>
      <div id="reply">Reply</div>
      <script>
      const chat = document.querySelector("#chat");
      chat.innerHTML = chat.innerHTML.repeat(40);
      const shown = chat.clientHeight - 150;
      ${page}(1);
      const down = chat.scrollTop;
      ${page}(-1);
      const up = chat.scrollTop;
      const boxes = [...chat.children].every(box => box.scrollTop === 0);
      // Follow new messages until the user scrolls, as chats do.
      let follow = true;
      chat.addEventListener("wheel", e => { if (e.deltaY < 0) follow = false; });
      const message = () => {
        chat.append(chat.firstElementChild.cloneNode(true));
        if (follow) chat.scrollTop = chat.scrollHeight;
      };
      message();
      const end = chat.scrollTop;
      ${page}(-1);
      message();
      const stays = chat.scrollTop < end;
      // An app that handles the event moves by itself.
      const before = chat.scrollTop;
      chat.addEventListener("wheel", e => e.preventDefault());
      ${page}(-1);
      const handled = chat.scrollTop === before;
      document.body.textContent = JSON.stringify(
          [down > shown * 0.8, down < shown, up === 0, boxes, stays, handled]);
      </script>`);
    const result = Bun.spawnSync([chrome, "--headless", "--no-sandbox",
      "--disable-gpu", "--user-data-dir=" + dir + "/profile",
      "--window-size=632,795", "--dump-dom", pathToFileURL(path).href]);
    expect(result.exitCode).toBe(0);
    expect(result.stdout.toString()).toContain("[true,true,true,true,true,true]");
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
}, 30_000);
