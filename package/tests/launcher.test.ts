import { expect, test } from "bun:test";
import { chmodSync, mkdirSync, mkdtempSync, rmSync, statSync, utimesSync } from "node:fs";
import { tmpdir } from "node:os";

test("Kobo launcher selects cache, reuses fontconfig and opts into DevTools", async () => {
  const dir = mkdtempSync(tmpdir() + "/kobrowser-launch-");
  try {
    const launcher = await Bun.file(import.meta.dir + "/../kobrowser/run.sh").text();
    await Bun.write(dir + "/run.sh", launcher.replace("TMP=/tmp", "TMP=" + dir)
      .replace("/proc/meminfo", dir + "/meminfo")
      .replaceAll("/sys/class/graphics/fb0/virtual_size", dir + "/virtual_size").replaceAll("/mnt/onboard", dir));
    utimesSync(dir + "/run.sh", 1, 1);
    const stub = async (name: string, body: string) => {
      const file = dir + "/" + name;
      await Bun.write(file, "#!/bin/sh\n" + body + "\n");
      chmodSync(file, 0o755);
    };
    await stub("lib/ld-linux-armhf.so.3", 'printf "%s\\n" "$@" "$KOBROWSER_LOW_MEMORY:$FBDEV_SETTLE_MS:$FBDEV_PAGE_KEYS" "home=$KOBROWSER_HOME_DEFAULT" > "$TMPARGS"');
    await stub("stat", 'echo "$FILESYSTEM"');
    await stub("ifconfig", 'echo "$@" > "$IFARGS"');
    const run = async (fs: string, debug: string, memory = 900000,
                       overrides: Record<string, string> = {},
                       url = ["about:blank"]) => {
      await Bun.write(dir + "/meminfo", `MemTotal: ${memory} kB\n`);
      const result = Bun.spawnSync(["sh", dir + "/run.sh", "run", ...url], {
        env: { PATH: dir + ":" + process.env.PATH, FILESYSTEM: fs,
          TMPARGS: dir + "/args", IFARGS: dir + "/net", KOBROWSER_DEBUG: debug, ...overrides },
      });
      expect(result.exitCode).toBe(0);
      return await Bun.file(dir + "/args").text();
    };
    expect(await run("tmpfs", "0")).toContain("--default-tile-width=1264\n");
    await Bun.write(dir + "/virtual_size", "1272,3392\n");
    const args = await run("tmpfs", "0");
    expect(args).toContain("--default-tile-width=1272\n--default-tile-height=512\n");
    expect(args).toContain("--disk-cache-size=8388608");
    // With no home page set, Go home opens the page the browser starts with.
    expect(await run("tmpfs", "0", 900000, {}, []))
      .toMatch(/^(https:\/\/.+)\n.*\nhome=\1$/m);
    expect(args).toContain("--disable-features=BackForwardCache,BackgroundResourceFetch\n");
    expect(args).toContain("--js-flags=--no-turbofan\n");
    expect(args).toContain("--disable-field-trial-config\n");
    expect(args).not.toContain("remote-debugging");
    expect(await Bun.file(dir + "/net").exists()).toBe(false);
    const conf = dir + "/kobrowser.fonts.conf";
    const inode = statSync(conf).ino;
    const debug = await run("ext4", "1");
    expect(debug).toContain("--disk-cache-size=33554432");
    // Kobo's /tmp is RAM: the cache has to be on the drive to outlast a restart.
    expect(debug).toContain("--disk-cache-dir=" + dir + "/profile/cache\n");
    expect(debug).toContain("--remote-debugging-port=9222");
    expect(statSync(conf).ino).toBe(inode);
    const small = await run("tmpfs", "0", 524288);
    expect(small).toContain("--disk-cache-size=4194304");
    expect(small).toContain("1:750:normal");
    const custom = await run("ramfs", "0", 480000, {
      FBDEV_SETTLE_MS: "0", FBDEV_PAGE_KEYS: "reverse",
    });
    expect(custom).toContain("1:0:reverse");
    expect(await run("ext4", "0", 480000)).toContain("--disk-cache-size=33554432");
    expect(await run("tmpfs", "0", 480000, { KOBROWSER_LOW_MEMORY: "0" }))
      .toContain("--disk-cache-size=8388608");
    expect(await run("tmpfs", "0", 900000, { KOBROWSER_LOW_MEMORY: "1" }))
      .toContain("--disk-cache-size=4194304");
    expect(await run("tmpfs", "0", 0)).toContain("--disk-cache-size=8388608");
    mkdirSync(dir + "/fonts");
    await run("tmpfs", "0");
    expect(await Bun.file(conf).text()).toContain("<dir>" + dir + "/fonts</dir>");
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});
