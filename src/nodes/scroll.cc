export module skiff.nodes.scroll;

import std;
import skia;
import skiff.paint;
import skiff.scene;

export namespace skiff::nodes {

// The colours of scroll bars, as the program's theme gives them: the bar,
// and the bar under the pointer or dragged. Light on dark by default.
struct ScrollBarColours {
  skia::SkColor bar = skia::colorSetARGB(0x53, 255, 255, 255);
  skia::SkColor over = skia::colorSetARGB(0x7a, 255, 255, 255);
};
inline ScrollBarColours &scrollBarColours() {
  static ScrollBarColours colours;
  return colours;
}

// A container that scrolls its children and clips them to itself.
template <class... Children> class ScrollContainer : public skiff::scene::Node {
public:
  explicit ScrollContainer(Children... children)
      : fChildren(std::move(children)...) {
    fState.fMasking = true;
  }

  void forEachChild(auto &&f) {
    std::apply([&](auto &...each) { (f(each), ...); }, fChildren);
  }

  // At the top, once what it holds now is laid out. Said as a jump the
  // layout takes, not only an offset of 0: contents that fitted before were
  // at their end at 0, and the layout followed the end of the taller ones
  // put in their place -- an account's Chats page opened at its bottom.
  void scrollToStart() {
    fJumpTo = 0.0f;
    fToEnd = false;
    fScroll.jumpTo(0.0f);
    this->invalidateLayout();
  }
  // Carried across a rebuild: a list that grew should stay where the reader
  // left it.
  // Put there at once -- once the contents are laid out: a list shown anew
  // is not as long yet as it will be, and an offset clamped to what it was
  // then was glided on from.
  void setCurrent(float offset) {
    fJumpTo = offset;
    this->seeAt(offset);
    this->invalidateLayout();
  }
  // To the end, however long the contents turn out to be: where they are
  // not laid out yet, once they are.
  // Gliding there, or at once -- a list shown anew starts at its end.
  void scrollToEnd(bool glide = true) {
    fToEnd = true;
    fToEndGlide = glide;
    if (!glide) {
      this->seeAt(fExtent);
    }
    // Laid out again, painting nothing by itself: already at the end -- a
    // list that follows what comes, asked at every change -- nothing moves,
    // and the whole view was painted each time.
    fState.relayoutQuietly();
  }
  // Eased: the view glides there rather than jumping.
  void scrollTo(float offset) {
    fScroll.glideTo(offset);
    this->invalidateLayout();
  }
  [[nodiscard]] bool moving() const noexcept { return fScroll.moving(); }
  // What is above the view grown or shrunk by `delta`, as its owner knows:
  // the view, where it is going and where a drag began moved with it, so
  // that what is in view stays and a glide or a drag under way goes on.
  void shiftBy(float delta) {
    if (delta == 0.0f)
      return;
    fScroll.shift(delta);
    this->invalidateLayout();
  }
  // Whether a scroll step copies what is in view, where the host copies:
  // not over what does not scroll with it -- a gradient behind it, which a
  // copy moved along, a little further off at every step.
  void setCopiesOnScroll(bool copies) { fCopies = copies; }
  // Drawn into a plane of the host's, where it has one to give (layerHost):
  // the contents into pixels of their own, on `background` -- what is behind
  // them, the plane being opaque -- under the window, which is left clear
  // over the view. A scroll moves where the plane shows from and draws only
  // the rows it brings into view; what is drawn over the view, its bar with
  // it, is drawn into the window still, over the plane. Off by default: a
  // host has few planes, and a view drawn into the window needs none.
  void setUsesLayer(bool uses, skia::SkColor background = skia::colorSetARGB(255, 0, 0, 0)) {
    fUsesLayer = uses;
    fLayerBackground = background;
    fLayerBackgroundFrom = nullptr;
    fRingStale = true;
    if (!uses) {
      this->hideLayer();
      fLayer = nullptr;
    }
    fState.markDamaged();
  }
  // The same, its background read where `background` points as it is drawn
  // -- a theme's colour, which changes as the program's theme does: the ring
  // drawn again on the new one. It outlives the view.
  void setUsesLayer(bool uses, const skia::SkColor *background) {
    this->setUsesLayer(uses, background != nullptr ? *background : skia::colorSetARGB(255, 0, 0, 0));
    fLayerBackgroundFrom = background;
  }
  // Whether what is in view is held there as what is above it changes -- a
  // history paging in above, a row above growing -- the view following the
  // first row in view (the default); or the view kept at its offset. A list
  // whose rows change places -- chats by their newest -- keeps its offset:
  // held, it followed the row it showed first down as one from below went
  // to the top, even with the view at the top.
  void setHoldsInView(bool holds) { fHolds = holds; }
  // On its way to the end, asked for and not yet there: what would move
  // the end meanwhile -- more made above, dropped below -- waits.
  [[nodiscard]] bool glidingToEnd() const noexcept { return fToEnd || fGlidingToEnd; }

  // What of the contents is in view at an offset -- and a screen above and
  // below -- said to them as soon as the offset changes: a jump, a glide's
  // step, the wheel. The frame's tick comes before its layout; told only
  // there, the tick went by the view before the move, passed over what the
  // move brought into view -- a message flashed after a jump, a row made as
  // it came -- and the damage walk, by the view after, cleared its mark: it
  // stood still until something else there was repainted.
  void seeAt(float offset) {
    if (!fLaidOut) {
      return;
    }
    const skia::SkRect seen =
        fLastBox.makeOutset(0.0f, fLastBox.height()).makeOffset(0.0f, skiff::scene::snapToPixel(offset));
    skiff::scene::eachChild(*this, [&](auto &child) { skiff::scene::stateOf(child).fInView = seen; });
  }
  // Only its offset changed: laid out again at the next frame, where the move
  // is found -- copied where the host copies, else repainted.
  void scrolled() {
    this->seeAt(fScroll.offset());
    if ((skiff::scene::blitScrolling() && fCopies) || fLayerActive) {
      fState.relayoutQuietly();
    } else {
      this->invalidateLayout();
    }
  }
  // The view put where it follows what it showed -- the end, or the row it
  // was on -- once the contents were laid out again, `before` the offset it
  // was drawn at: each row repainted where it was and where it is on the
  // screen, only where those differ. Something far above growing moves
  // every row down in the contents and the view down with them: nothing on
  // the screen changes, and nothing is repainted -- not the whole view,
  // every bubble in it drawn again. The recordings of rows moved in the
  // contents are let go (they are in its space), not repainted.
  void followed(float before) {
    namespace scene = skiff::scene;
    // Its rows moved in the contents: what its plane holds of them, as they
    // were -- drawn again, all of it.
    fRingStale = true;
    const skia::SkRect view = fState.fBounds;
    bool whole = false;
    scene::eachChild(*this, [&](auto &contents) {
      scene::State &list = scene::stateOf(contents);
      // A row gone -- or made again in its place: where it was, said in the
      // contents' space, put where it was drawn on the screen -- that, not
      // all of the view, repainted.
      if (!list.fMovedDamage.isEmpty()) {
        skia::SkRect gone = list.fMovedDamage.makeOffset(0.0f, -before);
        if (gone.intersect(view)) {
          fState.fMovedDamage = scene::joined(fState.fMovedDamage, gone);
        }
        list.fMovedDamage = skia::SkRect::MakeEmpty();
      }
      list.fLayoutMoved = skia::SkRect::MakeEmpty();
      scene::detail::settle(contents);
      scene::eachChild(contents, [&](auto &item) {
        scene::State &one = scene::stateOf(item);
        const bool laid = !one.fLayoutMoved.isEmpty();
        // New: its own damage says where it is.
        if (laid && one.fBoundsAtPass.isEmpty()) {
          return;
        }
        const skia::SkRect was = (laid ? one.fBoundsAtPass : one.fBounds).makeOffset(0.0f, -before);
        const skia::SkRect now = one.fBounds.makeOffset(0.0f, -fLastOffset);
        if (laid) {
          one.fDrawnBounds.offset(0.0f, one.fBounds.fTop - one.fBoundsAtPass.fTop);
          one.fLayoutMoved = skia::SkRect::MakeEmpty();
          // Laid out anew -- not only moved: its recordings, made as it was,
          // let go (a bubble narrowed, its text wrapped again: the old lines
          // played back, cut at the bubble's new edge). Only moved, kept:
          // played back where it is now -- let go too, every row under a page
          // of history come in above had its recordings freed and made again.
          if (one.fLaidPass == scene::work::layoutPass())
            forgetRecordings(item);
        }
        if (was == now || !one.fVisible) {
          return;
        }
        for (skia::SkRect area : {was, now}) {
          if (area.intersect(view)) {
            fState.fMovedDamage = scene::joined(fState.fMovedDamage, area);
          }
        }
      });
    });
    if (whole) {
      fState.markDamaged();
      return;
    }
    // The bar: its thumb is another length now.
    const skia::SkRect bar = skia::SkRect::MakeLTRB(view.fRight - kBarReach, view.fTop, view.fRight, view.fBottom);
    fState.fMovedDamage = scene::joined(fState.fMovedDamage, bar);
    scene::work::mark(fState.fId);
  }
  // A subtree's recordings let go: made as it was laid out before.
  template <class N> static void forgetRecordings(N &node) {
    skiff::scene::stateOf(node).fPicture = nullptr;
    skiff::scene::eachChild(node, [](auto &child) { forgetRecordings(child); });
  }
  // Its contents moved by dy as a whole: the view copied there by the host,
  // and repainted only the strip that came into view and the bar, which
  // moved over it. Too far to be worth it, or with nothing to copy onto, all
  // of it.
  void moved(float dy) {
    namespace scene = skiff::scene;
    const skia::SkRect view = fState.fBounds;
    // In its plane: nothing to copy -- the plane shows from elsewhere, the
    // rows come into view drawn into it as it is drawn -- and of the window,
    // clear over the view, only the bar repainted, which moved.
    if (fLayerActive) {
      scene::LayerHost *const host = scene::layerHost();
      if (host != nullptr && host->canCommitLayers() && !fBarDragging) {
        this->queuePlaneSync();
        if (!fBarHiddenForPlane) {
          fBarHiddenForPlane = true;
          const skia::SkRect bar = skia::SkRect::MakeLTRB(view.fRight - kBarReach, view.fTop, view.fRight, view.fBottom);
          fState.fMovedDamage = scene::joined(fState.fMovedDamage, bar);
          scene::work::mark(fState.fId);
        }
        return;
      }
      const skia::SkRect bar = skia::SkRect::MakeLTRB(view.fRight - kBarReach, view.fTop, view.fRight, view.fBottom);
      fState.fMovedDamage = scene::joined(fState.fMovedDamage, bar);
      scene::work::mark(fState.fId);
      return;
    }
    if (!scene::blitScrolling() || !fCopies) {
      return;  // invalidateLayout damaged it all
    }
    if (std::abs(dy) >= view.height() * 0.75f || view.isEmpty()) {
      fState.markDamaged();
      return;
    }
    scene::scrollMoves().push_back({view, dy, fState.fId});
    const skia::SkRect strip = dy < 0.0f ? skia::SkRect::MakeLTRB(view.fLeft, view.fBottom + dy - 1.0f, view.fRight, view.fBottom)
                                         : skia::SkRect::MakeLTRB(view.fLeft, view.fTop, view.fRight, view.fTop + dy + 1.0f);
    const skia::SkRect bar = skia::SkRect::MakeLTRB(view.fRight - kBarReach, view.fTop, view.fRight, view.fBottom);
    fState.fMovedDamage = scene::joined(scene::joined(fState.fMovedDamage, strip), bar);
    scene::work::mark(fState.fId);
  }
  // How it stands -- its gesture under way (a wheel's glide, a fling), its
  // extent, where it was laid out and drawn -- taken and put back around a
  // layout that only measures what holds it: a box with no limit, where
  // nothing scrolls. Put back by a jump instead, the glide stopped at every
  // frame: the wheel crawled and a drag let go had no fling.
  // And where it was told to go, not gone there yet: the measuring layout
  // went, and its going was undone with the rest -- the offset set from
  // outside (a page's own scrolling, a list's place restored) lost, and a list
  // that had been at its end sent back there at every step of the reader's.
  struct Held {
    skiff::scene::ScrollGesture scroll;
    std::optional<float> jumpTo;
    bool toEnd = false, glidingToEnd = false;
    float endTarget = 0.0f;
    float extent = 0.0f, lastOffset = 0.0f;
    skia::SkRect lastBox = skia::SkRect::MakeEmpty();
  };
  [[nodiscard]] Held held() const { return {fScroll, fJumpTo, fToEnd, fGlidingToEnd, fEndTarget, fExtent, fLastOffset, fLastBox}; }
  void restore(const Held &was) {
    fScroll = was.scroll;
    fJumpTo = was.jumpTo;
    fToEnd = was.toEnd;
    fGlidingToEnd = was.glidingToEnd;
    fEndTarget = was.endTarget;
    fExtent = was.extent;
    fLastOffset = was.lastOffset;
    fLastBox = was.lastBox;
  }
  [[nodiscard]] float current() const noexcept { return fScroll.offset(); }
  [[nodiscard]] skiff::scene::Look look() const { return skiff::scene::look::scrolled{.follows = !fStays}; }
  // Read from its top, as a list of rooms: what comes into it, or another
  // height of its own, leaves it where it is. A view follows its end by
  // default, as a chat -- and one all of whose rows fit is at its end: with a
  // row more, or a lower window, such a list went to its bottom.
  void setStays(bool stays) { fStays = stays; }
  [[nodiscard]] float extent() const noexcept { return fExtent; }

  // In a provisional box -- a parent sized by what it holds measuring
  // first in the room it might have (a message's menu with the reaction
  // picker unrolled in it): laid out as in any, and then what it is
  // scrolled to put back as it was. Fitted to that box -- clamped to its
  // extent there, kept at its end, held to what was in view -- then to the
  // real one at every frame, a wheel's glide was let go and the view went
  // back to the top, and a drag let go went back too. Laid out all the
  // same: where the real box is the same, its layout is not made again.
  // What the reader is looking at stays where it is when what is above
  // it changes -- history coming in above, a row above growing: the first
  // item in view is remembered, and the view follows it. Not at the end,
  // where the view follows the newest instead. The rows' bounds are where
  // they are laid out: in view, less the offset.
  struct Anchor {
    skiff::scene::NodeId id = 0;
    float top = 0.0f;
  };
  // Not where the view is put somewhere on purpose -- an offset set, the
  // end asked for: held to what was in view, a jump landed back near where
  // it left, beside the message it went to.
  [[nodiscard]] std::vector<Anchor> anchorsIn(const skia::SkRect &box, float offset) {
    std::vector<Anchor> anchors;
    if (fHolds && fLaidOut && !this->atEnd() && !fJumpTo && !fToEnd && !fGlidingToEnd) {
      this->eachItem([&](const skiff::scene::State &item) {
        if (anchors.size() < 4 && item.fVisible && item.fBounds.fBottom - offset > box.fTop) {
          anchors.push_back(Anchor{item.fId, item.fBounds.fTop});
        }
      });
    }
    return anchors;
  }
  // What a view was as the frame's layout pass found it.
  struct Provisional {
    std::uint64_t pass = 0;
    skiff::scene::ScrollGesture scroll;
    float extent = 0.0f;
    std::optional<float> jumpTo;
    skia::SkRect lastBox = skia::SkRect::MakeEmpty();
    float lastOffset = 0.0f;
    bool laidOut = false, toEnd = false, glidingToEnd = false;
    float endTarget = 0.0f;
    std::vector<Anchor> anchors;
    std::size_t moves = 0;  // the copies asked for before it
  };
  void layoutChildren() {
    namespace scene = skiff::scene;
    // Laid out more than once in a frame -- in a parent sized by what it
    // holds, first in the room that parent might have; a popover laid out
    // where it opens, then moved where it goes: each time from where the
    // frame found it, the last standing. Only the first undone, the others
    // went on from what it left: a box of no height, then the real one,
    // each moved the view by the height it changed by -- down a screen,
    // then back to the top -- and the wheel's way was lost at every frame;
    // the box laid out in last kept nothing to scroll in, or the view went
    // to its end.
    // Not where the view was moved since the last of them -- a jump asked
    // for, the offset set between two layouts of one pass: that move kept,
    // and laid out from.
    if (fFrameStart && fFrameStart->pass == scene::work::layoutPass() && this->asLeft()) {
      const Provisional &before = *fFrameStart;
      fScroll = before.scroll;
      fExtent = before.extent;
      fJumpTo = before.jumpTo;
      fLastBox = before.lastBox;
      fLastOffset = before.lastOffset;
      fLaidOut = before.laidOut;
      fToEnd = before.toEnd;
      fGlidingToEnd = before.glidingToEnd;
      fEndTarget = before.endTarget;
      // The copies the earlier ones asked for, taken back.
      auto &moves = scene::scrollMoves();
      const auto from = moves.begin() + static_cast<std::ptrdiff_t>(std::min(before.moves, moves.size()));
      moves.erase(std::remove_if(from, moves.end(), [&](const scene::ScrollMove &move) { return move.node == fState.fId; }),
                  moves.end());
    } else {
      fFrameStart = Provisional{
          .pass = scene::work::layoutPass(), .scroll = fScroll, .extent = fExtent, .jumpTo = fJumpTo,
          .lastBox = fLastBox, .lastOffset = fLastOffset, .laidOut = fLaidOut, .toEnd = fToEnd,
          .glidingToEnd = fGlidingToEnd, .endTarget = fEndTarget,
          .anchors = this->anchorsIn(fLastBox, scene::snapToPixel(fScroll.offset())),
          .moves = scene::scrollMoves().size()};
    }
    this->layoutInBox(&fFrameStart->anchors);
    fLeft = Left{fScroll.offset(), fScroll.target(), fScroll.dragging(), fJumpTo, fToEnd, fGlidingToEnd};
  }
  // How a layout left the view: as it still is, nothing moved it since.
  struct Left {
    float offset = 0.0f, target = 0.0f;
    bool dragging = false;
    std::optional<float> jumpTo;
    bool toEnd = false, glidingToEnd = false;
    friend bool operator==(const Left &, const Left &) = default;
  };
  [[nodiscard]] bool asLeft() const {
    return fLeft == Left{fScroll.offset(), fScroll.target(), fScroll.dragging(), fJumpTo, fToEnd, fGlidingToEnd};
  }
  void layoutInBox(const std::vector<Anchor> *given) {
    namespace scene = skiff::scene;
    const skia::SkRect box = fState.contentBox();

    // Placed on whole device pixels: the glide goes on smoothly, and what
    // is drawn follows it a whole pixel at a time -- every row, its text
    // and its fills together.
    const float offset = scene::snapToPixel(fScroll.offset());
    // Only scrolled: the contents are neither moved nor laid out again --
    // they stay laid out in the view's box and are drawn shifted up by the
    // offset (their fShiftY, set below), so a step of a scroll costs the
    // same with any number of rows. Every row's bounds were moved at each
    // step, which grew with every page of history.
    if (fLaidOut && box == fLastBox && offset != fLastOffset) {
      this->moved(fLastOffset - offset);
    }
    // The view itself moved or another size -- a bar opened over it, what is
    // above it grown: all of it repainted where it is. Its rows, the same in
    // its contents, were otherwise left where they were drawn.
    // Not in a provisional box: only measured there, it is laid out again in
    // its own, from where the frame found it -- and repainted, every frame
    // its parent measured it first, all of it, though nothing on the screen
    // moved (a fifth of the window, the rooms away from their top).
    if (fLaidOut && box != fLastBox && scene::work::provisionalDepth() == 0) {
      fState.markDamaged();
      fRingStale = true;
    }
    // At the end and at rest, the view stays at the end, however much comes
    // above and however its own box changes (a bar opened under it): not
    // left where it was to be glided down again. Not while it is moving: a
    // wheel moving it off the end is not pulled back.
    const bool following = !fStays && fLaidOut && this->atEnd() && !fScroll.dragging() && !fScroll.moving();
    // Several, in case the first goes with the change: the first of them
    // still there is kept in place -- those a provisional pass found before
    // it laid the rows out, where it came first.
    const std::vector<Anchor> anchors =
        box != fLastBox ? std::vector<Anchor>{} : given != nullptr ? *given : this->anchorsIn(box, offset);
    const bool laidOutBefore = fLaidOut;
    const skia::SkRect boxBefore = fLastBox;
    fLaidOut = true;
    fLastBox = box;
    fLastOffset = offset;
    const std::uint64_t laidBefore = scene::walkCounts().laidOut;
    const float extentBefore = fExtent;
    scene::eachChild(*this, [&](auto &child) {
      scene::layout(child, box);
      fListWaits = fListWaits || scene::stateOf(child).fChildrenWaiting;
    });
    if (fListWaits)
      scene::work::moving().push_back(fState.fId);  // the frame that lays them out, asked for
    const skia::SkRect content = scene::childBounds(*this);
    fExtent = std::max(0.0f, content.height() - box.height());
    // Anything in it laid out again, or the view another size: what was
    // drawn ahead no longer shows what is there. For the plane's ring, mark
    // the whole ring stale when the box or extent changed (e.g. a message
    // arriving below the view); when only specific items laid out without
    // changing extent, only dirty rows overlapping the held ring range so an
    // off-screen relayout does not force a full-ring redraw every frame.
    if (box != boxBefore || fExtent != extentBefore) {
      this->dropAhead();
      fRingStale = true;
    } else if (scene::walkCounts().laidOut != laidBefore) {
      this->dropAhead();
      if (fLayerActive && fLayerScale > 0.0f && fHeldTo > fHeldFrom) {
        const std::uint64_t pass = scene::work::layoutPass();
        bool sawItem = false;
        this->eachItem([&](const scene::State &item) {
          sawItem = true;
          if (item.fLaidPass != pass)
            return;
          const long y0 = static_cast<long>(std::floor((item.fBounds.fTop - box.fTop) * fLayerScale)) - 2;
          const long y1 = static_cast<long>(std::ceil((item.fBounds.fBottom - box.fTop) * fLayerScale)) + 2;
          if (y1 > fHeldFrom && y0 < fHeldTo) {
            if (!fHasRingDirty) {
              fRingDirtyFrom = y0;
              fRingDirtyTo = y1;
              fHasRingDirty = true;
            } else {
              fRingDirtyFrom = std::min(fRingDirtyFrom, y0);
              fRingDirtyTo = std::max(fRingDirtyTo, y1);
            }
          }
        });
        if (!sawItem)
          fRingStale = true;
      } else {
        fRingStale = true;
      }
    }
    if (fLayerActive && (fRingStale || fHasRingDirty) && scene::work::provisionalDepth() == 0) {
      scene::LayerHost *const host = scene::layerHost();
      if (host != nullptr && host->canCommitLayers())
        this->queuePlaneSync();
    }
    fScroll.setBounds(0.0f, fExtent);
    if (fJumpTo) {
      const float to = std::clamp(*fJumpTo, 0.0f, fExtent);
      fJumpTo.reset();
      fScroll.jumpTo(to);
      fState.markDamaged();
      fLastOffset = scene::snapToPixel(to);
    } else if (following && !fToEnd && fScroll.offset() != fExtent) {
      fScroll.jumpTo(fExtent);
      fLastOffset = scene::snapToPixel(fExtent);
      this->followed(offset);
    } else if (!fStays && laidOutBefore && !following && !fToEnd && !fGlidingToEnd && !fScroll.dragging() &&
               box.width() == boxBefore.width() && box.height() != boxBefore.height() &&
               scene::work::provisionalDepth() == 0) {
      // (Not in a provisional box, another height than its own: the view
      // moved by the difference and repainted whole -- away from the top
      // only, at the top the move clamped to nothing -- at every frame its
      // parent measured it first.)
      // Only its height changed -- a phone's keyboard come up under it, a
      // bar opened below: what was at its bottom stays at its bottom, as a
      // phone's apps keep it, not hidden under what came. Left alone, the
      // view kept its top, and the lines read last went under the keyboard.
      const float to = std::clamp(fScroll.offset() + boxBefore.height() - box.height(), 0.0f, fExtent);
      if (to != fScroll.offset()) {
        fScroll.jumpTo(to);
        fState.markDamaged();
        fLastOffset = scene::snapToPixel(to);
      }
    }
    // A glide to the end under way: the end it set out for is not where the
    // end is once the rows it passes are laid out -- measured taller than
    // guessed, more made as it nears the newest -- and it stopped short of
    // the bottom. It goes on to the end as it moves, until it is there or
    // the reader takes the view (a wheel, a drag, a jump elsewhere).
    if (fGlidingToEnd) {
      if (fScroll.dragging() || fScroll.target() != std::min(fEndTarget, fExtent)) {
        fGlidingToEnd = false;
      } else if (fScroll.target() != fExtent) {
        fScroll.glideTo(fExtent);
        fEndTarget = fScroll.target();
      } else if (!fScroll.moving()) {
        fGlidingToEnd = false;
      }
    }
    if (fToEnd) {
      fToEnd = false;
      if (fToEndGlide) {
        fScroll.glideTo(fExtent);
        fGlidingToEnd = true;
        fEndTarget = fScroll.target();
        // Begun here, in the layout -- after this frame's tick, which went by
        // it at rest: ticked from the next frame on, and that frame asked
        // for. Nothing else marked it, and the glide waited for some other
        // change to walk it -- the arrow to the newest pressed twice.
        scene::work::moving().push_back(fState.fId);
      } else {
        fScroll.jumpTo(fExtent);
        if (fLastOffset != scene::snapToPixel(fExtent)) {
          fState.markDamaged();
        }
        fLastOffset = scene::snapToPixel(fExtent);
      }
    }
    if (!anchors.empty()) {
      float moved = 0.0f;
      std::size_t best = anchors.size();
      this->eachItem([&](const scene::State &item) {
        for (std::size_t i = 0; i < best; ++i) {
          if (item.fId == anchors[i].id) {
            moved = item.fBounds.fTop - anchors[i].top;
            best = i;
            break;
          }
        }
      });
      // Shifted, not jumped: a drag or a glide under way -- a finger past
      // the top pulling history in -- goes on from where it is instead of
      // snapping back and forth.
      if (moved != 0.0f) {
        fScroll.shift(moved);
        fLastOffset = offset + scene::snapToPixel(moved);
        this->followed(offset);
      }
    }
    // A gesture this layout left moving -- the contents shorter than they
    // were under the view, its offset now past their end (the bounds are
    // not clamped to here, the target is clamped as it is used) -- ticked
    // from the next frame, which springs it back within them. Nothing else
    // marked it: the view stood where it was, drawn past the contents' end
    // with an empty band under the last row, and with nothing to scroll a
    // drag never armed (a tester's: the timeline frozen on a phone).
    if (fScroll.moving() && !fScroll.dragging())
      scene::work::moving().push_back(fState.fId);
    // The contents drawn where the view is -- and what of them is in view,
    // with a screen above and below, so what is scrolled to next is ready:
    // in the space they are laid out in, the view moved down by the offset.
    const skia::SkRect seen = box.makeOutset(0.0f, box.height()).makeOffset(0.0f, fLastOffset);
    scene::eachChild(*this, [&](auto &child) {
      scene::State &contents = scene::stateOf(child);
      contents.setShiftQuietly(0.0f, -fLastOffset);
      contents.fInView = seen;
    });
  }

  // Where a rect of the contents -- a row's bounds -- is in the view, and
  // back: the contents are laid out as if unscrolled.
  [[nodiscard]] skia::SkRect toView(const skia::SkRect &inContents) const {
    return inContents.makeOffset(0.0f, -fLastOffset);
  }
  [[nodiscard]] float contentsShift() const noexcept { return -fLastOffset; }

  // The items of the list: the children of what this scrolls.
  template <class F> void eachItem(F &&f) {
    skiff::scene::eachChild(*this, [&](auto &child) {
      // Where they are: what a move of the contents still owes them, paid.
      skiff::scene::detail::settle(child);
      skiff::scene::eachChild(child, [&](auto &item) { f(skiff::scene::stateOf(item)); });
    });
  }

  void update(double nowMs) {
    const double dt = fLastMs > 0.0 ? nowMs - fLastMs : 16.0;
    fLastMs = nowMs;
    fNowMs = nowMs;
    // At rest long enough: a pixel of it repainted, for the draw that draws
    // the screens above and below the view with it.
    if (fAheadDue && nowMs >= fAheadAtMs && this->atRest()) {
      fAheadDue = false;
      fAheadNow = true;
      const skia::SkRect &view = fState.fBounds;
      fState.fMovedDamage = skiff::scene::joined(
          fState.fMovedDamage, skia::SkRect::MakeLTRB(view.fRight - 1.0f, view.fBottom - 1.0f, view.fRight, view.fBottom));
    }
    // Rows its list only moved while its width moved: laid out now, at the
    // width it holds -- or moved again, where it moves still.
    if (std::exchange(fListWaits, false))
      skiff::scene::eachChild(*this, [](auto &contents) {
        skiff::scene::State &list = skiff::scene::stateOf(contents);
        if (std::exchange(list.fChildrenWaiting, false))
          list.invalidateLayout();
      });
    if (fScroll.advance(dt)) {
      this->scrolled();
    }
    // A drag held past an edge: the view goes on that way, frame by frame.
    if (fEdgeSpeed != 0.0f) {
      const float was = fScroll.offset();
      fScroll.jumpTo(was + fEdgeSpeed * static_cast<float>(dt));
      if (fScroll.offset() != was) {
        this->scrolled();
      }
    }
    if (fBarHiddenForPlane && this->atRest() && !fBarDragging) {
      fBarHiddenForPlane = false;
      if (fState.fHovered) {
        const skia::SkRect &view = fState.fBounds;
        const skia::SkRect bar = skia::SkRect::MakeLTRB(view.fRight - kBarReach, view.fTop, view.fRight, view.fBottom);
        fState.fMovedDamage = skiff::scene::joined(fState.fMovedDamage, bar);
        skiff::scene::work::mark(fState.fId);
      }
    }
  }
  [[nodiscard]] bool settling() const { return fScroll.moving() || this->listWaits(); }
  // Ticked while it moves, or a finger holds it: at rest, nothing to step.
  [[nodiscard]] bool wantsTick() const {
    return fScroll.moving() || fScroll.dragging() || fEdgeSpeed != 0.0f || fAheadDue || this->listWaits() ||
           fBarHiddenForPlane;
  }
  // Whether its list has rows it only moved, to be laid out at its width.
  [[nodiscard]] bool listWaits() const { return fListWaits; }
  // When it next wants a frame on its own: where it waits to draw ahead.
  [[nodiscard]] double wakeAt() const {
    return fAheadDue ? fAheadAtMs : std::numeric_limits<double>::infinity();
  }

  // The contents, and over them a thin bar on the right saying how much
  // there is and where the view is in it: only where there is more than
  // shows, and only while the pointer is over it or it moves.
  void draw(skiff::scene::Painting &painting, skia::SkCanvas *canvas, float alpha) {
    if (!this->drawIntoLayer(painting, canvas, alpha))
      this->drawContents(painting, canvas, alpha);
    if (fBarHiddenForPlane || fExtent <= 0.0f || !(fState.fHovered || fScroll.moving() || fScroll.dragging() || fBarDragging)) {
      return;
    }
    const skia::SkRect &box = fState.fBounds;
    const float thumb = this->thumbLength();
    const float at = this->thumbTop();
    skia::SkPaint paint;
    paint.setAntiAlias(true);
    const bool over = fBarDragging || this->overBar(fState.fHoverX, fState.fHoverY);
    paint.setColor(over ? scrollBarColours().over : scrollBarColours().bar);
    paint.setAlphaf(paint.getAlphaf() * alpha);
    canvas->drawRRect(skia::SkRRect::MakeRectXY(
                          skia::SkRect::MakeXYWH(box.fRight - 5.0f, at + 2.0f, 4.0f, thumb - 4.0f), 2.0f, 2.0f),
                      paint);
  }
  // Drawing ahead: at rest, the screen above the view and the screen below
  // it are drawn into pixels kept; while it scrolls, what comes into view
  // within them is put down from those -- not every row of the strip drawn
  // as it comes. Not where its contents read what is under them (a frosted
  // bubble's backdrop), where they must be drawn where they are: off there.
  void setDrawsAhead(bool ahead) {
    fDrawsAhead = ahead;
    if (!ahead) {
      this->dropAhead();
    }
  }
  void drawContents(skiff::scene::Painting &painting, skia::SkCanvas *canvas, float alpha) {
    namespace scene = skiff::scene;
    // Something in it repainted in place -- a picture come into a box that
    // keeps its size, laying nothing out: the screens drawn ahead show it as
    // it was. Kept, a scroll put them back over the rows, and the pictures
    // that had come since stayed placeholders on the screen (a quote's
    // thumbnail in a chat).
    if (std::exchange(fState.fBelowRedrawn, false))
      this->dropAhead();
    if (!fDrawsAhead || !scene::blitScrolling() || fExtent <= 0.0f || alpha < 0.999f) {
      scene::drawDefault(*this, painting, canvas, alpha);
      return;
    }
    const skia::SkMatrix matrix = canvas->getTotalMatrix();
    const bool plain = !matrix.hasPerspective() && matrix.getSkewX() == 0.0f && matrix.getSkewY() == 0.0f;
    // Moving: what is in the kept pixels put down from them, the rest drawn.
    const bool moving = fScroll.moving() || fScroll.dragging();
    const int saved = canvas->save();
    if (moving && plain) {
      for (const Ahead &one : fAhead) {
        if (!one.image || one.scaleX != matrix.getScaleX() || one.scaleY != matrix.getScaleY()) {
          continue;
        }
        const skia::SkRect shown = one.contents.makeOffset(0.0f, -fLastOffset);
        // Where it goes on the device: where it was drawn, moved by as many
        // whole pixels as the view has moved since.
        const float dy = std::round((one.offset - fLastOffset) * matrix.getScaleY());
        canvas->save();
        canvas->clipRect(shown);
        canvas->resetMatrix();
        canvas->drawImage(one.image.get(), static_cast<float>(one.device.fLeft),
                          static_cast<float>(one.device.fTop) + dy);
        canvas->restore();
        canvas->clipRect(shown, skia::SkClipOp::kDifference, false);
      }
    }
    scene::drawDefault(*this, painting, canvas, alpha);
    canvas->restoreToCount(saved);
    // At rest, the view moved or its contents laid out again since they
    // were drawn: drawn again once it has been still a moment -- or now,
    // where this is the draw that moment asked for.
    const bool stale = !fAhead[0].image || fAhead[0].offset != fLastOffset;
    if (fAheadNow && plain && !moving) {
      fAheadNow = false;
      this->drawAhead(painting, canvas, matrix);
    } else if (stale || moving) {
      fAheadDue = true;
      fAheadAtMs = fNowMs + kAheadQuietMs;
      skiff::scene::work::mark(fState.fId);
    }
  }
  // The screens above and below the view, drawn as the canvas would draw
  // them, each into pixels of its own.
  void drawAhead(skiff::scene::Painting &painting, skia::SkCanvas *canvas, const skia::SkMatrix &matrix) {
    namespace scene = skiff::scene;
    const skia::SkRect view = fState.fBounds;
    const float reach = view.height();
    // In the contents' own space: laid out as if not scrolled.
    const float top = view.fTop + fLastOffset;
    const float contentsTop = view.fTop;
    const float contentsBottom = view.fBottom + fExtent;
    const std::array<skia::SkRect, 2> wanted{
        skia::SkRect::MakeLTRB(view.fLeft, std::max(contentsTop, top - reach), view.fRight, top),
        skia::SkRect::MakeLTRB(view.fLeft, top + view.height(), view.fRight,
                               std::min(contentsBottom, top + view.height() + reach))};
    for (std::size_t i = 0; i < wanted.size(); ++i) {
      Ahead &one = fAhead[i];
      one = Ahead{};
      if (wanted[i].height() < 1.0f) {
        continue;
      }
      const skia::SkRect shown = wanted[i].makeOffset(0.0f, -fLastOffset);
      const skia::SkIRect device = matrix.mapRect(shown).roundOut();
      if (device.isEmpty()) {
        continue;
      }
      const skia::SkImageInfo info = skia::SkImageInfo::MakeN32Premul(device.width(), device.height());
      skia::Sp<skia::SkSurface> surface = canvas->makeSurface(info);
      if (!surface) {
        surface = skia::Raster(info);
      }
      if (!surface) {
        continue;
      }
      skia::SkCanvas *into = surface->getCanvas();
      into->clear(skia::SkColor{0});
      into->translate(static_cast<float>(-device.fLeft), static_cast<float>(-device.fTop));
      into->concat(matrix);
      into->clipRect(shown);
      scene::eachChild(*this, [&](auto &child) { scene::draw(child, painting, into, 1.0f); });
      one.image = surface->makeImageSnapshot();
      one.contents = wanted[i];
      one.device = device;
      one.offset = fLastOffset;
      one.scaleX = matrix.getScaleX();
      one.scaleY = matrix.getScaleY();
    }
  }
  void dropAhead() {
    for (Ahead &one : fAhead) {
      one = Ahead{};
    }
  }
  // Its contents into its plane (setUsesLayer, the host's planes): what the
  // ring does not hold of the rows around the view drawn into it, and the
  // rows repainted in view; the plane shown where the view is, from the row
  // at its top; the window cleared over the view, its bar drawn over that
  // as ever. False where it cannot -- no host or no plane, a canvas turned
  // or faded -- its plane hidden, the view drawn into the window.
  //
  // The ring: the contents' rows from their top in device pixels, row c at
  // c modulo the ring's length -- and again a ring further on, so that any
  // ring's length of rows in a row, wherever they begin, is one stretch of
  // the plane: shown from there, nothing ever moved within it.
  void queuePlaneSync() {
    auto &syncs = skiff::scene::planeSyncs();
    for (const auto &one : syncs) {
      if (one.node == fState.fId)
        return;
    }
    syncs.push_back({fState.fId, this, [](void *target, skiff::scene::Painting &painting, float scale) -> bool {
                       return static_cast<ScrollContainer *>(target)->syncLayerDirect(painting, scale);
                     }});
  }
  bool syncLayerDirect(skiff::scene::Painting &painting, float scale) {
    if (!fLayerActive || !fLayer || !fUsesLayer || skiff::scene::layerHost() == nullptr)
      return false;
    if (fLastMatrix.getScaleY() != scale || fState.fBounds.isEmpty())
      return false;
    return this->updateLayerPixels(painting, fLastMatrix, false, skia::SkIRect::MakeEmpty());
  }
  bool updateLayerPixels(skiff::scene::Painting &painting, const skia::SkMatrix &matrix, bool repainted,
                         const skia::SkIRect &clip) {
    namespace scene = skiff::scene;
    scene::LayerHost *const host = scene::layerHost();
    const skia::SkRect view = fState.fBounds;
    const bool plain = !matrix.hasPerspective() && matrix.getSkewX() == 0.0f && matrix.getSkewY() == 0.0f &&
                       matrix.getScaleX() > 0.0f && matrix.getScaleY() > 0.0f;
    if (!fUsesLayer || host == nullptr || !plain || view.isEmpty()) {
      this->hideLayer();
      return false;
    }
    if (fLayerBackgroundFrom != nullptr && *fLayerBackgroundFrom != fLayerBackground) {
      fLayerBackground = *fLayerBackgroundFrom;  // the theme changed: the ring on its colour
      fRingStale = true;
    }
    const skia::SkIRect place = matrix.mapRect(view).round();
    if (place.isEmpty()) {
      this->hideLayer();
      return false;
    }
    const int width = place.width();
    const int height = place.height();
    // The view's rows and some more, a part above and a part below.
    const int ring = height + std::max(64, height / 4);
    const float scale = matrix.getScaleY();
    if (!fLayer || width != fLayerWidth || ring != fRing || scale != fLayerScale) {
      this->hideLayer();
      fLayer = host->makeLayer(width, 2 * ring);
      fLayerWidth = width;
      fRing = ring;
      fLayerScale = scale;
      fHeldFrom = fHeldTo = 0;
      if (!fLayer)
        return false;
    }
    std::size_t rowBytes = 0;
    void *const pixels = fLayer->pixels(rowBytes);
    if (pixels == nullptr || rowBytes < static_cast<std::size_t>(width) * 4u) {
      this->hideLayer();
      return false;
    }
    // The view shows rows [top, top + height); the ring holds [from, to).
    const long top = std::lround(fLastOffset * scale);
    const long from = top - (ring - height) / 2;
    const long to = from + ring;
    std::vector<std::pair<long, long>> rows;
    if (repainted) {
      rows.emplace_back(top + (clip.fTop - place.fTop), top + (clip.fBottom - place.fTop));
    }
    const bool below = std::exchange(fState.fBelowRedrawn, false);
    const bool hadDirty = std::exchange(fHasRingDirty, false);
    const long dirtyFrom = fRingDirtyFrom;
    const long dirtyTo = fRingDirtyTo;
    if (std::exchange(fRingStale, false) || fHeldTo <= from || fHeldFrom >= to) {
      rows.emplace_back(from, to);
    } else {
      if (hadDirty && dirtyTo > from && dirtyFrom < to) {
        rows.emplace_back(std::max(from, dirtyFrom), std::min(to, dirtyTo));
      }
      if (below || repainted) {
        fHeldFrom = std::max(fHeldFrom, top);
        fHeldTo = std::min(fHeldTo, top + height);
      }
      if (from < fHeldFrom)
        rows.emplace_back(from, fHeldFrom);
      if (fHeldTo < to)
        rows.emplace_back(fHeldTo, to);
    }
    std::ranges::sort(rows);
    auto *const base = static_cast<std::uint8_t *>(pixels);
    const std::size_t scratchRowBytes = static_cast<std::size_t>(width) * 4u;
    constexpr long kMaxChunk = 256;
    long done = from;  // drawn up to, of the rows in order
    for (auto [a, b] : rows) {
      a = std::max({a, done, from});
      b = std::min(b, to);
      for (long c = a; c < b;) {
        const long r = ((c % ring) + ring) % ring;
        const long n = std::min<long>({b - c, ring - r, kMaxChunk});
        // Render into an offscreen scratch strip first, then copy finished
        // scanlines into both ring halves so the display engine never scans
        // out a wiped background or partially drawn bubbles.
        const std::size_t need = static_cast<std::size_t>(n) * scratchRowBytes;
        if (fRingScratch.size() < need)
          fRingScratch.resize(need);
        skia::Sp<skia::SkSurface> scratch = skia::WrapPixels(
            skia::SkImageInfo::MakeN32Premul(width, static_cast<int>(n)), fRingScratch.data(), scratchRowBytes);
        if (!scratch) {
          this->hideLayer();
          return false;
        }
        skia::SkCanvas *const into = scratch->getCanvas();
        into->save();
        into->clipRect(skia::SkRect::MakeWH(static_cast<float>(width), static_cast<float>(n)));
        into->drawColor(fLayerBackground, skia::SkBlendMode::kSrc);
        // the device's row of content row c put at row 0 of the scratch strip
        into->translate(static_cast<float>(-place.fLeft), static_cast<float>(-c + top - place.fTop));
        into->concat(matrix);
        scene::eachChild(*this, [&](auto &child) { scene::draw(child, painting, into, 1.0f); });
        into->restore();
        for (long k = 0; k < n; ++k) {
          const std::uint8_t *const src = fRingScratch.data() + static_cast<std::size_t>(k) * scratchRowBytes;
          std::memcpy(base + static_cast<std::size_t>(r + k) * rowBytes, src, scratchRowBytes);
          std::memcpy(base + static_cast<std::size_t>(r + ring + k) * rowBytes, src, scratchRowBytes);
        }
        fLayer->drawn(skia::SkIRect::MakeLTRB(0, static_cast<int>(r), width, static_cast<int>(r + n)));
        fLayer->drawn(skia::SkIRect::MakeLTRB(0, static_cast<int>(r + ring), width, static_cast<int>(r + ring + n)));
        c += n;
      }
      done = std::max(done, b);
    }
    fHeldFrom = from;
    fHeldTo = to;
    fLastMatrix = matrix;
    fLayer->show(place, 0, static_cast<int>(((top % ring) + ring) % ring));
    fLayerActive = true;
    return true;
  }
  bool drawIntoLayer(skiff::scene::Painting &painting, skia::SkCanvas *canvas, float alpha) {
    if (alpha < 0.999f) {
      this->hideLayer();
      return false;
    }
    const skia::SkRect view = fState.fBounds;
    const skia::SkMatrix matrix = canvas->getTotalMatrix();
    const skia::SkIRect place = matrix.mapRect(view).round();
    // What is repainted in view -- the canvas cut to it -- drawn again; not
    // where only the bar is (drawn over the plane, in the window).
    skia::SkIRect clip = canvas->getDeviceClipBounds();
    const int barLeft = place.fRight - static_cast<int>(std::ceil(kBarReach * matrix.getScaleX()));
    const bool repainted = clip.intersect(place) && clip.fLeft < barLeft;
    if (!this->updateLayerPixels(painting, matrix, repainted, clip))
      return false;
    // The window over the view: clear, the plane seen through it.
    canvas->save();
    canvas->clipRect(view);
    canvas->clear(skia::SkColor{0});
    canvas->restore();
    return true;
  }
  // Its plane hidden (the view drawn into the window meanwhile): what it
  // holds drawn again, all of it, when it is shown again.
  void hideLayer() {
    if (fLayer && fLayerActive) {
      fLayer->show(skia::SkIRect::MakeEmpty(), 0, 0);
      fRingStale = true;
    }
    fLayerActive = false;
    fHasRingDirty = false;
    fBarHiddenForPlane = false;
  }
  [[nodiscard]] bool atRest() const { return !fScroll.moving() && !fScroll.dragging() && fEdgeSpeed == 0.0f; }

  // Hovered or not, only its bar shows or goes -- and only where there is
  // one: a list that does not scroll has none, and the pointer going in and
  // out of it changed nothing on the screen yet repainted a strip of it.
  [[nodiscard]] bool hoverChangesAppearance() const { return fExtent > 0.0f; }
  // What the hover changes: the thumb, where it is drawn -- not the bar's
  // whole height.
  [[nodiscard]] skia::SkRect hoverDamage() const {
    const skia::SkRect &box = fState.fBounds;
    const float top = this->thumbTop();
    return skia::SkRect::MakeLTRB(box.fRight - 6.0f, top, box.fRight, top + this->thumbLength() + 1.0f);
  }
  // Whether the view is at the end of the contents, as a chat's newest.
  [[nodiscard]] bool atEnd(float slack = 4.0f) const noexcept {
    return fScroll.offset() >= fExtent - slack;
  }

  [[nodiscard]] bool onScroll(float ticks) {
    fScroll.wheel(ticks, 60.0f);
    this->scrolled();
    return true;
  }
  // A wheel over something inside that did not use it -- a message's text,
  // a row that takes presses -- scrolls this on the way back up: the
  // innermost container scrolls, as in any toolkit.
  void onPointer(const skiff::scene::phase::bubble &, const skiff::scene::pointer::scroll &wheel,
                 skiff::scene::PointerReply &reply) {
    if (fExtent > 0.0f && this->onScroll(wheel.dy)) {
      reply.handle();
    }
  }

  // The bar: where its thumb is, and whether a point is over the bar.
  [[nodiscard]] float thumbLength() const {
    const float view = fState.fBounds.height();
    return std::max(24.0f, view * view / (view + fExtent));
  }
  [[nodiscard]] float thumbTop() const {
    const float view = fState.fBounds.height();
    return fState.fBounds.fTop +
           (view - this->thumbLength()) * std::clamp(fScroll.offset() / std::max(fExtent, 1.0f), 0.0f, 1.0f);
  }
  [[nodiscard]] bool overBar(float x, float y) const {
    return fExtent > 0.0f && x >= fState.fBounds.fRight - kBarReach && x <= fState.fBounds.fRight &&
           y >= fState.fBounds.fTop && y <= fState.fBounds.fBottom;
  }
  // The offset that puts the thumb's grabbed point under y.
  void dragBarTo(float y) {
    const float room = std::max(1.0f, fState.fBounds.height() - this->thumbLength());
    const float at = std::clamp((y - fBarGrab - fState.fBounds.fTop) / room, 0.0f, 1.0f);
    fScroll.jumpTo(at * fExtent);
    this->scrolled();
  }
  static constexpr float kBarReach = 12.0f;

  // Dragging the contents, which is how a finger scrolls. A press is watched
  // in the capture phase and only remembered -- a press that does not travel
  // belongs to what is under it. Past the slop this takes the pointer, and
  // the rest of the gesture comes to it as the target.
  using Node::onPointer;
  template <class Phase>
  void onPointer(const Phase &, const skiff::scene::pointer::down &press,
                 skiff::scene::PointerReply &reply)
    requires(std::same_as<Phase, skiff::scene::phase::capture> ||
             std::same_as<Phase, skiff::scene::phase::target>)
  {
    // Only the main button drags or scrolls: a right press is for what is
    // under it -- a message's menu -- and was caught as the end of a glide
    // a wheel had started, and never reached it.
    if (press.button > 1) {
      return;
    }
    // On the bar: its thumb is taken where it was pressed, or, pressed
    // beside the thumb, brought under the pointer by its middle.
    if (this->overBar(press.x, press.y)) {
      const float top = this->thumbTop();
      const float length = this->thumbLength();
      fBarGrab = press.y >= top && press.y <= top + length ? press.y - top : length * 0.5f;
      fBarDragging = true;
      fBarHiddenForPlane = false;
      this->dragBarTo(press.y);
      reply.capturePointer();
      reply.suppressHover();
      reply.handle();
      return;
    }
    fArmed = fExtent > 0.0f; // nothing to scroll, nothing to drag
    fPressedAt = std::chrono::steady_clock::now();
    fPressX = press.x;
    fPressY = press.y;
    if (fArmed) {
      reply.suppressHover();
      this->deferIn(Phase{}, reply);
    }
    if (fScroll.press(press.y)) {
      reply.handle(); // the press was spent catching a flick
    }
  }
  template <class Phase>
  void onPointer(const Phase &, const skiff::scene::pointer::move &move,
                 skiff::scene::PointerReply &reply)
    requires(std::same_as<Phase, skiff::scene::phase::capture> ||
             std::same_as<Phase, skiff::scene::phase::target>)
  {
    if (fBarDragging) {
      this->dragBarTo(move.y);
      reply.handle();
      return;
    }
    // Something in it holds the pointer -- a text being selected -- and is
    // dragged past its top or bottom: it scrolls that way, faster the
    // further out, until the drag comes back or ends.
    if (reply.fCaptured && reply.fTarget != fState.fId) {
      const skia::SkRect &box = fState.fBounds;
      const float out = move.y < box.fTop ? move.y - box.fTop : (move.y > box.fBottom ? move.y - box.fBottom : 0.0f);
      const float speed = std::clamp(out, -150.0f, 150.0f) * kEdgeSpeed;
      if (speed != fEdgeSpeed) {
        fEdgeSpeed = speed;
        skiff::scene::work::mark(fState.fId);  // ticked from now, or no longer
      }
    }
    if (!fArmed) {
      return;
    }
    // Something under it holds the pointer -- a message swiped to answer
    // it, begun on this very drag: the drag is its. Asked only once this had
    // begun to move the list, both went on together, and this, taking every
    // move and the release on their way down, left the swipe stuck.
    if (!fScroll.dragging() && reply.fCaptured && reply.fTarget != fState.fId) {
      fArmed = false;
      return;
    }
    // Held still a while before moving: the press was for what is under it
    // -- a selection being begun in a text -- not for scrolling.
    if (!fScroll.dragging() && std::chrono::steady_clock::now() - fPressedAt > kHoldBeforeSelecting) {
      fArmed = false;
      return;
    }
    if (!fScroll.dragging()) {
      const float dx = move.x - fPressX;
      const float dy = move.y - fPressY;
      if (std::abs(dx) >= skiff::scene::ScrollGesture::kSlop &&
          std::abs(dx) > std::abs(dy)) {
        // Direction is decided once: a horizontal gesture never turns into
        // list scrolling later in the same contact.
        fArmed = false;
        return;
      }
    }
    reply.suppressHover();
    const bool wasDragging = fScroll.dragging();
    if (!fScroll.drag(move.y, fNowMs)) {
      return;
    }
    if (!wasDragging) {
      if (reply.fCaptured) {
        fArmed = false; // something else is already being dragged
        return;
      }
      reply.capturePointer();
    }
    this->scrolled();
    reply.handle();
  }
  template <class Phase>
  void onPointer(const Phase &, const skiff::scene::pointer::up &,
                 skiff::scene::PointerReply &reply)
    requires(std::same_as<Phase, skiff::scene::phase::capture> ||
             std::same_as<Phase, skiff::scene::phase::target>)
  {
    this->finish(reply);
  }
  template <class Phase>
  void onPointer(const Phase &, const skiff::scene::pointer::cancel &,
                 skiff::scene::PointerReply &reply)
    requires(std::same_as<Phase, skiff::scene::phase::capture> ||
             std::same_as<Phase, skiff::scene::phase::target>)
  {
    this->finish(reply);
  }

  // A target in its own right, so the empty part of a short list can still
  // be dragged. Draws nothing for a pointer.
  [[nodiscard]] bool acceptsInput() const { return true; }

  // What the gesture does at its end, released or cancelled.
  void finish(skiff::scene::PointerReply &reply) {
    fEdgeSpeed = 0.0f;
    if (fBarDragging) {
      fBarDragging = false;
      reply.releasePointer();
      reply.handle();
      return;
    }
    if (fArmed || fScroll.dragging()) {
      reply.suppressHover();
    }
    if (fScroll.dragging()) {
      fScroll.release(fNowMs);
      // laid out as a scroll is: in a plane (or copied) quietly, the rows
      // coming into view drawn as it flicks -- not the view invalidated
      // whole, every row of its plane drawn again as it was let go (a
      // frame of 17 ms on the board, where the flick's others took 6)
      this->scrolled();
      reply.releasePointer();
      reply.handle();
    }
    fArmed = false;
  }
  // Watching from above, the press is deferred: the target must not click
  // before this has had its chance to make the press a drag.
  static void deferIn(skiff::scene::phase::capture,
                      skiff::scene::PointerReply &reply) {
    reply.deferClick();
  }
  static void deferIn(skiff::scene::phase::target, skiff::scene::PointerReply &) {}

  std::tuple<Children...> fChildren;

private:
  bool fStays = false;
  skiff::scene::ScrollGesture fScroll;
  float fExtent = 0.0f;
  // What was drawn ahead: above the view, below it -- each the part of the
  // contents it shows (in their own space), where it was put on the device
  // and at which offset and scale.
  struct Ahead {
    skia::Sp<skia::SkImage> image;
    skia::SkRect contents = skia::SkRect::MakeEmpty();
    skia::SkIRect device = skia::SkIRect::MakeEmpty();
    float offset = 0.0f;
    float scaleX = 0.0f, scaleY = 0.0f;
  };
  std::array<Ahead, 2> fAhead;
  // Its plane (setUsesLayer), the ring of its rows: its width, the ring's
  // length, the scale it was drawn at; the rows it holds, [fHeldFrom,
  // fHeldTo) from the contents' top in device pixels; drawn into at the last
  // draw; or to be drawn again whole.
  std::shared_ptr<skiff::scene::HostLayer> fLayer;
  int fLayerWidth = 0;
  int fRing = 0;
  float fLayerScale = 0.0f;
  long fHeldFrom = 0;
  long fHeldTo = 0;
  skia::SkColor fLayerBackground = skia::colorSetARGB(255, 0, 0, 0);
  const skia::SkColor *fLayerBackgroundFrom = nullptr;  // where it is read, if it follows a theme
  bool fUsesLayer = false;
  bool fLayerActive = false;
  bool fRingStale = true;
  long fRingDirtyFrom = 0;
  long fRingDirtyTo = 0;
  bool fHasRingDirty = false;
  bool fBarHiddenForPlane = false;
  skia::SkMatrix fLastMatrix = skia::SkMatrix::I();
  std::vector<std::uint8_t> fRingScratch;
  bool fDrawsAhead = false;  // off until it settles where nothing is to be drawn ahead
  // Waiting to draw ahead, until when; and the draw that does it asked for.
  bool fAheadDue = false;
  bool fAheadNow = false;
  double fAheadAtMs = 0.0;
  static constexpr double kAheadQuietMs = 250.0;
  double fLastMs = 0.0;
  double fNowMs = 0.0;
  float fPressX = 0.0f;
  float fPressY = 0.0f;
  bool fArmed = false;
  // How fast a drag past an edge scrolls: pixels a millisecond, for each
  // pixel it is past; and how fast it does now.
  static constexpr float kEdgeSpeed = 0.01f;
  float fEdgeSpeed = 0.0f;
  bool fToEnd = false;
  // Its list has rows it only moved while its width moved (State's
  // fChildrenWaiting): laid out at the next frame.
  bool fListWaits = false;
  std::optional<float> fJumpTo;
  bool fToEndGlide = true;
  bool fCopies = true;
  bool fHolds = true;
  // Gliding to the end, and the end it was last aimed at: aimed again as the
  // end moves on.
  bool fGlidingToEnd = false;
  float fEndTarget = 0.0f;
  // When the press was, and how long it may rest before a move is no
  // longer a scroll.
  std::chrono::steady_clock::time_point fPressedAt{};
  static constexpr std::chrono::milliseconds kHoldBeforeSelecting{250};
  // The bar's thumb being dragged, and where on it it was taken.
  bool fBarDragging = false;
  float fBarGrab = 0.0f;
  // Where the contents were last laid out: a scroll alone moves them.
  bool fLaidOut = false;
  skia::SkRect fLastBox = skia::SkRect::MakeEmpty();
  float fLastOffset = 0.0f;
  std::optional<Provisional> fFrameStart;  // as the frame found it
  Left fLeft;                              // as its last layout left it
};

} // namespace skiff::nodes
