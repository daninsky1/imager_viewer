#define SDL_MAIN_USE_CALLBACKS 1

#include "app/ImageViewerApp.hpp"
#include "framework.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
#include <blend2d.h>

#include <filesystem>

static image_viewer::app::ImageViewerApp* rootWindow = nullptr;

SDL_AppResult SDL_AppInit(void** appstate, int argc, char** argv) {
  (void)appstate;
  rootWindow = new image_viewer::app::ImageViewerApp();
  if (argc > 1) {
    rootWindow->openPath(std::filesystem::path(argv[1]));
  }
  return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppEvent(void* appstate, SDL_Event* sdlEvent) {
  (void)appstate;
  if (rootWindow == nullptr) return SDL_APP_FAILURE;
  if (sdlEvent->type == SDL_EVENT_QUIT) return SDL_APP_SUCCESS;

  ::ui::Event event;
  event.sdlEvent = *sdlEvent;
  rootWindow->eventHandler(event);
  return SDL_APP_CONTINUE;
}

SDL_AppResult SDL_AppIterate(void* appstate) {
  (void)appstate;
  if (rootWindow == nullptr) return SDL_APP_FAILURE;

  const uint64_t startTime = SDL_GetTicks();
  rootWindow->processPendingWork();
  rootWindow->update();
  BLContext context;
  rootWindow->render(context, {0, 0});
  const uint64_t elapsedTime = SDL_GetTicks() - startTime;
  if (elapsedTime < FRAME_DURATION_MS) SDL_Delay(FRAME_DURATION_MS - elapsedTime);
  return SDL_APP_CONTINUE;
}

void SDL_AppQuit(void* appstate, SDL_AppResult result) {
  (void)appstate;
  (void)result;
  delete rootWindow;
  rootWindow = nullptr;
}
