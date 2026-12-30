import { afterEach, beforeEach, expect, test } from "bun:test";
import { chmodSync, existsSync, mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";

// The browser leaves a verified release in <app dir>/update; run.sh installs it.
let dir: string;
beforeEach(() => { dir = mkdtempSync(tmpdir() + "/kobrowser-update-"); });
afterEach(() => rmSync(dir, { recursive: true, force: true }));

const launcher = await Bun.file(import.meta.dir + "/../kobrowser/run.sh").text();
const read = (file: string) => Bun.file(`${dir}/${file}`).text();
const write = (file: string, text = "") => Bun.write(`${dir}/${file}`, text);
const stub = async (file: string, body: string) => {
  await write(file, `#!/bin/sh\n${body}\n`);
  chmodSync(`${dir}/${file}`, 0o755);
};

// The device's drive, and where the release zip puts things on it.
const devices = {
  kobo: { app: ".adds/kobrowser", koreader: ".adds/koreader", menu: ".adds/nm/kobrowser" },
  kindle: { app: "kobrowser", koreader: "koreader", menu: "documents/KOBrowser.sh" },
};
type Device = keyof typeof devices;

const script = (version: string) => `# ${version}\n` + launcher
  .replace(/TMP=(\/var)?\/tmp/g, `TMP=${dir}/tmp`)
  .replaceAll("/mnt/onboard", dir).replaceAll("/mnt/us", dir)
  .replace("/var/local/kobrowser", `${dir}/var`)
  .replace("/etc/upstart", `${dir}/upstart`);

async function release(device: Device, root: string, version: string) {
  const { app, koreader, menu } = devices[device];
  await write(`${root}${app}/run.sh`, script(version));
  await write(`${root}${app}/VERSION`, version + "\n");
  await write(`${root}${app}/bin/content_shell`, version);
  await write(`${root}${app}/lib/only-in-${version}.so`);
  // Stands in for the browser: records its start, then runs the on-start script once.
  await stub(`${root}${app}/lib/ld-linux-armhf.so.3`,
    `echo "${version} $KOBROWSER_VERSION $KOBROWSER_DEVICE $KOBROWSER_DIR" >> ${dir}/starts
     if [ -e ${dir}/on-start ]; then mv ${dir}/on-start ${dir}/started; sh ${dir}/started; fi`);
  await write(`${root}${koreader}/plugins/kobrowser.koplugin/main.lua`, version);
  await write(`${root}${menu}`, version);
}

async function install(device: Device) {
  await write("tmp/x");
  await stub("path/lipc-get-prop", "");
  for (const name of ["lipc-set-prop", "killall", "xrefresh", "pidof"]) {
    await stub(`path/${name}`, "exit 1");
  }
  if (device === "kindle") await write("upstart");
  await release(device, "", "1.0.0");
  await write(`${devices[device].app}/profile/cookies`, "mine");
  await write(devices[device].menu, "customised");
}

const run = (device: Device, mode = "run", exitCode = 0) => {
  const r = Bun.spawnSync(["sh", `${dir}/${devices[device].app}/run.sh`, mode, "about:blank"],
    { env: { PATH: `${dir}/path:${process.env.PATH}` } });
  expect(r.exitCode).toBe(exitCode);
};
const starts = async () =>
  (await read("starts")).trim().split("\n").map((line) => line.split(" ")[0]);

async function expectUpdated(device: Device) {
  const { app, koreader, menu } = devices[device];
  expect(await read(`${app}/run.sh`)).toStartWith("# 2.0.0\n");
  expect(await read(`${app}/VERSION`)).toBe("2.0.0\n");
  expect(await read(`${app}/bin/content_shell`)).toBe("2.0.0");
  expect(existsSync(`${dir}/${app}/lib/only-in-1.0.0.so`)).toBe(false);
  expect(existsSync(`${dir}/${app}/lib/only-in-2.0.0.so`)).toBe(true);
  expect(await read(`${koreader}/plugins/kobrowser.koplugin/main.lua`)).toBe("2.0.0");
  expect(await read(`${app}/profile/cookies`)).toBe("mine");
  expect(await read(menu)).toBe("customised");
  expect(existsSync(`${dir}/${app}/update`)).toBe(false);
}

for (const device of ["kobo", "kindle"] as const) {
  const { app } = devices[device];

  test(`${device}: installs a ready update before starting the browser`, async () => {
    await install(device);
    await release(device, `${app}/update/new/`, "2.0.0");
    await write(`${app}/update/ready`);
    run(device);
    expect((await read("starts")).trim()).toBe(`2.0.0 2.0.0 ${device} ${dir}/${app}`);
    await expectUpdated(device);
  });

  test(`${device}: finishes an installation that was cut short`, async () => {
    await install(device);
    await release(device, `${app}/update/new/`, "2.0.0");
    await write(`${app}/update/ready`);
    // bin was only half copied, lib only removed.
    await write(`${app}/bin/content_shell`, "2.");
    rmSync(`${dir}/${app}/lib`, { recursive: true });
    run(device);
    expect(await starts()).toEqual(["2.0.0"]);
    await expectUpdated(device);
  });

  for (const mode of ["run", "launch"]) {
    test(`${device}: "Restart now" starts the new version once (${mode})`, async () => {
      await install(device);
      await release(device, "staged/", "2.0.0");
      await write("on-start", `mkdir -p ${dir}/${app}/update
        mv ${dir}/staged ${dir}/${app}/update/new
        touch ${dir}/${app}/update/ready ${dir}/${app}/update/restart`);
      run(device, mode);
      expect(await starts()).toEqual(["1.0.0", "2.0.0"]);
      await expectUpdated(device);
    });
  }
}

test("doesn't start a half-installed browser, and tries again next time", async () => {
  await install("kobo");
  await release("kobo", ".adds/kobrowser/update/new/", "2.0.0");
  await write(".adds/kobrowser/update/ready");
  await stub("path/cp", "exit 1");
  run("kobo", "run", 1);
  expect(existsSync(dir + "/starts")).toBe(false);
  rmSync(dir + "/path/cp");
  run("kobo");
  expect(await starts()).toEqual(["2.0.0"]);
  await expectUpdated("kobo");
});

test("a second launch during the installation leaves it alone", async () => {
  await install("kobo");
  await release("kobo", ".adds/kobrowser/update/new/", "2.0.0");
  await write(".adds/kobrowser/update/ready");
  await stub("path/cp", `rm ${dir}/path/cp
    sh ${dir}/.adds/kobrowser/run.sh run; echo $? > ${dir}/second
    exec cp "$@"`);
  run("kobo");
  expect(await read("second")).toBe("1\n");
  expect(await starts()).toEqual(["2.0.0"]);
  await expectUpdated("kobo");
});

test("drops an unfinished download and starts the installed version", async () => {
  await install("kobo");
  await write(".adds/kobrowser/update/release.zip", "partial");
  run("kobo");
  expect(await starts()).toEqual(["1.0.0"]);
  expect(existsSync(dir + "/.adds/kobrowser/update")).toBe(false);
});

test("KOReader wakes up only after the restarted browser exits", async () => {
  await install("kobo");
  await release("kobo", "staged/", "2.0.0");
  const app = `${dir}/.adds/kobrowser`;
  const koreader = Bun.spawn(["sleep", "60"]);
  const state = `sed 's/.*) //; s/ .*//' /proc/${koreader.pid}/stat >> ${dir}/states`;
  await write("on-start", `sleep 3; ${state}
    mkdir -p ${app}/update; mv ${dir}/staged ${app}/update/new
    touch ${app}/update/ready ${app}/update/restart`);
  await stub("staged/.adds/kobrowser/lib/ld-linux-armhf.so.3", `echo "2.0.0" >> ${dir}/starts; ${state}`);
  try {
    const r = Bun.spawnSync(["sh", app + "/run.sh", "run"], {
      env: { PATH: `${dir}/path:${process.env.PATH}`, KO_PID: String(koreader.pid) } });
    expect(r.exitCode).toBe(0);
    expect(await starts()).toEqual(["1.0.0", "2.0.0"]);
    expect(await read("states")).toBe("T\nT\n");
    expect(await Bun.file(`/proc/${koreader.pid}/stat`).text()).toContain(") S ");
  } finally {
    koreader.kill("SIGKILL");
  }
}, 20_000);
