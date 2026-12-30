// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CONTENT_SHELL_RENDERER_AD_BLOCKER_H_
#define CONTENT_SHELL_RENDERER_AD_BLOCKER_H_

#include "content/public/renderer/render_frame_observer.h"

namespace content {

// Blocks the requests of a frame's documents to ad and tracker hosts and hides
// the boxes that pages reserve for ads, when WebPreferences::block_ads is set.
// The frames that ads load in are blocked by AdFrameThrottle.
class AdBlocker : public RenderFrameObserver {
 public:
  explicit AdBlocker(RenderFrame* frame);
  ~AdBlocker() override;

 private:
  // RenderFrameObserver implementation.
  void OnDestruct() override;
  void DidCreateNewDocument() override;
  void DidCreateDocumentElement() override;
};

}  // namespace content

#endif  // CONTENT_SHELL_RENDERER_AD_BLOCKER_H_
