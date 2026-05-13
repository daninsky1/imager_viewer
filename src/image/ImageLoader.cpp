#include "image/ImageLoader.hpp"

#include <Imlib2.h>
#include <libexif/exif-data.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <optional>
#include <utility>
#include <stdexcept>
#include <sys/wait.h>
#include <unistd.h>

namespace image_viewer::image {

namespace {

std::string lowerExtension(const std::filesystem::path& path) {
  std::string ext = path.extension().string();
  std::ranges::transform(ext, ext.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return ext;
}

std::optional<int> parseTiffOrientation(const std::vector<uint8_t>& bytes, size_t tiffOffset);
std::optional<std::pair<int, int>> readJpegStoredDimensions(const std::filesystem::path& path);

std::optional<int> readExifOrientationWithLibexif(const std::filesystem::path& path) {
  ExifData* data = exif_data_new_from_file(path.string().c_str());
  if (data == nullptr) return std::nullopt;

  std::optional<int> orientation;
  if (ExifEntry* entry = exif_data_get_entry(data, EXIF_TAG_ORIENTATION)) {
    const int value = exif_get_short(entry->data, exif_data_get_byte_order(data));
    if (value >= 1 && value <= 8) orientation = value;
  }

  exif_data_unref(data);
  return orientation;
}

uint8_t premultiplyChannel(uint8_t channel, uint8_t alpha) {
  return static_cast<uint8_t>((static_cast<uint16_t>(channel) * alpha + 127U) / 255U);
}

uint32_t premultiplyArgb(uint32_t argb) {
  const uint8_t alpha = static_cast<uint8_t>((argb >> 24U) & 0xFFU);
  const uint8_t red = premultiplyChannel(static_cast<uint8_t>((argb >> 16U) & 0xFFU), alpha);
  const uint8_t green = premultiplyChannel(static_cast<uint8_t>((argb >> 8U) & 0xFFU), alpha);
  const uint8_t blue = premultiplyChannel(static_cast<uint8_t>(argb & 0xFFU), alpha);
  return (static_cast<uint32_t>(alpha) << 24U) |
         (static_cast<uint32_t>(red) << 16U) |
         (static_cast<uint32_t>(green) << 8U) |
         static_cast<uint32_t>(blue);
}

void applyImlibOrientation(ExifOrientation orientation) {
  switch (orientation) {
  case ExifOrientation::MirrorHorizontal:
    imlib_image_flip_horizontal();
    break;
  case ExifOrientation::Rotate180:
    imlib_image_orientate(2);
    break;
  case ExifOrientation::MirrorVertical:
    imlib_image_flip_vertical();
    break;
  case ExifOrientation::Transpose:
    imlib_image_flip_diagonal();
    break;
  case ExifOrientation::Rotate90Clockwise:
    imlib_image_orientate(1);
    break;
  case ExifOrientation::Transverse:
    imlib_image_orientate(2);
    imlib_image_flip_diagonal();
    break;
  case ExifOrientation::Rotate270Clockwise:
    imlib_image_orientate(3);
    break;
  case ExifOrientation::Normal:
    break;
  }
}

bool orientationSwapsAxes(ExifOrientation orientation) {
  return orientation == ExifOrientation::Transpose ||
         orientation == ExifOrientation::Rotate90Clockwise ||
         orientation == ExifOrientation::Transverse ||
         orientation == ExifOrientation::Rotate270Clockwise;
}

std::pair<int, int> sourceForOrientedPixel(int dx,
                                           int dy,
                                           int sourceWidth,
                                           int sourceHeight,
                                           ExifOrientation orientation) {
  switch (orientation) {
  case ExifOrientation::MirrorHorizontal:
    return {sourceWidth - 1 - dx, dy};
  case ExifOrientation::Rotate180:
    return {sourceWidth - 1 - dx, sourceHeight - 1 - dy};
  case ExifOrientation::MirrorVertical:
    return {dx, sourceHeight - 1 - dy};
  case ExifOrientation::Transpose:
    return {dy, dx};
  case ExifOrientation::Rotate90Clockwise:
    return {dy, sourceHeight - 1 - dx};
  case ExifOrientation::Transverse:
    return {sourceWidth - 1 - dy, sourceHeight - 1 - dx};
  case ExifOrientation::Rotate270Clockwise:
    return {sourceWidth - 1 - dy, dx};
  case ExifOrientation::Normal:
    return {dx, dy};
  }
  return {dx, dy};
}

std::optional<BLImage> loadImageWithImlib2(const std::filesystem::path& path,
                                           ExifOrientation orientation,
                                           std::string& error) {
  static std::mutex imlibMutex;
  std::lock_guard lock(imlibMutex);
  static bool cacheConfigured = false;
  if (!cacheConfigured) {
    imlib_set_cache_size(128 * 1024 * 1024);
    cacheConfigured = true;
  }

  Imlib_Image image = imlib_load_image(path.string().c_str());
  if (image == nullptr) {
    error = "Could not decode image with Imlib2: " + path.string();
    return std::nullopt;
  }

  imlib_context_set_image(image);
  const int initialWidth = imlib_image_get_width();
  const int initialHeight = imlib_image_get_height();
  bool alreadyOriented = false;
  if (orientationSwapsAxes(orientation)) {
    if (auto stored = readJpegStoredDimensions(path)) {
      alreadyOriented = initialWidth == stored->second && initialHeight == stored->first;
    }
  }
  if (!alreadyOriented) {
    applyImlibOrientation(orientation);
  }

  const int width = imlib_image_get_width();
  const int height = imlib_image_get_height();
  const bool hasAlpha = imlib_image_has_alpha();
  DATA32* pixels = imlib_image_get_data_for_reading_only();
  if (width <= 0 || height <= 0 || pixels == nullptr) {
    imlib_free_image();
    error = "Imlib2 returned invalid image data: " + path.string();
    return std::nullopt;
  }

  BLImage decoded(width, height, BL_FORMAT_PRGB32);
  BLImageData data{};
  decoded.getData(&data);

  if (!hasAlpha) {
    for (int y = 0; y < height; ++y) {
      auto* dest = static_cast<uint8_t*>(data.pixelData) + static_cast<ptrdiff_t>(y) * data.stride;
      const auto* source = reinterpret_cast<const uint8_t*>(pixels + static_cast<ptrdiff_t>(y) * width);
      std::memcpy(dest, source, static_cast<size_t>(width) * sizeof(uint32_t));
    }
  } else {
    for (int y = 0; y < height; ++y) {
      auto* dest = reinterpret_cast<uint32_t*>(
          static_cast<uint8_t*>(data.pixelData) + static_cast<ptrdiff_t>(y) * data.stride);
      const DATA32* source = pixels + static_cast<ptrdiff_t>(y) * width;
      for (int x = 0; x < width; ++x) {
        dest[x] = premultiplyArgb(static_cast<uint32_t>(source[x]));
      }
    }
  }

  imlib_free_image();
  return decoded;
}

std::vector<uint8_t> readBytes(const std::filesystem::path& path, size_t limit = 1024 * 1024) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return {};
  std::vector<uint8_t> bytes;
  bytes.resize(limit);
  in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  bytes.resize(static_cast<size_t>(std::max<std::streamsize>(0, in.gcount())));
  return bytes;
}

std::optional<int> readJpegExifOrientationFromFile(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;

  unsigned char markerStart = 0;
  unsigned char marker = 0;
  in.read(reinterpret_cast<char*>(&markerStart), 1);
  in.read(reinterpret_cast<char*>(&marker), 1);
  if (!in || markerStart != 0xFF || marker != 0xD8) return std::nullopt;

  for (;;) {
    do {
      in.read(reinterpret_cast<char*>(&markerStart), 1);
      if (!in) return std::nullopt;
    } while (markerStart != 0xFF);

    do {
      in.read(reinterpret_cast<char*>(&marker), 1);
      if (!in) return std::nullopt;
    } while (marker == 0xFF);

    if (marker == 0xD9 || marker == 0xDA) return std::nullopt;
    if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) continue;

    unsigned char lengthBytes[2] = {};
    in.read(reinterpret_cast<char*>(lengthBytes), 2);
    if (!in) return std::nullopt;
    const uint16_t segmentLength =
        static_cast<uint16_t>(lengthBytes[0] << 8U) | static_cast<uint16_t>(lengthBytes[1]);
    if (segmentLength < 2) return std::nullopt;
    const size_t payloadSize = static_cast<size_t>(segmentLength - 2);

    if (marker != 0xE1) {
      in.seekg(static_cast<std::streamoff>(payloadSize), std::ios::cur);
      if (!in) return std::nullopt;
      continue;
    }

    std::vector<uint8_t> payload(payloadSize);
    in.read(reinterpret_cast<char*>(payload.data()), static_cast<std::streamsize>(payload.size()));
    if (!in) return std::nullopt;
    if (payload.size() >= 14 &&
        payload[0] == 'E' && payload[1] == 'x' && payload[2] == 'i' &&
        payload[3] == 'f' && payload[4] == 0 && payload[5] == 0) {
      if (auto orientation = parseTiffOrientation(payload, 6)) {
        return orientation;
      }
    }
  }
}

std::optional<std::pair<int, int>> readJpegStoredDimensions(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;

  unsigned char markerStart = 0;
  unsigned char marker = 0;
  in.read(reinterpret_cast<char*>(&markerStart), 1);
  in.read(reinterpret_cast<char*>(&marker), 1);
  if (!in || markerStart != 0xFF || marker != 0xD8) return std::nullopt;

  for (;;) {
    do {
      in.read(reinterpret_cast<char*>(&markerStart), 1);
      if (!in) return std::nullopt;
    } while (markerStart != 0xFF);

    do {
      in.read(reinterpret_cast<char*>(&marker), 1);
      if (!in) return std::nullopt;
    } while (marker == 0xFF);

    if (marker == 0xD9 || marker == 0xDA) return std::nullopt;
    if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) continue;

    unsigned char lengthBytes[2] = {};
    in.read(reinterpret_cast<char*>(lengthBytes), 2);
    if (!in) return std::nullopt;
    const uint16_t segmentLength =
        static_cast<uint16_t>(lengthBytes[0] << 8U) | static_cast<uint16_t>(lengthBytes[1]);
    if (segmentLength < 2) return std::nullopt;

    const bool isSof = (marker >= 0xC0 && marker <= 0xCF) &&
                       marker != 0xC4 && marker != 0xC8 && marker != 0xCC;
    if (!isSof) {
      in.seekg(static_cast<std::streamoff>(segmentLength - 2), std::ios::cur);
      if (!in) return std::nullopt;
      continue;
    }

    unsigned char header[5] = {};
    in.read(reinterpret_cast<char*>(header), sizeof(header));
    if (!in) return std::nullopt;
    const int height = static_cast<int>((header[1] << 8U) | header[2]);
    const int width = static_cast<int>((header[3] << 8U) | header[4]);
    if (width > 0 && height > 0) return std::pair{width, height};
    return std::nullopt;
  }
}

uint16_t readU16(const std::vector<uint8_t>& bytes, size_t offset, bool littleEndian) {
  if (offset + 2 > bytes.size()) return 0;
  if (littleEndian) {
    return static_cast<uint16_t>(bytes[offset]) |
           static_cast<uint16_t>(bytes[offset + 1] << 8U);
  }
  return static_cast<uint16_t>(bytes[offset] << 8U) |
         static_cast<uint16_t>(bytes[offset + 1]);
}

uint32_t readU32(const std::vector<uint8_t>& bytes, size_t offset, bool littleEndian) {
  if (offset + 4 > bytes.size()) return 0;
  if (littleEndian) {
    return static_cast<uint32_t>(bytes[offset]) |
           (static_cast<uint32_t>(bytes[offset + 1]) << 8U) |
           (static_cast<uint32_t>(bytes[offset + 2]) << 16U) |
           (static_cast<uint32_t>(bytes[offset + 3]) << 24U);
  }
  return (static_cast<uint32_t>(bytes[offset]) << 24U) |
         (static_cast<uint32_t>(bytes[offset + 1]) << 16U) |
         (static_cast<uint32_t>(bytes[offset + 2]) << 8U) |
         static_cast<uint32_t>(bytes[offset + 3]);
}

std::optional<int> parseTiffOrientation(const std::vector<uint8_t>& bytes, size_t tiffOffset) {
  if (tiffOffset + 8 > bytes.size()) return std::nullopt;
  const bool littleEndian = bytes[tiffOffset] == 'I' && bytes[tiffOffset + 1] == 'I';
  const bool bigEndian = bytes[tiffOffset] == 'M' && bytes[tiffOffset + 1] == 'M';
  if (!littleEndian && !bigEndian) return std::nullopt;
  if (readU16(bytes, tiffOffset + 2, littleEndian) != 42) return std::nullopt;

  const uint32_t ifdOffset = readU32(bytes, tiffOffset + 4, littleEndian);
  const size_t ifd = tiffOffset + ifdOffset;
  if (ifd + 2 > bytes.size()) return std::nullopt;

  const uint16_t entryCount = readU16(bytes, ifd, littleEndian);
  for (uint16_t i = 0; i < entryCount; ++i) {
    const size_t entry = ifd + 2 + static_cast<size_t>(i) * 12;
    if (entry + 12 > bytes.size()) return std::nullopt;
    const uint16_t tag = readU16(bytes, entry, littleEndian);
    if (tag != 0x0112) continue;

    const uint16_t type = readU16(bytes, entry + 2, littleEndian);
    const uint32_t count = readU32(bytes, entry + 4, littleEndian);
    if (type != 3 || count < 1) return std::nullopt;

    const int orientation = readU16(bytes, entry + 8, littleEndian);
    if (orientation >= 1 && orientation <= 8) return orientation;
    return std::nullopt;
  }

  return std::nullopt;
}

std::optional<int> parseJpegExifOrientation(const std::vector<uint8_t>& bytes) {
  if (bytes.size() < 4 || bytes[0] != 0xFF || bytes[1] != 0xD8) return std::nullopt;

  size_t offset = 2;
  while (offset + 4 <= bytes.size()) {
    while (offset < bytes.size() && bytes[offset] == 0xFF) ++offset;
    if (offset >= bytes.size()) return std::nullopt;

    const uint8_t marker = bytes[offset++];
    if (marker == 0xD9 || marker == 0xDA) return std::nullopt;
    if (offset + 2 > bytes.size()) return std::nullopt;

    const uint16_t segmentLength =
        static_cast<uint16_t>(bytes[offset] << 8U) | static_cast<uint16_t>(bytes[offset + 1]);
    if (segmentLength < 2) return std::nullopt;
    const size_t payloadOffset = offset + 2;
    const size_t payloadSize = segmentLength - 2;
    if (payloadOffset + payloadSize > bytes.size()) return std::nullopt;

    if (marker == 0xE1 && payloadSize >= 14 &&
        bytes[payloadOffset] == 'E' && bytes[payloadOffset + 1] == 'x' &&
        bytes[payloadOffset + 2] == 'i' && bytes[payloadOffset + 3] == 'f' &&
        bytes[payloadOffset + 4] == 0 && bytes[payloadOffset + 5] == 0) {
      if (auto orientation = parseTiffOrientation(bytes, payloadOffset + 6)) {
        return orientation;
      }
    }

    offset = payloadOffset + payloadSize;
  }

  return std::nullopt;
}

std::string runProcessCapture(const std::vector<std::string>& args, int& exitCode) {
  if (args.empty()) throw std::runtime_error("empty subprocess command");

  int pipeFd[2] = {-1, -1};
  if (pipe(pipeFd) != 0) throw std::runtime_error("pipe failed");

  std::vector<char*> argv;
  argv.reserve(args.size() + 1);
  for (const auto& arg : args) argv.push_back(const_cast<char*>(arg.c_str()));
  argv.push_back(nullptr);

  const pid_t pid = fork();
  if (pid < 0) {
    close(pipeFd[0]);
    close(pipeFd[1]);
    throw std::runtime_error("fork failed");
  }

  if (pid == 0) {
    close(pipeFd[0]);
    dup2(pipeFd[1], STDOUT_FILENO);
    close(pipeFd[1]);
    execvp(argv[0], argv.data());
    _exit(127);
  }

  close(pipeFd[1]);
  std::string output;
  std::array<char, 256> buffer{};
  for (;;) {
    const ssize_t readCount = read(pipeFd[0], buffer.data(), buffer.size());
    if (readCount > 0) {
      output.append(buffer.data(), static_cast<size_t>(readCount));
      continue;
    }
    if (readCount == 0) break;
    break;
  }
  close(pipeFd[0]);

  int status = 0;
  if (waitpid(pid, &status, 0) < 0) throw std::runtime_error("waitpid failed");
  exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : 128;
  return output;
}

int readExifOrientationWithExifTool(const std::filesystem::path& path) {
  int exitCode = 0;
  std::string output;
  try {
    output = runProcessCapture({"exiftool", "-n", "-EXIF:Orientation", "-s3", path.string()}, exitCode);
  } catch (const std::exception&) {
    return 1;
  }
  if (exitCode != 0) return 1;

  output.erase(std::remove_if(output.begin(), output.end(), [](unsigned char c) {
                 return std::isspace(c);
               }),
               output.end());
  int orientation = 1;
  const auto result = std::from_chars(output.data(), output.data() + output.size(), orientation);
  if (result.ec != std::errc{} || orientation < 1 || orientation > 8) return 1;
  return orientation;
}

BLImage convertToPrgb32(const BLImage& source) {
  BLImageData sourceData{};
  source.getData(&sourceData);
  if (sourceData.format == BL_FORMAT_PRGB32) return source;

  BLImage converted(sourceData.size.w, sourceData.size.h, BL_FORMAT_PRGB32);
  BLContext context(converted);
  context.blitImage(BLPointI{0, 0}, source);
  context.end();
  return converted;
}

uint32_t pixelAt(const BLImageData& data, int x, int y) {
  const auto* row = static_cast<const uint8_t*>(data.pixelData) + static_cast<ptrdiff_t>(y) * data.stride;
  return reinterpret_cast<const uint32_t*>(row)[x];
}

void setPixel(BLImageData& data, int x, int y, uint32_t value) {
  auto* row = static_cast<uint8_t*>(data.pixelData) + static_cast<ptrdiff_t>(y) * data.stride;
  reinterpret_cast<uint32_t*>(row)[x] = value;
}

}  // namespace

ImageLoader::ImageLoader(std::unique_ptr<metadata::MwgXmpReader> metadataReader)
    : _metadataReader(std::move(metadataReader)) {}

int readExifOrientationTag(const std::filesystem::path& path) {
  if (auto orientation = readExifOrientationWithLibexif(path)) {
    return *orientation;
  }
  if (auto orientation = readJpegExifOrientationFromFile(path)) {
    return *orientation;
  }
  const auto bytes = readBytes(path);
  if (auto orientation = parseTiffOrientation(bytes, 0)) {
    return *orientation;
  }
  return readExifOrientationWithExifTool(path);
}

BLImage applyExifOrientation(const BLImage& source, ExifOrientation orientation) {
  const BLImage normalized = convertToPrgb32(source);

  BLImageData sourceData{};
  normalized.getData(&sourceData);
  const int sourceWidth = sourceData.size.w;
  const int sourceHeight = sourceData.size.h;
  if (sourceWidth <= 0 || sourceHeight <= 0 || orientation == ExifOrientation::Normal) {
    return normalized;
  }

  const bool swapsAxes = orientationSwapsAxes(orientation);
  const int destWidth = swapsAxes ? sourceHeight : sourceWidth;
  const int destHeight = swapsAxes ? sourceWidth : sourceHeight;
  BLImage oriented(destWidth, destHeight, BL_FORMAT_PRGB32);
  BLImageData destData{};
  oriented.getData(&destData);

  for (int dy = 0; dy < destHeight; ++dy) {
    for (int dx = 0; dx < destWidth; ++dx) {
      const auto [sx, sy] = sourceForOrientedPixel(dx, dy, sourceWidth, sourceHeight, orientation);
      setPixel(destData, dx, dy, pixelAt(sourceData, sx, sy));
    }
  }

  return oriented;
}

bool ImageLoader::isSupportedImagePath(const std::filesystem::path& path) {
  const std::string ext = lowerExtension(path);
  return ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".webp" ||
         ext == ".tif" || ext == ".tiff";
}

std::vector<std::filesystem::path> ImageLoader::collectImages(const std::filesystem::path& directory) {
  std::vector<std::filesystem::path> files;
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator(directory, ec)) {
    if (ec) break;
    if (entry.is_regular_file(ec) && isSupportedImagePath(entry.path())) {
      files.push_back(entry.path());
    }
  }
  std::ranges::sort(files, [](const auto& a, const auto& b) {
    return a.filename().string() < b.filename().string();
  });
  return files;
}

std::optional<ImageDocument> ImageLoader::load(const std::filesystem::path& path, std::string& error) {
  const std::filesystem::path normalized = std::filesystem::absolute(path).lexically_normal();
  const std::string key = normalized.string();
  {
    std::lock_guard lock(_cacheMutex);
    if (auto found = _cache.find(key); found != _cache.end()) {
      return found->second;
    }
  }

  ImageDocument document;
  document.path = normalized;
  document.exifOrientation = readExifOrientationTag(normalized);
  auto decoded = loadImageWithImlib2(
      normalized, static_cast<ExifOrientation>(document.exifOrientation), error);
  if (!decoded) {
    return std::nullopt;
  }

  document.pixels = *decoded;

  BLImageData data{};
  document.pixels.getData(&data);
  document.width = data.size.w;
  document.height = data.size.h;

  if (_metadataReader) {
    try {
      std::lock_guard lock(_metadataMutex);
      const auto metadata = _metadataReader->read(normalized);
      document.faceRegions = metadata.regions;
      document.metadataAvailable = metadata.metadataAvailable;
      document.statusMessage = metadata.warning;
      if (document.statusMessage.empty() && document.faceRegions.empty()) {
        document.statusMessage = "No face regions found";
      }
    } catch (const std::exception& ex) {
      document.statusMessage = std::string("Metadata unavailable: ") + ex.what();
    }
  }

  {
    std::lock_guard lock(_cacheMutex);
    _cache.emplace(key, document);
    _cacheOrder.push_back(key);
    while (_cacheOrder.size() > 8) {
      _cache.erase(_cacheOrder.front());
      _cacheOrder.erase(_cacheOrder.begin());
    }
  }

  return document;
}

}  // namespace image_viewer::image
