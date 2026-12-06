// mux's Manage accounts page, as it is put together, at its smallest: a
// header over a row that takes the rest of the height -- the list down the
// side (as wide as a list, or all of the width where narrow, its width
// relative), and beside it what is chosen -- each shown as the panel's facts
// say. As in mux, the side is mounted from a key (appearing across as it
// comes in) and the rows are mounted inside what was mounted; the detail is
// mounted the same way. Made where it is said (made_now). Laid out portrait
// and landscape, with the facts there from the start, and arriving late.
//
// And drawn, as a host with partial redraw draws it: each frame only its
// damage repainted into pixels kept between frames, each present copying
// its rects into the next of two scanout buffers -- the system on seL4's
// sel4wm. Presenting only a frame's own rects, the page opened at once
// stood on screen mostly unpainted (the buffer shown had missed the frames
// before); presenting the last presents' rects again (skiff-framework's
// canvas), the screen is the tree drawn whole.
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

#include "gtest/gtest-macros.h"

namespace {
using namespace skiff;
namespace c = skiff::compose;

struct PanelFacts {
  bool narrow = false;
  bool detail_up = false;
  std::vector<int> rows;
  float toward = 1.0f;
  friend bool operator==(const PanelFacts &, const PanelFacts &) = default;
  // Changed whole, as one part (as mux's panel_facts is).
  using ModelOpaque = void;
};
using PanelRead = std::optional<PanelFacts>;
struct ShowRoot {
  model::Tracked<PanelRead> panel;
};
using ShowModel = model::Model<ShowRoot, bind::NoReactions>;
struct StateRoot {
  model::Tracked<int> kept;
};
using StateModel = model::Model<StateRoot, bind::NoReactions>;
struct ChatsRoot {
  model::Tracked<std::string> chosen;
};
using ChatsModel = model::Model<ChatsRoot, bind::NoReactions>;

struct Asked {
  int what = 0;
};
struct AskBack {
  Asked operator()() const { return {1}; }
};
struct AskAdd {
  Asked operator()() const { return {2}; }
};
struct AskSelect {
  Asked operator()() const { return {3}; }
};
inline auto row_box() { return nodes::Box<>(skia::colorSetARGB(255, 40, 40, 40)); }
inline auto account_list(const std::vector<int> &rows) {
  return SKIFF_NAMED(account_list, c::many(c::vbox(0.0f) | c::fill_x | c::content_y,
      rows | std::views::transform([](int one) {
        return c::said(scene::SemanticRole{scene::semantic_role::list_item{}}, one == 1,
            c::onPress(AskSelect{}, c::column(
                c::vbox(4.0f) | c::fill_x | c::content_y | c::with({.padding = {7.0f, 16.0f, 7.0f, 16.0f}, .selected = one == 1}),
                c::styled({.fillX = true}, c::elided(nodes::Text("someone@example.org", 15.0f, 0xffffffffu, true))),
                c::styled({.fillX = true}, c::elided(nodes::Text("Matrix · online", 13.0f, 0xff888888u)))),
                "row"));
      }) | std::ranges::to<std::vector>()));
}
using AccountList = decltype(account_list({}));
struct MakeList {
  std::tuple<AccountList> operator()(const std::vector<int> &rows) const { return {account_list(rows)}; }
};
struct RowsOf {
  std::optional<std::vector<int>> operator()(const PanelRead &now) const { return now ? std::optional(now->rows) : std::nullopt; }
};
inline auto accounts_side() {
  return SKIFF_NAMED(accounts_side, c::column(c::vbox(0.0f) | c::fill_x | c::fill_y,
      c::spec_for<PanelRead>([](const PanelRead &) { return scene::Spec{.selected = false}; },
          c::column(c::vbox(0.0f) | c::fill_x | c::content_y,
              SKIFF_NAMED(add_account, c::onPress(AskAdd{},
                  c::row(c::hbox(16.0f) | c::fill_x | c::with({.height = 46.0f, .padding = {0.0f, 20.0f, 0.0f, 20.0f}}),
                         c::visible(true, c::styled({.width = 28.0f, .height = 36.0f}, row_box())),
                         c::styled({.grow = scene::axes::kX, .alignSelf = scene::align::kMiddle},
                                   c::elided(nodes::Text("Add account", 15.0f, 0xffffffffu))),
                         c::visible(false, c::styled({.width = 16.0f, .height = 16.0f}, row_box()))),
                  "Add account")))),
      c::styled({.fillX = true, .grow = scene::axes::kY}, c::scrolled(c::column(c::vbox(0.0f) | c::fill_x | c::content_y,
          c::projected<PanelRead>(RowsOf{}, c::mount<AccountList, std::vector<int>>(MakeList{}, {.fillX = true, .autoSize = scene::axes::kY})))))));
}
struct SideKey {
  bool account = false;
  float toward = 1.0f;
  friend bool operator==(const SideKey &a, const SideKey &b) { return a.account == b.account; }
};
// An account's pages down the side, in place of the accounts (as mux's
// pages_side): another type, so the side holds a variant of the two.
inline auto pages_side() {
  return SKIFF_NAMED(pages_side, c::column(c::vbox(0.0f) | c::fill_x | c::fill_y,
      c::styled({.fillX = true, .height = 46.0f}, row_box())));
}
inline auto side_made(const SideKey &key) {
  using side_t = spl::variant<decltype(accounts_side()), decltype(pages_side())>;
  return SKIFF_NAMED(side_made, c::appearing_across(true, c::column(c::vbox(0.0f) | c::fill_x | c::fill_y,
      key.account ? side_t(pages_side()) : side_t(accounts_side())), 36.0f * key.toward, 220.0f));
}
using SideMade = decltype(side_made(SideKey{}));
struct MakeSide {
  std::tuple<SideMade> operator()(const SideKey &key) const { return {side_made(key)}; }
};
struct SideKeyOf {
  SideKey operator()(const PanelRead &now) const { return SideKey{false, now ? now->toward : 1.0f}; }
};
struct SideSpec {
  scene::Spec operator()(const PanelRead &now) const {
    const bool narrow = now && now->narrow;
    return scene::Spec{.fillX = narrow, .fillY = true, .width = narrow ? 1.0f : 280.0f,
                       .relativeSize = narrow ? scene::Axes(scene::axes::kBoth) : scene::Axes(scene::axes::kY)};
  }
};
inline auto side_column() {
  return SKIFF_NAMED(side_column, c::spec_for<PanelRead>(SideSpec{}, c::column(c::vbox(0.0f) | c::fill_y,
      c::projected<PanelRead>(SideKeyOf{}, c::mount<SideMade, SideKey>(MakeSide{}, {.fillX = true, .grow = scene::axes::kY})),
      c::shown_for<PanelRead>([](const PanelRead &) { return false; },
          c::text_for<PanelRead>([](const PanelRead &) { return std::string(); },
              c::styled({.fillX = true, .margin = scene::Margin::all(8.0f)}, c::wrapped(nodes::Text("", 13.0f, 0xffff0000u))))))));
}
struct DetailKey {
  float toward = 1.0f;
  friend bool operator==(const DetailKey &, const DetailKey &) = default;
};
inline auto detail_shown(const DetailKey &key) {
  return SKIFF_NAMED(detail_shown, c::appearing_across(true, c::column(c::vbox(0.0f) | c::fill_x | c::content_y,
      SKIFF_NAMED(detail_page, c::styled({.fillX = true, .height = 200.0f}, row_box()))), 28.0f * key.toward, 200.0f));
}
using DetailShownT = decltype(detail_shown(DetailKey{}));
struct MakeDetail {
  std::tuple<DetailShownT> operator()(const DetailKey &key) const { return {detail_shown(key)}; }
};
struct DetailKeyOf {
  std::optional<DetailKey> operator()(const PanelRead &now) const { return now ? std::optional(DetailKey{now->toward}) : std::nullopt; }
};
inline auto detail_column() {
  return SKIFF_NAMED(detail_column, c::column(c::vbox(0.0f) | c::fill_x | c::fill_y | c::with({.padding = {24.0f, 28.0f, 24.0f, 28.0f}}),
      c::styled({.fill = true}, c::scrolled(c::column(c::vbox(0.0f) | c::fill_x | c::content_y,
          c::projected<PanelRead>(DetailKeyOf{}, c::mount<DetailShownT, DetailKey>(MakeDetail{}, {.fillX = true, .autoSize = scene::axes::kY})))))));
}
struct SideShown {
  bool operator()(const PanelRead &now) const { return !now || !now->narrow || !now->detail_up; }
};
struct DetailShown {
  bool operator()(const PanelRead &now) const { return !now || !now->narrow || now->detail_up; }
};
inline auto accounts_view() {
  return SKIFF_NAMED(accounts_view, c::column(c::vbox(0.0f) | c::fill_x | c::fill_y,
      SKIFF_NAMED(panel_header, c::row(c::hbox(12.0f) | c::fill_x | c::with({.height = 48.0f, .padding = {0.0f, 10.0f, 0.0f, 10.0f}}),
          c::styled({.alignSelf = scene::align::kMiddle}, c::onPress(AskBack{},
              c::column(c::vbox(0.0f, {.width = 36.0f, .height = 36.0f, .cornerRadius = 18.0f}), c::styled({.fill = true}, row_box())), "Back")),
          c::text_for<PanelRead>([](const PanelRead &) { return std::string("Accounts"); },
              c::styled({.grow = scene::axes::kX, .alignSelf = scene::align::kMiddle}, c::elided(nodes::Text("", 17.0f, 0xffffffffu, true)))))),
      c::row(c::hbox(0.0f) | c::fill_x | c::grow_y,
             c::shown_for<PanelRead>(SideShown{}, side_column()),
             c::shown_for<PanelRead>(DetailShown{}, c::column(c::vbox(0.0f) | c::grow_x | c::fill_y, detail_column())))));
}


// The SlideOver panel, at its smallest: made when it opens (the facts there
// already, read before it was), sliding in from the right over 220 ms, laid
// out over all of the area as SlideLayer lays it out.
using Page = decltype(c::made_now(accounts_view()));
template <class P> class Slider : public scene::Node {
public:
  using BindingChildren = std::tuple<P>;
  Slider() {
    fState.apply({.fill = true});
    fState.setFloats(sFloats);
  }
  static inline bool sInstant = false;
  static inline bool sFloats = false;
  void open() {
    if constexpr (std::same_as<P, Page>)
      fPages.emplace_back(c::made_now(accounts_view()));
    else
      fPages.emplace_back(std::in_place_type<Page>, c::made_now(accounts_view()));
    scene::work::subtreeMade() = true;
    fStart = -1.0;
    fValue = sInstant ? 1.0f : 0.0f;
    this->invalidateLayout();
  }
  void forEachChild(auto &&f) { f(fPages); }
  [[nodiscard]] bool wantsTick() const { return !fPages.empty() && fValue < 1.0f; }
  void update(double nowMs) {
    if (fPages.empty() || fValue >= 1.0f)
      return;
    if (fStart < 0.0)
      fStart = nowMs;
    fValue = std::min(1.0f, static_cast<float>((nowMs - fStart) / 220.0));
    this->invalidateLayout();
  }
  void layoutChildren() {
    const skia::SkRect box = fState.contentBox();
    const skia::SkRect area = skia::SkRect::MakeXYWH(box.fLeft + box.width() * (1.0f - fValue), box.fTop, box.width(), box.height());
    for (P &page : fPages) {
      if constexpr (std::same_as<P, Page>) {
        c::state_of(page).arrange(0.0f, 0.0f);
        scene::layout(page, area);
      } else {
        page.visit([&](auto &one) {
          c::state_of(one).arrange(0.0f, 0.0f);
          scene::layout(one, area);
        });
      }
    }
  }
  std::deque<P> fPages;
  double fStart = -1.0;
  float fValue = 0.0f;
};

struct Seen {
  float add = 0.0f, list = 0.0f, detail = 0.0f, side = 0.0f;
  // The named parts laid out with a size whose box no frame repainted.
  std::vector<std::string> unpainted;
};
// What the frames repainted, rect by rect, since the facts were set.
inline std::vector<skia::SkRect> &repainted() {
  static std::vector<skia::SkRect> kept;
  return kept;
}
struct PartSeen {
  skia::SkRect bounds = skia::SkRect::MakeEmpty();
  bool visible = false;
  std::size_t changedAt = 0;  // the index of the frame's damage in `frames`
};
inline std::map<std::string, PartSeen> &parts() {
  static std::map<std::string, PartSeen> kept;
  return kept;
}
inline std::vector<std::vector<skia::SkRect>> &frames() {
  static std::vector<std::vector<skia::SkRect>> kept;
  return kept;
}
// After a frame: its damage kept, and each named part as it now stands.
template <class Root> void watch(Root &root, const scene::FrameResult &frame) {
  std::vector<skia::SkRect> damage = frame.fDamageRects;
  if (damage.empty() && !frame.fDamage.isEmpty())
    damage.push_back(frame.fDamage);
  frames().push_back(std::move(damage));
  const std::size_t at = frames().size() - 1;
  std::map<std::string, PartSeen> now;
  for (const scene::LaidOutNode &one : scene::laidOutTree(root)) {
    if (!one.names)
      continue;
    const std::string view(one.view);
    if (view != "add_account" && view != "account_list" && view != "detail_page" && view != "panel_header")
      continue;
    if (!one.visible || one.bounds.isEmpty())
      continue;
    now[view] = PartSeen{one.bounds, true, at};
  }
  for (auto &[view, part] : now)
    if (const auto was = parts().find(view); was != parts().end() && was->second.bounds == part.bounds)
      part.changedAt = was->second.changedAt;
  parts() = std::move(now);
}
// The parts whose box no frame since its last change repainted all of.
inline std::vector<std::string> unrepainted() {
  std::vector<std::string> out;
  for (const auto &[view, part] : parts()) {
    const auto &box = part.bounds;
    bool all = true;
    for (float y = box.fTop + 0.5f; all && y < box.fBottom; y += 4.0f)
      for (float x = box.fLeft + 0.5f; all && x < box.fRight; x += 4.0f) {
        bool hit = false;
        for (std::size_t f = part.changedAt; !hit && f < frames().size(); ++f)
          hit = std::ranges::any_of(frames()[f], [&](const skia::SkRect &one) { return one.contains(x, y); });
        all = hit;
      }
    if (!all)
      out.push_back(view);
  }
  return out;
}
inline void repaint(const scene::FrameResult &frame) {
  if (!frame.fDamageRects.empty())
    repainted().insert(repainted().end(), frame.fDamageRects.begin(), frame.fDamageRects.end());
  else if (!frame.fDamage.isEmpty())
    repainted().push_back(frame.fDamage);
}
// Whether every point of `box` is in some rect repainted: sampled on a grid.
inline bool painted(const skia::SkRect &box) {
  for (float y = box.fTop + 0.5f; y < box.fBottom; y += 4.0f)
    for (float x = box.fLeft + 0.5f; x < box.fRight; x += 4.0f)
      if (std::ranges::none_of(repainted(), [&](const skia::SkRect &one) { return one.contains(x, y); }))
        return false;
  return true;
}
// late: frames before the facts are set (none: set before the first).
template <class Root> Seen seen_in(Root &root, float width) {
  Seen seen;
  std::print("{}", scene::laidOutText(root));
  for (const scene::LaidOutNode &one : scene::laidOutTree(root)) {
    if (!one.visible || !one.names)
      continue;
    if (!(one.bounds.fLeft < width && one.bounds.fRight > 0.0f))
      continue;
    if ((one.view == "add_account" || one.view == "account_list" || one.view == "detail_page" || one.view == "panel_header") &&
        !one.bounds.isEmpty() && !painted(one.bounds))
      seen.unpainted.emplace_back(one.view);
    if (one.view == "add_account")
      seen.add = std::max(seen.add, one.bounds.height());
    if (one.view == "account_list")
      seen.list = std::max(seen.list, one.bounds.height());
    if (one.view == "detail_page")
      seen.detail = std::max(seen.detail, one.bounds.height());
    if (one.view == "side_column")
      seen.side = std::max(seen.side, one.bounds.height());
  }
  return seen;
}
// The page opened in a slider at frame opened, the facts set at frame 0.
template <class P = Page> Seen slid_in(float width, float height, int opened, bool drained = false) {
  scene::Scene tree(Slider<P>{});
  ShowModel shown{ShowRoot{}};
  bind::Binding<ShowModel> binding;
  (void)shown.apply(model::edit(model::placeOf<PanelRead, ShowRoot>(), model::setTo(PanelRead(PanelFacts{.narrow = width < 600.0f, .rows = {1, 2, 3}}))));
  for (int frame = 0; frame < opened + 40; ++frame) {
    // As mux takes its page input each frame: a subtree made in place since
    // walked whole (skiff's work::subtreeMade, drained).
    if (drained && std::exchange(scene::work::subtreeMade(), false))
      binding.invalidate();
    if (frame == opened)
      tree.root().open();
    binding.refresh(tree.root(), shown);
    tree.update(16.0 * (frame + 1));
    tree.layoutIfNeeded(skia::SkRect::MakeWH(width, height));
    (void)tree.finishFrame();
  }
  return seen_in(tree.root(), width);
}


template <class Over> class Layer : public scene::Node {
public:
  using BindingChildren = std::tuple<Over>;
  template <class... Args>
  explicit Layer(Args &&...args) : fOver(std::forward<Args>(args)...) {
    fState.apply({.fill = true});
    fState.setFloats(true);
  }
  void forEachChild(auto &&f) {
    f(fSheet);
    f(fOver);
  }
  void layoutChildren() {
    const skia::SkRect box = fState.contentBox();
    fSheet.apply({.width = box.width(), .height = box.height()});
    fSheet.fState.arrange(0.0f, 0.0f);
    scene::layout(fSheet, box);
    fOver.visit([&](auto &one) {
      c::state_of(one).arrange(0.0f, 0.0f);
      scene::layout(one, box);
    });
  }
  [[nodiscard]] bool acceptsInput() const { return true; }
  Over fOver;
  float fValue = 0.0f;
  double fStart = -1.0;

private:
  nodes::Box<> fSheet{skia::colorSetARGB(255, 20, 20, 20)};
};
template <class Over> class Sliding : public scene::Node {
public:
  using BindingChildren = std::tuple<Over>;
  Sliding() { fState.apply({.fill = true}); }
  void open() {
    Layer<Over> &made = fLayers.emplace_back(std::in_place_type<Page>, c::made_now(accounts_view()));
    scene::work::subtreeMade() = true;
    made.fValue = sInstant ? 1.0f : 0.0f;
    this->invalidateLayout();
  }
  void read(const PanelRead &now) {
    if (now && fLayers.empty())
      this->open();
  }
  void forEachChild(auto &&f) {
    f(fBase);
    f(fLayers);
  }
  [[nodiscard]] bool wantsTick() const {
    return std::ranges::any_of(fLayers, [](const Layer<Over> &one) { return one.fValue < 1.0f; });
  }
  void update(double nowMs) {
    bool moved = false;
    for (Layer<Over> &one : fLayers) {
      if (one.fValue >= 1.0f)
        continue;
      if (one.fStart < 0.0)
        one.fStart = nowMs;
      one.fValue = std::min(1.0f, static_cast<float>((nowMs - one.fStart) / 220.0));
      moved = true;
    }
    if (moved)
      this->invalidateLayout();
  }
  void layoutChildren() {
    const skia::SkRect box = fState.contentBox();
    c::state_of(fBase).arrange(0.0f, 0.0f);
    scene::layout(fBase, box);
    for (Layer<Over> &one : fLayers) {
      one.setVisible(one.fValue > 0.0f);
      scene::layout(one, skia::SkRect::MakeXYWH(box.fLeft + box.width() * (1.0f - one.fValue), box.fTop, box.width(), box.height()));
    }
  }
  static inline bool sInstant = false;

private:
  nodes::Box<> fBase{skia::colorSetARGB(255, 90, 0, 0)};
  std::deque<Layer<Over>> fLayers;
};
// As widgets::Shown opens it: the slider bound to the panel's part, the page
// made inside the binding's own walk as that part comes to hold facts.
template <class P> struct Opener : Slider<P> {
  void read(const PanelRead &now) {
    if (now && this->fPages.empty())
      this->open();
  }
};
template <class P> using BoundOpener = bind::Bound<PanelRead, Opener<P>>;
// The facts set at frame `set` (none before), the page opened by the walk
// that reads them; mux's drain of work::subtreeMade before each frame's walk.

struct Raster {
  int w = 0, h = 0;
  std::vector<skia::SkColor> px;
  Raster(int width, int height) : w(width), h(height), px(static_cast<std::size_t>(width * height), 0u) {}
  void fill(skia::SkRect r, const std::vector<skia::SkRect> &clips, skia::SkColor colour) {
    for (const skia::SkRect &c : clips)
      if (!r.intersect(c))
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
        fill(skia::SkRect::MakeWH(static_cast<float>(w), static_cast<float>(h)), clips, one.colour);
        break;
      case Cmd::kDraw:
        if (one.shape.size() >= 5 && (one.shape[0] == 6.0f || one.shape[0] == 7.0f))
          fill(mapped(one.matrix, one.shape[1], one.shape[2], one.shape[3], one.shape[4]), clips, one.paint.getColor() | 0xff000000u);
        break;
      case Cmd::kText:
        if (!one.text.empty())
          fill(mapped(one.matrix, one.x, one.y - one.size, one.size * 0.5f * static_cast<float>(one.text.size()), one.size), clips,
               one.paint.getColor() | 0xff000000u);
        break;
      }
    }
  }
};
template <class Tree> skia::Sp<skia::SkPicture> recorded(Tree &tree, scene::detail::PlainPaint &plain, float width, float height,
                                                          std::optional<skia::SkRect> cut) {
  skia::SkPictureRecorder recorder;
  skia::SkCanvas *canvas = recorder.beginRecording(skia::SkRect::MakeWH(width, height));
  canvas->save();
  if (cut) {
    canvas->clipRect(*cut);
    canvas->clear(skia::SkColor{0xff000000u});
  } else {
    canvas->clear(skia::SkColor{0xff000000u});
  }
  tree.draw(plain, canvas);
  canvas->restore();
  return recorder.finishRecordingAsPicture();
}
struct Differs {
  std::size_t pixels = 0;
  skia::SkIRect where = skia::SkIRect::MakeEmpty();
};
inline Differs& differs() {
  static Differs kept;
  return kept;
}
inline int &remembered() {
  static int kept = 2;
  return kept;
}
template <class P = Page, class Root = BoundOpener<P>> Seen opened_by_binding(float width, float height, int set, bool instant = false) {
  const int w = static_cast<int>(width), h = static_cast<int>(height);
  std::array<std::vector<skia::SkColor>, 2> scanout{std::vector<skia::SkColor>(w * h, 0u), std::vector<skia::SkColor>(w * h, 0u)};
  std::size_t turn = 0;
  std::deque<std::vector<skia::SkRect>> said;
  Sliding<spl::variant<Page>>::sInstant = instant;
  Raster kept(static_cast<int>(width), static_cast<int>(height));
  scene::detail::PlainPaint plain;
  Slider<P>::sInstant = instant;
  Slider<P>::sFloats = instant;
  scene::Scene tree{Root{std::in_place}};
  ShowModel shown{ShowRoot{}};
  bind::Binding<ShowModel> binding;
  StateModel state{StateRoot{}};
  bind::Binding<StateModel> stateBinding;
  ChatsModel chats{ChatsRoot{}};
  bind::Binding<ChatsModel> chatsBinding;
  for (int frame = 0; frame < set + 40; ++frame) {
    // As mux's take_page_input: the window's state walked whole first, then
    // what is shown, then the chats.
    if (std::exchange(scene::work::subtreeMade(), false)) {
      stateBinding.invalidate();
      stateBinding.refresh(tree.root(), state);
      binding.invalidate();
      binding.refresh(tree.root(), shown);
      chatsBinding.invalidate();
      chatsBinding.refresh(tree.root(), chats);
    }
    if (frame == set) {
      (void)shown.apply(model::edit(model::placeOf<PanelRead, ShowRoot>(), model::setTo(PanelRead(PanelFacts{.narrow = width < 600.0f, .rows = {1, 2, 3}}))));
      repainted().clear();
    }
    stateBinding.refresh(tree.root(), state);
    binding.refresh(tree.root(), shown);
    chatsBinding.refresh(tree.root(), chats);
    tree.update(16.0 * (frame + 1));
    tree.layoutIfNeeded(skia::SkRect::MakeWH(width, height));
    const scene::FrameResult done = tree.finishFrame();
    if (frame == 0) {
      parts().clear();
      frames().clear();
    }
    watch(tree.root(), done);
    if (frame >= set)
      repaint(done);
    {
      std::vector<skia::SkRect> rects = done.fDamageRects;
      if (rects.empty() && !done.fDamage.isEmpty())
        rects.push_back(done.fDamage);
      for (const skia::SkRect &rect : rects)
        if (const auto picture = recorded(tree, plain, width, height, rect))
          kept.play(*picture);
      if (!rects.empty()) {
        // Presented: this frame's rects and those of the presents before it
        // the canvas remembers, copied into the next scanout buffer.
        std::vector<skia::SkRect> presented = rects;
        for (const auto &before : said)
          presented.insert(presented.end(), before.begin(), before.end());
        said.push_back(rects);
        while (static_cast<int>(said.size()) > remembered())
          said.pop_front();
        turn = (turn + 1) % scanout.size();
        const auto *from = kept.px.data();
        for (const skia::SkRect &r : presented) {
          const skia::SkIRect i = r.roundOut();
          for (int y = std::max(0, i.fTop); y < std::min(h, i.fBottom); ++y)
            for (int x = std::max(0, i.fLeft); x < std::min(w, i.fRight); ++x)
              scanout[turn][y * w + x] = from[y * w + x];
        }
      }
    }
  }
  {
    Raster whole(static_cast<int>(width), static_cast<int>(height));
    if (const auto picture = recorded(tree, plain, width, height, std::nullopt))
      whole.play(*picture);
    Differs d;
    for (int y = 0; y < static_cast<int>(height); ++y)
      for (int x = 0; x < static_cast<int>(width); ++x)
        if (scanout[turn][y * w + x] !=
            whole.px[static_cast<std::size_t>(y * w + x)]) {
          d.where = d.pixels == 0 ? skia::SkIRect::MakeXYWH(x, y, 1, 1)
                                  : skia::SkIRect::MakeLTRB(std::min(d.where.fLeft, x), std::min(d.where.fTop, y),
                                                            std::max(d.where.fRight, x + 1), std::max(d.where.fBottom, y + 1));
          ++d.pixels;
        }
    differs() = d;

  }
  Seen seen = seen_in(tree.root(), width);
  if (differs().pixels != 0)
    seen.unpainted.push_back(std::format("{} pixels differ from a whole redraw, in {},{} {}x{}", differs().pixels,
                                         differs().where.fLeft, differs().where.fTop, differs().where.width(), differs().where.height()));
  for (std::string &one : unrepainted())
    seen.unpainted.push_back("since its change: " + one);
  return seen;
}

template <class P = Page> Seen turned(float width, float height, bool detail_up) {
  scene::Scene tree{BoundOpener<P>{std::in_place}};
  ShowModel shown{ShowRoot{}};
  bind::Binding<ShowModel> binding;
  const auto set = [&](bool narrow) {
    (void)shown.apply(model::edit(model::placeOf<PanelRead, ShowRoot>(), model::setTo(PanelRead(PanelFacts{.narrow = narrow, .detail_up = detail_up && narrow, .rows = {1, 2, 3}}))));
  };
  const float other = width < 600.0f ? 1280.0f : 400.0f;
  for (int frame = 0; frame < 120; ++frame) {
    if (std::exchange(scene::work::subtreeMade(), false))
      binding.invalidate();
    const bool now_other = frame >= 30 && frame < 60;
    const float w = now_other ? other : width;
    const float h = now_other ? (width < 600.0f ? 800.0f : 800.0f) : height;
    if (frame == 2 || frame == 30 || frame == 60)
      set(w < 600.0f);
    binding.refresh(tree.root(), shown);
    tree.update(16.0 * (frame + 1));
    tree.layoutIfNeeded(skia::SkRect::MakeWH(w, h));
    (void)tree.finishFrame();
  }
  return seen_in(tree.root(), width);
}
Seen laid_out(float width, float height, int late) {
  scene::Scene tree(c::column(c::vbox(0.0f) | c::fill_x | c::fill_y, c::made_now(accounts_view())));
  ShowModel shown{ShowRoot{}};
  bind::Binding<ShowModel> binding;
  const bool narrow = width < 600.0f;
  Seen seen;
  for (int frame = 0; frame < late + 40; ++frame) {
    if (frame == late)
      (void)shown.apply(model::edit(model::placeOf<PanelRead, ShowRoot>(), model::setTo(PanelRead(PanelFacts{.narrow = narrow, .rows = {1, 2, 3}}))));
    binding.refresh(tree.root(), shown);
    tree.update(16.0 * (frame + 1));
    tree.layoutIfNeeded(skia::SkRect::MakeWH(width, height));
    (void)tree.finishFrame();
  }
  std::print("{}", scene::laidOutText(tree.root()));
  for (const scene::LaidOutNode &one : scene::laidOutTree(tree.root())) {
    if (!one.visible || !one.names)
      continue;
    if (one.view == "add_account")
      seen.add = std::max(seen.add, one.bounds.height());
    if (one.view == "account_list")
      seen.list = std::max(seen.list, one.bounds.height());
    if (one.view == "detail_page")
      seen.detail = std::max(seen.detail, one.bounds.height());
    if (one.view == "side_column")
      seen.side = std::max(seen.side, one.bounds.height());
  }
  return seen;
}

}  // namespace

TEST(AccountsPage, LaidOutLandscape) {
  const Seen seen = laid_out(1280.0f, 800.0f, 0);
  EXPECT_GT(seen.side, 0.0f);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
  EXPECT_GT(seen.detail, 0.0f);
}

TEST(AccountsPage, LaidOutPortrait) {
  const Seen seen = laid_out(400.0f, 800.0f, 0);
  EXPECT_GT(seen.side, 0.0f);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
}

TEST(AccountsPage, LaidOutLandscapeFactsLate) {
  const Seen seen = laid_out(1280.0f, 800.0f, 3);
  EXPECT_GT(seen.side, 0.0f);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
  EXPECT_GT(seen.detail, 0.0f);
}

TEST(AccountsPage, LaidOutPortraitFactsLate) {
  const Seen seen = laid_out(400.0f, 800.0f, 3);
  EXPECT_GT(seen.side, 0.0f);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
}



TEST(AccountsPage, SlidInDrainedLandscape) {
  const Seen seen = slid_in(1280.0f, 800.0f, 2, true);
  EXPECT_GT(seen.side, 0.0f);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
  EXPECT_GT(seen.detail, 0.0f);
}

TEST(AccountsPage, SlidInDrainedPortrait) {
  const Seen seen = slid_in(400.0f, 800.0f, 2, true);
  EXPECT_GT(seen.side, 0.0f);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
}

TEST(AccountsPage, SlidInVariantDrainedLandscape) {
  const Seen seen = slid_in<spl::variant<Page>>(1280.0f, 800.0f, 2, true);
  EXPECT_GT(seen.side, 0.0f);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
  EXPECT_GT(seen.detail, 0.0f);
}

TEST(AccountsPage, SlidInVariantDrainedPortrait) {
  const Seen seen = slid_in<spl::variant<Page>>(400.0f, 800.0f, 2, true);
  EXPECT_GT(seen.side, 0.0f);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
}

TEST(AccountsPage, OpenedByBindingLandscape) {
  const Seen seen = opened_by_binding<spl::variant<Page>>(1280.0f, 800.0f, 2);
  EXPECT_GT(seen.side, 0.0f);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
  EXPECT_GT(seen.detail, 0.0f);
}

TEST(AccountsPage, OpenedByBindingPortrait) {
  const Seen seen = opened_by_binding<spl::variant<Page>>(400.0f, 800.0f, 2);
  EXPECT_GT(seen.side, 0.0f);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
}

TEST(AccountsPage, TurnedBackToLandscape) {
  const Seen seen = turned<spl::variant<Page>>(1280.0f, 800.0f, false);
  EXPECT_GT(seen.side, 0.0f);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
  EXPECT_GT(seen.detail, 0.0f);
}

TEST(AccountsPage, TurnedBackToPortrait) {
  const Seen seen = turned<spl::variant<Page>>(400.0f, 800.0f, false);
  EXPECT_GT(seen.side, 0.0f);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
}

TEST(AccountsPage, TurnedBackToPortraitDetailUp) {
  const Seen seen = turned<spl::variant<Page>>(400.0f, 800.0f, true);
  EXPECT_GT(seen.detail, 0.0f);
}

TEST(AccountsPage, OpenedAtOnceLandscape) {
  const Seen seen = opened_by_binding<spl::variant<Page>>(1280.0f, 800.0f, 2, true);
  EXPECT_GT(seen.side, 0.0f);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
  EXPECT_GT(seen.detail, 0.0f);
}

TEST(AccountsPage, OpenedAtOncePortrait) {
  const Seen seen = opened_by_binding<spl::variant<Page>>(400.0f, 800.0f, 2, true);
  EXPECT_GT(seen.side, 0.0f);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
}

TEST(AccountsPage, PaintedOpenedAtOnceLandscape) {
  const Seen seen = opened_by_binding<spl::variant<Page>>(1280.0f, 800.0f, 2, true);
  EXPECT_TRUE(seen.unpainted.empty()) << "unpainted: " << (seen.unpainted | std::views::join_with(std::string(", ")) | std::ranges::to<std::string>());
}

TEST(AccountsPage, PaintedOpenedAtOncePortrait) {
  const Seen seen = opened_by_binding<spl::variant<Page>>(400.0f, 800.0f, 2, true);
  EXPECT_TRUE(seen.unpainted.empty()) << "unpainted: " << (seen.unpainted | std::views::join_with(std::string(", ")) | std::ranges::to<std::string>());
}

TEST(AccountsPage, PaintedSlidInLandscape) {
  const Seen seen = opened_by_binding<spl::variant<Page>>(1280.0f, 800.0f, 2, false);
  EXPECT_TRUE(seen.unpainted.empty()) << "unpainted: " << (seen.unpainted | std::views::join_with(std::string(", ")) | std::ranges::to<std::string>());
}

TEST(AccountsPage, PaintedSlidInPortrait) {
  const Seen seen = opened_by_binding<spl::variant<Page>>(400.0f, 800.0f, 2, false);
  EXPECT_TRUE(seen.unpainted.empty()) << "unpainted: " << (seen.unpainted | std::views::join_with(std::string(", ")) | std::ranges::to<std::string>());
}

// A phone: 720x1440 at a scale of two, upright and turned.
TEST(AccountsPage, PhoneUpright) {
  const Seen seen = opened_by_binding<spl::variant<Page>>(360.0f, 720.0f, 2, false);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
  EXPECT_TRUE(seen.unpainted.empty());
}

TEST(AccountsPage, PhoneTurned) {
  const Seen seen = opened_by_binding<spl::variant<Page>>(720.0f, 360.0f, 2, false);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
  EXPECT_GT(seen.detail, 0.0f);
  EXPECT_TRUE(seen.unpainted.empty());
}

using SlideOverRoot = bind::Bound<PanelRead, Sliding<spl::variant<Page>>>;
TEST(AccountsPage, OverSlideOverLandscape) {
  const Seen seen = opened_by_binding<spl::variant<Page>, SlideOverRoot>(1280.0f, 800.0f, 2, false);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
  EXPECT_GT(seen.detail, 0.0f);
  EXPECT_TRUE(seen.unpainted.empty()) << (seen.unpainted | std::views::join_with(std::string(", ")) | std::ranges::to<std::string>());
}
TEST(AccountsPage, OverSlideOverPortrait) {
  const Seen seen = opened_by_binding<spl::variant<Page>, SlideOverRoot>(400.0f, 800.0f, 2, false);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
  EXPECT_TRUE(seen.unpainted.empty()) << (seen.unpainted | std::views::join_with(std::string(", ")) | std::ranges::to<std::string>());
}
TEST(AccountsPage, OverSlideOverAtOnceLandscape) {
  const Seen seen = opened_by_binding<spl::variant<Page>, SlideOverRoot>(1280.0f, 800.0f, 2, true);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
  EXPECT_GT(seen.detail, 0.0f);
  EXPECT_TRUE(seen.unpainted.empty()) << (seen.unpainted | std::views::join_with(std::string(", ")) | std::ranges::to<std::string>());
}
TEST(AccountsPage, OverSlideOverAtOncePortrait) {
  const Seen seen = opened_by_binding<spl::variant<Page>, SlideOverRoot>(400.0f, 800.0f, 2, true);
  EXPECT_GT(seen.add, 0.0f);
  EXPECT_GT(seen.list, 0.0f);
  EXPECT_TRUE(seen.unpainted.empty()) << (seen.unpainted | std::views::join_with(std::string(", ")) | std::ranges::to<std::string>());
}

// On a screen that turns through two buffers: before the fix (only this
// frame's rects presented) and after it (the last present's said again).
TEST(AccountsPage, TwoBuffersBeforeFixLandscape) {
  remembered() = 0;
  const Seen seen = opened_by_binding<spl::variant<Page>, SlideOverRoot>(1280.0f, 800.0f, 2, true);
  remembered() = 2;
  EXPECT_FALSE(seen.unpainted.empty()) << (seen.unpainted | std::views::join_with(std::string(", ")) | std::ranges::to<std::string>());
}
TEST(AccountsPage, TwoBuffersBeforeFixPortrait) {
  remembered() = 0;
  const Seen seen = opened_by_binding<spl::variant<Page>, SlideOverRoot>(400.0f, 800.0f, 2, true);
  remembered() = 2;
  EXPECT_FALSE(seen.unpainted.empty()) << (seen.unpainted | std::views::join_with(std::string(", ")) | std::ranges::to<std::string>());
}
TEST(AccountsPage, TwoBuffersSlidBeforeFixPortrait) {
  remembered() = 0;
  const Seen seen = opened_by_binding<spl::variant<Page>, SlideOverRoot>(400.0f, 800.0f, 2, false);
  remembered() = 2;
  EXPECT_TRUE(seen.unpainted.empty()) << (seen.unpainted | std::views::join_with(std::string(", ")) | std::ranges::to<std::string>());
}
TEST(AccountsPage, TwoBuffersAfterFixLandscape) {
  remembered() = 2;
  const Seen seen = opened_by_binding<spl::variant<Page>, SlideOverRoot>(1280.0f, 800.0f, 2, true);
  remembered() = 0;
  EXPECT_TRUE(seen.unpainted.empty()) << (seen.unpainted | std::views::join_with(std::string(", ")) | std::ranges::to<std::string>());
}
TEST(AccountsPage, TwoBuffersAfterFixPortrait) {
  remembered() = 2;
  const Seen seen = opened_by_binding<spl::variant<Page>, SlideOverRoot>(400.0f, 800.0f, 2, true);
  remembered() = 0;
  EXPECT_TRUE(seen.unpainted.empty()) << (seen.unpainted | std::views::join_with(std::string(", ")) | std::ranges::to<std::string>());
}
