#pragma once

#include <blend2d.h>

#include <string>

namespace image_viewer::ui {

inline bool loadUiFont(BLFontFace& fontFace) {
#ifdef IMAGE_VIEWER_RESOURCE_DIR
  const std::string absolutePath =
      std::string(IMAGE_VIEWER_RESOURCE_DIR) + "/fonts/roboto/static/Roboto-Regular.ttf";
  if (fontFace.createFromFile(absolutePath.c_str()) == BL_SUCCESS) return true;
#endif
  return fontFace.createFromFile("resources/fonts/roboto/static/Roboto-Regular.ttf") == BL_SUCCESS;
}

}  // namespace image_viewer::ui
