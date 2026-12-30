// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "content/shell/renderer/ad_blocker.h"

#include <string_view>
#include <utility>
#include <vector>

#include "content/public/renderer/render_frame.h"
#include "content/shell/common/ad_filter.h"
#include "third_party/blink/public/common/web_preferences/web_preferences.h"
#include "third_party/blink/public/platform/web_document_subresource_filter.h"
#include "third_party/blink/public/platform/web_security_origin.h"
#include "third_party/blink/public/platform/web_string.h"
#include "third_party/blink/public/platform/web_url.h"
#include "third_party/blink/public/web/web_document.h"
#include "third_party/blink/public/web/web_document_loader.h"
#include "third_party/blink/public/web/web_local_frame.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace content {

namespace {

// The containers of the largest ad networks. Pages often give them a fixed
// height, which would stay blank. Blink itself collapses blocked images and
// frames.
constexpr char kHideAdBoxes[] =
    "ins.adsbygoogle, [id^='div-gpt-ad'], [id^='google_ads_iframe_'], amp-ad, "
    "amp-embed[type='taboola'], .OUTBRAIN, [id^='taboola-'] "
    "{ display: none !important; }";

class AdRequestFilter : public blink::WebDocumentSubresourceFilter {
 public:
  AdRequestFilter(url::Origin document, url::Origin page)
      : document_(std::move(document)), page_(std::move(page)) {}

  LoadPolicy GetLoadPolicy(const blink::WebURL& url,
                           network::mojom::RequestDestination,
                           subresource_filter::ScopedRule*) override {
    return Policy(url);
  }
  LoadPolicy GetLoadPolicyForWebSocketConnect(
      const blink::WebURL& url) override {
    return Policy(url);
  }
  LoadPolicy GetLoadPolicyForWebTransportConnect(
      const blink::WebURL& url) override {
    return Policy(url);
  }

  // The list has no style rules; see kHideAdBoxes.
  void GetDomainSelectors(std::vector<std::string_view>&) override {}
  bool MaybeHasStyleRule(uint32_t) override { return false; }
  void GetSelectorsByClass(std::string_view,
                           uint32_t,
                           std::vector<std::string_view>&) override {}
  void GetSelectorsById(std::string_view,
                        uint32_t,
                        std::vector<std::string_view>&) override {}

  bool IsDryRun() override { return false; }
  uint64_t GetRulesetId() const override { return 0; }
  void ReportDisallowedLoad() override {}
  bool ShouldLogToConsole() override { return false; }

 private:
  LoadPolicy Policy(const blink::WebURL& url) const {
    return IsAdRequest(GURL(url), document_, page_) ? kDisallow : kAllow;
  }

  const url::Origin document_;
  const url::Origin page_;
};

}  // namespace

AdBlocker::AdBlocker(RenderFrame* frame) : RenderFrameObserver(frame) {}

AdBlocker::~AdBlocker() = default;

void AdBlocker::OnDestruct() {
  delete this;
}

void AdBlocker::DidCreateNewDocument() {
  if (!render_frame()->GetBlinkPreferences().block_ads) {
    return;
  }
  blink::WebLocalFrame* frame = render_frame()->GetWebFrame();
  // The loader takes ownership.
  frame->GetDocumentLoader()->SetSubresourceFilter(
      new AdRequestFilter(frame->GetSecurityOrigin(),
                          frame->Top()->GetSecurityOrigin()));
}

void AdBlocker::DidCreateDocumentElement() {
  if (render_frame()->GetBlinkPreferences().block_ads) {
    render_frame()->GetWebFrame()->GetDocument().InsertStyleSheet(
        blink::WebString::FromUtf8(kHideAdBoxes), nullptr,
        blink::WebCssOrigin::kUser);
  }
}

}  // namespace content
