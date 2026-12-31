export module skiff.nodes.text;

import std;
import skia;
import skiff.paint;
import skiff.scene;

export namespace skiff::nodes {

// Quotes inside quotes, coloured as Telegram colours its peers (tdesktop's
// historyPeerNNameFg, in the order of Telegram's colour indices: red,
// orange, violet, green, sea, blue, pink): the first level in the quote's
// own colour, each deeper one in the next of these -- one the same as the
// level's own passed over.
inline constexpr std::array<skia::SkColor, 7> kQuoteColours{
    0xFFC03D33u, 0xFFCE671Bu, 0xFF8544D6u, 0xFF4FAD2Du, 0xFF2996ADu, 0xFF168ACDu, 0xFFCD4073u,
};
[[nodiscard]] inline skia::SkColor quoteLevelColour(skia::SkColor own, int depth) {
  if (depth <= 1) {
    return own;
  }
  std::size_t index = 0;
  for (int level = 2;; ++index) {
    const skia::SkColor next = kQuoteColours[index % kQuoteColours.size()];
    if ((next & 0x00FFFFFFu) == (own & 0x00FFFFFFu)) {
      continue;
    }
    if (level == depth) {
      return next;
    }
    ++level;
  }
}

using skiff::scene::TextLink;
using skiff::scene::TextStyled;

// What a text draws of the program's, by what it stands for: a pill's
// picture, and a picture in the line (a custom emoji). A type with static
// members, given as the text's template parameter: nothing is set while
// the program runs. These draw none.
struct NoPictures {
  static std::optional<skiff::scene::PillPicture> pill(std::string_view) { return std::nullopt; }
  static const skia::Sp<skia::SkImage> *picture(std::string_view) { return nullptr; }
};

// A pill's picture, as an avatar: the picture where there is one, over
// the gradient with the initials in white where there is not.
template <class P>
inline void drawPillPicture(const P &p, const skia::SkRect &disc, const skiff::scene::PillPicture &look, float alpha) {
  p.save();
  p.clipOval(disc);
  if (look.picture && *look.picture) {
    p.image(look.picture->get(), disc, alpha);
  } else {
    p.verticalGradient(disc, look.top, look.bottom, alpha);
    const float size = disc.width() * 0.4f;
    const float width = p.measure(look.initials, size, true);
    p.textIn(disc, look.initials, size, skia::colorSetARGB(255, 255, 255, 255), alpha, true,
             (disc.width() - width) * 0.5f);
  }
  p.restore();
}
// A pill's plate, as a mention is drawn in a message and in a field: a
// rounded plate in the pill's colour behind `width` of text at `x`, on the
// baseline `y`, and its picture at its start where it has one. The text
// over it is the caller's.
template <class P>
inline void drawPill(const P &p, float x, float y, float width, float size, skia::SkColor colour,
                     const std::optional<skiff::scene::PillPicture> &look, float alpha) {
  const float height = size * 1.5f;
  const skia::SkRect plate = skia::SkRect::MakeXYWH(x - 1.0f, y - size, width + 2.0f, height);
  p.fillRounded(plate, height * 0.5f, colour, 0.18f * alpha);
  if (look) {
    const float side = height - 4.0f;
    drawPillPicture(p, skia::SkRect::MakeXYWH(x + 1.0f, plate.fTop + 2.0f, side, side), *look, alpha);
  }
}

// Which text's selection is shown, of all of them: the last pressed.
// A selectable text pressed with the right button asks a menu for itself:
// skiff::scene::textMenusAsked.
inline std::uint64_t &textSelectionOwner() {
  static std::uint64_t owner = 0;
  return owner;
}

// A line of text, or a paragraph when wrapped. Sizes itself to what it
// draws, so a flow can lay it out without anyone measuring by hand.
//
// As CSS's text, by default: one line where it fits its parent, wrapped at
// the parent's width -- as wide as its widest line -- where it does not;
// never run past the parent's edge. setWrapped(true) always wraps,
// setWrapped(false) never does, setElided(true) keeps one line cut with an
// ellipsis; a text sized by its row (grow, or a share of the width) keeps
// one line, clipped, as that width is its row's to give.
// A text's pictures, whatever they are: asked as they would be, through the
// two functions they have. Erasure, outside a release build only.
struct AnyPictures {
  std::optional<skiff::scene::PillPicture> (*fPill)(std::string_view) = &NoPictures::pill;
  const skia::Sp<skia::SkImage> *(*fPicture)(std::string_view) = &NoPictures::picture;
  bool (*fAnimated)(std::string_view) = nullptr;
  double (*fWakeAt)(std::string_view) = nullptr;
  skiff::scene::Waiters *(*fPillWaiters)(std::string_view) = nullptr;
  skiff::scene::Waiters *(*fPictureWaiters)(std::string_view) = nullptr;
  template <class Pictures> [[nodiscard]] static AnyPictures of() {
    AnyPictures made{&Pictures::pill, &Pictures::picture};
    if constexpr (requires { Pictures::pillWaiters(std::string_view{}); })
      made.fPillWaiters = &Pictures::pillWaiters;
    if constexpr (requires { Pictures::pictureWaiters(std::string_view{}); })
      made.fPictureWaiters = &Pictures::pictureWaiters;
    if constexpr (requires { Pictures::animated(std::string_view{}); })
      made.fAnimated = &Pictures::animated;
    if constexpr (requires { Pictures::wakeAt(std::string_view{}); })
      made.fWakeAt = &Pictures::wakeAt;
    return made;
  }
  [[nodiscard]] double wakeAt(std::string_view target) const {
    return fWakeAt ? fWakeAt(target) : std::numeric_limits<double>::infinity();
  }
  [[nodiscard]] bool animated(std::string_view target) const { return fAnimated && fAnimated(target); }
  [[nodiscard]] skiff::scene::Waiters *pillWaiters(std::string_view target) const {
    return fPillWaiters ? fPillWaiters(target) : nullptr;
  }
  [[nodiscard]] skiff::scene::Waiters *pictureWaiters(std::string_view target) const {
    return fPictureWaiters ? fPictureWaiters(target) : nullptr;
  }
  [[nodiscard]] std::optional<skiff::scene::PillPicture> pill(std::string_view target) const { return fPill(target); }
  [[nodiscard]] const skia::Sp<skia::SkImage> *picture(std::string_view target) const { return fPicture(target); }
};

namespace internal {
template <class Pictures = NoPictures> class BasicText : public skiff::scene::Node {
public:
  // Its measure reads only the room across: laid out where that room still
  // holds it, it comes to the same (scene::detail::sizedApartFromBox).
  using MeasuresWithin = void;

public:
  using Link = TextLink;
  using Styled = TextStyled;

  BasicText(std::string text, float size, skia::SkColor colour, bool bold = false, bool selectable = false)
      : fText(std::move(text)), fSize(size), fColour(colour), fBold(bold), fSelectable(selectable) {}

  void setText(std::string text) {
    if (text == fText) {
      return;
    }
    fText = std::move(text);
    fMeasuredSize = -1.0f;
    fNaturalKnown = false;
    this->invalidateLayout();
  }
  void setColour(skia::SkColor colour) {
    if (colour == fColour) {
      return;
    }
    fColour = colour;
    this->markDamaged();
  }
  void setFontSize(float size) {
    if (size == fSize) {
      return;
    }
    fSize = size;
    fMeasuredSize = -1.0f;
    fNaturalKnown = false;
    this->invalidateLayout();
  }
  void setBold(bool bold) {
    if (bold == fBold) {
      return;
    }
    fBold = bold;
    fMeasuredSize = -1.0f;
    fNaturalKnown = false;
    this->invalidateLayout();
  }
  // Drawn in the monospace face, as code: each character as wide as the next.
  void setMonospace(bool monospace) {
    if (monospace == fMonospace) {
      return;
    }
    fMonospace = monospace;
    fMeasuredSize = -1.0f;
    fNaturalKnown = false;
    fWrappedRoom = -1.0f;
    this->invalidateLayout();
  }
  [[nodiscard]] const std::string &text() const noexcept { return fText; }

  // Selectable, as a message's text is: a drag across it selects, a double
  // press selects a word, Ctrl+A all of it, and Ctrl+C copies what is
  // selected through skiff::scene::setClipboardText(). The selection shows while
  // the text has the focus a press gives it.
  void setSelectable(bool selectable) {
    fSelectable = selectable;
    if (!selectable) {
      fAnchor = fCaret = 0;
    }
    this->markDamaged();
  }
  void setSelectionColour(skia::SkColor colour) {
    fSelectionColour = colour;
    this->markDamaged();
  }
  [[nodiscard]] bool selectable() const noexcept { return fSelectable; }

  void setStyles(std::vector<Styled> styles, skia::SkColor quote_colour) {
    fSpoilersShown = false;
    fStyles = std::move(styles);
    fQuoteColour = quote_colour;
    fWrappedRoom = -1.0f;  // a quote's lines wrap narrower: wrapped again
    this->markDamaged();
  }
  [[nodiscard]] const std::vector<Styled> &styles() const noexcept { return fStyles; }
  // How far down from its top the line an offset is on starts, as drawn.
  [[nodiscard]] float lineTopOf(std::size_t offset) const {
    float y = 0.0f;
    std::size_t index = 0;
    for (const auto &[start, line] : this->shownLines()) {
      if (offset < start + line.size() + 1) {
        return y;
      }
      y += this->lineHeightOf(index++);
    }
    return y;
  }
  // Whether a point in it is on a quoted stretch: for the program to act on
  // a press there (a reply's quote, to what it quotes).
  [[nodiscard]] bool quotedAt(float x, float y) const { return this->styleAt(this->offsetAt(x, y)).quote; }
  // The quote a point is on -- the outermost around it, where quotes are
  // inside quotes -- as its bytes in the text: which of a text's quotes was
  // pressed, not only that one was.
  [[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>> quoteAt(float x, float y) const {
    const std::size_t offset = this->offsetAt(x, y);
    std::optional<std::pair<std::size_t, std::size_t>> out;
    for (const Styled &one : fStyles) {
      if (one.quote && offset >= one.first && offset < one.last &&
          (!out || one.last - one.first > out->second - out->first)) {
        out = std::pair{one.first, one.last};
      }
    }
    return out;
  }
  [[nodiscard]] Styled styleAt(std::size_t offset) const {
    Styled out;
    for (const Styled &one : fStyles) {
      if (offset >= one.first && offset < one.last) {
        out.strong = out.strong || one.strong;
        out.emphasis = out.emphasis || one.emphasis;
        out.struck = out.struck || one.struck;
        out.code = out.code || one.code;
        out.quote = out.quote || one.quote;
        out.underline = out.underline || one.underline;
        out.spoiler = out.spoiler || one.spoiler;
        out.depth += one.quote ? 1 : 0;  // quotes inside quotes overlap
        out.marked = out.marked || one.marked;
        if (one.colour)
          out.colour = one.colour;
        if (one.background)
          out.background = one.background;
        if (one.scale != 1.0f)
          out.scale = one.scale;
      }
    }
    return out;
  }
  void setLinks(std::vector<Link> links, skia::SkColor colour) {
    fLinks = std::move(links);
    fLinkColour = colour;
    fHoveredLink.reset();
    this->markDamaged();
  }
  // A link under the pointer lights up, as a browser's does: repainted as the
  // pointer comes onto the text and leaves it, where it has links.
  [[nodiscard]] bool hoverChangesAppearance() const { return !fLinks.empty(); }
  [[nodiscard]] const std::vector<Link> &links() const noexcept { return fLinks; }
  // The link at an offset, if one is there.
  [[nodiscard]] const Link *linkAt(std::size_t offset) const {
    for (const Link &one : fLinks) {
      if (offset >= one.first && offset < one.last) {
        return &one;
      }
    }
    return nullptr;
  }
  // How wide its last line is, as drawn: what room it leaves at its end --
  // a message's time sits there when it fits.
  [[nodiscard]] float lastLineWidth() const {
    skia::SkFont *font = skiff::paint::defaultFont();
    if (font == nullptr) {
      return 0.0f;
    }
    const skiff::paint::Painter p(nullptr, *font, fMonospace);
    // As drawn (drawWithLinks): past its quote's indent, and each piece in
    // its own weight. Measured in the text's own alone, a quoted or bold
    // last line -- a heading, made bold -- was wider than it was said to
    // be, and what was put beside it (a message's time) stood over it.
    const auto lines = this->shownLines();
    if (lines.empty()) {
      return 0.0f;
    }
    const auto& [start, line] = lines.back();
    const std::size_t end = start + line.size();
    std::vector<std::size_t> cuts{start, end};
    for (const Link &one : fLinks) {
      if (one.last > start && one.first < end) {
        cuts.push_back(std::max(one.first, start));
        cuts.push_back(std::min(one.last, end));
      }
    }
    for (const Styled &one : fStyles) {
      if (one.last > start && one.first < end) {
        cuts.push_back(std::max(one.first, start));
        cuts.push_back(std::min(one.last, end));
      }
    }
    std::ranges::sort(cuts);
    cuts.erase(std::ranges::unique(cuts).begin(), cuts.end());
    float width = this->indentOf(start);
    const float size = this->lineSizeOf(lines.size() - 1);
    for (std::size_t i = 0; i + 1 < cuts.size(); ++i)
      width += p.measure(std::string(line.substr(cuts[i] - start, cuts[i + 1] - cuts[i])), size,
                         fBold || this->styleAt(cuts[i]).strong);
    return width;
  }
  [[nodiscard]] bool hasSelection() const noexcept { return fAnchor != fCaret; }
  [[nodiscard]] scene::ClipboardFragment copiedRange(std::size_t first, std::size_t last) const {
    std::vector<scene::ClipboardAtom> atoms;
    for (const auto& link : fLinks)
      if (link.picture && link.first >= first && link.last <= last)
        atoms.push_back({link.first - first, link.last - first, link.target,
                         link.plain.empty() ? std::string(":emoji:") : link.plain, true});
    return scene::clipboardFragment(fText.substr(first, last - first), std::move(atoms));
  }
  [[nodiscard]] scene::ClipboardFragment selectedFragment() const {
    return this->copiedRange(std::min(fAnchor, fCaret), std::max(fAnchor, fCaret));
  }
  [[nodiscard]] std::string selected() const {
    return this->selectedFragment().text;
  }
  [[nodiscard]] bool acceptsInput() const { return fSelectable; }
  [[nodiscard]] bool showsFocus() const { return false; }

  using Node::onPointer;
  void onPointer(skiff::scene::phase::target, const skiff::scene::pointer::down &at,
                 skiff::scene::PointerReply &reply) {
    if (!fSelectable) {
      return;
    }
    if (at.button == 3) {
      const std::size_t on = this->offsetAt(at.x, at.y);
      const Link *pressed_link = this->linkAt(on);
      std::optional<std::string> link;
      if (pressed_link && !pressed_link->target.empty()) {
        link = pressed_link->target;
      }
      const std::size_t low = std::min(fAnchor, fCaret), high = std::max(fAnchor, fCaret);
      const bool in_selection = textSelectionOwner() == fState.fId && low != high && on >= low && on <= high;
      // What its menu copies: the selection pressed in, else all of it --
      // all of it not selected for that, lit up blue at every right-click.
      // Not taken: what holds the text may have a menu of its own -- a
      // message's -- which the program puts first.
      auto copied = in_selection ? this->copiedRange(low, high) : this->copiedRange(0, fText.size());
      scene::clipboardCandidate() = copied;
      scene::textMenusAsked().push_back(scene::text_menu::of_text{std::move(copied.text), std::move(link)});
      return;
    }
    if (at.button != 1) {
      return;
    }
    const std::size_t at_offset = this->offsetAt(at.x, at.y);
    // A second press where the first was, soon: the word there.
    const auto now = std::chrono::steady_clock::now();
    if (now - fLastPress < std::chrono::milliseconds(400) && at_offset == fLastOffset) {
      this->selectWordAt(at_offset);
      this->publishSelection();
      fLastPress = {};
      this->markDamaged();
      return;
    }
    fLastPress = now;
    fLastOffset = at_offset;
    fAnchor = fCaret = at_offset;
    fPressX = at.x;
    fPressY = at.y;
    // The selection shown is this one's from now: one text's at a time.
    textSelectionOwner() = fState.fId;
    skiff::scene::selectedText().clear();
    // Not taken yet: a scrolled list around this may take a press that
    // moves at once as a scroll. A move that reaches this selects, and the
    // pointer is taken then.
    fPressed = true;
    this->markDamaged();
  }
  void onPointer(skiff::scene::phase::target, const skiff::scene::pointer::move &at,
                 skiff::scene::PointerReply &reply) {
    // Which link the pointer is on: repainted where that changes.
    if (!fLinks.empty()) {
      const Link *link = this->linkAt(this->offsetAt(at.x, at.y));
      const std::optional<std::size_t> hovered =
          link != nullptr && !link->pill && !link->picture
              ? std::optional<std::size_t>(static_cast<std::size_t>(link - fLinks.data()))
              : std::nullopt;
      if (hovered != fHoveredLink) {
        fHoveredLink = hovered;
        this->markDamaged();
      }
    }
    // A selection is begun by a press held still a moment first, where the
    // pointer moves up or down at once -- that is a scroll, which what holds
    // this takes. Across, it is a selection at once, as a mouse drags over
    // words: made to wait, a drag over a message's text selected nothing.
    // The release went elsewhere -- another scene, past the window: the
    // press is over, not a drag to follow the pointer on.
    if (!skiff::scene::pointerHeld()) {
      fPressed = false;
      if (fDragging) {
        fDragging = false;
        reply.releasePointer();
      }
      return;
    }
    if (fPressed && !fDragging) {
      const bool across = std::abs(at.x - fPressX) >= std::abs(at.y - fPressY);
      if (!across && std::chrono::steady_clock::now() - fLastPress < std::chrono::milliseconds(250)) {
        return;
      }
      fDragging = true;
      reply.capturePointer();
    }
    if (!fDragging) {
      return;
    }
    fDragX = at.x;
    fDragY = at.y;
    fCaret = this->offsetAt(at.x, at.y);
    this->takePillsWhole();
    this->publishSelection();
    this->markDamaged();
    reply.handle();
  }
  // Dragged past a scrolling view's edge, the text moves under a pointer
  // held still: the selection follows it, as a move would.
  void update(double) {
    if constexpr (requires { fPictures.animated(std::string_view{}); }) {
      std::vector<std::uint32_t> ids;
      for (const auto& link : fLinks)
        if (link.picture) {
          const auto* picture = fPictures.picture(link.target);
          ids.push_back(picture && *picture ? (*picture)->uniqueID() : 0);
        }
      if (ids != fPictureIds) {
        fPictureIds = std::move(ids);
        this->markDamaged();
      }
    }
    if (!fDragging) {
      return;
    }
    const std::size_t now = this->offsetAt(fDragX, fDragY);
    if (now != fCaret) {
      fCaret = now;
      this->takePillsWhole();
      this->publishSelection();
      this->markDamaged();
    }
  }
  [[nodiscard]] double wakeAt() const {
    double next = std::numeric_limits<double>::infinity();
    if constexpr (requires { fPictures.wakeAt(std::string_view{}); })
      for (const auto& link : fLinks)
        if (link.picture)
          next = std::min(next, fPictures.wakeAt(link.target));
    return next;
  }
  [[nodiscard]] bool wantsTick() const {
    if (fDragging)
      return true;
    if constexpr (requires { fPictures.animated(std::string_view{}); })
      for (const auto& link : fLinks)
        if (link.picture) {
          const auto* picture = fPictures.picture(link.target);
          if (!picture || !*picture || fPictures.animated(link.target))
            return true;
        }
    return false;
  }
  void onPointer(skiff::scene::phase::target, const skiff::scene::pointer::up &release,
                 skiff::scene::PointerReply &reply) {
    // Pressed and let go without selecting: a link there is opened; else a
    // click, for what holds the text -- a quoted stretch in a message goes
    // to what it quotes. A selectable text took every press, and a click on
    // it reached nothing above.
    if (fPressed && !fDragging) {
      // A spoiler pressed: its text shown -- all of them, as Telegram's.
      if (!fSpoilersShown && this->styleAt(fLastOffset).spoiler) {
        fPressed = false;
        fSpoilersShown = true;
        this->markDamaged();
        reply.handle();
        return;
      }
      if (const Link *link = this->linkAt(fLastOffset)) {
        fPressed = false;
        if (!link->picture)
          skiff::scene::openLink(link->target);
        reply.handle();
        return;
      }
      if (fState.fBounds.contains(release.x, release.y)) {
        reply.fClickAbove = skia::SkPoint::Make(release.x, release.y);
      }
    }
    fPressed = false;
    if (fDragging) {
      fDragging = false;
      reply.releasePointer();
    }
  }
  void onPointer(skiff::scene::phase::target, const skiff::scene::pointer::cancel &,
                 skiff::scene::PointerReply &reply) {
    fPressed = false;
    if (fDragging) {
      fDragging = false;
      reply.releasePointer();
    }
  }

  using Node::onKey;
  void onKey(skiff::scene::phase::target, const skiff::scene::key::down &press, skiff::scene::Reply &reply) {
    namespace keys = skiff::scene::keys;
    if (!fSelectable || !press.modifiers.has<skiff::scene::modifier::control>()) {
      return;
    }
    if (press.key == keys::kC && this->hasSelection()) {
      scene::clipboardCandidate() = this->copiedRange(std::min(fAnchor, fCaret), std::max(fAnchor, fCaret));
      skiff::scene::setClipboardText(this->selected());
      reply.handle();
    } else if (press.key == keys::kA) {
      fAnchor = 0;
      fCaret = fText.size();
      this->publishSelection();
      this->markDamaged();
      reply.handle();
    }
  }
  [[nodiscard]] float lineHeight() const {
    return fSize * (std::ranges::any_of(fLinks, [](const Link& link) { return link.pill; }) ? 1.5f : 1.25f);
  }
  // A wrapped line's size and height: its run's scale of the text's (a
  // heading's), as it was wrapped; the text's own where nothing is scaled.
  [[nodiscard]] float lineSizeOf(std::size_t index) const {
    return fSize * (index < fLineScales.size() ? fLineScales[index] : 1.0f);
  }
  [[nodiscard]] float lineHeightOf(std::size_t index) const {
    return this->lineHeight() * (index < fLineScales.size() ? fLineScales[index] : 1.0f);
  }
  // Whether any of it is drawn at a size of its own.
  [[nodiscard]] bool scaled() const {
    return std::ranges::any_of(fStyles, [](const Styled& one) { return one.scale != 1.0f; });
  }
  // A link's picture -- a custom emoji's, in place of its range -- as the
  // text's Pictures have it; none where they have none yet: waited for then,
  // as where the text draws itself. Asked by what shows a text without
  // drawing it (skiff.mirror).
  [[nodiscard]] const skia::SkImage *pictureOf(const Link &link) const {
    const skia::Sp<skia::SkImage> *picture = fPictures.picture(link.target);
    if (picture != nullptr && *picture)
      return picture->get();
    waitFor(pictureWaitersOf(link.target));
    return nullptr;
  }
  // A pill's face, as the text's Pictures say; its picture waited for.
  [[nodiscard]] std::optional<skiff::scene::PillPicture> pillOf(const Link &link) const {
    const auto look = fPictures.pill(link.target);
    if (look && !(look->picture && *look->picture))
      waitFor(pillWaitersOf(link.target));
    return look;
  }
  [[nodiscard]] float fontSize() const noexcept { return fSize; }
  [[nodiscard]] skia::SkColor colour() const noexcept { return fColour; }
  [[nodiscard]] bool bold() const noexcept { return fBold; }
  [[nodiscard]] skiff::scene::Look look() const {
    return skiff::scene::look::words{.text = fText,
                                     .size = fSize,
                                     .colour = fColour,
                                     .bold = fBold,
                                     .styles = fStyles,
                                     .links = fLinks,
                                     .linkColour = fLinkColour,
                                     .quoteColour = fQuoteColour,
                                     .wrapped = fWrapChoice,
                                     .elided = fElided,
                                     .monospace = fMonospace,
                                     .selectable = fSelectable};
  }

  // Cut to this width instead of sizing to the text.
  void setMaxWidth(float width) {
    if (width == fState.fMaxWidth) {
      return;
    }
    fState.fMaxWidth = width;
    fMeasuredSize = -1.0f;
    this->invalidateLayout();
  }
  // Wrapped, as wide as its widest line rather than all the room it wraps
  // in: a message's bubble is as wide as what it says.
  void setShrinksToLines(bool shrinks) {
    if (shrinks == fShrinks) {
      return;
    }
    fShrinks = shrinks;
    fMeasuredSize = -1.0f;
    this->invalidateLayout();
  }
  // Broken across lines at spaces instead of running past the width --
  // always, or (false) never; by default, where it does not fit.
  void setWrapped(bool wrapped) {
    fWrapChoice = wrapped;
    if (wrapped == fWrapped) {
      return;
    }
    fWrapped = wrapped;
    fMeasuredSize = -1.0f;
    this->invalidateLayout();
  }
  // Ends in an ellipsis when it does not fit, rather than stopping
  // mid-glyph. Ignored when wrapped.
  void setElided(bool elided) {
    if (elided == fElided) {
      return;
    }
    fElided = elided;
    // Cut where it runs out of room, it gives way in a row that has too
    // little: it is shown with its ellipsis rather than past the row's end.
    if (elided) {
      fState.fShrinkAxes = skiff::scene::axes::kX;
    } else {
      fState.fShrinkAxes = skiff::scene::axes::kNone;
    }
    this->markDamaged();
  }

  static void setFont(skia::SkFont *font) {
    skiff::paint::defaultFont() = font;
  }

  void applyNodeStyle(const skiff::scene::Style &style, bool active) {
    if (!active && !fNodeStyleActive) {
      return;
    }
    if (active && !fNodeStyleActive) {
      fBaseSize = fSize;
      fBaseColour = fColour;
      fBaseBold = fBold;
    }
    const float size = active ? style.fontSize.value_or(fBaseSize) : fBaseSize;
    const skia::SkColor colour =
        active ? style.colour.value_or(fBaseColour) : fBaseColour;
    const bool bold = active ? style.fontBold.value_or(fBaseBold) : fBaseBold;
    if (size != fSize || bold != fBold) {
      fSize = size;
      fBold = bold;
      fMeasuredSize = -1.0f;
      fNaturalKnown = false;
      this->invalidateLayout();
    }
    if (colour != fColour) {
      fColour = colour;
      this->markDamaged();
    }
    fNodeStyleActive = active;
  }

  // A width given from outside -- a label's column, as CSS's width -- and
  // not one this wrote (its glyphs', or the room it wrapped in): kept, the
  // text wrapped within it rather than the width sized to the text.
  [[nodiscard]] float givenWidth() const {
    const skiff::scene::State &state = fState;
    if (state.fWidth <= 0.0f || state.fWidth == fWroteWidth || state.fGrowAxes.has<skiff::scene::axis::x>() ||
        state.fRelativeSizeAxes.has<skiff::scene::axis::x>()) {
      return 0.0f;
    }
    return state.fWidth;
  }

  void measure(const skia::SkRect &parent) {
    skiff::scene::State &state = fState;
    const float given = this->givenWidth();
    // Wrapped or not as it fits, where nothing chose: as CSS's text.
    const bool automatic = !fWrapChoice && !fElided && !state.fGrowAxes.has<skiff::scene::axis::x>() &&
                           !state.fRelativeSizeAxes.has<skiff::scene::axis::x>();
    if (fMeasuredSize == fSize && !fWrapped && !automatic) {
      // Measured at this size, and the text has not changed -- but cut at
      // the room it has now, where that is what it is cut at.
      if (fElided) {
        this->sizeOnOneLine(parent);
      }
      return;
    }
    skia::SkFont *font = skiff::paint::defaultFont();
    if (font == nullptr) {
      return;
    }
    const skiff::paint::Painter p(nullptr, *font, fMonospace);
    // Its width on one line: measured again only as the text or size change.
    if (!fNaturalKnown) {
      fNatural = p.measure(fText, fSize, fBold);
      fNaturalKnown = true;
    }
    if (automatic) {
      const float room = given > 0.0f              ? given
                         : state.fMaxWidth > 0.0f ? state.fMaxWidth
                                                  : parent.width() - state.fMargin.totalX();
      const bool wrap = room > 0.0f && (fNatural > room + 0.5f || this->scaled());
      if (wrap != fWrapped) {
        fWrapped = wrap;
        // Wrapped: at its parent's width, not at the one-line width it had
        // (which would wrap it at its own length, one line past the edge).
        // Given a width, wrapped within that, which stays as it is.
        fWrapsToParent = wrap && given <= 0.0f;
        fWrappedRoom = -1.0f;
        fMeasuredSize = -1.0f;
        if (wrap) {
          fShrinks = given <= 0.0f;  // as wide as its widest line, not the parent
        }
      } else if (!wrap && fMeasuredSize == fSize) {
        return;
      }
    }
    if (fWrapped) {
      const float room = this->roomFor(parent);
      // Wrapped at this width already, the text and size as they were: its
      // lines stand. Measuring them again is what a long list cannot pay
      // for at every frame.
      if (fMeasuredSize == fSize && room == fWrappedRoom) {
        return;
      }
      fWrappedRoom = room;
      // Where some of it is quoted, every line wraps as narrow as a quoted
      // one, which stands in by kQuoteIndent past its bar.
      // As narrow as the deepest quote's lines: a bar for each level.
      int deepest = 0;
      for (const Styled &one : fStyles) {
        if (one.quote) {
          deepest = std::max(deepest, this->styleAt(one.first).depth);
        }
      }
      const float indent = kQuoteIndent * static_cast<float>(deepest) + (deepest > 0 ? kQuoteRight : 0.0f);
      fLineScales.clear();
      if (!this->scaled()) {
        fLines = p.wrap(fText, room - indent, fSize, fBold);
      } else {
        // A paragraph at a time, each at its own size: a heading's lines are
        // its own, so a paragraph's size is its first character's.
        fLines.clear();
        for (std::size_t from = 0;;) {
          const std::size_t end = std::min(fText.find('\n', from), fText.size());
          const Styled at = this->styleAt(from);
          auto pieces = p.wrap(fText.substr(from, end - from), room - indent, fSize * at.scale, fBold || at.strong);
          if (pieces.empty())
            pieces.emplace_back();
          for (std::string &one : pieces) {
            fLines.push_back(std::move(one));
            fLineScales.push_back(at.scale);
          }
          if (end >= fText.size())
            break;
          from = end + 1;
        }
      }
      state.fHeight = 0.0f;
      for (std::size_t i = 0; i < std::max<std::size_t>(1, fLines.size()); ++i)
        state.fHeight += this->lineHeightOf(i);
      // Its width is the room it wraps in -- unless that width is its
      // parent's to give, as a share of the parent's width, or its glyphs'.
      // One given no width at all keeps taking the parent's: the width
      // written here is not one it was given.
      if (!state.fGrowAxes.has<skiff::scene::axis::x>() &&
          !state.fRelativeSizeAxes.has<skiff::scene::axis::x>() &&
          (fWrapsToParent || state.fWidth <= 0.0f)) {
        fWrapsToParent = true;
        state.fWidth = room;
        if (fShrinks) {
          float widest = 0.0f;
          for (std::size_t i = 0; i < fLines.size(); ++i) {
            widest = std::max(widest, p.measure(fLines[i], this->lineSizeOf(i), fBold || (!fLineScales.empty() && fLineScales[i] != 1.0f)));
          }
          state.fWidth = std::min(room, std::ceil(widest + indent) + 1.0f);
        }
        fWroteWidth = state.fWidth;
      }
      // Across more than a line, at a room short of its largest width: the
      // room cut it (wrapped at its largest width, a wider room changes nothing).
      state.fCutOwn = fLines.size() > 1 && !(state.fMaxWidth > 0.0f && room >= state.fMaxWidth - 0.5f);
      fMeasuredSize = fSize;
      return;
    }
    state.fCutOwn = false;
    if (given <= 0.0f) {
      this->sizeOnOneLine(parent);
    }
    state.fHeight = this->lineHeight();
    fMeasuredSize = fSize;
  }
  // Its width with room enough -- what a layout in a room of 1e7 comes to --
  // where that is its glyphs' on one line, within its largest width: what
  // the compiled layout asks of it for the box it is in, sized by what it
  // holds, without laying it out twice (in that room, then in its own).
  // Below 0 where only a layout says: wrapped by choice, scaled, given a
  // width, a share of its parent, or wrapping past its largest width.
  [[nodiscard]] float naturalWidth() {
    const skiff::scene::State &state = fState;
    if (fWrapChoice || this->scaled() || this->givenWidth() > 0.0f || state.fGrowAxes.has<skiff::scene::axis::x>() ||
        state.fRelativeSizeAxes.has<skiff::scene::axis::x>())
      return -1.0f;
    if (!fNaturalKnown) {
      skia::SkFont *font = skiff::paint::defaultFont();
      if (font == nullptr)
        return -1.0f;
      const skiff::paint::Painter p(nullptr, *font, fMonospace);
      fNatural = p.measure(fText, fSize, fBold);
      fNaturalKnown = true;
    }
    const float most = state.fMaxWidth > 0.0f ? state.fMaxWidth : std::numeric_limits<float>::infinity();
    if (!fElided && fNatural > most + 0.5f)
      return -1.0f;
    return std::min(most, fNatural);
  }
  // On one line: as wide as its glyphs, within its largest width. Sized by
  // its flow or parent, it clips to the width it was given rather than
  // replacing that width with the glyphs'. Elided, it is cut at the room
  // its parent has too: a sender's name cut at the bubble's widest stood
  // out of a bubble in a chat narrower than that, by as much.
  void sizeOnOneLine(const skia::SkRect &parent) {
    skiff::scene::State &state = fState;
    if (state.fGrowAxes.has<skiff::scene::axis::x>() || state.fRelativeSizeAxes.has<skiff::scene::axis::x>()) {
      return;
    }
    float width = state.fMaxWidth > 0.0f ? std::min(state.fMaxWidth, fNatural) : fNatural;
    if (fElided && parent.width() > 0.0f) {
      width = std::min(width, std::max(0.0f, parent.width() - state.fMargin.totalX()));
    }
    state.fWidth = width;
    fWroteWidth = width;
    // Cut short of what its largest width leaves of its glyphs: the room cut it.
    state.fCutOwn = width + 0.5f < (state.fMaxWidth > 0.0f ? std::min(state.fMaxWidth, fNatural) : fNatural);
  }

  template <class P> void drawSelf(P &given, float alpha) {
    const skiff::scene::State &state = fState;
    if (fText.empty()) {
      return;
    }
    // In the monospace face where it is code.
    const P p = given.monospaced(fMonospace);
    p.save();
    const skia::SkRect &bounds = state.fBounds;
    if (fWrapped && !fStyles.empty()) {
      this->drawQuotes(p, alpha);
    }
    this->drawSelection(p, alpha);
    if (fWrapped) {
      float y = bounds.fTop + fSize;
      if (fLinks.empty() && fStyles.empty()) {
        for (const std::string &line : fLines) {
          p.text(line, bounds.fLeft, y, fSize, fColour, alpha, fBold);
          y += this->lineHeight();
        }
      } else {
        float top = bounds.fTop;
        std::size_t index = 0;
        for (const auto &[start, line] : this->shownLines()) {
          this->drawWithLinks(p, start, line, bounds.fLeft, top + this->lineSizeOf(index), alpha, index);
          top += this->lineHeightOf(index++);
        }
      }
      p.restore();
      return;
    }
    if (state.fMaxWidth > 0.0f || state.fGrowAxes.has<skiff::scene::axis::x>() ||
        state.fRelativeSizeAxes.has<skiff::scene::axis::x>()) {
      p.clipRect(bounds);
    }
    // The baseline sits at the top plus the ascent share of the line box.
    if (!fLinks.empty() || !fStyles.empty()) {
      const float baseline = bounds.fTop + fSize;
      const std::string shown = fElided ? p.elide(fText, bounds.width(), fSize, fBold) : fText;
      if (shown == fText) {
        this->drawWithLinks(p, 0, fText, bounds.fLeft, baseline, alpha);
      } else {
        constexpr std::string_view ellipsis = "\u2026";
        std::size_t end = shown.empty() ? 0 : shown.size() - ellipsis.size();
        // An elision must not replace part of a picture or pill with an
        // ellipsis that would then inherit that object's span.
        for (const Link& link : fLinks)
          if ((link.picture || link.pill) && link.first < end && end < link.last)
            end = link.first;
        const float x = this->drawWithLinks(p, 0, std::string_view(fText).substr(0, end), bounds.fLeft, baseline, alpha);
        if (!shown.empty()) p.text(std::string(ellipsis), x, baseline, fSize, fColour, alpha, fBold);
      }
    } else if (fElided) {
      p.textElided(fText, bounds.fLeft, bounds.fTop + fSize, bounds.width(),
                   fSize, fColour, alpha, fBold);
    } else {
      p.text(fText, bounds.fLeft, bounds.fTop + fSize, fSize, fColour, alpha,
             fBold);
    }
    p.restore();
  }

private:
  // Where each shown line starts in the text: the wrapped lines are its
  // pieces, in order.
  [[nodiscard]] std::vector<std::pair<std::size_t, std::string_view>> shownLines() const {
    std::vector<std::pair<std::size_t, std::string_view>> out;
    if (!fWrapped) {
      out.emplace_back(0, fText);
      return out;
    }
    std::size_t from = 0;
    for (const std::string &line : fLines) {
      const std::size_t at = fText.find(line, from);
      const std::size_t start = at == std::string::npos ? from : at;
      out.emplace_back(start, std::string_view(fText).substr(start, line.size()));
      from = start + line.size();
    }
    return out;
  }
  // The offset in the text nearest a point: its line, then the character
  // boundary nearest across it.
  [[nodiscard]] std::size_t offsetAt(float x, float y) const {
    skia::SkFont *font = skiff::paint::defaultFont();
    const auto lines = this->shownLines();
    if (font == nullptr || lines.empty()) {
      return 0;
    }
    const skiff::paint::Painter p(nullptr, *font, fMonospace);
    const skia::SkRect &bounds = fState.fBounds;
    std::size_t index = 0;
    for (float top = bounds.fTop + this->lineHeightOf(0); index + 1 < lines.size() && y >= top;)
      top += this->lineHeightOf(++index);
    const auto [start, line] = lines[index];
    const float size = this->lineSizeOf(index);
    const float into = x - bounds.fLeft - this->indentOf(start);
    // The character boundaries, and among them the one nearest: found by
    // halving, the width up to a boundary growing with it -- measuring up to
    // every boundary made a long line's every move of a selecting drag cost
    // its length squared.
    std::vector<std::size_t> cuts{0};
    for (std::size_t i = 1; i <= line.size(); ++i) {
      if (i == line.size() || (static_cast<unsigned char>(line[i]) & 0xC0) != 0x80) {
        cuts.push_back(i);
      }
    }
    const auto widthTo = [&](std::size_t cut) {
      return cut == 0 ? 0.0f : p.measure(std::string(line.substr(0, cut)), size, fBold);
    };
    std::size_t low = 0, high = cuts.size() - 1;
    while (low < high) {
      const std::size_t middle = (low + high) / 2;
      if (widthTo(cuts[middle]) < into) {
        low = middle + 1;
      } else {
        high = middle;
      }
    }
    // The first boundary at or past the point, or the one before it: the
    // nearer.
    std::size_t best = cuts[low];
    if (low > 0 && std::abs(widthTo(cuts[low - 1]) - into) <= std::abs(widthTo(cuts[low]) - into)) {
      best = cuts[low - 1];
    }
    return start + best;
  }
  void selectWordAt(std::size_t at) {
    const auto wordy = [](unsigned char c) { return c >= 0x80 || std::isalnum(c) || c == '_'; };
    std::size_t from = std::min(at, fText.size());
    std::size_t to = from;
    while (from > 0 && wordy(static_cast<unsigned char>(fText[from - 1]))) {
      --from;
    }
    while (to < fText.size() && wordy(static_cast<unsigned char>(fText[to]))) {
      ++to;
    }
    fAnchor = from;
    fCaret = to;
    this->takePillsWhole();
  }
  // A pill -- a mention, a room -- is selected whole or not at all: an end
  // of the selection inside one goes to the pill's end that takes it in.
  void takePillsWhole() {
    const bool forward = fCaret >= fAnchor;
    for (const Link &one : fLinks) {
      if (!one.pill && !one.picture) {
        continue;
      }
      const auto inside = [&](std::size_t at) { return at > one.first && at < one.last; };
      if (inside(fAnchor)) {
        fAnchor = forward ? one.first : one.last;
      }
      if (inside(fCaret)) {
        fCaret = forward ? one.last : one.first;
      }
    }
  }
  // Behind the selected part of each line, a plate in the selection's colour.
  // What is selected, said to the scene: this is the text showing it.
  void publishSelection() const {
    if (textSelectionOwner() == fState.fId) {
      auto copied = this->copiedRange(std::min(fAnchor, fCaret), std::max(fAnchor, fCaret));
      skiff::scene::selectedText() = copied.text;
      skiff::scene::clipboardCandidate() = std::move(copied);
    }
  }
  template <class P> void drawSelection(const P &p, float alpha) const {
    // The last text pressed shows its selection -- whether or not it has the
    // keyboard's focus: a selectable text does not take it on a press, and
    // required, no selection was ever drawn.
    if (!fSelectable || fAnchor == fCaret || textSelectionOwner() != fState.fId) {
      return;
    }
    const std::size_t low = std::min(fAnchor, fCaret), high = std::max(fAnchor, fCaret);
    const skia::SkRect &bounds = fState.fBounds;
    float top = bounds.fTop;
    std::size_t index = 0;
    for (const auto &[start, line] : this->shownLines()) {
      const std::size_t end = start + line.size();
      const float size = this->lineSizeOf(index);
      const float lineHeight = this->lineHeightOf(index++);
      if (high > start && low < end) {
        const std::size_t a = std::max(low, start) - start, b = std::min(high, end) - start;
        const float left = p.measure(std::string(line.substr(0, a)), size, fBold);
        const float right = p.measure(std::string(line.substr(0, b)), size, fBold);
        const float from = bounds.fLeft + this->indentOf(start);
        p.fillRect(skia::SkRect::MakeLTRB(from + left, top, from + right, top + lineHeight), fSelectionColour, alpha);
      }
      top += lineHeight;
    }
  }

  // A picture it draws, not here yet: the text waits for it with the rest
  // waiting on where it comes from (Pictures::pillWaiters and
  // pictureWaiters, where it has them), and is drawn again as it comes --
  // nothing polls for it.
  [[nodiscard]] skiff::scene::Waiters *pillWaitersOf(std::string_view target) const {
    if constexpr (requires { fPictures.pillWaiters(target); })
      return fPictures.pillWaiters(target);
    else
      return nullptr;
  }
  [[nodiscard]] skiff::scene::Waiters *pictureWaitersOf(std::string_view target) const {
    if constexpr (requires { fPictures.pictureWaiters(target); })
      return fPictures.pictureWaiters(target);
    else
      return nullptr;
  }
  void waitFor(skiff::scene::Waiters *waiters) const {
    if (waiters)
      waiters->wait(fState.fId);
  }
  // A line in pieces: plain in the text's colour, links in theirs and
  // underlined.
  template <class P>
  float drawWithLinks(const P &p, std::size_t start, std::string_view line, float x, float y, float alpha, std::size_t index = 0) const {
    // The line's own size and height: a heading's, or the text's.
    const float size = this->lineSizeOf(index);
    const float lineHeight = this->lineHeightOf(index);
    const std::size_t end = start + line.size();
    std::vector<std::size_t> cuts{start, end};
    for (const Link &one : fLinks) {
      if (one.last > start && one.first < end) {
        cuts.push_back(std::max(one.first, start));
        cuts.push_back(std::min(one.last, end));
      }
    }
    for (const Styled &one : fStyles) {
      if (one.last > start && one.first < end) {
        cuts.push_back(std::max(one.first, start));
        cuts.push_back(std::min(one.last, end));
      }
    }
    std::ranges::sort(cuts);
    cuts.erase(std::ranges::unique(cuts).begin(), cuts.end());
    float at = x + this->indentOf(start);
    for (std::size_t i = 0; i + 1 < cuts.size(); ++i) {
      const std::string piece(line.substr(cuts[i] - start, cuts[i + 1] - cuts[i]));
      const Link *link = this->linkAt(cuts[i]);
      const bool linked = link != nullptr;
      const Styled style = this->styleAt(cuts[i]);
      const bool bold = fBold || style.strong;
      const skia::SkColor colour = linked ? fLinkColour : style.colour.value_or(fColour);
      const float width = p.measure(piece, size, bold);
      // Its own background: a plate behind it, as wide as it.
      if (style.background) {
        p.fillRect(skia::SkRect::MakeXYWH(at, y - size, width, lineHeight), *style.background, alpha);
      }
      // Marked: on a plate of the quote's colour.
      if (style.marked) {
        p.fillRounded(skia::SkRect::MakeXYWH(at - 1.0f, y - size, width + 2.0f, lineHeight), 3.0f, fQuoteColour,
                      0.28f * alpha);
      }
      // Code: on a plate of the text's colour, faint.
      if (style.code) {
        p.fillRounded(skia::SkRect::MakeXYWH(at - 1.0f, y - size, width + 2.0f, lineHeight), 3.0f, fColour,
                      0.10f * alpha);
      }
      // Struck: a line through its middle.
      if (style.struck) {
        p.fillRect(skia::SkRect::MakeXYWH(at, y - size * 0.32f, width, 1.0f), colour, alpha);
      }
      // A spoiler not shown yet: a faint plate under a scatter of dots in
      // the text's colour, its text not drawn.
      if (style.spoiler && !fSpoilersShown) {
        const skia::SkRect box = skia::SkRect::MakeXYWH(at - 1.0f, y - size, width + 2.0f, lineHeight);
        p.fillRounded(box, 3.0f, colour, 0.12f * alpha);
        for (int row = 0; row * 2.5f < box.height() - 1.0f; ++row) {
          for (int column = 0; column * 2.5f < box.width() - 1.0f; ++column) {
            // Scattered, the same at every frame: some places have none.
            if ((row * 7 + column * 13 + static_cast<int>(cuts[i])) % 5 < 2) {
              p.circle(box.fLeft + 1.0f + column * 2.5f + (row % 2) * 1.2f, box.fTop + 1.5f + row * 2.5f, 0.55f, colour,
                       0.7f * alpha);
            }
          }
        }
        at += width;
        continue;
      }
      // Underlined: a line under it, as a link's.
      if (style.underline && !linked) {
        p.fillRect(skia::SkRect::MakeXYWH(at, y + 2.0f, width, 1.0f), colour, alpha);
      }
      if (link && link->picture) {
        // The picture, square, a little over the text's size, standing on
        // its baseline; nothing where the program has none (yet).
        if (cuts[i] == link->first) {
          if (const skia::Sp<skia::SkImage> *picture = fPictures.picture(link->target);
              !(picture && *picture)) {
            waitFor(pictureWaitersOf(link->target));
          } else {
            const float side = size * 1.2f;
            p.image(picture->get(), skia::SkRect::MakeXYWH(at + (width - side) * 0.5f, y - size * 0.98f, side, side), alpha);
          }
        }
        at += width;
        continue;
      }
      if (link && link->pill) {
        // The plate, the picture at its start where the pill begins, the
        // text over it -- not underlined.
        const auto look = cuts[i] == link->first ? fPictures.pill(link->target) : std::nullopt;
        // Its picture not here yet: drawn again when it comes.
        if (look && !(look->picture && *look->picture))
          waitFor(pillWaitersOf(link->target));
        drawPill(p, at, y, width, size, colour, look, alpha);
        p.text(piece, at, y, size, colour, alpha, fBold);
        at += width;
        continue;
      }
      // The link under the pointer: on a faint plate of its colour.
      if (linked && fState.fHovered && fHoveredLink && link == &fLinks[*fHoveredLink]) {
        p.fillRounded(skia::SkRect::MakeXYWH(at - 1.0f, y - size, width + 2.0f, size * 1.3f), 3.0f, fLinkColour,
                      0.16f * alpha);
      }
      if (style.emphasis && skiff::paint::defaultFont())
        skiff::paint::defaultFont()->setSkewX(-0.2f);
      p.text(piece, at, y, size, colour, alpha, bold);
      if (style.emphasis && skiff::paint::defaultFont())
        skiff::paint::defaultFont()->setSkewX(0.0f);
      if (linked) {
        p.fillRect(skia::SkRect::MakeXYWH(at, y + 2.0f, width, 1.0f), colour, alpha);
      }
      at += width;
    }
    return at;
  }

  // How far a line's text stands in: a quoted one's, past its bar -- for
  // each level. And the room a quote keeps at its right, for its mark.
  static constexpr float kQuoteIndent = 12.0f;
  static constexpr float kQuoteRight = 16.0f;
  static constexpr float kQuoteRadius = 5.0f;
  // The quotes, as Telegram draws a blockquote: each run of lines in a
  // level of quote on a rounded plate of its own, faint in the level's
  // colour, from its indent to the text's right edge, a bar at its left and
  // a quote mark at its top right. A quote inside a quote lies on the outer
  // one's plate: its words on both tints. The words themselves in the
  // text's colour, readable on any bubble.
  template <class P> void drawQuotes(const P &p, float alpha) const {
    const skia::SkRect &bounds = fState.fBounds;
    std::vector<int> depths;
    // Where each line starts down the text, and where the last ends.
    std::vector<float> tops{0.0f};
    int deepest = 0;
    for (const auto &[start, line] : this->shownLines()) {
      depths.push_back(this->styleAt(start).depth);
      deepest = std::max(deepest, depths.back());
      tops.push_back(tops.back() + this->lineHeightOf(depths.size() - 1));
    }
    for (int level = 0; level < deepest; ++level) {
      const skia::SkColor tint = quoteColourAt(fQuoteColour, level + 1);
      for (std::size_t i = 0; i < depths.size();) {
        if (depths[i] <= level) {
          ++i;
          continue;
        }
        std::size_t j = i;
        while (j < depths.size() && depths[j] > level) {
          ++j;
        }
        const float left = bounds.fLeft + static_cast<float>(level) * kQuoteIndent;
        const skia::SkRect plate = skia::SkRect::MakeLTRB(left, bounds.fTop + tops[i], bounds.fRight, bounds.fTop + tops[j]);
        p.save();
        p.clipRounded(plate, kQuoteRadius);
        p.fillRect(plate, tint, 0.12f * alpha);
        p.fillRect(skia::SkRect::MakeXYWH(left, plate.fTop, 3.0f, plate.height()), tint, alpha);
        p.restore();
        p.text("\u201D", bounds.fRight - kQuoteRight + 4.0f, plate.fTop + fSize, fSize, tint, alpha);
        i = j;
      }
    }
  }
  [[nodiscard]] float indentOf(std::size_t start) const {
    return kQuoteIndent * static_cast<float>(this->styleAt(start).depth);
  }
  // A quote's colour at a depth: its own at the first, then Telegram's.
  [[nodiscard]] static skia::SkColor quoteColourAt(skia::SkColor colour, int depth) {
    return quoteLevelColour(colour, depth);
  }
  // The width a wrapped line has to fit into, resolved as layout would.
  [[nodiscard]] float roomFor(const skia::SkRect &parent) const {
    const skiff::scene::State &state = fState;
    if (const float given = this->givenWidth(); given > 0.0f) {
      return given;
    }
    // At most its own maximum, as CSS's max-width -- and never more than its
    // parent has.
    if (state.fMaxWidth > 0.0f) {
      const float parentRoom = parent.width() - state.fMargin.totalX();
      return parentRoom > 0.0f ? std::min(state.fMaxWidth, parentRoom) : state.fMaxWidth;
    }
    if (state.fRelativeSizeAxes.has<skiff::scene::axis::x>()) {
      return parent.width() * state.fWidth - state.fMargin.totalX();
    }
    return state.fWidth > 0.0f && !fWrapsToParent
               ? state.fWidth
               : parent.width() - state.fMargin.totalX();
  }

public:
  // Where its pictures come from: Pictures' own, or erased.
  void setPictures(Pictures pictures) { fPictures = std::move(pictures); }

private:
  [[no_unique_address]] Pictures fPictures{};
  std::string fText;
  float fSize;
  skia::SkColor fColour;
  bool fBold;
  bool fMonospace = false;
  bool fWrapped = false;
  // Wrapped or not as chosen; none chosen, as it fits.
  std::optional<bool> fWrapChoice;
  // Its width on one line, at fMeasuredSize.
  float fNatural = 0.0f;
  bool fNaturalKnown = false;
  float fWrappedRoom = -1.0f;
  float fWroteWidth = -1.0f;  // the last width this wrote itself: any other was given
  // Wrapped with no width of its own: it wraps to its parent's, whatever
  // that is at the time.
  bool fWrapsToParent = false;
  bool fElided = false;
  std::vector<Styled> fStyles;
  // Its spoilers shown: pressed once, until its styles are set anew.
  bool fSpoilersShown = false;
  skia::SkColor fQuoteColour = 0;
  std::vector<std::string> fLines;
  // Each wrapped line's scale of the text's size, where any of it is scaled
  // (a heading's): empty where nothing is.
  std::vector<float> fLineScales;
  float fMeasuredSize = -1.0f;
  float fBaseSize = 0.0f;
  skia::SkColor fBaseColour = 0;
  bool fBaseBold = false;
  bool fNodeStyleActive = false;
  bool fSelectable = false;
  float fDragX = 0.0f, fDragY = 0.0f;  // where a selecting drag is now
  float fPressX = 0.0f, fPressY = 0.0f;
  bool fShrinks = false;
  bool fDragging = false;
  bool fPressed = false;
  std::vector<Link> fLinks;
  std::vector<std::uint32_t> fPictureIds;
  // The link the pointer was last on, of fLinks: lit while it is over this.
  std::optional<std::size_t> fHoveredLink;
  skia::SkColor fLinkColour = skia::colorSetARGB(255, 82, 160, 230);
  std::size_t fAnchor = 0;
  std::size_t fCaret = 0;
  std::chrono::steady_clock::time_point fLastPress{};
  std::size_t fLastOffset = 0;
  skia::SkColor fSelectionColour = skia::colorSetARGB(110, 64, 167, 227);
};
} // namespace internal

// The text over erased pictures, taking the pictures' own type: all of its
// code but this is internal::BasicText<AnyPictures>'s, made once.
template <class Pictures> class ErasedBasicText : public internal::BasicText<AnyPictures> {
  using Base = internal::BasicText<AnyPictures>;

public:
  // Its own handlers, as the wrapper's own: brought in here, so that they
  // are taken for it. Else Node's defaults -- deducing `this`, an exact
  // match for the wrapper -- beat the widget's own, which reach it through
  // the base, and the widget took no key, text or press.
  using Base::onPointer;
  using Base::onKey;
  using Base::onText;
  using Base::onSemantic;
  template <class... Args>
    requires std::constructible_from<Base, Args...>
  ErasedBasicText(Args &&...args) : Base(std::forward<Args>(args)...) {
    this->setPictures(AnyPictures::of<Pictures>());
  }
};

// A text: made for its pictures in a release build, over erased ones
// otherwise -- as the walks are.
template <class Pictures = NoPictures>
using BasicText = std::conditional_t<skiff::scene::kErasedWalks, ErasedBasicText<Pictures>, internal::BasicText<Pictures>>;

using Text = BasicText<>;

#ifdef SKIFF_ERASED_WALKS
// The erased text's code made once, in this module's object, at what skiff
// is built with -- not again in every unit that makes a text, at the
// program's own optimisation: a Debug program measured every text with
// code it had made itself, unoptimised.
extern template class internal::BasicText<AnyPictures>;
template class internal::BasicText<AnyPictures>;
#endif

} // namespace skiff::nodes
