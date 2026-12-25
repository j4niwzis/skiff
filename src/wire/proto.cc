// SPDX-License-Identifier: AGPL-3.0-only
// skiff.wire.proto: internal, intentionally unstable binary retained-mode UI
// protocol over bolt for AGPL-3.0-only skiff clients <-> skiffd hosts.
// Zero Skia dependency — depends only on skiff.core, splice, and bolt.
export module skiff.wire.proto;

import std;
import splice;
import bolt;
import skiff.core;

export namespace skiff::wire {

// Explicit AGPLv3-only internal protocol marker (analogous to Linux
// MODULE_LICENSE("GPL") / GCC plugin_is_GPL_compatible). Clients must opt in
// explicitly at compile time and send this tag during handshake.
inline constexpr std::string_view kWireLicenseTag = "AGPL-3.0-only:skiff-internal";

struct AgplCompatible {};
inline constexpr AgplCompatible kAgplCompatible{};

// ---- Compact bit-packed geometry & style primitives ----------------------

struct WireAxes {
  bool x = false;
  bool y = false;
  friend constexpr bool operator==(const WireAxes &, const WireAxes &) = default;
};

struct WireRect {
  float left = 0.0f;
  float top = 0.0f;
  float right = 0.0f;
  float bottom = 0.0f;
  friend constexpr bool operator==(const WireRect &, const WireRect &) = default;
};

struct WireIRect {
  std::int32_t x = 0;
  std::int32_t y = 0;
  std::int32_t width = 0;
  std::int32_t height = 0;
  friend constexpr bool operator==(const WireIRect &, const WireIRect &) = default;
};

enum class SurfaceFormat : std::uint8_t {
  RGBA8888 = 0,
  BGRA8888 = 1,
  NV12 = 2,
  I420 = 3,
};

enum class BackingKind : std::uint8_t {
  Inline = 0,
  ShmFd = 1,
  DmabufFd = 2,
  HostLayer = 3,
};

struct WireCaps {
  bool inlineSurface = true;
  bool shmFd = false;
  bool dmabufFd = false;
  bool hostLayer = false;
  bool nv12 = true;
  bool i420 = true;
  friend constexpr bool operator==(const WireCaps &, const WireCaps &) = default;
};

[[nodiscard]] constexpr std::uint32_t defaultSurfaceStride(SurfaceFormat fmt, std::uint16_t width) noexcept {
  switch (fmt) {
    case SurfaceFormat::RGBA8888:
    case SurfaceFormat::BGRA8888:
      return static_cast<std::uint32_t>(width) * 4u;
    case SurfaceFormat::NV12:
    case SurfaceFormat::I420:
      return static_cast<std::uint32_t>(width);
  }
  return static_cast<std::uint32_t>(width) * 4u;
}

[[nodiscard]] constexpr std::size_t surfaceBufferBytes(
    SurfaceFormat fmt, std::uint16_t width, std::uint16_t height, std::uint32_t stride) noexcept {
  const std::size_t row = stride > 0 ? static_cast<std::size_t>(stride)
                                     : static_cast<std::size_t>(defaultSurfaceStride(fmt, width));
  const std::size_t h = static_cast<std::size_t>(height);
  switch (fmt) {
    case SurfaceFormat::RGBA8888:
    case SurfaceFormat::BGRA8888:
      return row * h;
    case SurfaceFormat::NV12:
    case SurfaceFormat::I420:
      return row * h + row * ((h + 1u) / 2u);
  }
  return row * h;
}

struct WireRRect {
  WireRect rect{};
  float topLeftX = 0.0f, topLeftY = 0.0f;
  float topRightX = 0.0f, topRightY = 0.0f;
  float bottomRightX = 0.0f, bottomRightY = 0.0f;
  float bottomLeftX = 0.0f, bottomLeftY = 0.0f;
  friend constexpr bool operator==(const WireRRect &, const WireRRect &) = default;
};

struct WireMargin {
  float top = 0.0f, right = 0.0f, bottom = 0.0f, left = 0.0f;
  friend constexpr bool operator==(const WireMargin &, const WireMargin &) = default;
};

struct WireAnchor {
  float x = 0.0f;
  float y = 0.0f;
  friend constexpr bool operator==(const WireAnchor &, const WireAnchor &) = default;
};

struct WireCorners {
  float topLeft = 0.0f, topRight = 0.0f, bottomRight = 0.0f, bottomLeft = 0.0f;
  friend constexpr bool operator==(const WireCorners &, const WireCorners &) = default;
};

struct WireTail {
  bool rightSide = true;
  bool shown = true;
  float width = 10.0f;
  float height = 12.0f;
  friend constexpr bool operator==(const WireTail &, const WireTail &) = default;
};

struct WireBorder {
  bolt::fixed<std::uint32_t> colour = 0;
  float width = 1.0f;
  friend constexpr bool operator==(const WireBorder &, const WireBorder &) = default;
};

struct WireShadow {
  bolt::fixed<std::uint32_t> colour = 0;
  float offsetY = 3.0f;
  friend constexpr bool operator==(const WireShadow &, const WireShadow &) = default;
};

struct WireGradient {
  bolt::fixed<std::uint32_t> top = 0;
  bolt::fixed<std::uint32_t> bottom = 0;
  friend constexpr bool operator==(const WireGradient &, const WireGradient &) = default;
};

struct WireFlowOptions {
  bool horizontal = false;
  bool wrap = true;
  bool centreRows = false;
  bolt::bits<3, std::uint8_t> justify = 0;  // 0=start, 1=middle, 2=end, 3=space_between, 4=space_around
  float spacingX = 0.0f;
  float spacingY = 0.0f;
  float crossAlign = 0.0f;
  friend constexpr bool operator==(const WireFlowOptions &, const WireFlowOptions &) = default;
};

// Full retained-mode node layout & visual state.
// Unset optional fields cost 1 bit each in bolt!
struct WireState {
  // Bit-packed flags (all share a single contiguous bit run!)
  bool visible = true;
  bool masking = false;
  bool outOfFlow = false;
  bool revealOnHover = false;
  bool hovered = false;
  bool focused = false;
  bool selected = false;
  bool disabled = false;
  WireAxes relativeSize{};
  WireAxes autoSize{};
  WireAxes grow{};
  WireAxes shrink{};
  bolt::bits<3, std::uint8_t> cursor = 0;  // 0=arrow, 1=text, 2=hand, 3=resize_h, 4=resize_v

  // Core geometry (optional where usually default/zero to save bytes!)
  float width = 0.0f;
  float height = 0.0f;
  std::optional<float> x{};
  std::optional<float> y{};
  std::optional<float> minWidth{};
  std::optional<float> maxWidth{};
  std::optional<float> minHeight{};
  std::optional<float> maxHeight{};
  std::optional<float> alignSelf{};
  std::optional<float> depth{};
  std::optional<WireAnchor> anchor{};
  std::optional<WireAnchor> origin{};
  std::optional<WireMargin> margin{};
  std::optional<WireMargin> padding{};
  std::optional<float> scale{};
  std::optional<float> alpha{};
  std::optional<float> shiftX{};
  std::optional<float> shiftY{};
  std::optional<float> cornerRadius{};
  std::optional<WireCorners> corners{};
  std::optional<WireTail> tail{};
  std::optional<bolt::fixed<std::uint32_t>> background{};
  std::optional<bolt::fixed<std::uint32_t>> hoverBackground{};
  std::optional<bolt::fixed<std::uint32_t>> selectedBackground{};
  std::optional<bolt::fixed<std::uint32_t>> focusBackground{};
  std::optional<WireGradient> gradient{};
  std::optional<WireShadow> shadow{};
  std::optional<WireBorder> border{};

  // Client-measured bounds fallback for self-drawn nodes without explicit size.
  std::optional<WireRect> hintBounds{};

  friend constexpr bool operator==(const WireState &, const WireState &) = default;
};

// ---- Recorded vector & bitmap draw commands for look::drawn nodes --------

namespace path_op {
struct Move {
  float x = 0.0f, y = 0.0f;
  friend constexpr bool operator==(const Move &, const Move &) = default;
};
struct Line {
  float x = 0.0f, y = 0.0f;
  friend constexpr bool operator==(const Line &, const Line &) = default;
};
struct Quad {
  float x1 = 0.0f, y1 = 0.0f, x = 0.0f, y = 0.0f;
  friend constexpr bool operator==(const Quad &, const Quad &) = default;
};
struct Cubic {
  float x1 = 0.0f, y1 = 0.0f, x2 = 0.0f, y2 = 0.0f, x = 0.0f, y = 0.0f;
  friend constexpr bool operator==(const Cubic &, const Cubic &) = default;
};
struct Close {
  friend constexpr bool operator==(const Close &, const Close &) = default;
};
} // namespace path_op

using WirePathStep = spl::variant<path_op::Move, path_op::Line, path_op::Quad, path_op::Cubic, path_op::Close>;

struct WirePath {
  std::vector<WirePathStep> steps;
  friend constexpr bool operator==(const WirePath &, const WirePath &) = default;
};

namespace draw_cmd {
struct Save { friend constexpr bool operator==(const Save &, const Save &) = default; };
struct Restore { friend constexpr bool operator==(const Restore &, const Restore &) = default; };
struct Translate {
  float dx = 0.0f, dy = 0.0f;
  friend constexpr bool operator==(const Translate &, const Translate &) = default;
};
struct Rotate {
  float degrees = 0.0f;
  friend constexpr bool operator==(const Rotate &, const Rotate &) = default;
};
struct ClipRect {
  WireRect rect{};
  friend constexpr bool operator==(const ClipRect &, const ClipRect &) = default;
};
struct ClipRounded {
  WireRect rect{};
  float radius = 0.0f;
  friend constexpr bool operator==(const ClipRounded &, const ClipRounded &) = default;
};
struct ClipOval {
  WireRect oval{};
  friend constexpr bool operator==(const ClipOval &, const ClipOval &) = default;
};
struct ClipRRect {
  WireRRect shape{};
  friend constexpr bool operator==(const ClipRRect &, const ClipRRect &) = default;
};
struct Layer {
  float alpha = 1.0f;
  friend constexpr bool operator==(const Layer &, const Layer &) = default;
};
struct EndLayer { friend constexpr bool operator==(const EndLayer &, const EndLayer &) = default; };
struct Line {
  float x1 = 0.0f, y1 = 0.0f, x2 = 0.0f, y2 = 0.0f;
  float width = 1.0f;
  bolt::fixed<std::uint32_t> colour = 0;
  float alpha = 1.0f;
  bolt::bits<2, std::uint8_t> cap = 1;  // 0=butt, 1=round, 2=square
  friend constexpr bool operator==(const Line &, const Line &) = default;
};
struct Arc {
  WireRect oval{};
  float startDegrees = 0.0f, sweepDegrees = 0.0f;
  float width = 1.0f;
  bolt::fixed<std::uint32_t> colour = 0;
  float alpha = 1.0f;
  friend constexpr bool operator==(const Arc &, const Arc &) = default;
};
struct FillArc {
  WireRect oval{};
  float startDegrees = 0.0f, sweepDegrees = 0.0f;
  bolt::fixed<std::uint32_t> colour = 0;
  float alpha = 1.0f;
  friend constexpr bool operator==(const FillArc &, const FillArc &) = default;
};
struct Circle {
  float cx = 0.0f, cy = 0.0f, r = 0.0f;
  bolt::fixed<std::uint32_t> colour = 0;
  float alpha = 1.0f;
  friend constexpr bool operator==(const Circle &, const Circle &) = default;
};
struct StrokeCircle {
  float cx = 0.0f, cy = 0.0f, r = 0.0f;
  float width = 1.0f;
  bolt::fixed<std::uint32_t> colour = 0;
  float alpha = 1.0f;
  friend constexpr bool operator==(const StrokeCircle &, const StrokeCircle &) = default;
};
struct FillRect {
  WireRect rect{};
  bolt::fixed<std::uint32_t> colour = 0;
  float alpha = 1.0f;
  friend constexpr bool operator==(const FillRect &, const FillRect &) = default;
};
struct FillRounded {
  WireRect rect{};
  float radius = 0.0f;
  bolt::fixed<std::uint32_t> colour = 0;
  float alpha = 1.0f;
  friend constexpr bool operator==(const FillRounded &, const FillRounded &) = default;
};
struct StrokeRounded {
  WireRect rect{};
  float radius = 0.0f;
  bolt::fixed<std::uint32_t> colour = 0;
  float width = 1.0f;
  float alpha = 1.0f;
  friend constexpr bool operator==(const StrokeRounded &, const StrokeRounded &) = default;
};
struct FillRRect {
  WireRRect shape{};
  bolt::fixed<std::uint32_t> colour = 0;
  float alpha = 1.0f;
  friend constexpr bool operator==(const FillRRect &, const FillRRect &) = default;
};
struct StrokeRRect {
  WireRRect shape{};
  float width = 1.0f;
  bolt::fixed<std::uint32_t> colour = 0;
  float alpha = 1.0f;
  friend constexpr bool operator==(const StrokeRRect &, const StrokeRRect &) = default;
};
struct FillPath {
  WirePath path{};
  bolt::fixed<std::uint32_t> colour = 0;
  float alpha = 1.0f;
  friend constexpr bool operator==(const FillPath &, const FillPath &) = default;
};
struct StrokePath {
  WirePath path{};
  float width = 1.0f;
  bolt::fixed<std::uint32_t> colour = 0;
  float alpha = 1.0f;
  bolt::bits<2, std::uint8_t> cap = 1;
  bool roundJoin = true;
  friend constexpr bool operator==(const StrokePath &, const StrokePath &) = default;
};
struct VerticalGradient {
  WireRect rect{};
  bolt::fixed<std::uint32_t> top = 0;
  bolt::fixed<std::uint32_t> bottom = 0;
  float alpha = 1.0f;
  friend constexpr bool operator==(const VerticalGradient &, const VerticalGradient &) = default;
};
struct Text {
  std::string str;
  float x = 0.0f, y = 0.0f, size = 12.0f;
  bolt::fixed<std::uint32_t> colour = 0;
  float alpha = 1.0f;
  bool bold = false;
  bool italic = false;
  bool monospace = false;
  friend constexpr bool operator==(const Text &, const Text &) = default;
};
struct TextClipped {
  std::string str;
  float x = 0.0f, y = 0.0f, maxW = 0.0f, size = 12.0f;
  bolt::fixed<std::uint32_t> colour = 0;
  float alpha = 1.0f;
  bool bold = false;
  bool centered = false;
  bool elided = false;
  bool monospace = false;
  friend constexpr bool operator==(const TextClipped &, const TextClipped &) = default;
};
struct TextBox {
  WireRect box{};
  std::string str;
  float size = 12.0f;
  bolt::fixed<std::uint32_t> colour = 0;
  float alpha = 1.0f;
  float inset = 0.0f;
  bool bold = false;
  bolt::bits<2, std::uint8_t> mode = 0;  // 0=in, 1=centredIn, 2=elidedIn
  bool monospace = false;
  friend constexpr bool operator==(const TextBox &, const TextBox &) = default;
};
struct TextShadowed {
  std::string str;
  float cx = 0.0f, y = 0.0f, size = 12.0f;
  bolt::fixed<std::uint32_t> colour = 0;
  float alpha = 1.0f;
  bool monospace = false;
  friend constexpr bool operator==(const TextShadowed &, const TextShadowed &) = default;
};
struct Image {
  std::uint32_t imageId = 0;
  WireRect dst{};
  float alpha = 1.0f;
  bolt::bits<2, std::uint8_t> sampling = 1;  // 0=sharp, 1=linear, 2=smooth
  bool filled = false;
  friend constexpr bool operator==(const Image &, const Image &) = default;
};
struct ImagePart {
  std::uint32_t imageId = 0;
  WireRect src{};
  WireRect dst{};
  float alpha = 1.0f;
  bolt::bits<2, std::uint8_t> sampling = 1;
  friend constexpr bool operator==(const ImagePart &, const ImagePart &) = default;
};
struct ImageThroughRRect {
  std::uint32_t imageId = 0;
  WireRRect shape{};
  WireRect dst{};
  float alpha = 1.0f;
  bolt::bits<2, std::uint8_t> sampling = 1;
  friend constexpr bool operator==(const ImageThroughRRect &, const ImageThroughRRect &) = default;
};
struct Surface {
  std::uint32_t surfaceId = 0;
  WireRect src{};  // empty (0,0,0,0) => full surface
  WireRect dst{};
  float alpha = 1.0f;
  float cornerRadius = 0.0f;
  bolt::bits<2, std::uint8_t> sampling = 1;
  friend constexpr bool operator==(const Surface &, const Surface &) = default;
};
} // namespace draw_cmd

using WireDrawCmd = spl::variant<
    draw_cmd::Save,
    draw_cmd::Restore,
    draw_cmd::Translate,
    draw_cmd::Rotate,
    draw_cmd::ClipRect,
    draw_cmd::ClipRounded,
    draw_cmd::ClipOval,
    draw_cmd::ClipRRect,
    draw_cmd::Layer,
    draw_cmd::EndLayer,
    draw_cmd::Line,
    draw_cmd::Arc,
    draw_cmd::FillArc,
    draw_cmd::Circle,
    draw_cmd::StrokeCircle,
    draw_cmd::FillRect,
    draw_cmd::FillRounded,
    draw_cmd::StrokeRounded,
    draw_cmd::FillRRect,
    draw_cmd::StrokeRRect,
    draw_cmd::FillPath,
    draw_cmd::StrokePath,
    draw_cmd::VerticalGradient,
    draw_cmd::Text,
    draw_cmd::TextClipped,
    draw_cmd::TextBox,
    draw_cmd::TextShadowed,
    draw_cmd::Image,
    draw_cmd::ImagePart,
    draw_cmd::ImageThroughRRect,
    draw_cmd::Surface>;

// ---- Node look payload ---------------------------------------------------

struct WireTextStyled {
  std::uint32_t first = 0;
  std::uint32_t last = 0;
  bool strong = false;
  bool emphasis = false;
  bool struck = false;
  bool code = false;
  bool quote = false;
  bool underline = false;
  bool spoiler = false;
  bool marked = false;
  bool block = false;
  std::int16_t depth = 0;
  std::optional<bolt::fixed<std::uint32_t>> colour{};
  std::optional<bolt::fixed<std::uint32_t>> background{};
  float scale = 1.0f;
  friend constexpr bool operator==(const WireTextStyled &, const WireTextStyled &) = default;
};

struct WireTextLink {
  std::uint32_t first = 0;
  std::uint32_t last = 0;
  bool pill = false;
  bool picture = false;
  std::string target;
  std::string plain;
  friend constexpr bool operator==(const WireTextLink &, const WireTextLink &) = default;
};

namespace wire_look {
struct Box {
  std::optional<bolt::fixed<std::uint32_t>> colour{};
  friend constexpr bool operator==(const Box &, const Box &) = default;
};
struct Flow {
  WireFlowOptions options{};
  friend constexpr bool operator==(const Flow &, const Flow &) = default;
};
struct Words {
  std::string text;
  float size = 12.0f;
  bolt::fixed<std::uint32_t> colour = 0;
  bool bold = false;
  bool elided = false;
  std::optional<bool> wrapped{};
  bolt::fixed<std::uint32_t> linkColour = 0;
  bolt::fixed<std::uint32_t> quoteColour = 0;
  std::vector<WireTextStyled> styles;
  std::vector<WireTextLink> links;
  friend constexpr bool operator==(const Words &, const Words &) = default;
};
struct Scrolled {
  float offset = 0.0f;
  friend constexpr bool operator==(const Scrolled &, const Scrolled &) = default;
};
struct Drawn {
  // Commands recorded with the node's top-left at (originX, originY);
  // host translates by (hostBounds.fLeft - originX, hostBounds.fTop - originY).
  float originX = 0.0f;
  float originY = 0.0f;
  std::vector<WireDrawCmd> cmds;
  friend constexpr bool operator==(const Drawn &, const Drawn &) = default;
};
struct Field {
  std::string text;
  std::string placeholder;
  bool multiline = false;
  bool masked = false;
  float size = 12.0f;
  bolt::fixed<std::uint32_t> colour = 0;
  std::optional<std::uint32_t> selAnchor{};
  std::optional<std::uint32_t> selCaret{};
  friend constexpr bool operator==(const Field &, const Field &) = default;
};
struct Surface {
  std::uint32_t surfaceId = 0;
  float alpha = 1.0f;
  bolt::bits<2, std::uint8_t> sampling = 1;
  bool preferHwLayer = false;
  friend constexpr bool operator==(const Surface &, const Surface &) = default;
};
} // namespace wire_look

using WireLook = spl::variant<
    wire_look::Box,
    wire_look::Flow,
    wire_look::Words,
    wire_look::Scrolled,
    wire_look::Drawn,
    wire_look::Field,
    wire_look::Surface>;

struct WireNode {
  std::uint64_t id = 0;
  bool pressable = false;
  WireState state{};
  WireLook look{wire_look::Box{}};
  std::vector<std::uint64_t> children;
  friend constexpr bool operator==(const WireNode &, const WireNode &) = default;
};

struct WireBitmap {
  std::uint32_t imageId = 0;
  std::uint16_t width = 0;
  std::uint16_t height = 0;
  std::vector<std::uint8_t> rgba;  // width * height * 4 (RGBA8888 unpremul)
  friend constexpr bool operator==(const WireBitmap &, const WireBitmap &) = default;
};

struct WireScrollSync {
  std::uint64_t nodeId = 0;
  float offset = 0.0f;
  friend constexpr bool operator==(const WireScrollSync &, const WireScrollSync &) = default;
};

// ---- Live pixel / video surfaces (data plane) ----------------------------

struct SurfaceCreate {
  std::uint32_t surfaceId = 0;
  std::uint16_t width = 0;
  std::uint16_t height = 0;
  std::uint32_t stride = 0;  // plane-0 row bytes (RGBA/BGRA or Y plane)
  SurfaceFormat format = SurfaceFormat::RGBA8888;
  bolt::bits<3, std::uint8_t> bufferCount = 2;  // 1..4 ring buffers
  BackingKind backing = BackingKind::Inline;
  bool preferHwLayer = false;
  friend constexpr bool operator==(const SurfaceCreate &, const SurfaceCreate &) = default;
};

struct SurfaceCommit {
  std::uint32_t surfaceId = 0;
  bolt::bits<3, std::uint8_t> bufferIndex = 0;
  std::int32_t scrollX = 0;
  std::int32_t scrollY = 0;
  std::vector<WireIRect> dirtyRects;      // empty => full frame
  std::vector<std::uint8_t> inlinePixels; // empty for ShmFd / DmabufFd / HostLayer
  friend constexpr bool operator==(const SurfaceCommit &, const SurfaceCommit &) = default;
};

struct SurfaceDestroy {
  std::uint32_t surfaceId = 0;
  friend constexpr bool operator==(const SurfaceDestroy &, const SurfaceDestroy &) = default;
};

struct SurfaceRelease {
  std::uint32_t surfaceId = 0;
  bolt::bits<3, std::uint8_t> bufferIndex = 0;
  friend constexpr bool operator==(const SurfaceRelease &, const SurfaceRelease &) = default;
};

// ---- Handshake, frame diffs, and reverse input messages ------------------

struct ClientHello {
  bolt::fixed<std::uint64_t> schemaHash = 0;
  std::string licenseTag;
  std::string clientName;
  std::string mountSlot;
  std::uint16_t preferredWidth = 0;
  std::uint16_t preferredHeight = 0;
  WireCaps caps{};
  friend constexpr bool operator==(const ClientHello &, const ClientHello &) = default;
};

namespace reject_reason {
struct Ok { friend constexpr bool operator==(const Ok &, const Ok &) = default; };
struct SchemaMismatch {
  bolt::fixed<std::uint64_t> expectedHash = 0;
  friend constexpr bool operator==(const SchemaMismatch &, const SchemaMismatch &) = default;
};
struct IncompatibleLicense { friend constexpr bool operator==(const IncompatibleLicense &, const IncompatibleLicense &) = default; };
} // namespace reject_reason

using RejectReason = spl::variant<reject_reason::Ok, reject_reason::SchemaMismatch, reject_reason::IncompatibleLicense>;

struct ServerHello {
  bool accepted = false;
  RejectReason reason{reject_reason::Ok{}};
  bolt::fixed<std::uint64_t> serverSchemaHash = 0;
  std::uint16_t surfaceWidth = 0;
  std::uint16_t surfaceHeight = 0;
  float scale = 1.0f;
  WireCaps caps{};
  friend constexpr bool operator==(const ServerHello &, const ServerHello &) = default;
};

struct FramePatch {
  std::uint32_t frameSeq = 0;
  std::uint64_t rootId = 0;
  std::vector<WireBitmap> bitmaps;
  std::vector<WireNode> upserts;
  std::vector<std::uint64_t> removes;
  std::vector<WireScrollSync> scrolls;
  friend constexpr bool operator==(const FramePatch &, const FramePatch &) = default;
};

namespace input_event {
struct Click {
  std::uint64_t nodeId = 0;
  float localX = 0.0f;
  float localY = 0.0f;
  bolt::bits<2, std::uint8_t> button = 0;  // 0=left, 1=right, 2=middle
  friend constexpr bool operator==(const Click &, const Click &) = default;
};
struct PointerMove {
  std::uint64_t nodeId = 0;
  float localX = 0.0f;
  float localY = 0.0f;
  friend constexpr bool operator==(const PointerMove &, const PointerMove &) = default;
};
struct TextEdit {
  std::uint64_t nodeId = 0;
  std::string text;
  friend constexpr bool operator==(const TextEdit &, const TextEdit &) = default;
};
struct Key {
  std::uint64_t nodeId = 0;
  std::uint32_t keyCode = 0;
  bolt::bits<4, std::uint8_t> modifiers = 0;  // shift, ctrl, alt, super
  bool down = true;
  bool repeat = false;
  friend constexpr bool operator==(const Key &, const Key &) = default;
};
struct Scroll {
  std::uint64_t nodeId = 0;
  float offset = 0.0f;
  friend constexpr bool operator==(const Scroll &, const Scroll &) = default;
};
struct Resize {
  std::uint16_t width = 0;
  std::uint16_t height = 0;
  float scale = 1.0f;
  friend constexpr bool operator==(const Resize &, const Resize &) = default;
};
struct Tick {
  float dtMs = 0.0f;
  friend constexpr bool operator==(const Tick &, const Tick &) = default;
};
struct Visibility {
  bool visible = true;
  friend constexpr bool operator==(const Visibility &, const Visibility &) = default;
};
} // namespace input_event

using InputEvent = spl::variant<
    input_event::Click,
    input_event::PointerMove,
    input_event::TextEdit,
    input_event::Key,
    input_event::Scroll,
    input_event::Resize,
    input_event::Tick,
    input_event::Visibility>;

using ClientMsg = spl::variant<ClientHello, FramePatch, SurfaceCreate, SurfaceCommit, SurfaceDestroy>;
using ServerMsg = spl::variant<ServerHello, InputEvent, SurfaceRelease>;

// Structural protocol fingerprint derived at compile time by bolt::schema_hash.
// Any change to any wire type automatically invalidates mismatched peers.
inline constexpr std::uint64_t kWireSchemaHash =
    bolt::schema_hash<ClientMsg>() ^ (bolt::schema_hash<ServerMsg>() * 0x9E3779B97F4A7C15ull);

// Generous decode limits for wire frames (bitmaps & inline surface frames).
inline constexpr bolt::limits kWireLimits{
    .max_bytes = 16u << 20,
    .max_elements = 4u << 20,
    .max_depth = 32u,
    .allow_non_finite = false,
    .check_utf8 = true,
};

// Out-of-line bolt codecs compiled once in libskiff_wire.a (keeps client & host
// TUs fast and avoids re-instantiating bolt over WireDrawCmd in every consumer).
[[nodiscard]] std::vector<std::byte> encodeClientMsg(const ClientMsg &msg);
[[nodiscard]] std::expected<ClientMsg, bolt::error> decodeClientMsg(std::span<const std::byte> bytes);
[[nodiscard]] std::vector<std::byte> encodeServerMsg(const ServerMsg &msg);
[[nodiscard]] std::expected<ServerMsg, bolt::error> decodeServerMsg(std::span<const std::byte> bytes);

// ---- Helpers converting between skiff.core types and wire types ----------

[[nodiscard]] constexpr WireAxes toWireAxes(scene::Axes a) noexcept {
  return {a.has<scene::axis::x>(), a.has<scene::axis::y>()};
}
[[nodiscard]] constexpr scene::Axes fromWireAxes(WireAxes w) noexcept {
  scene::Axes a{};
  if (w.x) a = a | scene::axes::kX;
  if (w.y) a = a | scene::axes::kY;
  return a;
}

[[nodiscard]] inline std::uint8_t toWireCursor(const scene::Cursor &c) noexcept {
  return spl::visit(spl::overloaded{
      [](scene::cursor::arrow) -> std::uint8_t { return 0; },
      [](scene::cursor::text) -> std::uint8_t { return 1; },
      [](scene::cursor::hand) -> std::uint8_t { return 2; },
      [](scene::cursor::resize_horizontal) -> std::uint8_t { return 3; },
      [](scene::cursor::resize_vertical) -> std::uint8_t { return 4; },
  }, c);
}
[[nodiscard]] inline scene::Cursor fromWireCursor(std::uint8_t c) noexcept {
  switch (c) {
    case 1: return scene::cursor::text{};
    case 2: return scene::cursor::hand{};
    case 3: return scene::cursor::resize_horizontal{};
    case 4: return scene::cursor::resize_vertical{};
    default: return scene::cursor::arrow{};
  }
}

[[nodiscard]] inline WireFlowOptions toWireFlow(const scene::FlowOptions &o) noexcept {
  const bool horiz = spl::visit(spl::overloaded{
      [](scene::direction::vertical) { return false; },
      [](scene::direction::horizontal) { return true; },
  }, o.direction);
  const std::uint8_t just = spl::visit(spl::overloaded{
      [](scene::justify::start) -> std::uint8_t { return 0; },
      [](scene::justify::middle) -> std::uint8_t { return 1; },
      [](scene::justify::end) -> std::uint8_t { return 2; },
      [](scene::justify::space_between) -> std::uint8_t { return 3; },
      [](scene::justify::space_around) -> std::uint8_t { return 4; },
  }, o.justify);
  return WireFlowOptions{
      .horizontal = horiz,
      .wrap = o.wrap,
      .centreRows = o.centreRows,
      .justify = just,
      .spacingX = o.spacingX,
      .spacingY = o.spacingY,
      .crossAlign = o.crossAlign.at,
  };
}

[[nodiscard]] inline scene::FlowOptions fromWireFlow(const WireFlowOptions &w) noexcept {
  scene::FlowOptions o{};
  o.direction = w.horizontal ? scene::Direction{scene::direction::horizontal{}}
                             : scene::Direction{scene::direction::vertical{}};
  o.wrap = w.wrap;
  o.centreRows = w.centreRows;
  o.spacingX = w.spacingX;
  o.spacingY = w.spacingY;
  o.crossAlign = scene::Align{w.crossAlign};
  switch (w.justify.value) {
    case 1: o.justify = scene::justify::middle{}; break;
    case 2: o.justify = scene::justify::end{}; break;
    case 3: o.justify = scene::justify::space_between{}; break;
    case 4: o.justify = scene::justify::space_around{}; break;
    default: o.justify = scene::justify::start{}; break;
  }
  return o;
}

[[nodiscard]] constexpr std::uint8_t toWireModifiers(scene::Modifiers m) noexcept {
  std::uint8_t bits = 0;
  if (m.has<scene::modifier::shift>()) bits |= 1u;
  if (m.has<scene::modifier::control>()) bits |= 2u;
  if (m.has<scene::modifier::alt>()) bits |= 4u;
  if (m.has<scene::modifier::super>()) bits |= 8u;
  return bits;
}

[[nodiscard]] constexpr scene::Modifiers fromWireModifiers(std::uint8_t bits) noexcept {
  scene::Modifiers m{};
  if (bits & 1u) m = m | scene::modifiers::kShift;
  if (bits & 2u) m = m | scene::modifiers::kControl;
  if (bits & 4u) m = m | scene::modifiers::kAlt;
  if (bits & 8u) m = m | scene::modifiers::kSuper;
  return m;
}

} // namespace skiff::wire
