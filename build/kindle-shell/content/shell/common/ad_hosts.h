// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CONTENT_SHELL_COMMON_AD_HOSTS_H_
#define CONTENT_SHELL_COMMON_AD_HOSTS_H_

#include <string_view>

namespace content {

// Whether the built-in list (build/adblock/hosts.txt) blocks a request for
// |path| on |host| by a document from |document_host|. Listed domains include
// their subdomains. On a page of |page_site|, rules for that site or a domain
// above it don't count, so a listed site works when it is opened itself. Rules
// for its subdomains do. Hosts are in canonical form, as in GURL.
bool IsAdHost(std::string_view host,
              std::string_view path,
              std::string_view document_host,
              std::string_view page_site);

}  // namespace content

#endif  // CONTENT_SHELL_COMMON_AD_HOSTS_H_
