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

#include "app_log.h"
#include "async_save_queue.h"
#include "camera_stream.h"
#include "dcf_storage.h"
#include "exif_writer.h"
#include "live_ui.h"
#include "playback_manager.h"
#include "text_renderer.h"

static volatile sig_atomic_t g_running = 1;

typedef struct CursorState {
  bool visible;
  uint32_t last_move_ms;
} CursorState;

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

static void dispatch_pointer_down(LiveUiController *live_ui,
                                  PlaybackManager *playback_mgr,
                                  CameraStream *camera,
                                  AsyncSaveQueue *save_queue,
                                  SDL_Renderer *renderer, int x, int y,
                                  uint8_t button) {
  if (playback_manager_get_mode(playback_mgr) != APP_MODE_LIVE) {
    if (button == SDL_BUTTON_LEFT) {
      playback_manager_handle_pointer_down(playback_mgr, renderer, x, y);
    }
  } else {
    live_ui_handle_pointer_down(live_ui, camera, save_queue, x, y, button);
  }
}

static void dispatch_pointer_move(LiveUiController *live_ui,
                                  PlaybackManager *playback_mgr,
                                  SDL_Renderer *renderer, int x, int y) {
  live_ui_handle_pointer_move(live_ui, x, y);
  if (playback_manager_get_mode(playback_mgr) != APP_MODE_LIVE) {
    playback_manager_handle_pointer_move(playback_mgr, renderer, x, y);
  }
}

static void dispatch_pointer_up(LiveUiController *live_ui,
                                PlaybackManager *playback_mgr,
                                CameraStream *camera,
                                AsyncSaveQueue *save_queue,
                                SDL_Renderer *renderer, int x, int y) {
  if (playback_manager_get_mode(playback_mgr) != APP_MODE_LIVE) {
    playback_manager_handle_pointer_up(playback_mgr, renderer, x, y);
  } else {
    live_ui_handle_pointer_up(live_ui, camera, playback_mgr, save_queue,
                              renderer, x, y);
  }
}

static void process_sdl_event(const SDL_Event *event, uint32_t frame_start,
                              int cur_win_w, int cur_win_h,
                              CursorState *cursor, LiveUiController *live_ui,
                              PlaybackManager *playback_mgr,
                              CameraStream *camera, AsyncSaveQueue *save_queue,
                              SDL_Renderer *renderer) {
  switch (event->type) {
  case SDL_QUIT:
    g_running = 0;
    break;

  case SDL_KEYDOWN:
    if (event->key.keysym.sym == SDLK_q) {
      g_running = 0;
      return;
    }
    if (playback_manager_get_mode(playback_mgr) != APP_MODE_LIVE) {
      playback_manager_handle_key(playback_mgr, renderer, &event->key);
    } else {
      live_ui_handle_key(live_ui, camera, playback_mgr, save_queue, renderer,
                         &event->key);
    }
    break;

  case SDL_KEYUP:
    live_ui_handle_key_up(live_ui, camera, &event->key);
    break;

  case SDL_MOUSEBUTTONDOWN:
    if (event->button.which == SDL_TOUCH_MOUSEID) {
      return; /* Handled via SDL_FINGERDOWN to avoid duplicate events */
    }
    show_mouse_cursor(cursor, frame_start);
    dispatch_pointer_down(live_ui, playback_mgr, camera, save_queue, renderer,
                          event->button.x, event->button.y,
                          event->button.button);
    break;

  case SDL_MOUSEMOTION:
    if (event->motion.which == SDL_TOUCH_MOUSEID) {
      return;
    }
    show_mouse_cursor(cursor, frame_start);
    dispatch_pointer_move(live_ui, playback_mgr, renderer, event->motion.x,
                          event->motion.y);
    break;

  case SDL_MOUSEBUTTONUP:
    if (event->button.which == SDL_TOUCH_MOUSEID) {
      return;
    }
    if (cursor) {
      cursor->last_move_ms = frame_start;
    }
    if (event->button.button == SDL_BUTTON_LEFT) {
      dispatch_pointer_up(live_ui, playback_mgr, camera, save_queue, renderer,
                          event->button.x, event->button.y);
    }
    break;

  case SDL_MOUSEWHEEL: {
    if (event->wheel.which == SDL_TOUCH_MOUSEID || event->wheel.y == 0) {
      return;
    }
    show_mouse_cursor(cursor, frame_start);
    int wy = event->wheel.y;
    if (event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) {
      wy = -wy;
    }
    int mx = cur_win_w / 2;
    int my = cur_win_h / 2;
    live_ui_get_pointer_pos(live_ui, &mx, &my);
    if (playback_manager_get_mode(playback_mgr) != APP_MODE_LIVE) {
      playback_manager_handle_wheel(playback_mgr, renderer, wy, mx, my);
    } else {
      live_ui_handle_wheel(live_ui, camera, wy, mx, my);
    }
    break;
  }

  case SDL_FINGERDOWN: {
    hide_mouse_cursor(cursor);
    int tx = (int)(event->tfinger.x * (float)cur_win_w);
    int ty = (int)(event->tfinger.y * (float)cur_win_h);
    dispatch_pointer_down(live_ui, playback_mgr, camera, save_queue, renderer,
                          tx, ty, SDL_BUTTON_LEFT);
    break;
  }

  case SDL_FINGERMOTION: {
    int tx = (int)(event->tfinger.x * (float)cur_win_w);
    int ty = (int)(event->tfinger.y * (float)cur_win_h);
    dispatch_pointer_move(live_ui, playback_mgr, renderer, tx, ty);
    break;
  }

  case SDL_FINGERUP: {
    int tx = (int)(event->tfinger.x * (float)cur_win_w);
    int ty = (int)(event->tfinger.y * (float)cur_win_h);
    dispatch_pointer_up(live_ui, playback_mgr, camera, save_queue, renderer, tx,
                        ty);
    /* Clear hover state after touch release so touch buttons don't stay
     * hovered */
    live_ui_clear_hover(live_ui);
    playback_manager_clear_hover(playback_mgr);
    break;
  }

  default:
    break;
  }

  if (live_ui_is_quit_requested(live_ui)) {
    g_running = 0;
  }
}

int main(int argc, char *argv[]) {
  int exit_code = 0;
  bool sdl_inited = false;
  bool img_inited = false;
  bool ttf_inited = false;
  SDL_Window *window = NULL;
  SDL_Renderer *renderer = NULL;
  SDL_Texture *camera_texture = NULL;
  CameraStream *camera = NULL;
  uint8_t *frame_buffer = NULL;
  AsyncSaveQueue save_queue;
  memset(&save_queue, 0, sizeof(save_queue));
  PlaybackManager playback_mgr;
  memset(&playback_mgr, 0, sizeof(playback_mgr));
  bool playback_inited = false;
  LiveUiController live_ui;
  memset(&live_ui, 0, sizeof(live_ui));
  bool live_ui_inited = false;
  CursorState cursor = {false, 0};

  SDL_LogPriority log_priority = SDL_LOG_PRIORITY_INFO;
  DcfDirMode dcf_mode = DCF_DIR_MODE_STANDARD;

  for (int i = 1; i < argc; ++i) {
    if (strcmp(argv[i], "--date-dir") == 0) {
      dcf_mode = DCF_DIR_MODE_DATE;
    } else if (strcmp(argv[i], "--debug") == 0) {
      log_priority = SDL_LOG_PRIORITY_DEBUG;
    } else if (strcmp(argv[i], "--verbose") == 0) {
      log_priority = SDL_LOG_PRIORITY_VERBOSE;
    }
  }

  SDL_LogSetPriority(SDL_LOG_CATEGORY_APPLICATION, log_priority);

  // 1. Initialize SDL2, SDL2_image & SDL2_ttf
  if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) < 0) {
    APP_LOG_ERROR("%s: %d: SDL_Init() fail : %s", __FILE__, __LINE__,
                  SDL_GetError());
    return 1;
  }
  sdl_inited = true;

  if ((IMG_Init(IMG_INIT_JPG) & IMG_INIT_JPG) != IMG_INIT_JPG) {
    APP_LOG_ERROR("%s: %d: IMG_Init() fail : %s", __FILE__, __LINE__,
                  IMG_GetError());
    exit_code = 2;
    goto cleanup;
  }
  img_inited = true;

  if (TTF_Init() < 0) {
    APP_LOG_ERROR("%s: %d: TTF_Init() fail : %s", __FILE__, __LINE__,
                  TTF_GetError());
    exit_code = 3;
    goto cleanup;
  }
  ttf_inited = true;

  // Initialize DCF storage manager (DCIM/100RUBUS/IMG_0001.JPG or
  // DCIM/YYYYMMDD/IMG_0001.JPG)
  DcfStorage dcf_storage;
  dcf_storage_init(&dcf_storage, "DCIM", dcf_mode);
  uint64_t free_bytes = 0;
  if (dcf_storage_get_free_space(&dcf_storage, &free_bytes)) {
    APP_LOG_INFO("[-] 保存先ストレージ空き容量: %.1f MiB (DCFモード: %s)",
                 (double)free_bytes / (1024.0 * 1024.0),
                 dcf_mode == DCF_DIR_MODE_STANDARD ? "DCIM/NNNRUBUS"
                                                   : "DCIM/YYYYMMDD");
  }

  const int screen_width = 800;
  const int screen_height = 480;

  window = SDL_CreateWindow("RubusCam", SDL_WINDOWPOS_CENTERED,
                            SDL_WINDOWPOS_CENTERED, screen_width, screen_height,
                            SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE |
                                SDL_WINDOW_ALLOW_HIGHDPI);
  if (!window) {
    APP_LOG_ERROR("%s: %d: SDL_CreateWindow() fail : %s", __FILE__, __LINE__,
                  SDL_GetError());
    exit_code = 4;
    goto cleanup;
  }

  int cur_win_w = screen_width;
  int cur_win_h = screen_height;
  SDL_GetWindowSize(window, &cur_win_w, &cur_win_h);
  APP_LOG_INFO("%s: %d: Window Size : (%d, %d)", __FILE__, __LINE__, cur_win_w,
               cur_win_h);

  // Attempt hardware accelerated renderer with VSync, fallback to default if
  // failed
  renderer = SDL_CreateRenderer(
      window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
  if (!renderer) {
    APP_LOG_WARN("%s: %d: SDL_CreateRenderer() fail : %s", __FILE__, __LINE__,
                 SDL_GetError());
    APP_LOG_WARN(
        "%s: %d: "
        "ハードウェアアクセラレータ作成失敗、デフォルトレンダラーを使用します",
        __FILE__, __LINE__);
    renderer = SDL_CreateRenderer(window, -1, 0);
  }

  if (!renderer) {
    APP_LOG_ERROR("%s: %d: レンダラーの作成に失敗しました : %s", __FILE__,
                  __LINE__, SDL_GetError());
    exit_code = 5;
    goto cleanup;
  }

  float render_scale_x = 1.0f;
  float render_scale_y = 1.0f;
  sync_window_dpi_scale(window, renderer, &cur_win_w, &cur_win_h,
                        &render_scale_x, &render_scale_y);
  APP_LOG_INFO("%s: %d: Logical Size: (%d, %d), DPI Scale: (%.2f, %.2f)",
               __FILE__, __LINE__, cur_win_w, cur_win_h, render_scale_x,
               render_scale_y);

  // Initialize text renderer using SDL2_ttf
  if (!text_renderer_init(NULL, 16)) {
    APP_LOG_ERROR("%s: %d: テキストレンダラーの初期化に失敗しました。",
                  __FILE__, __LINE__);
    exit_code = 10;
    goto cleanup;
  }

  // Hide mouse cursor (convenient for console environments)
  SDL_ShowCursor(SDL_DISABLE);

  APP_LOG_INFO("%s: %d: SDL2 / SDL2_image /SDL2_ttf を初期化しました。",
               __FILE__, __LINE__);

  // 2. Initialize CameraStream (libcamera via C wrapper)
  camera = camera_stream_create();
  if (!camera) {
    APP_LOG_ERROR("[エラー] CameraStream オブジェクトの作成に失敗しました。");
    exit_code = 6;
    goto cleanup;
  }

  if (!camera_stream_init(camera, cur_win_w, cur_win_h)) {
    APP_LOG_ERROR("[エラー] カメラの初期化に失敗しました。");
    exit_code = 7;
    goto cleanup;
  }

  if (!camera_stream_start(camera)) {
    APP_LOG_ERROR("[エラー] カメラの起動に失敗しました。");
    exit_code = 8;
    goto cleanup;
  }

  live_ui_print_help(camera);

  size_t frame_size = camera_stream_get_frame_size(camera);
  frame_buffer = (uint8_t *)malloc(frame_size);
  if (!frame_buffer) {
    APP_LOG_ERROR("[エラー] フレームバッファのメモリ確保に失敗しました。");
    exit_code = 9;
    goto cleanup;
  }

  uint64_t frame_seq = 0;

  int cam_width = camera_stream_get_width(camera);
  int cam_height = camera_stream_get_height(camera);

  // Setup GPU streaming texture for camera frames
  Uint32 sdl_format = camera_stream_is_bgr(camera) ? SDL_PIXELFORMAT_BGR24
                                                   : SDL_PIXELFORMAT_RGB24;
  camera_texture = SDL_CreateTexture(
      renderer, sdl_format, SDL_TEXTUREACCESS_STREAMING, cam_width, cam_height);
  if (!camera_texture) {
    APP_LOG_ERROR("[エラー] カメラストリーミングテクスチャの作成に失敗しました: %s",
                  SDL_GetError());
    exit_code = 1;
    goto cleanup;
  }

  const uint32_t target_frame_time_ms = 1000 / 30; // ~30 FPS

  // Live View UI & Exposure/WB/Metering/Quality/Drive controller state
  live_ui_init(&live_ui);
  live_ui_inited = true;

  // Initialize background async JPEG + Exif save queue
  if (!async_save_queue_init(&save_queue)) {
    APP_LOG_WARN("[警告] 非同期保存キューの初期化に失敗しました "
                 "(同期保存で動作します)。");
  }

  // Initialize Playback & Media Gallery manager
  playback_manager_init(&playback_mgr, &dcf_storage);
  playback_manager_set_save_queue(&playback_mgr, &save_queue);
  playback_inited = true;

  // Set up signal handler for clean interrupt (Ctrl+C)
  signal(SIGINT, signal_handler);
  signal(SIGTERM, signal_handler);

  // 3. Main event & GPU rendering loop
  while (g_running) {
    uint32_t frame_start = SDL_GetTicks();
    sync_window_dpi_scale(window, renderer, &cur_win_w, &cur_win_h,
                          &render_scale_x, &render_scale_y);

    // Process SDL events (Keyboard, Mouse, Mouse Wheel, and Touch Finger)
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      process_sdl_event(&event, frame_start, cur_win_w, cur_win_h, &cursor,
                        &live_ui, &playback_mgr, camera, &save_queue, renderer);
    }

    /* Auto-hide mouse cursor after 3 seconds of inactivity */
    if (cursor.visible && !live_ui_is_pointer_down(&live_ui) &&
        !playback_manager_is_pointer_down(&playback_mgr) &&
        SDL_TICKS_PASSED(frame_start, cursor.last_move_ms + 3000U)) {
      hide_mouse_cursor(&cursor);
    }

    // Update active drive modes (self-timer, burst, interval, AEB)
    if (playback_manager_get_mode(&playback_mgr) == APP_MODE_LIVE) {
      live_ui_update(&live_ui, camera, &save_queue);
    }

    // Poll completed asynchronous still capture(s) and dispatch to Quick Review
    // + background save queue
    CameraCapturedStill captured_still;
    while (camera_stream_poll_captured_still(camera, &captured_still)) {
      bool show_quick_review =
          live_ui_on_still_captured(&live_ui, camera, &captured_still);
      live_ui_apply_aspect_crop(&live_ui, &captured_still);
      char filepath[512];
      if (dcf_storage_next_filepath(&dcf_storage, filepath, sizeof(filepath))) {
        // 1. Start Quick Review from in-memory raw buffer unless suppressed by
        // continuous drive mode (Burst, Interval, or intermediate AEB shots)
        if (show_quick_review) {
          playback_manager_start_quick_review(
              &playback_mgr, renderer, filepath, captured_still.data,
              captured_still.width, captured_still.height,
              captured_still.stride, captured_still.is_bgr,
              &captured_still.exp_status);
        }

        // 2. Prepare Exif 2.3 metadata
        ExifMetadata exif;
        exif_metadata_init(&exif, camera_stream_get_model_name(camera),
                           captured_still.width, captured_still.height,
                           &captured_still.exp_status);

        // 3. Enqueue for background JPEG encoding & SD card write
        int jpeg_q = live_ui_get_jpeg_quality(&live_ui);
        if (!async_save_queue_push(&save_queue, filepath, captured_still.data,
                                   captured_still.size, captured_still.width,
                                   captured_still.height, captured_still.stride,
                                   captured_still.is_bgr, jpeg_q, &exif)) {
          // Fallback to synchronous save if background queue was unavailable
          async_save_queue_save_sync(
              filepath, captured_still.data, captured_still.width,
              captured_still.height, captured_still.stride,
              captured_still.is_bgr, jpeg_q, &exif);
          free(captured_still.data);
        }
      } else {
        free(captured_still.data);
      }
    }

    // Update playback/quick-review timers
    playback_manager_update(&playback_mgr, renderer);

    if (playback_manager_get_mode(&playback_mgr) != APP_MODE_LIVE) {
      playback_manager_render(&playback_mgr, renderer, cur_win_w, cur_win_h);
    } else {
      // 4. Retrieve latest camera frame and update GPU texture
      bool has_frame = camera_stream_get_latest_frame(camera, frame_buffer,
                                                      frame_size, &frame_seq);
      if (has_frame) {
        int stride = camera_stream_get_stride(camera);
        if (stride == 0) {
          stride = cam_width * 3;
        }
        SDL_UpdateTexture(camera_texture, NULL, frame_buffer, stride);
      }

      // 5. Render camera frame with aspect-ratio preserving viewport
      SDL_Rect win_bounds = {0, 0, cur_win_w, cur_win_h};
      SDL_Rect viewport_rect;
      ui_calc_aspect_fit_rect(cam_width, cam_height, &win_bounds,
                              &viewport_rect);
      live_ui_set_viewport(&live_ui, &viewport_rect);

      SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
      SDL_RenderClear(renderer);

      SDL_RenderCopy(renderer, camera_texture, NULL, &viewport_rect);

      // 6. Draw interactive touch/mouse Live UI, HUD
      // buttons, and popups
      CameraExposureStatus exp_status;
      camera_stream_get_exposure_status(camera, &exp_status);
      int pending_saves = async_save_queue_get_pending_count(&save_queue) +
                          (camera_stream_is_still_pending(camera) ? 1 : 0);
      live_ui_render(&live_ui, renderer, camera, &exp_status, pending_saves,
                     cur_win_w, cur_win_h);

      playback_manager_render_toast(&playback_mgr, renderer, cur_win_w,
                                    cur_win_h);
    }

    // 7. Present frame to physical display
    SDL_RenderPresent(renderer);

    // 8. Maintain ~30 FPS frame rate
    uint32_t elapsed = SDL_GetTicks() - frame_start;
    if (elapsed < target_frame_time_ms) {
      SDL_Delay(target_frame_time_ms - elapsed);
    }
  }

cleanup:
  // 9. Cleanup resources
  APP_LOG_INFO("%s: %d: 終了処理を実行中...", __FILE__, __LINE__);
  if (async_save_queue_get_pending_count(&save_queue) > 0) {
    APP_LOG_INFO("%s: %d: バックグラウンド保存キューの完了を待機中...",
                 __FILE__, __LINE__);
    async_save_queue_wait_idle(&save_queue);
  }
  async_save_queue_destroy(&save_queue);
  if (playback_inited) {
    playback_manager_destroy(&playback_mgr);
  }
  if (live_ui_inited) {
    live_ui_destroy(&live_ui);
  }
  free(frame_buffer);
  if (camera) {
    camera_stream_stop(camera);
    camera_stream_destroy(camera);
  }

  text_renderer_destroy();

  if (camera_texture) {
    SDL_DestroyTexture(camera_texture);
  }
  if (renderer) {
    SDL_DestroyRenderer(renderer);
  }
  if (window) {
    SDL_DestroyWindow(window);
  }
  if (ttf_inited) {
    TTF_Quit();
  }
  if (img_inited) {
    IMG_Quit();
  }
  if (sdl_inited) {
    SDL_Quit();
  }

  APP_LOG_INFO("%s: %d: アプリケーションを終了します。", __FILE__, __LINE__);

  return exit_code;
}
