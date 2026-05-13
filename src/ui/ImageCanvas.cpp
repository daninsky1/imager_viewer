#include "ui/ImageCanvas.hpp"

#include "ui/Fonts.hpp"

#include <SDL3/SDL_mouse.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace image_viewer::ui {

namespace {

BLRgba32 bgColor{24, 26, 30, 255};
BLRgba32 faceColor{250, 204, 21, 255};
BLRgba32 labelBg{0, 0, 0, 180};

void drawText(BLContext& context, const std::string& text, double x, double y, double size, BLRgba32 color) {
  BLFontFace fontFace;
  if (!loadUiFont(fontFace)) return;
  BLFont font;
  font.createFromFace(fontFace, static_cast<float>(size));
  context.fillUtf8Text(BLPoint{x, y}, font, text.data(), text.size(), color);
}

}  // namespace

double fitScaleForImage(int imageWidth, int imageHeight, RectD viewport) {
  if (imageWidth <= 0 || imageHeight <= 0 || viewport.width <= 0.0 || viewport.height <= 0.0) {
    return 1.0;
  }
  return std::min(viewport.width / static_cast<double>(imageWidth),
                  viewport.height / static_cast<double>(imageHeight));
}

RectD displayedImageRect(int imageWidth, int imageHeight, RectD viewport, double scale, PointD panOffset) {
  const double displayWidth = static_cast<double>(imageWidth) * scale;
  const double displayHeight = static_cast<double>(imageHeight) * scale;
  return {
      viewport.x + (viewport.width - displayWidth) / 2.0 + panOffset.x,
      viewport.y + (viewport.height - displayHeight) / 2.0 + panOffset.y,
      displayWidth,
      displayHeight,
  };
}

RectD imageNormalizedRegionToScreenRect(const metadata::FaceRegion& region,
                                        int imageWidth,
                                        int imageHeight,
                                        RectD viewport,
                                        double scale,
                                        PointD panOffset) {
  const RectD imageRect = displayedImageRect(imageWidth, imageHeight, viewport, scale, panOffset);
  return {
      imageRect.x + region.normalizedX * static_cast<double>(imageWidth) * scale,
      imageRect.y + region.normalizedY * static_cast<double>(imageHeight) * scale,
      region.normalizedWidth * static_cast<double>(imageWidth) * scale,
      region.normalizedHeight * static_cast<double>(imageHeight) * scale,
  };
}

void ImageCanvas::setDocument(const image::ImageDocument* document) {
  _document = document;
  if (document != nullptr) _statusMessage.clear();
  invalidateRenderCache();
  fitToWindow();
}

void ImageCanvas::setStatusMessage(std::string message) {
  _statusMessage = std::move(message);
}

void ImageCanvas::zoomIn() {
  _zoom = std::min(16.0, _zoom * 1.25);
  invalidateRenderCache();
}

void ImageCanvas::zoomOut() {
  _zoom = std::max(0.05, _zoom / 1.25);
  invalidateRenderCache();
}

void ImageCanvas::fitToWindow() {
  _zoom = 1.0;
  _panOffset = {};
  invalidateRenderCache();
}

Size ImageCanvas::layout(const BoxConstraints& boxConstraints) {
  const Size nextSize = {boxConstraints.maxWidth, boxConstraints.maxHeight};
  if (nextSize.width != _size.width || nextSize.height != _size.height) {
    invalidateRenderCache();
  }
  _size = nextSize;
  return normalize(boxConstraints);
}

void ImageCanvas::invalidateRenderCache() {
  _fitCache.reset();
  _fitCacheDocument = nullptr;
  _fitCacheWidth = 0;
  _fitCacheHeight = 0;
}

BLImage& ImageCanvas::fittedImageCache(RectD imageRect) {
  const int width = std::max(1, static_cast<int>(std::lround(imageRect.width)));
  const int height = std::max(1, static_cast<int>(std::lround(imageRect.height)));
  if (_fitCacheDocument == _document && _fitCacheWidth == width && _fitCacheHeight == height) {
    return _fitCache;
  }

  _fitCache = BLImage(width, height, BL_FORMAT_PRGB32);
  BLContext cacheContext(_fitCache);
  cacheContext.blitImage(BLRect{0.0, 0.0, static_cast<double>(width), static_cast<double>(height)},
                         _document->pixels);
  cacheContext.end();
  _fitCacheDocument = _document;
  _fitCacheWidth = width;
  _fitCacheHeight = height;
  return _fitCache;
}

RectD ImageCanvas::viewport(Position offset) const {
  return {
      static_cast<double>(offset.x),
      static_cast<double>(offset.y),
      static_cast<double>(_size.width),
      static_cast<double>(_size.height),
  };
}

double ImageCanvas::effectiveScale() const {
  if (_document == nullptr) return 1.0;
  return fitScaleForImage(_document->width, _document->height, {0, 0, static_cast<double>(_size.width), static_cast<double>(_size.height)}) * _zoom;
}

void ImageCanvas::render(BLContext& context, Position offset) {
  context.save();
  context.clipToRect(BLRectI{offset.x, offset.y, _size.width, _size.height});
  context.fillRect(BLRectI{offset.x, offset.y, _size.width, _size.height}, bgColor);

  if (_document == nullptr || _document->width <= 0 || _document->height <= 0) {
    drawText(context, _statusMessage.empty() ? "Open an image file or folder." : _statusMessage, offset.x + 24.0, offset.y + 42.0, 18.0, BLRgba32{220, 226, 235, 255});
    context.restore();
    return;
  }

  const double scale = effectiveScale();
  const RectD imageRect = displayedImageRect(_document->width, _document->height, viewport(offset), scale, _panOffset);
  const bool useFitCache = std::abs(_zoom - 1.0) < 0.0001 &&
                           std::abs(_panOffset.x) < 0.0001 &&
                           std::abs(_panOffset.y) < 0.0001;
  if (useFitCache) {
    BLImage& cache = fittedImageCache(imageRect);
    context.blitImage(BLPoint{imageRect.x, imageRect.y}, cache);
  } else {
    context.blitImage(BLRect{imageRect.x, imageRect.y, imageRect.width, imageRect.height}, _document->pixels);
  }

  if (_facesVisible) {
    for (const auto& face : _document->faceRegions) {
      const RectD rect = imageNormalizedRegionToScreenRect(face, _document->width, _document->height, viewport(offset), scale, _panOffset);
      context.strokeRect(BLRect{rect.x, rect.y, rect.width, rect.height}, faceColor);
      if (!face.name.empty()) {
        const double labelY = std::max(static_cast<double>(offset.y + 18), rect.y - 6.0);
        const double labelWidth = std::max(56.0, static_cast<double>(face.name.size()) * 8.0 + 12.0);
        context.fillRoundRect(BLRoundRect{rect.x, labelY - 18.0, labelWidth, 20.0, 3.0}, labelBg);
        drawText(context, face.name, rect.x + 6.0, labelY - 4.0, 13.0, BLRgba32{255, 255, 255, 255});
      }
    }
  }

  context.restore();
}

::ui::Event& ImageCanvas::eventHandler(::ui::Event& event) {
  if (event.sdlEvent.type == SDL_EVENT_MOUSE_WHEEL) {
    if (event.sdlEvent.wheel.y > 0) zoomIn();
    if (event.sdlEvent.wheel.y < 0) zoomOut();
    event.handled = true;
    return event;
  }

  if (!event.hasPosition) return event;

  switch (event.sdlEvent.type) {
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
    if (event.sdlEvent.button.button == SDL_BUTTON_LEFT) {
      _panning = true;
      _lastPointer = event.position;
      event.handled = true;
    }
    break;
  case SDL_EVENT_MOUSE_BUTTON_UP:
    if (event.sdlEvent.button.button == SDL_BUTTON_LEFT) {
      _panning = false;
      event.handled = true;
    }
    break;
  case SDL_EVENT_MOUSE_MOTION:
    if (_panning && _zoom > 1.0) {
      _panOffset.x += static_cast<double>(event.position.x - _lastPointer.x);
      _panOffset.y += static_cast<double>(event.position.y - _lastPointer.y);
      invalidateRenderCache();
      _lastPointer = event.position;
      event.handled = true;
    }
    break;
  default:
    break;
  }
  return event;
}

}  // namespace image_viewer::ui
