#pragma once

#include "image/ImageDocument.hpp"
#include "metadata/MwgXmpReader.hpp"

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace image_viewer::image {

enum class ExifOrientation {
  Normal = 1,
  MirrorHorizontal = 2,
  Rotate180 = 3,
  MirrorVertical = 4,
  Transpose = 5,
  Rotate90Clockwise = 6,
  Transverse = 7,
  Rotate270Clockwise = 8,
};

BLImage applyExifOrientation(const BLImage& source, ExifOrientation orientation);
int readExifOrientationTag(const std::filesystem::path& path);

class ImageLoader {
public:
  explicit ImageLoader(std::unique_ptr<metadata::MwgXmpReader> metadataReader);

  std::optional<ImageDocument> load(const std::filesystem::path& path, std::string& error);
  static bool isSupportedImagePath(const std::filesystem::path& path);
  static std::vector<std::filesystem::path> collectImages(const std::filesystem::path& directory);

private:
  std::unique_ptr<metadata::MwgXmpReader> _metadataReader;
  std::mutex _cacheMutex;
  std::mutex _metadataMutex;
  std::unordered_map<std::string, ImageDocument> _cache;
  std::vector<std::string> _cacheOrder;
};

}  // namespace image_viewer::image
