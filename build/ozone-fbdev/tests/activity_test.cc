// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "ui/ozone/platform/fbdev/eink_activity.h"

#include <cassert>

int main() {
  using namespace std::chrono_literals;
  using State = ui::EinkActivity::State;
  ui::EinkActivity activity(false);
  const auto start = ui::EinkActivity::Clock::now();
  ui::EinkActivity small(true);
  assert(small.FramesPerSecond(start) == 3);
  small.Scroll(start);
  assert(small.FramesPerSecond(start + 333ms) == 6);
  assert(small.FramesPerSecond(start + 350ms) == 3);
  assert(activity.Get(start) == State::kReading);
  activity.SetLoading(true);
  assert(activity.Get(start) == State::kLoading);
  assert(activity.FramesPerSecond(start) == 5);
  activity.Scroll(start);
  assert(activity.Get(start + 200ms) == State::kScrolling);
  assert(activity.FramesPerSecond(start + 200ms) == 8);
  activity.Scroll(start + 250ms);
  assert(activity.Get(start + 500ms) == State::kScrolling);
  assert(activity.Get(start + 600ms) == State::kLoading);
  activity.SetLoading(false);
  assert(activity.Get(start + 600ms) == State::kReading);
  // Typed text shows at a higher rate on every device, but a finger that moves
  // the page or presses a button goes first.
  small.Type(start + 500ms);
  assert(small.Get(start + 500ms) == State::kTyping);
  assert(small.FramesPerSecond(start + 1999ms) == 10);
  assert(small.FramesPerSecond(start + 2000ms) == 3);
  small.Scroll(start + 600ms);
  assert(small.Get(start + 600ms) == State::kScrolling);
  assert(small.Get(start + 1000ms) == State::kTyping);
  small.Tap(start + 1000ms);
  assert(small.Get(start + 1000ms) == State::kTapping);
  // A tap is answered fast, also while the page loads or scrolls, and for as
  // long as two frames at the low-memory rate.
  activity.SetLoading(true);
  activity.Scroll(start + 1000ms);
  activity.Tap(start + 1000ms);
  assert(activity.Get(start + 1000ms) == State::kTapping);
  assert(activity.Get(start + 1667ms) == State::kTapping);
  assert(activity.FramesPerSecond(start + 1667ms) == 8);
  assert(activity.Get(start + 1700ms) == State::kLoading);
  // A finger that moves a little on a button still gets the fast answer.
  activity.SetLoading(false);
  activity.Tap(start + 2000ms);
  activity.Scroll(start + 2000ms);
  assert(activity.Get(start + 2000ms) == State::kTapping);
  // A finger that moves the page is told apart from a page turned by a button,
  // which must stay clean even right after a drag.
  small.Drag(start + 5000ms);
  assert(small.Get(start + 5349ms) == State::kDragging);
  assert(small.FramesPerSecond(start + 5000ms) == 6);
  small.TurnPage(start + 5100ms);
  assert(small.Get(start + 5100ms) == State::kScrolling);
  // Turning the page with a toolbar button is a scroll, not a tap: the page
  // must not be drawn with the fast waveform, even if its frame comes late.
  activity.TurnPage(start + 2000ms);
  assert(activity.Get(start + 2000ms) == State::kScrolling);
  assert(activity.Get(start + 2400ms) == State::kReading);
}
