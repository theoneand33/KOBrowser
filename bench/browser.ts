// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Runs a desktop content_shell the way the launcher runs the ARM one: same
// flags, one core, 512 MiB of visible memory. Counts instructions and memory.
import { chmodSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync, statfsSync } from "node:fs";
import { tmpdir } from "node:os";
import { resolve } from "node:path";
import { type PageName, names, servePages } from "./pages";

const here = import.meta.dir;
export const tmp = mkdtempSync(tmpdir() + "/kobrowser-bench-");
process.on("exit", () => rmSync(tmp, { recursive: true, force: true }));

export function build(source: string, output: string, ...args: string[]) {
  const result = Bun.spawnSync(["cc", "-O2", "-Wall", here + "/lib/" + source, "-o", tmp + "/" + output, ...args]);
  if (result.exitCode) throw Error(result.stderr.toString());
  return tmp + "/" + output;
}

// The command line run.sh really builds, captured by a stand-in for the
// bundled loader. Paths and device switches are replaced by the caller.
export async function launcherFlags(screenWidth: number, project = here + "/..") {
  const dir = mkdtempSync(tmp + "/launcher-");
  const launcher = await Bun.file(project + "/package/kobrowser/run.sh").text();
  await Bun.write(dir + "/run.sh", launcher.replace("TMP=/tmp", "TMP=" + dir).replaceAll("/mnt/onboard", dir)
    .replaceAll("/sys/class/graphics/fb0/virtual_size", dir + "/virtual_size"));
  await Bun.write(dir + "/virtual_size", screenWidth + ",0\n");
  await Bun.write(dir + "/lib/ld-linux-armhf.so.3", '#!/bin/sh\nprintf "%s\\n" "$@" > "$BENCH_ARGS"\n');
  chmodSync(dir + "/lib/ld-linux-armhf.so.3", 0o755);
  const run = Bun.spawnSync(["sh", dir + "/run.sh", "run", "about:blank"], {
    env: { PATH: process.env.PATH!, BENCH_ARGS: dir + "/args", KOBROWSER_LOW_MEMORY: "1" },
  });
  if (run.exitCode) throw Error("run.sh failed: " + run.stderr);
  const own = /^--(browser-subprocess-path|ozone-platform|user-data-dir|disk-cache-dir|library-path|enable-logging)/;
  return readFileSync(dir + "/args", "utf8").split("\n").filter(a => a.startsWith("--") && !own.test(a));
}

// Later switches win, except that lists of features and V8 flags add up.
export function mergeFlags(flags: string[], extra: string[]) {
  const out = new Map<string, string>();
  for (const flag of [...flags, ...extra]) {
    const [name, ...rest] = flag.split("=");
    const value = rest.join("=");
    const separator = name === "--js-flags" ? " " : /^--(en|dis)able-(blink-)?features$/.test(name) ? "," : "";
    const old = out.get(name);
    out.set(name, separator && old ? old + separator + value : value);
  }
  return [...out].map(([name, value]) => value ? name + "=" + value : name);
}

async function readingScript(name: string, project = here + "/..") {
  const source = await Bun.file(project + "/build/kindle-shell/content/shell/browser/reading.h").text();
  const start = source.indexOf(name + '[] = uR"JS(');
  if (start < 0) throw Error("reading.h: no " + name);
  return source.slice(source.indexOf("(", start) + 1, source.indexOf(')JS"', start));
}

export type Sample = Record<string, number>;

// Framebuffer sizes of the tested devices. Exact sizes matter: Chromium's
// software compositor has slow paths that depend on them.
export const screens = { "libra2": [1264, 1680], "paperwhite": [1272, 1696] } as const;
// What the desktop content_shell adds around the page, in pixels. The surface
// it composites must have the size of the framebuffer, as on the device.
const frame = [24, 162];

export interface Options {
  screen?: readonly [number, number];
  extra?: string[];        // additional browser flags
  cpu?: number;
  binary?: string;         // instead of $CONTENT_SHELL
  source?: string;         // another checkout of this repository
  env?: Record<string, string>;
  ramMb?: number;
  limits?: string[];       // systemd resource limits, e.g. CPUQuota=10%
  replaceFlags?: string[]; // instead of the launcher's
}

let tools: { count: string; shim: string } | undefined;

export async function measure(name: PageName, origin: string, options: Options = {}): Promise<Sample> {
  const binary = options.binary ?? process.env.CONTENT_SHELL;
  if (!binary) throw Error("Set CONTENT_SHELL to a desktop content_shell (see bench/README.md)");
  // Mapped tmpfs pages always count as dirty, private or not depending on what
  // else runs the same file.
  if (statfsSync(binary).type === 0x01021994) throw Error(binary + " is on a tmpfs, which distorts the memory figures");
  tools ??= { count: build("perfcount.c", "perfcount"), shim: build("lowend.c", "lowend.so", "-shared", "-fPIC", "-ldl") };
  const profile = mkdtempSync(tmp + "/profile-");
  const [width, height] = options.screen ?? screens.libra2;
  const flags = mergeFlags(options.replaceFlags ?? await launcherFlags(width, options.source), options.extra ?? []);
  // --scope replaces itself with the command, so the process tree is the same.
  const limit = options.limits?.length ? ["systemd-run", "--quiet", "--scope", ...options.limits.flatMap(l => ["-p", l])] : [];
  const child = Bun.spawn([...limit, tools.count, "taskset", "-c", String(options.cpu ?? 0), binary,
    "--ozone-platform=headless", "--user-data-dir=" + profile, "--disk-cache-dir=" + profile + "/cache",
    "--remote-debugging-port=0", `--content-shell-host-window-size=${(width - frame[0]) / 2}x${(height - frame[1]) / 2}`, ...flags, "about:blank"], {
    stdin: "pipe", stdout: "pipe", stderr: Bun.file(profile + "/log"),
    // Without D-Bus, as on the device; with it, Chromium also moves itself to a
    // systemd scope of its own, out of the limits set above.
    env: { ...process.env, DBUS_SESSION_BUS_ADDRESS: "disabled:", DBUS_SYSTEM_BUS_ADDRESS: "disabled:", LD_PRELOAD: tools.shim, BENCH_RAM_MB: String(options.ramMb ?? 512),
      KOBROWSER_LOW_MEMORY: "1", ...options.env },
  });
  const reader = child.stdout.getReader();
  let text = "";
  const count = async () => {
    child.stdin.write("\n");
    child.stdin.flush();
    while (!text.includes("\n")) {
      const { value, done } = await reader.read();
      if (done) throw Error("perfcount stopped");
      text += new TextDecoder().decode(value);
    }
    const [line] = text.split("\n");
    text = text.slice(line.length + 1);
    const [instructions, ns] = line.split(" ").map(Number);
    return { instructions, ns };
  };
  try {
    let port = "";
    for (const end = Date.now() + 60_000; !port; await Bun.sleep(20)) {
      if (Date.now() > end || child.exitCode !== null) throw Error("no browser: " + readFileSync(profile + "/log", "utf8").slice(-2000));
      try { port = readFileSync(profile + "/DevToolsActivePort", "utf8").split("\n")[0]; } catch {}
    }
    const [target] = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json() as { webSocketDebuggerUrl: string }[];
    const socket = new WebSocket(target.webSocketDebuggerUrl);
    await new Promise((resolve, reject) => { socket.onopen = resolve; socket.onerror = reject; });
    let id = 0;
    const pending = new Map<number, (v: any) => void>();
    const events = new Map<string, () => void>();
    socket.onmessage = ({ data }) => {
      const message = JSON.parse(String(data));
      if (message.id) pending.get(message.id)?.(message);
      else events.get(message.method)?.();
    };
    const send = (method: string, params = {}) => new Promise<any>((resolve, reject) => {
      const timer = setTimeout(() => reject(Error(method + " timed out")), 120_000);
      pending.set(++id, m => { clearTimeout(timer); m.error ? reject(Error(m.error.message)) : resolve(m.result); });
      socket.send(JSON.stringify({ id, method, params }));
    });
    const evaluate = async (expression: string) => {
      const r = await send("Runtime.evaluate", { expression, awaitPromise: true, returnByValue: true });
      if (r.exceptionDetails) throw Error(JSON.stringify(r.exceptionDetails));
      return r.result.value;
    };
    // Two frames: the first runs layout and paint, the second starts after
    // the first was handed to the compositor.
    const painted = () => evaluate("new Promise(r => requestAnimationFrame(() => requestAnimationFrame(() => r(1))))");
    // Renderers don't name the profile, so follow the process tree.
    const memory = () => {
      const parents = new Map<number, number>();
      for (const pid of readdirSync("/proc").filter(p => /^\d+$/.test(p))) {
        try {
          const stat = readFileSync(`/proc/${pid}/stat`, "utf8");
          parents.set(Number(pid), Number(stat.slice(stat.lastIndexOf(")") + 2).split(" ")[1]));
        } catch {}
      }
      let dirty = 0, processes = 0;
      for (const pid of parents.keys()) {
        let up: number | undefined = pid;
        while (up && up !== child.pid) up = parents.get(up);
        if (!up) continue;
        try {
          if (!readFileSync(`/proc/${pid}/comm`, "utf8").startsWith("content_shell")) continue;
          const rollup = readFileSync(`/proc/${pid}/smaps_rollup`, "utf8");
          // Pages the kernel can't drop, which is what a device without swap
          // runs out of. Shared tiles count once. Clean pages of the binary
          // are left out: their share depends on what else runs it.
          dirty += Number(/^Pss_Dirty:\s+(\d+)/m.exec(rollup)![1]);
          processes++;
        } catch {}
      }
      return { dirty, processes };
    };

    await send("Page.enable");
    await Bun.sleep(300);
    const started = await count();
    const begin = performance.now();
    const loaded = new Promise<void>(resolve => events.set("Page.loadEventFired", resolve));
    await send("Page.navigate", { url: origin + name + (options.source ? "?source=" + encodeURIComponent(options.source) : "") });
    await loaded;
    await painted();
    const loadMs = performance.now() - begin;
    await Bun.sleep(400);  // idle work the page load queued
    const afterLoad = await count();
    const loadMemory = memory();

    const turn = await readingScript("kTurnPage", options.source);
    const turning = performance.now();
    for (let i = 0; i < 10; i++) {
      await evaluate(turn + "(1)");
      await painted();
    }
    const turnMs = (performance.now() - turning) / 10;
    await Bun.sleep(200);
    const afterTurns = await count();
    const turnMemory = memory();

    await evaluate(await readingScript("kReader", options.source) + "(false)");
    await painted();
    const afterReader = await count();
    const heap = await send("Runtime.getHeapUsage");
    socket.close();
    const mi = (a: { instructions: number }, b: { instructions: number }) => (b.instructions - a.instructions) / 1e6;
    return {
      "start Minstr": started.instructions / 1e6,
      "load Minstr": mi(started, afterLoad),
      "load CPU ms": (afterLoad.ns - started.ns) / 1e6,
      "load ms": loadMs,
      "page turn Minstr": mi(afterLoad, afterTurns) / 10,
      "page turn ms": turnMs,
      "reader Minstr": mi(afterTurns, afterReader),
      "memory MiB": Math.max(loadMemory.dirty, turnMemory.dirty) / 1024,
      "processes": Math.max(loadMemory.processes, turnMemory.processes),
      "JS heap MiB": heap.totalSize / 1048576,
    };
  } finally {
    child.stdin.end();
    await child.exited;
    rmSync(profile, { recursive: true, force: true });
  }
}

export const median = (v: number[]) => v.toSorted((a, b) => a - b)[v.length >> 1];
export function summarize(samples: Sample[]): Sample {
  return Object.fromEntries(Object.keys(samples[0]).map(k => [k, median(samples.map(s => s[k]))]));
}

// "--flag;--flag;NAME=value;CPUQuota=10%;/path/to/another/content_shell"
function variant(text: string): Options {
  const options: Options = { extra: [], env: {}, limits: [] };
  for (const part of text.split(";").filter(Boolean)) {
    if (part.startsWith("--")) options.extra!.push(part);
    else if (part.startsWith("source=")) options.source = resolve(part.slice(7));
    else if (part.startsWith("/")) options.binary = part;
    else if (/^\d+x\d+$/.test(part)) options.screen = part.split("x").map(Number) as [number, number];
    else if (/^(CPU|Memory)[A-Z]/.test(part)) options.limits!.push(part);
    else if (part in screens) options.screen = screens[part as keyof typeof screens];
    else options.env![part.slice(0, part.indexOf("="))] = part.slice(part.indexOf("=") + 1);
  }
  return options;
}

function table(samples: Sample[][]) {
  const results = samples.map(summarize);
  return Object.keys(results[0]).map(key => "  " + key.padEnd(20) + results.map((r, v) => {
    const values = samples[v].map(s => s[key]);
    const spread = (Math.max(...values) / Math.min(...values) - 1) * 50;
    const delta = v ? ((r[key] / results[0][key] - 1) * 100).toFixed(1).padStart(7) + "%" : "";
    return r[key].toFixed(1).padStart(8) + ` ±${spread.toFixed(0)}%` + delta;
  }).join(" |")).join("\n") + "\n";
}

if (import.meta.main) {
  // bun bench/browser.ts [-n runs] [-p page,...] [-a variant] [-b variant] [variant ...]
  //   compares the launcher's flags with the launcher's flags plus each
  //   variant: flags, environment variables, a screen (paperwhite, 1072x1448),
  //   systemd limits, the path of another binary, or source=<checkout> for
  //   the launcher, reader and history page of another version, separated by
  //   semicolons.
  //   -a applies to every column. -b changes the first column, the baseline.
  const args = process.argv.slice(2);
  let runs = 3, pages: PageName[] = [...names];
  let all = "", base = "";
  const variants: [string, Options][] = [];
  for (let i = 0; i < args.length; i++) {
    if (args[i] === "-n") runs = Number(args[++i]);
    else if (args[i] === "-p") pages = args[++i].split(",") as PageName[];
    else if (args[i] === "-a") all = args[++i];
    else if (args[i] === "-b") base = args[++i];
    else variants.push([args[i], {}]);
  }
  variants.unshift([base, {}]);
  for (const v of variants) v[1] = variant([all, v[0]].filter(Boolean).join(";"));
  mkdirSync(tmp, { recursive: true });
  const server = await servePages();
  // Half the cores: instruction counts don't suffer from neighbours, but the
  // other half keeps the page server and the rest of the machine responsive.
  const queue = pages.map((name, order) => ({ name, order }));
  const report: string[] = [];
  await Promise.all(Array.from({ length: Math.max(1, navigator.hardwareConcurrency >> 1) }, async (_, cpu) => {
    for (let job = queue.shift(); job; job = queue.shift()) {
      const samples = variants.map(() => [] as Sample[]);
      // Interleave the variants, so a busy moment on the machine hits them all.
      for (let r = 0; r < runs; r++) {
        for (const [v, [, options]] of variants.entries()) {
          samples[v].push(await measure(job.name, server.url.href, { ...options, cpu }));
        }
      }
      report[job.order] = job.name + "\n" + table(samples);
    }
  }));
  console.log(report.join("\n"));
  if (variants.length > 1) console.log("\ncolumns: " + variants.map(([n]) => n || "launcher").join("  |  "));
  server.stop(true);
}
