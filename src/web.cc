// skiff.web: a tree that is a page. Its nodes are the document's elements,
// laid out by the browser -- a stack is a flex box, a text is a span, a box a
// div -- and bound to a skiff.model through skiff.bind as the scene's nodes
// are: the same bound<>, scoped<>, the same read() and onPress(), so a page
// written once is a scene on Skia and a page in a browser. The controls -- a
// toggle that is a checkbox, a slider that is a range input, a choice that is
// a row of tabs or a select -- are skiff.widgets.web's, on this.
//
// Nothing here draws or measures. A Spec becomes CSS on the element, once
// when it is made and again when its state moves; what the browser does with
// it is the browser's. Events come back from the page by the element they
// happened on, to the node that made it, and from there as a press:
// skiff::bind::press delivers it, the binding refreshes what moved, and each
// node that moved writes itself to its element again (sync()). Nothing is
// erased on the way: the page's type is known where an event arrives, as a
// release build keeps everything in skiff.
//
// How a node is an element, each hook found where a node declares it:
//   tag()                 the element's tag; "div" unless said
//   markup(to)            all the element is now -- its attributes, its style,
//                         its text, the events listened on it, the elements it
//                         makes in itself (inner, by Part) -- written to `to`
//                         (a Markup) whenever it is dirty: nothing of the
//                         document is touched by a node. A browser's page writes
//                         what changed of it to the element (State::shown);
//                         a page written out as HTML writes it whole (write).
//   onDom(part, event, value)     an event on its element or on one it made
//                         (Part), before the press; false where there is
//                         nothing to press for
export module skiff.web;

export import :css;
export import :dom;
// The page in Blitz, for a host that shows it there (SKIFF_WEB_DOM=blitz).
export import :blitz;

import std;
import splice;
import skiff.aggregate;
import skiff.core;
import skiff.model;
import skiff.bind;

export namespace skiff::web {

// ---- CSS, from the words a tree is written in ------------------------------

[[nodiscard]] inline std::string px(float v) {
  char buf[32];
  const auto [end, ec] = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed, 2);
  std::string s(buf, end);
  while (!s.empty() && s.back() == '0') s.pop_back();
  if (!s.empty() && s.back() == '.') s.pop_back();
  return (s.empty() ? std::string("0") : s) + "px";
}
[[nodiscard]] inline std::string number(float v) {
  char buf[32];
  const auto [end, ec] = std::to_chars(buf, buf + sizeof buf, v, std::chars_format::fixed, 3);
  std::string s(buf, end);
  while (!s.empty() && s.back() == '0') s.pop_back();
  if (!s.empty() && s.back() == '.') s.pop_back();
  return s.empty() ? std::string("0") : s;
}
// 0xAARRGGBB, as Skia and skiff.core spell a colour.
[[nodiscard]] inline std::string rgba(scene::Colour c) {
  const unsigned a = (c >> 24) & 0xffu, r = (c >> 16) & 0xffu, g = (c >> 8) & 0xffu, b = c & 0xffu;
  return "rgba(" + std::to_string(r) + "," + std::to_string(g) + "," + std::to_string(b) + "," + number(static_cast<float>(a) / 255.0f) + ")";
}
[[nodiscard]] inline std::string margin(const scene::Margin &m) {
  return px(m.fTop) + " " + px(m.fRight) + " " + px(m.fBottom) + " " + px(m.fLeft);
}
[[nodiscard]] inline std::string_view alignment(scene::Align a) {
  return a.at <= 0.25f ? "flex-start" : a.at >= 0.75f ? "flex-end" : "center";
}

// Typed translations of the scene's layout values, shared by both bridges.
[[nodiscard]] inline css::sides cssMargin(const scene::Margin &m) {
  return {css::pixels{m.fTop}, css::pixels{m.fRight}, css::pixels{m.fBottom}, css::pixels{m.fLeft}};
}
[[nodiscard]] inline css::Alignment cssAlignment(scene::Align a) {
  if (a.at <= 0.25f) return css::flex_start{};
  if (a.at >= 0.75f) return css::flex_end{};
  return css::center{};
}
[[nodiscard]] inline css::Justification cssJustification(const scene::Justify &how) {
  return spl::visit(spl::overloaded{[](scene::justify::start) -> css::Justification { return css::flex_start{}; },
                                  [](scene::justify::middle) -> css::Justification { return css::center{}; },
                                  [](scene::justify::end) -> css::Justification { return css::flex_end{}; },
                                  [](scene::justify::space_between) -> css::Justification { return css::space_between{}; },
                                  [](scene::justify::space_around) -> css::Justification { return css::space_around{}; }}, how);
}

// The declarations a node's element gets, from its Spec and flags.
struct Css {
  css::Declarations fRules;
  // Attributes selected by pageCss, beside the typed inline declarations.
  std::vector<std::pair<std::string, std::string>> fAttrs;
  void set(css::Declaration one) { css::set(fRules, std::move(one)); }
  void attr(std::string name, std::string value = {}) { fAttrs.emplace_back(std::move(name), std::move(value)); }
};

// The rules the page's own attributes select on: what a Spec says that an
// element's inline style cannot -- a background under the pointer or the
// focus, a bubble's tail, a part shown on hover -- and a stack as the box
// its placed children are placed in. Put into the document with the theme.
[[nodiscard]] inline std::string pageCss() {
  return ".skiff-stack{position:relative}\n"
         // A picture not here yet, or with no pixels: nothing, not the frame
         // a browser puts round an <img> that has none.
         "img:not([src]){visibility:hidden}\n"
         // Only what the program lets be selected is: a drag anywhere else
         // is the program's -- a list scrolled by the mouse selected the
         // words it went over.
         "body{-webkit-user-select:none;user-select:none}\n"
         "[data-skiff-select],input,textarea{-webkit-user-select:text;user-select:text}\n"
         "[data-skiff-hover]:hover{background-color:var(--skiff-hover-bg)!important}\n"
         "[data-skiff-focus]:focus-within{background-color:var(--skiff-focus-bg)!important}\n"
         "[data-skiff-reveal]{opacity:0;transition:opacity .12s}\n"
         "*:hover>[data-skiff-reveal],[data-skiff-reveal]:focus-within{opacity:1}\n"
         "[data-skiff-tail]{position:relative}\n"
         // The scene's cubic edge, scaled to the tail's size. Kept as a
         // shape, so an embedded engine needs no image fetcher for it.
         "[data-skiff-tail]::after{content:'';position:absolute;bottom:0;width:var(--skiff-tail-w);height:var(--skiff-tail-h);"
         "background:var(--skiff-bg);pointer-events:none;"
         "clip-path:shape(from 0% 0%,curve to 100% 100% with 0% 58.333333% / 40% 91.666667%,line to 0% 100%,close)}\n"
         "[data-skiff-tail=right]::after{right:calc(-1*var(--skiff-tail-w))}\n"
         "[data-skiff-tail=left]::after{left:calc(-1*var(--skiff-tail-w));transform:scaleX(-1)}\n";
}

// A Spec laid over another: what the later says, said; the rest as it was.
inline void overlay(scene::Spec &into, const scene::Spec &from) {
  const auto take = [](auto &mine, const auto &theirs) {
    if (theirs) mine = theirs;
  };
  take(into.place, from.place);
  take(into.anchor, from.anchor);
  take(into.origin, from.origin);
  take(into.x, from.x);
  take(into.y, from.y);
  into.fill = into.fill || from.fill;
  into.fillX = into.fillX || from.fillX;
  into.fillY = into.fillY || from.fillY;
  take(into.width, from.width);
  take(into.height, from.height);
  // A relative size said takes the place of the fills said before: the
  // scene's way to make a filling widget a fixed size is relativeSize kNone.
  if (from.relativeSize) into.fill = into.fillX = into.fillY = false;
  take(into.relativeSize, from.relativeSize);
  take(into.autoSize, from.autoSize);
  take(into.grow, from.grow);
  take(into.shrink, from.shrink);
  take(into.minWidth, from.minWidth);
  take(into.maxWidth, from.maxWidth);
  take(into.minHeight, from.minHeight);
  take(into.maxHeight, from.maxHeight);
  take(into.alignSelf, from.alignSelf);
  take(into.depth, from.depth);
  take(into.margin.given, from.margin.given);
  take(into.padding.given, from.padding.given);
  take(into.cornerRadius, from.cornerRadius);
  take(into.corners, from.corners);
  take(into.tail, from.tail);
  take(into.background, from.background);
  take(into.hoverBackground, from.hoverBackground);
  take(into.selectedBackground, from.selectedBackground);
  take(into.focusBackground, from.focusBackground);
  take(into.gradient, from.gradient);
  take(into.border, from.border);
  take(into.shadow, from.shadow);
  take(into.masking, from.masking);
  take(into.scale, from.scale);
  take(into.alpha, from.alpha);
  take(into.shiftX, from.shiftX);
  take(into.shiftY, from.shiftY);
  take(into.visible, from.visible);
  take(into.revealOnHover, from.revealOnHover);
  into.roles.insert(into.roles.end(), from.roles.begin(), from.roles.end());
  take(into.selected, from.selected);
  take(into.disabled, from.disabled);
}


// ---- what an element is, written --------------------------------------------
//
// A node says what its element is -- not to a document, to a Markup -- whole,
// each time it is written: a page in a browser writes the difference to what
// it wrote before to the element (State::shown), and a page written out as HTML
// writes it as it is (write). A node with elements of its own inside its own --
// a text's runs, an icon's marks, a row of tabs -- says them too (inner), each
// by a Part, which an event on it comes back with.

// Which of a node's elements: its own (the first), or one it made in itself,
// by the number it gave it.
struct Part {
  std::uint32_t index = 0;
  friend bool operator==(Part, Part) = default;
};
inline constexpr Part kOwn{};

// A drawing on a canvas, a call at a time: written by its painter, made on
// the canvas in a browser; nothing written out as HTML.
namespace draw {
struct size {
  int width, height;
};
struct clear {
  scene::Colour colour;
};
struct begin {};
struct move {
  float x, y;
};
struct line {
  float x, y;
};
struct close {};
struct fill {
  scene::Colour colour;
};
struct stroke {
  float width;
  scene::Colour colour;
};
struct circle {
  float x, y, radius;
  scene::Colour colour;
};
struct text {
  float x, y, size;
  scene::Colour colour;
  std::string words;
};
} // namespace draw
using DrawCall = spl::variant<draw::size, draw::clear, draw::begin, draw::move, draw::line, draw::close, draw::fill, draw::stroke, draw::circle,
                              draw::text>;

struct InnerElement;
// An element as it is now: what a node writes of itself.
struct Markup {
  std::vector<std::pair<std::string, std::string>> fAttrs;
  css::Declarations fStyles;
  std::optional<std::string> fText;
  // A control's value and a checkbox's state, set as the model says.
  std::optional<std::string> fValue;
  std::optional<bool> fChecked;
  std::vector<std::string> fListened;
  // Scrolled to an offset, or (below zero) to its end, as it is written.
  std::optional<float> fScroll;
  std::vector<DrawCall> fDrawn;
  // The elements it makes in itself, after the tree's children it holds.
  std::vector<InnerElement> fInner;

  void attr(std::string_view name, std::string_view value) { set(fAttrs, name, value); }
  void style(css::Declaration one) { css::set(fStyles, std::move(one)); }
  template <class Property> void eraseStyle() { css::erase<Property>(fStyles); }
  // Opaque CSS supplied by a caller. Built-in nodes use typed declarations.
  void style(std::string_view property, std::string_view value) { css::set(fStyles, property, value); }
  void text(std::string_view words) { fText = std::string(words); }
  void value(std::string_view now) { fValue = std::string(now); }
  void checked(bool on) { fChecked = on; }
  void listen(std::string_view event) {
    if (!std::ranges::contains(fListened, event)) fListened.emplace_back(event);
  }
  void scroll(float offset) { fScroll = offset; }
  void drawn(DrawCall call) { fDrawn.push_back(std::move(call)); }
  // An element made in this one: its tag, its Part, and what it is (f).
  template <class F> void inner(std::string_view tag, Part part, F &&f);
  [[nodiscard]] std::optional<std::string_view> attrOf(std::string_view name) const {
    for (const auto &[n, v] : fAttrs)
      if (n == name) return std::string_view(v);
    return std::nullopt;
  }

private:
  static void set(std::vector<std::pair<std::string, std::string>> &pairs, std::string_view name, std::string_view value) {
    for (auto &[n, v] : pairs)
      if (n == name) {
        v = std::string(value);
        return;
      }
    pairs.emplace_back(std::string(name), std::string(value));
  }
};
struct InnerElement {
  std::string fTag;
  Part fPart;
  Markup fMarkup;
};
template <class F> void Markup::inner(std::string_view tag, Part part, F &&f) {
  fInner.push_back(InnerElement{std::string(tag), part, {}});
  f(fInner.back().fMarkup);
}

// ---- written as HTML ---------------------------------------------------------

[[nodiscard]] inline std::string escapedHtml(std::string_view s) {
  return s | std::views::transform([](char c) -> std::string {
           switch (c) {
           case '<': return "&lt;";
           case '>': return "&gt;";
           case '&': return "&amp;";
           case '"': return "&quot;";
           default: return std::string(1, c);
           }
         }) |
         std::views::join | std::ranges::to<std::string>();
}
// An element HTML has no end tag for, nor anything in.
[[nodiscard]] inline bool voidElement(std::string_view tag) {
  return tag == "input" || tag == "img" || tag == "br" || tag == "hr" || tag == "meta" || tag == "link" || tag == "source" ||
         tag == "area" || tag == "base" || tag == "col" || tag == "embed" || tag == "track" || tag == "wbr";
}
// The element's start tag, written as HTML: its attributes, its style, a
// control's value and state.
inline void writeStart(std::string &out, std::string_view tag, const Markup &m) {
  out += '<';
  out += tag;
  for (const auto &[n, v] : m.fAttrs) {
    out += ' ';
    out += n;
    if (!v.empty() || n.starts_with("data-")) out += "=\"" + escapedHtml(v) + '"';
  }
  if (!m.fStyles.empty()) {
    out += " style=\"";
    for (const auto &one : m.fStyles) out += escapedHtml(css::name(one)) + ':' + escapedHtml(css::value(one)) + ';';
    out += '"';
  }
  if (m.fValue && tag != "textarea" && tag != "select") out += " value=\"" + escapedHtml(*m.fValue) + '"';
  if (m.fChecked && *m.fChecked) out += " checked";
  out += '>';
}
// The elements a node made in itself, written: each and what it holds.
inline void writeInnerHtml(std::string &out, const InnerElement &one);
// The rest of it: its text, what `children` writes (the tree's), then the
// elements it made in itself, and its end.
template <class Children> void writeRest(std::string &out, std::string_view tag, const Markup &m, Children &&children) {
  if (voidElement(tag)) return;
  if (tag == "textarea" && m.fValue.has_value()) out += escapedHtml(*m.fValue);
  else if (m.fText.has_value()) out += escapedHtml(*m.fText);
  children(out);
  for (const InnerElement &one : m.fInner) writeInnerHtml(out, one);
  out += "</";
  out += tag;
  out += '>';
}
inline void writeInnerHtml(std::string &out, const InnerElement &one) {
  writeStart(out, one.fTag, one.fMarkup);
  writeRest(out, one.fTag, one.fMarkup, [](std::string &) {});
}

// ---- a node's state --------------------------------------------------------

struct State {
  scene::Spec fSpec;
  bool fVisible = true;
  bool fSelected = false;
  bool fDisabled = false;
  dom::Handle fHandle = dom::kNone;
  // The element's display when shown: the tag's default, or a typed override.
  // Written on every sync, so that a node shown again is not left display:none.
  std::optional<css::Display> fDisplay;
  // Written to its element at the next sync.
  bool fDirty = true;
  // The way of the stack it is in -- a row, or a column -- where it is in
  // one: what a grow means there (along it, a share; across it, its breadth).
  std::optional<bool> fInRow;
  // What another node gives it -- a drawer its sheet -- beside what it says
  // of itself: a class, and styles.
  std::vector<std::string> fClasses;
  css::Declarations fStyles;
  // In a browser: what was written to the element last, and the elements the
  // node made in itself, by their Part.
  Markup fShown;
  std::vector<std::pair<Part, dom::Handle>> fInner;

  // The element is the state's: it goes with a move and with the node (a row
  // gone from a list takes its element out of the page); a copy has none.
  State() = default;
  State(const State &other)
      : fSpec(other.fSpec), fVisible(other.fVisible), fSelected(other.fSelected), fDisabled(other.fDisabled), fDisplay(other.fDisplay),
        fInRow(other.fInRow), fClasses(other.fClasses), fStyles(other.fStyles) {}
  State &operator=(const State &other) {
    if (this != &other) {
      drop();
      fSpec = other.fSpec;
      fVisible = other.fVisible;
      fSelected = other.fSelected;
      fDisabled = other.fDisabled;
      fDisplay = other.fDisplay;
      fInRow = other.fInRow;
      fClasses = other.fClasses;
      fStyles = other.fStyles;
      fDirty = true;
    }
    return *this;
  }
  State(State &&other) noexcept
      : fSpec(std::move(other.fSpec)), fVisible(other.fVisible), fSelected(other.fSelected), fDisabled(other.fDisabled),
        fHandle(std::exchange(other.fHandle, dom::kNone)), fDisplay(std::move(other.fDisplay)), fDirty(other.fDirty), fInRow(other.fInRow),
        fClasses(std::move(other.fClasses)), fStyles(std::move(other.fStyles)), fShown(std::move(other.fShown)), fInner(std::move(other.fInner)) {}
  State &operator=(State &&other) noexcept {
    if (this != &other) {
      drop();
      fSpec = std::move(other.fSpec);
      fVisible = other.fVisible;
      fSelected = other.fSelected;
      fDisabled = other.fDisabled;
      fHandle = std::exchange(other.fHandle, dom::kNone);
      fDisplay = std::move(other.fDisplay);
      fDirty = other.fDirty;
      fInRow = other.fInRow;
      fClasses = std::move(other.fClasses);
      fStyles = std::move(other.fStyles);
      fShown = std::move(other.fShown);
      fInner = std::move(other.fInner);
    }
    return *this;
  }
  ~State() { drop(); }
  void drop() {
    fInner.clear();  // gone with the element they are in
    fShown = {};
    if (fHandle != dom::kNone) dom::destroy(std::exchange(fHandle, dom::kNone));
  }

  void apply(const scene::Spec &spec) {
    overlay(fSpec, spec);
    if (spec.visible) fVisible = *spec.visible;
    if (spec.selected) fSelected = *spec.selected;
    if (spec.disabled) fDisabled = *spec.disabled;
    fDirty = true;
  }
};

// The CSS of a state: the Spec as the browser can take it. Placement by
// hand -- an anchor of the stack, an origin of the node -- is absolute
// position in the stack (position: relative, pageCss); depth is z-index;
// what the browser does on its own under the pointer or the focus is a
// variable on the element and an attribute the page's rules select on.
[[nodiscard]] inline Css cssOf(const State &state) {
  const scene::Spec &s = state.fSpec;
  Css css;
  if (!state.fVisible) css.set(css::display{css::none{}});
  else if (state.fDisplay) css.set(css::display{*state.fDisplay});
  // Placed: out of the flow, at an anchor of its stack, by an origin of its own.
  const bool placed = s.place || s.anchor;
  scene::Anchor origin = scene::anchor::kTopLeft;
  if (placed) {
    const scene::Anchor at = s.place ? *s.place : *s.anchor;
    origin = s.place ? *s.place : s.origin.value_or(scene::anchor::kTopLeft);
    css.set(css::position{css::absolute{}});
    css.set(css::left{css::percent{at.x * 100.0f}});
    css.set(css::top{css::percent{at.y * 100.0f}});
  } else if (s.depth) {
    css.set(css::position{css::relative{}});
  }
  if (s.depth) css.set(css::z_index{static_cast<int>(std::lround(*s.depth))});
  if (s.fill) {
    // An equal share of the stack's way, whatever is in it: a basis of nothing, so two filling
    // parts are two halves, as two filling children of a scene's flow are.
    css.set(css::flex{css::flex_values{1, 1, css::percent{0}}});
    if (!s.minWidth) css.set(css::min_width{css::zero{}});
    css.set(css::align_self{css::stretch{}});
  }
  if (s.fillX) css.set(css::width{css::percent{100}});
  if (s.fillY) css.set(css::height{css::percent{100}});
  // A size on an axis the node fills, or is relative on, is a share of its parent's -- as on the scene.
  const bool relX = (s.relativeSize && s.relativeSize->has<scene::axis::x>()) || s.fill || s.fillX;
  const bool relY = (s.relativeSize && s.relativeSize->has<scene::axis::y>()) || s.fill || s.fillY;
  if (s.width) css.set(relX ? css::width{css::percent{*s.width * 100.0f}} : css::width{css::pixels{*s.width}});
  if (s.height) css.set(relY ? css::height{css::percent{*s.height * 100.0f}} : css::height{css::pixels{*s.height}});
  if (s.minWidth) css.set(css::min_width{css::pixels{*s.minWidth}});
  if (s.maxWidth) css.set(css::max_width{css::pixels{*s.maxWidth}});
  if (s.minHeight) css.set(css::min_height{css::pixels{*s.minHeight}});
  if (s.maxHeight) css.set(css::max_height{css::pixels{*s.maxHeight}});
  // Growing along the stack: an equal share of what is left (a basis of
  // nothing), able to shrink -- CSS's `flex: 1`. Across it: the stack's
  // breadth (align-self: stretch), as a scene's flow gives one grown across
  // its way. Where the stack's way is not known (the root), along.
  if (s.grow) {
    const bool x = s.grow->has<scene::axis::x>(), y = s.grow->has<scene::axis::y>();
    const bool along = state.fInRow ? (*state.fInRow ? x : y) : (x || y);
    const bool across = state.fInRow && (*state.fInRow ? y : x);
    // Able to shrink to nothing -- unless it says how narrow it goes, as a
    // grown child of a scene's flow keeps its minWidth: then, where a flow
    // wraps, it wraps rather than squeezing.
    if (along) {
      css.set(css::flex{css::flex_values{1, 1, css::percent{0}}});
      if (!s.minWidth) css.set(css::min_width{css::zero{}});
    }
    if (across && !s.alignSelf && !s.fill) css.set(css::align_self{css::stretch{}});
  }
  if (s.shrink && (s.shrink->has<scene::axis::x>() || s.shrink->has<scene::axis::y>())) css.set(css::flex_shrink{1});
  if (s.alignSelf) css.set(css::align_self{cssAlignment(*s.alignSelf)});
  if (s.margin.given) css.set(css::margin{cssMargin(*s.margin.given)});
  if (s.padding.given) css.set(css::padding{cssMargin(*s.padding.given)});
  if (s.padding.given || s.width || s.height || s.border) css.set(css::box_sizing{css::border_box{}});
  if (s.corners) {
    const scene::Corners &k = *s.corners;
    css.set(css::border_radius{css::sides{css::pixels{k.topLeft}, css::pixels{k.topRight}, css::pixels{k.bottomRight}, css::pixels{k.bottomLeft}}});
  } else if (s.cornerRadius) {
    css.set(css::border_radius{css::sides{css::pixels{*s.cornerRadius}}});
  }
  std::optional<scene::Colour> background;
  if (state.fSelected && s.selectedBackground) background = *s.selectedBackground;
  else if (s.background) background = *s.background;
  if (background) css.set(css::background_color{css::argb{*background}});
  if (s.gradient) css.set(css::background_image{css::linear_gradient{css::argb{s.gradient->top}, css::argb{s.gradient->bottom}}});
  if (s.hoverBackground) {
    css.set(css::hover_background{css::argb{*s.hoverBackground}});
    css.attr("data-skiff-hover");
  }
  if (s.focusBackground) {
    css.set(css::focus_background{css::argb{*s.focusBackground}});
    css.attr("data-skiff-focus");
  }
  if (s.border) css.set(css::border{css::line{css::pixels{s.border->width}, css::argb{s.border->colour}}});
  if (s.shadow) css.set(css::box_shadow{css::shadow{css::zero{}, css::pixels{s.shadow->offsetY}, css::pixels{s.shadow->offsetY * 2.0f}, css::argb{s.shadow->colour}}});
  if (s.tail && s.tail->shown) {
    css.attr("data-skiff-tail", spl::visit(spl::overloaded{[](scene::tail_side::left) { return "left"; }, [](scene::tail_side::right) { return "right"; }}, s.tail->side));
    css.set(css::tail_width{css::pixels{s.tail->width}});
    css.set(css::tail_height{css::pixels{s.tail->height}});
    if (background) css.set(css::tail_background{css::argb{*background}});
  }
  if (s.revealOnHover && *s.revealOnHover) css.attr("data-skiff-reveal");
  if (s.alpha) css.set(css::opacity{*s.alpha});
  if (s.masking && *s.masking) css.set(css::overflow{css::hidden{}});
  css::transforms transform;
  if (placed && (origin.x != 0.0f || origin.y != 0.0f))
    transform.values.emplace_back(css::translate{css::percent{-origin.x * 100.0f}, css::percent{-origin.y * 100.0f}});
  const float dx = s.x.value_or(0.0f) + s.shiftX.value_or(0.0f), dy = s.y.value_or(0.0f) + s.shiftY.value_or(0.0f);
  if (dx != 0.0f || dy != 0.0f) transform.values.emplace_back(css::translate{css::pixels{dx}, css::pixels{dy}});
  if (s.scale && *s.scale != 1.0f) transform.values.emplace_back(css::scale{*s.scale});
  if (!transform.values.empty()) css.set(css::transform{std::move(transform)});
  return css;
}

// ---- written to a browser's element -----------------------------------------
namespace detail {
inline void play(dom::Handle canvas, const DrawCall &call) {
  spl::visit(spl::overloaded{[&](const draw::size &one) { dom::canvasSize(canvas, one.width, one.height); },
                             [&](const draw::clear &one) { dom::canvasClear(canvas, one.colour); },
                             [&](const draw::begin &) { dom::canvasBegin(canvas); },
                             [&](const draw::move &one) { dom::canvasMoveTo(canvas, one.x, one.y); },
                             [&](const draw::line &one) { dom::canvasLineTo(canvas, one.x, one.y); },
                             [&](const draw::close &) { dom::canvasClose(canvas); },
                             [&](const draw::fill &one) { dom::canvasFill(canvas, one.colour); },
                             [&](const draw::stroke &one) { dom::canvasStroke(canvas, one.width, one.colour); },
                             [&](const draw::circle &one) { dom::canvasCircle(canvas, one.x, one.y, one.radius, one.colour); },
                             [&](const draw::text &one) { dom::canvasText(canvas, one.x, one.y, one.size, one.colour, one.words); }},
             call);
}
// What changed of an element, written to it: the attributes, styles and
// listeners now and not before, those before and not now taken away; its text
// where it changed; a control's value and state as said; a drawing, played.
inline void writeOwn(dom::Handle h, const Markup &now, const Markup &was) {
  for (const auto &[n, v] : now.fAttrs)
    if (was.attrOf(n) != std::optional<std::string_view>(v)) dom::attr(h, n, v);
  for (const auto &[n, v] : was.fAttrs)
    if (!now.attrOf(n)) dom::dropAttr(h, n);
  for (const auto &one : now.fStyles) {
    const auto *previous = css::find(was.fStyles, css::name(one));
    if (previous == nullptr || *previous != one) dom::style(h, css::name(one), css::value(one));
  }
  for (const auto &one : was.fStyles)
    if (!css::find(now.fStyles, css::name(one))) dom::style(h, css::name(one), "");
  for (const std::string &event : now.fListened)
    if (!std::ranges::contains(was.fListened, event)) dom::listen(h, event);
  if (now.fText && now.fText != was.fText) dom::text(h, *now.fText);
  else if (!now.fText && was.fText) dom::text(h, "");
  if (now.fValue && now.fValue != was.fValue) dom::value(h, *now.fValue);
  if (now.fChecked) dom::checked(h, *now.fChecked);
  if (now.fScroll) dom::scrollTo(h, *now.fScroll);
  for (const DrawCall &call : now.fDrawn) play(h, call);
}
// The elements a node made in itself, as they are now: kept where their Part
// and tag are the same (and written to where they changed), made where new,
// taken away where gone. Each in its parent: the node's own element, or one of
// them.
inline void writeInner(dom::Handle parent, const std::vector<InnerElement> &now, const std::vector<InnerElement> &was,
                       std::vector<std::pair<Part, dom::Handle>> &kept, std::vector<std::pair<Part, dom::Handle>> &made) {
  // One made is put at the end: those kept that come after it, after it again
  // -- a mention's face, an <img> in place of its letters as its picture came,
  // was left behind the rest of the line.
  bool moved = false;
  for (const InnerElement &one : now) {
    const auto before = std::ranges::find(was, one.fPart, &InnerElement::fPart);
    const auto handle = std::ranges::find(kept, one.fPart, &std::pair<Part, dom::Handle>::first);
    dom::Handle h = dom::kNone;
    static const Markup kNothing;
    const Markup *shown = &kNothing;
    const std::vector<InnerElement> *shownInner = &kNothing.fInner;
    if (before != was.end() && handle != kept.end() && before->fTag == one.fTag) {
      h = handle->second;
      shown = &before->fMarkup;
      shownInner = &before->fMarkup.fInner;
      if (moved) dom::append(parent, h);
    } else {
      h = dom::create(one.fTag);
      dom::append(parent, h);
      moved = true;
    }
    made.emplace_back(one.fPart, h);
    writeOwn(h, one.fMarkup, *shown);
    writeInner(h, one.fMarkup.fInner, *shownInner, kept, made);
  }
}
} // namespace detail
// A node's element written as the node says it is now: only what changed;
// the elements it made in itself, kept, made or taken away.
inline void writeElement(State &state, Markup now) {
  detail::writeOwn(state.fHandle, now, state.fShown);
  std::vector<std::pair<Part, dom::Handle>> made;
  detail::writeInner(state.fHandle, now.fInner, state.fShown.fInner, state.fInner, made);
  for (const auto &[part, h] : state.fInner)
    if (!std::ranges::contains(made, h, &std::pair<Part, dom::Handle>::second)) dom::destroy(h);
  state.fInner = std::move(made);
  now.fDrawn.clear();  // played, not kept
  now.fScroll.reset();
  state.fShown = std::move(now);
}

// ---- the node ---------------------------------------------------------------

struct Node : scene::NodeBase {
  State fState;

  // Structure, as the scene's: a leaf, or the members of one aggregate `parts`.
  void forEachChild(this auto &, auto &&) {}
  template <class Self, class F>
    requires requires(Self &self) { self.parts; }
  void forEachChild(this Self &self, F &&f) {
    aggregate::each(self.parts, f);
  }

  // The handlers the binding's kinds re-expose from their base (Bound,
  // Scoped: `using Base::onPointer` and the rest). A page routes nothing
  // through them -- its events are the document's -- so they do nothing.
  template <class... A> void onPointer(A &&...) {}
  template <class... A> void onKey(A &&...) {}
  template <class... A> void onText(A &&...) {}
  template <class... A> void onSemantic(A &&...) {}

  // How it is an element: the defaults, a node declaring its own.
  [[nodiscard]] static constexpr std::string_view tag() { return "div"; }
  void markup(this auto &, Markup &) {}
  // Written at every sync, not only when something of its own changed: a
  // picture waiting on its source.
  [[nodiscard]] bool wantsSync(this auto &) { return false; }
  [[nodiscard]] bool onDom(this auto &, Part, std::string_view, std::string_view) { return true; }

  void apply(const scene::Spec &spec) { fState.apply(spec); }
  void markDirty() { fState.fDirty = true; }
  // What another node gives it, beside what it says of itself: a class, a
  // style (empty: none).
  void addClass(std::string_view name) {
    if (!std::ranges::contains(fState.fClasses, name)) {
      fState.fClasses.emplace_back(name);
      markDirty();
    }
  }
  void setStyle(css::Declaration one) {
    if (css::set(fState.fStyles, std::move(one))) markDirty();
  }
  template <class Property> void eraseStyle() {
    if (css::erase<Property>(fState.fStyles)) markDirty();
  }
  void setStyle(std::string_view property, std::string_view value) {
    if (css::set(fState.fStyles, property, value)) markDirty();
  }
  // The scene's words for the same: a node that changed how it looks is
  // written to the page at the next sync; nothing floats over a page.
  void markDamaged() { markDirty(); }
  void setFloats(bool) {}
  // What skiff.bind asks of a list's container when its rows changed: the
  // browser lays the page out, so nothing but the next sync.
  void invalidateLayout() { fState.fDirty = true; }
  [[nodiscard]] dom::Handle element() const noexcept { return fState.fHandle; }
  // The element the node made in itself as that part (kNone before it is
  // written, or for a part it has not made); its own for kOwn.
  [[nodiscard]] dom::Handle element(Part part) const noexcept {
    if (part.index == kOwn.index) return fState.fHandle;
    const auto found = std::ranges::find(fState.fInner, part, &std::pair<Part, dom::Handle>::first);
    return found == fState.fInner.end() ? dom::kNone : found->second;
  }
  [[nodiscard]] bool visible() const noexcept { return fState.fVisible; }
  [[nodiscard]] bool selected() const noexcept { return fState.fSelected; }
  [[nodiscard]] bool disabled() const noexcept { return fState.fDisabled; }
  void setVisible(bool visible) {
    if (fState.fVisible != visible) {
      fState.fVisible = visible;
      markDirty();
    }
  }
  void setSelected(bool selected) {
    if (fState.fSelected != selected) {
      fState.fSelected = selected;
      markDirty();
    }
  }
  void setDisabled(bool disabled) {
    if (fState.fDisabled != disabled) {
      fState.fDisabled = disabled;
      markDirty();
    }
  }
};

// The core's table of a page's node type: skiff.core asks for it by the
// node's base (skiffOpsOf, found by this namespace), and skiff.bind walks the
// tree through it outside a release build.
namespace detail {
template <class T> [[nodiscard]] T &nodeAs(void *node) { return *static_cast<T *>(node); }
template <class T>
inline constexpr scene::AnyNodeOps kOps{
    +[](void *n) { delete static_cast<T *>(n); },
    scene::kindOf<T>(),
    +[](void *n, void *context, scene::AnyChildVisit visit) {
      scene::eachChild(nodeAs<T>(n), [&](auto &child) { scene::visitAsAny(child, context, visit); });
    },
    +[](void *n, std::uint32_t place, void *context, scene::AnyChildVisit visit) -> bool {
      return scene::childAt(nodeAs<T>(n), place, [&](auto &child) { scene::visitAsAny(child, context, visit); });
    },
    +[](void *) -> bool { return false; },
    scene::BindTableOf<T>::value,
    scene::MarkOf<T>::key,
    &scene::MarkOf<T>::as,
};
} // namespace detail
template <class T>
  requires std::derived_from<T, Node>
[[nodiscard]] const scene::AnyNodeOps &skiffOpsOf(T *) noexcept {
  return detail::kOps<T>;
}

// ---- nodes -------------------------------------------------------------------

// A box: an element with a Spec and nothing of its own -- a plate, a
// spacer -- or, as the scene's Box, a colour with children in it.
template <class... Parts> struct Box : Node {
  std::tuple<Parts...> fParts;
  explicit Box(scene::Spec spec = {})
    requires(sizeof...(Parts) == 0)
  {
    fState.apply(spec);
  }
  explicit Box(scene::Colour colour, Parts... parts) : fParts(std::move(parts)...), fColour(colour) { fState.apply({.background = colour}); }
  void forEachChild(auto &&f) {
    std::apply([&](auto &...each) { (f(each), ...); }, fParts);
  }
  void setColour(scene::Colour colour) {
    fColour = colour;
    fState.apply({.background = colour});
    markDirty();
  }
  [[nodiscard]] scene::Colour colour() const noexcept { return fColour; }
  scene::Colour fColour = 0;
};
template <class... Parts> Box(scene::Colour, Parts...) -> Box<Parts...>;
Box(scene::Spec) -> Box<>;
Box() -> Box<>;

// A stylesheet put into the document, under `into`: what dresses a page's
// elements, written by whoever knows the look -- skiff.widgets.web's theme.
inline dom::Handle mountStylesheet(dom::Handle into, std::string_view css) {
  const dom::Handle style = dom::create("style");
  dom::text(style, css);
  dom::append(into, style);
  return style;
}

// A text: a span whose textContent is the text.
class Text : public Node {
public:
  using Styled = scene::TextStyled;
  using Link = scene::TextLink;
  explicit Text(std::string text, scene::Spec spec = {}) : fText(std::move(text)) { fState.apply(spec); }
  // As the scene's Text is made: its words, their size and colour, bold or not, selectable or not.
  Text(std::string text, float size, scene::Colour colour, bool bold = false, bool selectable = false)
      : fText(std::move(text)), fSize(size), fColour(colour), fBold(bold), fSelectable(selectable) {}
  [[nodiscard]] static constexpr std::string_view tag() { return "span"; }
  void markup(Markup &to) {
    to.attr("class", "skiff-text");
    if (fSize) to.style(css::font_size{css::pixels{*fSize}});
    if (fColour) to.style(css::color{css::argb{*fColour}});
    if (fBold) to.style(css::font_weight{600});
    else to.eraseStyle<css::font_weight>();
    if (fMonospace) to.style(css::font_family{css::ui_monospace{}});
    else to.eraseStyle<css::font_family>();
    if (fSelectable) to.style(css::user_select{css::text{}});
    else to.eraseStyle<css::user_select>();
    if (!fWrapped) to.style(css::white_space{css::nowrap{}});
    else to.eraseStyle<css::white_space>();
    if (fElided || fMaxLines) to.style(css::overflow{css::hidden{}});
    else to.eraseStyle<css::overflow>();
    if (fElided) to.style(css::text_overflow{css::ellipsis{}});
    else to.eraseStyle<css::text_overflow>();
    if (fMaxWidth > 0.0f) to.style(css::max_width{css::pixels{fMaxWidth}});
    // Lines at most: a box of its own kind -- its display the state's, so that
    // hidden it is still none.
    fState.fDisplay = fMaxLines ? std::optional<css::Display>(css::webkit_box{}) : std::nullopt;
    if (fMaxLines) {
      to.style(css::box_orient{css::vertical{}});
      to.style(css::line_clamp{*fMaxLines});
    }
    if (fStyles.empty() && fLinks.empty()) {
      to.text(fText);
      return;
    }
    // Stretches styled or linked: a span (or an a) for each run between the
    // boundaries of the styles and the links, dressed as the scene draws them.
    std::vector<std::size_t> cuts{0, fText.size()};
    for (const Styled &one : fStyles) {
      cuts.push_back(std::min(one.first, fText.size()));
      cuts.push_back(std::min(one.last, fText.size()));
    }
    for (const Link &one : fLinks) {
      cuts.push_back(std::min(one.first, fText.size()));
      cuts.push_back(std::min(one.last, fText.size()));
    }
    std::ranges::sort(cuts);
    cuts.erase(std::ranges::unique(cuts).begin(), cuts.end());
    for (std::size_t i = 0; i + 1 < cuts.size(); ++i) {
      const std::size_t from = cuts[i], to_ = cuts[i + 1];
      const Link *link = nullptr;
      for (const Link &one : fLinks)
        if (one.first <= from && to_ <= one.last) link = &one;
      to.inner(link ? "a" : "span", Part{static_cast<std::uint32_t>(i + 1)}, [&](Markup &run) {
        std::string words = fText.substr(from, to_ - from);
        if (link) {
          run.attr("href", link->target);
          run.style(css::color{css::argb{fLinkColour}});
          if (link->pill) {
            run.attr("class", "skiff-link-pill");
            run.style(css::background_color{css::argb{(fLinkColour & 0x00ffffffu) | 0x30000000u}});
            run.style(css::border_radius{css::sides{css::pixels{6}}});
            run.style(css::padding{css::sides{css::zero{}, css::pixels{4}}});
          }
          if (link->picture) words = link->plain;
        }
        for (const Styled &one : fStyles) {
          if (!(one.first <= from && to_ <= one.last)) continue;
          if (one.strong) run.style(css::font_weight{600});
          if (one.emphasis) run.style(css::font_style{css::italic{}});
          if (one.struck || one.underline)
            run.style(css::text_decoration{css::decoration{one.struck, one.underline}});
          if (one.code) {
            run.style(css::font_family{css::ui_monospace{}});
            run.style(css::background_color{css::rgba{255,255,255,0.08}});
            run.style(css::border_radius{css::sides{css::pixels{3}}});
            if (one.block) run.style(css::display{css::block{}});
          }
          if (one.quote) {
            run.style(css::color{css::argb{fQuoteColour}});
            if (one.first == from) {
              run.style(css::border_left{css::line{css::pixels{2}, css::argb{fQuoteColour}}});
              run.style(css::padding_left{css::pixels{6}});
            }
          }
          if (one.marked) run.style(css::background_color{css::argb{(fQuoteColour & 0x00ffffffu) | 0x40000000u}});
          if (one.spoiler) {
            run.attr("class", "skiff-spoiler");
            run.style(css::background_color{css::rgba{128,128,128,0.6}});
            run.style(css::color{css::transparent{}});
          }
        }
        run.text(words);
      });
    }
  }
  void setText(std::string text) {
    if (text != fText) {
      fText = std::move(text);
      markDirty();
    }
  }
  [[nodiscard]] const std::string &text() const noexcept { return fText; }
  void setColour(scene::Colour colour) {
    fColour = colour;
    markDirty();
  }
  [[nodiscard]] scene::Colour colour() const noexcept { return fColour.value_or(0xffffffffu); }
  void setFontSize(float size) {
    fSize = size;
    markDirty();
  }
  void setSize(float size) { setFontSize(size); }
  void setBold(bool bold) {
    if (bold != fBold) {
      fBold = bold;
      markDirty();
    }
  }
  [[nodiscard]] bool bold() const noexcept { return fBold; }
  void setMonospace(bool monospace) {
    fMonospace = monospace;
    markDirty();
  }
  void setSelectable(bool selectable) {
    fSelectable = selectable;
    markDirty();
  }
  void setSelectionColour(scene::Colour) {}
  void setStyles(std::vector<Styled> styles, scene::Colour quoteColour) {
    fStyles = std::move(styles);
    fQuoteColour = quoteColour;
    markDirty();
  }
  [[nodiscard]] const std::vector<Styled> &styles() const noexcept { return fStyles; }
  void setLinks(std::vector<Link> links, scene::Colour colour) {
    fLinks = std::move(links);
    fLinkColour = colour;
    markDirty();
  }
  [[nodiscard]] const std::vector<Link> &links() const noexcept { return fLinks; }
  void setMaxWidth(float width) {
    fMaxWidth = width;
    markDirty();
  }
  void setShrinksToLines(bool) {}
  void setWrapped(bool wrapped) {
    fWrapped = wrapped;
    markDirty();
  }
  void setElided(bool elided) {
    fElided = elided;
    markDirty();
  }
  void setMaxLines(std::optional<int> lines) {
    fMaxLines = lines;
    markDirty();
  }
  template <class Pictures> void setPictures(Pictures) {}

private:
  std::string fText;
  std::optional<float> fSize;
  std::optional<scene::Colour> fColour;
  bool fBold = false;
  bool fSelectable = false;
  bool fMonospace = false;
  bool fWrapped = true;
  bool fElided = false;
  std::optional<int> fMaxLines;
  float fMaxWidth = 0.0f;
  std::vector<Styled> fStyles;
  std::vector<Link> fLinks;
  scene::Colour fQuoteColour = 0xff8ab4f8u;
  scene::Colour fLinkColour = 0xff8ab4f8u;
};

// A canvas: an element a node draws on, through a painter, when it is
// synced -- the node's own paint(painter) (not `draw`, which is the scene's
// own hook on every node), as a Box draws itself on the scene. The painter's words are the scene's painter's too (skiff.nodes'
// Canvas), so a drawing is written once for either. A click or a context
// menu on it comes to the node as pressed(Press) -- where, which button --
// and then as its press (onPress), as any control's.
class CanvasPainter {
public:
  // What was drawn stays until drawn over: a node may draw only what changed.
  static constexpr bool kRetains = true;
  explicit CanvasPainter(Markup &to) : fTo(&to) {}
  void clear(scene::Colour colour) { fTo->drawn(draw::clear{colour}); }
  void fillPolygon(std::span<const scene::Point> points, scene::Colour colour) {
    path(points);
    fTo->drawn(draw::fill{colour});
  }
  void strokePolygon(std::span<const scene::Point> points, float width, scene::Colour colour) {
    path(points);
    fTo->drawn(draw::stroke{width, colour});
  }
  void line(scene::Point a, scene::Point b, float width, scene::Colour colour) {
    fTo->drawn(draw::begin{});
    fTo->drawn(draw::move{a.fX, a.fY});
    fTo->drawn(draw::line{b.fX, b.fY});
    fTo->drawn(draw::stroke{width, colour});
  }
  void circle(scene::Point centre, float radius, scene::Colour colour) { fTo->drawn(draw::circle{centre.fX, centre.fY, radius, colour}); }
  void text(scene::Point at, std::string_view text, float size, scene::Colour colour) {
    fTo->drawn(draw::text{at.fX, at.fY, size, colour, std::string(text)});
  }

private:
  void path(std::span<const scene::Point> points) {
    fTo->drawn(draw::begin{});
    for (std::size_t i = 0; i < points.size(); ++i) {
      if (i == 0) fTo->drawn(draw::move{points[i].fX, points[i].fY});
      else fTo->drawn(draw::line{points[i].fX, points[i].fY});
    }
    fTo->drawn(draw::close{});
  }
  Markup *fTo;
};
struct Canvas : Node {
  struct Press {
    scene::Point at;
    int button = 0;  // 0 the main, 2 the secondary, as the document numbers them
  };
  [[nodiscard]] static constexpr std::string_view tag() { return "canvas"; }
  void markup(this auto &self, Markup &to) {
    to.attr("class", "skiff-canvas");
    // Its size an attribute too, so that a page written as HTML has it (the
    // browser's page writes only what changed: the same size is not set
    // again, which would clear what is drawn).
    to.attr("width", std::to_string(self.fWidth));
    to.attr("height", std::to_string(self.fHeight));
    to.listen("click");
    to.listen("contextmenu");
    if (self.fResize) {
      to.drawn(draw::size{self.fWidth, self.fHeight});
      self.fResize = false;
    }
    CanvasPainter painter(to);
    self.paint(painter);
  }
  // What the document sent for a pointer event: "x,y,button".
  [[nodiscard]] static std::optional<Press> pressOf(std::string_view value) {
    Press press;
    float *fields[] = {&press.at.fX, &press.at.fY};
    std::size_t at = 0;
    for (float *f : fields) {
      const std::size_t comma = value.find(',', at);
      if (comma == std::string_view::npos) return std::nullopt;
      if (std::from_chars(value.data() + at, value.data() + comma, *f).ec != std::errc{}) return std::nullopt;
      at = comma + 1;
    }
    if (std::from_chars(value.data() + at, value.data() + value.size(), press.button).ec != std::errc{}) return std::nullopt;
    return press;
  }
  [[nodiscard]] bool onDom(this auto &self, Part, std::string_view event, std::string_view value) {
    if (event != "click" && event != "contextmenu") return false;
    const std::optional<Press> press = pressOf(value);
    if (!press) return false;
    if constexpr (requires { self.pressed(*press); }) {
      self.pressed(*press);
      return true;
    }
    return false;
  }
  void setSize(int width, int height) {
    if (width != fWidth || height != fHeight) {
      fWidth = width;
      fHeight = height;
      fResize = true;
      markDirty();
    }
  }
  [[nodiscard]] int width() const noexcept { return fWidth; }
  [[nodiscard]] int height() const noexcept { return fHeight; }
  void redraw() { markDirty(); }

  int fWidth = 1, fHeight = 1;
  bool fResize = true;
};

// A stack: a flex box of its parts, down or across, with a gap between them.
struct Look {
  bool fHorizontal = false;
  float fGap = 0.0f;
  scene::Spec fSpec{};
};
[[nodiscard]] inline Look vbox(float gap = 0.0f, scene::Spec spec = {}) { return {false, gap, std::move(spec)}; }
[[nodiscard]] inline Look hbox(float gap = 0.0f, scene::Spec spec = {}) { return {true, gap, std::move(spec)}; }
template <class... Parts> struct Stack : Node {
  std::tuple<Parts...> fParts;
  Look fLook;
  explicit Stack(Look look, Parts... parts) : fParts(std::move(parts)...), fLook(std::move(look)) {
    fState.fDisplay = css::flex_box{};
    fState.apply(fLook.fSpec);
  }
  void forEachChild(auto &&f) {
    std::apply([&](auto &...each) { (f(each), ...); }, fParts);
  }
  void markup(Markup &to) {
    to.attr("class", "skiff-stack");
    to.style(css::display{css::flex_box{}});
    to.style(fLook.fHorizontal ? css::flex_direction{css::row{}} : css::flex_direction{css::column{}});
    if (fLook.fGap > 0.0f) to.style(css::gap{css::pixels{fLook.fGap}});
    // Across its way, a child is its own size -- as in a scene's flow -- unless it fills or grows there.
    to.style(fLook.fHorizontal ? css::align_items{css::center{}} : css::align_items{css::flex_start{}});
  }
  void setGap(float gap) {
    fLook.fGap = gap;
    markDirty();
  }
  void setHorizontal() {
    fLook.fHorizontal = true;
    markDirty();
  }
};
template <class... Parts> [[nodiscard]] Stack<Parts...> column(Look look, Parts... parts) {
  if (look.fHorizontal) look.fHorizontal = false;
  return Stack<Parts...>(std::move(look), std::move(parts)...);
}
template <class... Parts>
  requires(sizeof...(Parts) > 0 && !std::same_as<std::tuple_element_t<0, std::tuple<Parts...>>, Look>)
[[nodiscard]] Stack<Parts...> column(Parts... parts) {
  return Stack<Parts...>(vbox(), std::move(parts)...);
}
template <class... Parts> [[nodiscard]] Stack<Parts...> row(Look look, Parts... parts) {
  look.fHorizontal = true;
  return Stack<Parts...>(std::move(look), std::move(parts)...);
}
template <class... Parts>
  requires(sizeof...(Parts) > 0 && !std::same_as<std::tuple_element_t<0, std::tuple<Parts...>>, Look>)
[[nodiscard]] Stack<Parts...> row(Parts... parts) {
  return Stack<Parts...>(hbox(), std::move(parts)...);
}

// ---- flows, scrolling, pictures, icons ------------------------------------------

[[nodiscard]] inline std::string_view justified(const scene::Justify &how) {
  return spl::visit(spl::overloaded{[](const scene::justify::start &) { return std::string_view("flex-start"); },
                                    [](const scene::justify::middle &) { return std::string_view("center"); },
                                    [](const scene::justify::end &) { return std::string_view("flex-end"); },
                                    [](const scene::justify::space_between &) { return std::string_view("space-between"); },
                                    [](const scene::justify::space_around &) { return std::string_view("space-around"); }},
                    how);
}

// A flow: its children along a way, wrapped at its edge where they do not
// fit, spaced, aligned across the way and justified along it -- the
// browser's flexbox, told by the scene's FlowOptions.
template <class... Children> struct Flow : Node {
  std::tuple<Children...> fParts;
  scene::FlowOptions fOptions;
  Look fLook;  // its way, for its children: what a grow means in it
  explicit Flow(scene::FlowOptions options, Children... children) : fParts(std::move(children)...), fOptions(options) {
    fState.fDisplay = css::flex_box{};
    fLook.fHorizontal = spl::holds_alternative<scene::direction::horizontal>(fOptions.direction);
  }
  void forEachChild(auto &&f) {
    std::apply([&](auto &...each) { (f(each), ...); }, fParts);
  }
  void setOptions(scene::FlowOptions options) {
    fOptions = options;
    fLook.fHorizontal = spl::holds_alternative<scene::direction::horizontal>(fOptions.direction);
    markDirty();
  }
  void setSpacing(float x, float y) {
    fOptions.spacingX = x;
    fOptions.spacingY = y;
    markDirty();
  }
  void setWrap(bool wrap) {
    fOptions.wrap = wrap;
    markDirty();
  }
  void setCrossAlign(scene::Align at) {
    fOptions.crossAlign = at;
    markDirty();
  }
  void setJustify(scene::Justify how) {
    fOptions.justify = how;
    markDirty();
  }
  void markup(Markup &to) {
    to.attr("class", "skiff-flow");
    to.style(fLook.fHorizontal ? css::flex_direction{css::row{}} : css::flex_direction{css::column{}});
    to.style(fOptions.wrap ? css::flex_wrap{css::wrap{}} : css::flex_wrap{css::nowrap{}});
    to.style(css::column_gap{css::pixels{fOptions.spacingX}});
    to.style(css::row_gap{css::pixels{fOptions.spacingY}});
    to.style(css::align_items{cssAlignment(fOptions.crossAlign)});
    to.style(css::justify_content{fOptions.centreRows ? css::Justification{css::center{}} : cssJustification(fOptions.justify)});
    to.style(css::position{css::relative{}});
  }
};
template <class... Children> Flow(scene::FlowOptions, Children...) -> Flow<Children...>;

// A scroll container: its children in a column -- or a row -- scrolled by
// the browser, the offset it is at read back from its scroll events; told
// to scroll to an offset or to its end. The scene's names, for a page
// written against them; what the browser does by itself is nothing here.
template <class... Children> struct ScrollContainer : Node {
  std::tuple<Children...> fParts;
  Look fLook;
  explicit ScrollContainer(Children... children) : fParts(std::move(children)...) { fState.fDisplay = css::flex_box{}; }
  void forEachChild(auto &&f) {
    std::apply([&](auto &...each) { (f(each), ...); }, fParts);
  }
  void setHorizontal() {
    fLook.fHorizontal = true;
    markDirty();
  }
  void markup(Markup &to) {
    to.attr("class", "skiff-scroll");
    to.listen("scroll");
    to.style(fLook.fHorizontal ? css::flex_direction{css::row{}} : css::flex_direction{css::column{}});
    to.style(fLook.fHorizontal ? css::overflow_x{css::auto_{}} : css::overflow_x{css::hidden{}});
    to.style(fLook.fHorizontal ? css::overflow_y{css::hidden{}} : css::overflow_y{css::auto_{}});
    to.style(css::position{css::relative{}});
    if (fWanted) {
      to.scroll(*fWanted);
      fWanted.reset();
    }
  }
  void scrollTo(float offset) {
    fWanted = offset;
    fCurrent = offset;
    markDirty();
  }
  void setCurrent(float offset) { scrollTo(offset); }
  void seeAt(float offset) { scrollTo(offset); }
  void scrollToStart() { scrollTo(0.0f); }
  void scrollToEnd(bool = true) {
    fWanted = -1.0f;
    markDirty();
  }
  [[nodiscard]] float current() const noexcept { return fCurrent; }
  [[nodiscard]] float extent() const noexcept { return fExtent; }
  [[nodiscard]] bool moving() const noexcept { return false; }
  [[nodiscard]] bool atRest() const noexcept { return true; }
  [[nodiscard]] bool glidingToEnd() const noexcept { return fWanted && *fWanted < 0.0f; }
  void setCopiesOnScroll(bool) {}
  void setHoldsInView(bool) {}
  void setDrawsAhead(bool) {}
  // Scrolled by the user: where it is now -- not a press.
  bool onDom(Part, std::string_view event, std::string_view value) {
    if (event != "scroll") return false;
    fCurrent = std::strtof(std::string(value).c_str(), nullptr);
    return false;
  }
  std::optional<float> fWanted;
  float fCurrent = 0.0f;
  float fExtent = 0.0f;
};
template <class... Children> ScrollContainer(Children...) -> ScrollContainer<Children...>;

// A picture's source: what has it, asked as the page is synced -- a Picture
// where it is, nothing where it is not (yet).
template <class Source>
concept PictureSource = std::copy_constructible<Source> && requires(const Source &source) {
  { source() } -> std::convertible_to<const scene::Picture *>;
};
// A picture in its box, fitting it as said (object-fit): an img, its source
// asked at every sync until it has one.
template <PictureSource Source> struct Image : Node {
  explicit Image(Source source, scene::Fit how = scene::fit::cover{}) : fSource(std::move(source)), fFit(how) {}
  [[nodiscard]] static constexpr std::string_view tag() { return "img"; }
  void setSource(Source source) {
    fSource = std::move(source);
    markDirty();
  }
  void keepBox(bool kept = true) { fBoxKept = kept; }
  [[nodiscard]] const Source &source() const { return fSource; }
  [[nodiscard]] const scene::Picture *picture() const {
    const scene::Picture *found = fSource();
    return found && !found->url.empty() ? found : nullptr;
  }
  [[nodiscard]] bool wantsSync() const { return fShown.empty(); }
  void markup(Markup &to) {
    to.attr("class", "skiff-image");
    const scene::Picture *found = picture();
    fShown = found ? found->url : std::string();
    if (!fShown.empty()) to.attr("src", fShown);
    to.style(spl::visit(spl::overloaded{[](scene::fit::contain) { return css::object_fit{css::contain{}}; },
                                       [](scene::fit::cover) { return css::object_fit{css::cover{}}; }}, fFit));
  }

private:
  Source fSource;
  scene::Fit fFit;
  std::string fShown;
  bool fBoxKept = false;
};

// An icon: its marks as an SVG's elements about the middle of its box (the
// viewBox is centred, as the scene draws them), in the icon's colour or a
// mark's own; rotated about the middle.
struct Icon : Node {
  explicit Icon(scene::IconShape shape, scene::Colour colour = 0xffffffffu, scene::Spec spec = {}) : fShape(std::move(shape)), fColour(colour) {
    fState.apply(spec);
  }
  [[nodiscard]] static constexpr std::string_view tag() { return "svg"; }
  void setShape(scene::IconShape shape) {
    fShape = std::move(shape);
    markDirty();
  }
  void setColour(scene::Colour colour) {
    if (colour != fColour) {
      fColour = colour;
      markDirty();
    }
  }
  [[nodiscard]] scene::Colour colour() const noexcept { return fColour; }
  void markup(Markup &to) {
    to.attr("class", "skiff-icon");
    const float w = fState.fSpec.width.value_or(24.0f), h = fState.fSpec.height.value_or(24.0f);
    to.attr("width", number(w));
    to.attr("height", number(h));
    to.attr("viewBox", number(-w / 2.0f) + " " + number(-h / 2.0f) + " " + number(w) + " " + number(h));
    // Its marks in a group, the group turned: the group Part 1, the marks after it.
    to.inner("g", Part{1}, [&](Markup &group) {
      if (fShape.rotation != 0.0f) group.attr("transform", "rotate(" + number(fShape.rotation) + ")");
      std::uint32_t at = 2;
      for (const scene::Mark &one : fShape.marks) {
        spl::visit([&](const auto &shape) {
          group.inner(markTag(shape), Part{at++}, [&](Markup &made) {
            markShape(made, shape);
            const std::string colour = rgba(one.colour.value_or(fColour));
            if (one.filled) {
              made.attr("fill", colour);
              made.attr("stroke", "none");
            } else {
              made.attr("fill", "none");
              made.attr("stroke", colour);
              made.attr("stroke-width", number(one.width));
              made.attr("stroke-linecap", "round");
              made.attr("stroke-linejoin", "round");
            }
          });
        }, one.shape);
      }
    });
  }

private:
  static std::string_view markTag(const scene::mark::line &) { return "line"; }
  static std::string_view markTag(const scene::mark::circle &) { return "circle"; }
  static std::string_view markTag(const scene::mark::rect &) { return "rect"; }
  static std::string_view markTag(const scene::mark::arc &) { return "path"; }
  static std::string_view markTag(const scene::mark::path &) { return "path"; }
  static void markShape(Markup &h, const scene::mark::line &one) {
    h.attr("x1", number(one.x1));
    h.attr("y1", number(one.y1));
    h.attr("x2", number(one.x2));
    h.attr("y2", number(one.y2));
  }
  static void markShape(Markup &h, const scene::mark::circle &one) {
    h.attr("cx", number(one.x));
    h.attr("cy", number(one.y));
    h.attr("r", number(one.radius));
  }
  static void markShape(Markup &h, const scene::mark::rect &one) {
    h.attr("x", number(one.left));
    h.attr("y", number(one.top));
    h.attr("width", number(one.right - one.left));
    h.attr("height", number(one.bottom - one.top));
    if (one.radius > 0.0f) {
      h.attr("rx", number(one.radius));
      h.attr("ry", number(one.radius));
    }
  }
  // An arc of the oval in its box, from a start angle through a sweep (degrees, clockwise), as Skia draws one.
  static void markShape(Markup &h, const scene::mark::arc &one) {
    const float rx = (one.right - one.left) / 2.0f, ry = (one.bottom - one.top) / 2.0f;
    const float cx = (one.left + one.right) / 2.0f, cy = (one.top + one.bottom) / 2.0f;
    const float sweep = std::clamp(one.sweep, -359.99f, 359.99f);
    const float toRadians = std::numbers::pi_v<float> / 180.0f;
    const float a0 = one.start * toRadians, a1 = (one.start + sweep) * toRadians;
    h.attr("d", "M" + number(cx + rx * std::cos(a0)) + " " + number(cy + ry * std::sin(a0)) + " A" + number(rx) + " " + number(ry) + " 0 " +
                    (std::abs(sweep) > 180.0f ? "1" : "0") + " " + (sweep > 0.0f ? "1" : "0") + " " + number(cx + rx * std::cos(a1)) + " " +
                    number(cy + ry * std::sin(a1)));
  }
  static void markShape(Markup &h, const scene::mark::path &one) {
    std::string d;
    for (const scene::PathStep &step : one.steps) {
      spl::visit(spl::overloaded{[&](const scene::path_step::move &at) { d += "M" + number(at.x) + " " + number(at.y); },
                                 [&](const scene::path_step::line &at) { d += "L" + number(at.x) + " " + number(at.y); },
                                 [&](const scene::path_step::cubic &at) {
                                   d += "C" + number(at.x1) + " " + number(at.y1) + " " + number(at.x2) + " " + number(at.y2) + " " + number(at.x) +
                                        " " + number(at.y);
                                 },
                                 [&](const scene::path_step::close &) { d += "Z"; }},
                 step);
    }
    h.attr("d", d);
  }
  scene::IconShape fShape;
  scene::Colour fColour;
};

// ---- figures: shapes as nodes ----------------------------------------------
//
// A figure is an <svg> of shapes, each a node of its own -- a polygon, a
// polyline, a line, a circle -- with the points, the fill, the stroke it has
// now, written to its element when they move; where the figure's stylesheet
// says so, the browser transitions them. A shape is bound to a model as any
// node is, and a list of them (group) is as many as the model has. The
// scene has the same shapes (skiff.nodes' Figure), drawn by Skia.
[[nodiscard]] inline std::string hexOf(scene::Colour c) {
  if (((c >> 24) & 0xffu) == 0) return "none";
  return std::format("#{:02x}{:02x}{:02x}", (c >> 16) & 0xffu, (c >> 8) & 0xffu, c & 0xffu);
}
[[nodiscard]] inline std::string pointsOf(std::span<const scene::Point> points) {
  std::string out;
  for (const scene::Point &p : points) out += number(p.fX) + "," + number(p.fY) + " ";
  if (!out.empty()) out.pop_back();
  return out;
}
// What every shape has: a fill, a stroke of a width, an opacity, a class
// for the stylesheet to know it by. Written as attributes, which the
// stylesheet's transitions apply to as they change.
struct Shape : Node {
  scene::Colour fFill = 0xffffffffu, fStroke = 0;
  float fStrokeWidth = 0.0f, fOpacity = 1.0f;
  std::string fClass;
  void setFill(scene::Colour fill) { change(fFill, fill); }
  void setStroke(scene::Colour stroke, float width) {
    change(fStroke, stroke);
    change(fStrokeWidth, width);
  }
  void setOpacity(float opacity) { change(fOpacity, opacity); }
  void setClass(std::string name) { change(fClass, std::move(name)); }
  // A style of the shape's own, beyond its fill and stroke: an offset-path,
  // a dash, a transition -- written as given.
  void style(css::Declaration one) {
    if (css::set(fStyles, std::move(one))) markDirty();
  }
  template <class Property> void eraseStyle() {
    if (css::erase<Property>(fStyles)) markDirty();
  }
  void style(std::string name, std::string value) {
    if (css::set(fStyles, name, value)) markDirty();
  }
  css::Declarations fStyles;
  void markupShape(Markup &to) {
    for (const auto &one : fStyles) to.style(one);
    to.attr("fill", hexOf(fFill));
    to.attr("stroke", hexOf(fStroke));
    to.attr("stroke-width", number(fStrokeWidth));
    if (fOpacity < 1.0f) to.attr("opacity", number(fOpacity));
    if (!fClass.empty()) to.attr("class", fClass);
  }
  template <class V> void change(V &field, V value) {
    if (field != value) {
      field = std::move(value);
      markDirty();
    }
  }
};
class Polygon : public Shape {
public:
  explicit Polygon(std::vector<scene::Point> points = {}, scene::Colour fill = 0xffffffffu) : fPoints(std::move(points)) { fFill = fill; }
  [[nodiscard]] static constexpr std::string_view tag() { return "polygon"; }
  void setPoints(std::vector<scene::Point> points) { change(fPoints, std::move(points)); }
  [[nodiscard]] const std::vector<scene::Point> &points() const noexcept { return fPoints; }
  void markup(Markup &to) {
    to.attr("points", pointsOf(fPoints));
    markupShape(to);
  }

private:
  std::vector<scene::Point> fPoints;
};
class Polyline : public Shape {
public:
  explicit Polyline(std::vector<scene::Point> points = {}, scene::Colour stroke = 0xffffffffu, float width = 1.0f) : fPoints(std::move(points)) {
    fFill = 0;
    fStroke = stroke;
    fStrokeWidth = width;
  }
  [[nodiscard]] static constexpr std::string_view tag() { return "polyline"; }
  void setPoints(std::vector<scene::Point> points) { change(fPoints, std::move(points)); }
  [[nodiscard]] const std::vector<scene::Point> &points() const noexcept { return fPoints; }
  void markup(Markup &to) {
    to.attr("points", pointsOf(fPoints));
    markupShape(to);
  }

private:
  std::vector<scene::Point> fPoints;
};
class Line : public Shape {
public:
  Line(scene::Point a = {}, scene::Point b = {}, scene::Colour stroke = 0xffffffffu, float width = 1.0f) : fA(a), fB(b) {
    fFill = 0;
    fStroke = stroke;
    fStrokeWidth = width;
  }
  [[nodiscard]] static constexpr std::string_view tag() { return "line"; }
  void setEnds(scene::Point a, scene::Point b) {
    if (a.fX != fA.fX || a.fY != fA.fY || b.fX != fB.fX || b.fY != fB.fY) {
      fA = a;
      fB = b;
      markDirty();
    }
  }
  void markup(Markup &to) {
    to.attr("x1", number(fA.fX));
    to.attr("y1", number(fA.fY));
    to.attr("x2", number(fB.fX));
    to.attr("y2", number(fB.fY));
    markupShape(to);
  }

private:
  scene::Point fA, fB;
};
class Circle : public Shape {
public:
  Circle(scene::Point centre = {}, float radius = 1.0f, scene::Colour fill = 0xffffffffu) : fCentre(centre), fRadius(radius) { fFill = fill; }
  [[nodiscard]] static constexpr std::string_view tag() { return "circle"; }
  void setCentre(scene::Point centre) {
    if (centre.fX != fCentre.fX || centre.fY != fCentre.fY) {
      fCentre = centre;
      markDirty();
    }
  }
  void setRadius(float radius) { change(fRadius, radius); }
  [[nodiscard]] scene::Point centre() const noexcept { return fCentre; }
  void markup(Markup &to) {
    to.attr("cx", number(fCentre.fX));
    to.attr("cy", number(fCentre.fY));
    to.attr("r", number(fRadius));
    markupShape(to);
  }

private:
  scene::Point fCentre;
  float fRadius;
};
// A layer: shapes together as one node -- an SVG group of its parts -- for
// a row of a list that is more than one shape, or for shapes shown and
// hidden together.
template <class... Parts> struct Layer : Node {
  std::tuple<Parts...> fParts;
  explicit Layer(Parts... parts) : fParts(std::move(parts)...) {}
  [[nodiscard]] static constexpr std::string_view tag() { return "g"; }
  void forEachChild(auto &&f) {
    std::apply([&](auto &...each) { (f(each), ...); }, fParts);
  }
};
template <class... Parts> [[nodiscard]] Layer<Parts...> layer(Parts... parts) { return Layer<Parts...>(std::move(parts)...); }

// The figure: an svg of its parts, of a size in CSS pixels, its own
// coordinates the same.
template <class... Parts> struct Figure : Node {
  using Press = Canvas::Press;  // where and which button, as a Canvas has it
  std::tuple<Parts...> fParts;
  float fWidth, fHeight;
  Figure(float width, float height, Parts... parts) : fParts(std::move(parts)...), fWidth(width), fHeight(height) {}
  [[nodiscard]] static constexpr std::string_view tag() { return "svg"; }
  void forEachChild(auto &&f) {
    std::apply([&](auto &...each) { (f(each), ...); }, fParts);
  }
  void setSize(float width, float height) {
    if (width != fWidth || height != fHeight) {
      fWidth = width;
      fHeight = height;
      markDirty();
    }
  }
  // Its class, for a stylesheet to know it by: "skiff-figure" and what the figure adds.
  void setClass(std::string name) {
    if (name != fClass) {
      fClass = std::move(name);
      markDirty();
    }
  }
  std::string fClass = "skiff-figure";

  // A click or a context menu on the figure: pressed(Press) on the figure
  // that has it -- where, in its own coordinates, and which button -- then
  // its press (onPress), as a Canvas has it.
  [[nodiscard]] bool onDom(this auto &self, Part, std::string_view event, std::string_view value) {
    if (event != "click" && event != "contextmenu") return false;
    const std::optional<Canvas::Press> press = Canvas::pressOf(value);
    if (!press) return false;
    if constexpr (requires { self.pressed(*press); }) {
      self.pressed(*press);
      return true;
    }
    return false;
  }
  void markup(Markup &to) {
    to.attr("class", fClass);
    to.listen("click");
    to.listen("contextmenu");
    to.attr("width", number(fWidth));
    to.attr("height", number(fHeight));
    to.attr("viewBox", "0 0 " + number(fWidth) + " " + number(fHeight));
  }
};
template <class... Parts> [[nodiscard]] Figure<Parts...> figure(float width, float height, Parts... parts) {
  return Figure<Parts...>(width, height, std::move(parts)...);
}

// ---- a list's rows ------------------------------------------------------------
//
// A row per element of a model's list (model::Keyed), made by the make given
// as the elements come, kept while they stay, gone with them: skiff.bind's
// Each, with a container of the page's own. The rows are its children, as
// the list has them now; the page mounts the new ones and keeps them in the
// list's order.
struct Rows : Node {
  Look fLook;
  std::string_view fTag = "div";
  bool fFlex = true;
  std::vector<dom::Handle> fShownRows;  // the rows' elements as last appended, in order
  explicit Rows(Look look, std::string_view tag = "div", bool flex = true) : fLook(std::move(look)), fTag(tag), fFlex(flex) {
    if (fFlex) fState.fDisplay = css::flex_box{};
    fState.apply(fLook.fSpec);
  }
  [[nodiscard]] std::string_view tag() const noexcept { return fTag; }
  void forEachChild(this auto &self, auto &&f) {
    if constexpr (requires { self.fRows; }) f(self.fRows);
  }
  void markup(Markup &to) {
    if (!fFlex) return;
    to.attr("class", "skiff-stack");
    to.style(css::display{css::flex_box{}});
    to.style(fLook.fHorizontal ? css::flex_direction{css::row{}} : css::flex_direction{css::column{}});
    if (fLook.fGap > 0.0f) to.style(css::gap{css::pixels{fLook.fGap}});
    // Across its way, a child is its own size -- as in a scene's flow -- unless it fills or grows there.
    to.style(fLook.fHorizontal ? css::align_items{css::center{}} : css::align_items{css::flex_start{}});
  }
};
namespace detail {
// How a row is made for an element: from the element where the make takes
// one, else from nothing. As skiff.compose has it.
template <class T, class F> struct MakeRow {
  F fMake;
  auto operator()(const T &value) const
    requires std::invocable<const F &, const T &>
  {
    return fMake(value);
  }
  auto operator()(const T &) const
    requires(!std::invocable<const F &, const T &>)
  {
    return fMake();
  }
};
template <class T, class F> using RowOf = std::invoke_result_t<const MakeRow<T, F> &, const T &>;
} // namespace detail
// The rows of a list as a stack, down (vbox) or across.
template <class Key, class T, class F> [[nodiscard]] auto each(F make, Look look = vbox()) {
  using Row = detail::RowOf<T, F>;
  return bind::Each<Key, T, Row, Rows, detail::MakeRow<T, F>>(detail::MakeRow<T, F>{std::move(make)}, Rows(std::move(look)));
}
// The rows of a list as an SVG group: for the shapes of a figure.
template <class Key, class T, class F> [[nodiscard]] auto group(F make) {
  using Row = detail::RowOf<T, F>;
  return bind::Each<Key, T, Row, Rows, detail::MakeRow<T, F>>(detail::MakeRow<T, F>{std::move(make)}, Rows(vbox(), "g", false));
}

// ---- the model's kinds, around a node --------------------------------------
//
// As skiff.compose spells them for a scene, for a page: the kinds themselves
// are skiff.bind's, written once for every backend.

template <class Want, class N>
  requires std::move_constructible<N>
[[nodiscard]] bind::Bound<Want, N> bound(N node) {
  return bind::Bound<Want, N>(std::move(node));
}
template <class Within, class Handlers, class N, class... Keys>
[[nodiscard]] bind::Scoped<Within, Handlers, N, Keys...> scoped(Handlers handlers, N node, Keys... keys) {
  return bind::Scoped<Within, Handlers, N, Keys...>(std::move(handlers), std::move(node), std::move(keys)...);
}
template <class T, class Handlers, class N>
[[nodiscard]] bind::Local<T, Handlers, N> local(Handlers handlers, N node, T initial = {}) {
  return bind::Local<T, Handlers, N>(std::move(handlers), std::move(node), std::move(initial));
}
// A node with its spec applied: a leaf said as it is put in its place.
template <class N>
  requires std::derived_from<N, Node>
[[nodiscard]] N styled(scene::Spec spec, N node) {
  node.apply(spec);
  return node;
}
// A node read through a function of the part: what the part is, made into
// what the node reads. As skiff.compose spells it for a scene.
template <class Compute, class N> struct Projected : N {
  Compute fCompute;
  Projected(Compute compute, N node) : N(std::move(node)), fCompute(std::move(compute)) {}
  template <class T> void read(const T &value) { N::read(fCompute(value)); }
};
template <class Want, class Compute, class N>
[[nodiscard]] auto projected(Compute compute, N node) {
  return ::skiff::web::bound<Want>(Projected<Compute, N>(std::move(compute), std::move(node)));
}
// A node whose Spec is read from the part: shown, sized, coloured by it.
template <class N> struct SpecOf : N {
  explicit SpecOf(N node) : N(std::move(node)) {}
  void read(const scene::Spec &spec) { this->apply(spec); }
};
template <class Want, class Compute, class N>
[[nodiscard]] auto spec_for(Compute compute, N node) {
  return ::skiff::web::projected<Want>(std::move(compute), SpecOf<N>(std::move(node)));
}
// A text read from the part: its words.
struct TextOf : Text {
  using Text::Text;
  explicit TextOf(Text text) : Text(std::move(text)) {}
  void read(const std::string &words) { this->setText(words); }
};
template <class Want, class Compute>
[[nodiscard]] auto text_for(Compute compute, Text text) {
  return ::skiff::web::projected<Want>(std::move(compute), TextOf(std::move(text)));
}
// A node reading what is computed from parts: computed again only where
// one of them moved (skiff.bind's Derived).
template <class... Reads, class Compute, class N>
[[nodiscard]] auto derived(Compute compute, N node) {
  return bind::Derived<Compute, N, Reads...>(std::move(node), std::move(compute));
}
// The scene's erasure of a node, where a page has none: the node itself.
template <class N> [[nodiscard]] N erased(N node) { return node; }
// A swipe the scene takes on a node: a page has no swipes of its own (the
// browser's are the browser's), so the node stands as it is.
template <class Act, class N> [[nodiscard]] N flicked(float, Act, N node) { return node; }

// What a scope answers an event with: the handler for E, given the event
// and the scope's place, either, or neither.
template <class E, class F> struct Handle {
  F fAnswer;
  template <class P>
    requires std::invocable<const F &, const E &, const P &>
  auto on(const E &event, const P &place) const {
    return fAnswer(event, place);
  }
  template <class P>
    requires(!std::invocable<const F &, const E &, const P &> && std::invocable<const F &, const P &>)
  auto on(const E &, const P &place) const {
    return fAnswer(place);
  }
  template <class P>
    requires(!std::invocable<const F &, const E &, const P &> && !std::invocable<const F &, const P &> && std::invocable<const F &, const E &>)
  auto on(const E &event, const P &) const {
    return fAnswer(event);
  }
  template <class P>
    requires(!std::invocable<const F &, const E &, const P &> && !std::invocable<const F &, const P &> && !std::invocable<const F &, const E &> &&
             std::invocable<const F &>)
  auto on(const E &, const P &) const {
    return fAnswer();
  }
};
template <class E, class F> [[nodiscard]] Handle<E, F> handle(F answer) { return {std::move(answer)}; }
template <class... H> struct Handlers : H... {
  using H::on...;
};
template <class... H> [[nodiscard]] Handlers<H...> handlers(H... each) { return {std::move(each)...}; }
// A part of the model kept by the view it is made over: a scope over it,
// with the handlers that answer what is sent within -- and the model the
// page is bound to holds it because the view says so (bind::ModelOf). As
// skiff.compose's.
template <class T, class Handlers, class N>
  requires(!std::derived_from<Handlers, Node>)
[[nodiscard]] bind::Stated<T, Handlers, N> state(Handlers handlers, N node) {
  return bind::Stated<T, Handlers, N>(std::move(handlers), std::move(node));
}
template <class T, class N>
  requires std::derived_from<N, Node>
[[nodiscard]] auto state(N node) {
  return ::skiff::web::state<T>(Handlers<>{}, std::move(node));
}

// A view named where it is written (SKIFF_NAMED): a type of its own over
// what the expression made, read, bound and walked the same, and written to
// the page under its name (data-view) so that the document reads as the
// source does. Its content's handlers are declared again at its level, as
// the binding's kinds declare them.
template <class Self, class Base> struct Named : Base {
  using Base::onKey;
  using Base::onPointer;
  using Base::onText;
  using Base::onSemantic;
  // What it names: where the parts of the model its views keep are found
  // (bind::RootOf).
  using NamedContent = Base;
  explicit Named(Base made) : Base(std::move(made)) {}
  // Made in place from what the expression makes (SKIFF_NAMED): not moved.
  template <class Make>
    requires std::same_as<std::invoke_result_t<Make &>, Base>
  explicit Named(std::in_place_t, Make make) : Base(make()) {}
};

// ---- walking a page's tree, typed ---------------------------------------------
//
// A page's tree is written down whole, so the page walks it by type in every
// build -- where the core's walks, outside a release build, see each child
// through an AnyNodeRef. The children are counted as skiff.bind counts them
// along a path: a holder seen through, a node one.
namespace detail {
template <class F> void visitTyped(std::monostate &, F &&);
template <class... Ts, class F> void visitTyped(spl::variant<Ts...> &, F &&);
template <class... Ts, class F> void visitTyped(std::variant<Ts...> &, F &&);
template <class T, class F> void visitTyped(std::optional<T> &, F &&);
template <class T, class D, class F> void visitTyped(std::unique_ptr<T, D> &, F &&);
template <class T, class F> void visitTyped(std::shared_ptr<T> &, F &&);
template <class T, class F> void visitTyped(std::reference_wrapper<T> &, F &&);
template <class... Ts, class F> void visitTyped(std::tuple<Ts...> &, F &&);
template <class R, class F>
  requires(std::ranges::range<R> && !scene::kTreatAsNode<R>)
void visitTyped(R &, F &&);
template <class N, class F> void visitTyped(N &, F &&);

template <class F> void visitTyped(std::monostate &, F &&) {}
template <class... Ts, class F> void visitTyped(spl::variant<Ts...> &held, F &&f) {
  spl::visit([&](auto &one) { visitTyped(one, f); }, held);
}
template <class... Ts, class F> void visitTyped(std::variant<Ts...> &held, F &&f) {
  std::visit([&](auto &one) { visitTyped(one, f); }, held);
}
template <class T, class F> void visitTyped(std::optional<T> &held, F &&f) {
  if (held) visitTyped(*held, f);
}
template <class T, class D, class F> void visitTyped(std::unique_ptr<T, D> &held, F &&f) {
  if (held) visitTyped(*held, f);
}
template <class T, class F> void visitTyped(std::shared_ptr<T> &held, F &&f) {
  if (held) visitTyped(*held, f);
}
template <class T, class F> void visitTyped(std::reference_wrapper<T> &held, F &&f) { visitTyped(held.get(), f); }
template <class... Ts, class F> void visitTyped(std::tuple<Ts...> &held, F &&f) {
  std::apply([&](auto &...each) { (visitTyped(each, f), ...); }, held);
}
template <class R, class F>
  requires(std::ranges::range<R> && !scene::kTreatAsNode<R>)
void visitTyped(R &held, F &&f) {
  for (auto &each : held) visitTyped(each, f);
}
template <class N, class F> void visitTyped(N &node, F &&f) { f(node); }

template <class N, class F> void eachChild(N &node, F &&f) {
  node.forEachChild([&](auto &part) { visitTyped(part, f); });
}
template <class N, class F> bool childAt(N &node, std::uint32_t place, F &&f) {
  std::uint32_t at = 0;
  bool found = false;
  detail::eachChild(node, [&](auto &child) {
    if (!found && at++ == place) {
      found = true;
      f(child);
    }
  });
  return found;
}
} // namespace detail

// ---- a node, written ---------------------------------------------------------

// All a node's element is now: its name where it is a named view, what the
// node says of itself, what another node gave it (a class, a style), its
// Spec as CSS, and whether it is disabled.
template <class N> [[nodiscard]] Markup markupOf(N &node) {
  Markup m;
  // A named view is named in the document too: the page reads as the source does.
  if constexpr (requires { std::string_view(std::remove_cvref_t<N>::viewName()); } && scene::kLayoutReports)
    m.attr("data-view", std::string_view(std::remove_cvref_t<N>::viewName()));
  // Shown or not first, as the browser reads an element's style: what the
  // node says after it, then the rest of its Spec.
  if (!node.fState.fVisible) m.style(css::display{css::none{}});
  else if (node.fState.fDisplay) m.style(css::display{*node.fState.fDisplay});
  node.markup(m);
  const State &state = node.fState;
  if (!state.fClasses.empty()) {
    std::string classes(m.attrOf("class").value_or(""));
    for (const std::string &one : state.fClasses)
      if (!std::ranges::contains(classes | std::views::split(' ') | std::views::transform([](auto word) { return std::string_view(word); }), one))
        classes += (classes.empty() ? "" : " ") + one;
    m.attr("class", classes);
  }
  const Css css = cssOf(state);
  for (const auto &one : css.fRules) m.style(one);
  for (const auto &[name, value] : css.fAttrs) m.attr(name, value);
  for (const auto &one : state.fStyles) m.style(one);
  if (state.fDisabled) m.attr("disabled", "");
  return m;
}

// A part of the page that is the browser's own (Client, below): its tree, its
// model and its page inside it, which the page holding it mounts, writes and
// forwards events to -- never its binding's.
template <class N>
concept IsClient = requires(N &n) { n.client(); };

// ---- the page -----------------------------------------------------------------
//
// A tree mounted into an element: each node made an element in eachChild
// order, so that the path to a node is the one skiff.bind delivers a press
// along. An event on an element goes to the node that made it (onDom), then
// down the tree as a press; what the press changed, the binding refreshes;
// what the refresh moved, sync() writes to the page.
template <class Root, class Model> class Page {
public:
  Page(Root root, Model &model) : fRoot(std::move(root)), fModel(&model) {}
  Page(const Page &) = delete;
  Page &operator=(const Page &) = delete;

  void mount(dom::Handle into = dom::root()) {
    mountNode(fRoot, into);
    fBinding.refresh(fRoot, *fModel);
    sync();
  }
  // A page written beforehand taken over -- the markup this tree made where
  // it was mounted natively and dumped: the tree read as the model says, then
  // walked over the document's elements in the order they were written, each
  // node taking its own and saying its listeners, nothing made again; then
  // written as the model says now. `first` is the place of the tree's root
  // among the parent's elements (after the stylesheets written before it). A
  // node with no nodes under it makes what it holds itself (a text's runs, a
  // control's parts): it is emptied and makes it again. An element not there
  // is made, as mount() would.
  void hydrate(dom::Handle into = dom::root(), std::size_t first = 0) {
    fBinding.refresh(fRoot, *fModel);
    hydrateNode(fRoot, into, first);
    sync();
  }
  // What the model says, written to the page: after an edit made elsewhere
  // than by the page's own events.
  void refresh() {
    fBinding.refresh(fRoot, *fModel);
    sync();
  }
  void sync() { syncNode(fRoot); }
  // The page as HTML, written whole from the tree -- natively, for a page
  // written out (prerender, a server's), with no document made: what the
  // model says now (the tree read first).
  [[nodiscard]] std::string write() {
    fBinding.refresh(fRoot, *fModel);
    std::string out;
    writeNode(fRoot, out);
    return out;
  }
  [[nodiscard]] Root &root() noexcept { return fRoot; }
  [[nodiscard]] const Root &root() const noexcept { return fRoot; }
  [[nodiscard]] Model &model() noexcept { return *fModel; }
  // Whether an element is this page's: one of its nodes', or made by one.
  [[nodiscard]] bool owns(dom::Handle target) {
    scene::Path path;
    return findNode(fRoot, target, path, [](auto &, Part) {}) || forward(fRoot, target, {}, {}, false);
  }

  // An event on one of the page's elements: from the document's listener,
  // through the program's skiff_web_event; from a test, through web::fire.
  void event(dom::Handle target, std::string_view kind, std::string_view value) {
    // An element of a part that is the browser's own: its page's event.
    if (forward(fRoot, target, kind, value)) {
      refresh();
      return;
    }
    // The node that answers on the element, found down the tree with the
    // path to it -- the one a press is delivered along. Walked rather than
    // kept, as a list's rows come and go.
    scene::Path path;
    bool press = false, found = false;
    findNode(fRoot, target, path, [&](auto &node, Part part) {
      found = true;
      press = node.onDom(part, kind, value);
    });
    if (!found) return;
    if (press) bind::press(fRoot, *fModel, path);
    refresh();
  }

private:
  template <class N> void mountNode(N &node, dom::Handle parent) {
    State &state = node.fState;
    state.fHandle = dom::create(node.tag());
    dom::append(parent, state.fHandle);
    state.fShown = {};
    state.fInner.clear();
    state.fDirty = true;
    if constexpr (IsClient<N>) node.client().mount(state.fHandle);
    detail::eachChild(node, [&](auto &child) {
      if constexpr (requires { node.fLook.fHorizontal; }) child.fState.fInRow = node.fLook.fHorizontal;
      mountNode(child, state.fHandle);
    });
  }
  template <class N> void hydrateNode(N &node, dom::Handle parent, std::size_t index) {
    State &state = node.fState;
    const dom::Handle found = dom::child(parent, index);
    if (found == dom::kNone) {
      mountNode(node, parent);
      return;
    }
    state.fHandle = found;
    if constexpr (IsClient<N>) {
      state.fShown = {};
      state.fInner.clear();
      state.fDirty = true;
      node.client().hydrate(found, 0);
      return;
    }
    std::size_t under = 0;
    detail::eachChild(node, [&](auto &) { ++under; });
    // What the node made in itself is written after the tree's children: it
    // is made again, as the node says it now.
    while (dom::children(found) > under) dom::destroy(dom::child(found, under));
    if (under == 0) dom::clear(found);
    state.fShown = {};
    state.fInner.clear();
    std::size_t at = 0;
    detail::eachChild(node, [&](auto &child) {
      if constexpr (requires { node.fLook.fHorizontal; }) child.fState.fInRow = node.fLook.fHorizontal;
      hydrateNode(child, found, at++);
    });
    // A list's rows are the ones it shows now: not appended again.
    if constexpr (requires { node.fRows; node.fShownRows; }) {
      node.fShownRows.clear();
      for (auto &row : node.fRows) node.fShownRows.push_back(row.fState.fHandle);
    }
    state.fDirty = true;
  }
  template <class N> void syncNode(N &node) {
    State &state = node.fState;
    // A list's rows: the new ones mounted, all of them in the list's order.
    if constexpr (requires { node.fRows; node.fShownRows; }) {
      // The rows as they were, then new ones at the end: those are mounted
      // (appended) and that is all. Rows gone from the middle or moved: all
      // appended again, in the list's order.
      std::size_t same = 0;
      while (same < node.fShownRows.size() && same < node.fRows.size() && node.fShownRows[same] == node.fRows[same].fState.fHandle) ++same;
      const bool reorder = same != node.fShownRows.size();
      for (std::size_t i = same; i < node.fRows.size(); ++i) {
        auto &row = node.fRows[i];
        if (row.fState.fHandle == dom::kNone) {
          if constexpr (requires { node.fLook.fHorizontal; }) row.fState.fInRow = node.fLook.fHorizontal;
          mountNode(row, state.fHandle);
        }
        else if (!reorder) dom::append(state.fHandle, row.fState.fHandle);
      }
      if (reorder)
        for (auto &row : node.fRows) dom::append(state.fHandle, row.fState.fHandle);
      if (reorder || same != node.fRows.size()) {
        node.fShownRows.clear();
        for (auto &row : node.fRows) node.fShownRows.push_back(row.fState.fHandle);
      }
    }
    if (state.fDirty || node.wantsSync()) {
      writeElement(state, markupOf(node));
      state.fDirty = false;
    }
    if constexpr (IsClient<N>) node.client().refresh();
    detail::eachChild(node, [&](auto &child) { syncNode(child); });
  }
  template <class N> static void writeNode(N &node, std::string &out) {
    const Markup m = markupOf(node);
    node.fState.fDirty = false;
    writeStart(out, node.tag(), m);
    writeRest(out, node.tag(), m, [&](std::string &into) {
      if constexpr (IsClient<N>) into += node.client().write();
      detail::eachChild(node, [&](auto &child) {
        if constexpr (requires { node.fLook.fHorizontal; }) child.fState.fInRow = node.fLook.fHorizontal;
        writeNode(child, into);
      });
    });
  }
  // An event on an element of a part that is the browser's own, given to
  // its page (where `deliver`); whether it was one.
  template <class N>
  static bool forward(N &node, dom::Handle target, std::string_view kind, std::string_view value, bool deliver = true) {
    if constexpr (IsClient<N>) {
      if (!node.client().owns(target)) return false;
      if (deliver) node.client().event(target, kind, value);
      return true;
    } else {
      bool found = false;
      detail::eachChild(node, [&](auto &child) { found = found || forward(child, target, kind, value, deliver); });
      return found;
    }
  }
  template <class N, class F> static bool findNode(N &node, dom::Handle target, scene::Path &path, F &&f) {
    if (node.fState.fHandle == target) {
      f(node, kOwn);
      return true;
    }
    const auto inner = std::ranges::find(node.fState.fInner, target, &std::pair<Part, dom::Handle>::second);
    if (inner != node.fState.fInner.end()) {
      f(node, inner->first);
      return true;
    }
    std::uint32_t place = 0;
    bool found = false;
    detail::eachChild(node, [&](auto &child) {
      if (found) return;
      path.push_back(place++);
      found = findNode(child, target, path, f);
      if (!found) path.pop_back();
    });
    return found;
  }
  template <class N, class F> static void atPath(N &node, const scene::Path &path, std::size_t at, F &&f) {
    if (at == path.size()) {
      f(node);
      return;
    }
    detail::childAt(node, path[at], [&](auto &child) { atPath(child, path, at + 1, f); });
  }

  Root fRoot;
  Model *fModel;
  bind::Binding<Model> fBinding;
};
template <class Root, class Model> Page(Root, Model &) -> Page<Root, Model>;

// An event made by hand and delivered: what a test does, where no document
// is listening -- the element done to as the document would have, then the
// page told, as its listener would have told it.
template <class Root, class Model>
void fire(Page<Root, Model> &page, dom::Handle target, std::string_view event, std::string_view value) {
  dom::fire(target, event, value);
  page.event(target, event, value);
}


// ---- a part that is the browser's own: Client -----------------------------
//
// A subtree with a model of its own (bind::ModelOf of it), which the tree
// holding it does not bind -- it shows the tree no children -- and a press in
// it is its own page's. Its parts are said in the tree's model too (one
// model for every backend: where there is no browser to run it, the scene,
// it is the tree's), but the client reads and edits its own. On a page made in the browser it is simply that page's,
// mounted and synced with it; on a page kept on the server (Live) it is
// written once, as the server's copy of its model says, and then left to the
// browser: the program, built for the browser, takes over each one where the
// page was served (forEachClient, by its index) -- what runs where script runs.
template <class C> class Client : public Node {
public:
  using Model = bind::ModelOf<C>;
  explicit Client(C content) : fHeld(std::make_unique<Held>(std::move(content))) {}
  [[nodiscard]] static constexpr std::string_view tag() { return "skiff-client"; }
  void markup(Markup &to) { to.attr("data-skiff-client", std::to_string(fIndex)); }
  [[nodiscard]] Page<C, Model> &client() { return fHeld->fPage; }
  [[nodiscard]] Model &model() { return fHeld->fModel; }
  // Its place among the tree's clients, in the tree's order (numberClients).
  std::uint32_t fIndex = 0;

private:
  struct Held {
    Model fModel;
    Page<C, Model> fPage;
    explicit Held(C content) : fPage(std::move(content), fModel) {}
  };
  std::unique_ptr<Held> fHeld;
};
template <class C> [[nodiscard]] Client<C> client(C content) { return Client<C>(std::move(content)); }

// Each client in a tree, in its order -- not those inside a client, which
// are that client's page's.
template <class N, class F> void forEachClient(N &node, F &&f) {
  if constexpr (IsClient<N>)
    f(node);
  else
    detail::eachChild(node, [&](auto &child) { forEachClient(child, f); });
}
// The tree's clients numbered in its order: what the server writes and the
// browser finds them by.
template <class N> void numberClients(N &root) {
  std::uint32_t next = 0;
  forEachClient(root, [&](auto &one) { one.fIndex = next++; });
}

// ---- a page kept on the server: live --------------------------------------
//
// The tree kept where the program runs, and the browser shown it as one HTML
// stream that is never closed and only ever appended to -- with no script.
// An element once sent is never changed, so the page is sent in pieces that
// can be put aside and sent again:
//
//   a generation   the tree's containers -- stacks, boxes, lists -- written
//                  once into a Declarative Shadow DOM (<template
//                  shadowrootmode>) of an element left open, each leaf of the
//                  tree a <slot> there, each list's rows a slot;
//   an island      a leaf (a text, a control), or a list's row with all it
//                  holds: an element of the generation's own, named for its
//                  slot, which the browser puts in place. A leaf or a row
//                  that changed is sent again, a new version, and the one
//                  before it hidden by a stylesheet sent with it; a row
//                  gone, hidden; a row come, sent, ordered by its place.
//
// What cannot be said so -- a container's own element changed, a row put
// between others -- is a new generation: the old one closed and hidden, the
// tree sent again. What is done on the page comes back as one form posted
// into a hidden frame (the server answers 204: the page stays): a press is
// the button pressed ("e": node.part.kind, a clickable element that is no
// button made one), and every field of the page is posted with it, under
// its node, part and version -- the server takes what changed of the
// current versions as each field's change. A field's value goes with the
// next press, or with Enter in a text field (the form's default button).
// A canvas of the page's own is drawn by script, and is blank here.
namespace live {
// What a form posted, read where it comes in: a press, or what a field holds.
struct Press {
  dom::Handle node = dom::kNone;
  Part part;
  std::string kind;
};
struct Typed {
  dom::Handle node = dom::kNone;
  Part part;
  std::uint32_t version = 0;
  std::string value;
};
using Posted = std::variant<Press, Typed>;

// Where a version goes in a piece of the page before it is sent: the piece
// is compared with the last sent without it.
inline constexpr char kVersion = '\x01';
// What keeps a quiet stream open past the proxies on the way.
inline constexpr std::string_view kHeartbeat = "  ";
// The page's own rules, before and in each generation.
inline constexpr std::string_view kCss =
    "skiff-live{display:block}slot{display:contents}.skiff-press{all:unset;display:contents;cursor:pointer}";

// Where the browser runs script, the same page posted by it: a press by
// fetch rather than by the form (the page keeps the field it is in), and a
// field's value as it is typed (a quarter of a second after the last key).
// What is posted is what the form would post, from the page's forms -- the
// document's and each generation's own.
inline constexpr std::string_view kScript = R"js((() => {
  const forms = () => [document, ...[...document.querySelectorAll('skiff-live')].map((h) => h.shadowRoot).filter(Boolean)]
    .map((root) => root.getElementById('skiff-f')).filter(Boolean);
  const send = (press) => {
    const all = forms();
    if (!all.length) return;
    const body = new URLSearchParams();
    for (const form of all) for (const [name, value] of new FormData(form)) if (name !== 'e') body.append(name, value);
    if (press) body.append('e', press);
    // The session gone (the server let it go, or started again): the page
    // loaded again, rather than left showing what no longer answers.
    fetch(all[0].action, {method: 'POST', body}).then((answer) => { if (answer.status === 410) location.reload(); });
  };
  let typing = 0;
  document.addEventListener('click', (e) => {
    const pressed = e.composedPath().find((n) => n instanceof HTMLButtonElement && n.name === 'e');
    if (!pressed) return;
    e.preventDefault();
    clearTimeout(typing);
    send(pressed.value);
  }, true);
  document.addEventListener('submit', (e) => { e.preventDefault(); clearTimeout(typing); send(''); }, true);
  const typed = (e) => {
    const field = e.composedPath()[0];
    if (!field.name || !field.name.startsWith('v.')) return;
    clearTimeout(typing);
    typing = setTimeout(() => send(''), field.type === 'checkbox' || field.tagName === 'SELECT' ? 0 : 250);
  };
  document.addEventListener('input', typed, true);
  document.addEventListener('change', typed, true);
  // A part the browser took over (a client, hydrated by the program) sent
  // again by the server: what the browser made of it moved into the new one.
  // And what the stream hides -- a version sent again, a row gone, a
  // generation before this one -- taken out of the page: with script, the
  // page does not grow with every change. A client taken over kept aside
  // while its generation goes, for its island to come again.
  const aside = new Map();
  const hidden = /^#([A-Za-z0-9_-]+)\{display:none!important\}$/;
  new MutationObserver((changes) => {
    for (const change of changes) for (const added of change.addedNodes) {
      if (added instanceof HTMLStyleElement) {
        const said = hidden.exec(added.textContent);
        const gone = said && document.getElementById(said[1]);
        if (gone) {
          for (const kept of gone.querySelectorAll('skiff-client[data-skiff-hydrated]')) aside.set(kept.getAttribute('data-skiff-client'), kept);
          gone.remove();
          added.remove();
        }
        continue;
      }
      if (!(added instanceof Element) || added.localName !== 'skiff-client' || added.hasAttribute('data-skiff-hydrated')) continue;
      // The program, where it runs here, woken to take it over: it does not
      // look for it at intervals.
      if (window.Module && Module._skiff_app_wake) queueMicrotask(() => Module._skiff_app_wake());
      const index = added.getAttribute('data-skiff-client');
      const taken = aside.get(index) ||
        [...document.querySelectorAll('skiff-client[data-skiff-hydrated]')].find((c) => c.getAttribute('data-skiff-client') === index);
      aside.delete(index);
      if (!taken) continue;
      added.replaceChildren(...taken.childNodes);
      added.setAttribute('data-skiff-hydrated', '');
      taken.removeAttribute('data-skiff-hydrated');
    }
  }).observe(document, {childList: true, subtree: true});
})();)js";

// A form's text decoded: '+' a space, %XX the byte it says.
[[nodiscard]] inline std::string decoded(std::string_view text) {
  const auto hex = [](char c) -> int {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
  };
  const std::string spaced = text | std::views::transform([](char c) { return c == '+' ? ' ' : c; }) | std::ranges::to<std::string>();
  return spaced | std::views::split('%') | std::views::enumerate | std::views::transform([&](auto piece) {
           const auto &[at, chars] = piece;
           const std::string_view one(chars.begin(), chars.end());
           if (at == 0) return std::string(one);
           if (one.size() < 2 || hex(one[0]) < 0 || hex(one[1]) < 0) return "%" + std::string(one);
           return std::string(1, static_cast<char>(hex(one[0]) * 16 + hex(one[1]))) + std::string(one.substr(2));
         }) |
         std::views::join | std::ranges::to<std::string>();
}
// "a.b.c...": the numbers before the rest, the rest after them.
[[nodiscard]] inline std::optional<std::pair<std::vector<std::uint32_t>, std::string_view>> numbered(std::string_view text, std::size_t count) {
  std::vector<std::uint32_t> numbers;
  std::size_t at = 0;
  for (std::size_t i = 0; i < count; ++i) {
    const std::size_t dot = std::min(text.find('.', at), text.size());
    std::uint32_t n = 0;
    const auto [end, ec] = std::from_chars(text.data() + at, text.data() + dot, n);
    if (ec != std::errc{} || end != text.data() + dot) return std::nullopt;
    numbers.push_back(n);
    at = std::min(dot + 1, text.size());
  }
  return std::pair{std::move(numbers), text.substr(at)};
}
// A field of the form, by its name: "e" a press, "v.NODE.PART.VERSION" what
// a field holds; anything else, no field of the page's.
[[nodiscard]] inline std::optional<Posted> posted(std::string_view name, std::string value) {
  if (name == "e") {
    const auto read = numbered(value, 2);
    if (!read || read->second.empty()) return std::nullopt;
    return Posted(Press{read->first[0], Part{read->first[1]}, std::string(read->second)});
  }
  if (name.starts_with("v.")) {
    const auto read = numbered(name.substr(2), 3);
    if (!read || !read->second.empty()) return std::nullopt;
    return Posted(Typed{read->first[0], Part{read->first[1]}, read->first[2], std::move(value)});
  }
  return std::nullopt;
}
// A form's body (application/x-www-form-urlencoded), read into what it says.
[[nodiscard]] inline std::vector<Posted> form(std::string_view body) {
  return body | std::views::split('&') | std::views::transform([](auto pair) {
           const std::string_view one(pair.begin(), pair.end());
           const std::size_t eq = std::min(one.find('='), one.size());
           return posted(decoded(one.substr(0, eq)), decoded(one.substr(std::min(eq + 1, one.size()))));
         }) |
         std::views::filter([](const std::optional<Posted> &one) { return one.has_value(); }) |
         std::views::transform([](std::optional<Posted> one) { return *std::move(one); }) | std::ranges::to<std::vector>();
}
} // namespace live

template <class Root, class Model> class Live {
public:
  struct Options {
    // Where the page's form posts, the session said in it.
    std::string action = "/skiff/event";
    // The page's stylesheets -- the theme's, the program's -- in the head
    // and in each generation (whose shadow root the head's do not reach).
    std::string css;
    // More of the <head>: a title, a description.
    std::string head;
    // What comes first in the body, before the page: the program's own
    // (a bar of links, say), sent once and never changed.
    std::string lead;
    // The page made better where the browser runs script (live::kScript):
    // presses posted without the page leaving the field it is in, and what
    // is typed posted as it is typed. Without script, the same page.
    bool script = true;
  };
  Live(Root root, Model &model, Options options) : fRoot(std::move(root)), fModel(&model), fOptions(std::move(options)) {}
  Live(const Live &) = delete;
  Live &operator=(const Live &) = delete;

  // The page's beginning, up to and into its first generation: the stream
  // stays open after it.
  [[nodiscard]] std::string begin() {
    fBinding.refresh(fRoot, *fModel);
    std::string out = "<!doctype html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
                      "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n";
    out += fOptions.head;
    out += "<style>" + fOptions.css + std::string(live::kCss) + "</style>\n";
    if (fOptions.script) out += "<script>" + std::string(live::kScript) + "</script>\n";
    out += "</head>\n<body>\n" + fOptions.lead + "<iframe name=\"skiff-sink\" hidden></iframe>\n";
    out += form();
    out += generation();
    return out;
  }
  // What changed since the last piece, as HTML to append: empty where
  // nothing did.
  [[nodiscard]] std::string update() {
    fBinding.refresh(fRoot, *fModel);
    std::string out;
    bool again = false;
    changes(fRoot, out, again);
    return again ? generation() : out;
  }
  // The end of the stream, where it is closed.
  [[nodiscard]] static std::string_view end() { return "</skiff-live>\n</body>\n</html>\n"; }

  // A form posted from the page: what each field holds now, then the press.
  void post(std::string_view body) {
    const std::vector<live::Posted> all = live::form(body);
    std::vector<std::pair<dom::Handle, Part>> ticked;
    std::vector<live::Typed> taken;
    for (const live::Posted &one : all) std::visit(Typing{*this, ticked, taken}, one);
    // A checkbox posts nothing where it is not ticked: one shown ticked and
    // not posted is one unticked.
    const std::vector<Field> ticks = fIslands | std::views::values | std::views::transform(&Island::fFields) | std::views::join |
                                     std::views::filter([&](const Field &f) {
                                       return f.fChecked.value_or(false) && !std::ranges::contains(ticked, std::pair{f.fNode, f.fPart});
                                     }) |
                                     std::ranges::to<std::vector>();
    for (const Field &f : ticks) event(f.fNode, f.fPart, "change", "");
    absorb(taken);
    for (const live::Posted &one : all) std::visit(Pressing{*this}, one);
  }
  // An event on a node's element, or on one it made, as the page's.
  void event(dom::Handle node, Part part, std::string_view kind, std::string_view value) {
    scene::Path path;
    bool press = false, found = false;
    find(fRoot, node, path, [&](auto &at) {
      found = true;
      press = at.onDom(part, kind, value);
    });
    if (found && press) bind::press(fRoot, *fModel, path);
    fBinding.refresh(fRoot, *fModel);
  }

  [[nodiscard]] Root &root() noexcept { return fRoot; }
  [[nodiscard]] Model &model() noexcept { return *fModel; }

private:
  // A field written into an island: what the page shows of it.
  struct Field {
    dom::Handle fNode = dom::kNone;
    Part fPart;
    std::optional<std::string> fValue;
    std::optional<bool> fChecked;
  };
  struct Island {
    std::string fBare;  // as written, its version left out
    std::uint32_t fVersion = 0;
    std::vector<Field> fFields;
    std::optional<std::size_t> fPlace;  // a row's, in its list
    dom::Handle fSlot = dom::kNone;     // the slot it is at: a row's, its list's
  };
  struct Own {
    std::string fBare;  // its own element, what it holds left out
    std::vector<dom::Handle> fRows;
  };
  struct Writing {
    dom::Handle fIsland = dom::kNone;
    std::vector<Field> fFields;
  };
  struct Typing {
    Live &live;
    std::vector<std::pair<dom::Handle, Part>> &ticked;
    std::vector<live::Typed> &taken;
    void operator()(const live::Typed &typed) const {
      if (live.typed(typed, ticked)) taken.push_back(typed);
    }
    void operator()(const live::Press &) const {}
  };
  struct Pressing {
    Live &live;
    void operator()(const live::Typed &) const {}
    void operator()(const live::Press &press) const { live.event(press.node, press.part, press.kind, ""); }
  };
  // A field posted from the version shown: its change taken. Whether it
  // was a field of the page's.
  bool typed(const live::Typed &typed, std::vector<std::pair<dom::Handle, Part>> &ticked) {
    const auto island = fIslandOf.find(typed.node);
    if (island == fIslandOf.end()) return false;
    const auto shown = fIslands.find(island->second);
    if (shown == fIslands.end() || shown->second.fVersion != typed.version) return false;
    const auto field = std::ranges::find_if(shown->second.fFields, [&](const Field &f) { return f.fNode == typed.node && f.fPart == typed.part; });
    if (field == shown->second.fFields.end()) return false;
    const Field now = *field;
    if (now.fChecked.has_value()) {
      ticked.emplace_back(now.fNode, now.fPart);
      if (!*now.fChecked) event(now.fNode, now.fPart, "change", typed.value);
    } else if (now.fValue.value_or("") != typed.value) {
      event(now.fNode, now.fPart, "change", typed.value);
    }
    return true;
  }

  template <class N> static constexpr bool kList = requires(N &n) {
    n.fRows;
    n.fShownRows;
  };
  template <class N> static bool leaf(N &node) {
    if constexpr (kList<N>) return false;
    bool any = false;
    detail::eachChild(node, [&](auto &) { any = true; });
    return !any;
  }
  template <class N> dom::Handle idOf(N &node) {
    if (node.fState.fHandle == dom::kNone) node.fState.fHandle = fNext++;
    return node.fState.fHandle;
  }
  template <class N, class C> static bool isRow(N &list, C &child) {
    return std::ranges::any_of(list.fRows, [&](auto &row) { return static_cast<const void *>(std::addressof(row)) == static_cast<const void *>(std::addressof(child)); });
  }
  template <class N, class C> static void placed(N &node, C &child) {
    if constexpr (requires { node.fLook.fHorizontal; }) child.fState.fInRow = node.fLook.fHorizontal;
  }
  [[nodiscard]] std::string form() const {
    return "<form id=\"skiff-f\" method=\"post\" action=\"" + escapedHtml(fOptions.action) +
           "\" target=\"skiff-sink\"><button type=\"submit\" name=\"e\" value=\"\" hidden></button></form>\n";
  }
  [[nodiscard]] static std::string versioned(std::string_view bare, std::uint32_t version) {
    const std::string v = std::to_string(version);
    return bare | std::views::split(live::kVersion) | std::views::join_with(std::string_view(v)) | std::ranges::to<std::string>();
  }

  // Nothing held: one type, so that an element's inner elements are written
  // by the same function as it, not by one made for each.
  struct Nothing {
    void operator()(std::string &) const {}
  };
  // An element, as the page without script has it: a field named for the
  // form, a press a submit button; then what it holds (children), and the
  // elements its node made in itself, each the same way.
  template <class Children>
  void element(std::string &out, std::string_view tag, Markup m, dom::Handle node, Part part, Writing &w, const Markup *naming, Children &&children) {
    const auto listens = [&](std::string_view event) { return std::ranges::contains(m.fListened, event); };
    const bool clicked = listens("click") || listens("contextmenu");
    const bool field = (tag == "input" || tag == "textarea" || tag == "select") && (listens("input") || listens("change"));
    const std::string at = std::to_string(node) + "." + std::to_string(part.index);
    if (field) {
      m.attr("form", "skiff-f");
      m.attr("name", "v." + at + "." + live::kVersion);
      w.fFields.push_back(Field{node, part, m.fValue, m.fChecked});
    }
    const bool wrapped = clicked && tag != "button";
    if (clicked && !wrapped) {
      m.attr("type", "submit");
      m.attr("form", "skiff-f");
      m.attr("name", "e");
      m.attr("value", at + ".click");
    }
    if (wrapped) {
      Markup press;
      press.attr("class", "skiff-press");
      press.attr("type", "submit");
      press.attr("form", "skiff-f");
      press.attr("name", "e");
      press.attr("value", at + ".click");
      if (naming) {
        for (const auto &[n, v] : naming->fAttrs) press.attr(n, v);
        for (const auto &one : naming->fStyles) press.style(one);
      }
      writeStart(out, "button", press);
    } else if (naming) {
      for (const auto &[n, v] : naming->fAttrs) m.attr(n, v);
      for (const auto &one : naming->fStyles) m.style(one);
    }
    writeStart(out, tag, m);
    if (!voidElement(tag)) {
      if (tag == "textarea" && m.fValue.has_value()) out += escapedHtml(*m.fValue);
      else if (m.fText.has_value()) out += escapedHtml(*m.fText);
      children(out);
      for (const InnerElement &one : m.fInner) element(out, one.fTag, one.fMarkup, node, one.fPart, w, nullptr, Nothing{});
      out += "</";
      out += tag;
      out += '>';
    }
    if (wrapped) out += "</button>";
  }
  // A node and all it holds, into an island.
  template <class N> void subtree(N &node, std::string &out, Writing &w, const Markup *naming) {
    const dom::Handle id = idOf(node);
    fIslandOf[id] = w.fIsland;
    const Markup m = markupOf(node);
    node.fState.fDirty = false;
    element(out, node.tag(), m, id, kOwn, w, naming, [&](std::string &into) {
      // A client's page, as its model is now: the browser's from then on.
      if constexpr (IsClient<N>) into += node.client().write();
      detail::eachChild(node, [&](auto &child) {
        placed(node, child);
        subtree(child, into, w, nullptr);
      });
    });
  }
  // An island sent where it is new or changed -- the version before it
  // hidden -- at its slot; a row ordered by its place in its list.
  // A row's slot is its list's, the rest their own.
  template <class N>
  void island(N &node, std::string &out, std::optional<std::size_t> place = std::nullopt, std::optional<dom::Handle> slot = std::nullopt) {
    const dom::Handle id = idOf(node);
    Writing w{id, {}};
    std::string bare = written(node, place, slot.value_or(id), w);
    Island &shown = fIslands[id];
    if (shown.fVersion != 0 && shown.fBare == bare) return;
    if (shown.fVersion != 0) out += hide(id, shown.fVersion);
    shown.fVersion = ++fStamp;
    shown.fBare = std::move(bare);
    shown.fFields = std::move(w.fFields);
    shown.fPlace = place;
    shown.fSlot = slot.value_or(id);
    out += versioned(shown.fBare, shown.fVersion);
  }
  // An island as it is now, its version left out: at its slot, a row by its place.
  template <class N> std::string written(N &node, std::optional<std::size_t> place, dom::Handle slot, Writing &w) {
    const dom::Handle id = idOf(node);
    Markup naming;
    naming.attr("slot", "n" + std::to_string(slot));
    naming.attr("id", "n" + std::to_string(id) + "v" + live::kVersion);
    if (place) naming.style(css::order{static_cast<int>(*place)});
    std::string bare;
    subtree(node, bare, w, &naming);
    return bare;
  }
  // An island whose fields were typed into, taken as the page shows it now
  // where each typed field holds what was typed: nothing sent, so the field
  // typed into is not made again under the hand typing.
  void absorb(const std::vector<live::Typed> &typed) {
    const std::vector<dom::Handle> touched = typed | std::views::transform([&](const live::Typed &one) { return fIslandOf.at(one.node); }) |
                                             std::ranges::to<std::vector>();
    for (const dom::Handle id : touched) {
      const auto shown = fIslands.find(id);
      if (shown == fIslands.end()) continue;
      scene::Path path;
      find(fRoot, id, path, [&](auto &node) {
        Writing w{id, {}};
        std::string bare = written(node, shown->second.fPlace, shown->second.fSlot, w);
        const bool holds = std::ranges::all_of(typed, [&](const live::Typed &one) {
          return fIslandOf.at(one.node) != id || std::ranges::any_of(w.fFields, [&](const Field &f) {
                   return f.fNode == one.node && f.fPart == one.part && (f.fChecked.has_value() || f.fValue.value_or("") == one.value);
                 });
        });
        if (!holds) return;
        shown->second.fBare = std::move(bare);
        shown->second.fFields = std::move(w.fFields);
      });
    }
  }
  [[nodiscard]] static std::string hide(dom::Handle id, std::uint32_t version) {
    return "<style>#n" + std::to_string(id) + "v" + std::to_string(version) + "{display:none!important}</style>";
  }
  // A container's own element, what it holds left out.
  template <class N> std::string own(N &node, const Markup &m) {
    std::string out;
    Writing none;
    element(out, node.tag(), m, idOf(node), kOwn, none, nullptr, Nothing{});
    return out;
  }
  template <class N> std::vector<dom::Handle> rowsOf(N &node) {
    if constexpr (kList<N>)
      return node.fRows | std::views::transform([&](auto &row) { return idOf(row); }) | std::ranges::to<std::vector>();
    else
      return {};
  }
  // The generation's frame: the containers, each leaf and each list's rows a slot.
  template <class N> void skeleton(N &node, std::string &out) {
    const dom::Handle id = idOf(node);
    if (leaf(node)) {
      out += "<slot name=\"n" + std::to_string(id) + "\"></slot>";
      return;
    }
    const Markup m = markupOf(node);
    node.fState.fDirty = false;
    fOwn[id] = Own{own(node, m), rowsOf(node)};
    Writing w{dom::kNone, {}};
    element(out, node.tag(), m, id, kOwn, w, nullptr, [&](std::string &into) {
      detail::eachChild(node, [&](auto &child) {
        placed(node, child);
        if constexpr (kList<N>)
          if (isRow(node, child)) return;
        skeleton(child, into);
      });
      if constexpr (kList<N>) into += "<slot name=\"n" + std::to_string(id) + "\"></slot>";
    });
  }
  // The generation's islands: every leaf, every list's rows.
  template <class N> void islands(N &node, std::string &out) {
    if (leaf(node)) {
      island(node, out);
      return;
    }
    std::size_t place = 0;
    detail::eachChild(node, [&](auto &child) {
      if constexpr (kList<N>)
        if (isRow(node, child)) {
          island(child, out, place++, idOf(node));
          return;
        }
      islands(child, out);
    });
  }
  [[nodiscard]] std::string generation() {
    std::string out;
    if (fGeneration != 0) out += "</skiff-live>\n<style>#skiff-g" + std::to_string(fGeneration) + "{display:none!important}</style>\n";
    ++fGeneration;
    numberClients(fRoot);
    fIslands.clear();
    fIslandOf.clear();
    fOwn.clear();
    out += "<skiff-live id=\"skiff-g" + std::to_string(fGeneration) + "\"><template shadowrootmode=\"open\"><style>" + fOptions.css +
           std::string(live::kCss) + "</style>" + form();
    skeleton(fRoot, out);
    out += "</template>\n";
    islands(fRoot, out);
    out += '\n';
    return out;
  }
  // What changed, walked: a leaf or a row sent again; a row gone hidden,
  // one come sent; anything else, a new generation (again).
  template <class N> void changes(N &node, std::string &out, bool &again) {
    if (again) return;
    if (leaf(node)) {
      island(node, out);
      return;
    }
    const dom::Handle id = idOf(node);
    const Markup m = markupOf(node);
    node.fState.fDirty = false;
    const auto was = fOwn.find(id);
    if (was == fOwn.end() || was->second.fBare != own(node, m)) {
      again = true;
      return;
    }
    if constexpr (kList<N>) {
      const std::vector<dom::Handle> now = rowsOf(node);
      const std::vector<dom::Handle> &before = was->second.fRows;
      const std::vector<dom::Handle> kept = before | std::views::filter([&](dom::Handle r) { return std::ranges::contains(now, r); }) | std::ranges::to<std::vector>();
      // Rows kept in their order, new ones after them, in a list laid out
      // by its order (a flex box): else the list is sent again.
      bool flex = true;
      if constexpr (requires { node.fFlex; }) flex = node.fFlex;
      const bool kept_in_order = now.size() >= kept.size() && std::ranges::equal(now | std::views::take(kept.size()), kept);
      if (!kept_in_order || (!flex && now != before)) {
        again = true;
        return;
      }
      for (dom::Handle gone : before | std::views::filter([&](dom::Handle r) { return !std::ranges::contains(now, r); })) {
        if (const auto shown = fIslands.find(gone); shown != fIslands.end()) {
          out += hide(gone, shown->second.fVersion);
          fIslands.erase(shown);
        }
      }
      was->second.fRows = now;
    }
    std::size_t place = 0;
    detail::eachChild(node, [&](auto &child) {
      if (again) return;
      placed(node, child);
      if constexpr (kList<N>)
        if (isRow(node, child)) {
          island(child, out, place++, idOf(node));
          return;
        }
      changes(child, out, again);
    });
  }
  template <class N, class F> static bool find(N &node, dom::Handle target, scene::Path &path, F &&f) {
    if (node.fState.fHandle == target) {
      f(node);
      return true;
    }
    std::uint32_t place = 0;
    bool found = false;
    detail::eachChild(node, [&](auto &child) {
      if (found) return;
      path.push_back(place++);
      found = find(child, target, path, f);
      if (!found) path.pop_back();
    });
    return found;
  }

  Root fRoot;
  Model *fModel;
  Options fOptions;
  bind::Binding<Model> fBinding;
  dom::Handle fNext = 1;
  std::uint32_t fStamp = 0;
  std::uint32_t fGeneration = 0;
  std::unordered_map<dom::Handle, Island> fIslands;
  std::unordered_map<dom::Handle, dom::Handle> fIslandOf;
  std::unordered_map<dom::Handle, Own> fOwn;
};
template <class Root, class Model> Live(Root, Model &, typename Live<Root, Model>::Options) -> Live<Root, Model>;

} // namespace skiff::web
