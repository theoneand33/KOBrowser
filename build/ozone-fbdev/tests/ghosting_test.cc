// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "ui/ozone/platform/fbdev/fbdev_ghosting.h"

#include <cassert>

int main() {
  // Six full pages need a flash, and the count starts again after it.
  ui::Ghosting pages(100, 6);
  for (int i = 0; i < 5; ++i) {
    pages.Add(100);
  }
  assert(!pages.NeedsFlash());
  pages.Add(100);
  assert(pages.NeedsFlash());
  pages.Flashed();
  assert(!pages.NeedsFlash());

  // Typing alone takes long to get there.
  for (int i = 0; i < 100; ++i) {
    pages.Add(1);
  }
  assert(!pages.NeedsFlash());

  ui::Ghosting off(100, 0);
  off.Add(100000);
  assert(!off.NeedsFlash());
}
