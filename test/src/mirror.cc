// skiff.mirror: a scene's tree written into the in-memory document -- its
// stacks as flex boxes, its texts as their words -- and a press on an element
// pressed on the node it is, the model and the document moving with it.
import std;
import splice;
import gtest;
import skiff.scene;
import skiff.model;
import skiff.bind;
import skiff.compose;
import skiff.nodes;
import skiff.web;
import skiff.mirror;
import skia;

#include "gtest/gtest-macros.h"

namespace {
using namespace skiff;
namespace c = skiff::compose;
namespace dom = skiff::web::dom;

struct Count {
  int n = 0;
};
struct Pressed {};
struct CountText : nodes::Text {
  CountText() : nodes::Text("0", 13.0f, 0xff000000u) {}
  void read(const Count &now) { setText(std::to_string(now.n)); }
};
inline auto page() {
  return ::skiff::compose::build(c::state<Count>(c::handlers(c::handle<Pressed>([] {
                           return model::over<Count>([](Count now) {
                             ++now.n;
                             return now;
                           });
                         })),
                         c::column(c::vbox(8.0f, {.fill = true, .padding = scene::Margin::all(4.0f), .background = 0xffeeeeeeu}),
                                   c::bound<Count>(CountText()),
                                   c::row(c::hbox(4.0f, {.autoSize = scene::axes::kBoth}),
                                          c::onClick(Pressed{}, nodes::Text("+", 13.0f, 0xff0000ffu))))));
}

// The "+" as the tree has it: the first node of its type.
using Plus = c::OnClick<Pressed, c::part_t<nodes::Text>>;
template <class N> scene::State *plusOf(N &root) {
  scene::State *found = nullptr;
  scene::forEachNode<Plus>(root, [&](Plus &one) {
    if (found == nullptr) found = &one.fState;
  });
  return found;
}

TEST(Mirror, AStackIsAFlexBoxAndATextItsWords) {
  dom::reset();
  using Tree = decltype(page());
  bind::ModelOf<Tree> m;
  scene::Scene tree(page());
  bind::Binding<bind::ModelOf<Tree>> binding;
  binding.refresh(tree.root(), m);
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::string html = dom::dump(dom::root());
  EXPECT_TRUE(html.contains("display:flex;")) << html;
  EXPECT_TRUE(html.contains("flex-direction:column;")) << html;
  EXPECT_TRUE(html.contains("flex-direction:row;")) << html;
  EXPECT_TRUE(html.contains("gap:8px 8px;")) << html;
  EXPECT_TRUE(html.contains("padding:4px 4px 4px 4px;")) << html;
  EXPECT_TRUE(html.contains("background-color:rgba(238,238,238,1);")) << html;
  EXPECT_TRUE(html.contains(">0<")) << html;
  EXPECT_TRUE(html.contains(">+<")) << html;
}

TEST(Mirror, APressOnAnElementPressesItsNode) {
  dom::reset();
  using Tree = decltype(page());
  bind::ModelOf<Tree> m;
  scene::Scene tree(page());
  bind::Binding<bind::ModelOf<Tree>> binding;
  binding.refresh(tree.root(), m);
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::size_t made = shown.size();
  // The "+": the node that takes a press, under the column.
  scene::State *plus = plusOf(tree.root());
  ASSERT_NE(plus, nullptr);
  const dom::Handle element = shown.elementOf(*plus);
  ASSERT_NE(element, dom::kNone);
  EXPECT_TRUE(dom::dump(element).contains(">+<")) << dom::dump(element);
  EXPECT_TRUE(shown.press(tree.root(), m, element));
  EXPECT_EQ(m.look<Count>()->n, 1);
  binding.refresh(tree.root(), m);
  shown.sync(tree.root());
  EXPECT_TRUE(dom::dump(dom::root()).contains(">1<")) << dom::dump(dom::root());
  // The same elements, written to: none made again.
  EXPECT_EQ(shown.size(), made);
  EXPECT_EQ(shown.elementOf(*plus), element);
}

TEST(Mirror, AClickOnAnElementIsTheScenesClickOnItsNode) {
  dom::reset();
  using Tree = decltype(page());
  bind::ModelOf<Tree> m;
  scene::Scene tree(page());
  bind::Binding<bind::ModelOf<Tree>> binding;
  binding.refresh(tree.root(), m);
  mirror::Mirror shown;
  shown.sync(tree.root());
  scene::State *plus = plusOf(tree.root());
  ASSERT_NE(plus, nullptr);
  // Never laid out by skiff: no bounds, and clicked all the same.
  EXPECT_TRUE(shown.click(tree, shown.elementOf(*plus)));
  // The presses it made and what they answered, given as a host gives them
  // after an event (mux's after_event): each path pressed in the model,
  // then what was answered along the way.
  bool pressed = false;
  for (const auto &way : std::exchange(scene::hostWork().pressed, {}))
    pressed = bind::press(tree.root(), m, way) || pressed;
  for (const auto &one : std::exchange(scene::hostWork().answers, {}))
    pressed = bind::answer(tree.root(), m, one) || pressed;
  EXPECT_TRUE(pressed);
  EXPECT_EQ(m.look<Count>()->n, 1);
  scene::hostWork().laidOutElsewhere = false;
}

// A widget painting itself as Button does: a rounded plate, its edge, its
// label centred.
struct Plate : scene::Node {
  Plate() { fState.apply({.width = 120.0f, .height = 32.0f}); }
  template <class P> void drawSelf(P &p, float alpha) {
    p.fillRounded(fState.fBounds, 6.0f, 0xff3366ccu, alpha);
    p.strokeRounded(fState.fBounds, 6.0f, 0xff112233u, 2.0f, alpha);
    p.textCentredIn(fState.fBounds, "Send", 13.0f, 0xffffffffu, alpha, true);
  }
};
// And one painting a path: SVG.
struct Mark : scene::Node {
  Mark() { fState.apply({.width = 16.0f, .height = 16.0f}); }
  template <class P> void drawSelf(P &p, float alpha) {
    typename P::Path path;
    path.moveTo(0.0f, 0.0f).lineTo(16.0f, 8.0f).lineTo(0.0f, 16.0f).close();
    p.fill(path, 0xff000000u, alpha);
  }
};

TEST(Mirror, AWidgetPaintingItselfIsWrittenAsElements) {
  // As its scene's root: seen by its type in every build (a column's parts
  // are seen through the walks' table outside a release build, and are
  // painted by skiff there).
  dom::reset();
  scene::Scene tree(Plate{});
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 300.0f));
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::string html = dom::dump(dom::root());
  // The plate and its edge: elements of its own, rounded; its label, text.
  EXPECT_TRUE(html.contains("background-color:rgba(51,102,204,1);border-radius:6px;")) << html;
  EXPECT_TRUE(html.contains("border:2px solid rgba(17,34,51,1);")) << html;
  EXPECT_TRUE(html.contains(">Send<")) << html;
  EXPECT_EQ(shown.recorded(), 1u);
}

TEST(Mirror, APathIsSvg) {
  dom::reset();
  scene::Scene tree(Mark{});
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 300.0f));
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::string html = dom::dump(dom::root());
  EXPECT_TRUE(html.contains("<svg")) << html;
  EXPECT_TRUE(html.contains("d=\"M0 0 L16 8 L0 16 Z\"")) << html;
  EXPECT_TRUE(html.contains("fill=\"rgba(0,0,0,1)\"")) << html;
  EXPECT_EQ(shown.recorded(), 1u);
  EXPECT_TRUE(shown.takeNotNative().empty());
  const auto owner = shown.elementOf(tree.root().fState);
  const auto svg = dom::child(owner, 0);
  EXPECT_EQ(shown.ownerOf(svg), owner);
  EXPECT_EQ(shown.ownerOf(dom::child(svg, 0)), owner);
}

// In a column -- seen through the walks' table outside a release build --
// what a node paints is written all the same: a plate, and a path as SVG.
TEST(Mirror, WhatAnErasedNodePaintsIsWrittenToo) {
  dom::reset();
  scene::Scene tree(c::column(c::vbox(4.0f, {.fill = true}), Plate{}, Mark{}));
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 300.0f));
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::string html = dom::dump(dom::root());
  EXPECT_TRUE(html.contains("background-color:rgba(51,102,204,1);border-radius:6px;")) << html;
  EXPECT_TRUE(html.contains(">Send<")) << html;
  EXPECT_TRUE(html.contains("<svg")) << html;
  EXPECT_TRUE(html.contains("d=\"M0 0 L16 8 L0 16 Z\"")) << html;
  EXPECT_EQ(shown.recorded(), 2u);
  EXPECT_TRUE(shown.takeNotNative().empty());
}

// Laid out by skiff first, as the page does every frame: a flow's parts
// carry the places it gave them, which the flex box gives them already.
TEST(Mirror, APartInAFlowIsNotMovedAgain) {
  dom::reset();
  scene::Scene tree(c::column(c::vbox(4.0f, {.fill = true}), Plate{}, Plate{}));
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 300.0f));
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::string html = dom::dump(dom::root());
  EXPECT_FALSE(html.contains("translate(0px,36px)")) << html;
}

TEST(Mirror, AScrollViewportStaysScrollableAndMovesItsContentsOnce) {
  dom::reset();
  scene::Scene tree(nodes::ScrollContainer(::skiff::compose::build(
      c::column(c::vbox(4.0f, {.fillX = true, .autoSize = scene::axes::kY}), Plate{}, Plate{}, Plate{}, Plate{}))));
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 60.0f));
  tree.root().setCurrent(30.0f);
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 60.0f));
  ASSERT_GT(tree.root().current(), 0.0f);
  mirror::Mirror shown;
  shown.sync(tree.root());
  const dom::Handle viewport = shown.elementOf(tree.root().fState);
  const std::string html = dom::dump(viewport);
  const std::string viewportTag = html.substr(0, html.find('>'));
  EXPECT_TRUE(viewportTag.contains("overflow-y:auto;")) << html;
  EXPECT_FALSE(viewportTag.contains("overflow:hidden;")) << html;
  EXPECT_TRUE(html.contains("flex:0 0 auto;")) << html;
  EXPECT_FALSE(html.contains("translate(0px,-30px)")) << html;
  // A user scroll is read back into the scene, whose next layout shifts
  // its contents. Mirroring that layout must still leave movement to CSS.
  shown.readScrolled(tree.root(), [&](dom::Handle element) { return element == viewport ? 45.0f : 0.0f; });
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 60.0f));
  EXPECT_FLOAT_EQ(tree.root().current(), 45.0f);
  shown.sync(tree.root());
  EXPECT_FALSE(dom::dump(viewport).contains("translate(0px,-45px)"));
}

TEST(Mirror, AScrollInsideHeldContentIsReadBackToo) {
  dom::reset();
  auto scroll = ::skiff::compose::build(c::styled({.fillX = true, .height = 60.0f}, nodes::ScrollContainer(::skiff::compose::build(
      c::column(c::vbox(4.0f, {.fillX = true, .autoSize = scene::axes::kY}), Plate{}, Plate{}, Plate{}, Plate{})))));
  using Scroll = decltype(scroll);
  scene::Scene tree(c::column(c::vbox(0.0f, {.fill = true}), std::move(scroll), Plate{}));
  Scroll *view = nullptr;
  scene::forEachNode<Scroll>(tree.root(), [&](Scroll &node) { view = &node; });
  ASSERT_NE(view, nullptr);
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 100.0f));
  view->setCurrent(30.0f);
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 100.0f));
  mirror::Mirror shown;
  shown.sync(tree.root());
  const dom::Handle viewport = shown.elementOf(view->fState);
  ASSERT_NE(viewport, dom::kNone);
  EXPECT_TRUE(dom::dump(viewport).contains("data-skiff-scroll=\"30\""));
  shown.readScrolled(tree.root(), [&](dom::Handle element) { return element == viewport ? 45.0f : 0.0f; });
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 100.0f));
  EXPECT_FLOAT_EQ(view->current(), 45.0f);
}

// The engine measures what a view holds itself: its end is not where skiff
// has it. At the end in the one, at the end in the other; what comes out
// taller in the engine followed to its end; and moved by the reader, as far
// from the end.
TEST(Mirror, AViewsEndIsTheEnginesEnd) {
  dom::reset();
  scene::Scene tree(nodes::ScrollContainer(::skiff::compose::build(
      c::column(c::vbox(4.0f, {.fillX = true, .autoSize = scene::axes::kY}), Plate{}, Plate{}, Plate{}, Plate{}))));
  const auto lay = [&] { (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 40.0f)); };
  lay();
  const float end = tree.root().extent();
  ASSERT_GT(end, 40.0f);
  mirror::Mirror shown;
  // The engine: 30 longer than skiff has it, and where it is scrolled.
  float extent = end + 30.0f, at = 0.0f;
  dom::Handle viewport = dom::kNone;
  const auto frame = [&] {
    shown.readScrolled(tree.root(), [&](dom::Handle one) { return one == viewport ? std::pair(at, extent) : std::pair(0.0f, 0.0f); });
    lay();
    shown.sync(tree.root());
    viewport = shown.elementOf(tree.root().fState);
  };
  const auto said = [&](std::string_view what) { return dom::dump(viewport).contains(std::format("data-skiff-scroll=\"{}\"", what)); };
  frame();
  // Skiff at its end: the engine told so, not skiff's offset.
  tree.root().setCurrent(end);
  frame();
  EXPECT_TRUE(said("end")) << dom::dump(viewport).substr(0, 200);
  at = extent;
  frame();
  EXPECT_FLOAT_EQ(tree.root().current(), end);
  // Taller in the engine alone: followed, and still skiff's end.
  dom::scrollTo(viewport, 0.0f);
  extent += 50.0f;
  frame();
  EXPECT_TRUE(said("end"));
  EXPECT_FLOAT_EQ(tree.root().current(), end);
  at = extent;
  frame();
  // The reader up a little: as far from the end, and not pulled back.
  dom::scrollTo(viewport, 7.0f);
  at = extent - 20.0f;
  frame();
  EXPECT_FLOAT_EQ(tree.root().current(), end - 20.0f);
  frame();
  EXPECT_TRUE(said("7")) << "the engine is not moved for what the reader did";
  // And down again.
  at = extent;
  frame();
  EXPECT_FLOAT_EQ(tree.root().current(), end);
}

// A box round a view that scrolls, which says the view's offset as its own (a
// list's place remembered): it is no view of the engine's. Its element a
// pixel longer than it is tall, it was read as one at its end, and the list
// was sent to its own at each frame.
struct Around : scene::Node {
  nodes::ScrollContainer<Plate> fView{Plate{}};
  template <class F> void forEachChild(F &&f) { f(fView); }
  float current() const { return fView.current(); }
  float extent() const { return fView.extent(); }
  void setCurrent(float to) { fView.setCurrent(to); }
};
TEST(Mirror, WhatIsRoundAViewIsNotScrolled) {
  dom::reset();
  scene::Scene tree(Around{});
  tree.root().fView.apply({.width = 120.0f, .height = 20.0f});
  const auto lay = [&] { (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(120.0f, 20.0f)); };
  lay();
  ASSERT_GT(tree.root().extent(), 5.0f);
  mirror::Mirror shown;
  shown.sync(tree.root());
  const dom::Handle around = shown.elementOf(tree.root().fState), view = shown.elementOf(tree.root().fView.fState);
  ASSERT_NE(around, view);
  // The reader scrolls the view a little; the box's own element is a pixel off.
  for (int i = 0; i < 3; ++i) {
    shown.readScrolled(tree.root(), [&](dom::Handle one) {
      return one == view ? std::pair(4.0f, tree.root().extent()) : one == around ? std::pair(0.0f, 1.0f) : std::pair(0.0f, 0.0f);
    });
    lay();
    shown.sync(tree.root());
    EXPECT_FLOAT_EQ(tree.root().current(), 4.0f);
  }
}

// A page that grows, and has a part at times: a box above, as tall as the
// count says, a line of words shown at odd counts, a button in a row in a row.
struct CountIsOdd {
  bool operator()(const Count &now) const { return now.n % 2 == 1; }
};
inline auto growing() {
  const auto still = [] { return c::column(c::vbox(0.0f), nodes::Text("still", 13.0f, 0xff000000u), nodes::Text("as it was", 13.0f, 0xff000000u)); };
  return ::skiff::compose::build(c::state<Count>(
      c::handlers(c::handle<Pressed>([] { return model::over<Count>([](Count now) { ++now.n; return now; }); })),
      c::column(c::vbox(0.0f, {.fill = true}), c::bound<Count>(CountText()),
                c::spec_for<Count>([](const Count &now) -> scene::Spec { return {.height = 10.0f + 30.0f * static_cast<float>(now.n)}; },
                                   nodes::Box<>(0xff00ff00u)),
                c::shown_for<Count>(CountIsOdd{}, nodes::Text("odd", 13.0f, 0xff000000u)),
                c::row(c::hbox(4.0f, {.autoSize = scene::axes::kBoth}),
                       c::row(c::hbox(4.0f, {.autoSize = scene::axes::kBoth}), c::onClick(Pressed{}, nodes::Text("+", 13.0f, 0xff0000ffu)))),
                still(), still(), still(), still())));
}
// Between frames that are finished, only what changed is written again: a
// page at rest, its root alone. And what comes of it is what writing it all
// comes to.
TEST(Mirror, OnlyWhatChangedIsWrittenAgain) {
  dom::reset();
  using Tree = decltype(growing());
  bind::ModelOf<Tree> m;
  scene::Scene tree(growing());
  bind::Binding<bind::ModelOf<Tree>> binding;
  mirror::Mirror shown;
  double now = 0.0;
  const auto frame = [&] {
    binding.refresh(tree.root(), m);
    tree.update(now += 16.0);
    (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 600.0f));
    shown.sync(tree.root());
    (void)tree.finishFrame();
    return shown.written();
  };
  const std::size_t all = frame();
  ASSERT_GT(all, 15u);
  (void)frame();
  EXPECT_LE(frame(), 1u);
  scene::State *plus = plusOf(tree.root());
  ASSERT_NE(plus, nullptr);
  const dom::Handle element = shown.elementOf(*plus);
  const std::size_t held = shown.size();
  std::string html;
  for (const int n : {1, 2, 3}) {
    ASSERT_TRUE(shown.press(tree.root(), m, element));
    EXPECT_LT(frame(), all * 2 / 3) << "at " << n;
    html = dom::dump(dom::root());
    EXPECT_TRUE(html.contains(std::format(">{}<", n))) << html;
    // The button went down with what is over it, and is found there.
    const auto at = shown.toScene(element, 0.0f, 0.0f);
    ASSERT_TRUE(at);
    EXPECT_FLOAT_EQ(at->fX, plus->bounds().fLeft);
    EXPECT_FLOAT_EQ(at->fY, plus->bounds().fTop);
    // All of it written again says the same.
    tree.repaintAll();
    EXPECT_EQ(frame(), all);
    EXPECT_EQ(dom::dump(dom::root()), html) << "at " << n;
  }
  EXPECT_EQ(shown.size(), held);
  EXPECT_LE(frame(), 1u);
}
// Frames finished with nothing written between them -- a page hidden -- lose
// nothing: the next pass goes everywhere.
TEST(Mirror, WhatChangedUnseenIsWrittenOnceSeen) {
  dom::reset();
  using Tree = decltype(growing());
  bind::ModelOf<Tree> m;
  scene::Scene tree(growing());
  bind::Binding<bind::ModelOf<Tree>> binding;
  mirror::Mirror shown;
  const auto frame = [&](bool seen) {
    binding.refresh(tree.root(), m);
    tree.update(0.0);
    (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 600.0f));
    if (seen) shown.sync(tree.root());
    (void)tree.finishFrame();
  };
  frame(true);
  frame(true);
  ASSERT_TRUE(shown.press(tree.root(), m, shown.elementOf(*plusOf(tree.root()))));
  frame(false);
  frame(true);
  EXPECT_TRUE(dom::dump(dom::root()).contains(">1<")) << dom::dump(dom::root());
}
// A picture come for what looks it up as it is drawn: the program marks the
// scene's root alone, and a window is repainted whole. So is the page.
struct Late {
  static std::optional<scene::PillPicture> pill(std::string_view) { return std::nullopt; }
  static skia::Sp<skia::SkImage> &come() {
    static skia::Sp<skia::SkImage> one;
    return one;
  }
  static const skia::Sp<skia::SkImage> *picture(std::string_view) { return &come(); }
  static scene::Waiters &waiting() {
    static scene::Waiters all;
    return all;
  }
  static scene::Waiters *pictureWaiters(std::string_view) { return &waiting(); }
};
TEST(Mirror, APictureComeLaterIsShown) {
  dom::reset();
  Late::come() = nullptr;
  nodes::BasicText<Late> said("so \u2003 it is", 14.0f, 0xff000000u);
  said.setLinks({{.first = 3, .last = 6, .target = "mxc://example.org/cat", .picture = true}}, 0xff3366ccu);
  scene::Scene tree(::skiff::compose::build(c::column(c::vbox(0.0f, {.fill = true}), c::row(c::hbox(0.0f), std::move(said)))));
  mirror::Mirror shown;
  const auto frame = [&] {
    tree.update(0.0);
    (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 300.0f));
    shown.sync(tree.root());
    (void)tree.finishFrame();
    return dom::dump(dom::root());
  };
  (void)frame();
  std::string html = frame();
  EXPECT_FALSE(html.contains("<img")) << html;
  const std::array<std::uint8_t, 4> red{255, 0, 0, 255};
  Late::come() = skia::imageFromRGBA(1, 1, red.data());
  tree.state().markDamaged();
  html = frame();
  EXPECT_TRUE(html.contains("<img")) << html;
  (void)frame();
  EXPECT_LE(shown.written(), 2u);  // the root, and what it holds
  // Gone, and come again for those that waited for it alone: the text did,
  // never drawn, only shown.
  Late::come() = nullptr;
  tree.state().markDamaged();
  html = frame();
  EXPECT_FALSE(html.contains("<img")) << html;
  Late::come() = skia::imageFromRGBA(1, 1, red.data());
  Late::waiting().wake();
  html = frame();
  EXPECT_TRUE(html.contains("<img")) << html;
}
// A row gone from a list is gone from the page, and one put elsewhere in it
// keeps its element.
using Named = std::pair<std::string, std::string>;
inline constexpr auto make_named = [](const Named &one) {
  return ::skiff::compose::build(c::row(c::hbox(0.0f), nodes::Text(one.second, 13.0f, 0xff000000u)));
};
TEST(Mirror, ARowGoneIsTakenOut) {
  dom::reset();
  using Rows = nodes::MemoRows<std::string, std::string, std::invoke_result_t<decltype(make_named), const Named &>, std::remove_cv_t<decltype(make_named)>>;
  scene::Scene tree{Rows(make_named)};
  mirror::Mirror shown;
  const auto frame = [&](std::vector<std::string> names) {
    (void)tree.root().read(names | std::views::transform([](const std::string &one) { return Named(one, one); }) | std::ranges::to<std::vector>());
    tree.update(0.0);
    (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 600.0f));
    shown.sync(tree.root());
    (void)tree.finishFrame();
    return dom::dump(dom::root());
  };
  (void)frame({"ann", "bob", "cid"});
  const std::size_t three = shown.size();
  std::string html = frame({"cid", "ann"});
  EXPECT_FALSE(html.contains(">bob<")) << html;
  EXPECT_LT(html.find(">cid<"), html.find(">ann<")) << html;
  EXPECT_LT(shown.size(), three);
  html = frame({"cid", "bob", "ann"});
  EXPECT_LT(html.find(">cid<"), html.find(">bob<")) << html;
  EXPECT_LT(html.find(">bob<"), html.find(">ann<")) << html;
  EXPECT_EQ(shown.size(), three);
}

// A long list scrolled: what is written is the view and what of it moved,
// not each row it holds; so where a word in one row changes.
TEST(Mirror, AScrolledListIsNotWrittenWhole) {
  dom::reset();
  using Rows = nodes::MemoRows<std::string, std::string, std::invoke_result_t<decltype(make_named), const Named &>, std::remove_cv_t<decltype(make_named)>>;
  Rows rows(make_named);
  rows.apply({.fillX = true, .autoSize = scene::axes::kY});
  const auto named = [](std::string_view last) {
    return std::views::iota(0, 200) | std::views::transform([last](int at) { return Named(std::format("row {}", at), at == 199 ? std::string(last) : std::format("words {}", at)); }) |
           std::ranges::to<std::vector>();
  };
  (void)rows.read(named("the last"));
  nodes::ScrollContainer view(std::move(rows));
  view.apply({.fillX = true, .height = 300.0f});
  using View = decltype(view);
  scene::Scene tree(c::Box<View>(c::vbox(0.0f, {.fill = true}), std::move(view)));
  View &list = std::get<0>(tree.root().fParts);
  mirror::Mirror shown;
  double now = 0.0;
  const auto frame = [&] {
    tree.update(now += 16.0);
    (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 300.0f));
    shown.sync(tree.root());
    (void)tree.finishFrame();
    return shown.written();
  };
  const std::size_t all = frame();
  ASSERT_GT(all, 400u);
  (void)frame();
  list.setCurrent(500.0f);
  EXPECT_LT(frame(), 20u);
  list.setCurrent(560.0f);
  EXPECT_LT(frame(), 20u);
  (void)std::get<0>(list.fChildren).read(named("another last"));
  EXPECT_LT(frame(), 20u);
  EXPECT_TRUE(dom::dump(dom::root()).contains(">another last<"));
}

// Only the words told to be selectable are the browser's to select: a drag
// across any others scrolls what they are in.
TEST(Mirror, OnlySelectableWordsAreSelected) {
  dom::reset();
  nodes::Text said("a message", 14.0f, 0xff000000u);
  said.setSelectable(true);
  scene::Scene tree(::skiff::compose::build(c::column(c::vbox(0.0f), std::move(said), nodes::Text("a name", 14.0f, 0xff000000u))));
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 300.0f));
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::string html = dom::dump(dom::root());
  const std::size_t marked = html.find("data-skiff-select");
  ASSERT_NE(marked, std::string::npos) << html;
  EXPECT_EQ(html.find("data-skiff-select", marked + 1), std::string::npos) << html;
  EXPECT_LT(marked, html.find("a message")) << html;
  EXPECT_GT(html.find("a name"), html.find("a message")) << html;
  EXPECT_TRUE(skiff::web::pageCss().contains("body{-webkit-user-select:none;user-select:none}"));
}

// A line longer than its room is the browser's to scroll sideways, a
// finger's gestures being its own; skiff's shift is not written over it.
TEST(Mirror, ALongLineScrollsSideways) {
  dom::reset();
  c::SideScroll side(::skiff::compose::build(c::row(c::hbox(4.0f, {.autoSize = scene::axes::kBoth}), Plate{}, Plate{}, Plate{})));
  side.apply({.width = 100.0f, .height = 40.0f});
  scene::Scene tree(std::move(side));
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(100.0f, 40.0f));
  ASSERT_GT(tree.root().most(), 100.0f);
  tree.root().scroll_by(50.0f);
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::string html = dom::dump(dom::root());
  EXPECT_TRUE(html.contains("overflow-x:auto;")) << html;
  EXPECT_FALSE(html.contains("translate(-50px")) << html;
}

// And skiff is told how far the browser has it: a press on what came into view
// is on it.
TEST(Mirror, WhatIsScrolledSidewaysIntoViewIsWhereItIsPressed) {
  dom::reset();
  c::SideScroll side(::skiff::compose::build(c::row(c::hbox(4.0f, {.autoSize = scene::axes::kBoth}), Plate{}, Plate{}, Plate{})));
  side.apply({.width = 100.0f, .height = 40.0f});
  scene::Scene tree(std::move(side));
  const auto lay = [&] { (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(100.0f, 40.0f)); };
  lay();
  mirror::Mirror shown;
  shown.sync(tree.root());
  const dom::Handle along = shown.elementOf(tree.root().fState);
  const float most = tree.root().most();
  scene::State *last = nullptr;
  scene::forEachNode<Plate>(tree.root(), [&](Plate &one) { last = &one.fState; });
  ASSERT_NE(last, nullptr);
  EXPECT_GT(shown.toScene(shown.elementOf(*last), 5.0f, 5.0f)->fX, 100.0f);
  for (int i = 0; i < 2; ++i) {
    shown.readScrolled(tree.root(), [&](dom::Handle one) { return one == along ? std::pair(most, most) : std::pair(0.0f, 0.0f); });
    lay();
    shown.sync(tree.root());
  }
  EXPECT_FLOAT_EQ(tree.root().offset(), most);
  const auto at = shown.toScene(shown.elementOf(*last), 5.0f, 5.0f);
  ASSERT_TRUE(at.has_value());
  EXPECT_GE(at->fX, -20.0f);
  EXPECT_LT(at->fX, 100.0f);
  EXPECT_FALSE(dom::dump(along).contains("data-skiff-scroll")) << "the browser is not moved for what it moved itself";
}

// A list pulled down at its top goes past it a little, and springs back: it
// is not sent to its end.
TEST(Mirror, AListPulledPastItsTopStaysThere) {
  dom::reset();
  scene::Scene tree(nodes::ScrollContainer(::skiff::compose::build(
      c::column(c::vbox(4.0f, {.fillX = true, .autoSize = scene::axes::kY}), Plate{}, Plate{}, Plate{}, Plate{}))));
  tree.root().apply({.width = 400.0f, .height = 60.0f});
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 60.0f));
  ASSERT_GT(tree.root().extent(), 0.0f);
  mirror::Mirror shown;
  shown.sync(tree.root());
  EXPECT_NE(tree.root().bounds().height(), 0.0f);
  (void)tree.dispatchPointer(scene::pointer::down{40.0f, 5.0f, 1});
  for (const float y : {15.0f, 30.0f, 50.0f})
    (void)tree.dispatchPointer(scene::pointer::move{40.0f, y});
  ASSERT_LT(tree.root().current(), 0.0f);
  shown.sync(tree.root());
  EXPECT_FALSE(dom::dump(dom::root()).contains("data-skiff-scroll=\"end\"")) << dom::dump(dom::root()).substr(0, 300);
}

// Cards in a row that is as long as they are, put across a page narrower
// than it (mux's themes): dragged to the left it goes along, and so with a
// sideways wheel.
TEST(Mirror, ARowOfCardsIsDraggedAlong) {
  const auto card = [] {
    return c::onClick(Pressed{}, c::column(c::vbox(0.0f, {.width = 92.0f, .height = 92.0f}), nodes::Text("one", 12.0f, 0xff000000u)));
  };
  auto line = c::side_scroll(c::row(c::hbox(6.0f) | c::content_x | c::content_y, card(), card(), card(), card(), card()));
  scene::Scene tree(::skiff::compose::build(c::column(
      c::vbox(0.0f) | c::fill_x | c::content_y,
      c::styled({.fillX = true, .autoSize = scene::axes::kY, .margin = {4.0f, 16.0f, 8.0f, 16.0f}}, std::move(line)))));
  const auto lay = [&] { (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(440.0f, 300.0f)); };
  lay();
  const auto shown = [&] {
    std::string all;
    const auto walk = [&](this const auto &self, auto &node, int depth) -> void {
      const scene::State &state = scene::stateOf(node);
      const skia::SkRect at = state.bounds();
      all += std::format("{}{} {},{} {}x{} shift {}\n", std::string(depth, ' '), state.fScrollsAcross ? "along" : "node", at.fLeft, at.fTop,
                         at.width(), at.height(), state.fShiftX);
      if (depth < 4)
        scene::eachChild(node, [&](auto &child) { self(child, depth + 1); });
    };
    walk(tree.root(), 0);
    return all;
  };
  const std::string before = shown();
  (void)tree.dispatchPointer(scene::pointer::down{300.0f, 40.0f, 1});
  for (const float x : {290.0f, 270.0f, 250.0f, 230.0f})
    (void)tree.dispatchPointer(scene::pointer::move{x, 40.0f});
  (void)tree.dispatchPointer(scene::pointer::up{230.0f, 40.0f, 1});
  lay();
  EXPECT_NE(shown(), before) << before;
}

// A custom emoji among words: its picture in place of what stands for it,
// the text held by a box as a program's is.
struct Emoji {
  static std::optional<scene::PillPicture> pill(std::string_view) { return std::nullopt; }
  static const skia::Sp<skia::SkImage> *picture(std::string_view) {
    static const skia::Sp<skia::SkImage> one = [] {
      const std::array<std::uint8_t, 16> red{255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255, 255, 0, 0, 255};
      return skia::imageFromRGBA(2, 2, red.data());
    }();
    return &one;
  }
};
TEST(Mirror, ACustomEmojiIsAPicture) {
  dom::reset();
  nodes::BasicText<Emoji> said("so \u2003 it is", 14.0f, 0xff000000u);
  said.setLinks({{.first = 3, .last = 6, .target = "mxc://example.org/cat", .picture = true}}, 0xff3366ccu);
  scene::Scene tree(::skiff::compose::build(c::column(c::vbox(0.0f, {.fill = true}), std::move(said))));
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 300.0f));
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::string html = dom::dump(dom::root());
  EXPECT_TRUE(html.contains("<img")) << html;
  EXPECT_FALSE(html.contains("\u2003")) << html;
}

// A mention: its face at the start of its pill, in the room its text leaves.
struct Faces {
  static std::optional<scene::PillPicture> pill(std::string_view) {
    return scene::PillPicture{.top = 0xff3366ccu, .bottom = 0xff112233u, .initials = "AB"};
  }
  static const skia::Sp<skia::SkImage> *picture(std::string_view) { return nullptr; }
};
TEST(Mirror, AMentionHasItsFace) {
  dom::reset();
  nodes::BasicText<Faces> said("to \u2003\u2002Ann, hello", 14.0f, 0xff000000u);
  said.setLinks({{.first = 3, .last = 12, .target = "@ann:example.org", .pill = true}}, 0xff3366ccu);
  scene::Scene tree(std::move(said));
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 300.0f));
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::string html = dom::dump(dom::root());
  const auto face = html.find(">AB</span>"), pill = html.find("<a ");
  ASSERT_NE(face, std::string::npos) << html;
  ASSERT_NE(pill, std::string::npos) << html;
  EXPECT_LT(face, pill) << html;
}

// A mention's picture come after its line was shown: an <img> in place of the
// letters, and still where they were, before the name.
struct LateFace {
  static skia::Sp<skia::SkImage> &come() {
    static skia::Sp<skia::SkImage> one;
    return one;
  }
  static std::optional<scene::PillPicture> pill(std::string_view) {
    return scene::PillPicture{.picture = &come(), .top = 0xff3366ccu, .bottom = 0xff112233u, .initials = "AB"};
  }
  static const skia::Sp<skia::SkImage> *picture(std::string_view) { return nullptr; }
};
TEST(Mirror, AFaceComeLateStaysAtTheStartOfItsMention) {
  dom::reset();
  LateFace::come() = nullptr;
  nodes::BasicText<LateFace> said("to \u2003\u2002Ann, hello", 14.0f, 0xff000000u);
  said.setLinks({{.first = 3, .last = 12, .target = "@ann:example.org", .pill = true}}, 0xff3366ccu);
  scene::Scene tree(std::move(said));
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 300.0f));
  mirror::Mirror shown;
  shown.sync(tree.root());
  std::string html = dom::dump(dom::root());
  ASSERT_LT(html.find(">AB<"), html.find("Ann")) << html;
  // No line under it, as under a link.
  EXPECT_TRUE(html.contains("text-decoration:none;")) << html;
  const std::array<std::uint8_t, 4> red{255, 0, 0, 255};
  LateFace::come() = skia::imageFromRGBA(1, 1, red.data());
  shown.sync(tree.root());
  html = dom::dump(dom::root());
  EXPECT_FALSE(html.contains(">AB<")) << html;
  ASSERT_TRUE(html.contains("<img")) << html;
  EXPECT_LT(html.find("to <"), html.find("<img")) << html;
  EXPECT_LT(html.find("<img"), html.find("Ann")) << html;
  EXPECT_LT(html.find("Ann"), html.find(", hello")) << html;
}

// A part placed out of its row's flow -- a face beside a bubble, in the
// padding kept for it -- is placed from inside the padding, as skiff places
// it: the engine's own place for it is from the padding's outer edge.
TEST(Mirror, APartOutOfTheFlowIsPlacedInsideThePadding) {
  dom::reset();
  scene::Scene tree(::skiff::compose::build(c::row(
      c::hbox(0.0f, {.fillX = true, .height = 60.0f, .padding = {2.0f, 6.0f, 4.0f, 48.0f}}),
      c::styled({.place = scene::anchor::kBottomLeft, .x = -48.0f, .width = 36.0f, .height = 36.0f}, nodes::Box<>(0xffff0000u)),
      c::styled({.place = scene::anchor::kTopLeft, .fill = true}, nodes::Box<>(0xff00ff00u)))));
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 60.0f));
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::string html = dom::dump(dom::root());
  EXPECT_TRUE(html.contains("left:calc(0% - -48px);")) << html;
  EXPECT_TRUE(html.contains("top:calc(100% - 4px);")) << html;
  EXPECT_TRUE(html.contains("width:calc(100% - 54px);")) << html;
  EXPECT_TRUE(html.contains("height:calc(100% - 6px);")) << html;
}

// Code: in the monospace face, and broken where its room ends, however long
// its line -- never making what holds it wider.
TEST(Mirror, ALongLineIsBrokenInItsRoom) {
  dom::reset();
  nodes::Text code(std::string(400, 'x'), 13.0f, 0xff000000u);
  code.setMonospace(true);
  code.setWrapped(true);
  scene::Scene tree(c::column(c::vbox(0.0f, {.width = 100.0f, .autoSize = scene::axes::kY}), std::move(code)));
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 400.0f));
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::string html = dom::dump(dom::root());
  EXPECT_TRUE(html.contains("width:fit-content;")) << html;
  EXPECT_TRUE(html.contains("overflow-wrap:anywhere;")) << html;
  EXPECT_TRUE(html.contains("font-family:monospace;")) << html;
  EXPECT_FALSE(html.contains("max-content")) << html;
}

// A text that says nothing of being broken -- a message's time -- keeps its
// words whole, however little room there is beside it.
TEST(Mirror, ATextNotToldToBreakKeepsItsWords) {
  dom::reset();
  scene::Scene tree(c::column(c::vbox(0.0f, {.width = 100.0f, .autoSize = scene::axes::kY}), nodes::Text("08:03", 11.0f, 0xff000000u)));
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 400.0f));
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::string html = dom::dump(dom::root());
  EXPECT_TRUE(html.contains("width:max-content;")) << html;
  EXPECT_TRUE(html.contains("overflow-wrap:break-word;")) << html;
  EXPECT_FALSE(html.contains("anywhere")) << html;
}

// The root the whole page, whatever it is: a column, or a wrapper over held
// content (a debug build's root), whose element is the wrapper's.
TEST(Mirror, TheRootIsTheWholePage) {
  dom::reset();
  scene::Scene tree(c::column(c::vbox(0.0f, {.fill = true}), Plate{}));
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::string html = dom::dump(dom::root());
  const auto first = html.find("data-skiff-h");
  ASSERT_NE(first, std::string::npos) << html;
  const std::string root = html.substr(first, html.find('>', first) - first);
  EXPECT_TRUE(root.contains("width:100%;") && root.contains("height:100%;")) << root;
}

TEST(Mirror, RichTextIsRuns) {
  dom::reset();
  nodes::Text said("Hello world, see this", 14.0f, 0xff000000u);
  said.setStyles({scene::TextStyled{.first = 0, .last = 5, .strong = true}}, 0xff888888u);
  said.setLinks({scene::TextLink{.first = 13, .last = 21, .target = "https://example.org"}}, 0xff2266ccu);
  scene::Scene tree(std::move(said));
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::string html = dom::dump(dom::root());
  EXPECT_TRUE(html.contains("<span style=\"color:rgba(0,0,0,1);font-weight:bold;\">Hello</span>")) << html;
  EXPECT_TRUE(html.contains("<a href=\"https://example.org\" style=\"color:rgba(34,102,204,1);\">see this</a>")) << html;
  EXPECT_TRUE(html.contains(">, <") || html.contains("> world, <")) << html;
}

// An avatar, as one paints itself: its picture through a rounded box.
struct Face : scene::Node {
  skia::Sp<skia::SkImage> fPicture;
  Face() {
    fState.apply({.width = 40.0f, .height = 40.0f});
    const std::vector<std::uint8_t> red(4 * 4 * 4, 0xff);
    fPicture = skia::imageFromRGBA(4, 4, red.data());
  }
  bool fAway = false;
  template <class P> void drawSelf(P &p, float alpha) {
    if (!fAway)
      p.imageThrough(skia::SkRRect::MakeRectXY(fState.fBounds, 20.0f, 20.0f), fPicture.get(), fState.fBounds, alpha);
  }
};

// A picture made smaller, as a face is once for its size in a chat: its
// colours kept, not an empty copy (what the page showed, without Skia).
TEST(Mirror, APictureMadeSmallerIsNotBlank) {
  // The left half blue, the right half grey, opaque.
  const auto pixels = std::views::iota(0, 8 * 8) | std::views::transform([](int at) {
    return at % 8 < 4 ? std::array<std::uint8_t, 4>{60, 130, 210, 255} : std::array<std::uint8_t, 4>{240, 240, 240, 255};
  }) | std::views::join | std::ranges::to<std::vector<std::uint8_t>>();
  const auto image = skia::imageFromRGBA(8, 8, pixels.data());
  const auto surface = skia::Raster(skia::SkImageInfo::MakeN32Premul(4, 4));
  ASSERT_TRUE(surface);
  surface->getCanvas()->scale(0.5f, 0.5f);
  surface->getCanvas()->drawImageRect(image, skia::SkRect::MakeWH(8.0f, 8.0f), skia::SkSamplingOptions());
  const auto smaller = skia::rgbaPixels(*surface->makeImageSnapshot());
  ASSERT_EQ(smaller.size(), 4u * 4u * 4u);
  EXPECT_EQ((std::array{smaller[0], smaller[1], smaller[2], smaller[3]}), (std::array<std::uint8_t, 4>{60, 130, 210, 255}));
  EXPECT_EQ((std::array{smaller[12], smaller[13], smaller[14], smaller[15]}), (std::array<std::uint8_t, 4>{240, 240, 240, 255}));
}

// Its element gone and made anew, the same picture is given to the new one:
// a face out of view and back was blank.
TEST(Mirror, APictureBackIsGivenAgain) {
  dom::reset();
  scene::Scene tree(Face{});
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 300.0f));
  mirror::Mirror shown;
  const auto written = [&] {
    shown.sync(tree.root());
    return dom::dump(dom::root());
  };
  EXPECT_TRUE(written().contains("data-skiff-pixels="));
  tree.root().fAway = true;
  EXPECT_FALSE(written().contains("<img"));
  tree.root().fAway = false;
  const std::string html = written();
  EXPECT_TRUE(html.contains("<img")) << html;
  EXPECT_TRUE(html.contains("data-skiff-pixels=")) << html;
}

TEST(Mirror, APictureIsAnImg) {
  dom::reset();
  scene::Scene tree(Face{});
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 300.0f));
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::string html = dom::dump(dom::root());
  EXPECT_TRUE(html.contains("<img")) << html;
  EXPECT_TRUE(html.contains("object-fit:cover;border-radius:20px;")) << html;
  EXPECT_TRUE(html.contains("data-skiff-picture=")) << html;
  EXPECT_TRUE(shown.takeNotNative().empty());
}

// A field, as a widget says it is one.
struct Field : scene::Node {
  std::string fText = "hello world";
  std::tuple<std::size_t, std::size_t, std::string> fLastEdit;
  std::pair<std::size_t, std::size_t> fSelection{};
  [[nodiscard]] scene::Look look() const { return scene::look::field{.text = fText, .placeholder = "Say", .size = 14.0f, .colour = 0xff000000u, .selection = fSelection}; }
  [[nodiscard]] std::string_view fieldText() const noexcept { return fText; }
  void selectField(std::size_t anchor, std::size_t caret) { fSelection = {anchor, caret}; }
  void replaceRange(std::size_t from, std::size_t to, std::string_view with) {
    fLastEdit = {from, to, std::string(with)};
    fText.replace(from, to - from, with);
  }
};

TEST(Mirror, AFieldIsTheEnginesAndItsEditsComeBack) {
  dom::reset();
  scene::Scene tree(Field{});
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::string html = dom::dump(dom::root());
  EXPECT_TRUE(html.contains("<input")) << html;
  EXPECT_TRUE(html.contains("value=\"hello world\"")) << html;
  EXPECT_TRUE(html.contains("aria-label=\"Say\"")) << html;
  // The engine's field edited: given back as the one edit between them.
  EXPECT_TRUE(shown.typed(tree, shown.elementOf(tree.root().fState), "hello brave world"));
  EXPECT_EQ(tree.root().fText, "hello brave world");
  EXPECT_EQ(tree.root().fLastEdit, (std::tuple<std::size_t, std::size_t, std::string>{6, 6, "brave "}));
  EXPECT_TRUE(shown.typed(tree, shown.elementOf(tree.root().fState), "hello world"));
  EXPECT_EQ(tree.root().fLastEdit, (std::tuple<std::size_t, std::size_t, std::string>{6, 12, ""}));
}

TEST(Mirror, AFieldInsideHeldContentIsEditable) {
  dom::reset();
  scene::Scene tree(c::column(c::vbox(0.0f, {.fill = true}), Field{}));
  Field *field = nullptr;
  scene::forEachNode<Field>(tree.root(), [&](Field &one) { field = &one; });
  ASSERT_NE(field, nullptr);
  mirror::Mirror shown;
  shown.sync(tree.root());
  const auto input = dom::child(shown.elementOf(field->fState), 0);
  // An input notification follows the engine's edit of its native control.
  dom::fire(input, "input", "hello from the browser");
  EXPECT_TRUE(shown.typed(tree, input, "hello from the browser"));
  EXPECT_EQ(field->fText, "hello from the browser");
  shown.sync(tree.root());
  EXPECT_TRUE(dom::dump(dom::root()).contains("hello from the browser"));
}

TEST(Mirror, BrowserSelectionReachesHeldFieldsAndIsMirroredBack) {
  dom::reset();
  scene::Scene tree(c::styled({}, Field{}));
  Field *field = nullptr;
  scene::forEachNode<Field>(tree.root(), [&](Field &node) { field = &node; });
  ASSERT_NE(field, nullptr);
  field->fText = "а🙂b";
  mirror::Mirror shown;
  shown.sync(tree.root());
  EXPECT_TRUE(shown.selected(tree, shown.elementOf(field->fState), 6, 2));
  EXPECT_EQ(field->fSelection, (std::pair<std::size_t, std::size_t>{6, 2}));
  shown.sync(tree.root());
  const auto html = dom::dump(dom::root());
  EXPECT_TRUE(html.contains("data-skiff-anchor=\"6\""));
  EXPECT_TRUE(html.contains("data-skiff-caret=\"2\""));
}

TEST(Mirror, EditingPreservesUtf8CharacterBoundaries) {
  Field field;
  field.fText = "аxё";
  EXPECT_TRUE(scene::editField(field, "бxю"));
  EXPECT_EQ(field.fText, "бxю");
  EXPECT_EQ(std::get<0>(field.fLastEdit), 0u);
  EXPECT_EQ(std::get<1>(field.fLastEdit), 5u);
}

TEST(Mirror, RelativeSizesLeaveRoomForMarginsAndDoNotBecomeGrowers) {
  scene::State state;
  state.apply({.fill = true, .margin = {2.0f, 14.0f, 4.0f, 14.0f}});
  web::Markup markup;
  mirror::detail::stateOf(markup, state, mirror::detail::in_flex{false});
  EXPECT_EQ(web::css::value(*web::css::find<web::css::width>(markup.fStyles)), "calc(100% - 28px)");
  EXPECT_EQ(web::css::value(*web::css::find<web::css::height>(markup.fStyles)), "calc(100% - 6px)");
  EXPECT_EQ(web::css::value(*web::css::find<web::css::flex>(markup.fStyles)), "0 0 auto");
}

// A field that sends on Enter, as mux's composer does.
struct Sends : Field {
  int fSent = 0;
  [[nodiscard]] bool focusable() const { return true; }
  using Field::onKey;
  void onKey(scene::phase::target, const scene::key::down &press, scene::Reply &reply) {
    if (press.key == scene::keys::kEnter) {
      ++fSent;
      reply.handle();
    }
  }
};

TEST(Mirror, EnterIsTheProgramsFirst) {
  dom::reset();
  scene::Scene tree(Sends{});
  mirror::Mirror shown;
  shown.sync(tree.root());
  const dom::Handle field = shown.elementOf(tree.root().fState);
  EXPECT_TRUE(shown.keyed(tree, field, scene::key::down{scene::keys::kEnter, {}}));
  EXPECT_EQ(tree.root().fSent, 1);
  EXPECT_FALSE(shown.keyed(tree, field, scene::key::down{scene::keys::kA, {}}));
}

// A chat's wallpaper, as skiff-widgets draws it: a gradient, and over it a
// pattern drawn once into pixels.
struct Papered : scene::Node {
  Papered() { fState.apply({.width = 20.0f, .height = 20.0f}); }
  template <class P> void drawSelf(P &p, float alpha) {
    p.verticalGradient(fState.fBounds, 0xff102030u, 0xff405060u, alpha);
  }
};
TEST(Mirror, AVerticalGradientHasBothItsColours) {
  dom::reset();
  scene::Scene tree(Papered{});
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(20.0f, 20.0f));
  mirror::Mirror shown;
  shown.sync(tree.root());
  const std::string html = dom::dump(dom::root());
  EXPECT_TRUE(html.contains("linear-gradient(rgba(16,32,48,1),rgba(64,80,96,1))")) << html;
}

// What is made for its box -- a wallpaper's pattern -- is told the screen's
// pixels, and is put down in the page's: made at one a pixel, it was coarse on
// a phone.
struct MadeAtTheScreens : scene::Node {
  float fScale = 0.0f;
  MadeAtTheScreens() { fState.apply({.width = 20.0f, .height = 20.0f}); }
  template <class P> void drawSelf(P &p, float alpha) {
    fScale = p.deviceScale();
    p.fillRect(fState.fBounds, 0xff102030u, alpha);
  }
};
TEST(Mirror, APainterKnowsTheScreensPixels) {
  dom::reset();
  dom::setPixelRatio(3.0f);
  scene::Scene tree(MadeAtTheScreens{});
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(20.0f, 20.0f));
  mirror::Mirror shown;
  shown.sync(tree.root());
  EXPECT_FLOAT_EQ(tree.root().fScale, 3.0f);
  const std::string html = dom::dump(dom::root());
  EXPECT_TRUE(html.contains("width:20px;")) << html;
  EXPECT_FALSE(html.contains("60px")) << html;
  dom::reset();
}

TEST(Mirror, AHeldPointerIsWhereItMovedToWhateverBecameOfWhatItPressed) {
  mirror::HeldPointer held;
  EXPECT_FALSE(held.at(skia::SkPoint::Make(10.0f, 10.0f)).has_value());
  // Down on a button, drawn where a list is scrolled to; lifted a little aside.
  held.down(skia::SkPoint::Make(356.0f, 428.0f), skia::SkPoint::Make(356.0f, 28.0f));
  const auto lifted = held.at(skia::SkPoint::Make(350.0f, 34.0f));
  ASSERT_TRUE(lifted.has_value());
  EXPECT_FLOAT_EQ(lifted->fX, 350.0f);
  EXPECT_FLOAT_EQ(lifted->fY, 434.0f);
  held.letGo();
  EXPECT_FALSE(held.at(skia::SkPoint::Make(350.0f, 34.0f)).has_value());
}

TEST(Mirror, AMostWidthIsNoWiderThanWhatHoldsIt) {
  scene::State bubble;
  bubble.apply({.autoSize = scene::axes::kBoth, .maxWidth = 502.0f});
  const auto written = [&](const mirror::detail::Holder &holder) {
    web::Markup markup;
    mirror::detail::stateOf(markup, bubble, holder);
    return std::pair{web::css::value(*web::css::find<web::css::max_width>(markup.fStyles)),
                     web::css::value(*web::css::find<web::css::flex>(markup.fStyles))};
  };
  // Beside a face, in a row: within the row, giving way to what is beside it.
  EXPECT_EQ(written(mirror::detail::in_flex{.row = true}), (std::pair<std::string, std::string>{"min(502px,100%)", "0 1 auto"}));
  EXPECT_EQ(written(mirror::detail::in_flex{.row = false}).first, "min(502px,100%)");
  // Moved along in its box, it is as wide as it comes to; and a menu over its
  // place is not held to the place's width.
  EXPECT_EQ(written(mirror::detail::in_flex{.row = true, .across = true}).first, "502px");
  bubble.fOutOfFlow = true;
  EXPECT_EQ(written(mirror::detail::in_flex{.row = true}).first, "502px");
}

// What a page's stand-in for Skia keeps of a shape drawn into a bitmap: a
// wallpaper's pattern was thrown away, and a page showed an empty picture.
skia::SkBitmap drawnInto(int side, auto &&draw) {
  skia::SkBitmap bitmap;
  EXPECT_TRUE(bitmap.tryAllocN32Pixels(side, side));
  bitmap.eraseColor(0);
  skia::SkCanvas into(bitmap);
  draw(into);
  return bitmap;
}
skia::SkPaint filled(skia::SkColor colour) {
  skia::SkPaint paint;
  paint.setAntiAlias(true);
  paint.setColor(colour);
  return paint;
}
TEST(Stand, APathIsFilledInABitmapThroughItsMatrix) {
  const auto bitmap = drawnInto(20, [](skia::SkCanvas &into) {
    into.translate(4.0f, 2.0f);
    into.scale(2.0f, 2.0f);
    skia::SkPathBuilder box;
    box.moveTo(0.0f, 0.0f).lineTo(5.0f, 0.0f).lineTo(5.0f, 5.25f).lineTo(0.0f, 5.25f).close();
    into.drawPath(box.detach(), filled(0xff336699u));
  });
  EXPECT_EQ(bitmap.getColor(4, 2), 0xff336699u);
  EXPECT_EQ(bitmap.getColor(13, 11), 0xff336699u);
  EXPECT_EQ(bitmap.getColor(3, 5), 0u);
  EXPECT_EQ(bitmap.getColor(14, 5), 0u);
  // Half of its last row: half as opaque, in the same colour.
  EXPECT_NEAR(static_cast<int>(bitmap.getColor(8, 12) >> 24), 128, 1);
  // (To a step of a channel: Skia keeps its colours multiplied by it.)
  for (const unsigned channel : {16u, 8u, 0u})
    EXPECT_NEAR(static_cast<int>((bitmap.getColor(8, 12) >> channel) & 0xffu), static_cast<int>((0x336699u >> channel) & 0xffu), 1);
}
TEST(Stand, ACurveCoversWhatItGoesRoundAndAHoleIsLeft) {
  const auto covered = [](const skia::SkBitmap &bitmap) {
    float sum = 0.0f;
    for (const int y : std::views::iota(0, bitmap.height()))
      for (const int x : std::views::iota(0, bitmap.width())) sum += static_cast<float>(bitmap.getColor(x, y) >> 24) / 255.0f;
    return sum;
  };
  const auto disc = drawnInto(40, [](skia::SkCanvas &into) { into.drawCircle(20.0f, 20.0f, 15.0f, filled(0xff000000u)); });
  EXPECT_NEAR(covered(disc), std::numbers::pi_v<float> * 225.0f, 7.0f);  // under one in a hundred: Skia's own is 5.5 short
  // Past the bitmap's left side: what is in it covered whole.
  const auto cut = drawnInto(40, [](skia::SkCanvas &into) { into.drawCircle(0.0f, 20.0f, 15.0f, filled(0xff000000u)); });
  EXPECT_NEAR(covered(cut), std::numbers::pi_v<float> * 112.5f, 3.5f);
  EXPECT_EQ(cut.getColor(0, 20) >> 24, 255u);
  EXPECT_EQ(cut.getColor(30, 20), 0u);
  const auto holed = drawnInto(20, [](skia::SkCanvas &into) {
    skia::SkPathBuilder ring;
    ring.moveTo(2.0f, 2.0f).lineTo(18.0f, 2.0f).lineTo(18.0f, 18.0f).lineTo(2.0f, 18.0f).close();
    ring.moveTo(6.0f, 6.0f).lineTo(6.0f, 14.0f).lineTo(14.0f, 14.0f).lineTo(14.0f, 6.0f).close();
    into.drawPath(ring.detach(), filled(0xff000000u));
  });
  EXPECT_EQ(holed.getColor(10, 10), 0u);
  EXPECT_EQ(holed.getColor(4, 10) >> 24, 255u);
  EXPECT_EQ(holed.getColor(16, 10) >> 24, 255u);
}

} // namespace
