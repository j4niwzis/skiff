// A message come at the end of mux's timeline from the one who sent the last:
// the row before made again without its face (no longer the last of the
// run), the new one made with it -- the face out of the row's flow, at its
// bottom left, as the avatars plugin hangs it. Drawn as a host with partial
// redraw draws it: each frame only its damage repainted into pixels kept
// between frames. The new message and its face on screen, and the screen
// the tree drawn whole.
#include "skiff/named.h"
import std;
import skia;
import splice;
import gtest;
import skiff.scene;
import skiff.model;
import skiff.bind;
import skiff.compose;
import skiff.nodes;
import skiff.paint;

#include "gtest/gtest-macros.h"

#include "compose_common.inc"

namespace {
namespace c = skiff::compose;
using namespace window_edge;

constexpr float kWidth = 300.0f, kHeight = 400.0f;
constexpr skia::SkColor kFace = 0xffff2020u;
skia::SkColor colour_of(int i) { return 0xff000000u | static_cast<skia::SkColor>((i * 0x2f4a17 + 0x405060) & 0x7f7f7f); }

// A run of one sender's messages: each row's view, whether it is the last
// of the run (its face hung under it) -- the last held.
using FaceItem = std::tuple<std::string, int>;
struct RunSrc {
  using Told = FeedTold;
  static std::size_t count(const FeedModel &m, const Told &) { return static_cast<std::size_t>(m.root().feed.fValue.count); }
  static std::string key(const FeedModel &m, const Told &, std::size_t i) { return std::format("m{}", m.root().feed.fValue.first + static_cast<int>(i)); }
  static std::optional<std::size_t> index(const FeedModel &m, const Told &t, const std::string &id) {
    for (std::size_t i = 0; i < count(m, t); ++i)
      if (key(m, t, i) == id)
        return i;
    return std::nullopt;
  }
  static bool counts(const FeedModel &, const Told &, std::size_t) { return true; }
  static model::Revision revision(const FeedModel &m, const Told &) { return m.revision(); }
  // The view: its number, and 1000 more where it is the last of the run.
  static std::vector<FaceItem> items(const FeedModel &m, const Told &t, std::size_t from, std::size_t to, const std::optional<std::string> &) {
    const std::size_t all = count(m, t);
    return std::views::iota(from, to) | std::views::transform([&](std::size_t i) {
             return FaceItem{key(m, t, i), static_cast<int>(i) + (i + 1 == all ? 1000 : 0)};
           }) | std::ranges::to<std::vector>();
  }
};
struct Bubble : nodes::Box<> {
  explicit Bubble(skia::SkColor colour, float height = 36.0f) : nodes::Box<>(colour) { this->apply({.width = 160.0f, .height = height}); }
};
struct Face : nodes::Box<> {
  Face() : nodes::Box<>(kFace) { this->apply({.width = 36.0f, .height = 36.0f, .cornerRadius = 18.0f}); }
};
// As mux's message row: the face out of the row's flow, at its bottom left;
// the bubble in it -- coming in moving where it has just come.
struct MakeFaceRow {
  bool arriving = true;
  compose::Held operator()(const FaceItem &one) const {
    const int view = std::get<1>(one);
    const bool last = view >= 1000;
    auto face = c::build(c::visible(last, c::styled({.place = scene::anchor::kBottomLeft, .x = -48.0f, .y = -1.0f, .alpha = 1.0f}, Face())));
    return compose::Held(c::build(c::appearing(arriving,
        c::row(c::justified(c::hbox(8.0f) | c::fill_x | c::content_y | c::with({.padding = {1.0f, 0.0f, 1.0f, 48.0f}, .hoverBackground = 0xff202830u}), nodes::justify::start{}),
               std::move(face), compose::Held(Bubble(colour_of(view % 1000), 24.0f + static_cast<float>(((view % 1000) * 37 + 4000) % 90)))))));
  }
};
using FaceWindow = c::WindowFrom<RunSrc, FeedModel, std::string, int, compose::Held, MakeFaceRow, c::NoLocate, Tag>;

// What a frame draws, recorded and laid into pixels here: rects and rounded
// rects filled as rects, under the clips in force.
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
  void play(const skia::SkPicture &picture) {
    std::vector<std::vector<skia::SkRect>> stack{{}};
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
};
template <class Tree> skia::Sp<skia::SkPicture> recorded(Tree &tree, std::optional<skia::SkRect> cut) {
  static scene::detail::PlainPaint plain;
  skia::SkPictureRecorder recorder;
  skia::SkCanvas *canvas = recorder.beginRecording(skia::SkRect::MakeWH(kWidth, kHeight));
  canvas->save();
  if (cut)
    canvas->clipRect(*cut);
  canvas->clear(skia::SkColor{0xff000000u});
  tree.draw(plain, canvas);
  canvas->restore();
  return recorder.finishRecordingAsPicture();
}

struct Shown {
  std::size_t differing = 0;
  std::size_t face = 0, faceWhole = 0;     // pixels of the face: on screen, and drawn whole
  std::size_t newest = 0, newestWhole = 0; // pixels of the newest message's colour
  std::string tree;
};
Shown arrive(int count, int more, int gap, bool arriving, std::optional<float> pointerY = std::nullopt, double step = 16.0) {
  FaceWindow window(MakeFaceRow{arriving});
  window.apply({.fill = true});
  scene::Scene tree(c::column(c::vbox(0.0f, {.fill = true}), bind::Bound<FeedTold, FaceWindow>(std::move(window))));
  FeedModel m{FeedRoot{.told = {FeedTold{.of = 1}}, .feed = {Feed{.count = count}}}};
  bind::Binding<FeedModel> binding;
  Raster kept(static_cast<int>(kWidth), static_cast<int>(kHeight));
  double at = 0.0;
  float wiggle = 0.0f;
  const auto frame = [&] {
    if (std::exchange(scene::work::subtreeMade(), false))
      binding.invalidate();
    binding.refresh(tree.root(), m);
    // The pointer resting there, moved a little now and then -- a hand on
    // the mouse.
    if (pointerY) {
      wiggle = wiggle > 0.5f ? 0.0f : 1.0f;
      (void)tree.dispatchPointer(scene::pointer::move{150.0f + wiggle, *pointerY});
    }
    tree.update(at);
    tree.layoutIfNeeded(skia::SkRect::MakeWH(kWidth, kHeight));
    const scene::FrameResult done = tree.finishFrame();
    std::vector<skia::SkRect> rects = done.fDamageRects;
    if (rects.empty() && !done.fDamage.isEmpty())
      rects.push_back(done.fDamage);
    for (const skia::SkRect &rect : rects)
      if (const auto picture = recorded(tree, rect))
        kept.play(*picture);
    at += step;
  };
  for (int i = 0; i < 40; ++i)
    frame();
  for (int k = 1; k <= more; ++k) {
    (void)m.apply(model::edit(model::placeOf<Feed, FeedRoot>(), model::setTo(Feed{.count = count + k})));
    for (int i = 0; i < gap; ++i)
      frame();
  }
  for (int i = 0; i < 60; ++i)
    frame();
  Raster whole(static_cast<int>(kWidth), static_cast<int>(kHeight));
  if (const auto picture = recorded(tree, std::nullopt))
    whole.play(*picture);
  Shown out;
  const skia::SkColor newest = colour_of(count + more - 1);
  for (std::size_t i = 0; i < kept.px.size(); ++i) {
    out.differing += kept.px[i] != whole.px[i];
    out.face += kept.px[i] == kFace;
    out.faceWhole += whole.px[i] == kFace;
    out.newest += kept.px[i] == newest;
    out.newestWhole += whole.px[i] == newest;
  }
  out.tree = scene::laidOutText(tree.root());
  return out;
}
void expect_shown(const Shown &shown, std::string_view what) {
  EXPECT_GT(shown.newestWhole, 0u) << what << ": the newest message not in the tree drawn whole\n" << shown.tree;
  EXPECT_GT(shown.faceWhole, 0u) << what << ": the face not in the tree drawn whole\n" << shown.tree;
  EXPECT_GT(shown.newest, 0u) << what << ": the newest message not on screen\n" << shown.tree;
  EXPECT_GT(shown.face, 0u) << what << ": the face not on screen\n" << shown.tree;
  EXPECT_EQ(shown.differing, 0u) << what << ": the screen is not the tree drawn whole\n" << shown.tree;
}
}  // namespace

TEST(ArrivingFaces, OneComesFromTheSameSender) { expect_shown(arrive(3, 1, 30, true), "one"); }
TEST(ArrivingFaces, OneComesNotMoving) { expect_shown(arrive(3, 1, 30, false), "not moving"); }
TEST(ArrivingFaces, TwoComeCloseTogether) { expect_shown(arrive(3, 2, 2, true), "two"); }
TEST(ArrivingFaces, OneComesUnderAFullList) { expect_shown(arrive(12, 1, 30, true), "full"); }

TEST(ArrivingFaces, OneComesUnderThePointer) {
  for (const float y : {130.0f, 150.0f, 170.0f, 380.0f})
    expect_shown(arrive(3, 1, 30, true, y), std::format("pointer at {}", y));
}
TEST(ArrivingFaces, OneComesUnderThePointerUnderAFullList) {
  for (const float y : {360.0f, 380.0f, 395.0f})
    expect_shown(arrive(12, 1, 30, true, y), std::format("pointer at {}", y));
}

// History paged in above, as a chat scrolled up asks for it: the wheel
// turned up again and again, each time the window asks for what is older a
// page of forty come in above a few frames later. No frame takes long --
// none for good.
namespace {
struct Older {
  int asked = 0;
  void take(const c::ListEdge<Tag> &edge) { asked += edge.older ? 1 : 0; }
  void take(const c::ListAimed<std::string, Tag> &) {}
  void take(const c::ListSeen<std::string, Tag> &) {}
};
std::uint64_t &culled() {
  static std::uint64_t kept = 0;
  return kept;
}
double paged_up(int pages, int late) {
  // A frame stuck for good: said, and the test ended.
  std::atomic<bool> done{false};
  std::jthread watch([&](std::stop_token stop) {
    for (int i = 0; i < 300 && !stop.stop_requested() && !done; ++i)
      std::this_thread::sleep_for(std::chrono::milliseconds(100));
    if (!done && !stop.stop_requested()) {
      std::println(std::cerr, "paged up: a frame never ended (30 s)");
      std::_Exit(3);
    }
  });
  FaceWindow window(MakeFaceRow{true});
  window.apply({.fill = true});
  scene::Scene tree(c::column(c::vbox(0.0f, {.fill = true}), bind::Bound<FeedTold, FaceWindow>(std::move(window))));
  FeedModel m{FeedRoot{.told = {FeedTold{.of = 1}}, .feed = {Feed{.count = 40, .first = 0}}}};
  bind::Binding<FeedModel> binding;
  Older heard;
  double at = 0.0, longest = 0.0;
  int due = -1, frames = 0, paged = 0;
  const auto frame = [&] {
    const auto began = std::chrono::steady_clock::now();
    if (std::exchange(scene::work::subtreeMade(), false))
      binding.invalidate();
    binding.refresh(tree.root(), m);
    tree.update(at);
    tree.layoutIfNeeded(skia::SkRect::MakeWH(kWidth, kHeight));
    for (const auto &way : std::exchange(scene::hostWork().pressed, {}))
      (void)bind::press(tree.root(), m, way, &heard);
    (void)tree.finishFrame();
    longest = std::max(longest, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count());
    at += 16.0;
    ++frames;
  };
  for (int i = 0; i < 40; ++i)
    frame();
  int seen = heard.asked;
  while (paged < pages && frames < 4000) {
    (void)tree.dispatchPointer(scene::pointer::scroll{150.0f, 200.0f, 0.0f, 120.0f});
    frame();
    if (heard.asked != seen && due < 0)
      due = frames + late;
    seen = heard.asked;
    if (due >= 0 && frames >= due) {
      const Feed now = m.root().feed.fValue;
      (void)m.apply(model::edit(model::placeOf<Feed, FeedRoot>(), model::setTo(Feed{.count = now.count + 40, .first = now.first - 40})));
      due = -1;
      ++paged;
    }
  }
  for (int i = 0; i < 60; ++i)
    frame();
  done = true;
  EXPECT_EQ(paged, pages) << "pages asked for and come";
  // A small repaint in the middle of the view: what is drawn for it.
  (void)std::exchange(scene::drawnCount(), 0);
  (void)recorded(tree, skia::SkRect::MakeXYWH(150.0f, 200.0f, 13.0f, 16.0f));
  culled() = scene::drawnCount();
  return longest;
}
}  // namespace

TEST(ArrivingFaces, HistoryPagedInAboveAsTheChatIsScrolledUp) {
  for (const int late : {0, 3, 20}) {
    const double longest = paged_up(6, late);
    EXPECT_LT(longest, 500.0) << "a frame took " << longest << " ms, pages " << late << " frames late";
  }
}

// A slow board: a frame every 100, 250, 400 ms -- each longer than a row
// takes to come in.
TEST(ArrivingFaces, OneComesOnASlowBoard) {
  for (const double step : {100.0, 250.0, 400.0}) {
    expect_shown(arrive(3, 1, 10, true, std::nullopt, step), std::format("one, {} ms a frame", step));
    expect_shown(arrive(12, 1, 10, true, std::nullopt, step), std::format("full, {} ms a frame", step));
    expect_shown(arrive(3, 2, 1, true, std::nullopt, step), std::format("two, {} ms a frame", step));
  }
}

// A bubble arranged by rules of its own (mux's bubble_rules): settled at the
// frames it asks for once it is laid out, until its time is placed. A row
// come in the middle of a quiet chat -- nothing else ticking -- settles all
// the same.
namespace {
int &settled() {
  static int kept = 0;
  return kept;
}
struct TimeRules {
  struct State {
    bool placed = false;
    friend bool operator==(const State &, const State &) = default;
  };
  static void prepare(auto &, State &) {}
  static void arrange(auto &, State &) {}
  static bool settling(const auto &body, const State &state) { return !state.placed && !body.fState.fBounds.isEmpty(); }
  static void settle(auto &body, State &state) {
    if (state.placed || body.fState.fBounds.isEmpty())
      return;
    state.placed = true;
    ++settled();
    body.fState.apply({.minWidth = 220.0f});
    body.invalidateLayout();
  }
};
struct MakeArrangedRow {
  compose::Held operator()(const FaceItem &one) const {
    const int view = std::get<1>(one);
    return compose::Held(c::build(c::appearing(true, c::arranged<TimeRules>(TimeRules::State{},
        c::column(c::vbox(0.0f) | c::fill_x | c::content_y, compose::Held(Bubble(colour_of(view % 1000))))))));
  }
};
using ArrangedWindow = c::WindowFrom<RunSrc, FeedModel, std::string, int, compose::Held, MakeArrangedRow, c::NoLocate, Tag>;
int arranged_settles(int count, int more, double step) {
  settled() = 0;
  ArrangedWindow window(MakeArrangedRow{});
  window.apply({.fill = true});
  scene::Scene tree(c::column(c::vbox(0.0f, {.fill = true}), bind::Bound<FeedTold, ArrangedWindow>(std::move(window))));
  FeedModel m{FeedRoot{.told = {FeedTold{.of = 1}}, .feed = {Feed{.count = count}}}};
  bind::Binding<FeedModel> binding;
  double at = 0.0;
  bool asked = true;
  const auto frame = [&] {
    if (std::exchange(scene::work::subtreeMade(), false))
      binding.invalidate();
    binding.refresh(tree.root(), m);
    tree.update(at);
    tree.layoutIfNeeded(skia::SkRect::MakeWH(kWidth, kHeight));
    asked = tree.finishFrame().fWantsAnotherFrame;
    at += step;
  };
  for (int i = 0; i < 40; ++i)
    frame();
  const int before = settled();
  for (int k = 1; k <= more; ++k) {
    (void)m.apply(model::edit(model::placeOf<Feed, FeedRoot>(), model::setTo(Feed{.count = count + k})));
    // As a host does: frames only while one is asked for, and one for the
    // change that came.
    frame();
    for (int i = 0; i < 60 && asked; ++i)
      frame();
  }
  return settled() - before;
}
}  // namespace

TEST(ArrivingFaces, AnArrangedRowComeSettles) {
  for (const double step : {16.0, 250.0}) {
    // Each come, and the one before it made again (no longer the last of
    // the run): two settled for each.
    EXPECT_EQ(arranged_settles(3, 1, step), 2) << step << " ms a frame";
    EXPECT_EQ(arranged_settles(3, 3, step), 6) << step << " ms a frame";
  }
}

// A batch of messages come at once on a board that draws a frame in 3.5 s:
// each row comes in moving -- faded in over 220 ms, less than one frame. The
// alpha each row was last repainted at, frame by frame: every row in the
// end drawn whole, not left on the screen as it was drawn at its first step.
namespace {
struct Faded {
  std::vector<float> drawn;  // the alpha each coming-in row was last repainted at
  std::vector<float> now;    // and its alpha now
  int asking = 0;            // of the last ten frames, how many asked for another
};
Faded batch_faded(int count, int more, double step, float scrollUp = 0.0f) {
  FaceWindow window(MakeFaceRow{true});
  window.apply({.fill = true});
  scene::Scene tree(c::column(c::vbox(0.0f, {.fill = true}), bind::Bound<FeedTold, FaceWindow>(std::move(window))));
  FeedModel m{FeedRoot{.told = {FeedTold{.of = 1}}, .feed = {Feed{.count = count}}}};
  bind::Binding<FeedModel> binding;
  double at = 0.0;
  std::vector<float> drawn;
  std::vector<bool> lastAsked;
  Older heardHere;
  const auto frame = [&] {
    if (std::exchange(scene::work::subtreeMade(), false))
      binding.invalidate();
    binding.refresh(tree.root(), m);
    tree.update(at);
    tree.layoutIfNeeded(skia::SkRect::MakeWH(kWidth, kHeight));
    // What the list says (what it saw, an edge reached), taken as a host does.
    for (const auto &way : std::exchange(scene::hostWork().pressed, {}))
      (void)bind::press(tree.root(), m, way, &heardHere);
    const scene::FrameResult done = tree.finishFrame();
    lastAsked.push_back(done.fWantsAnotherFrame);
    std::vector<skia::SkRect> rects = done.fDamageRects;
    if (rects.empty() && !done.fDamage.isEmpty())
      rects.push_back(done.fDamage);
    std::size_t i = 0;
    for (const scene::LaidOutNode &one : scene::laidOutTree(tree.root())) {
      if (one.kind.name.find("Appearing") == std::string_view::npos)
        continue;
      if (drawn.size() <= i)
        drawn.push_back(-1.0f);
      // In the list's contents: on the screen, moved up by how far it is scrolled.
      auto *list = scene::findNode<bind::Bound<FeedTold, FaceWindow>>(tree.root());
      const float offset = list ? list->current() : 0.0f;
      const float x = one.bounds.centerX(), y = one.bounds.centerY() - offset;
      const bool onScreen = y >= 0.0f && y <= kHeight;
      if (!onScreen)
        drawn[i] = 1.0f;  // not on the screen: nothing of it seen
      else if (one.visible && std::ranges::any_of(rects, [&](const skia::SkRect &r) { return r.contains(x, y); }))
        drawn[i] = one.alpha;
      ++i;
    }
    at += step;
  };
  for (int i = 0; i < 10; ++i)
    frame();
  (void)m.apply(model::edit(model::placeOf<Feed, FeedRoot>(), model::setTo(Feed{.count = count + more})));
  for (const double until = at + std::max(8.0 * step, 1000.0); at < until;)
    frame();
  for (int i = 0; i < 10; ++i)
    frame();
  // Scrolled up to what came: the rows it passes drawn as they come into view.
  if (scrollUp > 0.0f) {
    std::ranges::fill(drawn, 1.0f);  // what was before, said; what comes into view now, found
    auto *list = scene::findNode<bind::Bound<FeedTold, FaceWindow>>(tree.root());
    list->setCurrent(std::max(0.0f, list->current() - scrollUp));
    for (int i = 0; i < 10; ++i)
      frame();
  }
  Faded out{drawn, {}, static_cast<int>(std::ranges::count(lastAsked | std::views::drop(lastAsked.size() - 10), true))};
  for (const scene::LaidOutNode &one : scene::laidOutTree(tree.root()))
    if (one.kind.name.find("Appearing") != std::string_view::npos)
      out.now.push_back(one.alpha);
  return out;
}
}  // namespace

TEST(ArrivingFaces, ABatchComeOnAVerySlowBoardIsRepaintedWhole) {
  for (const double step : {16.0, 400.0, 3500.0}) {
    const Faded faded = batch_faded(2, 6, step);
    for (std::size_t i = 0; i < faded.drawn.size(); ++i) {
      EXPECT_FLOAT_EQ(faded.now[i], 1.0f) << "row " << i << ", " << step << " ms a frame";
      EXPECT_FLOAT_EQ(faded.drawn[i], 1.0f) << "row " << i << " last repainted at alpha " << faded.drawn[i] << ", " << step << " ms a frame";
    }
  }
}

// Hundreds come at once -- a sync after a gap, its window of messages all
// newer than the newest shown: a window of rows coming in, most of them
// past the view.
TEST(ArrivingFaces, HundredsComeAtOnceOnAVerySlowBoard) {
  for (const double step : {16.0, 3500.0}) {
    const Faded faded = batch_faded(40, 300, step);
    int wrong = 0;
    for (std::size_t i = 0; i < faded.drawn.size(); ++i)
      if (faded.drawn[i] != 1.0f) {
        if (++wrong <= 5)
          ADD_FAILURE() << "row " << i << " last repainted at alpha " << faded.drawn[i] << " (now " << faded.now[i] << "), " << step << " ms a frame";
      }
    EXPECT_EQ(wrong, 0) << step << " ms a frame, of " << faded.drawn.size();
    EXPECT_EQ(faded.asking, 0) << "frames still asked for when all has come in, " << step << " ms a frame";
  }
}

// Scrolled up to them after they came: each drawn whole.
TEST(ArrivingFaces, HundredsComeThenScrolledUpToAreDrawnWhole) {
  for (const double step : {16.0, 3500.0})
    for (const float up : {600.0f, 3000.0f}) {
      const Faded faded = batch_faded(40, 300, step, up);
      int wrong = 0;
      for (std::size_t i = 0; i < faded.drawn.size(); ++i)
        if (faded.drawn[i] != 1.0f && ++wrong <= 5)
          ADD_FAILURE() << "row " << i << " drawn at alpha " << faded.drawn[i] << " (now " << faded.now[i] << "), " << step << " ms a frame, scrolled up " << up;
      EXPECT_EQ(wrong, 0) << step << " ms a frame, scrolled up " << up;
    }
}

// After pages of history came in above, a 13x16 repaint draws what is there
// -- a row or two and what holds them -- not every row of the list.
TEST(ArrivingFaces, ASmallRepaintAfterHistoryDrawsLittle) {
  (void)paged_up(6, 3);
  EXPECT_LT(culled(), 40u) << "nodes drawn for a 13x16 repaint";
}

// Motion turned off (a slow board's setting): a row that comes in is shown
// at once, whole -- not made at alpha 0 by a fade that, not moving at all,
// is done before it starts and never ticked.
TEST(ArrivingFaces, ARowComeWithMotionOffIsShownWhole) {
  for (const skiff::paint::Motion level : {skiff::paint::Motion{skiff::paint::motion::none{}}, skiff::paint::Motion{skiff::paint::motion::reduced{}},
                                          skiff::paint::Motion{skiff::paint::motion::full{}}}) {
    skiff::paint::motionLevel() = level;
    const Faded faded = batch_faded(2, 3, 250.0);
    for (std::size_t i = 0; i < faded.now.size(); ++i) {
      EXPECT_FLOAT_EQ(faded.now[i], 1.0f) << "row " << i << ", motion " << level.index();
      EXPECT_FLOAT_EQ(faded.drawn[i], 1.0f) << "row " << i << " drawn at alpha " << faded.drawn[i] << ", motion " << level.index();
    }
  }
  skiff::paint::motionLevel() = skiff::paint::motion::full{};
}
