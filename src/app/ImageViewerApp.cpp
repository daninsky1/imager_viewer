#include "app/ImageViewerApp.hpp"

#include "metadata/MwgXmpReader.hpp"

#include <SDL3/SDL_dialog.h>
#include <SDL3/SDL_keycode.h>

#include <chrono>
#include <iostream>
#include <utility>

namespace image_viewer::app {

namespace {

void SDLCALL openFileCallback(void* userdata, const char* const* filelist, int filter) {
  (void)filter;
  auto* app = static_cast<ImageViewerApp*>(userdata);
  if (app == nullptr || filelist == nullptr || filelist[0] == nullptr) return;
  app->openFile(filelist[0]);
}

void SDLCALL openFolderCallback(void* userdata, const char* const* filelist, int filter) {
  (void)filter;
  auto* app = static_cast<ImageViewerApp*>(userdata);
  if (app == nullptr || filelist == nullptr || filelist[0] == nullptr) return;
  app->openDirectory(filelist[0]);
}

}  // namespace

class ImageViewerApp::Chrome final : public ::ui::Widget {
public:
  Chrome(ui::Toolbar& toolbar, ui::ImageCanvas& canvas, ui::Sidebar& sidebar)
      : _toolbar(toolbar), _canvas(canvas), _sidebar(sidebar) {
    _toolbar.setParent(this);
    _canvas.setParent(this);
    _sidebar.setParent(this);
  }

  Size layout(const BoxConstraints& boxConstraints) override {
    _size = {boxConstraints.maxWidth, boxConstraints.maxHeight};
    constexpr int toolbarHeight = 48;
    constexpr int sidebarWidth = 300;
    _toolbarRect = {0, 0, _size.width, toolbarHeight};
    _sidebarRect = {std::max(0, _size.width - sidebarWidth), toolbarHeight, sidebarWidth, std::max(0, _size.height - toolbarHeight)};
    _canvasRect = {0, toolbarHeight, std::max(0, _size.width - sidebarWidth), std::max(0, _size.height - toolbarHeight)};

    _toolbar.layout(BoxConstraints::tight({_toolbarRect.width, _toolbarRect.height}));
    _canvas.layout(BoxConstraints::tight({_canvasRect.width, _canvasRect.height}));
    _sidebar.layout(BoxConstraints::tight({_sidebarRect.width, _sidebarRect.height}));
    return normalize(boxConstraints);
  }

  void render(BLContext& context, Position offset) override {
    _toolbar.render(context, offset.add({_toolbarRect.x, _toolbarRect.y}));
    _canvas.render(context, offset.add({_canvasRect.x, _canvasRect.y}));
    _sidebar.render(context, offset.add({_sidebarRect.x, _sidebarRect.y}));
  }

  ::ui::Event& eventHandler(::ui::Event& event) override {
    dispatch(event, _toolbar, _toolbarRect);
    if (!event.handled) dispatch(event, _sidebar, _sidebarRect);
    if (!event.handled) dispatch(event, _canvas, _canvasRect);
    return event;
  }

private:
  static void dispatch(::ui::Event& event, ::ui::Widget& widget, const Box& rect) {
    if (!event.hasPosition) {
      widget.eventHandler(event);
      return;
    }
    const bool inside = event.position.x >= rect.x && event.position.y >= rect.y &&
                        event.position.x < rect.x + rect.width &&
                        event.position.y < rect.y + rect.height;
    if (!inside && event.sdlEvent.type != SDL_EVENT_MOUSE_BUTTON_UP) return;
    const Position saved = event.position;
    event.position = {event.position.x - rect.x, event.position.y - rect.y};
    widget.eventHandler(event);
    event.position = saved;
  }

  ui::Toolbar& _toolbar;
  ui::ImageCanvas& _canvas;
  ui::Sidebar& _sidebar;
  Box _toolbarRect;
  Box _canvasRect;
  Box _sidebarRect;
};

ImageViewerApp::ImageViewerApp()
    : ::ui::Window("Inkbreaker Image Viewer", 1200, 800, SDL_WINDOW_RESIZABLE),
      _loader(metadata::createExifToolMwgXmpReader()) {
  setMinimumSize(820, 520);
  _toolbar.setCallback([this](ui::Toolbar::Action action) { handleToolbar(action); });
  _chrome = std::make_unique<Chrome>(_toolbar, _canvas, _sidebar);
  setChild(*_chrome);
}

ImageViewerApp::~ImageViewerApp() {
  if (_loading && _loadFuture.valid()) _loadFuture.wait();
}

void ImageViewerApp::openPath(const std::filesystem::path& path) {
  std::error_code ec;
  if (std::filesystem::is_directory(path, ec)) {
    openDirectory(path);
  } else {
    openFile(path);
  }
}

void ImageViewerApp::openFile(const std::filesystem::path& path) {
  if (_loading && _loadFuture.valid()) _loadFuture.wait();
  _loading = false;
  _pendingNavigationDelta = 0;
  _consecutiveLoadFailures = 0;
  _files = {path};
  _currentIndex = 0;
  requestLoadCurrentImage();
}

void ImageViewerApp::openDirectory(const std::filesystem::path& path) {
  if (_loading && _loadFuture.valid()) _loadFuture.wait();
  _loading = false;
  _pendingNavigationDelta = 0;
  _consecutiveLoadFailures = 0;
  _files = image::ImageLoader::collectImages(path);
  _currentIndex = 0;
  if (_files.empty()) {
    setStatus("No supported image files found in: " + path.string());
    _document.reset();
    _canvas.setDocument(nullptr);
    _canvas.setStatusMessage(_status);
    _sidebar.setDocument(nullptr);
    return;
  }
  requestLoadCurrentImage();
}

void ImageViewerApp::requestLoadCurrentImage() {
  if (_files.empty()) return;
  if (_loading) return;
  startLoadCurrentImage();
}

void ImageViewerApp::startLoadCurrentImage() {
  if (_files.empty() || _currentIndex >= _files.size()) return;

  _loading = true;
  _loadingIndex = _currentIndex;
  _loadError.clear();
  _canvas.setStatusMessage("Loading " + _files[_currentIndex].filename().string() + "...");

  _loadFuture = std::async(std::launch::async, [this, path = _files[_currentIndex]]() {
    return _loader.load(path, _loadError);
  });
}

void ImageViewerApp::completeLoadIfReady() {
  if (!_loading) return;
  if (_loadFuture.wait_for(std::chrono::milliseconds(0)) != std::future_status::ready) return;

  auto loaded = _loadFuture.get();
  _loading = false;
  if (loaded) {
    _document = std::move(*loaded);
    _currentIndex = _loadingIndex;
    _consecutiveLoadFailures = 0;
    _canvas.setDocument(&*_document);
    _sidebar.setDocument(&*_document);
    setStatus({});
    return;
  }

  std::cerr << "Skipping unreadable image: " << _files[_loadingIndex] << " (" << _loadError << ")\n";
  ++_consecutiveLoadFailures;
  if (_consecutiveLoadFailures >= _files.size()) {
    setStatus("No readable images found.");
    _pendingNavigationDelta = 0;
    _document.reset();
    _canvas.setDocument(nullptr);
    _canvas.setStatusMessage(_status);
    _sidebar.setDocument(nullptr);
    return;
  }
  _pendingNavigationDelta += 1;
}

void ImageViewerApp::requestNavigation(int delta) {
  if (_files.empty()) return;
  _pendingNavigationDelta += delta;
}

void ImageViewerApp::processPendingWork() {
  completeLoadIfReady();
  if (_loading || _files.empty() || _pendingNavigationDelta == 0) return;

  const int fileCount = static_cast<int>(_files.size());
  int nextIndex = static_cast<int>(_currentIndex) + _pendingNavigationDelta;
  nextIndex %= fileCount;
  if (nextIndex < 0) nextIndex += fileCount;
  _pendingNavigationDelta = 0;
  _currentIndex = static_cast<size_t>(nextIndex);
  startLoadCurrentImage();
}

void ImageViewerApp::nextImage() {
  requestNavigation(1);
}

void ImageViewerApp::previousImage() {
  requestNavigation(-1);
}

void ImageViewerApp::zoomIn() { _canvas.zoomIn(); }
void ImageViewerApp::zoomOut() { _canvas.zoomOut(); }
void ImageViewerApp::fitToWindow() { _canvas.fitToWindow(); }

void ImageViewerApp::toggleFaces() {
  _canvas.setFacesVisible(!_canvas.facesVisible());
  _toolbar.setFacesVisible(_canvas.facesVisible());
}

void ImageViewerApp::showOpenFileDialog() {
  static const SDL_DialogFileFilter filters[] = {
      {"Images", "jpg;jpeg;png;webp;tif;tiff"},
      {"JPEG", "jpg;jpeg"},
      {"PNG", "png"},
  };
  SDL_ShowOpenFileDialog(openFileCallback, this, nullptr, filters, 3, nullptr, false);
}

void ImageViewerApp::showOpenFolderDialog() {
  SDL_ShowOpenFolderDialog(openFolderCallback, this, nullptr, nullptr, false);
}

void ImageViewerApp::setStatus(std::string message) {
  _status = std::move(message);
  if (!_status.empty()) std::cerr << _status << '\n';
}

void ImageViewerApp::handleToolbar(ui::Toolbar::Action action) {
  switch (action) {
  case ui::Toolbar::Action::Previous:
    previousImage();
    break;
  case ui::Toolbar::Action::Next:
    nextImage();
    break;
  case ui::Toolbar::Action::ZoomIn:
    zoomIn();
    break;
  case ui::Toolbar::Action::ZoomOut:
    zoomOut();
    break;
  case ui::Toolbar::Action::FitToWindow:
    fitToWindow();
    break;
  case ui::Toolbar::Action::ToggleFaces:
    toggleFaces();
    break;
  case ui::Toolbar::Action::OpenFile:
    showOpenFileDialog();
    break;
  case ui::Toolbar::Action::OpenFolder:
    showOpenFolderDialog();
    break;
  }
}

::ui::Event& ImageViewerApp::eventHandler(::ui::Event& event) {
  if (event.sdlEvent.type == SDL_EVENT_KEY_DOWN) {
    switch (event.sdlEvent.key.key) {
    case SDLK_RIGHT:
    case SDLK_N:
      nextImage();
      event.handled = true;
      break;
    case SDLK_LEFT:
    case SDLK_P:
      previousImage();
      event.handled = true;
      break;
    case SDLK_EQUALS:
    case SDLK_PLUS:
      zoomIn();
      event.handled = true;
      break;
    case SDLK_MINUS:
      zoomOut();
      event.handled = true;
      break;
    case SDLK_0:
      fitToWindow();
      event.handled = true;
      break;
    case SDLK_F:
      toggleFaces();
      event.handled = true;
      break;
    default:
      break;
    }
  }

  if (event.handled) return event;
  return ::ui::Window::eventHandler(event);
}

}  // namespace image_viewer::app
