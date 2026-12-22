// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// LD_PRELOAD: reports BENCH_RAM_MB of memory. Chromium sizes its caches and
// V8's heap from the physical memory it sees.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdlib.h>
#include <unistd.h>

long sysconf(int name) {
    static long (*real)(int);
    if (!real) real = (long (*)(int))dlsym(RTLD_NEXT, "sysconf");
    const char* mb = getenv("BENCH_RAM_MB");
    if (mb && (name == _SC_PHYS_PAGES || name == _SC_AVPHYS_PAGES)) {
        return atol(mb) * 1024 * 1024 / real(_SC_PAGESIZE);
    }
    return real(name);
}
