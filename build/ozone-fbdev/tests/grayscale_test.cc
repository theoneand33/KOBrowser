// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "ui/ozone/platform/fbdev/fbdev_grayscale.h"

namespace {

bool CheckRow(int width, bool bgra, int r, int g) {
  uint8_t pixels[256 * 4];
  uint8_t gray[258];
  for (int b = 0; b < width; ++b) {
    pixels[4 * b] = bgra ? b : r;
    pixels[4 * b + 1] = g;
    pixels[4 * b + 2] = bgra ? r : b;
    pixels[4 * b + 3] = 255 - b;
  }
  gray[0] = 42;
  gray[width + 1] = 43;
  ui::ConvertToGray(pixels, gray + 1, width, bgra);
  for (int b = 0; b < width; ++b) {
    if (gray[b + 1] != (77 * r + 151 * g + 28 * b) / 256) {
      return false;
    }
  }
  return gray[0] == 42 && gray[width + 1] == 43;
}

bool CheckDamage() {
  uint8_t pixels[131 * 4] = {};
  uint8_t shadow[133] = {};
  uint8_t screen[133] = {};
  shadow[0] = screen[0] = 1;
  shadow[132] = screen[132] = 2;
  pixels[3] = 255;  // Changing alpha alone cannot change the panel.
  auto update = [&] {
    return ui::UpdateGrayRow(pixels, shadow + 1, screen + 1, 131, true);
  };
  auto span = update();
  if (span.left != span.right) {
    return false;
  }
  pixels[64 * 4] = 255;
  pixels[130 * 4 + 2] = 255;
  span = update();
  if (span.left != 64 || span.right != 131 || screen[65] != 27 ||
      screen[131] != 76 || memcmp(shadow, screen, sizeof(screen)) != 0 ||
      screen[0] != 1 || screen[132] != 2) {
    return false;
  }
  // Unchanged rows must not touch the framebuffer, not even to read it.
  screen[65] = 99;
  span = update();
  return span.left == span.right && screen[65] == 99;
}

}  // namespace

int main() {
  if (!CheckDamage()) {
    return 1;
  }
  for (int bgra = 0; bgra <= 1; ++bgra) {
    // Narrow rectangles, vector boundaries and all possible scalar tails.
    for (int width = 0; width <= 33; ++width) {
      if (!CheckRow(width, bgra, 239, 100)) {
        return 1;
      }
    }
    for (int r = 0; r < 256; ++r) {
      for (int g = 0; g < 256; ++g) {
        if (!CheckRow(256, bgra, r, g)) {
          return 1;
        }
      }
    }
  }
  return 0;
}
