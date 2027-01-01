// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "ui/ozone/platform/fbdev/fbdev_settling.h"

#include <algorithm>
#include <cassert>

// The part of gfx::Rect that is needed: a union ignores empty spans.
struct Span {
  int left = 0, right = 0;
  void Union(const Span& o) {
    if (left == right) {
      *this = o;
    } else if (o.left != o.right) {
      left = std::min(left, o.left);
      right = std::max(right, o.right);
    }
  }
  bool Contains(const Span& o) const {
    return left <= o.left && o.right <= right;
  }
  bool operator==(const Span&) const = default;
};

int main() {
  using ui::Cleanup;

  // A page drawn in its final quality is not drawn again, but still counts.
  ui::Settling<Span> page;
  page.Add({0, 100}, Cleanup::kNone);
  assert(page.cleanup() == Cleanup::kNone);
  assert(page.unclean() == Span());
  assert((page.changed() == Span{0, 100}));

  // A tap on the toolbar doesn't redraw the page below it.
  page.Add({0, 10}, Cleanup::kRedraw);
  page.Add({10, 100}, Cleanup::kNone);
  assert(page.cleanup() == Cleanup::kRedraw);
  assert((page.unclean() == Span{0, 10}));
  assert((page.changed() == Span{0, 100}));

  // A page drawn over all of it leaves nothing to redraw.
  page.Add({0, 100}, Cleanup::kNone);
  assert(page.cleanup() == Cleanup::kNone);
  assert(page.unclean() == Span());
  page.Add({0, 10}, Cleanup::kRedraw);

  // One flash covers everything unclean, whatever is drawn after it.
  page.Add({50, 60}, Cleanup::kFlash);
  page.Add({0, 5}, Cleanup::kRedraw);
  assert(page.cleanup() == Cleanup::kFlash);
  assert((page.unclean() == Span{0, 60}));

  // Drawing over it doesn't replace the flash.
  page.Add({0, 100}, Cleanup::kNone);
  assert(page.cleanup() == Cleanup::kFlash);
  assert((page.unclean() == Span{0, 60}));
}
