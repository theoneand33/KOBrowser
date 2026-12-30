// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// How rules apply, with the small list in ad_hosts.txt.

#include "content/shell/common/ad_hosts.h"

#include <cassert>

int main() {
  auto blocked = [](std::string_view host, std::string_view path = "/x.js",
                    std::string_view document = "www.news.example",
                    std::string_view site = "news.example") {
    return content::IsAdHost(host, path, document, site);
  };
  // Subdomains, by whole labels.
  assert(blocked("ads.example"));
  assert(blocked("a.b.ads.example"));
  assert(blocked("ads.example."));
  for (const char* host : {"badads.example", "ads.example.net", "example", "", "."}) {
    assert(!blocked(host));
  }
  // An exception holds on its site and below, for its domain and below.
  assert(!blocked("cdn.ads.example", "/", "friend.example"));
  assert(!blocked("x.cdn.ads.example", "/", "www.friend.example"));
  assert(blocked("ads.example", "/", "friend.example"));
  assert(blocked("cdn.ads.example", "/", "notfriend.example"));
  // Allowed folders and files.
  assert(!blocked("ads.example", "/lib/a/b.js"));
  assert(!blocked("cdn.ads.example", "/ok.js"));
  assert(blocked("ads.example", "/library.js"));
  assert(blocked("ads.example", "/ok.js.map"));
  assert(blocked("ads.example", "/"));
  // The page's own site is exempt, but not its listed subdomains.
  assert(!blocked("cdn.ads.example", "/", "ads.example", "ads.example"));
  assert(blocked("metrics.shop.example", "/", "shop.example", "shop.example"));
  assert(!blocked("img.shop.example", "/", "shop.example", "shop.example"));
}
