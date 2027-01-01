// Copyright 2026 The KOBrowser Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "ui/ozone/platform/fbdev/fbdev_surface_factory.h"

#include <dlfcn.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>

#include <algorithm>
#include <atomic>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/memory/scoped_refptr.h"
#include "base/process/kill.h"
#include "base/process/launch.h"
#include "base/process/process.h"
#include "base/strings/string_split.h"
#include "base/strings/stringprintf.h"
#include "base/synchronization/lock.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/threading/platform_thread.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "skia/ext/legacy_display_globals.h"
#include "third_party/skia/include/core/SkCanvas.h"
#include "third_party/skia/include/core/SkImageInfo.h"
#include "third_party/skia/include/core/SkPixmap.h"
#include "third_party/skia/include/core/SkRefCnt.h"
#include "third_party/skia/include/core/SkSurface.h"
#include "third_party/skia/include/core/SkSurfaceProps.h"
#include "ui/gfx/geometry/point.h"
#include "ui/gfx/geometry/rect.h"
#include "ui/gfx/vsync_provider.h"
#include "ui/ozone/platform/fbdev/eink_activity.h"
#include "ui/ozone/platform/fbdev/fbdev_ghosting.h"
#include "ui/ozone/platform/fbdev/fbdev_grayscale.h"
#include "ui/ozone/platform/fbdev/fbdev_refresh_queue.h"
#include "ui/ozone/platform/fbdev/fbdev_settling.h"
#include "ui/ozone/public/surface_ozone_canvas.h"

namespace ui {

namespace {

// The mapped framebuffer, shared by every canvas. Lives for the whole process.
class Framebuffer {
 public:
  static Framebuffer* Get() {
    static Framebuffer* fb = new Framebuffer();
    return fb;
  }

  bool ok() const { return mem_ != nullptr; }
  gfx::Size size() const {
    return ok() ? gfx::Size(var_.xres, var_.yres) : gfx::Size();
  }

  std::optional<TouchMapping> touch_mapping() const { return touch_mapping_; }

  // Copies |rect| of |src| (32-bit Skia pixels) to the screen with its
  // top-left corner at |dst|.
  gfx::Rect Blit(const SkPixmap& src, gfx::Rect rect, const gfx::Point& dst) {
    rect.Intersect(gfx::Rect(src.width(), src.height()));
    // Clip against the screen in screen coordinates.
    gfx::Rect on_screen(dst, rect.size());
    on_screen.Intersect(gfx::Rect(size()));
    if (on_screen.IsEmpty()) {
      return {};
    }
    rect = gfx::Rect(rect.x() + on_screen.x() - dst.x(),
                     rect.y() + on_screen.y() - dst.y(), on_screen.width(),
                     on_screen.height());
    const int dx = on_screen.x() - rect.x();
    const int dy = on_screen.y() - rect.y();
    const bool bgra = src.colorType() == kBGRA_8888_SkColorType;
    const int bpp = var_.bits_per_pixel;
    uint8_t* base = mem_ + var_.yoffset * fix_.line_length +
                    var_.xoffset * bpp / 8;
    gfx::Rect changed;
    // The keyboard paints on the UI thread. |shadow_| must not end up with
    // one writer's pixels and the screen with the other's.
    base::AutoLock lock(blit_lock_);
    for (int y = rect.y(); y < rect.bottom(); ++y) {
      const uint8_t* s =
          static_cast<const uint8_t*>(src.addr(rect.x(), y));
      uint8_t* d =
          base + (y + dy) * fix_.line_length + (rect.x() + dx) * bpp / 8;
      if (bpp == 8) {
        const GraySpan span = UpdateGrayRow(
            s, &shadow_[(y + dy) * size().width() + on_screen.x()], d,
            rect.width(), bgra);
        if (span.right > span.left) {
          changed.Union(gfx::Rect(on_screen.x() + span.left, y + dy,
                                  span.right - span.left, 1));
        }
        continue;
      }
      for (int x = 0; x < rect.width(); ++x, s += 4) {
        const uint32_t r = bgra ? s[2] : s[0];
        const uint32_t g = s[1];
        const uint32_t b = bgra ? s[0] : s[2];
        if (bpp == 16) {
          reinterpret_cast<uint16_t*>(d)[x] = static_cast<uint16_t>(
              ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
        } else if (bpp == 32) {
          uint32_t v = (r << var_.red.offset) | (g << var_.green.offset) |
                       (b << var_.blue.offset);
          if (var_.transp.length) {
            v |= 0xffu << var_.transp.offset;
          }
          reinterpret_cast<uint32_t*>(d)[x] = v;
        }
      }
    }
    return bpp == 8 ? changed : on_screen;
  }

  // A key, a letter or a line of text, not the page.
  bool IsSmall(const gfx::Rect& r) const {
    return r.size().Area64() < size().Area64() / 6;
  }

  // Never wait for the panel on an input or compositor thread. The queue
  // keeps keys and taps ahead of page updates. The command backend has only
  // one mode.
  void Refresh(gfx::Rect rect, RefreshMode mode) {
    if (!eink_refresh_ && refresh_cmd_.empty()) {
      return;
    }
    rect.Intersect(gfx::Rect(size()));
    if (rect.IsEmpty()) {
      return;
    }
    if (!eink_refresh_) {
      mode = RefreshMode::kAuto;
    }

    base::AutoLock lock(lock_);
    pending_.Add(rect, mode);
    if (running_) {
      return;
    }
    // Get() can run before the thread pool exists.
    if (!refresh_runner_) {
      refresh_runner_ = base::ThreadPool::CreateSequencedTaskRunner(
          {base::MayBlock(), base::WithBaseSyncPrimitives(),
           base::TaskPriority::USER_BLOCKING,
           base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN});
    }
    running_ = refresh_runner_->PostTask(
        FROM_HERE, base::BindOnce(&Framebuffer::RunRefresh,
                                  base::Unretained(this)));
    if (!running_) {
      pending_.clear();  // The pool is shutting down.
    }
  }

 private:
  Framebuffer() {
    const char* dev = getenv("FBDEV_DEVICE");
    fd_ = open(dev ? dev : "/dev/fb0", O_RDWR | O_CLOEXEC);
    if (fd_ < 0 || ioctl(fd_, FBIOGET_FSCREENINFO, &fix_) < 0 ||
        ioctl(fd_, FBIOGET_VSCREENINFO, &var_) < 0) {
      PLOG(ERROR) << "fbdev: cannot open framebuffer";
      return;
    }
    void* mem =
        mmap(nullptr, fix_.smem_len, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, 0);
    if (mem == MAP_FAILED) {
      PLOG(ERROR) << "fbdev: mmap failed";
      return;
    }
    mem_ = static_cast<uint8_t*>(mem);
    if (var_.bits_per_pixel == 8) {
      shadow_.resize(var_.xres * var_.yres);
      for (uint32_t y = 0; y < var_.yres; ++y) {
        memcpy(&shadow_[y * var_.xres], GrayRow(y), var_.xres);
      }
    }
    if (const char* cmd = getenv("FBDEV_REFRESH")) {
      refresh_cmd_ = base::SplitString(cmd, " ", base::TRIM_WHITESPACE,
                                       base::SPLIT_WANT_NONEMPTY);
    }
    // libeink.so (build/eink): FBInk as a library, one ioctl per refresh.
    if (const char* lib = getenv("FBDEV_EINK_LIB")) {
      if (void* h = dlopen(lib, RTLD_NOW | RTLD_LOCAL)) {
        auto init = reinterpret_cast<int (*)()>(dlsym(h, "eink_init"));
        auto refresh =
            reinterpret_cast<int (*)(int, int, int, int, int)>(
                dlsym(h, "eink_refresh"));
        auto device =
            reinterpret_cast<const char* (*)()>(dlsym(h, "eink_device"));
        if (init && refresh && init() == 0) {
          eink_refresh_ = refresh;
          eink_wait_ = reinterpret_cast<int (*)()>(dlsym(h, "eink_wait"));
          auto color = reinterpret_cast<int (*)()>(dlsym(h, "eink_color"));
          color_ = color && color() == 1;
          auto touch = reinterpret_cast<int (*)()>(dlsym(h, "eink_touch"));
          // Bits: build/eink/touch.h.
          const int flags = touch ? touch() : -1;
          LOG(WARNING) << "fbdev: rotation " << var_.rotate << ", touch flags "
                       << flags;
          if (flags >= 0) {
            touch_mapping_ = TouchMapping{.swap_xy = (flags & 1) != 0,
                                          .mirror_x = (flags & 2) != 0,
                                          .mirror_y = (flags & 4) != 0};
          }
          LOG(WARNING) << "fbdev: libeink " << lib << " on "
                       << (device ? device() : "?")
                       << (color_ ? ", color" : "");
        } else {
          LOG(ERROR) << "fbdev: libeink init failed, using FBDEV_REFRESH";
        }
      } else {
        LOG(ERROR) << "fbdev: cannot load " << lib << ": " << dlerror();
      }
    }
    LOG(WARNING) << "fbdev: " << var_.xres << "x" << var_.yres << " "
                 << var_.bits_per_pixel << "bpp, stride " << fix_.line_length
                 << ", refresh: " << (getenv("FBDEV_REFRESH") ?: "(none)");
  }

  uint8_t* GrayRow(int y) {
    return mem_ + (var_.yoffset + y) * fix_.line_length + var_.xoffset;
  }

  // Blit() only compares with |shadow_|, so it can't notice another process
  // drawing on the screen (a system dialog, say). Look for that when idle,
  // because reading the framebuffer is slow. Returns the repaired area.
  gfx::Rect RestoreScreen() {
    gfx::Rect repaired;
    const int width = size().width();
    for (int y = 0; !shadow_.empty() && y < size().height(); ++y) {
      base::AutoLock lock(blit_lock_);  // Per row: never hold up a frame.
      if (memcmp(GrayRow(y), &shadow_[y * width], width) != 0) {
        memcpy(GrayRow(y), &shadow_[y * width], width);
        repaired.Union(gfx::Rect(0, y, width, 1));
      }
    }
    return repaired;
  }

  // Not DU by default, not even while scrolling: DU only reaches black and white,
  // so the old page stays visible wherever the new one is gray (text edges,
  // images).
  static int PageWaveform() {
    static const int mode = [] {
      const char* env = getenv("FBDEV_WAVEFORM");
      const std::string_view w = env ? env : "reagl";
      if (w == "auto") return 0;
      if (w == "du") return 1;
      if (w == "gl16") return 4;
      return 5;  // reagl
    }();
    return mode;
  }

  // DU shows the page moving sooner, but colors can't be drawn in black and
  // white: on a color panel the old page would stay visible until the clean-up.
  int DragWaveform() const {
    static const bool du = [this] {
      const char* env = getenv("FBDEV_DRAG_WAVEFORM");
      return env ? std::string_view(env) == "du" : !color_;
    }();
    return du ? 1 : PageWaveform();
  }

  // Pages are drawn with GLRC16: 16 levels, made for the color filter, and sent
  // as full updates, which don't skip unchanged pixels. Another refresh when
  // the screen settles would only blink.
  bool PageIsFinal() const { return color_ && PageWaveform() == 5; }

  Cleanup CleanupAfter(RefreshMode mode) const {
    switch (mode) {
      case RefreshMode::kFull:
      case RefreshMode::kFlash:
        return Cleanup::kNone;
      case RefreshMode::kFast:
        return Cleanup::kRedraw;
      case RefreshMode::kAuto:
        return PageIsFinal() ? Cleanup::kNone : Cleanup::kRedraw;
      case RefreshMode::kDrag:
        // The many frames of a drag leave remains (gray ones after DU), which
        // only a flash clears.
        return PageIsFinal() && DragWaveform() == PageWaveform()
                   ? Cleanup::kNone
                   : Cleanup::kFlash;
    }
  }

  // Only the refresh sequence calls FBInk. eink_wait uses LAST_MARKER,
  // so another submission between refresh and wait would change its target.
  void UpdatePanel(const gfx::Rect& r, RefreshMode mode) {
    const int waveform = mode == RefreshMode::kAuto   ? PageWaveform()
                         : mode == RefreshMode::kDrag ? DragWaveform()
                                                      : static_cast<int>(mode);
    if (eink_refresh_(r.y(), r.x(), r.width(), r.height(), waveform) < 0) {
      // A rejected update has no completion marker to wait for.
      LOG(ERROR) << "fbdev: panel refresh failed";
      if (!refresh_cmd_.empty()) {
        RunCommand(r);
        return;
      }
    } else if (eink_wait_ && mode == RefreshMode::kFast && IsSmall(r)) {
      // Key presses and typed text follow each other closely. The panel driver
      // runs them side by side, and queues them where they overlap; waiting
      // here would hold up a letter until its key has finished flashing.
      return;
    } else if (eink_wait_ && eink_wait_() >= 0) {
      return;
    }
    // Pace submissions if the driver cannot report completion.
    base::PlatformThread::Sleep(base::Milliseconds(150));
  }

  void RunRefresh() {
    static const int settle_ms = [] {
      const char* env = getenv("FBDEV_SETTLE_MS");
      return env ? atoi(env) : 500;
    }();
    for (;;) {
      RefreshQueue<gfx::Rect>::Update update;
      {
        base::AutoLock lock(lock_);
        if (pending_.empty()) {
          running_ = false;
          break;
        }
        update = pending_.Take();
      }
      if (!eink_refresh_) {
        RunCommand(update.rect);
        continue;
      }
      UpdatePanel(update.rect, update.mode);
      if (settle_ms > 0 && (update.mode == RefreshMode::kAuto ||
                            update.mode == RefreshMode::kFast ||
                            update.mode == RefreshMode::kDrag)) {
        settling_.Add(update.rect, CleanupAfter(update.mode));
      }
    }
    // Arm one cleanup after the burst, measured from panel completion.
    if (!settling_.changed().IsEmpty()) {
      settle_timer_.Start(FROM_HERE, base::Milliseconds(settle_ms), this,
                          &Framebuffer::Settle);
    }
  }

  // Only used on |refresh_runner_|.
  Ghosting& ghosting() {
    static Ghosting ghosting(size().Area64(), [] {
      const char* env = getenv("FBDEV_FLASH_SCREENS");
      return env ? atoi(env) : 6;
    }());
    return ghosting;
  }

  void Settle() {
    {
      base::AutoLock lock(lock_);
      if (running_) {
        return;  // A new burst is queued and will restart the timer.
      }
    }
    settling_.Add(RestoreScreen(), Cleanup::kRedraw);
    // Once per burst: a long drag draws many frames but leaves one page.
    ghosting().Add(settling_.changed().size().Area64());
    if (ghosting().NeedsFlash()) {
      UpdatePanel(gfx::Rect(size()), RefreshMode::kFlash);
      ghosting().Flashed();
    } else if (settling_.cleanup() == Cleanup::kFlash) {
      UpdatePanel(settling_.unclean(), RefreshMode::kFlash);
    } else if (!settling_.unclean().IsEmpty()) {
      // Not the page waveform: on a color panel that is a full update, which
      // would blink everything between a key and the text it typed.
      UpdatePanel(settling_.unclean(), RefreshMode::kFull);
    }
    settling_ = {};
  }

  void RunCommand(const gfx::Rect& r) {
    std::vector<std::string> argv = refresh_cmd_;
    argv.push_back(base::StringPrintf("top=%d,left=%d,width=%d,height=%d",
                                      r.y(), r.x(), r.width(), r.height()));
    base::Process p = base::LaunchProcess(argv, base::LaunchOptions());
    // A stuck helper must not stop all subsequent screen updates.
    if (p.IsValid() && !p.WaitForExitWithTimeout(base::Seconds(5), nullptr)) {
      LOG(ERROR) << "fbdev: refresh command timed out";
      p.Terminate(1, /*wait=*/false);
      base::EnsureProcessTerminated(std::move(p));
    }
  }

  int fd_ = -1;
  uint8_t* mem_ = nullptr;
  fb_var_screeninfo var_{};
  fb_fix_screeninfo fix_{};
  base::Lock blit_lock_;
  // What this process drew on an 8-bit screen, in cached memory. Guarded by
  // |blit_lock_|.
  std::vector<uint8_t> shadow_;
  std::vector<std::string> refresh_cmd_;
  int (*eink_refresh_)(int top, int left, int width, int height,
                       int mode) = nullptr;
  int (*eink_wait_)() = nullptr;
  bool color_ = false;  // The panel shows colors.
  std::optional<TouchMapping> touch_mapping_;
  base::Lock lock_;
  scoped_refptr<base::SequencedTaskRunner> refresh_runner_;  // Guarded by |lock_|.
  RefreshQueue<gfx::Rect> pending_;  // Guarded by |lock_|.
  bool running_ = false;  // Guarded by |lock_|.
  // Only accessed on |refresh_runner_|.
  Settling<gfx::Rect> settling_;
  base::OneShotTimer settle_timer_;
};

// Screen position of each window, set on the UI thread by the platform and
// read by canvases on the compositor thread.
class WindowOrigins {
 public:
  static WindowOrigins* Get() {
    static WindowOrigins* o = new WindowOrigins();
    return o;
  }
  void Set(gfx::AcceleratedWidget w, const gfx::Point& p) {
    base::AutoLock lock(lock_);
    origins_[w] = p;
  }
  void Remove(gfx::AcceleratedWidget w) {
    base::AutoLock lock(lock_);
    origins_.erase(w);
  }
  gfx::Point Lookup(gfx::AcceleratedWidget w) {
    base::AutoLock lock(lock_);
    auto it = origins_.find(w);
    return it == origins_.end() ? gfx::Point() : it->second;
  }

 private:
  base::Lock lock_;
  std::map<gfx::AcceleratedWidget, gfx::Point> origins_;
};

// Height of the band at the bottom of the screen owned by the on-screen
// keyboard (0 when it is hidden). Window frames never draw into it: one
// rendered at the old size could otherwise land right after the keyboard and
// cover it.
std::atomic<int> g_reserved_bottom{0};

// SoftwareOutputSurface asks for timing on each swap. A stable timebase
// keeps consecutive frames aligned when a page is continuously animating.
class EinkVSyncProvider : public gfx::VSyncProvider {
 public:
  void GetVSyncParameters(UpdateVSyncCallback callback) override {
    base::TimeTicks tick;
    base::TimeDelta interval;
    GetVSyncParametersIfAvailable(&tick, &interval);
    std::move(callback).Run(tick, interval);
  }
  bool GetVSyncParametersIfAvailable(base::TimeTicks* tick,
                                     base::TimeDelta* interval) override {
    *interval = base::Hertz(eink_activity.FramesPerSecond());
    const auto now = base::TimeTicks::Now();
    *tick = now - (now - origin_) % *interval;
    return true;
  }
  bool SupportGetVSyncParametersIfAvailable() const override { return true; }
  bool IsHWClock() const override { return false; }

 private:
  const base::TimeTicks origin_ = base::TimeTicks::Now();
};

class FbdevCanvas : public SurfaceOzoneCanvas {
 public:
  explicit FbdevCanvas(gfx::AcceleratedWidget widget) : widget_(widget) {}
  ~FbdevCanvas() override = default;

  // SurfaceOzoneCanvas:
  void ResizeCanvas(const gfx::Size& viewport_size, float scale) override {
    SkSurfaceProps props = skia::LegacyDisplayGlobals::GetSkSurfaceProps();
    surface_ = SkSurfaces::Raster(
        SkImageInfo::MakeN32Premul(viewport_size.width(),
                                   viewport_size.height()),
        &props);
  }
  SkCanvas* GetCanvas() override { return surface_->getCanvas(); }
  void PresentCanvas(const gfx::Rect& damage) override {
    Framebuffer* fb = Framebuffer::Get();
    SkPixmap pixmap;
    if (!fb->ok() || !surface_ || !surface_->peekPixels(&pixmap)) {
      return;
    }
    gfx::Rect r = damage;
    r.Intersect(gfx::Rect(pixmap.width(), pixmap.height()));
    if (r.IsEmpty()) {
      return;
    }
    const gfx::Point origin = WindowOrigins::Get()->Lookup(widget_);
    if (const int reserved = g_reserved_bottom.load()) {
      const int limit = fb->size().height() - reserved - origin.y();
      r.Intersect(gfx::Rect(r.x(), 0, r.width(), std::max(0, limit)));
      if (r.IsEmpty()) {
        return;
      }
    }
    const gfx::Rect changed = fb->Blit(pixmap, r, origin + r.OffsetFromOrigin());
    // The panel may still show the previous application on the first swap.
    const EinkActivity::State state = eink_activity.Get();
    // Typed text is a small change. A large one is the page itself, moved by
    // the keyboard or replaced, and needs the page waveform.
    RefreshMode mode = RefreshMode::kAuto;
    if (state == EinkActivity::State::kTapping ||
        (state == EinkActivity::State::kTyping && fb->IsSmall(changed))) {
      mode = RefreshMode::kFast;
    } else if (state == EinkActivity::State::kDragging) {
      mode = RefreshMode::kDrag;
    }
    fb->Refresh(first_frame_ ? r + origin.OffsetFromOrigin() : changed, mode);
    first_frame_ = false;
  }
  std::unique_ptr<gfx::VSyncProvider> CreateVSyncProvider() override {
    return std::make_unique<EinkVSyncProvider>();
  }

 private:
  bool first_frame_ = true;
  const gfx::AcceleratedWidget widget_;
  sk_sp<SkSurface> surface_;
};

}  // namespace

FbdevSurfaceFactory::FbdevSurfaceFactory()
    : HeadlessSurfaceFactory(base::FilePath()) {}

FbdevSurfaceFactory::~FbdevSurfaceFactory() = default;

std::unique_ptr<SurfaceOzoneCanvas> FbdevSurfaceFactory::CreateCanvasForWidget(
    gfx::AcceleratedWidget widget) {
  return std::make_unique<FbdevCanvas>(widget);
}

gfx::Size GetFramebufferSize() {
  return Framebuffer::Get()->size();
}

std::optional<TouchMapping> GetTouchMapping() {
  return Framebuffer::Get()->touch_mapping();
}

void FramebufferPaint(const SkPixmap& src,
                      const gfx::Rect& src_rect,
                      const gfx::Point& dst) {
  if (Framebuffer::Get()->ok()) {
    Framebuffer::Get()->Blit(src, src_rect, dst);
  }
}

void SetReservedBottom(int height) {
  g_reserved_bottom.store(std::max(0, height));
}

void FramebufferRefresh(const gfx::Rect& rect, RefreshMode mode) {
  if (Framebuffer::Get()->ok()) {
    Framebuffer::Get()->Refresh(rect, mode);
  }
}

void SetWindowOrigin(gfx::AcceleratedWidget widget, const gfx::Point& origin) {
  WindowOrigins::Get()->Set(widget, origin);
}

void RemoveWindowOrigin(gfx::AcceleratedWidget widget) {
  WindowOrigins::Get()->Remove(widget);
}

}  // namespace ui
