// SPDX-License-Identifier: AGPL-3.0-only
// skiff.wire.host: retained-mode skiffd server side over bolt.
// Reconstructs the client's scene tree into live skiff::scene nodes backed by
// skiff::nodes::detail::Flowing, skiff::nodes::Text, skiff::scene::detail::paintUnder/Over,
// and real Skia rendering + hit-testing, emitting reverse InputEvents via bolt.
export module skiff.wire.host;

import std;
import splice;
import bolt;
import skia;
import skiff.core;
import skiff.paint;
import skiff.scene;
import skiff.nodes;
export import skiff.wire.proto;
export import skiff.wire.transport;

export namespace skiff::wire {

class Host;
class HostNode;

namespace detail {

[[nodiscard]] inline skia::SkRect fromWireRect(const WireRect &r) noexcept {
  return skia::SkRect::MakeLTRB(r.left, r.top, r.right, r.bottom);
}

[[nodiscard]] inline skia::SkRRect fromWireRRect(const WireRRect &w) noexcept {
  skia::SkRRect rr;
  const skia::SkPoint radii[4] = {
      {w.topLeftX, w.topLeftY},
      {w.topRightX, w.topRightY},
      {w.bottomRightX, w.bottomRightY},
      {w.bottomLeftX, w.bottomLeftY},
  };
  rr.setRectRadii(fromWireRect(w.rect), radii);
  return rr;
}

[[nodiscard]] inline skiff::paint::Painter::Cap fromWireCap(std::uint8_t c) noexcept {
  switch (c) {
    case 0: return skiff::paint::Painter::Cap::butt;
    case 2: return skiff::paint::Painter::Cap::square;
    default: return skiff::paint::Painter::Cap::round;
  }
}

[[nodiscard]] inline skiff::paint::Painter::Sampling fromWireSampling(std::uint8_t s) noexcept {
  switch (s) {
    case 0: return skiff::paint::Painter::Sampling::sharp;
    case 2: return skiff::paint::Painter::Sampling::smooth;
    default: return skiff::paint::Painter::Sampling::linear;
  }
}

inline void convertYuv420ToRgba(
    SurfaceFormat fmt, int width, int height, std::uint32_t stride,
    const std::uint8_t *src, std::vector<std::uint8_t> &outRgba) {
  outRgba.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u);
  const std::size_t yPlaneBytes = static_cast<std::size_t>(stride) * static_cast<std::size_t>(height);
  const std::uint8_t *yPlane = src;
  const std::uint8_t *uvPlane = src + yPlaneBytes;
  const std::size_t uStride = static_cast<std::size_t>(stride) / 2u;
  const std::size_t uPlaneBytes = uStride * static_cast<std::size_t>((height + 1) / 2);
  const std::uint8_t *vPlane = uvPlane + uPlaneBytes;

  auto clamp8 = [](int v) noexcept -> std::uint8_t {
    return static_cast<std::uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
  };

  for (int y = 0; y < height; ++y) {
    const std::uint8_t *yRow = yPlane + static_cast<std::size_t>(y) * stride;
    std::uint8_t *dstRow = outRgba.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * 4u;
    const int cy = y >> 1;
    for (int x = 0; x < width; ++x) {
      const int Y = static_cast<int>(yRow[x]);
      int U = 128;
      int V = 128;
      const int cx = x >> 1;
      if (fmt == SurfaceFormat::NV12) {
        const std::size_t uvOff = static_cast<std::size_t>(cy) * stride + static_cast<std::size_t>(cx) * 2u;
        U = static_cast<int>(uvPlane[uvOff]);
        V = static_cast<int>(uvPlane[uvOff + 1u]);
      } else {
        const std::size_t uvOff = static_cast<std::size_t>(cy) * uStride + static_cast<std::size_t>(cx);
        U = static_cast<int>(uvPlane[uvOff]);
        V = static_cast<int>(vPlane[uvOff]);
      }
      const int c = Y - 16;
      const int d = U - 128;
      const int e = V - 128;
      const int r = (298 * c + 409 * e + 128) >> 8;
      const int g = (298 * c - 100 * d - 208 * e + 128) >> 8;
      const int b = (298 * c + 516 * d + 128) >> 8;
      dstRow[x * 4 + 0] = clamp8(r);
      dstRow[x * 4 + 1] = clamp8(g);
      dstRow[x * 4 + 2] = clamp8(b);
      dstRow[x * 4 + 3] = 255u;
    }
  }
}

struct HostSurface {
  std::uint32_t id = 0;
  std::uint16_t width = 0;
  std::uint16_t height = 0;
  std::uint32_t stride = 0;
  std::size_t frameBytes = 0;
  SurfaceFormat format = SurfaceFormat::RGBA8888;
  std::uint8_t bufferCount = 1;
  BackingKind backing = BackingKind::Inline;
  bool preferHwLayer = false;

  ShmRegion shm;
  std::vector<std::uint8_t> inlineStorage;
  std::vector<std::uint8_t> rgbaScratch;

  std::uint8_t activeBuffer = 0;
  bool hasCommitted = false;
  bool imageDirty = false;
  bool bufferPendingRelease = false;
  std::int32_t scrollX = 0;
  std::int32_t scrollY = 0;
  std::uint64_t commitCount = 0;

  skia::Sp<skia::SkImage> cachedImage;
  std::shared_ptr<skiff::scene::HostLayer> hwLayer;

  [[nodiscard]] const std::uint8_t *activeBufferPtr() const noexcept {
    if (!hasCommitted || activeBuffer >= bufferCount) return nullptr;
    const std::size_t off = static_cast<std::size_t>(activeBuffer) * frameBytes;
    if (backing == BackingKind::ShmFd) {
      if (!shm.valid() || off + frameBytes > shm.size()) return nullptr;
      return shm.bytes().data() + off;
    }
    if (off + frameBytes > inlineStorage.size()) return nullptr;
    return inlineStorage.data() + off;
  }

  void uploadToHwLayer(const std::vector<WireIRect> &dirtyRects) {
    if (!hwLayer) return;
    const std::uint8_t *src = activeBufferPtr();
    if (!src) return;

    std::size_t dstRowBytes = 0;
    void *dstVoid = hwLayer->pixels(dstRowBytes);
    if (!dstVoid || dstRowBytes < static_cast<std::size_t>(width) * 4u) return;
    auto *dst = static_cast<std::uint8_t *>(dstVoid);

    const std::uint8_t *rgbaSrc = src;
    std::size_t rgbaStride = stride;
    if (format == SurfaceFormat::NV12 || format == SurfaceFormat::I420) {
      convertYuv420ToRgba(format, width, height, stride, src, rgbaScratch);
      rgbaSrc = rgbaScratch.data();
      rgbaStride = static_cast<std::size_t>(width) * 4u;
    }

    auto copyRect = [&](const WireIRect &r) {
      const int x0 = std::clamp<int>(r.x, 0, width);
      const int y0 = std::clamp<int>(r.y, 0, height);
      const int x1 = std::clamp<int>(r.x + r.width, x0, width);
      const int y1 = std::clamp<int>(r.y + r.height, y0, height);
      if (x1 <= x0 || y1 <= y0) return;

      for (int y = y0; y < y1; ++y) {
        const std::uint8_t *sRow = rgbaSrc + static_cast<std::size_t>(y) * rgbaStride + static_cast<std::size_t>(x0) * 4u;
        std::uint8_t *dRow = dst + static_cast<std::size_t>(y) * dstRowBytes + static_cast<std::size_t>(x0) * 4u;
        if (format == SurfaceFormat::BGRA8888) {
          for (int x = 0; x < (x1 - x0); ++x) {
            dRow[x * 4 + 0] = sRow[x * 4 + 2];
            dRow[x * 4 + 1] = sRow[x * 4 + 1];
            dRow[x * 4 + 2] = sRow[x * 4 + 0];
            dRow[x * 4 + 3] = sRow[x * 4 + 3];
          }
        } else {
          std::memcpy(dRow, sRow, static_cast<std::size_t>(x1 - x0) * 4u);
        }
      }
      hwLayer->drawn(skia::SkIRect::MakeLTRB(x0, y0, x1, y1));
    };

    if (dirtyRects.empty()) {
      copyRect(WireIRect{0, 0, width, height});
    } else {
      for (const auto &r : dirtyRects) copyRect(r);
    }
  }

  void ensureSkiaImage() {
    if (!imageDirty && cachedImage) return;
    imageDirty = false;
    const std::uint8_t *src = activeBufferPtr();
    if (!src || width == 0 || height == 0) return;

    if (format == SurfaceFormat::RGBA8888 && stride == static_cast<std::uint32_t>(width) * 4u) {
      cachedImage = skia::imageFromRGBA(width, height, src);
      return;
    }

    if (format == SurfaceFormat::RGBA8888) {
      const std::size_t tightRow = static_cast<std::size_t>(width) * 4u;
      rgbaScratch.resize(tightRow * height);
      for (int y = 0; y < height; ++y) {
        std::memcpy(rgbaScratch.data() + static_cast<std::size_t>(y) * tightRow,
                    src + static_cast<std::size_t>(y) * stride, tightRow);
      }
      cachedImage = skia::imageFromRGBA(width, height, rgbaScratch.data());
      return;
    }

    if (format == SurfaceFormat::BGRA8888) {
      const std::size_t tightRow = static_cast<std::size_t>(width) * 4u;
      rgbaScratch.resize(tightRow * height);
      for (int y = 0; y < height; ++y) {
        const std::uint8_t *sRow = src + static_cast<std::size_t>(y) * stride;
        std::uint8_t *dRow = rgbaScratch.data() + static_cast<std::size_t>(y) * tightRow;
        for (int x = 0; x < width; ++x) {
          dRow[x * 4 + 0] = sRow[x * 4 + 2];
          dRow[x * 4 + 1] = sRow[x * 4 + 1];
          dRow[x * 4 + 2] = sRow[x * 4 + 0];
          dRow[x * 4 + 3] = sRow[x * 4 + 3];
        }
      }
      cachedImage = skia::imageFromRGBA(width, height, rgbaScratch.data());
      return;
    }

    convertYuv420ToRgba(format, width, height, stride, src, rgbaScratch);
    cachedImage = skia::imageFromRGBA(width, height, rgbaScratch.data());
  }
};

struct HostStore {
  std::unordered_map<std::uint64_t, std::unique_ptr<HostNode>> nodes;
  std::unordered_map<std::uint32_t, skia::Sp<skia::SkImage>> bitmaps;
  std::unordered_map<std::uint32_t, std::unique_ptr<HostSurface>> surfaces;
  std::vector<SurfaceRelease> pendingReleases;
  skiff::scene::LayerHost *layerHost = nullptr;
  float surfaceOffsetX = 0.0f;
  float surfaceOffsetY = 0.0f;
  std::uint64_t rootId = 0;

  [[nodiscard]] HostNode *find(std::uint64_t id) const noexcept {
    auto it = nodes.find(id);
    return it != nodes.end() ? it->second.get() : nullptr;
  }

  [[nodiscard]] HostSurface *findSurface(std::uint32_t id) const noexcept {
    auto it = surfaces.find(id);
    return it != surfaces.end() ? it->second.get() : nullptr;
  }
};

template <class P>
void drawWireSurface(P &p, HostStore &store, std::uint32_t surfaceId,
                     const skia::SkRect &src, const skia::SkRect &dst,
                     float alpha, float cornerRadius,
                     skiff::paint::Painter::Sampling sampling) {
  HostSurface *surf = store.findSurface(surfaceId);
  if (!surf || !surf->hasCommitted) return;

  if (surf->hwLayer) {
    const skia::SkIRect place = skia::SkIRect::MakeLTRB(
        static_cast<int>(std::lround(dst.fLeft + store.surfaceOffsetX)),
        static_cast<int>(std::lround(dst.fTop + store.surfaceOffsetY)),
        static_cast<int>(std::lround(dst.fRight + store.surfaceOffsetX)),
        static_cast<int>(std::lround(dst.fBottom + store.surfaceOffsetY)));
    surf->hwLayer->show(place, surf->scrollX, surf->scrollY);
    if (skia::SkCanvas *cv = p.canvas()) {
      if (cornerRadius > 0.0f) {
        p.save();
        p.clipRounded(dst, cornerRadius);
      }
      skia::SkPaint clear;
      clear.setBlendMode(skia::SkBlendMode::kClear);
      cv->drawRect(dst, clear);
      if (cornerRadius > 0.0f) {
        p.restore();
      }
    }
  } else {
    surf->ensureSkiaImage();
    if (surf->cachedImage) {
      if (cornerRadius > 0.0f) {
        p.save();
        p.clipRounded(dst, cornerRadius);
      }
      const bool hasSrc = !src.isEmpty();
      if (hasSrc) {
        p.imagePart(surf->cachedImage.get(), src, dst, alpha, sampling);
      } else if (surf->scrollX != 0 || surf->scrollY != 0) {
        const float sx = static_cast<float>(std::clamp<int>(surf->scrollX, 0, surf->width));
        const float sy = static_cast<float>(std::clamp<int>(surf->scrollY, 0, surf->height));
        const skia::SkRect crop = skia::SkRect::MakeLTRB(
            sx, sy, static_cast<float>(surf->width), static_cast<float>(surf->height));
        p.imagePart(surf->cachedImage.get(), crop, dst, alpha, sampling);
      } else {
        p.image(surf->cachedImage.get(), dst, alpha, sampling);
      }
      if (cornerRadius > 0.0f) {
        p.restore();
      }
    }
  }

  if (surf->bufferPendingRelease) {
    store.pendingReleases.push_back(SurfaceRelease{surfaceId, surf->activeBuffer});
    surf->bufferPendingRelease = false;
  }
}

template <class P>
void replayWireCmds(P &p, const std::vector<WireDrawCmd> &cmds, float alpha, HostStore &store) {
  auto lookup = [&](std::uint32_t id) -> const skia::SkImage * {
    auto it = store.bitmaps.find(id);
    return it != store.bitmaps.end() ? it->second.get() : nullptr;
  };
  auto buildPath = [&](const WirePath &wp) {
    typename P::Path path;
    for (const auto &step : wp.steps) {
      spl::visit(spl::overloaded{
          [&](const path_op::Move &m) { path.moveTo(m.x, m.y); },
          [&](const path_op::Line &l) { path.lineTo(l.x, l.y); },
          [&](const path_op::Quad &q) { path.quadTo(q.x1, q.y1, q.x, q.y); },
          [&](const path_op::Cubic &c) { path.cubicTo(c.x1, c.y1, c.x2, c.y2, c.x, c.y); },
          [&](const path_op::Close &) { path.close(); },
      }, step);
    }
    return path;
  };

  for (const auto &cmd : cmds) {
    spl::visit(spl::overloaded{
        [&](const draw_cmd::Save &) { p.save(); },
        [&](const draw_cmd::Restore &) { p.restore(); },
        [&](const draw_cmd::Translate &c) { p.translate(c.dx, c.dy); },
        [&](const draw_cmd::Rotate &c) { p.rotate(c.degrees); },
        [&](const draw_cmd::ClipRect &c) { p.clipRect(fromWireRect(c.rect)); },
        [&](const draw_cmd::ClipRounded &c) { p.clipRounded(fromWireRect(c.rect), c.radius); },
        [&](const draw_cmd::ClipOval &c) { p.clipOval(fromWireRect(c.oval)); },
        [&](const draw_cmd::ClipRRect &c) { p.clip(fromWireRRect(c.shape)); },
        [&](const draw_cmd::Layer &c) { p.layer(c.alpha * alpha); },
        [&](const draw_cmd::EndLayer &) { p.endLayer(); },
        [&](const draw_cmd::Line &c) {
          p.line(c.x1, c.y1, c.x2, c.y2, c.width, c.colour.value, c.alpha * alpha, fromWireCap(c.cap.value));
        },
        [&](const draw_cmd::Arc &c) {
          p.arc(fromWireRect(c.oval), c.startDegrees, c.sweepDegrees, c.width, c.colour.value, c.alpha * alpha);
        },
        [&](const draw_cmd::FillArc &c) {
          p.fillArc(fromWireRect(c.oval), c.startDegrees, c.sweepDegrees, c.colour.value, c.alpha * alpha);
        },
        [&](const draw_cmd::Circle &c) { p.circle(c.cx, c.cy, c.r, c.colour.value, c.alpha * alpha); },
        [&](const draw_cmd::StrokeCircle &c) {
          p.strokeCircle(c.cx, c.cy, c.r, c.width, c.colour.value, c.alpha * alpha);
        },
        [&](const draw_cmd::FillRect &c) { p.fillRect(fromWireRect(c.rect), c.colour.value, c.alpha * alpha); },
        [&](const draw_cmd::FillRounded &c) {
          p.fillRounded(fromWireRect(c.rect), c.radius, c.colour.value, c.alpha * alpha);
        },
        [&](const draw_cmd::StrokeRounded &c) {
          p.strokeRounded(fromWireRect(c.rect), c.radius, c.colour.value, c.width, c.alpha * alpha);
        },
        [&](const draw_cmd::FillRRect &c) { p.fill(fromWireRRect(c.shape), c.colour.value, c.alpha * alpha); },
        [&](const draw_cmd::StrokeRRect &c) {
          p.stroke(fromWireRRect(c.shape), c.width, c.colour.value, c.alpha * alpha);
        },
        [&](const draw_cmd::FillPath &c) {
          auto path = buildPath(c.path);
          p.fill(path, c.colour.value, c.alpha * alpha);
        },
        [&](const draw_cmd::StrokePath &c) {
          auto path = buildPath(c.path);
          p.stroke(path, c.width, c.colour.value, c.alpha * alpha, fromWireCap(c.cap.value), c.roundJoin);
        },
        [&](const draw_cmd::VerticalGradient &c) {
          p.verticalGradient(fromWireRect(c.rect), c.top.value, c.bottom.value, c.alpha * alpha);
        },
        [&](const draw_cmd::Text &c) {
          auto pm = c.monospace ? p.monospaced(true) : p;
          if (c.italic) {
            pm.text(c.str, c.x, c.y, c.size, c.colour.value, c.alpha * alpha, skiff::paint::TextFace{c.bold, true});
          } else {
            pm.text(c.str, c.x, c.y, c.size, c.colour.value, c.alpha * alpha, c.bold);
          }
        },
        [&](const draw_cmd::TextClipped &c) {
          auto pm = c.monospace ? p.monospaced(true) : p;
          if (c.elided) {
            pm.textElided(c.str, c.x, c.y, c.maxW, c.size, c.colour.value, c.alpha * alpha, c.bold);
          } else if (c.centered && c.maxW > 0.0f) {
            pm.textCenteredClipped(c.str, c.x, c.y, c.maxW, c.size, c.colour.value, c.alpha * alpha, c.bold);
          } else if (c.centered) {
            pm.textCentered(c.str, c.x, c.y, c.size, c.colour.value, c.alpha * alpha, c.bold);
          } else {
            pm.textClipped(c.str, c.x, c.y, c.maxW, c.size, c.colour.value, c.alpha * alpha, c.bold);
          }
        },
        [&](const draw_cmd::TextBox &c) {
          auto pm = c.monospace ? p.monospaced(true) : p;
          const auto box = fromWireRect(c.box);
          if (c.mode.value == 1) {
            pm.textCentredIn(box, c.str, c.size, c.colour.value, c.alpha * alpha, c.bold, c.inset);
          } else if (c.mode.value == 2) {
            pm.textElidedIn(box, c.str, c.size, c.colour.value, c.alpha * alpha, c.bold, c.inset);
          } else {
            pm.textIn(box, c.str, c.size, c.colour.value, c.alpha * alpha, c.bold, c.inset);
          }
        },
        [&](const draw_cmd::TextShadowed &c) {
          auto pm = c.monospace ? p.monospaced(true) : p;
          pm.textShadowed(c.str, c.cx, c.y, c.size, c.colour.value, c.alpha * alpha);
        },
        [&](const draw_cmd::Image &c) {
          if (const skia::SkImage *img = lookup(c.imageId)) {
            if (c.filled) p.imageFilled(img, fromWireRect(c.dst), c.alpha * alpha);
            else p.image(img, fromWireRect(c.dst), c.alpha * alpha, fromWireSampling(c.sampling.value));
          }
        },
        [&](const draw_cmd::ImagePart &c) {
          if (const skia::SkImage *img = lookup(c.imageId)) {
            p.imagePart(img, fromWireRect(c.src), fromWireRect(c.dst), c.alpha * alpha, fromWireSampling(c.sampling.value));
          }
        },
        [&](const draw_cmd::ImageThroughRRect &c) {
          if (const skia::SkImage *img = lookup(c.imageId)) {
            p.imageThrough(fromWireRRect(c.shape), img, fromWireRect(c.dst), c.alpha * alpha, fromWireSampling(c.sampling.value));
          }
        },
        [&](const draw_cmd::Surface &c) {
          drawWireSurface(p, store, c.surfaceId, fromWireRect(c.src), fromWireRect(c.dst),
                          c.alpha * alpha, c.cornerRadius, fromWireSampling(c.sampling.value));
        },
    }, cmd);
  }
}

} // namespace detail

// Retained-mode server node backed directly by skiff's real layout, Text, and Skia painter.
class HostNode : public skiff::scene::Node {
public:
  HostNode(detail::HostStore *store, std::uint64_t remoteId) noexcept
      : fStore(store), fRemoteId(remoteId) {}

  [[nodiscard]] std::uint64_t remoteId() const noexcept { return fRemoteId; }
  [[nodiscard]] bool acceptsInput() const noexcept { return fPressable; }

  void applyWire(const WireNode &wn, bool isRoot) {
    fPressable = wn.pressable;
    fChildren = wn.children;
    fLook = wn.look;

    // Apply full scene::State from WireState
    const WireState &w = wn.state;
    fState.fVisible = w.visible;
    fState.fMasking = w.masking;
    fState.fOutOfFlow = w.outOfFlow;
    fState.fRevealOnHover = w.revealOnHover;
    fState.fRelativeSizeAxes = isRoot ? scene::Axes(scene::axes::kBoth) : fromWireAxes(w.relativeSize);
    fState.fAutoSizeAxes = isRoot ? scene::Axes{} : fromWireAxes(w.autoSize);
    fState.fGrowAxes = fromWireAxes(w.grow);
    fState.fShrinkAxes = fromWireAxes(w.shrink);
    // (The arrow of one that says none comes as an arrow: none said here too.)
    if (const scene::Cursor shape = fromWireCursor(w.cursor.value); scene::isArrow(shape))
      fState.fCursor.reset();
    else
      fState.fCursor = shape;

    fState.fWidth = isRoot ? 1.0f : w.width;
    fState.fHeight = isRoot ? 1.0f : w.height;
    if (!isRoot && w.hintBounds) {
      const float hw = w.hintBounds->right - w.hintBounds->left;
      const float hh = w.hintBounds->bottom - w.hintBounds->top;
      if (fState.fWidth == 0.0f && hw > 0.0f && !w.relativeSize.x && !w.autoSize.x && !w.grow.x) fState.fWidth = hw;
      if (fState.fHeight == 0.0f && hh > 0.0f && !w.relativeSize.y && !w.autoSize.y && !w.grow.y) fState.fHeight = hh;
    }

    fState.fX = w.x.value_or(0.0f);
    fState.fY = w.y.value_or(0.0f);
    fState.fMinWidth = w.minWidth.value_or(0.0f);
    fState.fMaxWidth = w.maxWidth.value_or(0.0f);
    fState.fMinHeight = w.minHeight.value_or(0.0f);
    fState.fMaxHeight = w.maxHeight.value_or(0.0f);
    fState.fAlignSelf = w.alignSelf ? std::optional<scene::Align>{scene::Align{*w.alignSelf}} : std::nullopt;
    fState.fDepth = w.depth.value_or(0.0f);
    fState.fAnchor = w.anchor ? scene::Anchor{w.anchor->x, w.anchor->y} : scene::anchor::kTopLeft;
    fState.fOrigin = w.origin ? scene::Anchor{w.origin->x, w.origin->y} : scene::anchor::kTopLeft;
    fState.fMargin = w.margin ? scene::Margin{w.margin->top, w.margin->right, w.margin->bottom, w.margin->left} : scene::Margin{};
    fState.fPadding = w.padding ? scene::Margin{w.padding->top, w.padding->right, w.padding->bottom, w.padding->left} : scene::Margin{};
    fState.fScale = w.scale.value_or(1.0f);
    fState.fAlpha = w.alpha.value_or(1.0f);
    fState.fShiftX = w.shiftX.value_or(0.0f);
    fState.fShiftY = w.shiftY.value_or(0.0f);
    fState.fCornerRadius = w.cornerRadius.value_or(0.0f);
    fState.fCorners = w.corners
        ? std::optional<scene::Corners>{scene::Corners{w.corners->topLeft, w.corners->topRight, w.corners->bottomRight, w.corners->bottomLeft}}
        : std::nullopt;
    if (w.tail) {
      fState.fTail = scene::Tail{
          .side = w.tail->rightSide ? scene::TailSide{scene::tail_side::right{}} : scene::TailSide{scene::tail_side::left{}},
          .width = w.tail->width,
          .height = w.tail->height,
          .shown = w.tail->shown,
      };
    } else {
      fState.fTail.reset();
    }
    fState.fBackground = w.background ? std::optional<skia::SkColor>{w.background->value} : std::nullopt;
    fState.fHoverBackground = w.hoverBackground ? std::optional<skia::SkColor>{w.hoverBackground->value} : std::nullopt;
    fState.fSelectedBackground = w.selectedBackground ? std::optional<skia::SkColor>{w.selectedBackground->value} : std::nullopt;
    fState.fFocusBackground = w.focusBackground ? std::optional<skia::SkColor>{w.focusBackground->value} : std::nullopt;
    fState.fGradient = w.gradient ? std::optional<scene::Gradient>{scene::Gradient{w.gradient->top.value, w.gradient->bottom.value}} : std::nullopt;
    fState.fShadow = w.shadow ? std::optional<scene::Shadow>{scene::Shadow{w.shadow->colour.value, w.shadow->offsetY}} : std::nullopt;
    fState.fBorder = w.border ? std::optional<scene::Border>{scene::Border{w.border->colour.value, w.border->width}} : std::nullopt;

    // Sync look-specific backing nodes (Flow options / Skia Text / Scroll offset)
    spl::visit(spl::overloaded{
        [&](const wire_look::Flow &fl) {
          fFlowOpts = fromWireFlow(fl.options);
          fText.reset();
        },
        [&](const wire_look::Words &wd) {
          if (!fText) fText.emplace("", wd.size, wd.colour.value);
          fText->setText(wd.text);
          fText->setFontSize(wd.size);
          fText->setColour(wd.colour.value);
          fText->setBold(wd.bold);
          fText->setElided(wd.elided);
          if (wd.wrapped) fText->setWrapped(*wd.wrapped);
          if (!wd.styles.empty()) {
            std::vector<scene::TextStyled> styles;
            styles.reserve(wd.styles.size());
            for (const auto &ws : wd.styles) {
              scene::TextStyled ts{};
              ts.first = ws.first;
              ts.last = ws.last;
              ts.strong = ws.strong;
              ts.emphasis = ws.emphasis;
              ts.struck = ws.struck;
              ts.code = ws.code;
              ts.quote = ws.quote;
              ts.underline = ws.underline;
              ts.spoiler = ws.spoiler;
              ts.marked = ws.marked;
              ts.block = ws.block;
              ts.depth = ws.depth;
              if (ws.colour) ts.colour = ws.colour->value;
              if (ws.background) ts.background = ws.background->value;
              ts.scale = ws.scale;
              styles.push_back(std::move(ts));
            }
            fText->setStyles(std::move(styles), wd.quoteColour.value);
          }
          if (!wd.links.empty()) {
            std::vector<scene::TextLink> links;
            links.reserve(wd.links.size());
            for (const auto &wl : wd.links) {
              links.push_back(scene::TextLink{wl.first, wl.last, wl.target, wl.pill, wl.picture, wl.plain});
            }
            fText->setLinks(std::move(links), wd.linkColour.value);
          }
        },
        [&](const wire_look::Field &fd) {
          if (!fText) fText.emplace("", fd.size, fd.colour.value);
          const bool empty = fd.text.empty();
          std::string shown = fd.masked && !empty ? std::string(fd.text.size(), '*') : (empty ? fd.placeholder : fd.text);
          fText->setText(std::move(shown));
          fText->setFontSize(fd.size);
          fText->setColour(empty ? ((fd.colour.value & 0x00FFFFFFu) | 0x88000000u) : fd.colour.value);
          fText->setBold(false);
          fText->setElided(!fd.multiline);
        },
        [&](const wire_look::Scrolled &sc) {
          fScrollOffset = sc.offset;
          fText.reset();
        },
        [&](const auto &) {
          fText.reset();
        },
    }, fLook);

    this->invalidateLayout();
    this->markDamaged();
  }

  void setScrollOffset(float offset) {
    fScrollOffset = offset;
    this->invalidateLayout();
    this->markDamaged();
  }

  void forEachChild(auto &&f) {
    for (std::uint64_t cid : fChildren) {
      if (HostNode *child = fStore->find(cid)) {
        f(*child);
      }
    }
  }

  void measure(const skia::SkRect &parent) {
    if (!fText) return;
    // Sync relevant layout constraints into backing skiff::nodes::Text, run real FreeType measure,
    // then copy the measured size back to this HostNode's State.
    fText->fState.fWidth = fState.fWidth;
    fText->fState.fHeight = fState.fHeight;
    fText->fState.fRelativeSizeAxes = fState.fRelativeSizeAxes;
    fText->fState.fAutoSizeAxes = fState.fAutoSizeAxes;
    fText->fState.fGrowAxes = fState.fGrowAxes;
    fText->fState.fShrinkAxes = fState.fShrinkAxes;
    fText->fState.fShrunkTo = fState.fShrunkTo;
    fText->fState.fMinWidth = fState.fMinWidth;
    fText->fState.fMaxWidth = fState.fMaxWidth;
    fText->fState.fMinHeight = fState.fMinHeight;
    fText->fState.fMaxHeight = fState.fMaxHeight;
    fText->fState.fMargin = fState.fMargin;
    fText->fState.fPadding = fState.fPadding;
    fText->fState.fScale = fState.fScale;
    fText->measure(parent);
    fState.fWidth = fText->fState.fWidth;
    fState.fHeight = fText->fState.fHeight;
    fState.fCutOwn = fText->fState.fCutOwn;
  }

  void layoutChildren() {
    if (spl::holds_alternative<wire_look::Flow>(fLook)) {
      skiff::nodes::detail::Flowing<HostNode>{*this, fFlowOpts}.layout();
    } else {
      skiff::scene::layoutChildrenInContentBox(*this);
      if (spl::holds_alternative<wire_look::Scrolled>(fLook) && fScrollOffset != 0.0f) {
        this->forEachChild([&](HostNode &child) {
          child.fState.fShiftY -= fScrollOffset;
        });
      }
    }
  }

  template <class Hooks, class P>
  void drawSelf(Hooks &hooks, P &p, float alpha) {
    const skia::SkColor boxCol = spl::visit(spl::overloaded{
        [](const wire_look::Box &b) -> skia::SkColor { return b.colour ? b.colour->value : 0u; },
        [](const auto &) -> skia::SkColor { return 0u; },
    }, fLook);
    const std::optional<skia::SkColor> colour = skiff::scene::detail::paintUnder(hooks, fState, boxCol, p, alpha);
    if (colour) {
      p.fillRounded(fState.fBounds, fState.fCornerRadius, *colour, alpha);
    }
    skiff::scene::detail::paintOver(hooks, fState, p, alpha);

    if (fText) {
      fText->fState.fBounds = fState.fBounds;
      fText->fState.fPadding = fState.fPadding;
      fText->fState.fAlpha = fState.fAlpha;
      fText->fState.fVisible = fState.fVisible;
      fText->drawSelf(p, alpha);
    } else if (const auto *surf = spl::get_if<wire_look::Surface>(&fLook)) {
      detail::drawWireSurface(p, *fStore, surf->surfaceId, skia::SkRect::MakeEmpty(),
                              fState.fBounds, surf->alpha * alpha, fState.fCornerRadius,
                              detail::fromWireSampling(surf->sampling.value));
    } else if (const auto *drawn = spl::get_if<wire_look::Drawn>(&fLook)) {
      if (!drawn->cmds.empty()) {
        const float dx = fState.fBounds.fLeft - drawn->originX;
        const float dy = fState.fBounds.fTop - drawn->originY;
        const bool shifted = (dx != 0.0f || dy != 0.0f);
        if (shifted) {
          p.save();
          p.translate(dx, dy);
        }
        detail::replayWireCmds(p, drawn->cmds, alpha, *fStore);
        if (shifted) {
          p.restore();
        }
      }
    }
  }

  // Hit-test in reverse paint order (depth descending, later sibling on top).
  [[nodiscard]] const HostNode *hitTest(float x, float y) const {
    if (!fState.fVisible) return nullptr;
    const skia::SkRect box = fState.shownBounds();
    const bool inside = (x >= box.fLeft && x <= box.fRight && y >= box.fTop && y <= box.fBottom);
    if (fState.fMasking && !inside) return nullptr;

    // Gather visible children sorted by ascending depth, then probe in reverse.
    std::vector<const HostNode *> kids;
    kids.reserve(fChildren.size());
    for (std::uint64_t cid : fChildren) {
      if (const HostNode *c = fStore->find(cid)) kids.push_back(c);
    }
    std::stable_sort(kids.begin(), kids.end(), [](const HostNode *a, const HostNode *b) {
      return a->fState.fDepth < b->fState.fDepth;
    });
    for (auto it = kids.rbegin(); it != kids.rend(); ++it) {
      if (const HostNode *hit = (*it)->hitTest(x, y)) return hit;
    }
    if (inside && fPressable) return this;
    return nullptr;
  }

private:
  detail::HostStore *fStore = nullptr;
  std::uint64_t fRemoteId = 0;
  bool fPressable = false;
  WireLook fLook{wire_look::Box{}};
  scene::FlowOptions fFlowOpts{};
  float fScrollOffset = 0.0f;
  std::optional<skiff::nodes::Text> fText;
  std::vector<std::uint64_t> fChildren;
};

struct HostRoot : public skiff::scene::Node {
  detail::HostStore *fStore = nullptr;

  explicit HostRoot(detail::HostStore *store) noexcept : fStore(store) {
    fState.fRelativeSizeAxes = scene::axes::kBoth;
    fState.fWidth = 1.0f;
    fState.fHeight = 1.0f;
  }

  void forEachChild(auto &&f) {
    if (fStore && fStore->rootId != 0) {
      if (HostNode *root = fStore->find(fStore->rootId)) {
        f(*root);
      }
    }
  }

  void layoutChildren() {
    skiff::scene::layoutChildrenInContentBox(*this);
  }
};

struct HostStats {
  std::size_t liveNodes = 0;
  std::size_t cachedBitmaps = 0;
  std::size_t liveSurfaces = 0;
  std::size_t hwLayerSurfaces = 0;
  std::uint32_t lastFrameSeq = 0;
};

class Host {
public:
  Host(std::uint16_t width, std::uint16_t height, float scale = 1.0f,
       skiff::scene::LayerHost *layerHost = nullptr)
      : fStore(std::make_unique<detail::HostStore>()),
        fScene(std::in_place, fStore.get()),
        fWidth(width),
        fHeight(height),
        fScale(scale) {
    setLayerHost(layerHost);
  }

  void setLayerHost(skiff::scene::LayerHost *layerHost) noexcept {
    fStore->layerHost = layerHost;
    fHostCaps.hostLayer = (layerHost != nullptr);
  }

  void setSurfaceOffset(float x, float y) noexcept {
    fStore->surfaceOffsetX = x;
    fStore->surfaceOffsetY = y;
  }

  void setShmEnabled(bool enabled) noexcept { fHostCaps.shmFd = enabled; }

  // Decode and apply a ClientMsg from a skiff.wire client (with optional attached
  // SCM_RIGHTS fd for ShmFd SurfaceCreate).
  // For ClientHello, returns the bolt-encoded ServerHello reply bytes.
  [[nodiscard]] std::expected<std::optional<std::vector<std::byte>>, bolt::error> receive(
      std::span<const std::byte> wireBytes, int attachedFd = -1) {
    auto msgExp = decodeClientMsg(wireBytes);
    if (!msgExp) {
      if (attachedFd >= 0) {
        (void)ShmRegion::mapOwned(attachedFd, 0);  // closes fd
      }
      return std::unexpected(msgExp.error());
    }
    return receiveMsg(*msgExp, attachedFd);
  }

  [[nodiscard]] std::expected<std::optional<std::vector<std::byte>>, bolt::error> receivePacket(WirePacket &pkt) {
    const int fd = pkt.fds.empty() ? -1 : pkt.takeFd(0);
    return receive(pkt.payload, fd);
  }

  [[nodiscard]] std::optional<std::vector<std::byte>> receiveMsg(const ClientMsg &msg, int attachedFd = -1) {
    return spl::visit(spl::overloaded{
        [&](const ClientHello &hello) -> std::optional<std::vector<std::byte>> {
          if (attachedFd >= 0) (void)ShmRegion::mapOwned(attachedFd, 0);
          ServerHello reply{};
          reply.serverSchemaHash = kWireSchemaHash;
          reply.surfaceWidth = fWidth;
          reply.surfaceHeight = fHeight;
          reply.scale = fScale;
          reply.caps = WireCaps{
              .inlineSurface = hello.caps.inlineSurface && fHostCaps.inlineSurface,
              .shmFd = hello.caps.shmFd && fHostCaps.shmFd,
              .dmabufFd = hello.caps.dmabufFd && fHostCaps.dmabufFd,
              .hostLayer = hello.caps.hostLayer && fHostCaps.hostLayer,
              .nv12 = hello.caps.nv12 && fHostCaps.nv12,
              .i420 = hello.caps.i420 && fHostCaps.i420,
          };
          if (hello.licenseTag != kWireLicenseTag) {
            reply.accepted = false;
            reply.reason = reject_reason::IncompatibleLicense{};
            fAccepted = false;
          } else if (hello.schemaHash.value != kWireSchemaHash) {
            reply.accepted = false;
            reply.reason = reject_reason::SchemaMismatch{kWireSchemaHash};
            fAccepted = false;
          } else {
            reply.accepted = true;
            reply.reason = reject_reason::Ok{};
            fAccepted = true;
            fClientName = hello.clientName;
            fMountSlot = hello.mountSlot;
            fNegotiatedCaps = reply.caps;
          }
          return encodeServerMsg(ServerMsg{std::move(reply)});
        },
        [&](const FramePatch &patch) -> std::optional<std::vector<std::byte>> {
          if (attachedFd >= 0) (void)ShmRegion::mapOwned(attachedFd, 0);
          if (!fAccepted) return std::nullopt;
          applyPatch(patch);
          return std::nullopt;
        },
        [&](const SurfaceCreate &sc) -> std::optional<std::vector<std::byte>> {
          if (!fAccepted) {
            if (attachedFd >= 0) (void)ShmRegion::mapOwned(attachedFd, 0);
            return std::nullopt;
          }
          applySurfaceCreate(sc, attachedFd);
          return std::nullopt;
        },
        [&](const SurfaceCommit &sc) -> std::optional<std::vector<std::byte>> {
          if (attachedFd >= 0) (void)ShmRegion::mapOwned(attachedFd, 0);
          if (!fAccepted) return std::nullopt;
          applySurfaceCommit(sc);
          return std::nullopt;
        },
        [&](const SurfaceDestroy &sd) -> std::optional<std::vector<std::byte>> {
          if (attachedFd >= 0) (void)ShmRegion::mapOwned(attachedFd, 0);
          if (!fAccepted) return std::nullopt;
          fStore->surfaces.erase(sd.surfaceId);
          return std::nullopt;
        },
    }, msg);
  }

  void layout() {
    if (!fStore || fStore->rootId == 0) return;
    const auto bounds = skia::SkRect::MakeXYWH(0.0f, 0.0f, static_cast<float>(fWidth), static_cast<float>(fHeight));
    fScene.root().invalidateLayout();
    (void)fScene.layoutIfNeeded(bounds);
    (void)fScene.finishFrame();
  }

  // Draw the retained scene into an existing canvas without clearing it (used by MountSlot).
  void drawInto(skia::SkCanvas *canvas) {
    if (!canvas) return;
    skiff::scene::detail::PlainPaint paint;
    fScene.draw(paint, canvas);
  }

  void draw(skia::SkCanvas *canvas, scene::Colour clearBg = 0xff000000u) {
    if (!canvas) return;
    const auto bounds = skia::SkRect::MakeXYWH(0.0f, 0.0f, static_cast<float>(fWidth), static_cast<float>(fHeight));
    skia::SkPaint bg;
    bg.setColor(clearBg);
    canvas->drawRect(bounds, bg);
    drawInto(canvas);
  }

  // Drain encoded ServerMsg{SurfaceRelease} messages queued during commit/draw.
  [[nodiscard]] std::vector<std::vector<std::byte>> takeSurfaceReleases() {
    std::vector<std::vector<std::byte>> out;
    out.reserve(fStore->pendingReleases.size());
    for (const auto &rel : fStore->pendingReleases) {
      out.push_back(encodeServerMsg(ServerMsg{rel}));
    }
    fStore->pendingReleases.clear();
    return out;
  }

  // Hit-test a pointer click at (x, y) in surface coordinates and encode a
  // reverse InputEvent::Click for the client if a pressable node was hit.
  [[nodiscard]] std::optional<std::vector<std::byte>> click(float x, float y, std::uint8_t button = 0) const {
    const HostNode *root = fStore->find(fStore->rootId);
    if (!root) return std::nullopt;
    const HostNode *hit = root->hitTest(x, y);
    if (!hit) return std::nullopt;
    const skia::SkRect b = hit->fState.shownBounds();
    return encodeServerMsg(ServerMsg{InputEvent{input_event::Click{
        .nodeId = hit->remoteId(),
        .localX = x - b.fLeft,
        .localY = y - b.fTop,
        .button = button,
    }}});
  }

  [[nodiscard]] std::vector<std::byte> textEdit(std::uint64_t nodeId, std::string text) const {
    return encodeServerMsg(ServerMsg{InputEvent{input_event::TextEdit{nodeId, std::move(text)}}});
  }

  [[nodiscard]] std::vector<std::byte> keyEvent(
      std::uint64_t nodeId, scene::Key key, scene::Modifiers mods, bool down, bool repeat = false) const {
    return encodeServerMsg(ServerMsg{InputEvent{input_event::Key{
        nodeId, key.code, toWireModifiers(mods), down, repeat}}});
  }

  [[nodiscard]] std::vector<std::byte> scroll(std::uint64_t nodeId, float offset) const {
    return encodeServerMsg(ServerMsg{InputEvent{input_event::Scroll{nodeId, offset}}});
  }

  [[nodiscard]] std::vector<std::byte> resize(std::uint16_t width, std::uint16_t height, float scale = 1.0f) {
    fWidth = width;
    fHeight = height;
    fScale = scale;
    return encodeServerMsg(ServerMsg{InputEvent{input_event::Resize{width, height, scale}}});
  }

  [[nodiscard]] std::vector<std::byte> visibility(bool visible) const {
    return encodeServerMsg(ServerMsg{InputEvent{input_event::Visibility{visible}}});
  }

  // Hide all DE2 / HostLayer hardware planes owned by this Host (e.g. when its
  // MountSlot scrolls off-screen or its page is deactivated).
  void hideHwLayers() {
    for (auto &[_, surf] : fStore->surfaces) {
      if (surf && surf->hwLayer) {
        surf->hwLayer->show(skia::SkIRect::MakeEmpty(), 0, 0);
      }
    }
  }

  [[nodiscard]] bool accepted() const noexcept { return fAccepted; }
  [[nodiscard]] std::string_view clientName() const noexcept { return fClientName; }
  [[nodiscard]] std::string_view mountSlot() const noexcept { return fMountSlot; }
  [[nodiscard]] const WireCaps &negotiatedCaps() const noexcept { return fNegotiatedCaps; }
  [[nodiscard]] HostStats stats() const noexcept {
    std::size_t hwCount = 0;
    for (const auto &[_, s] : fStore->surfaces) {
      if (s && s->hwLayer) ++hwCount;
    }
    return {fStore->nodes.size(), fStore->bitmaps.size(), fStore->surfaces.size(), hwCount, fLastFrameSeq};
  }
  [[nodiscard]] const HostNode *findNode(std::uint64_t remoteId) const noexcept {
    return fStore->find(remoteId);
  }
  [[nodiscard]] const HostNode *rootNode() const noexcept {
    return fStore->find(fStore->rootId);
  }
  [[nodiscard]] bool surfaceHasHwLayer(std::uint32_t surfaceId) const noexcept {
    const auto *s = fStore->findSurface(surfaceId);
    return s != nullptr && s->hwLayer != nullptr;
  }
  [[nodiscard]] std::uint64_t surfaceCommitCount(std::uint32_t surfaceId) const noexcept {
    const auto *s = fStore->findSurface(surfaceId);
    return s != nullptr ? s->commitCount : 0u;
  }

private:
  void applySurfaceCreate(const SurfaceCreate &sc, int attachedFd) {
    if (sc.width == 0 || sc.height == 0 || sc.bufferCount.value == 0 || sc.bufferCount.value > 4u) {
      if (attachedFd >= 0) (void)ShmRegion::mapOwned(attachedFd, 0);
      return;
    }
    const std::uint32_t minStride = defaultSurfaceStride(sc.format, sc.width);
    const std::uint32_t stride = sc.stride >= minStride ? sc.stride : minStride;
    const std::size_t frameBytes = surfaceBufferBytes(sc.format, sc.width, sc.height, stride);
    const std::size_t totalBytes = frameBytes * static_cast<std::size_t>(sc.bufferCount.value);
    if (frameBytes == 0 || totalBytes > (64u << 20)) {
      if (attachedFd >= 0) (void)ShmRegion::mapOwned(attachedFd, 0);
      return;
    }

    auto surf = std::make_unique<detail::HostSurface>();
    surf->id = sc.surfaceId;
    surf->width = sc.width;
    surf->height = sc.height;
    surf->stride = stride;
    surf->frameBytes = frameBytes;
    surf->format = sc.format;
    surf->bufferCount = sc.bufferCount.value;
    surf->backing = sc.backing;
    surf->preferHwLayer = sc.preferHwLayer;

    if (sc.backing == BackingKind::ShmFd) {
      if (attachedFd < 0) return;
      auto mapped = ShmRegion::mapOwned(attachedFd, totalBytes, false);
      if (!mapped) return;
      surf->shm = std::move(*mapped);
    } else {
      if (attachedFd >= 0) (void)ShmRegion::mapOwned(attachedFd, 0);
      surf->inlineStorage.assign(totalBytes, 0u);
    }

    if (sc.preferHwLayer && fStore->layerHost != nullptr) {
      surf->hwLayer = fStore->layerHost->makeLayer(static_cast<int>(sc.width), static_cast<int>(sc.height));
    }

    fStore->surfaces.insert_or_assign(sc.surfaceId, std::move(surf));
  }

  void applySurfaceCommit(const SurfaceCommit &sc) {
    detail::HostSurface *surf = fStore->findSurface(sc.surfaceId);
    if (!surf || sc.bufferIndex.value >= surf->bufferCount) return;

    // If a previous uncommitted/unrendered buffer was still pending release, release it now.
    if (surf->bufferPendingRelease && surf->activeBuffer != sc.bufferIndex.value) {
      fStore->pendingReleases.push_back(SurfaceRelease{surf->id, surf->activeBuffer});
      surf->bufferPendingRelease = false;
    }

    const std::size_t off = static_cast<std::size_t>(sc.bufferIndex.value) * surf->frameBytes;
    if (surf->backing == BackingKind::Inline) {
      std::uint8_t *dst = surf->inlineStorage.data() + off;
      const bool singleRectPatch =
          (surf->format == SurfaceFormat::RGBA8888 || surf->format == SurfaceFormat::BGRA8888) &&
          sc.dirtyRects.size() == 1u &&
          sc.dirtyRects[0].x >= 0 && sc.dirtyRects[0].y >= 0 &&
          sc.dirtyRects[0].width > 0 && sc.dirtyRects[0].height > 0 &&
          sc.dirtyRects[0].x + sc.dirtyRects[0].width <= static_cast<std::int32_t>(surf->width) &&
          sc.dirtyRects[0].y + sc.dirtyRects[0].height <= static_cast<std::int32_t>(surf->height) &&
          sc.inlinePixels.size() == static_cast<std::size_t>(sc.dirtyRects[0].width) *
                                    static_cast<std::size_t>(sc.dirtyRects[0].height) * 4u;
      if (singleRectPatch) {
        // Carry over previous frame into the new ring slot if switching slots so dirty patch stays intact.
        if (surf->hasCommitted && surf->activeBuffer != sc.bufferIndex.value) {
          const std::size_t prevOff = static_cast<std::size_t>(surf->activeBuffer) * surf->frameBytes;
          std::memcpy(dst, surf->inlineStorage.data() + prevOff, surf->frameBytes);
        }
        const WireIRect &r = sc.dirtyRects[0];
        const std::size_t rowBytes = static_cast<std::size_t>(r.width) * 4u;
        for (std::int32_t y = 0; y < r.height; ++y) {
          const std::size_t dstOff = static_cast<std::size_t>(r.y + y) * surf->stride +
                                     static_cast<std::size_t>(r.x) * 4u;
          std::memcpy(dst + dstOff, sc.inlinePixels.data() + static_cast<std::size_t>(y) * rowBytes, rowBytes);
        }
      } else if (sc.inlinePixels.size() == surf->frameBytes) {
        std::memcpy(dst, sc.inlinePixels.data(), surf->frameBytes);
      } else {
        return;
      }
    }

    surf->activeBuffer = sc.bufferIndex.value;
    surf->scrollX = sc.scrollX;
    surf->scrollY = sc.scrollY;
    surf->hasCommitted = true;
    surf->imageDirty = true;
    surf->bufferPendingRelease = true;
    ++surf->commitCount;

    if (surf->hwLayer) {
      surf->uploadToHwLayer(sc.dirtyRects);
    }
  }

  void applyPatch(const FramePatch &patch) {
    fLastFrameSeq = patch.frameSeq;
    fStore->rootId = patch.rootId;

    for (const auto &bm : patch.bitmaps) {
      if (bm.width > 0 && bm.height > 0 &&
          bm.rgba.size() == static_cast<std::size_t>(bm.width) * static_cast<std::size_t>(bm.height) * 4u) {
        fStore->bitmaps.insert_or_assign(
            bm.imageId, skia::imageFromRGBA(static_cast<int>(bm.width), static_cast<int>(bm.height), bm.rgba.data()));
      }
    }

    for (std::uint64_t gone : patch.removes) {
      fStore->nodes.erase(gone);
    }

    for (const auto &wn : patch.upserts) {
      auto &slot = fStore->nodes[wn.id];
      if (!slot) slot = std::make_unique<HostNode>(fStore.get(), wn.id);
      slot->applyWire(wn, wn.id == patch.rootId);
    }

    for (const auto &sc : patch.scrolls) {
      if (HostNode *n = fStore->find(sc.nodeId)) n->setScrollOffset(sc.offset);
    }
  }

  std::unique_ptr<detail::HostStore> fStore;
  skiff::scene::Scene<HostRoot> fScene;
  std::uint16_t fWidth = 0;
  std::uint16_t fHeight = 0;
  float fScale = 1.0f;
  bool fAccepted = false;
  std::string fClientName;
  std::string fMountSlot;
  WireCaps fHostCaps{.inlineSurface = true, .shmFd = true, .dmabufFd = false, .hostLayer = false, .nv12 = true, .i420 = true};
  WireCaps fNegotiatedCaps{};
  std::uint32_t fLastFrameSeq = 0;
};

// Multi-client compositor mounting independent skiff.wire Hosts into named
// rectangular slots inside a single server-owned Skia canvas / LayerHost.
struct MountSlot {
  std::string name;
  skia::SkRect rect{};
  bool visible = true;
  bool effectivelyVisible = true;
  std::unique_ptr<Host> host;
};

struct SlotClick {
  std::string slotName;
  std::vector<std::byte> wireMsg;
};

struct SlotMessage {
  std::string slotName;
  std::vector<std::byte> wireMsg;
};

class Compositor {
public:
  Host &addSlot(std::string name, const skia::SkRect &rect, float scale = 1.0f,
                skiff::scene::LayerHost *layerHost = nullptr) {
    const auto w = static_cast<std::uint16_t>(std::max(0.0f, rect.width()));
    const auto h = static_cast<std::uint16_t>(std::max(0.0f, rect.height()));
    auto host = std::make_unique<Host>(w, h, scale, layerHost);
    host->setSurfaceOffset(rect.fLeft, rect.fTop);
    Host &ref = *host;
    fSlots.push_back(MountSlot{std::move(name), rect, true, true, std::move(host)});
    return ref;
  }

  [[nodiscard]] Host *findSlot(std::string_view name) noexcept {
    for (auto &slot : fSlots) {
      if (slot.name == name) return slot.host.get();
    }
    return nullptr;
  }

  [[nodiscard]] std::optional<std::vector<std::byte>> setSlotRect(std::string_view name, const skia::SkRect &rect, float scale = 1.0f) {
    for (auto &slot : fSlots) {
      if (slot.name == name) {
        slot.rect = rect;
        slot.host->setSurfaceOffset(rect.fLeft, rect.fTop);
        const auto w = static_cast<std::uint16_t>(std::max(0.0f, rect.width()));
        const auto h = static_cast<std::uint16_t>(std::max(0.0f, rect.height()));
        return slot.host->resize(w, h, scale);
      }
    }
    return std::nullopt;
  }

  [[nodiscard]] std::optional<std::vector<std::byte>> setSlotVisible(std::string_view name, bool visible) {
    for (auto &slot : fSlots) {
      if (slot.name == name) {
        slot.visible = visible;
        if (!visible) {
          if (slot.host) slot.host->hideHwLayers();
          if (slot.effectivelyVisible) {
            slot.effectivelyVisible = false;
            return slot.host ? std::optional<std::vector<std::byte>>{slot.host->visibility(false)} : std::nullopt;
          }
        }
        return std::nullopt;
      }
    }
    return std::nullopt;
  }

  bool removeSlot(std::string_view name) {
    for (auto &s : fSlots) {
      if (s.name == name && s.host) s.host->hideHwLayers();
    }
    const auto erased = std::erase_if(fSlots, [&](const MountSlot &s) { return s.name == name; });
    return erased > 0;
  }

  // Recompute viewport visibility for all slots given the visible window rect
  // and scroll offset. Automatically hides off-screen DE2 HostLayers and emits
  // Visibility(true/false) messages only for slots whose visibility changed.
  [[nodiscard]] std::vector<SlotMessage> updateViewport(
      const skia::SkRect &viewport, float scrollX = 0.0f, float scrollY = 0.0f) {
    std::vector<SlotMessage> msgs;
    for (auto &slot : fSlots) {
      if (!slot.host) continue;
      const skia::SkRect screenRect = slot.rect.makeOffset(-scrollX, -scrollY);
      slot.host->setSurfaceOffset(screenRect.fLeft, screenRect.fTop);
      const bool nowVisible = slot.visible && rectsOverlap(screenRect, viewport);
      if (!nowVisible) {
        slot.host->hideHwLayers();
      }
      if (nowVisible != slot.effectivelyVisible) {
        slot.effectivelyVisible = nowVisible;
        msgs.push_back(SlotMessage{slot.name, slot.host->visibility(nowVisible)});
      }
    }
    return msgs;
  }

  void layoutAll() {
    for (auto &slot : fSlots) {
      if (slot.visible && slot.effectivelyVisible && slot.host) slot.host->layout();
    }
  }

  void drawAll(skia::SkCanvas *canvas) {
    if (!canvas) return;
    for (auto &slot : fSlots) {
      if (!slot.visible || !slot.effectivelyVisible || !slot.host) continue;
      canvas->save();
      canvas->clipRect(slot.rect);
      canvas->translate(slot.rect.fLeft, slot.rect.fTop);
      slot.host->drawInto(canvas);
      canvas->restore();
    }
  }

  // Draw only slots intersecting `viewport` at scroll offset `(scrollX, scrollY)`.
  // Off-screen slots are skipped completely (0 Skia work, 0 SurfaceRelease) and
  // have their DE2 hardware layers hidden.
  void drawAll(skia::SkCanvas *canvas, const skia::SkRect &viewport,
               float scrollX = 0.0f, float scrollY = 0.0f) {
    if (!canvas) return;
    for (auto &slot : fSlots) {
      if (!slot.host) continue;
      const skia::SkRect screenRect = slot.rect.makeOffset(-scrollX, -scrollY);
      if (!slot.visible || !rectsOverlap(screenRect, viewport)) {
        slot.host->hideHwLayers();
        continue;
      }
      slot.host->setSurfaceOffset(screenRect.fLeft, screenRect.fTop);
      const skia::SkRect clip = skia::SkRect::MakeLTRB(
          std::max(screenRect.fLeft, viewport.fLeft),
          std::max(screenRect.fTop, viewport.fTop),
          std::min(screenRect.fRight, viewport.fRight),
          std::min(screenRect.fBottom, viewport.fBottom));
      canvas->save();
      canvas->clipRect(clip);
      canvas->translate(screenRect.fLeft, screenRect.fTop);
      slot.host->drawInto(canvas);
      canvas->restore();
    }
  }

  // Hit-test in reverse slot order (topmost slot first) and route to the hit client.
  [[nodiscard]] std::optional<SlotClick> click(
      float x, float y, float scrollX, float scrollY, std::uint8_t button = 0) const {
    for (auto it = fSlots.rbegin(); it != fSlots.rend(); ++it) {
      const MountSlot &slot = *it;
      if (!slot.visible || !slot.effectivelyVisible || !slot.host) continue;
      const skia::SkRect screenRect = slot.rect.makeOffset(-scrollX, -scrollY);
      if (x < screenRect.fLeft || x > screenRect.fRight || y < screenRect.fTop || y > screenRect.fBottom) {
        continue;
      }
      if (auto msg = slot.host->click(x - screenRect.fLeft, y - screenRect.fTop, button); msg) {
        return SlotClick{slot.name, std::move(*msg)};
      }
    }
    return std::nullopt;
  }

  [[nodiscard]] std::optional<SlotClick> click(float x, float y, std::uint8_t button = 0) const {
    return click(x, y, 0.0f, 0.0f, button);
  }

  [[nodiscard]] std::size_t slotCount() const noexcept { return fSlots.size(); }
  [[nodiscard]] bool isSlotEffectivelyVisible(std::string_view name) const noexcept {
    for (const auto &slot : fSlots) {
      if (slot.name == name) return slot.visible && slot.effectivelyVisible;
    }
    return false;
  }

private:
  [[nodiscard]] static constexpr bool rectsOverlap(const skia::SkRect &a, const skia::SkRect &b) noexcept {
    return a.fLeft < b.fRight && a.fRight > b.fLeft && a.fTop < b.fBottom && a.fBottom > b.fTop;
  }

  std::vector<MountSlot> fSlots;
};

} // namespace skiff::wire
