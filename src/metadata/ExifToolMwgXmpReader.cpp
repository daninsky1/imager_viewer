#include "metadata/MwgXmpReader.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cctype>
#include <charconv>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace image_viewer::metadata {

namespace {

std::string readFile(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return {};
  std::ostringstream os;
  os << in.rdbuf();
  return os.str();
}

std::string xmlUnescape(std::string value) {
  const std::array<std::pair<std::string_view, std::string_view>, 5> entities{{
      {"&quot;", "\""},
      {"&apos;", "'"},
      {"&lt;", "<"},
      {"&gt;", ">"},
      {"&amp;", "&"},
  }};
  for (const auto& [from, to] : entities) {
    size_t pos = 0;
    while ((pos = value.find(from, pos)) != std::string::npos) {
      value.replace(pos, from.size(), to);
      pos += to.size();
    }
  }
  return value;
}

std::string tagValue(const std::string& xml, const std::string& tagName) {
  const std::regex tag("<" + tagName + R"((?:\s[^>]*)?>([\s\S]*?)</)" + tagName + ">",
                       std::regex::icase);
  std::smatch match;
  if (!std::regex_search(xml, match, tag)) return {};
  return xmlUnescape(match[1].str());
}

std::optional<double> doubleAttr(const std::string& xml, const std::string& attrName) {
  const std::regex attr(attrName + R"(\s*=\s*["']([^"']+)["'])", std::regex::icase);
  std::smatch match;
  if (!std::regex_search(xml, match, attr)) return std::nullopt;
  const std::string value = match[1].str();
  double parsed = 0.0;
  const char* begin = value.data();
  const char* end = value.data() + value.size();
  const auto result = std::from_chars(begin, end, parsed);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return parsed;
}

bool validNormalizedRegion(const FaceRegion& region) {
  return region.normalizedWidth > 0.0 && region.normalizedHeight > 0.0 &&
         region.normalizedWidth <= 1.0 && region.normalizedHeight <= 1.0 &&
         region.normalizedX >= -1e-9 && region.normalizedY >= -1e-9 &&
         region.normalizedX + region.normalizedWidth <= 1.0 + 1e-9 &&
         region.normalizedY + region.normalizedHeight <= 1.0 + 1e-9;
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
  std::array<char, 4096> buffer{};
  for (;;) {
    const ssize_t readCount = read(pipeFd[0], buffer.data(), buffer.size());
    if (readCount > 0) {
      output.append(buffer.data(), static_cast<size_t>(readCount));
      continue;
    }
    if (readCount == 0) break;
    if (errno == EINTR) continue;
    break;
  }
  close(pipeFd[0]);

  int status = 0;
  if (waitpid(pid, &status, 0) < 0) throw std::runtime_error("waitpid failed");
  exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : 128;
  return output;
}

std::string readEmbeddedXmpWithExifTool(const std::filesystem::path& imagePath, std::string& warning) {
  int code = 0;
  const std::string output =
      runProcessCapture({"exiftool", "-b", "-XMP", imagePath.string()}, code);
  if (code == 127) {
    warning = "Metadata unavailable: exiftool was not found.";
    return {};
  }
  if (code != 0) {
    warning = "Metadata unavailable: exiftool could not read XMP metadata.";
    return {};
  }
  return output;
}

}  // namespace

std::vector<FaceRegion> parseMwgRegionsFromXmp(const std::string& xmp) {
  std::vector<FaceRegion> regions;
  const std::regex itemRegex(R"(<rdf:li\b[^>]*>([\s\S]*?)</rdf:li>)",
                             std::regex::icase);
  const std::regex areaRegex(R"(<mwg-rs:Area\b([^>]*)/?>)",
                             std::regex::icase);

  for (auto it = std::sregex_iterator(xmp.begin(), xmp.end(), itemRegex);
       it != std::sregex_iterator();
       ++it) {
    const std::string item = (*it)[1].str();
    const std::string type = tagValue(item, "mwg-rs:Type");
    if (!type.empty() && type != "Face" && type != "face") continue;

    std::smatch areaMatch;
    if (!std::regex_search(item, areaMatch, areaRegex)) continue;
    const std::string attrs = areaMatch[1].str();

    const auto centerX = doubleAttr(attrs, "stArea:x");
    const auto centerY = doubleAttr(attrs, "stArea:y");
    const auto width = doubleAttr(attrs, "stArea:w");
    const auto height = doubleAttr(attrs, "stArea:h");
    if (!centerX || !centerY || !width || !height) continue;

    FaceRegion region;
    region.type = type.empty() ? "Face" : type;
    region.name = tagValue(item, "mwg-rs:Name");
    // MWG XMP stores stArea:x/y as the normalized center of the face area.
    // The overlay code uses top-left normalized rectangles, so convert here.
    region.normalizedWidth = *width;
    region.normalizedHeight = *height;
    region.normalizedX = *centerX - *width / 2.0;
    region.normalizedY = *centerY - *height / 2.0;

    if (validNormalizedRegion(region)) regions.push_back(std::move(region));
  }

  return regions;
}

class ExifToolMwgXmpReader final : public MwgXmpReader {
public:
  MwgReadResult read(const std::filesystem::path& imagePath) override {
    MwgReadResult result;
    std::filesystem::path sidecar = imagePath;
    sidecar.replace_extension(".xmp");

    std::string xmp;
    if (std::filesystem::exists(sidecar)) {
      xmp = readFile(sidecar);
      result.metadataAvailable = !xmp.empty();
    } else if (_exifToolUnavailable) {
      result.warning = "Metadata unavailable: exiftool was not found.";
    } else {
      xmp = readEmbeddedXmpWithExifTool(imagePath, result.warning);
      if (result.warning == "Metadata unavailable: exiftool was not found.") {
        _exifToolUnavailable = true;
      }
      result.metadataAvailable = !xmp.empty();
    }

    if (!xmp.empty()) {
      result.regions = parseMwgRegionsFromXmp(xmp);
    }
    return result;
  }

private:
  bool _exifToolUnavailable = false;
};

std::unique_ptr<MwgXmpReader> createExifToolMwgXmpReader() {
  return std::make_unique<ExifToolMwgXmpReader>();
}

}  // namespace image_viewer::metadata
