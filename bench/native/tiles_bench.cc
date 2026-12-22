// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

// Draws one page of raster tiles the way viz::SoftwareRenderer::DrawTileQuad
// does, to compare what a page turn costs before and after
// build/patches/software_compositor.patch. Links against Skia alone (bench/README.md).
//
//   tiles_bench <width> <height> <tile width> <tile height> <exact> <frames>
//
// exact=0 reproduces Chromium's projection arithmetic, exact=1 the patch.
// Prints a checksum of the pixels, which must not depend on the variant.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include <algorithm>

#include "include/core/SkBitmap.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkPaint.h"
#include "include/core/SkSurface.h"

int main(int argc, char** argv) {
  if (argc != 7) return 2;
  const int width = atoi(argv[1]), height = atoi(argv[2]);
  // One texel on each inner edge belongs to the neighbouring tile.
  const int tile_w = std::min(atoi(argv[3]), width), tile_h = std::min(atoi(argv[4]), height);
  const bool exact = atoi(argv[5]);
  const int frames = atoi(argv[6]);

  SkBitmap tile;
  tile.allocPixels(SkImageInfo::MakeN32(tile_w, tile_h, kOpaque_SkAlphaType));
  uint32_t seed = 1;
  for (int y = 0; y < tile_h; ++y) {
    for (int x = 0; x < tile_w; ++x) {
      seed = seed * 1664525 + 1013904223;
      *tile.getAddr32(x, y) = 0xff000000 | (seed >> 8);
    }
  }
  tile.setImmutable();
  sk_sp<SkImage> image = SkImages::RasterFromPixmap(tile.pixmap(), nullptr, nullptr);
  sk_sp<SkSurface> surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(width, height));
  SkCanvas* canvas = surface->getCanvas();

  // OrthoProjectionTransform followed by WindowTransform, in float.
  auto scale = [exact](int size) {
    volatile float to_clip = 2.0f / size;
    volatile float to_window = size * 0.5f;
    return exact ? 1.0f : to_clip * to_window;
  };
  SkPaint paint;
  paint.setBlendMode(SkBlendMode::kSrc);
  for (int f = 0; f < frames; ++f) {
    canvas->setMatrix(SkMatrix::Scale(scale(width), scale(height)));
    const int step_x = tile_w < width ? tile_w - 2 : width;
    const int step_y = tile_h < height ? tile_h - 2 : height;
    for (int y = 0; y < height; y += step_y) {
      for (int x = 0; x < width; x += step_x) {
        const int w = std::min(step_x, width - x), h = std::min(step_y, height - y);
        canvas->drawImageRect(image, SkRect::MakeXYWH(x ? 1 : 0, y ? 1 : 0, w, h),
                              SkRect::MakeXYWH(x, y, w, h),
                              SkSamplingOptions(SkFilterMode::kLinear), &paint,
                              SkCanvas::kStrict_SrcRectConstraint);
      }
    }
  }
  SkPixmap out;
  if (frames && surface->peekPixels(&out)) {
    uint64_t hash = 1469598103934665603ull;
    for (int y = 0; y < height; ++y) {
      for (int x = 0; x < width; ++x) hash = (hash ^ *out.addr32(x, y)) * 1099511628211ull;
    }
    printf("%016llx\n", static_cast<unsigned long long>(hash));
  }
}
