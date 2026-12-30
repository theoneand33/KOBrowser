// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CONTENT_SHELL_COMMON_AD_FILTER_H_
#define CONTENT_SHELL_COMMON_AD_FILTER_H_

class GURL;

namespace url {
class Origin;
}

namespace content {

// Whether to block |url|, requested by |document| on a page of |page|, as an ad
// or tracker. A listed site still works when it is opened itself.
bool IsAdRequest(const GURL& url,
                 const url::Origin& document,
                 const url::Origin& page);

}  // namespace content

#endif  // CONTENT_SHELL_COMMON_AD_FILTER_H_
