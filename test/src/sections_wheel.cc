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

// A virtual Sections whose heights reckoned before its sections are made
// fall short of what they are laid out at -- as the emoji panel's did -- and
// a wheel turned down under it: the view goes down and never back up. Before
// the sections were measured as laid out, the list's extent was the
// reckoning's, and a wheel's glide, clamped to it every frame, was pulled
// back up the list.
namespace {
using namespace skiff;
using namespace skiff::compose;

// A section 200 high, whatever was reckoned; which one it is kept.
struct Block : scene::Node {
  int index = 0;
  explicit Block(int n) : index(n) { this->apply({.fillX = true, .height = 200.0f}); }
};

// Wheeled down 120 notches with each section reckoned at `reckoned`: where
// in the sections, as laid out, the top of the view is after each frame --
// the section there and how far into it -- and where the list's offset
// ends.
struct wheeled {
  float lowest_step = 0.0f;  // the most the content in view went back up in a frame
  float last = 0.0f;         // the content position at the top of the view at the end
};
wheeled wheel_down(float reckoned) {
  const auto tab = [](int n) { return nodes::Text(std::to_string(n), 13.0f, 0); };
  auto made = ::skiff::compose::build(sections<int>(vbox(4.0f, {.fill = true}), vbox(0.0f), tab, [](int n) { return Block(n); },
                            wrapped<int>(vbox(0.0f), hbox(4.0f)), [](std::size_t) { return scene::Taken{}; },
                            [reckoned](int, float) { return reckoned; }));
  using List = decltype(made);
  scene::Scene tree(column(vbox(0.0f, {.fill = true}), std::move(made)));
  List *found = nullptr;
  scene::forEachNode<List>(tree.root(), [&](List &one) { found = &one; });
  EXPECT_NE(found, nullptr);
  List &list = *found;
  std::vector<int> all(60);
  std::ranges::iota(all, 0);
  list.read(SectionsShown<int>{all, {}, true});
  const auto viewport = skia::SkRect::MakeXYWH(0.0f, 0.0f, 300.0f, 400.0f);
  double now = 0.0;
  const auto frame = [&] {
    now += 16.0;
    tree.update(now);
    tree.layoutIfNeeded(viewport);
    (void)tree.finishFrame();
  };
  // What is at the top of the view, as laid out: the section there, by its
  // index, and how far into it -- the section's own 200 a piece.
  const auto seen = [&] {
    const float offset = list.fList.current();
    const float top = list.fList.bounds().fTop;
    for (auto &part : list.parts()) {
      const float from = part.bounds().fTop - top, to = part.bounds().fBottom - top;
      if (offset >= from && offset < to)
        return static_cast<float>(part.index) * 200.0f + (offset - from);
    }
    return -1.0f;
  };
  for (int i = 0; i < 5; ++i)
    frame();
  wheeled out;
  out.last = seen();
  for (int notch = 0; notch < 120; ++notch) {
    (void)list.fList.onScroll(-1.0f);  // a notch down
    for (int i = 0; i < 6; ++i) {
      frame();
      const float now_at = seen();
      if (now_at >= 0.0f) {
        out.lowest_step = std::min(out.lowest_step, now_at - out.last);
        out.last = now_at;
      }
    }
  }
  return out;
}

// What is drawn moved -- as a scroll view moves what it holds -- is told of
// where it is seen, and all in it.
struct Labelled : scene::Node {
  Labelled() { this->apply({.width = 100.0f, .height = 40.0f}); }
  [[nodiscard]] scene::Semantics semantics() const {
    scene::Semantics out;
    out.fLabel = "row";
    return out;
  }
};
TEST(SectionsWheel, WhatIsDrawnMovedIsToldOfWhereItIsSeen) {
  scene::Scene tree(column(vbox(0.0f, {.fill = true}), Labelled()));
  const auto viewport = skia::SkRect::MakeXYWH(0.0f, 0.0f, 300.0f, 400.0f);
  tree.layoutIfNeeded(viewport);
  const auto top = [&] {
    const auto said = tree.semanticsTree();
    const auto row = std::ranges::find(said, "row", &scene::Semantics::fLabel);
    return row == said.end() ? -1.0f : row->fBounds.fTop;
  };
  EXPECT_FLOAT_EQ(top(), 0.0f);
  scene::forEachNode<Labelled>(tree.root(), [](Labelled &one) { one.apply({.shiftY = 60.0f}); });
  tree.layoutIfNeeded(viewport);
  EXPECT_FLOAT_EQ(top(), 60.0f);
}

// A button has the hand -- not one whose content says the arrow: a chat's
// row, pressed as a button is, with the arrow over it in either build.
struct PressedRow {};
TEST(SectionsWheel, AButtonsContentMaySayItsOwnCursor) {
  const auto over = [](auto content) {
    scene::Scene tree(column(vbox(0.0f, {.fill = true}), onClick(PressedRow{}, std::move(content), "Row")));
    tree.layoutIfNeeded(skia::SkRect::MakeXYWH(0.0f, 0.0f, 300.0f, 400.0f));
    (void)tree.dispatchPointer(scene::pointer::move{20.0f, 20.0f});
    return tree.cursor().index();
  };
  const auto content = [] { return row(hbox(0.0f, {.fillX = true, .height = 40.0f}), nodes::Text("row", 13.0f, 0)); };
  EXPECT_EQ(over(content()), scene::Cursor(scene::cursor::hand{}).index());
  EXPECT_EQ(over(with_cursor(scene::cursor::arrow{}, content())), scene::Cursor(scene::cursor::arrow{}).index());
}

TEST(SectionsWheel, AWheelDownGoesDownThroughSectionsReckonedShort) {
  const wheeled got = wheel_down(100.0f);
  std::println("reckoned 100 of 200: at {} after 120 notches, the content in view went up by {} at most", got.last, -got.lowest_step);
  EXPECT_GE(got.lowest_step, -0.5f) << "the content in view went back up while the wheel went down";
  EXPECT_GT(got.last, 7000.0f) << "the wheel stopped short of where it was turned to";
}
TEST(SectionsWheel, AWheelDownGoesDownThroughSectionsReckonedLong) {
  const wheeled got = wheel_down(300.0f);
  std::println("reckoned 300 of 200: at {} after 120 notches, the content in view went up by {} at most", got.last, -got.lowest_step);
  EXPECT_GE(got.lowest_step, -0.5f) << "the content in view went back up while the wheel went down";
  EXPECT_GT(got.last, 7000.0f) << "the wheel stopped short of where it was turned to";
}

// As mux's emoji panel makes its groups (cell_section): a header 32 high
// over a wrapping flow of cells 37 square that light up under the pointer,
// each group's height reckoned as mux reckons it; the wheel turned through
// the scene, at a pointer resting over the cells, as a window gives it.
inline constexpr float kCell = 37.0f;
inline auto cell() {
  return ::skiff::compose::build(onClick(scene::Taken{}, styled({.width = kCell, .height = kCell, .hoverBackground = 1u}, nodes::Text("x", 13.0f, 0))));
}
using Cell = decltype(cell());
inline auto group(int count) {
  return ::skiff::compose::build(column(vbox(0.0f, {.fillX = true, .autoSize = scene::axes::kY}),
                row(hbox(8.0f, {.fillX = true, .height = 32.0f, .padding = {0.0f, 7.0f, 0.0f, 7.0f}}),
                    styled({.grow = scene::axes::kX}, nodes::Text(std::to_string(count), 13.0f, 0))),
                styled({.fillX = true, .autoSize = scene::axes::kY},
                       nodes::Flow<std::vector<Cell>>({.direction = nodes::direction::horizontal{}, .spacingX = 0.0f, .spacingY = 0.0f, .wrap = true},
                                                      std::views::iota(0, count) | std::views::transform([](int) { return cell(); }) |
                                                          std::ranges::to<std::vector>()))));
}
TEST(SectionsWheel, AnEmojiPanelsGroupsGoDownUnderAWheelThroughTheScene) {
  const auto tab = [](int n) { return nodes::Text(std::to_string(n), 13.0f, 0); };
  auto made = ::skiff::compose::build(sections<int>(vbox(4.0f, {.fill = true}), vbox(0.0f), tab, [](int n) { return ::skiff::compose::build(group(n)); },
                            wrapped<int>(vbox(0.0f), hbox(4.0f)), [](std::size_t) { return scene::Taken{}; },
                            [](int count, float width) {
                              const auto across = std::max<std::size_t>(1, static_cast<std::size_t>(width / kCell));
                              const std::size_t rows = (static_cast<std::size_t>(count) + across - 1) / across;
                              return 32.0f + static_cast<float>(rows) * kCell;
                            }));
  using List = decltype(made);
  scene::Scene tree(column(vbox(0.0f, {.fill = true}), std::move(made)));
  List *found = nullptr;
  scene::forEachNode<List>(tree.root(), [&](List &one) { found = &one; });
  ASSERT_NE(found, nullptr);
  List &list = *found;
  // Groups as an emoji panel has them: recent, the categories, a few packs.
  const std::vector<int> groups{30, 460, 400, 150, 130, 120, 250, 300, 260, 40, 80, 60, 120};
  list.read(SectionsShown<int>{groups, groups, true});
  const auto viewport = skia::SkRect::MakeXYWH(0.0f, 0.0f, 345.0f, 400.0f);
  double now = 0.0;
  const auto frame = [&] {
    now += 16.0;
    tree.update(now);
    tree.layoutIfNeeded(viewport);
    (void)tree.finishFrame();
  };
  for (int i = 0; i < 5; ++i)
    frame();
  (void)tree.dispatchPointer(scene::pointer::move{170.0f, 200.0f});
  float last = list.fList.current(), lowest = 0.0f;
  for (int notch = 0; notch < 200; ++notch) {
    (void)tree.dispatchPointer(scene::pointer::scroll{170.0f, 200.0f, 0.0f, -1.0f});
    for (int i = 0; i < 6; ++i) {
      frame();
      lowest = std::min(lowest, list.fList.current() - last);
      last = list.fList.current();
    }
  }
  std::println("emoji-like groups: offset {} after 200 notches; the most it went back up in a frame {}", last, -lowest);
  EXPECT_GE(lowest, -0.5f);
  EXPECT_GT(last, 6000.0f);
}

// And as mux holds that panel (emoji_kept.cc, with_preview): each cell in a
// rest timer that, after 450 ms under the pointer, tells the page what it
// shows large; the page's own state, read by an overlay mounted over it.
struct Previewed {
  int what = 0;
  friend bool operator==(const Previewed &, const Previewed &) = default;
};
struct PreviewShown {
  std::optional<Previewed> now;
};
struct PreviewRested {
  Previewed what;
  bool on = false;
};
struct PreviewEvents {
  auto on(const PreviewRested &rested, const PreviewShown &shown) const {
    PreviewShown next = shown;
    if (rested.on)
      next.now = rested.what;
    else if (next.now == rested.what)
      next.now.reset();
    return model::over<PreviewShown>(model::setTo(std::move(next)));
  }
};
struct RestsOn {
  using Answer = PreviewRested;
  Previewed what;
  PreviewRested operator()(bool on) const { return {what, on}; }
};
inline auto resting_cell(int n) {
  return ::skiff::compose::build(resting(450.0, RestsOn{{n}}, onClick(scene::Taken{}, styled({.width = kCell, .height = kCell, .hoverBackground = 1u}, nodes::Text("x", 13.0f, 0)))));
}
using RestingCell = decltype(resting_cell(0));
inline auto resting_group(int count) {
  return ::skiff::compose::build(column(vbox(0.0f, {.fillX = true, .autoSize = scene::axes::kY}),
                row(hbox(8.0f, {.fillX = true, .height = 32.0f, .padding = {0.0f, 7.0f, 0.0f, 7.0f}}),
                    styled({.grow = scene::axes::kX}, nodes::Text(std::to_string(count), 13.0f, 0))),
                styled({.fillX = true, .autoSize = scene::axes::kY},
                       nodes::Flow<std::vector<RestingCell>>({.direction = nodes::direction::horizontal{}, .spacingX = 0.0f, .spacingY = 0.0f, .wrap = true},
                                                             std::views::iota(0, count) | std::views::transform([](int at) { return resting_cell(at); }) |
                                                                 std::ranges::to<std::vector>()))));
}
inline auto preview_of(const Previewed &one) {
  return ::skiff::compose::build(column(vbox(0.0f, {.place = scene::anchor::kCentre, .autoSize = scene::axes::kBoth, .padding = {16.0f, 16.0f, 16.0f, 16.0f}}),
                nodes::Text(std::to_string(one.what), 120.0f, 0)));
}
using PreviewOf = decltype(preview_of(Previewed{}));
TEST(SectionsWheel, AnEmojiPanelWithItsPreviewGoesDownUnderAWheel) {
  const auto tab = [](int n) { return nodes::Text(std::to_string(n), 13.0f, 0); };
  auto made = ::skiff::compose::build(sections<int>(vbox(4.0f, {.fill = true}), vbox(0.0f), tab, [](int n) { return resting_group(n); },
                            wrapped<int>(vbox(0.0f), hbox(4.0f)), [](std::size_t) { return scene::Taken{}; },
                            [](int count, float width) {
                              const auto across = std::max<std::size_t>(1, static_cast<std::size_t>(width / kCell));
                              const std::size_t rows = (static_cast<std::size_t>(count) + across - 1) / across;
                              return 32.0f + static_cast<float>(rows) * kCell;
                            }));
  using List = decltype(made);
  scene::Scene tree(local<PreviewShown>(PreviewEvents{},
      column(vbox(0.0f, {.fill = true}),
             styled({.fill = true}, std::move(made)),
             bound<model::Field<&PreviewShown::now>>(mount<PreviewOf, Previewed>(
                 [](const Previewed &one) { return std::tuple{preview_of(one)}; }, {.place = scene::anchor::kTopLeft, .fill = true})))));
  List *found = nullptr;
  scene::forEachNode<List>(tree.root(), [&](List &one) { found = &one; });
  ASSERT_NE(found, nullptr);
  List &list = *found;
  const std::vector<int> groups{30, 460, 400, 150, 130, 120, 250, 300, 260, 40, 80, 60, 120};
  list.read(SectionsShown<int>{groups, groups, true});
  const auto viewport = skia::SkRect::MakeXYWH(0.0f, 0.0f, 345.0f, 400.0f);
  double now = 0.0;
  const auto frame = [&] {
    now += 16.0;
    tree.update(now);
    tree.layoutIfNeeded(viewport);
    (void)tree.finishFrame();
  };
  for (int i = 0; i < 5; ++i)
    frame();
  (void)tree.dispatchPointer(scene::pointer::move{170.0f, 200.0f});
  // Rested long enough for the preview first, as a hand on a mouse does.
  for (int i = 0; i < 40; ++i)
    frame();
  float last = list.fList.current(), lowest = 0.0f;
  for (int notch = 0; notch < 200; ++notch) {
    (void)tree.dispatchPointer(scene::pointer::scroll{170.0f, 200.0f, 0.0f, -1.0f});
    for (int i = 0; i < 6; ++i) {
      frame();
      lowest = std::min(lowest, list.fList.current() - last);
      last = list.fList.current();
    }
  }
  std::println("with the preview: offset {} after 200 notches; the most it went back up in a frame {}", last, -lowest);
  EXPECT_GE(lowest, -0.5f);
  EXPECT_GT(last, 6000.0f);
}

// Read again while it is wheeled down, with one group a cell longer each
// time -- what a program's state does as it changes under the panel (an
// emoji used, a pack come by the sync): browsing still, the view stays
// where the reader has it, not glided back to the top.
TEST(SectionsWheel, ReadAgainWithAGroupChangedWhileBrowsingKeepsTheViewGoingDown) {
  const auto tab = [](int n) { return nodes::Text(std::to_string(n), 13.0f, 0); };
  auto made = ::skiff::compose::build(sections<int>(vbox(4.0f, {.fill = true}), vbox(0.0f), tab, [](int n) { return ::skiff::compose::build(group(n)); },
                            wrapped<int>(vbox(0.0f), hbox(4.0f)), [](std::size_t) { return scene::Taken{}; },
                            [](int count, float width) {
                              const auto across = std::max<std::size_t>(1, static_cast<std::size_t>(width / kCell));
                              const std::size_t rows = (static_cast<std::size_t>(count) + across - 1) / across;
                              return 32.0f + static_cast<float>(rows) * kCell;
                            }));
  using List = decltype(made);
  scene::Scene tree(column(vbox(0.0f, {.fill = true}), std::move(made)));
  List *found = nullptr;
  scene::forEachNode<List>(tree.root(), [&](List &one) { found = &one; });
  ASSERT_NE(found, nullptr);
  List &list = *found;
  std::vector<int> groups{30, 460, 400, 150, 130, 120, 250, 300, 260, 40, 80, 60, 120};
  list.read(SectionsShown<int>{groups, groups, true});
  const auto viewport = skia::SkRect::MakeXYWH(0.0f, 0.0f, 345.0f, 400.0f);
  double now = 0.0;
  const auto frame = [&] {
    now += 16.0;
    tree.update(now);
    tree.layoutIfNeeded(viewport);
    (void)tree.finishFrame();
  };
  for (int i = 0; i < 5; ++i)
    frame();
  (void)tree.dispatchPointer(scene::pointer::move{170.0f, 200.0f});
  float last = list.fList.current(), lowest = 0.0f;
  for (int notch = 0; notch < 100; ++notch) {
    (void)tree.dispatchPointer(scene::pointer::scroll{170.0f, 200.0f, 0.0f, -1.0f});
    for (int i = 0; i < 6; ++i) {
      if (i == 3) {
        groups[0] += 9;  // a row more in the first group, every notch
        list.read(SectionsShown<int>{groups, groups, true});
      }
      frame();
      lowest = std::min(lowest, list.fList.current() - last);
      last = list.fList.current();
    }
  }
  std::println("read again while browsing: offset {} after 100 notches; the most it went back up in a frame {}", last, -lowest);
  EXPECT_GE(lowest, -0.5f) << "the view went back up while the wheel went down";
  EXPECT_GT(last, 3000.0f);
}

// Read again with what it already shows: nothing made again, virtual or
// made whole -- a Sections made whole made every section and every tab at
// each read -- and read with a section changed while browsing, the tabs, the
// same, not made again (put again, their strip went back to its start).
TEST(SectionsWheel, ReadAgainTheSameMakesNothingAndTheTabsStay) {
  int parts = 0, tabs = 0;
  auto whole = build(sections<int>(vbox(4.0f, {.fill = true}), vbox(0.0f), [&tabs](int n) { ++tabs; return nodes::Text(std::to_string(n), 13.0f, 0); },
                             [&parts](int n) { ++parts; return Block(n); }, wrapped<int>(vbox(0.0f), hbox(4.0f))));
  const std::vector<int> groups{1, 2, 3, 4};
  whole.read(SectionsShown<int>{groups, groups, true});
  EXPECT_EQ(parts, 4);
  EXPECT_EQ(tabs, 4);
  whole.read(SectionsShown<int>{groups, groups, true});
  EXPECT_EQ(parts, 4) << "a Sections made whole made its sections again for the same";
  EXPECT_EQ(tabs, 4);
  // A section other, the tabs the same: the sections made again, the tabs not.
  whole.read(SectionsShown<int>{{1, 2, 3, 5}, groups, true});
  EXPECT_EQ(parts, 8);
  EXPECT_EQ(tabs, 4) << "the tabs were made again, their strip back at its start";
}

// A phone's chat list, as wide as its window.
TEST(VirtualRows, AClampedWidthLaidOutWithRoomForAnythingIsAsWideAsItsWindow) {
  // Held as mux's list is: in a column as wide as what it holds, in a row.
  struct Side : scene::Node {
    Side() { this->apply({.fill = true}); }
  };
  auto made = ::skiff::compose::build(row(hbox(0.0f, {.fill = true}),
      column(vbox(0.0f, {.fillY = true, .autoSize = scene::axes::kX}), clamped_width({.wanted = 300.0f, .whole = true},
          column(vbox(0.0f, {.fill = true}), Side())))));
  scene::Scene tree(std::move(made));
  const auto wide = [&](float window) {
    tree.layoutIfNeeded(skia::SkRect::MakeWH(window, 780.0f));
    (void)tree.finishFrame();
    float width = 0.0f;
    scene::forEachNode<Side>(tree.root(), [&](Side &one) { width = one.bounds().width(); });
    return width;
  };
  EXPECT_FLOAT_EQ(wide(390.0f), 390.0f);
  EXPECT_FLOAT_EQ(wide(780.0f), 780.0f);
  EXPECT_FLOAT_EQ(wide(390.0f), 390.0f);
}

// A list of rooms -- virtual rows -- stays where its reader has it: put
// somewhere by the page that scrolls it, though its parent measures it first
// with room without end; not sent to its bottom as rows come to one that was
// empty, nor as its window is lowered to less than its rows.
TEST(VirtualRows, AListStaysWhereItsReaderHasIt) {
  using Item = std::pair<int, int>;
  const auto make = [](const Item &) { return ::skiff::compose::build(column(vbox(0.0f, {.fillX = true, .height = 60.0f}))); };
  using Rows = nodes::MemoRows<int, int, std::invoke_result_t<decltype(make), const Item &>, std::remove_cv_t<decltype(make)>>;
  Rows rows(make);
  rows.apply({.fillX = true, .autoSize = scene::axes::kY});
  auto view = nodes::ScrollContainer(std::move(rows));
  view.apply({.fillX = true, .fillY = true});
  auto list = ::skiff::compose::build(virtual_rows<Item>([](const Item &) { return 60; }, std::move(view)));
  const auto lay = [&](float height) {
    ++scene::work::layoutPass();
    ++scene::work::provisionalDepth();
    list.invalidateLayout();
    scene::layout(list, skia::SkRect::MakeWH(240.0f, 1.0e7f));
    --scene::work::provisionalDepth();
    list.invalidateLayout();
    scene::layout(list, skia::SkRect::MakeWH(240.0f, height));
  };
  lay(400.0f);
  list.read(std::views::iota(0, 30) | std::views::transform([](int i) { return Item(i, i); }) | std::ranges::to<std::vector>());
  lay(400.0f);
  EXPECT_FLOAT_EQ(list.extent(), 1400.0f);
  EXPECT_FLOAT_EQ(list.current(), 0.0f) << "rows come, sent to its end";
  // From its end, up a little, as a page's reader scrolls: there it stays.
  list.setCurrent(1400.0f);
  lay(400.0f);
  EXPECT_FLOAT_EQ(list.current(), 1400.0f);
  list.setCurrent(1385.0f);
  lay(400.0f);
  EXPECT_FLOAT_EQ(list.current(), 1385.0f) << "sent back to its end";
  lay(400.0f);
  EXPECT_FLOAT_EQ(list.current(), 1385.0f);
  // All its rows in its window, then not.
  list.setCurrent(0.0f);
  lay(1900.0f);
  lay(700.0f);
  EXPECT_FLOAT_EQ(list.current(), 0.0f) << "its window lowered, sent to its end";
}
}  // namespace
