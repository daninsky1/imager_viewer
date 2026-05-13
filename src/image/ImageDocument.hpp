#pragma once

#include "metadata/FaceRegion.hpp"

#include <blend2d.h>

#include <filesystem>
#include <string>
#include <vector>

namespace image_viewer::image {

struct ImageDocument {
  std::filesystem::path path;
  int width = 0;
  int height = 0;
  int exifOrientation = 1;
  BLImage pixels;
  std::vector<metadata::FaceRegion> faceRegions;
  bool metadataAvailable = false;
  std::string statusMessage;
};

}  // namespace image_viewer::image
