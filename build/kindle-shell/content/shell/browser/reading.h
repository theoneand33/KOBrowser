// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CONTENT_SHELL_BROWSER_READING_H_
#define CONTENT_SHELL_BROWSER_READING_H_

namespace content {

// Run in the embedder's isolated world. Copy visible text only, never markup,
// then either return a standalone document or toggle the in-page overlay.
inline constexpr char16_t kReader[] = uR"JS(
(separate => {
  if (!separate && globalThis.reader?.isConnected) {
    globalThis.reader.remove();
    globalThis.reader = null;
    return;
  }
  const article = document.querySelector('article') ||
                  document.querySelector('main, [role=main]') || document.body;
  if (!article) return;
  const text = article.innerText.trim();
  // Chromium lays out one block at a time, so a long article in a single
  // block takes seconds to open. Split it at line ends into blocks of a few
  // screens and let the ones out of view wait. The height guess only affects
  // the scroll bar: a block is measured before it comes into view.
  const fill = (parent, text) => {
    const lines = text.split('\n');
    for (let i = 0; i < lines.length;) {
      let part = '', rows = 0;
      do {
        part += lines[i];
        rows += 1 + lines[i].length / 50;
        if (++i < lines.length) part += '\n';
      } while (i < lines.length && part.length < 4000);
      const block = document.createElement('div');
      block.style.cssText = 'content-visibility:auto;contain-intrinsic-height:auto ' +
          Math.round(rows * 31) + 'px';
      block.textContent = part;
      parent.append(block);
    }
  };
  if (separate) {
    // Keep data URLs below Chromium's 2 MiB limit after base64 encoding.
    // Fall back to the overlay for long articles rather than truncate them.
    if (text && text.length <= 450000) {
      const body = document.createElement('div');
      fill(body, text);
      const html = '<!doctype html><meta charset=utf-8>' +
          '<meta http-equiv="Content-Security-Policy" content="default-src \'none\'; style-src \'unsafe-inline\'">' +
          '<title>Text view</title><style>body{margin:1em;font:20px/1.55 serif;' +
          'white-space:pre-wrap;overflow-wrap:anywhere}</style><body>' + body.innerHTML;
      if (new TextEncoder().encode(html).length <= 1500000) return html;
    }
    if (globalThis.reader?.isConnected) return;
  }
  const reader = document.createElement('dialog');
  reader.style.cssText = 'position:fixed;inset:0;margin:0;box-sizing:border-box;' +
      'max-width:none;max-height:none;width:100%;height:100%;padding:1em;' +
      'background:white;color:black;border:0;font:20px/1.55 serif;' +
      'white-space:pre-wrap;overflow-wrap:anywhere;overflow:auto';
  fill(reader, text || 'No article text found. Tap Reader mode again to return.');
  document.body.append(reader);
  reader.showModal();
  reader.addEventListener('close', () => reader.remove(), {once:true});
  globalThis.reader = reader;
})
)JS";

// Leave a couple of lines visible for orientation. Apps often scroll a panel
// and not the document, so turn the panel in the middle of the screen, and by
// the height that shows: a toolbar or reply box may float over its edges.
inline constexpr char16_t kTurnPage[] = uR"JS(
(direction => {
  const turn = (target, height) => {
    const top = direction * Math.round(height * 0.9);
    // Chats that follow new messages only let go when the user scrolls, which
    // they tell from input events. A page that handles the event scrolls itself.
    if (target.dispatchEvent(new WheelEvent('wheel',
            {deltaY:top, bubbles:true, cancelable:true, composed:true}))) {
      target.scrollBy({top, behavior:'instant'});
    }
  };
  if (globalThis.reader?.isConnected) {
    turn(globalThis.reader, globalThis.reader.clientHeight);
    return;
  }
  const page = document.scrollingElement;
  const x = innerWidth / 2;
  for (let e = document.elementFromPoint(x, innerHeight / 2);
       e && e !== page && e !== document.body; e = e.parentElement) {
    // Skip small boxes such as code samples, and panels already at their end.
    if (e.clientHeight < innerHeight / 2 ||
        !/auto|scroll/.test(getComputedStyle(e).overflowY) ||
        (direction < 0 ? e.scrollTop < 1 :
                         e.scrollTop + e.clientHeight > e.scrollHeight - 1)) {
      continue;
    }
    const shows = y => e.contains(document.elementFromPoint(x, y));
    const box = e.getBoundingClientRect();
    let top = Math.max(box.top, 0) + 1;
    let bottom = Math.min(box.bottom, innerHeight) - 1;
    while (top < innerHeight / 2 && !shows(top)) top += 8;
    while (bottom > innerHeight / 2 && !shows(bottom)) bottom -= 8;
    turn(e, bottom - top);
    return;
  }
  if (page) turn(page, page.clientHeight);
})
)JS";

}  // namespace content

#endif  // CONTENT_SHELL_BROWSER_READING_H_
