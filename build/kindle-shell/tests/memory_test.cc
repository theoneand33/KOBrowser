// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "content/shell/browser/memory_budget.h"

#include <cassert>

int main() {
  using content::AvailableKiB;
  using Level = content::MemoryBudget::Level;
  assert(AvailableKiB("MemFree: 120 kB\nMemAvailable:    59000 kB\n") == 59000);
  assert(AvailableKiB("MemAvailable: 0 kB") == 0);
  assert(!AvailableKiB("MemFree: 0 kB"));
  assert(!AvailableKiB("MemAvailable: -1 kB"));
  assert(!AvailableKiB("MemAvailable: 30 MB"));
  content::MemoryBudget budget;
  assert(budget.Update(64 * 1024) == Level::kNormal);
  assert(budget.Update(63 * 1024) == Level::kModerate);
  assert(budget.Update(0) == Level::kCritical);
  assert(budget.Update(47 * 1024) == Level::kCritical);
  assert(budget.Update(48 * 1024) == Level::kModerate);
  assert(budget.Update(79 * 1024) == Level::kModerate);
  assert(budget.Update(80 * 1024) == Level::kNormal);
}
