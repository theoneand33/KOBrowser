// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "ui/ozone/platform/fbdev/eink_activity.h"

#include <cassert>

int main() {
  using namespace std::chrono_literals;
  using State = ui::EinkActivity::State;
  ui::EinkActivity activity;
  const auto start = ui::EinkActivity::Clock::now();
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
}
