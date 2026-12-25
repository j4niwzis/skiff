// SPDX-License-Identifier: AGPL-3.0-only
// skiff.wire.client: extracts retained-mode binary FramePatch diffs from any
// standard skiff::scene::Scene (works identically with SKIFF_SKIA=OFF on
// skia_lite or SKIFF_SKIA=ON) and dispatches reverse InputEvents back into
// skiff.bind + skiff.scene.
export module skiff.wire.client;

import std;
import splice;
import bolt;
import skia;
import skiff.core;
import skiff.paint;
import skiff.scene;
import skiff.bind;
export import skiff.wire.proto;
export import skiff.wire.transport;

export namespace skiff::wire {

namespace detail {

[[nodiscard]] inline WireRect toWireRect(const skia::SkRect &r) noexcept {
  return {r.fLeft, r.fTop, r.fRight, r.fBottom};
}

[[nodiscard]] inline WireRRect toWireRRect(const skia::SkRRect &rr) noexcept {
  const auto tl = rr.radii(skia::SkRRect::kUpperLeft_Corner);
  const auto tr = rr.radii(skia::SkRRect::kUpperRight_Corner);
  const auto br = rr.radii(skia::SkRRect::kLowerRight_Corner);
  const auto bl = rr.radii(skia::SkRRect::kLowerLeft_Corner);
  return WireRRect{
      .rect = toWireRect(rr.rect()),
      .topLeftX = tl.fX,
      .topLeftY = tl.fY,
      .topRightX = tr.fX,
      .topRightY = tr.fY,
      .bottomRightX = br.fX,
      .bottomRightY = br.fY,
      .bottomLeftX = bl.fX,
      .bottomLeftY = bl.fY,
  };
}

[[nodiscard]] inline std::uint8_t toWireCap(skiff::paint::Painter::Cap cap) noexcept {
  switch (cap) {
    case skiff::paint::Painter::Cap::butt: return 0;
    case skiff::paint::Painter::Cap::round: return 1;
    case skiff::paint::Painter::Cap::square: return 2;
  }
  return 1;
}

[[nodiscard]] inline std::uint8_t toWireSampling(skiff::paint::Painter::Sampling s) noexcept {
  switch (s) {
    case skiff::paint::Painter::Sampling::sharp: return 0;
    case skiff::paint::Painter::Sampling::linear: return 1;
    case skiff::paint::Painter::Sampling::smooth: return 2;
  }
  return 1;
}

// Painter implementation that records all drawSelf() primitives into compact
// bolt-serializable WireDrawCmd values and collects unseen SkImage bitmaps once.
class WirePainter : public skiff::paint::Painter {
public:
  class Path {
  public:
    Path &moveTo(float x, float y) { fPath.steps.emplace_back(path_op::Move{x, y}); return *this; }
    Path &lineTo(float x, float y) { fPath.steps.emplace_back(path_op::Line{x, y}); return *this; }
    Path &quadTo(float x1, float y1, float x, float y) { fPath.steps.emplace_back(path_op::Quad{x1, y1, x, y}); return *this; }
    Path &cubicTo(float x1, float y1, float x2, float y2, float x, float y) {
      fPath.steps.emplace_back(path_op::Cubic{x1, y1, x2, y2, x, y});
      return *this;
    }
    Path &close() { fPath.steps.emplace_back(path_op::Close{}); return *this; }
    [[nodiscard]] const WirePath &wire() const noexcept { return fPath; }
  private:
    WirePath fPath;
  };

  WirePainter(skia::SkCanvas *discarded, skia::SkFont &font, std::vector<WireDrawCmd> &cmds,
              std::vector<WireBitmap> &newBitmaps, std::unordered_set<std::uint32_t> &sentBitmaps,
              bool mono = false)
      : Painter(discarded, font, mono),
        fCanvas(discarded),
        fFont(&font),
        fCmds(&cmds),
        fNewBitmaps(&newBitmaps),
        fSentBitmaps(&sentBitmaps),
        fMono(mono) {}

  [[nodiscard]] WirePainter monospaced(bool on) const {
    return WirePainter(fCanvas, *fFont, *fCmds, *fNewBitmaps, *fSentBitmaps, on);
  }

  void save() const { fCmds->emplace_back(draw_cmd::Save{}); }
  void restore() const { fCmds->emplace_back(draw_cmd::Restore{}); }
  void translate(float dx, float dy) const { fCmds->emplace_back(draw_cmd::Translate{dx, dy}); }
  void rotate(float degrees) const { fCmds->emplace_back(draw_cmd::Rotate{degrees}); }
  void clipRect(const skia::SkRect &rect) const { fCmds->emplace_back(draw_cmd::ClipRect{toWireRect(rect)}); }
  void clipRounded(const skia::SkRect &rect, float radius) const {
    fCmds->emplace_back(draw_cmd::ClipRounded{toWireRect(rect), radius});
  }
  void clipOval(const skia::SkRect &oval) const { fCmds->emplace_back(draw_cmd::ClipOval{toWireRect(oval)}); }
  void clip(const skia::SkRRect &shape) const { fCmds->emplace_back(draw_cmd::ClipRRect{toWireRRect(shape)}); }
  void layer(float alpha) const { fCmds->emplace_back(draw_cmd::Layer{alpha}); }
  void endLayer() const { fCmds->emplace_back(draw_cmd::EndLayer{}); }

  void line(float x1, float y1, float x2, float y2, float width, skia::SkColor color, float alpha, Cap cap) const {
    fCmds->emplace_back(draw_cmd::Line{x1, y1, x2, y2, width, color, alpha, toWireCap(cap)});
  }
  void line(float x1, float y1, float x2, float y2, float width, skia::SkColor color, float alpha, bool round = true) const {
    fCmds->emplace_back(draw_cmd::Line{x1, y1, x2, y2, width, color, alpha, static_cast<std::uint8_t>(round ? 1 : 0)});
  }
  void arc(const skia::SkRect &oval, float startDegrees, float sweepDegrees, float width, skia::SkColor color, float alpha) const {
    fCmds->emplace_back(draw_cmd::Arc{toWireRect(oval), startDegrees, sweepDegrees, width, color, alpha});
  }
  void fillArc(const skia::SkRect &oval, float startDegrees, float sweepDegrees, skia::SkColor color, float alpha) const {
    fCmds->emplace_back(draw_cmd::FillArc{toWireRect(oval), startDegrees, sweepDegrees, color, alpha});
  }
  void strokeCircle(float cx, float cy, float r, float width, skia::SkColor color, float alpha) const {
    fCmds->emplace_back(draw_cmd::StrokeCircle{cx, cy, r, width, color, alpha});
  }
  void fill(const Path &path, skia::SkColor color, float alpha) const {
    fCmds->emplace_back(draw_cmd::FillPath{path.wire(), color, alpha});
  }
  void fill(const skiff::paint::ErasedPainter::Path &path, skia::SkColor color, float alpha) const {
    Path local;
    path.into(local);
    fCmds->emplace_back(draw_cmd::FillPath{local.wire(), color, alpha});
  }
  void fill(const skia::SkRRect &shape, skia::SkColor color, float alpha = 1.0f) const {
    fCmds->emplace_back(draw_cmd::FillRRect{toWireRRect(shape), color, alpha});
  }
  void fill(const skia::SkPath &, skia::SkColor, float = 1.0f) const {
    // Raw SkPath snapshots cannot be inspected portably across skia_lite;
    // prefer Painter::Path which records full vector steps.
  }
  void stroke(const Path &path, float width, skia::SkColor color, float alpha, Cap cap, bool roundJoin) const {
    fCmds->emplace_back(draw_cmd::StrokePath{path.wire(), width, color, alpha, toWireCap(cap), roundJoin});
  }
  void stroke(const skiff::paint::ErasedPainter::Path &path, float width, skia::SkColor color, float alpha, Cap cap, bool roundJoin) const {
    Path local;
    path.into(local);
    fCmds->emplace_back(draw_cmd::StrokePath{local.wire(), width, color, alpha, toWireCap(cap), roundJoin});
  }
  void stroke(const Path &path, float width, skia::SkColor color, float alpha, bool round = true) const {
    fCmds->emplace_back(draw_cmd::StrokePath{path.wire(), width, color, alpha, static_cast<std::uint8_t>(round ? 1 : 0), round});
  }
  void stroke(const skiff::paint::ErasedPainter::Path &path, float width, skia::SkColor color, float alpha, bool round = true) const {
    Path local;
    path.into(local);
    fCmds->emplace_back(draw_cmd::StrokePath{local.wire(), width, color, alpha, static_cast<std::uint8_t>(round ? 1 : 0), round});
  }
  void stroke(const skia::SkRRect &shape, float width, skia::SkColor color, float alpha = 1.0f) const {
    fCmds->emplace_back(draw_cmd::StrokeRRect{toWireRRect(shape), width, color, alpha});
  }
  void fillRounded(const skia::SkRect &rect, float radius, skia::SkColor color, float alpha = 1.0f) const {
    fCmds->emplace_back(draw_cmd::FillRounded{toWireRect(rect), radius, color, alpha});
  }
  void strokeRounded(const skia::SkRect &rect, float radius, skia::SkColor color, float width, float alpha = 1.0f) const {
    fCmds->emplace_back(draw_cmd::StrokeRounded{toWireRect(rect), radius, color, width, alpha});
  }
  void fillRect(const skia::SkRect &rect, skia::SkColor color, float alpha = 1.0f) const {
    fCmds->emplace_back(draw_cmd::FillRect{toWireRect(rect), color, alpha});
  }
  void circle(float cx, float cy, float r, skia::SkColor color, float alpha = 1.0f) const {
    fCmds->emplace_back(draw_cmd::Circle{cx, cy, r, color, alpha});
  }
  void verticalGradient(const skia::SkRect &rect, skia::SkColor top, skia::SkColor bottom, float alpha = 1.0f) const {
    fCmds->emplace_back(draw_cmd::VerticalGradient{toWireRect(rect), top, bottom, alpha});
  }

  void text(const std::string &str, float x, float y, float size, skia::SkColor color, float alpha = 1.0f, bool bold = false) const {
    fCmds->emplace_back(draw_cmd::Text{str, x, y, size, color, alpha, bold, false, fMono});
  }
  void text(const std::string &str, float x, float y, float size, skia::SkColor color, float alpha, skiff::paint::TextFace face) const {
    fCmds->emplace_back(draw_cmd::Text{str, x, y, size, color, alpha, face.bold, face.italic, fMono});
  }
  void textClipped(const std::string &str, float x, float y, float maxW, float size, skia::SkColor color, float alpha = 1.0f, bool bold = false) const {
    fCmds->emplace_back(draw_cmd::TextClipped{str, x, y, maxW, size, color, alpha, bold, false, false, fMono});
  }
  void textCenteredClipped(const std::string &str, float cx, float y, float maxW, float size, skia::SkColor color, float alpha = 1.0f, bool bold = false) const {
    fCmds->emplace_back(draw_cmd::TextClipped{str, cx, y, maxW, size, color, alpha, bold, true, false, fMono});
  }
  void textCentered(const std::string &str, float cx, float y, float size, skia::SkColor color, float alpha = 1.0f, bool bold = false) const {
    fCmds->emplace_back(draw_cmd::TextClipped{str, cx, y, 0.0f, size, color, alpha, bold, true, false, fMono});
  }
  void textElided(const std::string &str, float x, float y, float maxW, float size, skia::SkColor color, float alpha = 1.0f, bool bold = false) const {
    fCmds->emplace_back(draw_cmd::TextClipped{str, x, y, maxW, size, color, alpha, bold, false, true, fMono});
  }
  void textElidedIn(const skia::SkRect &box, const std::string &str, float size, skia::SkColor color, float alpha = 1.0f, bool bold = false, float inset = 0.0f) const {
    fCmds->emplace_back(draw_cmd::TextBox{toWireRect(box), str, size, color, alpha, inset, bold, 2, fMono});
  }
  void textIn(const skia::SkRect &box, const std::string &str, float size, skia::SkColor color, float alpha = 1.0f, bool bold = false, float inset = 0.0f) const {
    fCmds->emplace_back(draw_cmd::TextBox{toWireRect(box), str, size, color, alpha, inset, bold, 0, fMono});
  }
  void textCentredIn(const skia::SkRect &box, const std::string &str, float size, skia::SkColor color, float alpha = 1.0f, bool bold = false, float inset = 0.0f) const {
    fCmds->emplace_back(draw_cmd::TextBox{toWireRect(box), str, size, color, alpha, inset, bold, 1, fMono});
  }
  void textShadowed(const std::string &str, float cx, float y, float size, skia::SkColor color, float alpha = 1.0f) const {
    fCmds->emplace_back(draw_cmd::TextShadowed{str, cx, y, size, color, alpha, fMono});
  }

  void imageFilled(const skia::SkImage *img, const skia::SkRect &dst, float alpha = 1.0f) const {
    if (!img) return;
    const std::uint32_t id = ensureBitmap(*img);
    fCmds->emplace_back(draw_cmd::Image{id, toWireRect(dst), alpha, 1, true});
  }
  void image(const skia::SkImage *img, const skia::SkRect &dst, float alpha = 1.0f, Sampling how = Sampling::linear) const {
    if (!img) return;
    const std::uint32_t id = ensureBitmap(*img);
    fCmds->emplace_back(draw_cmd::Image{id, toWireRect(dst), alpha, toWireSampling(how), false});
  }
  void imagePart(const skia::SkImage *img, const skia::SkRect &from, const skia::SkRect &to, float alpha = 1.0f, Sampling how = Sampling::linear) const {
    if (!img) return;
    const std::uint32_t id = ensureBitmap(*img);
    fCmds->emplace_back(draw_cmd::ImagePart{id, toWireRect(from), toWireRect(to), alpha, toWireSampling(how)});
  }
  void imageThrough(const skia::SkRRect &shape, const skia::SkImage *img, const skia::SkRect &at, float alpha, Sampling how = Sampling::linear) const {
    if (!img) return;
    const std::uint32_t id = ensureBitmap(*img);
    fCmds->emplace_back(draw_cmd::ImageThroughRRect{id, toWireRRect(shape), toWireRect(at), alpha, toWireSampling(how)});
  }
  void imageThrough(const skia::SkPath &, const skia::SkImage *img, const skia::SkRect &at, float alpha, Sampling how = Sampling::linear) const {
    if (!img) return;
    const std::uint32_t id = ensureBitmap(*img);
    fCmds->emplace_back(draw_cmd::Image{id, toWireRect(at), alpha, toWireSampling(how), false});
  }

  void surface(std::uint32_t surfaceId, const skia::SkRect &dst, float alpha = 1.0f,
               float cornerRadius = 0.0f, Sampling how = Sampling::linear) const {
    fCmds->emplace_back(draw_cmd::Surface{
        surfaceId, WireRect{}, toWireRect(dst), alpha, cornerRadius, toWireSampling(how)});
  }

  void surfacePart(std::uint32_t surfaceId, const skia::SkRect &src, const skia::SkRect &dst,
                   float alpha = 1.0f, float cornerRadius = 0.0f, Sampling how = Sampling::linear) const {
    fCmds->emplace_back(draw_cmd::Surface{
        surfaceId, toWireRect(src), toWireRect(dst), alpha, cornerRadius, toWireSampling(how)});
  }

private:
  std::uint32_t ensureBitmap(const skia::SkImage &img) const {
    const std::uint32_t id = img.uniqueID();
    if (fSentBitmaps->insert(id).second) {
      fNewBitmaps->push_back(WireBitmap{
          .imageId = id,
          .width = static_cast<std::uint16_t>(img.width()),
          .height = static_cast<std::uint16_t>(img.height()),
          .rgba = skia::rgbaPixels(img),
      });
    }
    return id;
  }

  skia::SkCanvas *fCanvas = nullptr;
  skia::SkFont *fFont = nullptr;
  std::vector<WireDrawCmd> *fCmds = nullptr;
  std::vector<WireBitmap> *fNewBitmaps = nullptr;
  std::unordered_set<std::uint32_t> *fSentBitmaps = nullptr;
  bool fMono = false;
};

[[nodiscard]] inline WireState packState(const scene::State &s, bool includeHintBounds) {
  WireState w{};
  w.visible = s.fVisible;
  w.masking = s.fMasking;
  w.outOfFlow = s.fOutOfFlow;
  w.revealOnHover = s.fRevealOnHover;
  w.hovered = s.hovered();
  w.focused = s.focused();
  w.selected = s.selected();
  w.disabled = s.disabled();
  w.relativeSize = toWireAxes(s.fRelativeSizeAxes);
  w.autoSize = toWireAxes(s.fAutoSizeAxes);
  w.grow = toWireAxes(s.fGrowAxes);
  w.shrink = toWireAxes(s.fShrinkAxes);
  w.cursor = toWireCursor(s.cursorShape());

  w.width = s.fWidth;
  w.height = s.fHeight;
  if (s.fX != 0.0f) w.x = s.fX;
  if (s.fY != 0.0f) w.y = s.fY;
  if (s.fMinWidth != 0.0f) w.minWidth = s.fMinWidth;
  if (s.fMaxWidth != 0.0f) w.maxWidth = s.fMaxWidth;
  if (s.fMinHeight != 0.0f) w.minHeight = s.fMinHeight;
  if (s.fMaxHeight != 0.0f) w.maxHeight = s.fMaxHeight;
  if (s.fAlignSelf) w.alignSelf = s.fAlignSelf->at;
  if (s.fDepth != 0.0f) w.depth = s.fDepth;
  if (!(s.fAnchor == scene::anchor::kTopLeft)) w.anchor = WireAnchor{s.fAnchor.x, s.fAnchor.y};
  if (!(s.fOrigin == scene::anchor::kTopLeft)) w.origin = WireAnchor{s.fOrigin.x, s.fOrigin.y};
  const scene::Margin zeroM{};
  if (!(s.fMargin == zeroM)) w.margin = WireMargin{s.fMargin.fTop, s.fMargin.fRight, s.fMargin.fBottom, s.fMargin.fLeft};
  if (!(s.fPadding == zeroM)) w.padding = WireMargin{s.fPadding.fTop, s.fPadding.fRight, s.fPadding.fBottom, s.fPadding.fLeft};
  if (s.fScale != 1.0f) w.scale = s.fScale;
  if (s.fAlpha != 1.0f) w.alpha = s.fAlpha;
  if (s.fShiftX != 0.0f) w.shiftX = s.fShiftX;
  if (s.fShiftY != 0.0f) w.shiftY = s.fShiftY;
  if (s.fCornerRadius != 0.0f) w.cornerRadius = s.fCornerRadius;
  if (s.fCorners) w.corners = WireCorners{s.fCorners->topLeft, s.fCorners->topRight, s.fCorners->bottomRight, s.fCorners->bottomLeft};
  if (s.fTail) {
    const bool right = spl::visit(spl::overloaded{
        [](scene::tail_side::left) { return false; },
        [](scene::tail_side::right) { return true; },
    }, s.fTail->side);
    w.tail = WireTail{right, s.fTail->shown, s.fTail->width, s.fTail->height};
  }
  if (s.fBackground) w.background = *s.fBackground;
  if (s.fHoverBackground) w.hoverBackground = *s.fHoverBackground;
  if (s.fSelectedBackground) w.selectedBackground = *s.fSelectedBackground;
  if (s.fFocusBackground) w.focusBackground = *s.fFocusBackground;
  if (s.fGradient) w.gradient = WireGradient{s.fGradient->top, s.fGradient->bottom};
  if (s.fShadow) w.shadow = WireShadow{s.fShadow->colour, s.fShadow->offsetY};
  if (s.fBorder) w.border = WireBorder{s.fBorder->colour, s.fBorder->width};
  if (includeHintBounds && !s.fBounds.isEmpty()) w.hintBounds = toWireRect(s.fBounds);
  return w;
}

} // namespace detail

struct SyncStats {
  std::size_t totalNodes = 0;
  std::size_t upsertedNodes = 0;
  std::size_t removedNodes = 0;
  std::size_t newBitmaps = 0;
  std::size_t wireBytes = 0;
};

struct CreatedSurface {
  std::uint32_t surfaceId = 0;
  std::vector<std::byte> wireMsg;
  int shmFd = -1;  // non-owning view of the surface's memfd when backing == BackingKind::ShmFd
  BackingKind backing = BackingKind::Inline;
};

struct SurfaceBuffer {
  std::uint32_t surfaceId = 0;
  std::uint8_t bufferIndex = 0;
  std::uint16_t width = 0;
  std::uint16_t height = 0;
  std::uint32_t stride = 0;
  SurfaceFormat format = SurfaceFormat::RGBA8888;
  std::span<std::uint8_t> pixels;
};

class Client {
public:
  // Produce the initial handshake message. Requires explicit compile-time
  // AgplCompatible opt-in tag.
  [[nodiscard]] std::vector<std::byte> makeHello(
      AgplCompatible, std::string clientName, std::uint16_t width, std::uint16_t height,
      WireCaps caps = WireCaps{.inlineSurface = true, .shmFd = true, .dmabufFd = false, .hostLayer = true, .nv12 = true, .i420 = true},
      std::string mountSlot = {}) const {
    ClientMsg msg{ClientHello{
        .schemaHash = kWireSchemaHash,
        .licenseTag = std::string(kWireLicenseTag),
        .clientName = std::move(clientName),
        .mountSlot = std::move(mountSlot),
        .preferredWidth = width,
        .preferredHeight = height,
        .caps = caps,
    }};
    return encodeClientMsg(msg);
  }

  // Bind any ordinary skiff node ID to display a live WireSurface inside its layout box.
  void bindNodeSurface(scene::NodeId nodeId, std::uint32_t surfaceId, float alpha = 1.0f,
                       bool preferHwLayer = false, std::uint8_t sampling = 1) {
    fNodeSurfaces.insert_or_assign(nodeId, NodeSurfaceBinding{surfaceId, alpha, sampling, preferHwLayer});
  }

  void unbindNodeSurface(scene::NodeId nodeId) {
    fNodeSurfaces.erase(nodeId);
  }

  // Create a live pixel/video surface with double/triple buffering.
  // Automatically uses zero-copy memfd (ShmFd) when enabled & supported, falling
  // back to Inline transport otherwise.
  [[nodiscard]] CreatedSurface createSurface(
      std::uint16_t width, std::uint16_t height,
      SurfaceFormat format = SurfaceFormat::RGBA8888,
      std::uint8_t bufferCount = 2,
      bool preferHwLayer = false,
      bool allowShm = true) {
    const std::uint8_t count = static_cast<std::uint8_t>(std::clamp<int>(bufferCount, 1, 4));
    const std::uint32_t stride = defaultSurfaceStride(format, width);
    const std::size_t frameBytes = surfaceBufferBytes(format, width, height, stride);
    const std::size_t totalBytes = frameBytes * static_cast<std::size_t>(count);

    const std::uint32_t id = ++fNextSurfaceId;
    LocalSurface ls{};
    ls.id = id;
    ls.width = width;
    ls.height = height;
    ls.stride = stride;
    ls.frameBytes = frameBytes;
    ls.format = format;
    ls.bufferCount = count;
    ls.preferHwLayer = preferHwLayer;
    ls.inFlight.assign(count, false);

    const bool useShm = allowShm && (!fAccepted || fServerCaps.shmFd);
    if (useShm) {
      if (auto reg = ShmRegion::create(totalBytes, "skiff-wire-surf"); reg) {
        ls.backing = BackingKind::ShmFd;
        ls.shm = std::move(*reg);
      } else {
        ls.backing = BackingKind::Inline;
        ls.inlineStorage.assign(totalBytes, 0u);
      }
    } else {
      ls.backing = BackingKind::Inline;
      ls.inlineStorage.assign(totalBytes, 0u);
    }

    const int fd = ls.backing == BackingKind::ShmFd ? ls.shm.fd() : -1;
    const BackingKind backing = ls.backing;
    fSurfaces.emplace(id, std::move(ls));

    ClientMsg msg{SurfaceCreate{
        .surfaceId = id,
        .width = width,
        .height = height,
        .stride = stride,
        .format = format,
        .bufferCount = count,
        .backing = backing,
        .preferHwLayer = preferHwLayer,
    }};
    return CreatedSurface{id, encodeClientMsg(msg), fd, backing};
  }

  // Acquire the next free (not in-flight on the host) ring buffer for writing.
  [[nodiscard]] std::optional<SurfaceBuffer> acquireSurfaceBuffer(std::uint32_t surfaceId) {
    auto it = fSurfaces.find(surfaceId);
    if (it == fSurfaces.end()) return std::nullopt;
    LocalSurface &ls = it->second;
    for (std::uint8_t step = 0; step < ls.bufferCount; ++step) {
      const std::uint8_t idx = static_cast<std::uint8_t>((ls.nextWriteIndex + step) % ls.bufferCount);
      if (!ls.inFlight[idx]) {
        ls.nextWriteIndex = static_cast<std::uint8_t>((idx + 1u) % ls.bufferCount);
        const std::size_t off = static_cast<std::size_t>(idx) * ls.frameBytes;
        std::span<std::uint8_t> base = ls.backing == BackingKind::ShmFd
            ? ls.shm.bytes()
            : std::span<std::uint8_t>(ls.inlineStorage.data(), ls.inlineStorage.size());
        return SurfaceBuffer{
            .surfaceId = surfaceId,
            .bufferIndex = idx,
            .width = ls.width,
            .height = ls.height,
            .stride = ls.stride,
            .format = ls.format,
            .pixels = base.subspan(off, ls.frameBytes),
        };
      }
    }
    return std::nullopt;
  }

  // Commit a written buffer to the host.
  // For ShmFd surfaces, sends zero pixel bytes (~20 B bolt message).
  // For Inline surfaces, packs either the single dirty rect (RGBA/BGRA) or the full frame.
  [[nodiscard]] std::vector<std::byte> commitSurface(
      std::uint32_t surfaceId, std::uint8_t bufferIndex,
      std::vector<WireIRect> dirtyRects = {},
      std::int32_t scrollX = 0, std::int32_t scrollY = 0) {
    auto it = fSurfaces.find(surfaceId);
    if (it == fSurfaces.end()) return {};
    LocalSurface &ls = it->second;
    if (bufferIndex >= ls.bufferCount) return {};
    ls.inFlight[bufferIndex] = true;

    SurfaceCommit commit{};
    commit.surfaceId = surfaceId;
    commit.bufferIndex = bufferIndex;
    commit.scrollX = scrollX;
    commit.scrollY = scrollY;
    commit.dirtyRects = std::move(dirtyRects);

    if (ls.backing == BackingKind::Inline) {
      const std::size_t off = static_cast<std::size_t>(bufferIndex) * ls.frameBytes;
      const std::uint8_t *src = ls.inlineStorage.data() + off;
      const bool canPatchSingleRect =
          (ls.format == SurfaceFormat::RGBA8888 || ls.format == SurfaceFormat::BGRA8888) &&
          commit.dirtyRects.size() == 1u &&
          commit.dirtyRects[0].x >= 0 && commit.dirtyRects[0].y >= 0 &&
          commit.dirtyRects[0].width > 0 && commit.dirtyRects[0].height > 0 &&
          commit.dirtyRects[0].x + commit.dirtyRects[0].width <= static_cast<std::int32_t>(ls.width) &&
          commit.dirtyRects[0].y + commit.dirtyRects[0].height <= static_cast<std::int32_t>(ls.height);
      if (canPatchSingleRect) {
        const WireIRect &r = commit.dirtyRects[0];
        const std::size_t rowBytes = static_cast<std::size_t>(r.width) * 4u;
        commit.inlinePixels.resize(rowBytes * static_cast<std::size_t>(r.height));
        for (std::int32_t y = 0; y < r.height; ++y) {
          const std::size_t srcOff = static_cast<std::size_t>(r.y + y) * ls.stride +
                                     static_cast<std::size_t>(r.x) * 4u;
          std::memcpy(commit.inlinePixels.data() + static_cast<std::size_t>(y) * rowBytes,
                      src + srcOff, rowBytes);
        }
      } else {
        commit.inlinePixels.assign(src, src + ls.frameBytes);
      }
    }

    return encodeClientMsg(ClientMsg{std::move(commit)});
  }

  [[nodiscard]] std::vector<std::byte> destroySurface(std::uint32_t surfaceId) {
    fSurfaces.erase(surfaceId);
    return encodeClientMsg(ClientMsg{SurfaceDestroy{surfaceId}});
  }

  void releaseSurfaceBuffer(std::uint32_t surfaceId, std::uint8_t bufferIndex) {
    auto it = fSurfaces.find(surfaceId);
    if (it != fSurfaces.end() && bufferIndex < it->second.inFlight.size()) {
      it->second.inFlight[bufferIndex] = false;
    }
  }

  [[nodiscard]] std::size_t inFlightBuffers(std::uint32_t surfaceId) const noexcept {
    auto it = fSurfaces.find(surfaceId);
    if (it == fSurfaces.end()) return 0;
    std::size_t n = 0;
    for (bool busy : it->second.inFlight) {
      if (busy) ++n;
    }
    return n;
  }

  // Handle control-only ServerMsgs (ServerHello / SurfaceRelease) without requiring a full Scene/Model.
  [[nodiscard]] std::expected<bool, bolt::error> dispatchControl(std::span<const std::byte> wireBytes) {
    auto msgExp = decodeServerMsg(wireBytes);
    if (!msgExp) return std::unexpected(msgExp.error());
    return dispatchControlMsg(*msgExp);
  }

  bool dispatchControlMsg(const ServerMsg &msg) {
    return spl::visit(spl::overloaded{
        [&](const ServerHello &sh) -> bool {
          fAccepted = sh.accepted;
          fSurfaceW = sh.surfaceWidth;
          fSurfaceH = sh.surfaceHeight;
          fScale = sh.scale;
          fServerCaps = sh.caps;
          return true;
        },
        [&](const SurfaceRelease &rel) -> bool {
          releaseSurfaceBuffer(rel.surfaceId, rel.bufferIndex.value);
          return true;
        },
        [&](const InputEvent &ev) -> bool {
          if (const auto *vis = spl::get_if<input_event::Visibility>(&ev)) {
            fVisible = vis->visible;
            return true;
          }
          return false;
        },
    }, msg);
  }

  // Non-template tree sync over skiff's type-erased AnyNodeRef: avoids
  // instantiating WirePainter/emitNode per node type in consumer TUs.
  [[nodiscard]] std::optional<std::vector<std::byte>> syncAny(scene::AnyNodeRef root, SyncStats *stats = nullptr) {
    ++fPass;
    FramePatch patch{};
    patch.frameSeq = ++fFrameSeq;
    patch.rootId = visitErased(root, patch);

    for (auto it = fSent.begin(); it != fSent.end();) {
      if (it->second.seenPass != fPass) {
        patch.removes.push_back(it->first);
        it = fSent.erase(it);
      } else {
        ++it;
      }
    }

    const bool rootChanged = (patch.rootId != fLastRootId);
    fLastRootId = patch.rootId;

    if (!rootChanged && patch.upserts.empty() && patch.removes.empty() &&
        patch.bitmaps.empty() && patch.scrolls.empty()) {
      if (stats) *stats = {fSent.size(), 0, 0, 0, 0};
      return std::nullopt;
    }

    ClientMsg msg{std::move(patch)};
    auto bytes = encodeClientMsg(msg);
    if (stats) {
      const auto &p = spl::get<FramePatch>(msg);
      *stats = {fSent.size(), p.upserts.size(), p.removes.size(), p.bitmaps.size(), bytes.size()};
    }
    return bytes;
  }

  // Walk the scene tree, compute a minimal retained-mode diff against the last
  // transmitted snapshot, and encode a FramePatch via bolt.
  // Returns std::nullopt when nothing changed since the previous sync.
  template <class SceneT>
  [[nodiscard]] std::optional<std::vector<std::byte>> sync(SceneT &scene, SyncStats *stats = nullptr) {
    return syncAny(scene::AnyNodeRef::of(scene.root()), stats);
  }

  // Decode and handle a ServerMsg received from skiffd.
  // Returns true if the message mutated model/scene state and a resync is needed.
  template <class SceneT, class BindingT, class ModelT>
  [[nodiscard]] std::expected<bool, bolt::error> dispatch(
      SceneT &scene, BindingT &binding, ModelT &model, std::span<const std::byte> wireBytes) {
    auto msgExp = decodeServerMsg(wireBytes);
    if (!msgExp) return std::unexpected(msgExp.error());
    return dispatchMsg(scene, binding, model, *msgExp);
  }

  template <class SceneT, class BindingT, class ModelT>
  bool dispatchMsg(SceneT &scene, BindingT &binding, ModelT &model, const ServerMsg &msg) {
    return spl::visit(spl::overloaded{
        [&](const ServerHello &sh) -> bool {
          fAccepted = sh.accepted;
          fSurfaceW = sh.surfaceWidth;
          fSurfaceH = sh.surfaceHeight;
          fScale = sh.scale;
          fServerCaps = sh.caps;
          return false;
        },
        [&](const SurfaceRelease &rel) -> bool {
          releaseSurfaceBuffer(rel.surfaceId, rel.bufferIndex.value);
          return false;
        },
        [&](const InputEvent &ev) -> bool {
          return spl::visit(spl::overloaded{
              [&](const input_event::Click &c) -> bool {
                auto rootRef = scene::AnyNodeRef::of(scene.root());
                scene::Path way;
                if (!scene::walk::findPath(rootRef, c.nodeId, way)) return false;
                scene::hostWork().laidOutElsewhere = true;
                const bool boundHit = bind::press(scene.root(), model, way);
                const bool sceneHit = scene.clickAlong(way);
                if (boundHit || sceneHit) {
                  binding.refresh(scene.root(), model);
                  return true;
                }
                return false;
              },
              [&](const input_event::PointerMove &) -> bool {
                return false;
              },
              [&](const input_event::TextEdit &te) -> bool {
                auto rootRef = scene::AnyNodeRef::of(scene.root());
                bool edited = false;
                editIn(rootRef, te.nodeId, te.text, edited);
                if (!edited) return false;
                scene::Path way;
                if (scene::walk::findPath(rootRef, te.nodeId, way)) scene.pressedAlong(way);
                binding.refresh(scene.root(), model);
                return true;
              },
              [&](const input_event::Key &k) -> bool {
                if (k.nodeId != 0) scene.focus(k.nodeId);
                const scene::Key key{static_cast<std::uint16_t>(k.keyCode)};
                const scene::Modifiers mods = fromWireModifiers(k.modifiers.value);
                const bool taken = k.down
                    ? scene.dispatchKey(scene::key::down{key, mods, k.repeat})
                    : scene.dispatchKey(scene::key::up{key, mods});
                if (taken) binding.refresh(scene.root(), model);
                return taken;
              },
              [&](const input_event::Scroll &s) -> bool {
                auto rootRef = scene::AnyNodeRef::of(scene.root());
                bool moved = false;
                setScrollIn(rootRef, s.nodeId, s.offset, moved);
                return moved;
              },
              [&](const input_event::Resize &rz) -> bool {
                fSurfaceW = rz.width;
                fSurfaceH = rz.height;
                fScale = rz.scale;
                return true;
              },
              [&](const input_event::Tick &t) -> bool {
                scene.update(static_cast<double>(t.dtMs));
                binding.refresh(scene.root(), model);
                return true;
              },
              [&](const input_event::Visibility &v) -> bool {
                fVisible = v.visible;
                return v.visible;
              },
          }, ev);
        },
    }, msg);
  }

  [[nodiscard]] bool accepted() const noexcept { return fAccepted; }
  [[nodiscard]] bool visible() const noexcept { return fVisible; }
  [[nodiscard]] std::uint16_t surfaceWidth() const noexcept { return fSurfaceW; }
  [[nodiscard]] std::uint16_t surfaceHeight() const noexcept { return fSurfaceH; }
  [[nodiscard]] const WireCaps &serverCaps() const noexcept { return fServerCaps; }
  [[nodiscard]] std::size_t trackedNodes() const noexcept { return fSent.size(); }

  void reset() {
    fSent.clear();
    fSentBitmaps.clear();
    fLastRootId = 0;
    fFrameSeq = 0;
  }

private:
  struct SentEntry {
    WireNode snapshot;
    std::uint64_t seenPass = 0;
  };

  struct NodeSurfaceBinding {
    std::uint32_t surfaceId = 0;
    float alpha = 1.0f;
    std::uint8_t sampling = 1;
    bool preferHwLayer = false;
  };

  struct LocalSurface {
    std::uint32_t id = 0;
    std::uint16_t width = 0;
    std::uint16_t height = 0;
    std::uint32_t stride = 0;
    std::size_t frameBytes = 0;
    SurfaceFormat format = SurfaceFormat::RGBA8888;
    std::uint8_t bufferCount = 2;
    BackingKind backing = BackingKind::Inline;
    bool preferHwLayer = false;
    ShmRegion shm;
    std::vector<std::uint8_t> inlineStorage;
    std::vector<bool> inFlight;
    std::uint8_t nextWriteIndex = 0;
  };

  static void editIn(scene::AnyNodeRef &ref, scene::NodeId id, std::string_view value, bool &edited) {
    if (edited) return;
    scene::ErasedNode node(ref);
    if (node.fState.fId == id) edited = node.editField(value);
    if (edited) return;
    node.forEachChild([&](scene::AnyNodeRef &child) { editIn(child, id, value, edited); });
  }

  static void setScrollIn(scene::AnyNodeRef &ref, scene::NodeId id, float offset, bool &moved) {
    if (moved) return;
    scene::ErasedNode node(ref);
    if (node.fState.fId == id) {
      node.setScrollOffset(offset);
      moved = true;
      return;
    }
    node.forEachChild([&](scene::AnyNodeRef &child) { setScrollIn(child, id, offset, moved); });
  }

  void recordDrawnErased(scene::ErasedNode &node, std::vector<WireDrawCmd> &cmds, FramePatch &patch) {
    const skia::SkFont *font = skiff::paint::defaultFont();
    skia::SkFont face = font != nullptr ? *font : skia::SkFont();
    skia::SkPictureRecorder discarded;
    skia::SkCanvas *canvas = discarded.beginRecording(node.fState.fBounds);
    detail::WirePainter p(canvas, face, cmds, patch.bitmaps, fSentBitmaps);
    skiff::paint::ErasedPainter through = skiff::paint::ErasedPainter::over(p);
    (void)node.drawThrough(through, 1.0f);
  }

  std::uint64_t visitErased(scene::AnyNodeRef &ref, FramePatch &patch) {
    scene::ErasedNode node(ref);
    scene::detail::settle(node);
    const scene::State &state = node.fState;
    const scene::Look look = node.look();
    const bool pressable = node.acceptsInput();
    const std::uint64_t id = state.fId;
    const bool isDrawn = spl::visit(spl::overloaded{
        [](const scene::look::drawn &) { return true; },
        [](const auto &) { return false; },
    }, look);

    WireNode wn{};
    wn.id = id;
    wn.pressable = pressable;
    wn.state = detail::packState(state, isDrawn);
    if (auto sb = fNodeSurfaces.find(id); sb != fNodeSurfaces.end()) {
      wn.look = wire_look::Surface{
          .surfaceId = sb->second.surfaceId,
          .alpha = sb->second.alpha,
          .sampling = sb->second.sampling,
          .preferHwLayer = sb->second.preferHwLayer,
      };
    } else {
    wn.look = spl::visit(spl::overloaded{
        [&](const scene::look::box &b) -> WireLook {
          wire_look::Box wb{};
          if (b.colour) wb.colour = *b.colour;
          return wb;
        },
        [&](const scene::look::flow &f) -> WireLook {
          return wire_look::Flow{toWireFlow(f.options)};
        },
        [&](const scene::look::words &w) -> WireLook {
          wire_look::Words ww{};
          ww.text = std::string(w.text);
          ww.size = w.size;
          ww.colour = w.colour;
          ww.bold = w.bold;
          ww.elided = w.elided;
          ww.wrapped = w.wrapped;
          ww.linkColour = w.linkColour;
          ww.quoteColour = w.quoteColour;
          ww.styles.reserve(w.styles.size());
          for (const auto &st : w.styles) {
            WireTextStyled ws{};
            ws.first = static_cast<std::uint32_t>(st.first);
            ws.last = static_cast<std::uint32_t>(st.last);
            ws.strong = st.strong;
            ws.emphasis = st.emphasis;
            ws.struck = st.struck;
            ws.code = st.code;
            ws.quote = st.quote;
            ws.underline = st.underline;
            ws.spoiler = st.spoiler;
            ws.marked = st.marked;
            ws.block = st.block;
            ws.depth = static_cast<std::int16_t>(st.depth);
            if (st.colour) ws.colour = *st.colour;
            if (st.background) ws.background = *st.background;
            ws.scale = st.scale;
            ww.styles.push_back(std::move(ws));
          }
          ww.links.reserve(w.links.size());
          for (const auto &lk : w.links) {
            ww.links.push_back(WireTextLink{
                .first = static_cast<std::uint32_t>(lk.first),
                .last = static_cast<std::uint32_t>(lk.last),
                .pill = lk.pill,
                .picture = lk.picture,
                .target = lk.target,
                .plain = lk.plain,
            });
          }
          return ww;
        },
        [&](const scene::look::scrolled &) -> WireLook {
          return wire_look::Scrolled{node.scrollOffset().value_or(0.0f)};
        },
        [&](const scene::look::drawn &) -> WireLook {
          wire_look::Drawn wd{};
          wd.originX = state.fBounds.fLeft;
          wd.originY = state.fBounds.fTop;
          recordDrawnErased(node, wd.cmds, patch);
          return wd;
        },
        [&](const scene::look::field &f) -> WireLook {
          wire_look::Field wf{};
          wf.text = std::string(f.text);
          wf.placeholder = std::string(f.placeholder);
          wf.multiline = f.multiline;
          wf.masked = f.masked;
          wf.size = f.size;
          wf.colour = f.colour;
          if (f.selection) {
            wf.selAnchor = static_cast<std::uint32_t>(f.selection->first);
            wf.selCaret = static_cast<std::uint32_t>(f.selection->second);
          }
          return wf;
        },
    }, look);
    }

    node.forEachChild([&](scene::AnyNodeRef &child) {
      wn.children.push_back(visitErased(child, patch));
    });

    auto it = fSent.find(id);
    if (it == fSent.end()) {
      patch.upserts.push_back(wn);
      fSent.emplace(id, SentEntry{std::move(wn), fPass});
    } else {
      it->second.seenPass = fPass;
      if (!(it->second.snapshot == wn)) {
        patch.upserts.push_back(wn);
        it->second.snapshot = std::move(wn);
      }
    }
    return id;
  }

  std::unordered_map<std::uint64_t, SentEntry> fSent;
  std::unordered_set<std::uint32_t> fSentBitmaps;
  std::unordered_map<std::uint32_t, LocalSurface> fSurfaces;
  std::unordered_map<scene::NodeId, NodeSurfaceBinding> fNodeSurfaces;
  std::uint32_t fNextSurfaceId = 0;
  std::uint64_t fPass = 0;
  std::uint64_t fLastRootId = 0;
  std::uint32_t fFrameSeq = 0;
  bool fAccepted = false;
  bool fVisible = true;
  std::uint16_t fSurfaceW = 0;
  std::uint16_t fSurfaceH = 0;
  float fScale = 1.0f;
  WireCaps fServerCaps{};
};

} // namespace skiff::wire
