#pragma once

#include "metadata/FaceRegion.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace image_viewer::metadata {

struct MwgReadResult {
  std::vector<FaceRegion> regions;
  bool metadataAvailable = false;
  std::string warning;
};

class MwgXmpReader {
public:
  virtual ~MwgXmpReader() = default;
  virtual MwgReadResult read(const std::filesystem::path& imagePath) = 0;
};

std::vector<FaceRegion> parseMwgRegionsFromXmp(const std::string& xmp);
std::unique_ptr<MwgXmpReader> createExifToolMwgXmpReader();

}  // namespace image_viewer::metadata
