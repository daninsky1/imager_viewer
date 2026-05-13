#include "ui/Sidebar.hpp"

#include "ui/Fonts.hpp"

#include <filesystem>
#include <sstream>

namespace image_viewer::ui {

namespace {

void drawLine(BLContext& context, const std::string& text, double x, double y, double size, BLRgba32 color) {
  BLFontFace fontFace;
  if (!loadUiFont(fontFace)) return;
  BLFont font;
  font.createFromFace(fontFace, static_cast<float>(size));
  context.fillUtf8Text(BLPoint{x, y}, font, text.data(), text.size(), color);
}

}  // namespace

void Sidebar::render(BLContext& context, Position offset) {
  context.save();
  context.clipToRect(BLRectI{offset.x, offset.y, _size.width, _size.height});
  context.fillRect(BLRectI{offset.x, offset.y, _size.width, _size.height}, BLRgba32{34, 37, 43, 255});
  context.strokeLine(BLLine{static_cast<double>(offset.x), static_cast<double>(offset.y),
                            static_cast<double>(offset.x), static_cast<double>(offset.y + _size.height)},
                     BLRgba32{58, 63, 72, 255});

  double y = offset.y + 28.0;
  const double x = offset.x + 18.0;
  drawLine(context, "Image", x, y, 16.0, BLRgba32{245, 247, 250, 255});
  y += 28.0;

  if (_document == nullptr) {
    drawLine(context, "No image loaded", x, y, 14.0, BLRgba32{190, 196, 207, 255});
    context.restore();
    return;
  }

  drawLine(context, _document->path.filename().string(), x, y, 14.0, BLRgba32{230, 235, 242, 255});
  y += 24.0;
  drawLine(context, std::to_string(_document->width) + " x " + std::to_string(_document->height), x, y, 13.0, BLRgba32{190, 196, 207, 255});
  y += 34.0;

  drawLine(context, "Faces: " + std::to_string(_document->faceRegions.size()), x, y, 15.0, BLRgba32{245, 247, 250, 255});
  y += 24.0;
  if (_document->faceRegions.empty()) {
    drawLine(context, _document->statusMessage.empty() ? "No face regions found" : _document->statusMessage, x, y, 13.0, BLRgba32{190, 196, 207, 255});
  } else {
    for (const auto& face : _document->faceRegions) {
      drawLine(context, face.name.empty() ? "(unnamed)" : face.name, x, y, 13.0, BLRgba32{230, 235, 242, 255});
      y += 22.0;
    }
  }

  context.restore();
}

}  // namespace image_viewer::ui
