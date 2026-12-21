// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef UI_OZONE_PLATFORM_FBDEV_EINK_ACTIVITY_H_
#define UI_OZONE_PLATFORM_FBDEV_EINK_ACTIVITY_H_

#include <atomic>
#include <chrono>

namespace ui {

// KOBrowser composites in the browser process. The input and window threads
// publish activity to Viz without scheduling periodic work on an idle page.
class EinkActivity {
 public:
  using Clock = std::chrono::steady_clock;
  enum class State { kReading, kLoading, kScrolling };

  void SetLoading(bool loading) { loading_.store(loading); }
  void Scroll(Clock::time_point now = Clock::now()) {
    // Include the next frame even when the gesture ends between swaps.
    const auto until = now + std::chrono::milliseconds(350);
    scroll_until_.store(until.time_since_epoch().count());
  }
  State Get(Clock::time_point now = Clock::now()) const {
    if (now.time_since_epoch().count() < scroll_until_.load()) {
      return State::kScrolling;
    }
    return loading_.load() ? State::kLoading : State::kReading;
  }

  // Values match the stable libeink interface.
  int PageWaveform(Clock::time_point now = Clock::now()) const {
    switch (Get(now)) {
      case State::kScrolling:
        return 1;  // DU
      case State::kLoading:
        return 4;  // GL16
      case State::kReading:
        return 5;  // REAGL
    }
    return 0;
  }

  int FramesPerSecond(Clock::time_point now = Clock::now()) const {
    return Get(now) == State::kScrolling ? 8 : 5;
  }

 private:
  std::atomic<bool> loading_{false};
  std::atomic<Clock::rep> scroll_until_{0};
};

inline EinkActivity eink_activity;

}  // namespace ui

#endif  // UI_OZONE_PLATFORM_FBDEV_EINK_ACTIVITY_H_
