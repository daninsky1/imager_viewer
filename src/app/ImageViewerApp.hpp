#pragma once

#include "image/ImageLoader.hpp"
#include "ui/ImageCanvas.hpp"
#include "ui/Sidebar.hpp"
#include "ui/Toolbar.hpp"

#include <window.h>

#include <filesystem>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace image_viewer::app {

class ImageViewerApp final : public ::ui::Window {
public:
  ImageViewerApp();
  ~ImageViewerApp() override;

  void openPath(const std::filesystem::path& path);
  void openFile(const std::filesystem::path& path);
  void openDirectory(const std::filesystem::path& path);
  void nextImage();
  void previousImage();
  void zoomIn();
  void zoomOut();
  void fitToWindow();
  void toggleFaces();
  void processPendingWork();

  ::ui::Event& eventHandler(::ui::Event& event) override;

private:
  class Chrome;

  void showOpenFileDialog();
  void showOpenFolderDialog();
  void requestLoadCurrentImage();
  void startLoadCurrentImage();
  void completeLoadIfReady();
  void requestNavigation(int delta);
  void setStatus(std::string message);
  void handleToolbar(ui::Toolbar::Action action);

  image::ImageLoader _loader;
  std::vector<std::filesystem::path> _files;
  size_t _currentIndex = 0;
  int _pendingNavigationDelta = 0;
  bool _loading = false;
  size_t _loadingIndex = 0;
  size_t _consecutiveLoadFailures = 0;
  std::future<std::optional<image::ImageDocument>> _loadFuture;
  std::string _loadError;
  std::optional<image::ImageDocument> _document;
  std::string _status;

  ui::Toolbar _toolbar;
  ui::ImageCanvas _canvas;
  ui::Sidebar _sidebar;
  std::unique_ptr<Chrome> _chrome;
};

}  // namespace image_viewer::app
