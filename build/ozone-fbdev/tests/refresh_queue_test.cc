// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "ui/ozone/platform/fbdev/fbdev_refresh_queue.h"

#include <cassert>

// The span is all the queue needs from gfx::Rect.
struct Span {
  int left, right;
  void Union(const Span& o) {
    left = std::min(left, o.left);
    right = std::max(right, o.right);
  }
};

int main() {
  using Mode = ui::RefreshMode;
  ui::RefreshQueue<Span> queue;

  // A tap goes before the page update that was already waiting.
  queue.Add({0, 100}, Mode::kAuto);
  queue.Add({10, 20}, Mode::kFast);
  assert(queue.Take().mode == Mode::kFast);

  // Continuous taps don't starve the page, whichever arrived first.
  queue.Add({10, 20}, Mode::kFast);
  assert(queue.Take().mode == Mode::kAuto);
  queue.Add({0, 100}, Mode::kAuto);
  assert(queue.Take().mode == Mode::kFast);
  queue.Add({10, 20}, Mode::kFast);
  queue.Add({0, 100}, Mode::kAuto);
  assert(queue.Take().mode == Mode::kAuto);
  assert(queue.Take().mode == Mode::kFast);
  assert(queue.empty());

  // With nothing else waiting, fast updates follow each other.
  queue.Add({10, 20}, Mode::kFast);
  assert(queue.Take().mode == Mode::kFast);

  // Updates of one mode merge; other modes keep their order.
  queue.Add({0, 5}, Mode::kFull);
  queue.Add({0, 5}, Mode::kAuto);
  queue.Add({8, 9}, Mode::kFull);
  const auto merged = queue.Take();
  assert(merged.mode == Mode::kFull);
  assert(merged.rect.left == 0 && merged.rect.right == 9);
  assert(queue.Take().mode == Mode::kAuto);
  assert(queue.empty());
}
