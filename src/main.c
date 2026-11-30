#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <SDL2/SDL_ttf.h>

#include "app_common.h"
#include "app_log.h"
#include "async_save_queue.h"
#include "camera_stream.h"
#include "dcf_storage.h"
#include "exif_writer.h"
#include "live_ui.h"
#include "playback_manager.h"
#include "text_renderer.h"

#define APP_DEFAULT_SCREEN_WIDTH 800
#define APP_DEFAULT_SCREEN_HEIGHT 480
#define APP_TARGET_FRAME_TIME_MS (1000U / 30U)
#define APP_CURSOR_HIDE_DELAY_MS 3000U

typedef enum AppExitCode {
  APP_EXIT_OK = 0,
  APP_EXIT_SDL_INIT_FAIL = 1,
  APP_EXIT_CAMERA_TEXTURE_FAIL = 1,
  APP_EXIT_IMG_INIT_FAIL = 2,
  APP_EXIT_TTF_INIT_FAIL = 3,
  APP_EXIT_WINDOW_FAIL = 4,
  APP_EXIT_RENDERER_FAIL = 5,
  APP_EXIT_CAMERA_CREATE_FAIL = 6,
  APP_EXIT_CAMERA_INIT_FAIL = 7,
  APP_EXIT_CAMERA_START_FAIL = 8,
  APP_EXIT_FRAME_BUFFER_FAIL = 9,
  APP_EXIT_TEXT_RENDERER_FAIL = 10
} AppExitCode;

typedef struct AppConfig {
  DcfDirMode dcf_mode;
  SDL_LogPriority log_priority;
} AppConfig;

typedef struct CursorState {
  bool visible;
  uint32_t last_move_ms;
} CursorState;

typedef struct AppContext {
  bool sdl_inited;
  bool img_inited;
  bool ttf_inited;
  bool text_inited;
  bool playback_inited;
  bool live_ui_inited;

  SDL_Window *window;
  SDL_Renderer *renderer;
  SDL_Texture *camera_texture;
  int win_w;
  int win_h;
  float render_scale_x;
  float render_scale_y;

  CameraStream *camera;
  uint8_t *frame_buffer;
  size_t frame_size;
  uint64_t frame_seq;
  int cam_width;
  int cam_height;

  DcfStorage dcf_storage;
  AsyncSaveQueue save_queue;
  PlaybackManager playback_mgr;
  LiveUiController live_ui;
  CursorState cursor;
} AppContext;

static volatile sig_atomic_t g_running = 1;

static void signal_handler(int signum) {
  (void)signum;
  g_running = 0;
}

static void show_mouse_cursor(CursorState *cursor, uint32_t now_ms) {
  if (!cursor) {
    return;
  }
  if (!cursor->visible) {
    SDL_ShowCursor(SDL_ENABLE);
    cursor->visible = true;
  }
  cursor->last_move_ms = now_ms;
}

static void hide_mouse_cursor(CursorState *cursor) {
  if (!cursor) {
    return;
  }
  if (cursor->visible) {
    SDL_ShowCursor(SDL_DISABLE);
    cursor->visible = false;
  }
}

/*
 * Keep UI layout and pointer coordinates in logical window coordinates while
 * scaling rendering to physical drawable pixels on HiDPI displays.
 */
static void sync_window_dpi_scale(SDL_Window *window, SDL_Renderer *renderer,
                                  int *out_win_w, int *out_win_h,
                                  float *io_scale_x, float *io_scale_y) {
  int win_w = 0;
  int win_h = 0;
  SDL_GetWindowSize(window, &win_w, &win_h);
  if (win_w > 0 && win_h > 0) {
    *out_win_w = win_w;
    *out_win_h = win_h;
  }

  if (renderer && win_w > 0 && win_h > 0) {
    int out_w = 0;
    int out_h = 0;
    if (SDL_GetRendererOutputSize(renderer, &out_w, &out_h) == 0 &&
        out_w > 0 && out_h > 0) {
      float scale_x = (float)out_w / (float)win_w;
      float scale_y = (float)out_h / (float)win_h;
      if (scale_x != *io_scale_x || scale_y != *io_scale_y) {
        SDL_RenderSetScale(renderer, scale_x, scale_y);
        *io_scale_x = scale_x;
        *io_scale_y = scale_y;
      }
    }
  }
}

static void dispatch_pointer_down(AppContext *app, int x, int y,
                                  uint8_t button) {
  if (playback_manager_get_mode(&app->playback_mgr) != APP_MODE_LIVE) {
    if (button == SDL_BUTTON_LEFT) {
      playback_manager_handle_pointer_down(&app->playback_mgr, app->renderer, x,
                                           y);
    }
  } else {
    live_ui_handle_pointer_down(&app->live_ui, app->camera, &app->save_queue,
                                x, y, button);
  }
}

static void dispatch_pointer_move(AppContext *app, int x, int y) {
  live_ui_handle_pointer_move(&app->live_ui, x, y);
  if (playback_manager_get_mode(&app->playback_mgr) != APP_MODE_LIVE) {
    playback_manager_handle_pointer_move(&app->playback_mgr, app->renderer, x,
                                         y);
  }
}

static void dispatch_pointer_up(AppContext *app, int x, int y) {
  if (playback_manager_get_mode(&app->playback_mgr) != APP_MODE_LIVE) {
    playback_manager_handle_pointer_up(&app->playback_mgr, app->renderer, x,
                                         y);
  } else {
    live_ui_handle_pointer_up(&app->live_ui, app->camera, &app->playback_mgr,
                              &app->save_queue, app->renderer, x, y);
  }
}

static void process_sdl_event(AppContext *app, const SDL_Event *event,
                              uint32_t frame_start) {
  switch (event->type) {
  case SDL_QUIT:
    g_running = 0;
    break;

  case SDL_KEYDOWN:
    if (event->key.keysym.sym == SDLK_q) {
      g_running = 0;
      return;
    }
    if (playback_manager_get_mode(&app->playback_mgr) != APP_MODE_LIVE) {
      playback_manager_handle_key(&app->playback_mgr, app->renderer,
                                  &event->key);
    } else {
      live_ui_handle_key(&app->live_ui, app->camera, &app->playback_mgr,
                         &app->save_queue, app->renderer, &event->key);
    }
    break;

  case SDL_KEYUP:
    live_ui_handle_key_up(&app->live_ui, app->camera, &event->key);
    break;

  case SDL_MOUSEBUTTONDOWN:
    if (event->button.which == SDL_TOUCH_MOUSEID) {
      return; /* Handled via SDL_FINGERDOWN to avoid duplicate events */
    }
    show_mouse_cursor(&app->cursor, frame_start);
    dispatch_pointer_down(app, event->button.x, event->button.y,
                          event->button.button);
    break;

  case SDL_MOUSEMOTION:
    if (event->motion.which == SDL_TOUCH_MOUSEID) {
      return;
    }
    show_mouse_cursor(&app->cursor, frame_start);
    dispatch_pointer_move(app, event->motion.x, event->motion.y);
    break;

  case SDL_MOUSEBUTTONUP:
    if (event->button.which == SDL_TOUCH_MOUSEID) {
      return;
    }
    app->cursor.last_move_ms = frame_start;
    if (event->button.button == SDL_BUTTON_LEFT) {
      dispatch_pointer_up(app, event->button.x, event->button.y);
    }
    break;

  case SDL_MOUSEWHEEL: {
    if (event->wheel.which == SDL_TOUCH_MOUSEID || event->wheel.y == 0) {
      return;
    }
    show_mouse_cursor(&app->cursor, frame_start);
    int wy = event->wheel.y;
    if (event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
      wy = -wy;
    }
    int mx = app->win_w / 2;
    int my = app->win_h / 2;
    live_ui_get_pointer_pos(&app->live_ui, &mx, &my);
    if (playback_manager_get_mode(&app->playback_mgr) != APP_MODE_LIVE) {
      playback_manager_handle_wheel(&app->playback_mgr, app->renderer, wy, mx,
                                    my);
    } else {
      live_ui_handle_wheel(&app->live_ui, app->camera, wy, mx, my);
    }
    break;
  }

  case SDL_FINGERDOWN: {
    hide_mouse_cursor(&app->cursor);
    int tx = (int)(event->tfinger.x * (float)app->win_w);
    int ty = (int)(event->tfinger.y * (float)app->win_h);
    dispatch_pointer_down(app, tx, ty, SDL_BUTTON_LEFT);
    break;
  }

  case SDL_FINGERMOTION: {
    int tx = (int)(event->tfinger.x * (float)app->win_w);
    int ty = (int)(event->tfinger.y * (float)app->win_h);
    dispatch_pointer_move(app, tx, ty);
    break;
  }

  case SDL_FINGERUP: {
    int tx = (int)(event->tfinger.x * (float)app->win_w);
    int ty = (int)(event->tfinger.y * (float)app->win_h);
    dispatch_pointer_up(app, tx, ty);
    /* Clear hover state after touch release so touch buttons don't stay
     * hovered */
    live_ui_clear_hover(&app->live_ui);
    playback_manager_clear_hover(&app->playback_mgr);
    break;
  }

  default:
    break;
  }

  if (live_ui_is_quit_requested(&app->live_ui)) {
    g_running = 0;
  }
}

static void app_parse_args(int argc, char *argv[], AppConfig *out_cfg) {
  out_cfg->dcf_mode = DCF_DIR_MODE_STANDARD;
  out_cfg->log_priority = SDL_LOG_PRIORITY_INFO;

  for (int i = 1; i < argc; ++i) {
    if (strcmp(argv[i], "--date-dir") == 0) {
      out_cfg->dcf_mode = DCF_DIR_MODE_DATE;
    } else if (strcmp(argv[i], "--debug") == 0) {
      out_cfg->log_priority = SDL_LOG_PRIORITY_DEBUG;
    } else if (strcmp(argv[i], "--verbose") == 0) {
      out_cfg->log_priority = SDL_LOG_PRIORITY_VERBOSE;
    }
  }

  SDL_LogSetPriority(SDL_LOG_CATEGORY_APPLICATION, out_cfg->log_priority);
}

static AppExitCode app_init_sdl_subsystems(AppContext *app) {
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) < 0) {
    APP_LOG_ERROR("%s: %d: SDL_Init() fail : %s", __FILE__, __LINE__,
                  SDL_GetError());
    return APP_EXIT_SDL_INIT_FAIL;
  }
  app->sdl_inited = true;

  if ((IMG_Init(IMG_INIT_JPG) & IMG_INIT_JPG) != IMG_INIT_JPG) {
    APP_LOG_ERROR("%s: %d: IMG_Init() fail : %s", __FILE__, __LINE__,
                  IMG_GetError());
    return APP_EXIT_IMG_INIT_FAIL;
  }
  app->img_inited = true;

  if (TTF_Init() < 0) {
    APP_LOG_ERROR("%s: %d: TTF_Init() fail : %s", __FILE__, __LINE__,
                  TTF_GetError());
    return APP_EXIT_TTF_INIT_FAIL;
  }
  app->ttf_inited = true;

  return APP_EXIT_OK;
}

static void app_init_storage(AppContext *app, const AppConfig *cfg) {
  dcf_storage_init(&app->dcf_storage, "DCIM", cfg->dcf_mode);
  uint64_t free_bytes = 0;
  if (dcf_storage_get_free_space(&app->dcf_storage, &free_bytes)) {
    APP_LOG_INFO("[-] 保存先ストレージ空き容量: %.1f MiB (DCFモード: %s)",
                 (double)free_bytes / (1024.0 * 1024.0),
                 cfg->dcf_mode == DCF_DIR_MODE_STANDARD ? "DCIM/NNNRUBUS"
                                                        : "DCIM/YYYYMMDD");
  }
}

static AppExitCode app_init_display(AppContext *app) {
  app->window = SDL_CreateWindow(
      "RubusCam", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
      APP_DEFAULT_SCREEN_WIDTH, APP_DEFAULT_SCREEN_HEIGHT,
      SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
  if (!app->window) {
    APP_LOG_ERROR("%s: %d: SDL_CreateWindow() fail : %s", __FILE__, __LINE__,
                  SDL_GetError());
    return APP_EXIT_WINDOW_FAIL;
  }

  app->win_w = APP_DEFAULT_SCREEN_WIDTH;
  app->win_h = APP_DEFAULT_SCREEN_HEIGHT;
  SDL_GetWindowSize(app->window, &app->win_w, &app->win_h);
  APP_LOG_INFO("%s: %d: Window Size : (%d, %d)", __FILE__, __LINE__, app->win_w,
               app->win_h);

  /* Attempt hardware accelerated renderer with VSync, fallback to default */
  app->renderer = SDL_CreateRenderer(
      app->window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  if (!app->renderer) {
    APP_LOG_WARN("%s: %d: SDL_CreateRenderer() fail : %s", __FILE__, __LINE__,
                 SDL_GetError());
    APP_LOG_WARN(
        "%s: %d: "
        "ハードウェアアクセラレータ作成失敗、デフォルトレンダラーを使用します",
        __FILE__, __LINE__);
    app->renderer = SDL_CreateRenderer(app->window, -1, 0);
  }

  if (!app->renderer) {
    APP_LOG_ERROR("%s: %d: レンダラーの作成に失敗しました : %s", __FILE__,
                  __LINE__, SDL_GetError());
    return APP_EXIT_RENDERER_FAIL;
  }

  sync_window_dpi_scale(app->window, app->renderer, &app->win_w, &app->win_h,
                        &app->render_scale_x, &app->render_scale_y);
  APP_LOG_INFO("%s: %d: Logical Size: (%d, %d), DPI Scale: (%.2f, %.2f)",
               __FILE__, __LINE__, app->win_w, app->win_h,
               app->render_scale_x, app->render_scale_y);

  if (!text_renderer_init(NULL, 16)) {
    APP_LOG_ERROR("%s: %d: テキストレンダラーの初期化に失敗しました。",
                  __FILE__, __LINE__);
    return APP_EXIT_TEXT_RENDERER_FAIL;
  }
  app->text_inited = true;

  /* Hide mouse cursor (convenient for console environments) */
  SDL_ShowCursor(SDL_DISABLE);

  APP_LOG_INFO("%s: %d: SDL2 / SDL2_image /SDL2_ttf を初期化しました。",
               __FILE__, __LINE__);

  return APP_EXIT_OK;
}

static AppExitCode app_init_camera(AppContext *app) {
  app->camera = camera_stream_create();
  if (!app->camera) {
    APP_LOG_ERROR("[エラー] CameraStream オブジェクトの作成に失敗しました。");
    return APP_EXIT_CAMERA_CREATE_FAIL;
  }

  if (!camera_stream_init(app->camera, app->win_w, app->win_h)) {
    APP_LOG_ERROR("[エラー] カメラの初期化に失敗しました。");
    return APP_EXIT_CAMERA_INIT_FAIL;
  }

  if (!camera_stream_start(app->camera)) {
    APP_LOG_ERROR("[エラー] カメラの起動に失敗しました。");
    return APP_EXIT_CAMERA_START_FAIL;
  }

  live_ui_print_help(app->camera);

  app->frame_size = camera_stream_get_frame_size(app->camera);
  app->frame_buffer = (uint8_t *)malloc(app->frame_size);
  if (!app->frame_buffer) {
    APP_LOG_ERROR("[エラー] フレームバッファのメモリ確保に失敗しました。");
    return APP_EXIT_FRAME_BUFFER_FAIL;
  }

  app->cam_width = camera_stream_get_width(app->camera);
  app->cam_height = camera_stream_get_height(app->camera);

  Uint32 sdl_format = camera_stream_is_bgr(app->camera)
                          ? SDL_PIXELFORMAT_BGR24
                          : SDL_PIXELFORMAT_RGB24;
  app->camera_texture = SDL_CreateTexture(
      app->renderer, sdl_format, SDL_TEXTUREACCESS_STREAMING, app->cam_width,
      app->cam_height);
  if (!app->camera_texture) {
    APP_LOG_ERROR(
        "[エラー] カメラストリーミングテクスチャの作成に失敗しました: %s",
        SDL_GetError());
    return APP_EXIT_CAMERA_TEXTURE_FAIL;
  }

  return APP_EXIT_OK;
}

static void app_init_controllers(AppContext *app) {
  live_ui_init(&app->live_ui);
  app->live_ui_inited = true;

  if (!async_save_queue_init(&app->save_queue)) {
    APP_LOG_WARN("[警告] 非同期保存キューの初期化に失敗しました "
                 "(同期保存で動作します)。");
  }

  playback_manager_init(&app->playback_mgr, &app->dcf_storage);
  playback_manager_set_save_queue(&app->playback_mgr, &app->save_queue);
  app->playback_inited = true;

  signal(SIGINT, signal_handler);
  signal(SIGTERM, signal_handler);
}

static AppExitCode app_init(AppContext *app, const AppConfig *cfg) {
  app->render_scale_x = 1.0f;
  app->render_scale_y = 1.0f;

  AppExitCode rc = app_init_sdl_subsystems(app);
  if (rc != APP_EXIT_OK) {
    return rc;
  }

  app_init_storage(app, cfg);

  rc = app_init_display(app);
  if (rc != APP_EXIT_OK) {
    return rc;
  }

  rc = app_init_camera(app);
  if (rc != APP_EXIT_OK) {
    return rc;
  }

  app_init_controllers(app);
  return APP_EXIT_OK;
}

static void app_handle_captured_stills(AppContext *app) {
  CameraCapturedStill captured_still;
  while (camera_stream_poll_captured_still(app->camera, &captured_still)) {
    bool show_quick_review = live_ui_on_still_captured(
        &app->live_ui, app->camera, &captured_still);
    live_ui_apply_aspect_crop(&app->live_ui, &captured_still);

    char filepath[RUBUS_PATH_MAX];
    if (!dcf_storage_next_filepath(&app->dcf_storage, filepath,
                                   sizeof(filepath))) {
      free(captured_still.data);
      continue;
    }

    /* 1. Start Quick Review from in-memory raw buffer unless suppressed by
     * continuous drive mode (Burst, Interval, or intermediate AEB shots) */
    if (show_quick_review) {
      playback_manager_start_quick_review(
          &app->playback_mgr, app->renderer, filepath, captured_still.data,
          captured_still.width, captured_still.height, captured_still.stride,
          captured_still.is_bgr, &captured_still.exp_status);
    }

    /* 2. Prepare Exif 2.3 metadata */
    ExifMetadata exif;
    exif_metadata_init(&exif, camera_stream_get_model_name(app->camera),
                       captured_still.width, captured_still.height,
                       &captured_still.exp_status);

    /* 3. Enqueue for background JPEG encoding & SD card write */
    int jpeg_q = live_ui_get_jpeg_quality(&app->live_ui);
    if (!async_save_queue_push(&app->save_queue, filepath, captured_still.data,
                               captured_still.size, captured_still.width,
                               captured_still.height, captured_still.stride,
                               captured_still.is_bgr, jpeg_q, &exif)) {
      /* Fallback to synchronous save if background queue was unavailable */
      async_save_queue_save_sync(filepath, captured_still.data,
                                 captured_still.width, captured_still.height,
                                 captured_still.stride, captured_still.is_bgr,
                                 jpeg_q, &exif);
      free(captured_still.data);
    }
  }
}

static void app_render_live_view(AppContext *app) {
  bool has_frame = camera_stream_get_latest_frame(
      app->camera, app->frame_buffer, app->frame_size, &app->frame_seq);
  if (has_frame) {
    int stride = camera_stream_get_stride(app->camera);
    if (stride == 0) {
      stride = app->cam_width * 3;
    }
    SDL_UpdateTexture(app->camera_texture, NULL, app->frame_buffer, stride);
  }

  SDL_Rect win_bounds = {0, 0, app->win_w, app->win_h};
  SDL_Rect viewport_rect;
  ui_calc_aspect_fit_rect(app->cam_width, app->cam_height, &win_bounds,
                          &viewport_rect);
  live_ui_set_viewport(&app->live_ui, &viewport_rect);

  SDL_SetRenderDrawColor(app->renderer, 0, 0, 0, 255);
  SDL_RenderClear(app->renderer);

  SDL_RenderCopy(app->renderer, app->camera_texture, NULL, &viewport_rect);

  CameraExposureStatus exp_status;
  camera_stream_get_exposure_status(app->camera, &exp_status);
  int pending_saves = async_save_queue_get_pending_count(&app->save_queue) +
                      (camera_stream_is_still_pending(app->camera) ? 1 : 0);
  live_ui_render(&app->live_ui, app->renderer, app->camera, &exp_status,
                 pending_saves, app->win_w, app->win_h);

  playback_manager_render_toast(&app->playback_mgr, app->renderer, app->win_w,
                                app->win_h);
}

static void app_run_loop(AppContext *app) {
  while (g_running) {
    uint32_t frame_start = SDL_GetTicks();
    sync_window_dpi_scale(app->window, app->renderer, &app->win_w, &app->win_h,
                          &app->render_scale_x, &app->render_scale_y);

    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      process_sdl_event(app, &event, frame_start);
    }

    /* Auto-hide mouse cursor after 3 seconds of inactivity */
    if (app->cursor.visible && !live_ui_is_pointer_down(&app->live_ui) &&
        !playback_manager_is_pointer_down(&app->playback_mgr) &&
        SDL_TICKS_PASSED(frame_start,
                         app->cursor.last_move_ms + APP_CURSOR_HIDE_DELAY_MS)) {
      hide_mouse_cursor(&app->cursor);
    }

    if (playback_manager_get_mode(&app->playback_mgr) == APP_MODE_LIVE) {
      live_ui_update(&app->live_ui, app->camera, &app->save_queue);
    }

    app_handle_captured_stills(app);
    playback_manager_update(&app->playback_mgr, app->renderer);

    if (playback_manager_get_mode(&app->playback_mgr) != APP_MODE_LIVE) {
      playback_manager_render(&app->playback_mgr, app->renderer, app->win_w,
                              app->win_h);
    } else {
      app_render_live_view(app);
    }

    SDL_RenderPresent(app->renderer);

    uint32_t elapsed = SDL_GetTicks() - frame_start;
    if (elapsed < APP_TARGET_FRAME_TIME_MS) {
      SDL_Delay(APP_TARGET_FRAME_TIME_MS - elapsed);
    }
  }
}

static void app_cleanup(AppContext *app) {
  APP_LOG_INFO("%s: %d: 終了処理を実行中...", __FILE__, __LINE__);
  if (async_save_queue_get_pending_count(&app->save_queue) > 0) {
    APP_LOG_INFO("%s: %d: バックグラウンド保存キューの完了を待機中...",
                 __FILE__, __LINE__);
    async_save_queue_wait_idle(&app->save_queue);
  }
  async_save_queue_destroy(&app->save_queue);
  if (app->playback_inited) {
    playback_manager_destroy(&app->playback_mgr);
  }
  if (app->live_ui_inited) {
    live_ui_destroy(&app->live_ui);
  }
  free(app->frame_buffer);
  app->frame_buffer = NULL;
  if (app->camera) {
    camera_stream_stop(app->camera);
    camera_stream_destroy(app->camera);
    app->camera = NULL;
  }

  if (app->text_inited) {
    text_renderer_destroy();
    app->text_inited = false;
  }

  if (app->camera_texture) {
    SDL_DestroyTexture(app->camera_texture);
    app->camera_texture = NULL;
  }
  if (app->renderer) {
    SDL_DestroyRenderer(app->renderer);
    app->renderer = NULL;
  }
  if (app->window) {
    SDL_DestroyWindow(app->window);
    app->window = NULL;
  }
  if (app->ttf_inited) {
    TTF_Quit();
    app->ttf_inited = false;
  }
  if (app->img_inited) {
    IMG_Quit();
    app->img_inited = false;
  }
  if (app->sdl_inited) {
    SDL_Quit();
    app->sdl_inited = false;
  }

  APP_LOG_INFO("%s: %d: アプリケーションを終了します。", __FILE__, __LINE__);
}

int main(int argc, char *argv[]) {
  AppConfig config;
  app_parse_args(argc, argv, &config);

  AppContext app;
  memset(&app, 0, sizeof(app));

  AppExitCode exit_code = app_init(&app, &config);
  if (exit_code == APP_EXIT_OK) {
    app_run_loop(&app);
  }
  if (app.sdl_inited) {
    app_cleanup(&app);
  }

  return (int)exit_code;
}
