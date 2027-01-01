# Devices, settings and troubleshooting

## Tested devices

| Device | SoC / panel | Firmware | Notes |
| --- | --- | --- | --- |
| Kobo Libra 2 | i.MX6SLL, 1 core ~1 GHz, 512 MB, 1264x1680 8bpp (`mxc_epdc_fb`) | Linux 4.1.15, KOReader 2026.07.1 | The kernel has no `madvise()`: handled by the PartitionAlloc patch. |
| Kindle Paperwhite 2024 ("PaperWhite 6") | MediaTek, 1 GB, 1272x1696 8bpp | 5.20.2.0.1, Linux 5.15 | The touch panel reports only multitouch axes, and the system locale (`en_US.utf8`) breaks the bundled glibc's pattern matching: both handled. |

Other 32-bit ARM Kindles and Kobos should work: screen updates go through
FBInk, which supports their panels, and input is plain Linux evdev. If you try
one, please report how it went.

## How it starts and stops

`run.sh` on the device starts the browser in one of two modes:

* **`run.sh run [url]`**: used by the KOReader plugin. KOReader releases the
  touchscreen and buttons; `run.sh` starts the browser and freezes KOReader
  (`SIGSTOP`) until the browser exits, then wakes it (`SIGCONT`).
* **`run.sh launch [url]`**: used by NickelMenu, the Kindle launcher shortcut
  and KUAL. It takes the screen from the system UI and gives it back
  afterwards:
  * **Kobo**: Nickel and its helpers are frozen, not killed, so the return is
    instant. The screen image is saved first and put back on exit.
  * **Kindle**: the Pillow UI is disabled and the `awesome` window manager is
    frozen; both are restored on exit.

Either way the browser grabs the touchscreen exclusively, so whatever is
frozen underneath never sees your taps.

Memory: a frozen program keeps its memory (there is no swap). Measured on the
Kobo Libra 2: KOReader about 36 MB, Nickel about 110 MB plus about 23 MB for its
helpers. With either frozen, the browser has 290-390 MB available, which is
enough with `--renderer-process-limit=1`.

## Files on the device

| | Kobo | Kindle |
| --- | --- | --- |
| Browser | `/mnt/onboard/.adds/kobrowser` | `/mnt/us/kobrowser` |
| Profile (cookies, bookmarks, history, settings) | `.adds/kobrowser/profile` | `/var/local/kobrowser` (the USB drive can't lock files) |
| HTTP cache (4 MiB on tmpfs or ramfs with the low-memory profile, normally 8 MiB, 32 MiB otherwise) | `.adds/kobrowser/profile/cache` | `/var/tmp/kobrowser-cache` |
| Log | `/tmp/kobrowser.log` | `/var/tmp/kobrowser.log` |

Bookmarks, history and settings are plain JSON files in `<profile>/kindle/`.
The home page is also in `<profile>/kindle/home.txt`, which `run.sh` reads when
started without a URL.

## Settings for `run.sh`

Set these in the environment of `run.sh`, for example in the NickelMenu entry
or the Kindle shortcut script. The KOReader plugin passes the touch values
from KOReader's own device database.

| Variable | Default | |
| --- | --- | --- |
| `FBDEV_TOUCH_SWAP_XY` | auto | `1`/`0`: swap the touch axes. Auto: on Kobo, from FBInk's device data and the screen's rotation at startup; otherwise swap when the panel's orientation differs from the screen's. |
| `FBDEV_TOUCH_MIRROR_X`, `FBDEV_TOUCH_MIRROR_Y` | auto | `1`/`0`: mirror the touch axis. Auto: on Kobo, as above; otherwise off. |
| `FBDEV_WAVEFORM` | `reagl` | The waveform for page content: `reagl` (GL16 where unavailable, GLRC16 on color panels), `gl16`, `du` (fastest, but leaves ghosts of the previous page) or `auto` (controller choice). |
| `FBDEV_DRAG_WAVEFORM` | `page` on color panels, otherwise `du` | The waveform while a finger drags the page: `du` moves sooner, in black and white; `page` uses `FBDEV_WAVEFORM`, which is slower but leaves fewer ghosts. |
| `KOBROWSER_LOW_MEMORY` | auto | `1` enables the low-memory profile, `0` disables it. Automatic on Kobos reporting up to 512 MiB of RAM. |
| `FBDEV_PAGE_KEYS` | `normal` on Kobo | `reverse` swaps the two portrait page buttons, `off` disables them. |
| `FBDEV_SETTLE_MS` | `750` on low memory, otherwise `500` | after the screen has been still this long, refresh the changed area in full quality (on color panels, only what was drawn in black and white); `0` turns it off |
| `FBDEV_FLASH_SCREENS` | `6` | clear ghosting with a full-screen flash after this many screens' worth of changes (a scroll counts once), once the screen is still; lower flashes more often, `0` never. Needs `FBDEV_SETTLE_MS` above 0. |
| `FBDEV_GRAB_TOUCH` | `1` | `0`: don't take the touchscreen exclusively (testing only: the UI underneath also gets taps) |
| `FBDEV_DEBUG_INPUT` | unset | `1`: log every touch event to the log |
| `FBDEV_BAR` | unset | `1`: a minimal bar drawn by the platform layer (Close page / Keyboard / Exit), for builds without the toolbar |
| `KOBROWSER_SCALE` | `2` | device scale factor (zoom of the whole UI) |
| `KOBROWSER_DEBUG` | `0` | `1` starts the DevTools server on the device loopback interface, port 9222 |
| `KOBROWSER_FLAGS` | | extra Chromium command-line flags |
| `KOBROWSER_PROFILE` | see above | profile directory |
| `KOBROWSER_PRELOAD` | | a library to preload (debugging, see `tools/`) |

## Reading and performance

On the Libra 2, launch from KOReader when possible to leave more RAM free.
The low-memory profile targets 3 frames per second, 6 while scrolling and 10
while typing.
Other configurations target 5 and 8 respectively. The two hardware buttons
turn 90% of a page, just like the toolbar chevrons.

If available system memory drops below 64 MiB, KOBrowser asks Chromium to
release caches. Below 32 MiB it requests more aggressive cleanup and shows
a warning. Close the page or disable images if the warning persists.
Pressure changes and available KiB appear in the browser log.

Keyboard highlights go straight to the display. The browser asks sites for
reduced motion and transparency, suppresses CSS animations and transitions,
displays still images and keeps the cursor steady. Sites that depend on
animation events may behave differently.

**Lite Mode** defaults to on with the low-memory profile. Saved preferences
take precedence. Enable it in **Browser settings** to use local
fonts. It also defers ordinary images until they approach the
viewport when JavaScript is enabled. Explicit eager loading still works.
If a site loses icons, turn Lite Mode off and reload it.

**Block ads and trackers** is on by default. If a site stops working or asks you
to turn off your ad blocker, open **Browser settings** from that site, choose
**Use separate settings for this site** and turn it off there. The list is part
of the release and is updated with it. Ads that a site serves from its own
domain, such as YouTube's, are not blocked.

JavaScript, image and ad exceptions apply to the exact host, including subdomains
only when separately configured.

**Reader mode** displays visible text from the first article, main section or
page body. Links and images stay on the original page. Choose **Reader mode**
again to return. The page buttons scroll the document, the reader or, in web
apps, the panel in the middle of the screen.

**Text view (reload on Back)** is available with the low-memory profile.
It opens the extracted text in a separate, script-free document so Chromium
can release the original page. Back reloads the site and may lose form entries
or the scroll position. Use Reader mode when keeping the page intact matters.
Empty or oversized extracts fall back to Reader mode.

## Troubleshooting

**An update doesn't install.** It is installed when the browser starts. If that
fails, the browser doesn't start, the log has the error and the next start tries
again. If it keeps failing, delete the `update` folder in the browser's folder and
install the release over USB.

**Nothing reacts to touch.** Check the log for
`fbdev: touchscreen /dev/input/eventN` and `fbdev: grabbed`. If neither
appears, the panel wasn't recognised; run with `FBDEV_DEBUG_INPUT=1` and open
an issue with the log and the output of `cat /proc/bus/input/devices`.

**Taps land in the wrong place.** Set `FBDEV_TOUCH_SWAP_XY`,
`FBDEV_TOUCH_MIRROR_X` and `FBDEV_TOUCH_MIRROR_Y`.

**Ghosting or smearing.** Lower `FBDEV_FLASH_SCREENS`, for example to `2`, or try
`FBDEV_WAVEFORM=gl16`. If it happens while you drag the page, set
`FBDEV_DRAG_WAVEFORM=page` (the default on color panels). For more speed and more ghosting, `FBDEV_WAVEFORM=du`.

**The browser closes right after starting.** Usually memory: close other apps
(and on a Kobo started from NickelMenu, Nickel's 110 MB stay in use). The log
ends with the reason.

**Pages with scripts crash.** Start with `KOBROWSER_FLAGS=--js-flags=--jitless`,
which turns off JavaScript compilation (and WebAssembly). If that helps, open an
issue with the log.

**Kindle: database lock warnings in the log** (`leveldb ... LOCK`). Known,
harmless for browsing; some site data may not persist between sessions.

## Known limitations

* No video or audio (codecs are not built in), no PDF viewer, no downloads,
  no printing.
* Portrait only. The KOReader plugin switches to portrait while the browser
  runs.
* The power button and sleep aren't handled: exit the browser before putting
  the device to sleep.
* Script-heavy sites are still slow on these CPUs.
* One popup at a time. The covered page freezes until the popup closes.
  Further windows may be blocked or open in the current popup.
