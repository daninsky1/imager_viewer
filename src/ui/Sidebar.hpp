#pragma once

#include "image/ImageDocument.hpp"

#include <widget.h>

namespace image_viewer::ui {

class Sidebar final : public ::ui::LeafWidget {
public:
  void setDocument(const image::ImageDocument* document) { _document = document; }
  Size layout(const BoxConstraints& boxConstraints) override {
    _size = {boxConstraints.maxWidth, boxConstraints.maxHeight};
    return normalize(boxConstraints);
  }
  void render(BLContext& context, Position offset) override;

private:
  const image::ImageDocument* _document = nullptr;
};

}  // namespace image_viewer::ui
