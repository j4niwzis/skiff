
// As mux's message row is made: washed while it is selected or flashed and
// held off while rows are being selected -- both read from what is shown
// (another model than the chats, with a binding of its own) -- around its
// coming in, around what is recorded.
namespace window_arrive_marks {
namespace c = skiff::compose;
using namespace window_edge;
struct Marks {
  int selected = 0;
  std::uint64_t flash = 0;
  friend bool operator==(const Marks &, const Marks &) = default;
};
struct MarksRoot {
  model::Tracked<Marks> marks;
};
using MarksModel = model::Model<MarksRoot, bind::NoReactions>;
struct WashOf {
  c::Wash operator()(const Marks &now) const { return c::Wash{.held = now.selected != 0, .flash = now.flash}; }
};
struct Selecting {
  bool operator()(const Marks &now) const { return now.selected != 0; }
};
struct MakeMarkedRow {
  compose::Held operator()(const Item &) const {
    return compose::Held(c::build(c::washed_for<Marks>(0xff3366ffu, 56.0f, 80.0f, WashOf{},
        c::appearing(true, c::held_off_for<Marks>(Selecting{}, c::recorded(c::column(c::vbox(0.0f) | c::fill_x | c::content_y, RowNode{})))))));
  }
};
using MarkedWindow = c::WindowFrom<Src, FeedModel, std::string, int, compose::Held, MakeMarkedRow, c::NoLocate, Tag>;
// mux's frame: a subtree made since walked whole by every binding (the
// window's state, what is shown, the chats); then the chats' binding and
// what is shown's each refreshed; then the tick, the layout and the end.
std::vector<float> arrived_marked(std::vector<int> counts, int gap, bool drained) {
  MarkedWindow window(MakeMarkedRow{});
  window.apply({.fill = true});
  scene::Scene tree(c::column(c::vbox(0.0f, {.fill = true}), bind::Bound<FeedTold, MarkedWindow>(std::move(window))));
  FeedModel chats{FeedRoot{.told = {FeedTold{.of = 1}}, .feed = {Feed{.count = 3}}}};
  MarksModel shown{MarksRoot{}};
  bind::Binding<FeedModel> chatsBinding;
  bind::Binding<MarksModel> shownBinding;
  double at = 0.0;
  const auto frame = [&] {
    if (drained && std::exchange(scene::work::subtreeMade(), false)) {
      shownBinding.invalidate();
      shownBinding.refresh(tree.root(), shown);
      chatsBinding.invalidate();
      chatsBinding.refresh(tree.root(), chats);
    }
    chatsBinding.refresh(tree.root(), chats);
    shownBinding.refresh(tree.root(), shown);
    tree.update(at);
    tree.layoutIfNeeded(skia::SkRect::MakeXYWH(0.0f, 0.0f, 300.0f, 400.0f));
    (void)tree.finishFrame();
    at += 16.0;
  };
  for (int i = 0; i < 40; ++i)
    frame();
  for (const int count : counts) {
    (void)chats.apply(model::edit(model::placeOf<Feed, FeedRoot>(), model::setTo(Feed{.count = count})));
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
}  // namespace window_arrive_marks
