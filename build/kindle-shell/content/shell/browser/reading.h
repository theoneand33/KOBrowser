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
  if (separate) {
    // Keep data URLs below Chromium's 2 MiB limit after base64 encoding.
    // Fall back to the overlay for long articles rather than truncate them.
    if (text && text.length <= 450000) {
      const body = document.createElement('div');
      body.textContent = text;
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
  reader.textContent = text || 'No article text found. Tap Reader mode again to return.';
  document.body.append(reader);
  reader.showModal();
  reader.addEventListener('close', () => reader.remove(), {once:true});
  globalThis.reader = reader;
})
)JS";

// Leave a couple of lines visible for orientation.
inline constexpr char16_t kTurnPage[] = uR"JS(
(direction => {
  const target = globalThis.reader?.isConnected ? globalThis.reader :
      document.scrollingElement;
  if (target) target.scrollBy({top:direction * Math.round(target.clientHeight * 0.9),
                               behavior:'instant'});
})
)JS";

}  // namespace content

#endif  // CONTENT_SHELL_BROWSER_READING_H_
