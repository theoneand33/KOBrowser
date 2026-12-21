import { expect, test } from "bun:test";
import { chmodSync, mkdirSync, mkdtempSync, rmSync, statSync, utimesSync } from "node:fs";
import { tmpdir } from "node:os";

test("Kobo launcher selects cache, reuses fontconfig and opts into DevTools", async () => {
  const dir = mkdtempSync(tmpdir() + "/kobrowser-launch-");
  try {
    const launcher = await Bun.file(import.meta.dir + "/../kobrowser/run.sh").text();
    await Bun.write(dir + "/run.sh", launcher.replace("TMP=/tmp", "TMP=" + dir)
      .replaceAll("/mnt/onboard", dir));
    utimesSync(dir + "/run.sh", 1, 1);
    const stub = async (name: string, body: string) => {
      const file = dir + "/" + name;
      await Bun.write(file, "#!/bin/sh\n" + body + "\n");
      chmodSync(file, 0o755);
    };
    await stub("lib/ld-linux-armhf.so.3", 'printf "%s\\n" "$@" > "$TMPARGS"');
    await stub("stat", 'echo "$FILESYSTEM"');
    await stub("ifconfig", 'echo "$@" > "$IFARGS"');
    const run = async (fs: string, debug: string) => {
      const result = Bun.spawnSync(["sh", dir + "/run.sh", "run", "about:blank"], {
        env: { PATH: dir + ":" + process.env.PATH, FILESYSTEM: fs,
          TMPARGS: dir + "/args", IFARGS: dir + "/net", KOBROWSER_DEBUG: debug },
      });
      expect(result.exitCode).toBe(0);
      return await Bun.file(dir + "/args").text();
    };
    const args = await run("tmpfs", "0");
    expect(args).toContain("--disk-cache-size=8388608");
    expect(args).toContain("--disable-features=BackForwardCache");
    expect(args).not.toContain("remote-debugging");
    expect(await Bun.file(dir + "/net").exists()).toBe(false);
    const conf = dir + "/kobrowser.fonts.conf";
    const inode = statSync(conf).ino;
    const debug = await run("ext4", "1");
    expect(debug).toContain("--disk-cache-size=33554432");
    expect(debug).toContain("--remote-debugging-port=9222");
    expect(statSync(conf).ino).toBe(inode);
    mkdirSync(dir + "/fonts");
    await run("tmpfs", "0");
    expect(await Bun.file(conf).text()).toContain("<dir>" + dir + "/fonts</dir>");
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});
