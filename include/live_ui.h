#ifndef LIVE_UI_H
#define LIVE_UI_H

#include <stdbool.h>
#include <stdint.h>

#include <SDL2/SDL.h>

#include "async_save_queue.h"
#include "audio_beep.h"
#include "camera_stream.h"
#include "drive_controller.h"
#include "playback_manager.h"
#include "text_renderer.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Maximum number of option and sub-option hitboxes inside a Live View popup.
 */
#define LIVE_POPUP_MAX_OPTIONS 16
#define LIVE_POPUP_MAX_SUB_OPTIONS 8

/*
 * Active popup selector type in Live View mode.
 */
typedef enum LivePopupType {
  LIVE_POPUP_NONE = 0,
  LIVE_POPUP_SS = 1,
  LIVE_POPUP_ISO = 2,
  LIVE_POPUP_EV = 3,
  LIVE_POPUP_WB = 4,
  LIVE_POPUP_MET = 5,
  LIVE_POPUP_QUAL = 6,
  LIVE_POPUP_GRID = 7,
  LIVE_POPUP_ASPECT = 8,
  LIVE_POPUP_DRIVE = 9
} LivePopupType;

/*
 * Left-column Live View HUD parameter button indices.
 */
typedef enum LiveHudButtonId {
  LIVE_HUD_BTN_SS = 0,
  LIVE_HUD_BTN_ISO,
  LIVE_HUD_BTN_EV,
  LIVE_HUD_BTN_WB,
  LIVE_HUD_BTN_MET,
  LIVE_HUD_BTN_QUAL,
  LIVE_HUD_BTN_GRID,
  LIVE_HUD_BTN_ASPECT,
  LIVE_HUD_BTN_COUNT
} LiveHudButtonId;

/*
 * Composition guide grid modes for the Live View viewfinder.
 */
typedef enum LiveGridMode {
  LIVE_GRID_OFF = 0,         /* Grid hidden (default) */
  LIVE_GRID_THIRDS = 1,      /* Rule of Thirds (3x3) grid */
  LIVE_GRID_GOLDEN = 2,      /* Golden Ratio (Phi ~ 1:0.618:1) grid */
  LIVE_GRID_CROSSHAIR = 3,   /* Center crosshair reticle */
  LIVE_GRID_THIRDS_CROSS = 4 /* Rule of Thirds + Center crosshair */
} LiveGridMode;

/*
 * Aspect ratio mask & crop presets for Live View and still capture.
 */
typedef enum LiveAspectMask {
  LIVE_ASPECT_NATIVE = 0, /* Full sensor native aspect ratio (no mask/crop) */
  LIVE_ASPECT_16_9 = 1,   /* 16:9 widescreen */
  LIVE_ASPECT_4_3 = 2,    /* 4:3 standard */
  LIVE_ASPECT_3_2 = 3,    /* 3:2 35mm classic */
  LIVE_ASPECT_1_1 = 4     /* 1:1 square */
} LiveAspectMask;

/*
 * Confirmation dialog types for destructive Live View actions.
 */
typedef enum LiveConfirmDialogType {
  LIVE_CONFIRM_NONE = 0,
  LIVE_CONFIRM_QUIT = 1,
  LIVE_CONFIRM_RESET = 2
} LiveConfirmDialogType;

/*
 * Live View UI, exposure/WB/metering/quality controls, and touch/mouse state.
 */
typedef struct LiveUiController {
  /* Exposure, WB, Metering, JPEG quality, Grid & Aspect state indices */
  int ev_step_index; /* -9 (-3.0 EV) to +9 (+3.0 EV) in 1/3 EV increments */
  int iso_preset_index;
  int shutter_preset_index;
  int wb_preset_index;
  int wb_kelvin_value;
  bool awb_locked;
  int metering_preset_index;
  int quality_preset_index;
  int grid_mode_index;
  int aspect_mask_index;

  /* Drive shooting state machine & audio beep synthesizer */
  DriveController drive;
  AudioBeep audio;

  /* Application quit requested via UI Quit button */
  bool quit_requested;

  /* Pointer state */
  UiPointerState pointer;

  /* Touch AF target reticle state */
  bool af_box_visible;
  float af_box_norm_x;
  float af_box_norm_y;
  uint32_t af_box_start_ms;

  /* Shutter blackout feedback state */
  bool shutter_blackout_active;
  uint32_t shutter_blackout_start_ms;

  /* Confirmation modal dialog state */
  LiveConfirmDialogType confirm_dialog;
  SDL_Rect confirm_dlg_rect;
  SDL_Rect confirm_btn_ok;
  SDL_Rect confirm_btn_cancel;

  /* Active popup selector state */
  bool settings_visible;
  LivePopupType active_popup;
  SDL_Rect popup_panel_rect;
  SDL_Rect popup_btn_close;
  SDL_Rect popup_btn_minus;
  SDL_Rect popup_btn_plus;
  SDL_Rect popup_btn_reset;
  SDL_Rect popup_btn_toggle;
  SDL_Rect popup_sub_minus;
  SDL_Rect popup_sub_plus;
  SDL_Rect popup_sub_reset;
  SDL_Rect popup_sub_rects[LIVE_POPUP_MAX_SUB_OPTIONS];
  int popup_sub_count;
  SDL_Rect popup_opt_rects[LIVE_POPUP_MAX_OPTIONS];
  int popup_opt_count;

  /* Live View interactive button hitboxes */
  SDL_Rect top_btn_settings;
  SDL_Rect top_btn_drive;
  SDL_Rect top_btn_play;
  SDL_Rect top_btn_af;
  SDL_Rect top_btn_reset;
  SDL_Rect top_btn_quit;
  SDL_Rect btn_shutter;

  SDL_Rect hud_btn_rects[LIVE_HUD_BTN_COUNT];
  SDL_Rect bottom_status_rect;

  SDL_Rect viewport_rect;
  SDL_Rect active_frame_rect;
} LiveUiController;

/*
 * Initialize LiveUiController with default shooting parameters and UI state.
 */
void live_ui_init(LiveUiController *ui);

/*
 * Release resources (such as SDL audio device) owned by LiveUiController.
 */
void live_ui_destroy(LiveUiController *ui);

/*
 * Per-frame update for drive modes (self-timer countdown & beep, continuous
 * burst management, intervalometer scheduling, and AEB exposure sequencing).
 */
void live_ui_update(LiveUiController *ui, CameraStream *camera,
                    AsyncSaveQueue *save_queue);

/*
 * Notify LiveUiController that a still capture has completed.
 * Updates AEB / Interval / Burst state and returns true if Quick Review should
 * be displayed for this captured frame, or false if Quick Review should be
 * suppressed so continuous shooting can proceed.
 */
bool live_ui_on_still_captured(LiveUiController *ui, CameraStream *camera,
                               CameraCapturedStill *still);

/*
 * Print keyboard shortcut help banner to stdout.
 */
void live_ui_print_help(const CameraStream *camera);

/*
 * Return the currently selected JPEG encoding quality (1..100).
 */
int live_ui_get_jpeg_quality(const LiveUiController *ui);

/*
 * Crop a captured still frame in-place to match the currently selected aspect
 * ratio mask (no-op when LIVE_ASPECT_NATIVE is active).
 */
void live_ui_apply_aspect_crop(const LiveUiController *ui,
                               CameraCapturedStill *still);

/*
 * Return true if the user clicked the Quit button in the Live View UI.
 */
bool live_ui_is_quit_requested(const LiveUiController *ui);

/*
 * Render Live View overlays: Touch AF reticle, top action bar, right shutter &
 * AF/Play controls, left parameter column, and active parameter popup.
 */
void live_ui_render(LiveUiController *ui, SDL_Renderer *renderer,
                    CameraStream *camera, const CameraExposureStatus *status,
                    int pending_saves, int win_w, int win_h);

/*
 * Handle keyboard shortcuts when in APP_MODE_LIVE.
 * Returns true if the key event was handled.
 */
bool live_ui_handle_key(LiveUiController *ui, CameraStream *camera,
                        PlaybackManager *playback_mgr,
                        AsyncSaveQueue *save_queue, SDL_Renderer *renderer,
                        const SDL_KeyboardEvent *key_event);
bool live_ui_handle_key_up(LiveUiController *ui, CameraStream *camera,
                           const SDL_KeyboardEvent *key_event);

/*
 * Handle mouse/touch pointer press, move, release, and mouse wheel events
 * when in APP_MODE_LIVE.
 */
void live_ui_handle_pointer_down(LiveUiController *ui, CameraStream *camera,
                                 AsyncSaveQueue *save_queue, int x, int y,
                                 uint8_t button);
void live_ui_handle_pointer_move(LiveUiController *ui, int x, int y);
void live_ui_handle_pointer_up(LiveUiController *ui, CameraStream *camera,
                               PlaybackManager *playback_mgr,
                               AsyncSaveQueue *save_queue,
                               SDL_Renderer *renderer, int x, int y);
void live_ui_handle_wheel(LiveUiController *ui, CameraStream *camera,
                          int wheel_y, int pointer_x, int pointer_y);

/*
 * Pointer & viewport encapsulation helpers.
 */
void live_ui_clear_hover(LiveUiController *ui);
bool live_ui_is_pointer_down(const LiveUiController *ui);
bool live_ui_get_pointer_pos(const LiveUiController *ui, int *out_x,
                             int *out_y);
void live_ui_set_viewport(LiveUiController *ui, const SDL_Rect *viewport);

#ifdef __cplusplus
}
#endif

#endif /* LIVE_UI_H */
