#pragma once

#include <widget.h>

#include <functional>
#include <string>
#include <vector>

namespace image_viewer::ui {

class Toolbar final : public ::ui::LeafWidget {
public:
  enum class Action { OpenFile, OpenFolder, Previous, Next, ZoomIn, ZoomOut, FitToWindow, ToggleFaces };
  using Callback = std::function<void(Action)>;

  void setCallback(Callback callback) { _callback = std::move(callback); }
  void setFacesVisible(bool visible) { _facesVisible = visible; }

  Size layout(const BoxConstraints& boxConstraints) override {
    _size = {boxConstraints.maxWidth, boxConstraints.maxHeight};
    return normalize(boxConstraints);
  }
  void render(BLContext& context, Position offset) override;
  ::ui::Event& eventHandler(::ui::Event& event) override;

private:
  struct ButtonRect {
    Action action;
    std::string label;
    Box rect;
  };

  std::vector<ButtonRect> buttons() const;
  Callback _callback;
  bool _facesVisible = true;
  int _hovered = -1;
  int _pressed = -1;
};

}  // namespace image_viewer::ui
