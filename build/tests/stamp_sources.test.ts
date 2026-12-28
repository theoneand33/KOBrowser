import { expect, test } from "bun:test";
import { mkdtempSync, rmSync, statSync, utimesSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { $ } from "bun";

const script = join(import.meta.dir, "../stamp_sources.sh");

test("only changed sources become newer than a restored build", async () => {
  const src = mkdtempSync(join(tmpdir(), "stamp-"));
  const out = join(src, "out/x");
  const mtime = (f: string) => statSync(join(src, f)).mtimeMs;
  const write = (f: string, text: string) => Bun.write(join(src, f), text);
  const stamp = () => $`bash ${script} ${src} ${out}`.quiet();
  // An output built a minute ago, after the previous stamping.
  const built = Date.now() - 60_000;
  const age = async () => {
    const path = join(out, "source_stamps");
    const text = await Bun.file(path).text();
    await Bun.write(path, text.replace(/^(\S+) \d+ /gm, `$1 ${Math.floor(built / 1000) - 60} `));
  };
  try {
    await $`git init -q ${src} && mkdir -p ${out}`.quiet();
    for (const f of ["upstream.cc", "patched.cc", "reverted.cc"]) await write(f, "upstream");
    await write(".gitignore", "out/\n");
    await $`git -C ${src} add . && git -C ${src} -c user.name=t -c user.email=t@t commit -qm t`.quiet();
    await write("patched.cc", "patch 1");
    await write("reverted.cc", "patch 1");
    await write("dir/added file.cc", "added");

    await stamp();
    // No record of what the build used: rebuild everything the project owns.
    for (const f of ["patched.cc", "reverted.cc", "dir/added file.cc"]) {
      expect(mtime(f)).toBeGreaterThan(built);
    }
    expect(mtime("upstream.cc")).toBeLessThan(built);

    // A fresh checkout gives unchanged files new timestamps.
    await age();
    utimesSync(join(src, "patched.cc"), new Date(), new Date());
    await stamp();
    for (const f of ["upstream.cc", "patched.cc", "reverted.cc", "dir/added file.cc"]) {
      expect(mtime(f)).toBeLessThan(built);
    }

    await write("patched.cc", "patch 2");
    await write("reverted.cc", "upstream");
    await stamp();
    expect(mtime("patched.cc")).toBeGreaterThan(built);
    expect(mtime("reverted.cc")).toBeGreaterThan(built);
    expect(mtime("dir/added file.cc")).toBeLessThan(built);
    expect(mtime("upstream.cc")).toBeLessThan(built);
  } finally {
    rmSync(src, { recursive: true, force: true });
  }
});
