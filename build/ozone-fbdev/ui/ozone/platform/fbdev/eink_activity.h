// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef UI_OZONE_PLATFORM_FBDEV_EINK_ACTIVITY_H_
#define UI_OZONE_PLATFORM_FBDEV_EINK_ACTIVITY_H_

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <string_view>

namespace ui {

inline bool LowMemoryProfile() {
  static const bool enabled = [] {
    const char* value = std::getenv("KOBROWSER_LOW_MEMORY");
    return value && std::string_view(value) == "1";
  }();
  return enabled;
}

// KOBrowser composites in the browser process. The input and window threads
// publish activity to Viz without scheduling periodic work on an idle page.
class EinkActivity {
 public:
  using Clock = std::chrono::steady_clock;
  enum class State { kReading, kLoading, kScrolling, kTapping };

  explicit EinkActivity(bool low_memory = LowMemoryProfile())
      : normal_fps_(low_memory ? 3 : 5), scroll_fps_(low_memory ? 6 : 8) {}

  void SetLoading(bool loading) { loading_.store(loading); }
  void Scroll(Clock::time_point now = Clock::now()) {
    // Include the next frame even when the gesture ends between swaps.
    const auto until = now + std::chrono::milliseconds(350);
    scroll_until_.store(until.time_since_epoch().count());
  }
  // A toolbar button or menu changed in answer to a finger.
  void Tap(Clock::time_point now = Clock::now()) {
    // The change is drawn up to two frames later: one to reach the next frame,
    // one more while the page in the same window is busy. At 3 Hz: 667 ms.
    const auto until = now + std::chrono::milliseconds(700);
    tap_until_.store(until.time_since_epoch().count());
  }
  State Get(Clock::time_point now = Clock::now()) const {
    if (now.time_since_epoch().count() < tap_until_.load()) {
      return State::kTapping;
    }
    if (now.time_since_epoch().count() < scroll_until_.load()) {
      return State::kScrolling;
    }
    return loading_.load() ? State::kLoading : State::kReading;
  }

  // Values match the stable libeink interface.
  int PageWaveform(Clock::time_point now = Clock::now()) const {
    switch (Get(now)) {
      case State::kTapping:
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
    const State state = Get(now);
    return state == State::kScrolling || state == State::kTapping
               ? scroll_fps_
               : normal_fps_;
  }

 private:
  const int normal_fps_;
  const int scroll_fps_;
  std::atomic<bool> loading_{false};
  std::atomic<Clock::rep> scroll_until_{0};
  std::atomic<Clock::rep> tap_until_{0};
};

inline EinkActivity eink_activity;

}  // namespace ui

#endif  // UI_OZONE_PLATFORM_FBDEV_EINK_ACTIVITY_H_
