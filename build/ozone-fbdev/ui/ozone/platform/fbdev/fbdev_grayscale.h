// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef UI_OZONE_PLATFORM_FBDEV_FBDEV_GRAYSCALE_H_
#define UI_OZONE_PLATFORM_FBDEV_FBDEV_GRAYSCALE_H_

#include <stdint.h>

#if defined(__ARM_NEON)
#include <arm_neon.h>
#endif

namespace ui {

// Convert one damaged row of Skia BGRA or RGBA pixels to 8-bit gray.
// The weights sum to 256, so the whole sum fits in 16 bits.
inline void ConvertToGray(const uint8_t* src,
                          uint8_t* dst,
                          int width,
                          bool bgra) {
  constexpr uint8_t red = 77;
  constexpr uint8_t green = 151;
  constexpr uint8_t blue = 28;
#if defined(__ARM_NEON)
  // Load and separate all four channels in one instruction. Never read
  // beyond the damage rectangle, even at the right edge of the canvas.
  for (; width >= 8; width -= 8, src += 32, dst += 8) {
    const uint8x8x4_t pixels = vld4_u8(src);
    uint16x8_t gray = vmull_u8(pixels.val[0], vdup_n_u8(bgra ? blue : red));
    gray = vmlal_u8(gray, pixels.val[1], vdup_n_u8(green));
    gray = vmlal_u8(gray, pixels.val[2], vdup_n_u8(bgra ? red : blue));
    vst1_u8(dst, vshrn_n_u16(gray, 8));
  }
#endif
  for (; width > 0; --width, src += 4, ++dst) {
    const uint8_t r = bgra ? src[2] : src[0];
    const uint8_t b = bgra ? src[0] : src[2];
    *dst = (r * red + src[1] * green + b * blue) >> 8;
  }
}

}  // namespace ui

#endif  // UI_OZONE_PLATFORM_FBDEV_FBDEV_GRAYSCALE_H_
