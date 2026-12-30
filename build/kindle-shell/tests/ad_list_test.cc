// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// The real list blocks the big networks and spares what ordinary pages need.

#include "content/shell/common/ad_hosts.h"

#include <cassert>

int main() {
  auto blocked = [](const char* host, const char* path = "/") {
    return content::IsAdHost(host, path, "news.example", "news.example");
  };
  for (const char* host :
       {"doubleclick.net", "securepubads.g.doubleclick.net", "adnxs.com",
        "www.google-analytics.com", "www.googletagmanager.com",
        "connect.facebook.net", "cdn.taboola.com", "static.criteo.net",
        "static.hotjar.com"}) {
    assert(blocked(host));
  }
  for (const char* host :
       {"fonts.googleapis.com", "ajax.googleapis.com", "fonts.gstatic.com",
        "www.google.com", "www.youtube.com", "i.ytimg.com",
        "cdnjs.cloudflare.com", "challenges.cloudflare.com", "cdn.jsdelivr.net",
        "unpkg.com", "code.jquery.com", "upload.wikimedia.org",
        "en.wikipedia.org", "github.githubassets.com", "s3.amazonaws.com",
        "js.stripe.com", "hcaptcha.com", "app.t3.codes"}) {
    assert(!blocked(host));
  }
}
