#pragma once

#include "image/ImageDocument.hpp"
#include "metadata/FaceRegion.hpp"

#include <widget.h>

#include <blend2d.h>

#include <optional>
#include <string>

namespace image_viewer::ui {

struct RectD {
  double x = 0.0;
  double y = 0.0;
  double width = 0.0;
  double height = 0.0;
};

struct PointD {
  double x = 0.0;
  double y = 0.0;
};

double fitScaleForImage(int imageWidth, int imageHeight, RectD viewport);
RectD displayedImageRect(int imageWidth, int imageHeight, RectD viewport, double scale, PointD panOffset);
RectD imageNormalizedRegionToScreenRect(const metadata::FaceRegion& region,
                                        int imageWidth,
                                        int imageHeight,
                                        RectD viewport,
                                        double scale,
                                        PointD panOffset);

class ImageCanvas final : public ::ui::LeafWidget {
public:
  void setDocument(const image::ImageDocument* document);
  void setStatusMessage(std::string message);
  void setFacesVisible(bool visible) { _facesVisible = visible; }
  bool facesVisible() const { return _facesVisible; }
  void zoomIn();
  void zoomOut();
  void fitToWindow();

  Size layout(const BoxConstraints& boxConstraints) override;
  void render(BLContext& context, Position offset) override;
  ::ui::Event& eventHandler(::ui::Event& event) override;

private:
  RectD viewport(Position offset) const;
  double effectiveScale() const;
  void invalidateRenderCache();
  BLImage& fittedImageCache(RectD imageRect);

  const image::ImageDocument* _document = nullptr;
  std::string _statusMessage = "Open an image file or folder.";
  bool _facesVisible = true;
  double _zoom = 1.0;
  PointD _panOffset;
  bool _panning = false;
  Position _lastPointer;
  BLImage _fitCache;
  const image::ImageDocument* _fitCacheDocument = nullptr;
  int _fitCacheWidth = 0;
  int _fitCacheHeight = 0;
};

}  // namespace image_viewer::ui
