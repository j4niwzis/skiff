// skiff/sel4wm_layers.h: planes for skiff's scroll views from the window
// manager of the system on seL4 (SDL_sel4wm.h, SDL3's sel4wm driver). A
// scroll view's plane (scene::HostLayer) is a layer of the window's, under
// the window's own pixels -- on the Orange Pi PC, a layer of the display
// engine (DE2), which scrolls it: the view drawn once into a ring of rows,
// shown from where it is scrolled to.
//
//   skiff::sel4wm::Planes planes(window);
//   skiff::scene::layerHost() = &planes;
//   messages.setUsesLayer(true, kChatBackground);
//
// The layers go with the window's frames (SDL_GL_SwapWindow,
// SDL_UpdateWindowSurface, SEL4WM_Commit). A window has few of them: a
// scroll view that finds none left draws into the window, as anywhere else.
#pragma once

#include <SDL3/SDL_sel4wm.h>

import std;
import skia;
import skiff.scene;

namespace skiff::sel4wm {

// A layer of a window, as a scroll view's plane.
class Plane final : public skiff::scene::HostLayer {
public:
  explicit Plane(SEL4WM_Layer *layer) : fLayer(layer) {}
  Plane(const Plane &) = delete;
  Plane &operator=(const Plane &) = delete;
  ~Plane() override { SEL4WM_DestroyLayer(fLayer); }

  void *pixels(std::size_t &rowBytes) override {
    int pitch = 0;
    void *const at = SEL4WM_GetLayerPixels(fLayer, &pitch);
    rowBytes = pitch > 0 ? static_cast<std::size_t>(pitch) : 0u;
    return at;
  }
  // what changed told: the window manager cleans it from the cache at the
  // next commit
  void drawn(const skia::SkIRect &rect) override {
    const SDL_Rect changed{rect.fLeft, rect.fTop, rect.width(), rect.height()};
    SEL4WM_LayerDrawn(fLayer, &changed);
  }
  void show(const skia::SkIRect &place, int fromX, int fromY) override {
    if (place.isEmpty()) {
      SEL4WM_PlaceLayer(fLayer, 0, 0, 0, 0);  // nothing of it shown
      return;
    }
    SEL4WM_PlaceLayer(fLayer, place.fLeft, place.fTop, place.width(), place.height());
    SEL4WM_ScrollLayer(fLayer, fromX, fromY);
  }

private:
  SEL4WM_Layer *fLayer;
};

// A window's layers for its scene's scroll views: each under the window's
// own pixels (where the scene leaves them clear, over the view), opaque.
class Planes final : public skiff::scene::LayerHost {
public:
  explicit Planes(SDL_Window *window) : fWindow(window) {}

  std::shared_ptr<skiff::scene::HostLayer> makeLayer(int width, int height) override {
    SEL4WM_Layer *const layer = SEL4WM_CreateLayer(fWindow, width, height);
    if (layer == nullptr) {
      return nullptr;
    }
    SEL4WM_SetLayerUnder(layer, true);
    SEL4WM_SetLayerAlpha(layer, 255, true);
    return std::make_shared<Plane>(layer);
  }

private:
  SDL_Window *fWindow;
};

}  // namespace skiff::sel4wm
