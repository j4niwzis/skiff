// A chat's messages as mux makes them, at their smallest: rows kept by their
// keys (memo_rows), each recorded (drawn once and played back) and coming in
// moving where it has just come (appearing). A message comes at the end:
// its room made, and it drawn there -- the pixels as a host with partial
// redraw keeps them, each frame only its damage repainted, the same as the
// tree drawn whole; and the new row's colour in its box.
import std;
import skia;
import skiff.scene;
import skiff.nodes.scroll;
import skiff.nodes.flow;
import skiff.nodes.box;
import skiff.paint;
import skiff.compose;
import gtest;

#include "gtest/gtest-macros.h"

namespace {
namespace c = skiff::compose;
namespace scene = skiff::scene;
constexpr float kWidth = 300.0f, kHeight = 600.0f;
const auto window = skia::SkRect::MakeWH(kWidth, kHeight);

// A message: its key, and its view -- its height, and whether it has just
// come (1) or not (0), as the view's last digit.
using item = std::pair<int, int>;
skia::SkColor colour_of(int key) { return 0xff000000u | static_cast<skia::SkColor>((key * 0x3f2a17 + 0x405060) & 0xffffff); }
auto message_row(const item& one) {
  const bool arrives = one.second % 10 == 1;
  const float height = static_cast<float>(one.second / 10);
  return ::skiff::compose::build(c::appearing(arrives, c::recorded(
      c::column(c::vbox(0.0f) | c::fill_x | c::content_y | c::with({.padding = {4.0f, 8.0f, 4.0f, 8.0f}}),
                c::styled({.fillX = true, .height = height}, skiff::nodes::Box<>(colour_of(one.first)))))));
}
inline constexpr auto make_row = [](const item& one) { return message_row(one); };
auto messages_view() {
  auto line = c::styled({.fillX = true, .autoSize = scene::axes::kY},
      c::memo_rows<int, int, item>(make_row, skiff::nodes::ColumnStack{}));
  return ::skiff::compose::build(c::virtual_rows<item>([](const item &one) { return one.second / 10 + 8; },
      c::styled({.fillX = true, .height = kHeight}, c::scrolled(std::move(line)))));
}

// What a frame draws, recorded, laid into pixels here (skia_lite draws into
// none of its own): rects and rounded rects filled as rects, under the clips.
struct Raster {
  int w = 0, h = 0;
  std::vector<skia::SkColor> px;
  Raster(int width, int height) : w(width), h(height), px(static_cast<std::size_t>(width * height), 0xff000000u) {}
  void fill(skia::SkRect r, const std::vector<skia::SkRect> &clips, skia::SkColor colour) {
    for (const skia::SkRect &cut : clips)
      if (!r.intersect(cut))
        return;
    const skia::SkIRect i = r.round();
    for (int y = std::max(0, i.fTop); y < std::min(h, i.fBottom); ++y)
      for (int x = std::max(0, i.fLeft); x < std::min(w, i.fRight); ++x)
        px[static_cast<std::size_t>(y * w + x)] = colour;
  }
  static skia::SkRect mapped(const skia::SkMatrix &m, float l, float t, float ww, float hh) {
    const float x0 = m.getTranslateX() + m.getScaleX() * l, y0 = m.getTranslateY() + m.getScaleY() * t;
    const float x1 = m.getTranslateX() + m.getScaleX() * (l + ww), y1 = m.getTranslateY() + m.getScaleY() * (t + hh);
    return skia::SkRect::MakeLTRB(std::min(x0, x1), std::min(y0, y1), std::max(x0, x1), std::max(y0, y1));
  }
  // A picture played, under the matrix and clips it is played in.
  void play(const skia::SkPicture &picture, std::vector<std::vector<skia::SkRect>> &stack) {
    using Cmd = std::remove_cvref_t<decltype(picture.commands().front())>;
    for (const Cmd &one : picture.commands()) {
      auto &clips = stack.back();
      switch (one.kind) {
      case Cmd::kSave:
      case Cmd::kLayer:
        stack.push_back(stack.back());
        break;
      case Cmd::kRestore:
        if (stack.size() > 1)
          stack.pop_back();
        break;
      case Cmd::kClip:
        if (one.shape.size() >= 5 && (one.shape[0] == 6.0f || one.shape[0] == 7.0f))
          clips.push_back(mapped(one.matrix, one.shape[1], one.shape[2], one.shape[3], one.shape[4]));
        break;
      case Cmd::kClear:
        fill(skia::SkRect::MakeWH(static_cast<float>(w), static_cast<float>(h)), clips, one.colour | 0xff000000u);
        break;
      case Cmd::kDraw:
        if (one.shape.size() >= 5 && (one.shape[0] == 6.0f || one.shape[0] == 7.0f) && one.paint.getAlpha() > 0)
          fill(mapped(one.matrix, one.shape[1], one.shape[2], one.shape[3], one.shape[4]), clips, one.paint.getColor() | 0xff000000u);
        break;
      default:
        break;
      }
    }
  }
  void play(const skia::SkPicture &picture) {
    std::vector<std::vector<skia::SkRect>> stack{{}};
    play(picture, stack);
  }
};
template <class Tree> skia::Sp<skia::SkPicture> recorded(Tree &tree, std::optional<skia::SkRect> cut) {
  static scene::detail::PlainPaint plain;
  skia::SkPictureRecorder recorder;
  skia::SkCanvas *canvas = recorder.beginRecording(window);
  canvas->save();
  if (cut)
    canvas->clipRect(*cut);
  canvas->clear(skia::SkColor{0xff000000u});
  tree.draw(plain, canvas);
  canvas->restore();
  return recorder.finishRecordingAsPicture();
}

struct Shown {
  std::size_t differing = 0;   // pixels the kept frame and a whole redraw differ in
  std::size_t newColoured = 0; // pixels of the new message's colour on screen
  std::size_t newWhole = 0;    // the same, in a whole redraw
};
// `count` messages, then one more come at the end; frames until all rests.
Shown arrive(int count, int height, int follow = 0) {
  scene::Scene tree(messages_view());
  auto &list = tree.root();
  std::vector<item> items;
  for (int i = 0; i < count; ++i)
    items.emplace_back(i, height * 10);
  Raster kept(static_cast<int>(kWidth), static_cast<int>(kHeight));
  double now = 0.0;
  const auto frame = [&] {
    now += 16.0;
    list.read(items);
    tree.update(now);
    tree.layoutIfNeeded(window);
    const scene::FrameResult done = tree.finishFrame();
    std::vector<skia::SkRect> rects = done.fDamageRects;
    if (rects.empty() && !done.fDamage.isEmpty())
      rects.push_back(done.fDamage);
    for (const skia::SkRect &rect : rects)
      if (const auto picture = recorded(tree, rect))
        kept.play(*picture);
  };
  for (int i = 0; i < 10; ++i)
    frame();
  // At the end, as a chat is read: the newest at the bottom.
  list.setCurrent(1e9f);
  for (int i = 0; i < 10; ++i)
    frame();
  items.emplace_back(count, height * 10 + 1);
  // The list follows its end as a chat does where it was at it: at the
  // frame the message comes in, or  frames after.
  for (int i = 0; i < 60; ++i) {
    if (i == follow)
      list.setCurrent(1e9f);
    frame();
  }
  Raster whole(static_cast<int>(kWidth), static_cast<int>(kHeight));
  if (const auto picture = recorded(tree, std::nullopt))
    whole.play(*picture);
  Shown out;
  for (std::size_t i = 0; i < kept.px.size(); ++i) {
    out.differing += kept.px[i] != whole.px[i];
    out.newColoured += kept.px[i] == colour_of(count);
    out.newWhole += whole.px[i] == colour_of(count);
  }
  return out;
}
}  // namespace

TEST(ArrivingRow, ComesDrawnInTheRoomMadeForIt) {
  const Shown shown = arrive(4, 60);
  EXPECT_GT(shown.newWhole, 0u) << "the new message is not in the tree drawn whole";
  EXPECT_GT(shown.newColoured, 0u) << "the new message is not on screen";
  EXPECT_EQ(shown.differing, 0u);
}

TEST(ArrivingRow, ComesDrawnUnderManyOthers) {
  const Shown shown = arrive(20, 60);
  EXPECT_GT(shown.newColoured, 0u) << "the new message is not on screen";
  EXPECT_EQ(shown.differing, 0u);
}

TEST(ArrivingRow, ComesDrawnUnderManyOthersFollowedLater) {
  for (const int follow : {1, 2, 5, 20}) {
    const Shown shown = arrive(20, 60, follow);
    EXPECT_GT(shown.newColoured, 0u) << "the new message is not on screen, followed " << follow << " frames on";
    EXPECT_EQ(shown.differing, 0u) << "followed " << follow << " frames on";
  }
}
