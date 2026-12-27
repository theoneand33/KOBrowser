import { expect, test } from "bun:test";
import { mkdtempSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";

test("V8 discards pages only when the kernel supports madvise", async () => {
  // Apply the production patch to the allocator method in isolation. CI
  // builds the full Chromium checkout only for releases.
  const dir = mkdtempSync(tmpdir() + "/kobrowser-discard-");
  try {
    const patch = import.meta.dir + "/../../patches/jit_without_madvise.patch";
    for (const header of ["v8_platform_page_allocator.h", "base/check_op.h",
                          "base/compiler_specific.h", "base/cpu.h"]) {
      await Bun.write(dir + "/gin/" + header, "");
    }
    await Bun.write(dir + "/gin/v8_platform_page_allocator.cc", `
#include <cassert>
#include <cstddef>

#include "v8_platform_page_allocator.h"

#include "base/check_op.h"
#include "base/compiler_specific.h"
#include "base/cpu.h"

struct PageAllocator {
  bool DiscardSystemPages(void* address, size_t size);
};

namespace partition_alloc {
bool discarded = false;
void DiscardSystemPages(void*, size_t) {
  discarded = true;
}
}

bool PageAllocator::DiscardSystemPages(void* address, size_t size) {
  partition_alloc::DiscardSystemPages(address, size);
  return true;
}

static bool supported;
extern "C" int __wrap_madvise(void*, size_t, int) {
  if (supported) return 0;
  errno = ENOSYS;
  return -1;
}

int main(int argc, char**) {
  supported = argc == 2;
  char page[4096];
  assert(PageAllocator().DiscardSystemPages(page, sizeof(page)));
  assert(partition_alloc::discarded == supported);
}
`);
    await Bun.$`git apply ${patch}`.cwd(dir);
    await Bun.$`g++ -std=c++20 gin/v8_platform_page_allocator.cc -Wl,--wrap=madvise -o discard`.cwd(dir);
    // The kernel probe is cached for the process lifetime.
    for (const args of [[], ["supported"]]) {
      expect(Bun.spawnSync([dir + "/discard", ...args], { cwd: dir }).exitCode).toBe(0);
    }
  } finally {
    rmSync(dir, { recursive: true, force: true });
  }
});
