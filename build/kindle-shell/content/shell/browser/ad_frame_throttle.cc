// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "content/shell/browser/ad_frame_throttle.h"

#include <memory>

#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/navigation_throttle_registry.h"
#include "content/public/browser/render_frame_host.h"
#include "content/shell/browser/kindle_browser_data.h"
#include "content/shell/common/ad_filter.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace content {

// static
void AdFrameThrottle::MaybeCreateAndAdd(NavigationThrottleRegistry& registry) {
  RenderFrameHost* parent = registry.GetNavigationHandle().GetParentFrame();
  if (parent && KindleBrowserData::Get()
                    ->settings()
                    .For(parent->GetMainFrame()->GetLastCommittedURL())
                    .block_ads) {
    registry.AddThrottle(std::make_unique<AdFrameThrottle>(registry));
  }
}

AdFrameThrottle::AdFrameThrottle(NavigationThrottleRegistry& registry)
    : NavigationThrottle(registry) {}

AdFrameThrottle::~AdFrameThrottle() = default;

NavigationThrottle::ThrottleCheckResult AdFrameThrottle::WillStartRequest() {
  RenderFrameHost* parent = navigation_handle()->GetParentFrame();
  return IsAdRequest(navigation_handle()->GetURL(),
                     parent->GetLastCommittedOrigin(),
                     parent->GetMainFrame()->GetLastCommittedOrigin())
             ? BLOCK_REQUEST_AND_COLLAPSE
             : PROCEED;
}

NavigationThrottle::ThrottleCheckResult AdFrameThrottle::WillRedirectRequest() {
  return WillStartRequest();
}

const char* AdFrameThrottle::GetNameForLogging() {
  return "AdFrameThrottle";
}

}  // namespace content
