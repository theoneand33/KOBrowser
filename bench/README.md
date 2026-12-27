# Benchmarks

They run on a Linux x86-64 machine, without a device, and count instructions
rather than time: counts repeat to within a few percent on a busy machine.
They need Bun, a C and C++ compiler, and a CPU with accessible performance
counters (`kernel.perf_event_paranoid` at 2 or lower; most virtual machines
have none, and then only times are reported).

## The browser

```sh
curl -O https://commondatastorage.googleapis.com/chromium-browser-snapshots/Linux_x64/1779700/content-shell.zip
CONTENT_SHELL=/path/to/content_shell bun bench/browser.ts
```

`browser.ts` runs a desktop `content_shell` of about the same Chromium
version with the flags `run.sh` really passes, on one core and with 512 MiB of
visible memory. It draws a surface of exactly the device's size. For each of
six generated pages (a long article, a news page with images, a forum
thread, a script-heavy app, a single-page app with a large bundle and the
browser's own history page) it reports:

* instructions to start, load the page, turn a page and open reader mode;
* `memory MiB`: dirty memory of all processes, which the kernel can't drop;
* times, which only mean something on an idle machine or with a CPU limit.

Other arguments add columns to compare. Parts of a column are separated by
semicolons:

```sh
# a flag, and the Paperwhite's screen
bun bench/browser.ts '--default-tile-width=256;--default-tile-height=256' paperwhite
# a slow device: a tenth of a core and 300 MB (needs root and systemd)
bun bench/browser.ts -a 'CPUQuota=10%;CPUQuotaPeriodSec=10ms;MemoryMax=300M;MemorySwapMax=0'
# the launcher, reader and history page of another version as the baseline
git worktree add /tmp/old HEAD~5
bun bench/browser.ts -b source=/tmp/old ''
```

`-n` sets the runs per column (default 3, the median is shown), `-p` the pages.
Keep the binary off tmpfs, which distorts the memory figures.

A stock `content_shell` does not contain the changes in `build/patches/`. To
measure those, build one for x64 from the patched checkout and pass its path
as a column. On x64, also move `SK_DRAWBITMAPRECT_FAST_OFFSET` in
`skia/BUILD.gn` out of the ARM condition.

## Without a browser

`bun bench/native.ts` takes seconds. It measures the launcher script and the
framebuffer update (`fbdev_grayscale.h`) on frames shaped like pages of text.
To run the ARM code instead and count framebuffer accesses, build `qemu-arm`
with plugin support (`--target-list=arm-linux-user --enable-plugins`;
distribution packages may lack it) and set:

```sh
SRC=~/chromium-kindle/src
export ARM_CXX="$SRC/third_party/llvm-build/Release+Asserts/bin/clang++ \
  --target=arm-linux-gnueabihf --sysroot=$SRC/build/linux/debian_bullseye_armhf-sysroot \
  -march=armv7-a -mfpu=neon -mfloat-abi=hard -mthumb -O2 -fuse-ld=lld"
export QEMU_ARM="/path/to/qemu-arm -L /path/to/armhf/root -cpu cortex-a9"
export QEMU_INCLUDE=/path/to/qemu/include/qemu   # qemu-plugin.h
```

The armhf root needs a real C and C++ runtime (Debian's `libc6`, `libstdc++6`
and `libgcc-s1` for armhf); Chromium's sysroot only has libraries to link to.

`SKIA_OUT` adds the compositing of one page of raster tiles. It takes output
folders of a standalone Skia checkout (`out/arm`, for example), separated by
commas: build one with and one without `-DSK_DRAWBITMAPRECT_FAST_OFFSET`.
The printed pixel checksum must not change between them.

## Results so far

Chromium 158, December 2026. Before is commit 624b089.

ARM code under qemu, millions of instructions per frame:

| | Before | After |
| --- | --- | --- |
| Composite a page, Paperwhite (1272x1696) | 111.6 | 2.4 |
| Composite a page, Libra 2 (1264x1680) | 38.3 | 2.4 |
| Framebuffer update, page turn | 8.0, reads 1249 KiB of uncached memory | 8.7, reads none |
| Framebuffer update, nothing changed | 8.4, reads 2074 KiB | 8.4, reads none |

Desktop browser, Libra 2 screen, a tenth of a core and 300 MB. "After" is a
stock binary patched by hand to behave like the two Chromium patches:

| | Article | Forum | App | History |
| --- | --- | --- | --- | --- |
| Page turn, M instructions | 53.8 → 25.4 | 53.1 → 23.6 | 17.9 → 5.1 | 54.7 → 25.1 |
| Page turn, ms | 203 → 150 | 218 → 156 | 114 → 87 | 191 → 160 |
| Page load, ms | 2850 → 2678 | 2692 → 2488 | 4527 → 4389 | 2259 → 1050 |
| Open the reader, M instructions | 465 → 194 | 640 → 181 | 68 → 62 | 296 → 78 |
| Memory, MiB | 109 → 99 | 107 → 97 | 111 → 99 | 102 → 89 |

Starting the browser went from 461 to 369 million instructions.

Paperwhite screen, without limits, millions of instructions. The patched
binary lacks the fix for the rounding error at 1272 pixels, so "after" was
measured at 1274, which doesn't have the error:

| | Article | News | Forum | App | History |
| --- | --- | --- | --- | --- | --- |
| Page turn | 77 → 26 | 172 → 115 | 76 → 23 | 29 → 5 | 77 → 24 |
| Page load | 965 → 802 | 1081 → 1027 | 898 → 772 | 1890 → 1824 | 601 → 209 |
| Open the reader | 496 → 194 | 60 → 51 | 667 → 181 | 75 → 61 | 326 → 79 |

JavaScript compilers, Libra 2 screen, page load in millions of instructions,
median of 3. These are desktop V8 tiers. The launcher switched from
`--jitless` to `--no-turbofan`. Available tiers depend on the CPU.

| | Interpreter only | + Sparkplug | + Maglev | + TurboFan |
| --- | --- | --- | --- | --- |
| App | 1839 | 1565 | 1428 | 1431 |
| SPA | 2028 | 1727 | 1494 | 1512 |

Page turns cost the same. With a tenth of a core and 300 MB, the app went from
4569 to 3946 ms and the SPA from 6119 to 5629 ms, with less than 1 MiB difference in dirty memory.

Tried without a gain worth having: V8's heap and garbage collector flags, one
raster thread, grayscale text antialiasing, no spare renderer, smaller tile
memory budgets, no BackupRefPtr, and `content-visibility` on every row or line
instead of blocks (page turns cost 2.4 times as much).
