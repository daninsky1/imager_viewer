#pragma once

#include <string>

namespace image_viewer::metadata {

struct FaceRegion {
  std::string name;
  std::string type = "Face";
  double normalizedX = 0.0;
  double normalizedY = 0.0;
  double normalizedWidth = 0.0;
  double normalizedHeight = 0.0;
};

}  // namespace image_viewer::metadata
