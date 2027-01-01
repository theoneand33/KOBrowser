# How it works

```
 ┌──────────────── content_shell (Chromium 158, armhf) ────────────────┐
 │  Blink + V8 (no TurboFan)      Views window: e-reader toolbar,      │
 │  one renderer process          menu, bookmarks/history/settings     │
 │            │                                │                       │
 │            └─────── software compositing ───┘                       │
 │                              │                                      │
 │   Ozone platform "fbdev" (build/ozone-fbdev)                         │
 │   ├─ surface: copy damaged rects to /dev/fb0 (BGRA → 8-bit gray)     │
 │   ├─ e-ink refresh: libeink (FBInk) one update at a time + settle    │
 │   ├─ input: evdev touchscreen (exclusive grab), keys                 │
 │   └─ on-screen keyboard, drawn straight to the framebuffer           │
 └──────────────────────────────────────────────────────────────────────┘
        ▲ started by run.sh (KOReader plugin, NickelMenu, Kindle launcher, KUAL)
```

## Why a custom Ozone platform

Chromium's Linux UI runs on an abstraction called Ozone, with platforms for
X11, Wayland, DRM and headless. The e-readers have none of these that suit a
browser: the Kindle runs an old X server whose UI would fight the browser, and
the Kobo has nothing but a framebuffer. So the project adds a small platform,
`fbdev`, of about 2,000 lines in `build/ozone-fbdev/ui/ozone/platform/fbdev/`.

It reuses the headless platform for windows and screens (`HeadlessWindow`,
`HeadlessScreen`), and adds:

* **Drawing** (`fbdev_surface_factory.cc`). Chromium composites in software
  into a canvas per window; on each frame the damaged rectangle is copied to
  the memory-mapped framebuffer at the window's position, converting to the
  panel's format (8-bit gray on both tested devices, 16 and 32 bpp are also
  handled). On ARM with NEON the grayscale conversion processes eight pixels
  at a time, with the same weights for the remaining pixels. The 8-bit path
  compares blocks of up to 64 pixels with a copy of the screen in ordinary
  memory and writes only the changed ones to the framebuffer, whose memory is
  uncached and slow to read. After the first swap, only the bounds of changed
  blocks need a panel refresh. When the screen settles, anything another
  process drew over it is repaired from the copy.
* **E-ink refresh** (same file). Copying pixels doesn't change an e-ink
  screen; the panel controller must be told to update a region, with a chosen
  waveform. That goes through `libeink`, a tiny library made from
  [FBInk](https://github.com/NiLuJe/FBInk), which knows the refresh ioctls of
  every Kindle and Kobo generation:
  * The fbdev VSync provider reports 5 Hz to the software compositor, or
    8 Hz during scrolling and after a tap on the toolbar or menu. The low-memory profile uses 3 and 6 Hz. Typing on the on-screen keyboard uses 10 Hz. It adds no idle timer. The in-process compositor
    shares loading and scrolling state with the shell and input handler.
  * Typed text uses the fast DU waveform, like the keys, and is cleaned up when
    the screen settles. The worker doesn't wait after a fast update, so a key's
    flash doesn't hold up its letter.
  * One background worker sends each update and waits for the panel to
    finish it (`eink_wait`). This keeps driver calls off the input thread
    and prevents a key press from replacing the completion marker of a page
    update. Pending changes merge by refresh mode. Fast updates (keys, taps on the
    toolbar and menu) go first, but alternate with any others that wait.
  * While a finger drags the page, DU shows the movement at about twice the
    rate, and the area is redrawn with a flash once it settles. Not on color
    panels, where black and white frames leave the old page visible: they use the
    page waveform here too.
  * On color (Kaleido) panels libeink replaces REAGL with GLRC16, and GC16 with
    GCC16 when flashing. These are made for the color filter and sent as full
    updates.
  * Other page content uses REAGL (GL16 where unavailable), also when a button
    turns the page. DU
    is faster but only reaches black and white: the old page would stay visible
    wherever the new one is gray.
  * Once the screen has been still for 500 ms (750 ms on low memory), the area that changed gets one
    high-quality GC16 refresh. The panel skips pixels whose value stays the same,
    so this can't remove every ghost. After six screens' worth of changes (a scroll
    counts once, however many frames it drew), that refresh covers the whole screen and flashes, which does.
    Color panels already drew the page in its final quality with GLRC16, so there
    only the area drawn with DU gets the GC16 refresh, unless the page has drawn
    over it since. A drag doesn't end with a flash there. The flash after six
    screens stays.
  * Keyboard keys, toolbar buttons and the menu use the fast DU waveform, as does
    anything else drawn within 700 ms of a tap on them, except a page turn.
* **Input** (`ozone_platform_fbdev.cc`). Chromium's own evdev code reads the
  touchscreen; the platform lists `/dev/input/event*` itself (Chromium's
  scanner relies on `fnmatch`, which the Kindle's locale breaks), maps touch
  coordinates to the screen (axis swap and mirroring per device and
  screen rotation, which libeink gets from FBInk on Kobo), and
  delivers events to the topmost window, so menus and dropdowns get their
  taps. The touchscreen is grabbed exclusively (`EVIOCGRAB`), so the frozen
  system UI underneath doesn't react too.
* **Windows**. Pages always fill the screen minus the keyboard, whatever size
  content_shell asks for. Popups (menus, `<select>` dropdowns) are drawn at
  their own positions, and the area under a closed popup is repainted.
* **On-screen keyboard** (`fbdev_keyboard.cc`). It appears when a text field
  gets focus (Chromium's input method reports the text input type). It is
  drawn with Skia straight into the framebuffer, below the shrunk browser
  window. Window frames are clipped so they can't paint over it. Opening it
  flashes its area once, or a ghost of the page would stay visible in the gray
  between the keys. Typing goes
  to the focused field through Chromium's input method API; Backspace,
  Enter and the arrows are sent as key events.

## The toolbar and pages

`build/kindle-shell/` replaces content_shell's own window layout
(`shell_platform_delegate_views.cc`) with a toolbar laid out like the
Kindle's built-in browser: back, forward, address box, page up and
down, reload (stop while a page loads), menu, exit. The
icons are drawn with Skia, so no icon font is needed. The menu is an opaque,
high-contrast popup; Chromium's own Views menus are translucent and shadowed,
which e-ink renders badly.

`kindle_browser_data.cc` keeps bookmarks, history and settings as JSON in the
profile. Their pages (bookmarks, history, settings, updates, about, legal) are plain
HTML files that work without JavaScript, because JavaScript can be switched
off in the settings. They act through links and forms: a URL such as
`bookmarks.html?del=3` runs the command when it loads, then the page is shown
again without it. The profile task runner generates and writes these pages
from snapshots and only rewrites changed data files. It skips navigation
if the user has already navigated away.

Reader mode and page turns run in an isolated world. The reader copies plain
text into a dialog and leaves the original document in place. It splits the
text into blocks of about 4,000 characters with `content-visibility: auto`, so
only the blocks near the screen are laid out. The bookmarks and history pages
do the same with lists of 20 entries. Text view
instead navigates to a bounded data URL with escaped text and a restrictive
content security policy. Back uses Chromium navigation history. The Kobo
page keys (Linux 193/194, F23/F24) use the toolbar's page-turn handler. It
scrolls the panel in the middle of the screen if there is one, by the height
left visible under floating boxes, and sends a wheel event first, because
chats keep jumping to the newest message until the user scrolls.

Settings take effect as follows:
* **Text size**: Chromium's default zoom level.
* **JavaScript and images**: Blink preferences, with exact host overrides
  applied on navigation and redirects.
* **Lite Mode**: sets Blink's data saver preference and disables downloadable
  fonts. The Chromium patch checks data saver in the speculative scanner and
  lazy image loader.
* **Block ads and trackers**: a Blink preference added by
  `build/patches/ad_blocker.patch`, with the same per-host overrides.
* **Page up and down arrows**: every open window shows or hides them on Save.
* **Mobile sites**: an Android-style user agent applied per navigation.

## Ad blocker

`build/adblock/hosts.txt` lists domains to block and exceptions: sites on which
a domain is allowed, and folders or files that are allowed everywhere. `bun build/adblock/update.ts` refreshes it from EasyList and
EasyPrivacy; run it before a release. It keeps the rules that block a whole
domain. Rules for paths need a rule engine with far more memory and time per
request, and are left out.

When Chromium is patched, `generate.py` turns the list into a sorted table of
hashes that is compiled in (0.8 MB). A lookup is a few binary searches. The table is
constant, so processes share its pages and the kernel can drop them.

`IsAdRequest()` (`ad_filter.cc`) decides for both places that block:
* **`AdBlocker`** (renderer) installs Blink's own subresource filter for each
  document, which covers the scripts, images, requests and WebSockets of pages.
  Blink collapses blocked images. A style sheet hides the boxes of the largest
  ad networks. Requests made by workers are not filtered.
* **`AdFrameThrottle`** (browser process) blocks and collapses frames, whose
  navigations the renderer's filter doesn't see.

A listed site works when it is opened itself, but listed subdomains of the
page's own site, which often are disguised trackers, are blocked.

## Updates

**Check for updates** works in two halves, because the files of a running
browser can't be replaced:

* **The browser** (`app_updater.cc`) reads `SHA256SUMS` of the latest GitHub
  release, whose file names carry the version (`release.h`). It downloads the
  zip for the device to `update/` in its own folder, checks it against that
  hash, unpacks it to `update/new/` and writes `update/ready` last. It only
  contacts GitHub when the user opens the page or taps a button on it.
* **`run.sh`** (`install_update`) copies the new files into place before it starts
  the browser, then runs the new `run.sh`. The unpacked release stays until
  every copy is on the drive, so an interrupted or failed installation is
  repeated at the next start; until it succeeds the browser doesn't start. An
  unfinished download is deleted. **Restart
  now** leaves `update/restart`, so `run.sh` starts again when the browser exits.

HTTPS vouches for the source. The hash comes from the same release, so it only
catches damaged downloads, and the build attestation is not checked. The
launchers (NickelMenu entry, KUAL extension, Kindle shortcut) are not updated,
since they are where users put settings for `run.sh`.

## Other patches

* **E-reader performance**: `build/patches/eink.patch` adjusts Chromium's
  low-end decoded image budget to 12 MiB, caps popups, suppresses motion
  and enables the Lite Mode hooks. The launcher disables the back-forward
  cache and enables DevTools only on request.
* **Low-memory profile**: `build/patches/software_images.patch` limits the
  software image cache to an 8 MiB locked-image budget and a target of 64
  entries. In-use images and decoding scratch buffers can exceed those limits.
  Lite Mode caps lazy media prefetch at 384 CSS pixels above and below the
  viewport. Explicit eager image requests are unchanged.
  Browser-side pressure notifications use Linux MemAvailable with 16 MiB of
  hysteresis. Sampling runs off the UI thread at navigation, every two seconds
  during activity or pressure and every eight seconds while idle.

* **Compositing**: `build/patches/software_compositor.patch` makes a full-page
  redraw copy raster tiles instead of filtering them. Chromium's projection
  arithmetic is off by a rounding error at some screen widths (1272 pixels,
  the Paperwhite's, is one), and Skia's direct copy of part of a bitmap is an
  opt-in, which the patch turns on for ARM. The launcher also makes tiles as
  wide as the screen. See [`bench/`](../bench/README.md) for measurements.
* **Storage service in the browser process**:
  `build/patches/storage_in_process.patch`. Chromium gives it a process of its
  own when there is a profile folder to confine it to, but the browser runs
  without a sandbox and memory is short.
* **Cookies and HTTP cache on the drive**:
  `build/patches/persistent_network.patch`. content_shell keeps both in
  memory, and a memory cache rejects files larger than an eighth of its size.
  V8's compiled code is only reused for scripts that are in the HTTP cache. The
  shell also asks Blink to save that code on the first visit, not the second.
  The launcher turns off `BackgroundResourceFetch`, with which module scripts
  never found their saved code.
* **PartitionAlloc without `madvise()`**: the Kobo Libra 2 kernel is built
  without it. Where `madvise` fails with `ENOSYS`, discarded memory is
  replaced with fresh anonymous pages instead, which has the same effect.
  Fresh pages aren't executable, so on such kernels V8 doesn't discard
  memory at all (`build/patches/jit_without_madvise.patch`): it would crash
  running compiled JavaScript or WebAssembly from them.
* **Multitouch-only touchscreens**: Chromium only counted a device as a
  touchscreen if it reported single-touch axes; the Kindle Paperwhite's panel
  reports only multitouch ones.

## Runtime

The zip contains the binary and a private runtime: the glibc loader and every
shared library the binary needs, taken from Debian bullseye. The devices'
own libraries are too old. `run.sh` starts the browser through that loader
(`lib/ld-linux-armhf.so.3 --library-path lib bin/content_shell`) with flags
tuned for these devices:
* single process for networking and GPU, one renderer process;
* V8 without TurboFan, its slowest compiler (`--no-turbofan`);
* low-end device mode;
* without Chromium's field trial test configuration
  (`--disable-field-trial-config`), which unbranded builds apply by default.
  Its PartitionAlloc quarantine held freed memory until the running task ended:
  opening app.t3.codes peaked at about 370 MB instead of 180 MB;
* no smooth scrolling;
* device scale factor 2.

It also writes a fontconfig file that maps the generic font families to the
fonts KOReader ships (Noto Sans, Noto Serif, Droid Sans Mono, Noto CJK),
because the devices have no system font configuration.
