// Viewport state that follows a model key and a bound width description.
export module skiff.compose:views;

import std;
import skia;
import skiff.scene;
import skiff.model;
import skiff.bind;
import skiff.paint;
import :wiring;

export namespace skiff::compose {

// A view described by one model part and resolved against another model:
// a filtered list's keys and snapshots, with its source rows in the main
// model. Both arrive through binding; construction needs neither model.
template <class M, class Told, class Compute, class N> struct WithModel : N {
  // Its content's handlers at its own level (as Bound keeps them): a call
  // on this type took Node's deducing-this defaults over the content's own.
  using N::onKey;
  using N::onPointer;
  using N::onText;
  using N::onSemantic;
  Compute fCompute;
  const M* fModel = nullptr;
  std::optional<Told> fTold;
  model::Revision fRevision = 0;
  bool fDirty = true, fRead = false;
  bind::Refreshes<1> fRefreshes = bind::refreshes(bind::refreshFrom<WithModel, M>());
  WithModel(Compute compute, N node) : N(std::move(node)), fCompute(std::move(compute)) {}
  void read(const Told& told) {
    fTold = told;
    fDirty = true;
    render();
  }
  void refresh(const M& model) {
    if (fModel != &model) fDirty = true;
    fModel = &model;
    render();
  }
  void render() {
    if (!fModel || !fTold) return;
    if (fRead && !fDirty && fRevision == fModel->revision()) return;
    N::read(std::invoke(fCompute, *fModel, *fTold));
    fRevision = fModel->revision();
    fRead = true;
    fDirty = false;
  }
};

// The plate around a focusable field follows that field's focus. The
// field keeps its own geometry and input region inside the frame.
template <class N> struct FocusFrame : Box<N> {
  FocusFrame(Look look, N field) : Box<N>(std::move(look), std::move(field)) {}
  [[nodiscard]] bool wantsTick() const {
    return std::get<0>(this->fParts).focused() != this->selected();
  }
  void update(double) {
    const bool focused = std::get<0>(this->fParts).focused();
    if (focused != this->selected()) this->apply({.selected = focused});
  }
};

// Observe a press before its target handles it, for example to dismiss a
// popover when the press is outside it. The answer can edit the local model
// while the target still handles its normal press.
// Answering does not take the press from its target.
template <class E, class Ask, class N> struct OnCapture : N {
  // Its content's handlers at its own level (as Bound keeps them): a call
  // on this type took Node's deducing-this defaults over the content's own.
  using N::onKey;
  using N::onText;
  using N::onSemantic;
  using Answer = E;
  using Out = Union<OutOf<N>, model::Types<E>>;
  Ask fAsk;
  OnCapture(Ask ask, N node) : N(std::move(node)), fAsk(std::move(ask)) {}
  [[nodiscard]] bool acceptsInput() const { return true; }
  using N::onPointer;
  std::optional<E> onPointer(scene::phase::capture, const scene::pointer::down& press, scene::PointerReply& reply) {
    N::onPointer(scene::phase::capture{}, press, reply);
    return std::invoke(fAsk, std::as_const(static_cast<N&>(*this)), press, reply);
  }
  // Empty background has no child target; the observer is the target.
  std::optional<E> onPointer(scene::phase::target, const scene::pointer::down& press, scene::PointerReply& reply) {
    N::onPointer(scene::phase::target{}, press, reply);
    return std::invoke(fAsk, std::as_const(static_cast<N&>(*this)), press, reply);
  }
};
// Known-height rows retain the full scroll extent while only the viewport
// and its neighbouring screens have scene nodes. Direct jumps, wheel
// movement and restored offsets all select rows before their next layout.
struct VirtualRowsOptions {
  // Rows made or let go a step at a time: forty at once made a thousand
  // nodes in one frame (a sidebar of chats, its window resized).
  std::size_t step = 10;
  float minimum_view = 400.0f;
};
template <class Item, class Height, class N> struct VirtualRows : N {
  // Its content's handlers at its own level (as Bound keeps them): a call
  // on this type took Node's deducing-this defaults over the content's own.
  using N::onKey;
  using N::onPointer;
  using N::onText;
  using N::onSemantic;
  Height fHeight;
  VirtualRowsOptions fOptions;
  std::vector<Item> fItems;
  std::vector<float> fTops{0.0f};
  std::size_t fFrom = 0, fTo = 0;
  std::optional<float> fRequested;
  bool fHaveRows = false;
  // The height it was last shown at: what its rows are chosen for. Laid out
  // in a box with no height to speak of -- a parent measuring what it holds
  // with no limit, ten million tall -- its offset clamped to 0 there, it chose
  // the rows at its top, then the ones where it is in its own box: away from
  // its top, rows made again at every layout, every frame asking for the next
  // (the rooms list; 2,075 nodes made a frame).
  float fShownHeight = 0.0f;
  static constexpr float kNoLimit = 1.0e6f;
  [[nodiscard]] bool measuredWithoutLimit() const { return this->bounds().height() >= kNoLimit; }
  [[nodiscard]] float shownHeight() {
    if (!measuredWithoutLimit() && !this->bounds().isEmpty())
      fShownHeight = this->bounds().height();
    return fShownHeight;
  }
  VirtualRows(Height height, VirtualRowsOptions options, N node)
      : N(std::move(node)), fHeight(std::move(height)), fOptions(options) {
    fOptions.step = std::max(std::size_t{1}, fOptions.step);
    this->setHoldsInView(false);
    this->setStays(true);
  }
  void read(const std::vector<Item>& items) {
    fItems = items;
    // Where each row begins, and where the last ends: the heights summed.
    fTops.assign(1, 0.0f);
    std::transform_inclusive_scan(fItems.begin(), fItems.end(), std::back_inserter(fTops), std::plus{},
                                          [&](const Item& item) { return std::max(0.0f, static_cast<float>(std::invoke(fHeight, item))); }, 0.0f);
    // An offset asked for before the rows came (a list restored far down)
    // taken now; else the offset left where it is. Set again at every read --
    // the same rows told again as the model moved, the offset kept among it
    // -- the list was laid out anew at each, and away from its top asked for
    // frame after frame (the rooms list, 7 ms each).
    // A shorter list under a view far down it: the offset brought back to
    // its end, as it was by setting it.
    if (fRequested)
      N::setCurrent(*fRequested);
    else if (const float most = std::max(0.0f, fTops.back() - shownHeight()); fShownHeight > 0.0f && this->current() > most)
      N::setCurrent(most);
    showRows(true);
  }
  void setCurrent(float offset) {
    fRequested = std::max(0.0f, offset);
    N::setCurrent(*fRequested);
    showRows(false);
  }
  void scrollToStart() { setCurrent(0.0f); }
  bool showRows(bool changed) {
    const float shown = shownHeight();
    const float view = std::max(shown, fOptions.minimum_view);
    const float at = std::clamp(fRequested.value_or(this->current()), 0.0f, std::max(0.0f, fTops.back() - shown));
    const auto indexAt = [&](float y) {
      const auto next = std::upper_bound(fTops.begin(), fTops.end(), std::max(0.0f, y));
      return std::min(fItems.size(), static_cast<std::size_t>(next - fTops.begin() - 1));
    };
    const auto step = fOptions.step;
    const auto first = indexAt(at - view);
    const auto last = std::min(fItems.size(), indexAt(at + 2.0f * view) + 1);
    // What it holds still covers what is needed, and not by far: kept. Made
    // again at every row of slack -- a window dragged taller or shorter, the
    // view a pixel further -- the rows at its ends were let go and made anew
    // at every step the edge crossed.
    const bool covers = fHaveRows && fTo <= fItems.size() && fFrom <= first && fTo >= last && fTo - fFrom <= last - first + 4 * step;
    if (covers && !changed)
      return false;
    // The list changed under a range that still covers: that range, read
    // again; else one made for where the view is.
    const auto from = covers ? fFrom : first / step * step;
    const auto to = covers ? fTo : std::min(fItems.size(), std::max(from + step, (last + step - 1) / step * step));
    if (!changed && fHaveRows && from == fFrom && to == fTo) return false;
    const bool moved = !fHaveRows || from != fFrom || to != fTo;
    fHaveRows = true;
    fFrom = from;
    fTo = to;
    auto& rows = std::get<0>(this->fChildren);
    // Its padding laid out again by the rows where it moved (apply); the
    // rows, where any of them changed. Nothing changed, nothing laid out.
    rows.apply({.padding = {fTops[from], 0.0f, fTops.back() - fTops[to], 0.0f}});
    const bool remade = rows.read(std::vector<Item>(fItems.begin() + from, fItems.begin() + to));
    if (moved || remade)
      this->invalidateLayout();
    return moved || remade;
  }
  void layoutChildren() {
    // In a provisional box -- a parent sized by what it holds measuring it
    // first in the room it might have: only measured, its rows as they are.
    // Chosen for that box, they were made for it and made again for the
    // real one at every layout, every frame asking for the next.
    if (scene::work::provisionalDepth() > 0 || measuredWithoutLimit()) {
      // Its offset kept too: in a box that tall nothing scrolls, and the
      // view, clamped to its top there, read its rows from the top after.
      // Put back as it stood, gesture and all: set again by a jump, a wheel's
      // glide and a fling were stopped at every frame.
      if constexpr (requires(N &view) { view.restore(view.held()); }) {
        const auto was = N::held();
        N::layoutChildren();
        N::restore(was);
      } else {
        const float kept = fRequested.value_or(this->current());
        N::layoutChildren();
        if (this->current() != kept) {
          fRequested = kept;
          N::setCurrent(kept);
        }
      }
      return;
    }
    showRows(false);
    N::layoutChildren();
    fRequested.reset();
    // Layout may clamp the offset after a shorter list or viewport resize.
    if (showRows(false)) N::layoutChildren();
  }
  void update(double now) {
    N::update(now);
    showRows(false);
  }
};

// One pane at a time, as a phone shows them: which is up, and whether the
// window is one pane at a time at all (Paned). As it moves on, the node
// slides in from the right; coming back, from the left -- across its width.
struct Paned {
  bool on = false;
  int at = 0;
  friend bool operator==(const Paned&, const Paned&) = default;
};
template <class N> struct Slid : N {
  // Its content's handlers at its own level (as Bound keeps them): a call
  // on this type took Node's deducing-this defaults over the content's own.
  using N::onKey;
  using N::onPointer;
  using N::onText;
  using N::onSemantic;
  std::optional<Paned> fNow;
  float fFrom = 0.0f;
  paint::Tween fIn{1.0f, 240.0f, paint::movement::sweeping{}};
  explicit Slid(N node) : N(std::move(node)) {}
  void read(const Paned& now) {
    if (fNow && now.on && fNow->on && now.at != fNow->at) {
      fFrom = now.at > fNow->at ? 1.0f : -1.0f;
      fIn.jump(0.0f);
      fIn.setTarget(1.0f);
      scene::work::mark(this->fState.fId);
    }
    fNow = now;
    this->place();
  }
  [[nodiscard]] bool wantsTick() const {
    if constexpr (requires(const N& node) { node.wantsTick(); })
      return fIn.moving() || N::wantsTick();
    else
      return fIn.moving();
  }
  [[nodiscard]] bool settling() const { return fIn.moving(); }
  void update(double nowMs) {
    if constexpr (requires(N& node) { node.update(nowMs); })
      N::update(nowMs);
    if (fIn.step(nowMs))
      this->place();
  }
  void place() {
    const float shift = fNow && fNow->on ? (1.0f - fIn.value()) * this->bounds().width() * fFrom : 0.0f;
    this->apply({.shiftX = shift});
    this->markDamaged();
  }
};

// What lies under some layers drawn once, while anything over it moves (a
// dialog fading in or out), into pixels kept: each frame of the fade puts
// those down and draws only what is over them -- every frame of a fade
// repainted all of the window under its scrim, and blurred it again. Done,
// they are let go: the frame the fade ends on draws all of it. Not while
// what is under moves too -- a drawer sliding away as the dialog it opened
// fades in: kept as it was at the fade's first frame, it stood still, then
// was gone at once as the fade ended. Drawn as it is until it rests, and
// kept from then.
template <class Under, class Over> struct FrozenUnder : Box<Under, Over> {
  skia::Sp<skia::SkImage> fFrozen;
  skia::SkRect fAt = skia::SkRect::MakeEmpty();  // where it is on the device
  FrozenUnder(Look look, Under under, Over over) : Box<Under, Over>(std::move(look), std::move(under), std::move(over)) {}
  void draw(scene::Painting &painting, skia::SkCanvas *canvas, float alpha) {
    auto &under = std::get<0>(this->fParts);
    auto &over = std::get<1>(this->fParts);
    skia::SkMatrix inverse;
    if (!moving(over) || moving(under) || !canvas->getTotalMatrix().invert(&inverse)) {
      fFrozen = nullptr;
      scene::drawDefault(*this, painting, canvas, alpha);
      return;
    }
    if (!fFrozen) {
      const skia::SkRect device = canvas->getTotalMatrix().mapRect(this->fState.fBounds);
      const int width = std::max(1, static_cast<int>(std::ceil(device.width())));
      const int height = std::max(1, static_cast<int>(std::ceil(device.height())));
      skia::SkBitmap pixels;
      if (pixels.tryAllocN32Pixels(width, height)) {
        pixels.eraseColor(0);
        skia::SkCanvas into(pixels);
        into.translate(-device.fLeft, -device.fTop);
        into.concat(canvas->getTotalMatrix());
        scene::draw(under, painting, &into, alpha);
        fFrozen = pixels.asImage();
        fAt = skia::SkRect::MakeXYWH(device.fLeft, device.fTop, static_cast<float>(width), static_cast<float>(height));
      }
    }
    if (!fFrozen) {
      scene::drawDefault(*this, painting, canvas, alpha);
      return;
    }
    canvas->drawImageRect(fFrozen, inverse.mapRect(fAt), skia::SkSamplingOptions(skia::SkFilterMode::kNearest));
    scene::draw(over, painting, canvas, alpha);
  }

private:
  // Whether anything in a part moves: seen as the walks see it, through
  // whatever holds it.
  template <class Part> static bool moving(Part &part) {
    if constexpr (scene::kErasedWalks) {
      auto seen = scene::AnyNodeRef::of(part);
      return scene::walk::animating(seen);
    } else {
      return scene::walk::animating(part);
    }
  }
};

// A tap off a popup -- pressed and let go a few pixels apart at most, off
// its cards -- answered with `make()`: the popup closed by a tap, a drag
// over what is under it left alone. The layer N shows the popup as a node
// over the whole window whose parts are its cards (a panel, a menu): what a
// press is off is those parts, as they are laid out -- read as the walks
// see them, not by any type of theirs.
template <class Make, class N> struct TappedOff : N {
  // Its content's handlers at its own level (as Bound keeps them): a call
  // on this type took Node's deducing-this defaults over the content's own.
  using N::onKey;
  using N::onText;
  using N::onSemantic;
  using Answer = std::remove_cvref_t<std::invoke_result_t<Make &>>;
  Make fMake;
  std::optional<skia::SkPoint> fFrom;
  TappedOff(Make make, N node) : N(std::move(node)), fMake(std::move(make)) {}
  // While a card is up, the layer over the window takes a press itself
  // where no card is under it: a tap off the card is the layer's -- its
  // target -- and nothing under it is pressed too. Taking only what went
  // down through it, it heard nothing pressed beside it -- a room in the
  // list under a chat's menu: the menu stayed up (a tester's).
  [[nodiscard]] bool acceptsInput() const { return const_cast<TappedOff &>(*this).cards().shown; }
  using N::onPointer;
  void onPointer(scene::phase::capture, const scene::pointer::down &press, scene::PointerReply &) {
    const auto [shown, on] = this->cards(press.x, press.y);
    fFrom = shown && !on ? std::optional(skia::SkPoint::Make(press.x, press.y)) : std::nullopt;
  }
  std::optional<Answer> onPointer(scene::phase::capture, const scene::pointer::up &lift, scene::PointerReply &) {
    const auto from = std::exchange(fFrom, std::nullopt);
    if (!from || std::hypot(lift.x - from->fX, lift.y - from->fY) >= 8.0f)
      return std::nullopt;
    return std::invoke(fMake);
  }
  // Pressed where no card is: the layer the target, told so.
  void onPointer(scene::phase::target, const scene::pointer::down &press, scene::PointerReply &reply) {
    this->onPointer(scene::phase::capture{}, press, reply);
    reply.handle();
  }
  std::optional<Answer> onPointer(scene::phase::target, const scene::pointer::up &lift, scene::PointerReply &reply) {
    reply.handle();
    return this->onPointer(scene::phase::capture{}, lift, reply);
  }

private:
  // Whether a card is up, and whether a point is on one.
  struct seen {
    bool shown = false;
    bool on = false;
  };
  // A card is what is shown under the layer and does not cover it: what
  // covers the whole layer -- a popup over the window, a wrapper filling it
  // -- is looked through, however deep. Taken as two levels exactly (the
  // layer, its popups, their cards), a card put straight in the layer was
  // no card: the layer took no press, and a tap off the menu pressed the
  // room under it.
  seen cards(float x = -1.0f, float y = -1.0f) {
    seen out;
    const skia::SkRect whole = this->fState.fBounds;
    const auto look = [&](this const auto &self, auto &node) -> void {
      scene::detail::settle(node);  // its parts where they are
      scene::eachChild(node, [&](auto &part) {
        const scene::State &state = scene::stateOf(part);
        if (!state.fVisible)
          return;
        if (state.fBounds.contains(whole)) {
          self(part);
          return;
        }
        out.shown = true;
        out.on = out.on || state.fBounds.contains(x, y);
      });
    };
    look(static_cast<N &>(*this));
    return out;
  }
};

// A view's offset kept by the model: what it reads is where it is scrolled
// to (told again only where it moved there itself, a view made again --
// the window remade in another theme -- put back where it was); where it
// comes to rest after a scroll, it says so, `tell(offset)`, as a tick's
// press (its answer, delivered as a press is). N is a view with current()
// and setCurrent().
template <class Tell, class N> struct KeptScroll : N {
  // Its content's handlers at its own level (as Bound keeps them): a call
  // on this type took Node's deducing-this defaults over the content's own.
  using N::onKey;
  using N::onPointer;
  using N::onText;
  using N::onSemantic;
  using Answer = std::remove_cvref_t<std::invoke_result_t<Tell &, float>>;
  using Out = Union<OutOf<N>, model::Types<Answer>>;
  Tell fTell;
  float fTold = 0.0f;
  KeptScroll(Tell tell, N node) : N(std::move(node)), fTell(std::move(tell)) {}
  void read(float at) {
    if (at == fTold)
      return;
    fTold = at;
    this->setCurrent(at);
  }
  // What the view itself reads -- a page view's facts, told it by what
  // holds it -- kept: not hidden by the offset's read.
  template <class T>
    requires(!std::same_as<T, float> && requires(N &view, const T &value) { view.read(value); })
  void read(const T &value) {
    N::read(value);
  }
  [[nodiscard]] bool wantsTick() const {
    if constexpr (requires(const N &view) { view.wantsTick(); })
      return N::wantsTick() || this->current() != fTold;
    else
      return this->current() != fTold;
  }
  void update(double nowMs) {
    N::update(nowMs);
    if (!N::settling() && this->current() != fTold) {
      fTold = this->current();
      scene::pressLater(this->fState);
    }
  }
  Answer onPress() { return std::invoke(fTell, fTold); }
};

// Each list has its own offset. setCurrent retains the requested offset
// until the new contents are laid out, even when the old list was shorter.
// View is the view that scrolls: N itself, or a view under what binds it --
// found as the walks see it, marked where it is wrapped (Marked).
template <class Key, class N, class View = N> struct RememberedScroll : Box<N> {
  std::optional<Key> fKey;
  std::vector<std::pair<Key, float>> fPositions;
  explicit RememberedScroll(N node)
      : Box<N>(vbox(0.0f, {.fill = true}), std::move(node)) {}
  View& view() {
    View* found = nullptr;
    scene::forEachNode<View>(std::get<0>(this->fParts), [&](View& one) {
      if (found == nullptr)
        found = &one;
    });
    return *found;
  }
  const View& view() const { return const_cast<RememberedScroll&>(*this).view(); }
  float current() const { return view().current(); }
  float extent() const { return view().extent(); }
  void setCurrent(float offset) { view().setCurrent(offset); this->invalidateLayout(); }
  void scrollTo(float offset) { view().scrollTo(offset); this->invalidateLayout(); }
  void scrollToStart() { view().scrollToStart(); this->invalidateLayout(); }
  void read(const Key& key) {
    if (fKey && *fKey == key) return;
    if (fKey) {
      const auto old = std::ranges::find(fPositions, *fKey, &std::pair<Key, float>::first);
      if (old == fPositions.end()) fPositions.emplace_back(*fKey, this->current());
      else old->second = this->current();
    }
    fKey = key;
    const auto saved = std::ranges::find(fPositions, key, &std::pair<Key, float>::first);
    this->setCurrent(saved == fPositions.end() ? 0.0f : saved->second);
  }
};

// Search results start at their top for each new result generation. A
// refresh of the same generation preserves the reader's offset.
template <class Key, class N> struct RestartedScroll : N {
  // Its content's handlers at its own level (as Bound keeps them): a call
  // on this type took Node's deducing-this defaults over the content's own.
  using N::onKey;
  using N::onPointer;
  using N::onText;
  using N::onSemantic;
  std::optional<Key> fKey;
  explicit RestartedScroll(N node) : N(std::move(node)) {}
  void read(const Key& key) {
    if (fKey && *fKey == key) return;
    fKey = key;
    this->scrollToStart();
  }
};

// A column can fill a narrow window or retain its requested width within
// the limits of a wider one. This is geometry; the requested values are
// read from the model, not set on an application node by its holder.
struct WidthLimit {
  float wanted = 300.0f;
  float least = 240.0f;
  float share = 0.6f;
  bool whole = false;
  friend bool operator==(const WidthLimit&, const WidthLimit&) = default;
};
// Its width its own, not a share of its parent's: a node's own width taken
// off its relative axes; over held content, the wrapper's -- adopted first,
// so that what it holds keeps filling it. Taken off the content instead, as
// it was, the content of a held column lost its fill and was laid out 0
// wide: the side column's rows with no text, its space bar gone.
template <class N>
  requires std::derived_from<N, Held>
void ownWidth(N &over) {
  static_cast<Held &>(over).ownAxes(scene::axes::kX);
}
template <class N> void ownWidth(N &node) {
  node.apply({.relativeSize = node.fState.fRelativeSizeAxes.template without<scene::axis::x>()});
}
template <class N> struct ClampedWidth : N {
  // Its content's handlers at its own level (as Bound keeps them): a call
  // on this type took Node's deducing-this defaults over the content's own.
  using N::onKey;
  using N::onPointer;
  using N::onText;
  using N::onSemantic;
  WidthLimit fLimit;
  ClampedWidth(WidthLimit limit, N node) : N(std::move(node)), fLimit(limit) { ownWidth(static_cast<N &>(*this)); }
  void read(const WidthLimit& limit) {
    if (limit == fLimit) return;
    fLimit = limit;
    // Measured again from the box it is given next, not the room it had.
    fPass = 0;
    this->invalidateLayout();
  }
  // Clamped to the room it has: the widest box a layout pass gives it. A
  // column as wide as it lays it out twice -- in the room, then in its own
  // width -- and clamped to that second box, a share of its own width, it
  // came out narrower than the column it had made: the side 240 wide in a
  // column of 253, its colour stopping short of the edge beside it.
  void measure(const skia::SkRect& parent) {
    const std::uint64_t pass = scene::work::layoutPass();
    // Laid out with room for anything, to learn how wide it would be: no
    // window's width. Taken for one, the widest of the pass, a chat list that
    // fills a phone's window was ten million wide, its times and its counts
    // off the screen. One that takes all there is says so still, as wide as
    // it is given: told its wanted width instead, the column it is in was no
    // wider, and a phone's list left the right of the screen empty.
    constexpr float kNoWindow = 1.0e6f;
    if (parent.width() >= kNoWindow) {
      this->fState.fWidth = fLimit.whole ? parent.width() : std::max(fLimit.wanted, fLimit.least);
      return;
    }
    fRoom = fPass == pass ? std::max(fRoom, parent.width()) : parent.width();
    fPass = pass;
    this->fState.fWidth = fLimit.whole ? fRoom
        : std::clamp(fLimit.wanted, std::min(fLimit.least, fRoom), std::max(fLimit.least, fRoom * fLimit.share));
  }
  std::uint64_t fPass = 0;
  float fRoom = 0.0f;
};
} // namespace skiff::compose
