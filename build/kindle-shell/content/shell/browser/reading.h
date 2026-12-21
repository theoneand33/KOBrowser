// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CONTENT_SHELL_BROWSER_READING_H_
#define CONTENT_SHELL_BROWSER_READING_H_

namespace content {

// Run in the embedder's isolated world. Copy visible text only, never markup,
// and keep the underlying document (including form state and scroll) intact.
inline constexpr char16_t kToggleReader[] = uR"JS(
(() => {
  if (globalThis.reader?.isConnected) {
    globalThis.reader.remove();
    globalThis.reader = null;
    return;
  }
  const article = document.querySelector('article') ||
                  document.querySelector('main, [role=main]') || document.body;
  if (!article) return;
  const text = article.innerText.trim();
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
})()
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
