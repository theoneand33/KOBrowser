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
  assert(activity.PageWaveform(start) == 5);
  activity.SetLoading(true);
  assert(activity.Get(start) == State::kLoading);
  assert(activity.FramesPerSecond(start) == 5);
  assert(activity.PageWaveform(start) == 4);
  activity.Scroll(start);
  assert(activity.Get(start + 200ms) == State::kScrolling);
  assert(activity.FramesPerSecond(start + 200ms) == 8);
  assert(activity.PageWaveform(start + 200ms) == 1);
  activity.Scroll(start + 250ms);
  assert(activity.Get(start + 500ms) == State::kScrolling);
  assert(activity.Get(start + 600ms) == State::kLoading);
  activity.SetLoading(false);
  assert(activity.Get(start + 600ms) == State::kReading);
  // A tap is answered fast, also while the page loads or scrolls, and for as
  // long as two frames at the low-memory rate.
  activity.SetLoading(true);
  activity.Scroll(start + 1000ms);
  activity.Tap(start + 1000ms);
  assert(activity.Get(start + 1000ms) == State::kTapping);
  assert(activity.Get(start + 1667ms) == State::kTapping);
  assert(activity.PageWaveform(start + 1667ms) == 1);
  assert(activity.FramesPerSecond(start + 1667ms) == 8);
  assert(activity.Get(start + 1700ms) == State::kLoading);
}
