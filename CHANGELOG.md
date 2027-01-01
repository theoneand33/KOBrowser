# Changelog

## [Unreleased]

## [0.1.14] - 2027-01-02

### Keyboard
* Left and right arrow keys move the cursor in the text. The space bar is shorter
  to make room for them.

### Browser
* The page up and down arrows on the toolbar can be hidden: **Menu → Browser
  settings → Toolbar**. The address box gets their space. The Kobo's own page
  buttons keep working.

### E-ink
* Color screens flash less after the page stops moving (#2). The page is already
  drawn in full quality there, so only what a tap or typing drew in black and
  white is redrawn. The full-screen flash that clears ghosting, after every six
  screens' worth of changes, stays. Not tested on a device yet. Black and white
  screens are unchanged.

## [0.1.13] - 2027-01-01

### E-ink
* Color screens, such as the Kindle Colorsoft and Kobo Libra Colour, should show
  less ghosting (#2). Pages are drawn with a waveform made for color, and dragging
  no longer switches to black and white. The page moves in fewer steps under the
  finger there. Not tested on a device yet. Black and white screens are unchanged.

## [0.1.12] - 2026-12-31

### Browser
* The X that clears the address box is now at the right of the box.
* Websites are asked to avoid see-through and blurred backgrounds
  (`prefers-reduced-transparency`). Not every site supports this.
* A much better ad blocker. It blocks about 100,000 ad and tracker domains instead
  of 10, now also blocks ads in frames, and closes the gaps ads leave.
* **Block ads and trackers** is now its own setting instead of a part of Lite Mode.
  It is on by default and can be turned off for one site.

## [0.1.11] - 2026-12-30

### E-ink
* Typed letters appear sooner on every site. They use the fast waveform and no
  longer wait for the slow page rate or for the key to finish flashing.
* Dragging the page with a finger updates about twice as often, in black and
  white. The page is redrawn cleanly, with a short flash, when it stops. The page
  buttons draw as before.

### Browser
* The on-screen keyboard has a number row above the letters. It is a quarter
  taller, so the letter keys keep their size.
* The website no longer shows through between the keys. The keyboard area flashes
  once when the keyboard opens, to clear what was there.
* An X at the left of the address box clears it and opens the keyboard.
* Fixed the browser seeming frozen when a page can't load because the internet
  connection is lost. The pages in the menu, such as Browser settings, open even
  while another page is still waiting for the network.
* The reload button stops the page while it is loading.
* **Go home** in the menu opens the home page chosen in Browser settings.
* Updates without a computer: **Check for updates** in the menu finds, downloads
  and installs new releases. Bookmarks, settings and logins are kept. This version
  itself still has to be installed over USB.

## [0.1.10] - 2026-12-30

### E-ink
* Less ghosting and blurred text when scrolling and turning pages (#2). Pages
  are drawn with the REAGL waveform again, as in 0.1.0, instead of a faster black
  and white one while scrolling. Each update takes slightly longer.
* The screen flashes once in a while, when it is still, to clear what ghosting is
  left. `FBDEV_FLASH_SCREENS` sets how often; `0` turns it off.

## [0.1.9] - 2026-12-30

### Speed and memory
* Pages need much less memory while they load, app.t3.codes about half. Freed
  memory was held back by a Chromium test setting. On 512 MB devices this could
  end the page and leave it blank.

### Upgrading
* Data that sites keep on the device is reset once, because it is stored in
  another format. You may have to sign in again.

## [0.1.8] - 2026-12-30

### Browser
* Logins last: cookies are now saved. They used to be lost whenever the
  browser closed.
* The page buttons, on the toolbar and on the Kobo, work in web apps that
  scroll a panel instead of the page, such as app.t3.codes. They stay where
  you turned to while a chat is receiving a reply.

### Speed and memory
* Large web apps open faster from the second time on: their files and compiled
  scripts are kept on the drive. Before, files over 512 KB were downloaded and
  compiled again every time on low-memory devices.

## [0.1.7] - 2026-12-29

### Browser
* Fixed upside-down taps on Kobos launched from NickelMenu. Versions 0.1.3 to
  0.1.6 were packaged with an older browser binary, so the touch, blank-page
  and JavaScript changes listed for them in the browser itself were missing.
  They are included now.

## [0.1.6] - 2026-12-29

### Browser
* Fixed taps landing in the opposite corner on the Kobo Libra 2 when
  launched from NickelMenu in portrait. Landscape mapping is unchanged.

## [0.1.5] - 2026-12-28

### Browser
* If a website's renderer exits while you're reading, KOBrowser now tries
  to reload the page once instead of leaving it blank. It skips pages
  that would resubmit a form.

## [0.1.4] - 2026-12-28

### Speed and memory
* Script-heavy sites load faster: JavaScript is now compiled on the device
  instead of only interpreted.

### Browser
* Fixed taps landing in the opposite corner on the Kobo Libra 2 when
  launched from NickelMenu in landscape.
* Enabled WebAssembly for sites that need it.

## [0.1.3] - 2026-12-25

### Browser
* Toolbar and menu buttons work when held for half a second or longer; such
  taps used to be ignored.
* Taps no longer land at the opposite end of the screen on Kobos started from
  NickelMenu (Elipsa 2E, Libra Colour, or any model held upside down).

### E-ink
* Toolbar buttons and the menu react faster: they use the fast waveform and go
  ahead of waiting page updates.

## [0.1.1] - 2026-12-23

### Browser
* Page up and down buttons on the toolbar; the Kobo page buttons do the same.
* Reader mode: shows the article as plain text.
* Lite Mode: local fonts, off-screen images load later, and requests to common
  ad and tracking domains are blocked. On by default on low-memory devices.
* JavaScript and images can be set per site.
* One popup at a time; the covered page freezes until it closes.

### E-ink
* The waveform follows what the browser is doing: fast while scrolling, better
  quality for reading.
* Panel updates no longer hold up input, and only changed areas are refreshed.
* Animations are suppressed.

### Speed and memory
* Faster page turns.
* Low-memory profile, automatic on Kobos with up to 512 MiB of RAM. It adds
  Text view, which lets the original page be released.
* The browser frees caches when memory runs short, and warns when it is very
  low.

### Launching
* An interrupted launch returns to the reader properly.

## [0.1.0] - 2026-12-01

First release. Chromium 158.0.8127.88 for jailbroken Kindles and Kobos.

### Browser
* Draws directly to the e-ink framebuffer (custom Ozone platform, no X11).
* Toolbar like the Kindle's own browser: back, forward, address/search box,
  reload, menu, exit.
* Menu: browser settings, bookmarks, bookmark this page, history, about,
  legal.
* Settings: home page, text size, JavaScript, images, mobile or desktop
  sites, clear cookies and cache, clear history.
* On-screen keyboard for web pages and the address box.
* Popup windows cover the page; back on their first page closes them.

### E-ink
* Screen updates through FBInk (libeink), one at a time with the REAGL
  waveform, and a full-quality refresh once the screen settles.

### Launching
* KOReader plugin (Kindle and Kobo): Tools → KOBrowser. KOReader is paused
  while the browser runs.
* Kindle: launcher shortcut (KPP Mods Apps tab, library) and KUAL entry.
* Kobo: NickelMenu entry. Nickel is paused, not restarted, so the return is
  instant.

### Tested on
* Kobo Libra 2
* Kindle Paperwhite 2024 (firmware 5.20.2)
