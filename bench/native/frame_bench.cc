// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Runs the shipped 8-bit framebuffer update (fbdev_grayscale.h) over frames
// shaped like pages of text on a Kobo Libra 2.
//
//   frame_bench <scenario> <frames>
//
// Prints the panel area that needs a refresh and a checksum of the screen.
// Under qemu with lib/insn.c, also reports how many bytes were read back from
// the framebuffer, which e-reader kernels map uncached.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <vector>

#include "ui/ozone/platform/fbdev/fbdev_grayscale.h"

namespace {

constexpr int kWidth = 1264, kHeight = 1680;
using Frame = std::vector<uint32_t>;

// 24 px glyph rows every 48 px, words of 3 to 10 letters, 1/4 ink.
Frame Text(uint32_t seed) {
  Frame frame(kWidth * kHeight, 0xffffffff);
  auto next = [&seed] { return (seed = seed * 1664525 + 1013904223) >> 16; };
  for (int line = 40; line + 48 < kHeight; line += 48) {
    const int end = kWidth - 24 - next() % 300;
    for (int x = 24; x < end;) {
      const int word = (3 + next() % 8) * 16;
      for (int y = line; y < line + 24; ++y) {
        for (int i = x; i < std::min(x + word, end); ++i) {
          if (next() % 4 == 0) {
            const uint32_t v = next() % 200;
            frame[y * kWidth + i] = 0xff000000 | v << 16 | v << 8 | v;
          }
        }
      }
      x += word + 14;
    }
  }
  return frame;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 3) return 2;
  const char* scenario = argv[1];
  const int frames = atoi(argv[2]);
  const Frame pages[2] = {Text(1), Text(2)};
  int left = 0, top = 0, width = kWidth, height = kHeight;
  bool turn = true;
  if (!strcmp(scenario, "repaint")) {
    turn = false;  // a full repaint of the same content
  } else if (!strcmp(scenario, "word")) {
    left = 301, top = 600, width = 130, height = 48;  // a tapped link
  } else if (strcmp(scenario, "turn")) {
    return 2;
  }

  auto* screen = static_cast<uint8_t*>(aligned_alloc(4096, kWidth * kHeight + 4096 - kWidth * kHeight % 4096));
  memset(screen, 0, kWidth * kHeight);
  std::vector<uint8_t> shadow(kWidth * kHeight);
  auto update = [&](const Frame& frame, int x, int y0, int w, int h) {
    int64_t l = kWidth, r = 0, t = kHeight, b = 0;
    for (int y = y0; y < y0 + h; ++y) {
      const size_t at = y * kWidth + x;
      const ui::GraySpan span = ui::UpdateGrayRow(
          reinterpret_cast<const uint8_t*>(&frame[at]),
          &shadow[at],
          screen + at, w, true);
      if (span.right > span.left) {
        l = std::min<int64_t>(l, x + span.left);
        r = std::max<int64_t>(r, x + span.right);
        t = std::min<int64_t>(t, y);
        b = y + 1;
      }
    }
    return r > l ? (r - l) * (b - t) : 0;
  };
  update(pages[0], 0, 0, kWidth, kHeight);
  syscall(0xf000, screen, kWidth * kHeight);
  int64_t area = 0;
  for (int f = 1; f <= frames; ++f) {
    area += update(pages[turn ? f % 2 : 0], left, top, width, height);
  }
  syscall(0xf000, 0, 0);
  uint64_t hash = 1469598103934665603ull;
  for (int i = 0; i < kWidth * kHeight; ++i) hash = (hash ^ screen[i]) * 1099511628211ull;
  printf("area %lld checksum %016llx\n", static_cast<long long>(area),
         static_cast<unsigned long long>(hash));
}
