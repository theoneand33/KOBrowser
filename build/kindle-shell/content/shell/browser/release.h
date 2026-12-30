// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CONTENT_SHELL_BROWSER_RELEASE_H_
#define CONTENT_SHELL_BROWSER_RELEASE_H_

#include <array>
#include <charconv>
#include <optional>
#include <string>
#include <string_view>

namespace content {

using ReleaseVersion = std::array<unsigned, 3>;

// "0.1.10" -> {0, 1, 10}, which compares by number.
inline std::optional<ReleaseVersion> ParseVersion(std::string_view text) {
  ReleaseVersion version;
  const char* p = text.data();
  const char* const end = p + text.size();
  for (size_t i = 0; i < version.size(); ++i) {
    if (i > 0 && (p == end || *p++ != '.')) {
      return {};
    }
    const auto result = std::from_chars(p, end, version[i]);
    if (result.ec != std::errc()) {
      return {};
    }
    p = result.ptr;
  }
  return p == end ? std::optional(version) : std::nullopt;
}

struct Release {
  std::string version;
  std::string file;
  std::string sha256;  // lowercase hex
};

// Finds the zip for |device| ("kobo" or "kindle") in a release's SHA256SUMS,
// whose lines are "<sha256>  kobrowser-<device>-<version>.zip".
inline std::optional<Release> FindRelease(std::string_view sums,
                                          std::string_view device) {
  constexpr size_t kHashLength = 64;
  constexpr std::string_view kSuffix = ".zip";
  const std::string prefix = "kobrowser-" + std::string(device) + "-";
  while (!sums.empty()) {
    const size_t end = sums.find('\n');
    const std::string_view line = sums.substr(0, end);
    sums.remove_prefix(end == sums.npos ? sums.size() : end + 1);
    if (line.size() < kHashLength + 2 || line.substr(kHashLength, 2) != "  ") {
      continue;
    }
    const std::string_view hash = line.substr(0, kHashLength);
    const std::string_view file = line.substr(kHashLength + 2);
    if (hash.find_first_not_of("0123456789abcdef") != hash.npos ||
        !file.starts_with(prefix) || !file.ends_with(kSuffix)) {
      continue;
    }
    const std::string_view version = file.substr(
        prefix.size(), file.size() - prefix.size() - kSuffix.size());
    if (ParseVersion(version)) {
      return Release{std::string(version), std::string(file),
                     std::string(hash)};
    }
  }
  return {};
}

}  // namespace content

#endif  // CONTENT_SHELL_BROWSER_RELEASE_H_
