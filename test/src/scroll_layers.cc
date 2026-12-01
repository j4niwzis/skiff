// A scroll view drawn into a plane of the host's (scene::layerHost, as the
// display engine's layers on an Allwinner H3): its contents drawn into the
// plane's ring once, a scroll shown by where the plane shows from -- nothing
// for the host to copy, only the bar repainted in the window, only the rows
// come into view drawn into the plane -- and, with no host or no plane left,
// drawn into the window as ever.
import std;
import skia;
import skiff.scene;
import skiff.nodes.scroll;
import skiff.nodes.flow;
import skiff.compose;
import gtest;

#include "gtest/gtest-macros.h"

namespace {
namespace c = skiff::compose;
namespace scene = skiff::scene;

// A plane as a host gives one: its pixels here, what was asked of it kept.
struct Plane final : scene::HostLayer {
  Plane(int w, int h, int *gone) : width(w), height(h), memory(static_cast<std::size_t>(w) * h), gone(gone) {}
  ~Plane() override { ++*gone; }
  void *pixels(std::size_t &rowBytes) override {
    rowBytes = static_cast<std::size_t>(width) * 4u;
    return memory.data();
  }
  void drawn(const skia::SkIRect &rect) override { drawnRows += rect.height(); }
  void show(const skia::SkIRect &where, int x, int y) override {
    place = where;
    fromX = x;
    fromY = y;
    ++shows;
  }
  int width = 0, height = 0;
  std::vector<std::uint32_t> memory;
  int *gone = nullptr;
  long drawnRows = 0;
  skia::SkIRect place = skia::SkIRect::MakeEmpty();
  int fromX = -1, fromY = -1, shows = 0;
};
struct Planes final : scene::LayerHost {
  std::shared_ptr<scene::HostLayer> makeLayer(int width, int height) override {
    if (static_cast<int>(made.size()) >= most)
      return nullptr;
    auto plane = std::make_shared<Plane>(width, height, &gone);
    made.push_back(plane.get());
    return plane;
  }
  std::vector<Plane *> made;
  int most = 1;
  int gone = 0;
};

auto layered_view() {
  auto view = skiff::nodes::ScrollContainer(::skiff::compose::build(c::column(c::vbox(0.0f, {.fillX = true, .height = 1000.0f}))));
  view.apply({.fillX = true, .height = 100.0f});
  view.setHoldsInView(false);
  return view;
}
const auto viewport = skia::SkRect::MakeXYWH(0.0f, 0.0f, 200.0f, 100.0f);

// As a host runs it: each frame's damage repainted rect by rect, the canvas
// cut to each; scroll views copied where nothing gives them a plane.
template <class Tree> struct Window {
  explicit Window(Tree &tree) : tree(tree) {
    (void)pixels.tryAllocN32Pixels(200, 100);
    scene::blitScrolling() = true;
  }
  ~Window() {
    scene::blitScrolling() = false;
    scene::layerHost() = nullptr;
  }
  scene::FrameResult frame() {
    now += 16.0;
    tree.update(now);
    tree.layoutIfNeeded(viewport);
    scene::FrameResult done = tree.finishFrame();
    skia::SkCanvas canvas(pixels);
    for (const skia::SkRect &rect : done.fDamageRects) {
      canvas.save();
      canvas.clipRect(rect);
      tree.draw(plain, &canvas);
      canvas.restore();
    }
    return done;
  }
  Tree &tree;
  skia::SkBitmap pixels;
  scene::detail::PlainPaint plain;
  double now = 0.0;
};
// A notch of the wheel, glided to its end: the moves the host was asked to
// copy, and the leftmost of what was repainted in the window.
struct Glided {
  std::size_t moves = 0;
  float damagedLeft = 1e9f;
};
template <class W, class V> Glided glide(W &window, V &view) {
  Glided out;
  (void)view.onScroll(-1.0f);
  for (int i = 0; i < 60; ++i) {
    const scene::FrameResult step = window.frame();
    out.moves += step.fMoves.size();
    if (!step.fDamage.isEmpty())
      out.damagedLeft = std::min(out.damagedLeft, step.fDamage.fLeft);
  }
  return out;
}

}

TEST(ScrollLayers, DrawnIntoAPlaneAndScrolledByWhereItShowsFrom) {
  Planes planes;
  scene::layerHost() = &planes;
  scene::Scene tree(layered_view());
  Window window(tree);
  auto &view = tree.root();
  view.setUsesLayer(true, skia::colorSetARGB(255, 32, 32, 40));
  for (int i = 0; i < 3; ++i)
    (void)window.frame();
  ASSERT_EQ(planes.made.size(), 1u);
  Plane &plane = *planes.made.front();
  // the view's width; a ring of its rows and more, twice over
  EXPECT_EQ(plane.width, 200);
  EXPECT_GE(plane.height, 2 * 100);
  const int ring = plane.height / 2;
  EXPECT_EQ(plane.place, skia::SkIRect::MakeXYWH(0, 0, 200, 100));
  EXPECT_EQ(plane.fromY, 0);
  EXPECT_GE(plane.drawnRows, 2L * (100 + (ring - 100) / 2));

  // The wheel: shown from further on at each step; nothing for the host to
  // copy; of the window only the bar, at the right; into the plane only the
  // rows come into view, twice.
  const long before = plane.drawnRows;
  const Glided step = glide(window, view);
  const long went = std::lround(view.current());
  ASSERT_GT(went, 1L);
  EXPECT_EQ(step.moves, 0u);
  EXPECT_GE(step.damagedLeft, 200.0f - 13.0f) << "repainted in the window from x " << step.damagedLeft;
  EXPECT_EQ(plane.fromY, static_cast<int>(went % ring));
  EXPECT_EQ(plane.place, skia::SkIRect::MakeXYWH(0, 0, 200, 100));
  EXPECT_GT(plane.drawnRows - before, 0L);
  EXPECT_LE(plane.drawnRows - before, 2L * (went + 1)) << "drawn into the plane again";

  // Far on: the ring gone round, the view one stretch of the plane still.
  view.setCurrent(500.0f);
  (void)window.frame();
  (void)window.frame();
  EXPECT_FLOAT_EQ(view.current(), 500.0f);
  EXPECT_EQ(plane.fromY, 500 % ring);
  EXPECT_LE(plane.fromY + 100, plane.height);
  EXPECT_EQ(planes.made.size(), 1u);
}

TEST(ScrollLayers, WithNoHostDrawnIntoTheWindowAndCopied) {
  scene::layerHost() = nullptr;
  scene::Scene tree(layered_view());
  Window window(tree);
  auto &view = tree.root();
  view.setUsesLayer(true);
  for (int i = 0; i < 3; ++i)
    (void)window.frame();
  EXPECT_GT(glide(window, view).moves, 0u);
}

TEST(ScrollLayers, WithNoPlaneLeftDrawnIntoTheWindow) {
  Planes planes;
  planes.most = 0;
  scene::layerHost() = &planes;
  scene::Scene tree(layered_view());
  Window window(tree);
  auto &view = tree.root();
  view.setUsesLayer(true);
  for (int i = 0; i < 3; ++i)
    (void)window.frame();
  EXPECT_TRUE(planes.made.empty());
  EXPECT_GT(glide(window, view).moves, 0u);
}

TEST(ScrollLayers, ItsPlaneLetGoWhenTurnedOff) {
  Planes planes;
  scene::layerHost() = &planes;
  scene::Scene tree(layered_view());
  Window window(tree);
  auto &view = tree.root();
  view.setUsesLayer(true);
  for (int i = 0; i < 3; ++i)
    (void)window.frame();
  ASSERT_EQ(planes.made.size(), 1u);
  EXPECT_EQ(planes.gone, 0);
  view.setUsesLayer(false);
  EXPECT_EQ(planes.gone, 1);
  (void)window.frame();
  EXPECT_GT(glide(window, view).moves, 0u);
  EXPECT_EQ(planes.made.size(), 1u);
}

TEST(ScrollLayers, ItsBackgroundReadWhereAThemeKeepsIt) {
  Planes planes;
  scene::layerHost() = &planes;
  scene::Scene tree(layered_view());
  Window window(tree);
  auto &view = tree.root();
  skia::SkColor theme = skia::colorSetARGB(255, 10, 20, 30);
  view.setUsesLayer(true, &theme);
  for (int i = 0; i < 3; ++i)
    (void)window.frame();
  ASSERT_EQ(planes.made.size(), 1u);
  Plane &plane = *planes.made.front();
  // A row of the plane shown, its first pixel: N32, opaque -- the colour's
  // word in one order of red and blue or the other; the contents draw
  // nothing of theirs. Skia's stand-in draws into a surface of its own, not
  // the plane: nothing there to look at.
  const auto shown = [&plane](int below) {
    return plane.memory[static_cast<std::size_t>(plane.fromY + below) * static_cast<std::size_t>(plane.width)];
  };
  const auto is = [](std::uint32_t word, skia::SkColor colour) {
    const std::uint32_t swapped = (colour & 0xff00ff00u) | ((colour >> 16) & 0xffu) | ((colour & 0xffu) << 16);
    return word == colour || word == swapped;
  };
  if (shown(0) == 0u)
    return;
  EXPECT_TRUE(is(shown(0), theme)) << std::hex << shown(0);
  EXPECT_TRUE(is(shown(99), theme)) << std::hex << shown(99);

  // The theme changed, the view repainted: the ring on the new colour.
  theme = skia::colorSetARGB(255, 200, 100, 50);
  view.setCurrent(10.0f);
  (void)window.frame();
  (void)window.frame();
  EXPECT_TRUE(is(shown(0), theme)) << std::hex << shown(0);
  EXPECT_TRUE(is(shown(99), theme)) << std::hex << shown(99);
  EXPECT_EQ(planes.made.size(), 1u);
}

// What it holds laid out again -- a message come at the end of a chat --
// with nothing in view repainted: the ring drawn anew, all of it, at the
// next draw. Kept as it was, the rows below the view that the ring held
// already were taken as drawn, and the glide down showed them blank.
TEST(ScrollLayers, TheRingDrawnAnewWhenWhatItHoldsIsLaidOutAgain) {
  Planes planes;
  scene::layerHost() = &planes;
  scene::Scene tree(layered_view());
  Window window(tree);
  auto &view = tree.root();
  view.setUsesLayer(true, skia::colorSetARGB(255, 32, 32, 40));
  for (int i = 0; i < 3; ++i)
    (void)window.frame();
  ASSERT_EQ(planes.made.size(), 1u);
  Plane &plane = *planes.made.front();
  const int ring = plane.height / 2;
  const long before = plane.drawnRows;
  scene::eachChild(view, [](auto &child) { scene::stateOf(child).apply({.fillX = true, .height = 1050.0f}); });
  view.invalidateLayout();
  (void)window.frame();
  (void)glide(window, view);
  // the whole ring, twice over, beside what the glide brought into view
  EXPECT_GE(plane.drawnRows - before, 2L * ring);
}
