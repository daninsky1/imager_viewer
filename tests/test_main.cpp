#include "metadata/MwgXmpReader.hpp"
#include "image/ImageLoader.hpp"
#include "ui/ImageCanvas.hpp"

#include <blend2d.h>

#include <cassert>
#include <cstdint>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>

using image_viewer::metadata::FaceRegion;
using image_viewer::metadata::parseMwgRegionsFromXmp;
using image_viewer::ui::PointD;
using image_viewer::ui::RectD;
using image_viewer::ui::displayedImageRect;
using image_viewer::ui::fitScaleForImage;
using image_viewer::ui::imageNormalizedRegionToScreenRect;

namespace {

void near(double actual, double expected) {
  assert(std::fabs(actual - expected) < 0.0001);
}

void testFitScale() {
  near(fitScaleForImage(400, 200, {0, 0, 1000, 500}), 2.5);
  near(fitScaleForImage(400, 200, {0, 0, 500, 500}), 1.25);
}

void testCenteredImageOffset() {
  const auto rect = displayedImageRect(400, 200, {0, 0, 1000, 800}, 2.0, {});
  near(rect.x, 100.0);
  near(rect.y, 200.0);
  near(rect.width, 800.0);
  near(rect.height, 400.0);
}

void testZoomedImage() {
  FaceRegion face{"Ada", "Face", 0.25, 0.25, 0.5, 0.5};
  const auto rect = imageNormalizedRegionToScreenRect(face, 400, 200, {0, 0, 1000, 800}, 2.0, {});
  near(rect.x, 300.0);
  near(rect.y, 300.0);
  near(rect.width, 400.0);
  near(rect.height, 200.0);
}

void testPannedImage() {
  FaceRegion face{"Ada", "Face", 0.25, 0.25, 0.5, 0.5};
  const auto rect = imageNormalizedRegionToScreenRect(face, 400, 200, {0, 0, 1000, 800}, 2.0, {30.0, -20.0});
  near(rect.x, 330.0);
  near(rect.y, 280.0);
}

void testMwgParsing() {
  const std::string xmp = R"xml(
<x:xmpmeta xmlns:x="adobe:ns:meta/">
<rdf:RDF xmlns:rdf="http://www.w3.org/1999/02/22-rdf-syntax-ns#"
 xmlns:mwg-rs="http://www.metadataworkinggroup.com/schemas/regions/"
 xmlns:stArea="http://ns.adobe.com/xmp/sType/Area#">
<rdf:Description rdf:about="">
<mwg-rs:Regions rdf:parseType="Resource">
<mwg-rs:RegionList><rdf:Bag>
<rdf:li rdf:parseType="Resource"><mwg-rs:Type>Face</mwg-rs:Type><mwg-rs:Name>Ada &amp; Bob</mwg-rs:Name><mwg-rs:Area stArea:x="0.5" stArea:y="0.4" stArea:w="0.2" stArea:h="0.3" stArea:unit="normalized"/></rdf:li>
<rdf:li rdf:parseType="Resource"><mwg-rs:Type>Pet</mwg-rs:Type><mwg-rs:Name>Ignored</mwg-rs:Name><mwg-rs:Area stArea:x="0.5" stArea:y="0.5" stArea:w="0.2" stArea:h="0.2" stArea:unit="normalized"/></rdf:li>
</rdf:Bag></mwg-rs:RegionList>
</mwg-rs:Regions>
</rdf:Description>
</rdf:RDF>
</x:xmpmeta>
)xml";
  const auto regions = parseMwgRegionsFromXmp(xmp);
  assert(regions.size() == 1);
  assert(regions[0].name == "Ada & Bob");
  near(regions[0].normalizedX, 0.4);
  near(regions[0].normalizedY, 0.25);
  near(regions[0].normalizedWidth, 0.2);
  near(regions[0].normalizedHeight, 0.3);
}

void testImageLoaderDecodesPng() {
  const auto path = std::filesystem::temp_directory_path() / "image-viewer-loader-smoke.png";
  BLImage image(4, 3, BL_FORMAT_PRGB32);
  BLContext context(image);
  context.fillAll(BLRgba32{255, 0, 0, 255});
  context.end();
  assert(image.writeToFile(path.string().c_str()) == BL_SUCCESS);

  image_viewer::image::ImageLoader loader(nullptr);
  std::string error;
  const auto loaded = loader.load(path, error);
  assert(loaded.has_value());
  assert(loaded->width == 4);
  assert(loaded->height == 3);
  std::filesystem::remove(path);
}

uint32_t readPixel(const BLImage& image, int x, int y) {
  BLImageData data{};
  image.getData(&data);
  const auto* row = static_cast<const uint8_t*>(data.pixelData) + static_cast<ptrdiff_t>(y) * data.stride;
  return reinterpret_cast<const uint32_t*>(row)[x];
}

void writePixel(BLImage& image, int x, int y, uint32_t value) {
  BLImageData data{};
  image.getData(&data);
  auto* row = static_cast<uint8_t*>(data.pixelData) + static_cast<ptrdiff_t>(y) * data.stride;
  reinterpret_cast<uint32_t*>(row)[x] = value;
}

void testExifOrientationRotate90Clockwise() {
  BLImage image(2, 3, BL_FORMAT_PRGB32);
  writePixel(image, 0, 0, 1);
  writePixel(image, 1, 0, 2);
  writePixel(image, 0, 1, 3);
  writePixel(image, 1, 1, 4);
  writePixel(image, 0, 2, 5);
  writePixel(image, 1, 2, 6);

  const auto oriented = image_viewer::image::applyExifOrientation(
      image, image_viewer::image::ExifOrientation::Rotate90Clockwise);
  BLImageData data{};
  oriented.getData(&data);
  assert(data.size.w == 3);
  assert(data.size.h == 2);
  assert(readPixel(oriented, 0, 0) == 5);
  assert(readPixel(oriented, 1, 0) == 3);
  assert(readPixel(oriented, 2, 0) == 1);
  assert(readPixel(oriented, 0, 1) == 6);
  assert(readPixel(oriented, 1, 1) == 4);
  assert(readPixel(oriented, 2, 1) == 2);
}

void testJpegExifOrientationParser() {
  const auto path = std::filesystem::temp_directory_path() / "image-viewer-orientation-exif.jpg";
  const unsigned char bytes[] = {
      0xFF, 0xD8,
      0xFF, 0xE1,
      0x00, 0x22,
      'E', 'x', 'i', 'f', 0x00, 0x00,
      'M', 'M',
      0x00, 0x2A,
      0x00, 0x00, 0x00, 0x08,
      0x00, 0x01,
      0x01, 0x12,
      0x00, 0x03,
      0x00, 0x00, 0x00, 0x01,
      0x00, 0x06, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x00,
      0xFF, 0xD9,
  };
  {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(bytes), sizeof(bytes));
  }
  assert(image_viewer::image::readExifOrientationTag(path) == 6);
  std::filesystem::remove(path);
}

}  // namespace

int main() {
  testFitScale();
  testCenteredImageOffset();
  testZoomedImage();
  testPannedImage();
  testMwgParsing();
  testImageLoaderDecodesPng();
  testExifOrientationRotate90Clockwise();
  testJpegExifOrientationParser();
  std::cout << "image_viewer tests passed\n";
}
