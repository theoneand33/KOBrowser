// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The parts that run without a browser: the launcher, the framebuffer update
// and, with a Skia build, the compositing of one page. Seconds, not minutes.
//
//   bun bench/native.ts
//
// On the host by default. For the ARM code the devices run, set (README.md):
//   ARM_CXX       compiler and flags
//   QEMU_ARM      qemu-arm and its flags, without -plugin
//   QEMU_INCLUDE  folder of qemu-plugin.h
//   SKIA_OUT      Skia output folders for the same target, separated by commas
import { chmodSync, existsSync, mkdirSync } from "node:fs";
import { build, tmp } from "./browser";

const here = import.meta.dir;
const { ARM_CXX, QEMU_ARM, QEMU_INCLUDE, SKIA_OUT } = process.env;
if (ARM_CXX && !(QEMU_ARM && QEMU_INCLUDE)) throw Error("ARM_CXX needs QEMU_ARM and QEMU_INCLUDE");
const words = (text: string) => text.split(" ").filter(Boolean);

const count = build("perfcount.c", "perfcount");
const glib = ARM_CXX ? words(Bun.spawnSync(["pkg-config", "--cflags", "glib-2.0"]).stdout.toString().trim()) : [];
const plugin = ARM_CXX && build("insn.c", "insn.so", "-shared", "-fPIC", "-I" + QEMU_INCLUDE, ...glib);

interface Count { instructions: number; ms: number; loaded: number; stored: number; output: string }

async function run(command: string[], env: Record<string, string> = {}): Promise<Count> {
  const full = plugin ? [...words(QEMU_ARM!), "-plugin", plugin, "-d", "plugin", ...command] : [count, ...command];
  const child = Bun.spawn(full, { stdin: "pipe", stdout: "pipe", stderr: "pipe", env: { ...process.env, ...env } });
  child.stdin.write("w\n");
  child.stdin.end();
  const [out, err] = await Promise.all([new Response(child.stdout).text(), new Response(child.stderr).text()]);
  if (await child.exited) throw Error(command.join(" ") + ": " + err);
  if (plugin) {
    const m = /insn (\d+) loaded (\d+) stored (\d+)/.exec(err);
    if (!m) throw Error("no counts from the qemu plugin: " + err);
    return { instructions: +m[1], ms: 0, loaded: +m[2], stored: +m[3], output: out.trim() };
  }
  const [instructions, ns] = out.trim().split(" ").map(Number);
  return { instructions, ms: ns / 1e6, loaded: 0, stored: 0, output: err.trim() };
}

// What one frame costs, without starting the program and building its input.
async function perFrame(binary: string, args: string[], first = 1, last = 5) {
  const [a, b] = await Promise.all([first, last].map(n => run([binary, ...args, String(n)])));
  const each = (k: "instructions" | "ms" | "loaded" | "stored") => (b[k] - a[k]) / (last - first);
  return { instructions: each("instructions"), ms: each("ms"), loaded: each("loaded"), stored: each("stored"), output: b.output };
}

function compile(source: string, output: string, ...args: string[]) {
  const cxx = words(ARM_CXX ?? "c++ -O2");
  const result = Bun.spawnSync([...cxx, "-std=c++20", "-DNDEBUG", here + "/native/" + source, "-o", tmp + "/" + output, ...args]);
  if (result.exitCode) throw Error(result.stderr.toString());
  return tmp + "/" + output;
}

const million = (n: number) => n ? (n / 1e6).toFixed(2) + " M" : "no counter";
const row = (name: string, c: Omit<Count, "output">, rest = "") =>
  console.log("  " + name.padEnd(34) + million(c.instructions).padStart(11) + (plugin ? "" : c.ms.toFixed(2).padStart(9) + " ms") + "  " + rest);

if (!plugin) {
  // The launcher is a shell script; its cost is mostly the programs it starts.
  const dir = tmp + "/launcher";
  mkdirSync(dir + "/lib", { recursive: true });
  const script = await Bun.file(here + "/../package/kobrowser/run.sh").text();
  await Bun.write(dir + "/run.sh", script.replace("TMP=/tmp", "TMP=" + dir).replaceAll("/mnt/onboard", dir));
  // Count programs through a PATH of wrappers that note their names.
  mkdirSync(dir + "/path");
  for (const name of ["awk", "cat", "date", "dirname", "grep", "mkdir", "mv", "rm", "stat", "sleep"]) {
    await Bun.write(`${dir}/path/${name}`, `#!/bin/sh\necho ${name} >> ${dir}/started\nexec ${(Bun.which(name) ?? name)} "$@"\n`);
    chmodSync(`${dir}/path/${name}`, 0o755);
  }
  await Bun.write(dir + "/lib/ld-linux-armhf.so.3", "#!/bin/sh\n");
  chmodSync(dir + "/lib/ld-linux-armhf.so.3", 0o755);
  console.log("launcher, until the browser starts");
  for (const name of ["first start", "later starts"]) {
    if (name === "first start") await Bun.$`rm -f ${dir}/kobrowser.fonts.conf`.quiet();
    const cost = await run(["sh", dir + "/run.sh", "run", "about:blank"]);
    if (name === "first start") await Bun.$`rm -f ${dir}/kobrowser.fonts.conf`.quiet();
    await Bun.$`rm -f ${dir}/started`.quiet();
    const env = { PATH: dir + "/path:" + process.env.PATH };
    await run(["sh", dir + "/run.sh", "run", "about:blank"], env);
    const started = existsSync(dir + "/started") ? (await Bun.file(dir + "/started").text()).trim().split("\n").length : 0;
    row(name, cost, started + " programs started");
  }
}

console.log(`8-bit framebuffer update, 1264x1680, per frame (${plugin ? "ARM" : "host"})`);
const frame = compile("frame_bench.cc", "frame", "-I" + here + "/../build/ozone-fbdev");
const scenarios = { turn: "page turn", repaint: "repaint without changes", word: "tapped link" };
for (const [scenario, name] of Object.entries(scenarios)) {
  const c = await perFrame(frame, [scenario]);
  row(name, c, plugin ? `framebuffer: ${(c.loaded / 1024).toFixed(0)} KiB read, ${(c.stored / 1024).toFixed(0)} KiB written` : "");
}

for (const out of (SKIA_OUT ?? "").split(",").filter(Boolean)) {
  console.log(`compositing one page of tiles, per frame (${out})`);
  const tiles = compile("tiles_bench.cc", "tiles", "-I" + out + "/../..", out + "/libskia.a", out + "/libskcms.a", "-lpthread", "-ldl");
  const cases = [["1264", "1680", "256", "256"], ["1264", "1680", "1264", "512"], ["1272", "1696", "256", "256"], ["1272", "1696", "1272", "512"]];
  await Promise.all(cases.flatMap(size => ["0", "1"].map(async exact => {
    const c = await perFrame(tiles, [...size, exact], 1, 3);
    return [`${size[0]}x${size[1]}, ${size[2]}x${size[3]} tiles${exact === "1" ? ", exact" : ""}`, c] as const;
  }))).then(rows => rows.forEach(([name, c]) => row(name, c, "pixels " + c.output)));
}
