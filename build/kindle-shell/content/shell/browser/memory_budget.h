// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CONTENT_SHELL_BROWSER_MEMORY_BUDGET_H_
#define CONTENT_SHELL_BROWSER_MEMORY_BUDGET_H_

#include <charconv>
#include <memory>
#include <optional>
#include <string_view>

namespace content {

// MemFree alone ignores reclaimable cache and would cause unnecessary purges.
inline std::optional<unsigned> AvailableKiB(std::string_view info) {
  constexpr std::string_view field = "MemAvailable:";
  while (!info.empty()) {
    const auto end = info.find('\n');
    auto line = info.substr(0, end);
    if (line.starts_with(field)) {
      line.remove_prefix(field.size());
      const auto first = line.find_first_not_of(" \t");
      if (first == line.npos) {
        return {};
      }
      line.remove_prefix(first);
      unsigned value;
      const char* last = std::to_address(line.end());
      const auto result = std::from_chars(line.data(), last, value);
      if (result.ec == std::errc() &&
          std::string_view(result.ptr, last) == " kB") {
        return value;
      }
      return {};
    }
    if (end == info.npos) {
      break;
    }
    info.remove_prefix(end + 1);
  }
  return {};
}

class MemoryBudget {
 public:
  enum class Level { kNormal, kModerate, kCritical };

  // Allow 16 MiB of recovery before lowering pressure. Repeated purges
  // around a threshold can cost more than keeping the cache.
  Level Update(unsigned available_kib) {
    const unsigned mib = available_kib / 1024;
    if (mib < 32 || (level_ == Level::kCritical && mib < 48)) {
      level_ = Level::kCritical;
    } else if (mib < 64 || (level_ != Level::kNormal && mib < 80)) {
      level_ = Level::kModerate;
    } else {
      level_ = Level::kNormal;
    }
    return level_;
  }

  Level level() const { return level_; }

 private:
  Level level_ = Level::kNormal;
};

}  // namespace content

#endif  // CONTENT_SHELL_BROWSER_MEMORY_BUDGET_H_
