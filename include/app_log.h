#ifndef APP_LOG_H
#define APP_LOG_H

#include <SDL2/SDL_log.h>

#define APP_LOG_ERROR(...)                                                     \
  SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, __VA_ARGS__)
#define APP_LOG_WARN(...)                                                      \
  SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, __VA_ARGS__)
#define APP_LOG_INFO(...)                                                      \
  SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, __VA_ARGS__)
#define APP_LOG_DEBUG(...)                                                     \
  SDL_LogDebug(SDL_LOG_CATEGORY_APPLICATION, __VA_ARGS__)

#endif /* APP_LOG_H */
