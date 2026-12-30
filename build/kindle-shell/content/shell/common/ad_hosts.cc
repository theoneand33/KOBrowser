// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "content/shell/common/ad_hosts.h"

#include <algorithm>
#include <cstdint>
#include <iterator>

namespace content {

namespace {

// Hashes of the lines of hosts.txt: "ads.example" for a blocked domain, and
// "ads.example site.example" or "ads.example/path" for exceptions, which can't
// be mistaken for a domain. Being constant, the table stays in the
// executable's file-backed pages, which all processes share and the kernel can
// drop when memory is short. An array of strings would need relocations.
constexpr uint64_t kRules[] = {
#include "content/shell/common/ad_hosts_data.inc"
};

constexpr uint64_t kHashStart = 0xcbf29ce484222325;

// FNV-1a. Keep in sync with build/adblock/generate.py.
uint64_t Hash(std::string_view text, uint64_t hash = kHashStart) {
  for (unsigned char c : text) {
    hash = (hash ^ c) * 0x100000001b3;
  }
  return hash;
}

bool HasRule(uint64_t hash) {
  return std::binary_search(std::begin(kRules), std::end(kRules), hash);
}

// Whether |matches| is true for |host| or a domain above it.
template <typename Matches>
bool AnyDomain(std::string_view host, Matches matches) {
  while (!host.empty()) {
    if (matches(host)) {
      return true;
    }
    const size_t dot = host.find('.');
    if (dot == std::string_view::npos) {
      break;
    }
    host.remove_prefix(dot + 1);
  }
  return false;
}

}  // namespace

bool IsAdHost(std::string_view host,
              std::string_view path,
              std::string_view document_host,
              std::string_view page_site) {
  if (host.ends_with('.')) {
    host.remove_suffix(1);
  }
  bool blocked = false;
  AnyDomain(host, [&](auto domain) {
    blocked = domain != page_site && HasRule(Hash(domain));
    return blocked || domain == page_site;
  });
  if (!blocked) {
    return false;
  }
  return !AnyDomain(host, [&](auto domain) {
    uint64_t hash = Hash(domain);
    if (AnyDomain(document_host, [&](auto site) {
          return HasRule(Hash(site, Hash(" ", hash)));
        })) {
      return true;
    }
    // Each folder that the path is in, then the whole path.
    for (size_t i = 0; i < path.size(); ++i) {
      hash = Hash(path.substr(i, 1), hash);
      if ((path[i] == '/' || i + 1 == path.size()) && i > 0 && HasRule(hash)) {
        return true;
      }
    }
    return false;
  });
}

}  // namespace content
