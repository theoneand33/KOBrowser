// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CONTENT_SHELL_BROWSER_AD_FRAME_THROTTLE_H_
#define CONTENT_SHELL_BROWSER_AD_FRAME_THROTTLE_H_

#include "content/public/browser/navigation_throttle.h"

namespace content {

// Blocks frames that load an ad or tracker and removes them from the layout.
// Blink's request filter (AdBlocker) doesn't see navigations.
class AdFrameThrottle : public NavigationThrottle {
 public:
  // Adds a throttle if the navigation is in a frame of a page on which the
  // settings block ads.
  static void MaybeCreateAndAdd(NavigationThrottleRegistry& registry);

  explicit AdFrameThrottle(NavigationThrottleRegistry& registry);
  ~AdFrameThrottle() override;

  // NavigationThrottle implementation.
  ThrottleCheckResult WillStartRequest() override;
  ThrottleCheckResult WillRedirectRequest() override;
  const char* GetNameForLogging() override;
};

}  // namespace content

#endif  // CONTENT_SHELL_BROWSER_AD_FRAME_THROTTLE_H_
