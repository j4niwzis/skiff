// SPDX-License-Identifier: AGPL-3.0-only
// Scopes of a model inside scopes, pressed through the tree -- in every
// build, one with its nodes held erased as well.
import std;
import skia;
import gtest;
import skiff.scene;
import skiff.model;
import skiff.bind;
import skiff.compose;
import skiff.nodes;

#include "gtest/gtest-macros.h"

namespace {
using namespace skiff;
using namespace skiff::compose;
}  // namespace

namespace {
struct RoomBumped {};
struct PageBumped {};
struct RoomCount {
  int n = 0;
};
struct PageCount {
  int n = 0;
};
template <class Pressed, class Count> auto counting() {
  return handlers(handle<Pressed>([] { return model::over<Count>([](Count now) { ++now.n; return now; }); }));
}
inline auto twoButtons() {
  return column(vbox(0.0f, {.fill = true}),
                onClick(RoomBumped{}, styled({.fillX = true, .height = 40.0f}, nodes::Text("room", 13.0f, 0xff000000u))),
                onClick(PageBumped{}, styled({.fillX = true, .height = 40.0f}, nodes::Text("page", 13.0f, 0xff000000u))));
}
template <class Tree> void eachAnswersItsOwn(Tree made) {
  bind::ModelOf<Tree> m;
  scene::Scene tree(std::move(made));
  bind::Binding<bind::ModelOf<Tree>> binding;
  binding.refresh(tree.root(), m);
  (void)tree.layoutIfNeeded(skia::SkRect::MakeWH(400.0f, 300.0f));
  const auto tap = [&](float y) {
    scene::hostWork().answers.clear();
    scene::hostWork().pressed.clear();
    (void)tree.dispatchPointer(scene::pointer::down{20, y, 1});
    (void)tree.dispatchPointer(scene::pointer::up{20, y, 1});
    for (const auto &one : std::exchange(scene::hostWork().answers, {}))
      (void)bind::answer(tree.root(), m, one);
    for (const auto &way : std::exchange(scene::hostWork().pressed, {}))
      (void)bind::press(tree.root(), m, way);
    binding.refresh(tree.root(), m);
  };
  tap(20.0f);
  EXPECT_EQ(m.template look<RoomCount>()->n, 1);
  EXPECT_EQ(m.template look<PageCount>()->n, 0);
  tap(60.0f);
  tap(60.0f);
  EXPECT_EQ(m.template look<RoomCount>()->n, 1);
  EXPECT_EQ(m.template look<PageCount>()->n, 2);
}
}  // namespace
// A scope right inside a scope is one node with two: what is pressed inside
// is answered by the one that has its handler, be it the outer or the inner.
// The other way round as well: the same parts, in a model of another shape,
// each found by that shape's way (it is found once for a shape, and kept).
TEST(Compose, EachScopeOfANodeAnswersItsOwn) {
  eachAnswersItsOwn(::skiff::compose::build(column(
      vbox(0.0f, {.fill = true}), state<RoomCount>(counting<RoomBumped, RoomCount>(), state<PageCount>(counting<PageBumped, PageCount>(), twoButtons())))));
  eachAnswersItsOwn(::skiff::compose::build(column(
      vbox(0.0f, {.fill = true}), state<PageCount>(counting<PageBumped, PageCount>(), state<RoomCount>(counting<RoomBumped, RoomCount>(), twoButtons())))));
}
