
// mux's timeline: a window of a list (WindowFrom), its rows made as messages
// come -- coming in moving (appearing), recorded -- bound to the model it
// reads. Messages come with no pointer moving: by the binding's refresh alone,
// in a frame of their own, two close together, many at once; each row in
// the end seen whole (no alpha left under one), and none left a gap.
namespace window_arrive_quiet {
namespace c = skiff::compose;
using namespace window_edge;
struct MakeArrivingRecorded {
  compose::Held operator()(const Item &) const { return compose::Held(c::build(c::appearing(true, c::recorded(RowNode{})))); }
};
using RecordedWindow = c::WindowFrom<Src, FeedModel, std::string, int, compose::Held, MakeArrivingRecorded, c::NoLocate, Tag>;
using ArrivingWindow = window_arrive::ArrivingWindow;
// The rows' alphas at the end, after the counts in `counts` came one by one,
// `gap` frames apart; mux's frame: what came taken and the window bound to
// it, then the tick, the layout and the frame's end.
template <class Window, class Make> std::vector<float> arrived(std::vector<int> counts, int gap) {
  Window window(Make{});
  window.apply({.fill = true});
  scene::Scene tree(c::column(c::vbox(0.0f, {.fill = true}), bind::Bound<FeedTold, Window>(std::move(window))));
  FeedModel m{FeedRoot{.told = {FeedTold{.of = 1}}, .feed = {Feed{.count = 3}}}};
  bind::Binding<FeedModel> binding;
  double at = 0.0;
  const auto frame = [&] {
    if (std::exchange(scene::work::subtreeMade(), false))
      binding.invalidate();
    binding.refresh(tree.root(), m);
    tree.update(at);
    tree.layoutIfNeeded(skia::SkRect::MakeXYWH(0.0f, 0.0f, 300.0f, 400.0f));
    (void)tree.finishFrame();
    at += 16.0;
  };
  for (int i = 0; i < 40; ++i)
    frame();
  for (const int count : counts) {
    (void)m.apply(model::edit(model::placeOf<Feed, FeedRoot>(), model::setTo(Feed{.count = count})));
    for (int i = 0; i < gap; ++i)
      frame();
  }
  for (int i = 0; i < 80; ++i)
    frame();
  std::vector<float> alphas;
  for (const scene::LaidOutNode &row : scene::laidOutTree(tree.root()))
    if (row.visible)
      alphas.push_back(row.alpha);
  std::print("{}", scene::laidOutText(tree.root()));
  return alphas;
}
inline bool whole(const std::vector<float> &alphas) {
  return !alphas.empty() && std::ranges::none_of(alphas, [](float one) { return one < 1.0f; });
}
}  // namespace window_arrive_quiet
