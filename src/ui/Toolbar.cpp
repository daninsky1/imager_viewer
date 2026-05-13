#include "ui/Toolbar.hpp"

#include "ui/Fonts.hpp"

#include <SDL3/SDL_mouse.h>

#include <array>

namespace image_viewer::ui {

namespace {

void drawLabel(BLContext& context, const std::string& text, double x, double y) {
  BLFontFace fontFace;
  if (!loadUiFont(fontFace)) return;
  BLFont font;
  font.createFromFace(fontFace, 13.0f);
  context.fillUtf8Text(BLPoint{x, y}, font, text.data(), text.size(), BLRgba32{245, 247, 250, 255});
}

bool contains(const Box& box, Position position) {
  return position.x >= box.x && position.y >= box.y &&
         position.x < box.x + box.width && position.y < box.y + box.height;
}

}  // namespace

std::vector<Toolbar::ButtonRect> Toolbar::buttons() const {
  std::vector<ButtonRect> result;
  int x = 10;
  const int y = 8;
  const std::array<std::pair<Action, const char*>, 8> items{{
      {Action::OpenFile, "Open File"},
      {Action::OpenFolder, "Open Folder"},
      {Action::Previous, "Prev"},
      {Action::Next, "Next"},
      {Action::ZoomIn, "Zoom +"},
      {Action::ZoomOut, "Zoom -"},
      {Action::FitToWindow, "Fit"},
      {Action::ToggleFaces, _facesVisible ? "Faces On" : "Faces Off"},
  }};
  for (const auto& [action, label] : items) {
    const int width = action == Action::OpenFolder || action == Action::ToggleFaces ? 92 : 78;
    result.push_back({action, label, Box{x, y, width, 32}});
    x += width + 8;
  }
  return result;
}

void Toolbar::render(BLContext& context, Position offset) {
  context.save();
  context.clipToRect(BLRectI{offset.x, offset.y, _size.width, _size.height});
  context.fillRect(BLRectI{offset.x, offset.y, _size.width, _size.height}, BLRgba32{28, 31, 36, 255});
  const auto buttonList = buttons();
  for (size_t i = 0; i < buttonList.size(); ++i) {
    const auto& button = buttonList[i];
    const auto color = static_cast<int>(i) == _pressed
        ? BLRgba32{63, 70, 82, 255}
        : static_cast<int>(i) == _hovered ? BLRgba32{50, 56, 66, 255} : BLRgba32{41, 46, 55, 255};
    context.fillRoundRect(BLRoundRect{static_cast<double>(offset.x + button.rect.x),
                                      static_cast<double>(offset.y + button.rect.y),
                                      static_cast<double>(button.rect.width),
                                      static_cast<double>(button.rect.height),
                                      4.0},
                          color);
    context.strokeRoundRect(BLRoundRect{static_cast<double>(offset.x + button.rect.x) + 0.5,
                                        static_cast<double>(offset.y + button.rect.y) + 0.5,
                                        static_cast<double>(button.rect.width) - 1.0,
                                        static_cast<double>(button.rect.height) - 1.0,
                                        4.0},
                            BLRgba32{72, 79, 91, 255});
    drawLabel(context, button.label, offset.x + button.rect.x + 10.0, offset.y + button.rect.y + 21.0);
  }
  context.restore();
}

::ui::Event& Toolbar::eventHandler(::ui::Event& event) {
  if (!event.hasPosition) return event;
  const auto buttonList = buttons();
  int hit = -1;
  for (size_t i = 0; i < buttonList.size(); ++i) {
    if (contains(buttonList[i].rect, event.position)) hit = static_cast<int>(i);
  }

  switch (event.sdlEvent.type) {
  case SDL_EVENT_MOUSE_MOTION:
    _hovered = hit;
    break;
  case SDL_EVENT_MOUSE_BUTTON_DOWN:
    if (hit >= 0 && event.sdlEvent.button.button == SDL_BUTTON_LEFT) {
      _pressed = hit;
      event.handled = true;
    }
    break;
  case SDL_EVENT_MOUSE_BUTTON_UP:
    if (_pressed >= 0 && event.sdlEvent.button.button == SDL_BUTTON_LEFT) {
      const int pressed = _pressed;
      _pressed = -1;
      if (hit == pressed && _callback) _callback(buttonList[pressed].action);
      event.handled = true;
    }
    break;
  default:
    break;
  }
  return event;
}

}  // namespace image_viewer::ui
