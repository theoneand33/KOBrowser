// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "content/shell/common/ad_filter.h"

#include <string>

#include "content/shell/common/ad_hosts.h"
#include "net/base/registry_controlled_domains/registry_controlled_domain.h"
#include "url/gurl.h"
#include "url/origin.h"

namespace content {

bool IsAdRequest(const GURL& url,
                 const url::Origin& document,
                 const url::Origin& page) {
  if (!url.SchemeIsHTTPOrHTTPS() && !url.SchemeIsWSOrWSS()) {
    return false;
  }
  // A sandboxed document has an opaque origin; go by the site it came from.
  const std::string page_host = page.GetTupleOrPrecursorTupleIfOpaque().host();
  std::string page_site = net::registry_controlled_domains::GetDomainAndRegistry(
      page_host,
      net::registry_controlled_domains::INCLUDE_PRIVATE_REGISTRIES);
  if (page_site.empty()) {
    page_site = page_host;  // an IP address or a local name
  }
  return IsAdHost(url.host(), url.path(),
                  document.GetTupleOrPrecursorTupleIfOpaque().host(),
                  page_site);
}

}  // namespace content
