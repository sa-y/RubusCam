#include "live_ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app_log.h"
#include "image_utils.h"
#include "text_renderer.h"

static const int ISO_PRESETS[] = {0, 100, 200, 400, 800, 1600, 3200};
static const int ISO_PRESET_COUNT =
    (int)(sizeof(ISO_PRESETS) / sizeof(ISO_PRESETS[0]));

typedef struct ShutterPreset {
  int32_t exposure_us;
  const char *label;
} ShutterPreset;

static const ShutterPreset SHUTTER_PRESETS[] = {
    {0, "Auto"},       {500, "1/2000s"},  {1000, "1/1000s"}, {2000, "1/500s"},
    {4000, "1/250s"},  {8000, "1/125s"},  {16667, "1/60s"},  {33333, "1/30s"},
    {66667, "1/15s"},  {125000, "1/8s"},  {250000, "1/4s"},  {500000, "1/2s"},
    {1000000, "1.0s"}, {2000000, "2.0s"},
};
static const int SHUTTER_PRESET_COUNT =
    (int)(sizeof(SHUTTER_PRESETS) / sizeof(SHUTTER_PRESETS[0]));

typedef struct JpegQualityPreset {
  int quality;
  const char *name;
  const char *hud_label;
} JpegQualityPreset;

static const JpegQualityPreset JPEG_QUALITY_PRESETS[] = {
    {98, "SuperFine (98%)", "SFine (98%)"},
    {90, "Fine (90%)", "Fine (90%)"},
    {80, "Normal (80%)", "Norm (80%)"},
};
static const int JPEG_QUALITY_PRESET_COUNT =
    (int)(sizeof(JPEG_QUALITY_PRESETS) / sizeof(JPEG_QUALITY_PRESETS[0]));

typedef struct WbPreset {
  CameraWbMode mode;
  const char *name;
  const char *ui_label;
} WbPreset;

static const WbPreset WB_PRESETS[] = {
    {CAMERA_WB_MODE_AUTO, "Auto (AWB)", "AWB"},
    {CAMERA_WB_MODE_DAYLIGHT, "Daylight (晴天 ~5500K)", "Daylight"},
    {CAMERA_WB_MODE_CLOUDY, "Cloudy (曇天 ~6500K)", "Cloudy"},
    {CAMERA_WB_MODE_SHADE, "Shade (日陰 ~7500K)", "Shade"},
    {CAMERA_WB_MODE_TUNGSTEN, "Tungsten (白熱灯 ~2800K)", "Tungsten"},
    {CAMERA_WB_MODE_FLUORESCENT, "Fluorescent (蛍光灯 ~4000K)", "Fluoresc"},
    {CAMERA_WB_MODE_KELVIN, "Manual K (色温度指定)", "Manual K"},
};
static const int WB_PRESET_COUNT =
    (int)(sizeof(WB_PRESETS) / sizeof(WB_PRESETS[0]));

typedef struct MeteringPreset {
  CameraMeteringMode mode;
  const char *name;
  const char *ui_label;
} MeteringPreset;

static const MeteringPreset METERING_PRESETS[] = {
    {CAMERA_METERING_MATRIX, "Matrix (評価測光)", "Matrix"},
    {CAMERA_METERING_CENTRE_WEIGHTED, "CenterWeighted (中央重点測光)",
     "Center"},
    {CAMERA_METERING_SPOT, "Spot (スポット測光)", "Spot"},
};
static const int METERING_PRESET_COUNT =
    (int)(sizeof(METERING_PRESETS) / sizeof(METERING_PRESETS[0]));

typedef struct GridPreset {
  LiveGridMode mode;
  const char *name;
  const char *hud_label;
  const char *popup_label;
} GridPreset;

static const GridPreset GRID_PRESETS[] = {
    {LIVE_GRID_OFF, "Off (非表示)", "Off", "Off"},
    {LIVE_GRID_THIRDS, "Rule of Thirds (三分割グリッド)", "3x3",
     "3x3 (Thirds)"},
    {LIVE_GRID_GOLDEN, "Golden Ratio (黄金比グリッド)", "Golden",
     "Phi (Golden)"},
    {LIVE_GRID_CROSSHAIR, "Center Crosshair (十字センターマーク)", "Cross",
     "Cross (+)"},
    {LIVE_GRID_THIRDS_CROSS, "3x3 + Crosshair (三分割 + 十字マーク)",
     "3x3+Cross", "3x3 + Cross"},
};
static const int GRID_PRESET_COUNT =
    (int)(sizeof(GRID_PRESETS) / sizeof(GRID_PRESETS[0]));

typedef struct AspectPreset {
  LiveAspectMask mask;
  int aspect_w;
  int aspect_h;
  const char *name;
  const char *hud_label;
  const char *popup_label;
} AspectPreset;

static const AspectPreset ASPECT_PRESETS[] = {
    {LIVE_ASPECT_NATIVE, 0, 0, "Native (センサー全域)", "Native",
     "Native (Full)"},
    {LIVE_ASPECT_16_9, 16, 9, "16:9 (ワイド)", "16:9", "16:9"},
    {LIVE_ASPECT_4_3, 4, 3, "4:3 (スタンダード)", "4:3", "4:3"},
    {LIVE_ASPECT_3_2, 3, 2, "3:2 (35mmフィルム比)", "3:2", "3:2"},
    {LIVE_ASPECT_1_1, 1, 1, "1:1 (スクエア)", "1:1", "1:1"},
};
static const int ASPECT_PRESET_COUNT =
    (int)(sizeof(ASPECT_PRESETS) / sizeof(ASPECT_PRESETS[0]));

static const int EV_QUICK_STEPS[] = {-6, -3, 0, 3, 6};
static const int EV_QUICK_STEP_COUNT =
    (int)(sizeof(EV_QUICK_STEPS) / sizeof(EV_QUICK_STEPS[0]));

static const int KELVIN_QUICK_PRESETS[] = {2800, 4000, 5500, 6500, 8000};
static const int KELVIN_QUICK_PRESET_COUNT =
    (int)(sizeof(KELVIN_QUICK_PRESETS) / sizeof(KELVIN_QUICK_PRESETS[0]));

static int wrap_index(int idx, int count) {
  if (count <= 0) {
    return 0;
  }
  return (idx % count + count) % count;
}

static bool live_btn_hovered(const LiveUiController *ui, const SDL_Rect *r) {
  return ui && ui_pointer_hovered(&ui->pointer, r);
}

static bool live_btn_pressed(const LiveUiController *ui, const SDL_Rect *r) {
  return ui && ui_pointer_pressed(&ui->pointer, r);
}

static bool live_ui_cancel_active_drive(LiveUiController *ui,
                                        CameraStream *camera) {
  if (!ui) {
    return false;
  }
  return drive_controller_cancel(&ui->drive, camera, &ui->audio,
                                 &ui->ev_step_index);
}

/* --------------------------------------------------------------------------
 * Parameter setters
 * -------------------------------------------------------------------------- */

static void live_ui_step_ev(LiveUiController *ui, CameraStream *camera,
                            int delta) {
  int next = ui->ev_step_index + delta;
  if (next < -9) {
    next = -9;
  } else if (next > 9) {
    next = 9;
  }
  ui->ev_step_index = next;
  float ev = (float)ui->ev_step_index / 3.0f;
  camera_stream_set_ev(camera, ev);
  APP_LOG_INFO("[-] 露出補正 (EV): %+.2f EV", ev);
}

static void live_ui_set_iso_index(LiveUiController *ui, CameraStream *camera,
                                  int idx) {
  ui->iso_preset_index = wrap_index(idx, ISO_PRESET_COUNT);
  int iso = ISO_PRESETS[ui->iso_preset_index];
  camera_stream_set_iso(camera, iso);
  if (iso == 0) {
    APP_LOG_INFO("[-] ISO感度: Auto");
  } else {
    APP_LOG_INFO("[-] ISO感度: %d (手動)", iso);
  }
}

static void live_ui_set_shutter_index(LiveUiController *ui,
                                      CameraStream *camera, int idx) {
  ui->shutter_preset_index = wrap_index(idx, SHUTTER_PRESET_COUNT);
  int32_t shutter_us = SHUTTER_PRESETS[ui->shutter_preset_index].exposure_us;
  camera_stream_set_shutter_speed(camera, shutter_us);
  APP_LOG_INFO("[-] シャッタースピード: %s",
               SHUTTER_PRESETS[ui->shutter_preset_index].label);
}

static void live_ui_set_wb_index(LiveUiController *ui, CameraStream *camera,
                                 int idx) {
  ui->wb_preset_index = wrap_index(idx, WB_PRESET_COUNT);
  ui->awb_locked = false;
  CameraWbMode wb_mode = WB_PRESETS[ui->wb_preset_index].mode;
  if (wb_mode == CAMERA_WB_MODE_KELVIN) {
    camera_stream_set_wb_kelvin(camera, ui->wb_kelvin_value);
    APP_LOG_INFO("[-] ホワイトバランス: %s (%dK)",
                 WB_PRESETS[ui->wb_preset_index].name, ui->wb_kelvin_value);
  } else {
    camera_stream_set_wb_mode(camera, wb_mode);
    APP_LOG_INFO("[-] ホワイトバランス: %s", WB_PRESETS[ui->wb_preset_index].name);
  }
}

static void live_ui_set_kelvin(LiveUiController *ui, CameraStream *camera,
                               int kelvin) {
  if (kelvin < 2500) {
    kelvin = 2500;
  } else if (kelvin > 10000) {
    kelvin = 10000;
  }
  ui->wb_kelvin_value = kelvin;
  ui->wb_preset_index = WB_PRESET_COUNT - 1; /* CAMERA_WB_MODE_KELVIN */
  ui->awb_locked = false;
  camera_stream_set_wb_kelvin(camera, ui->wb_kelvin_value);
  APP_LOG_INFO("[-] 色温度手動指定 (WB Kelvin): %dK", ui->wb_kelvin_value);
}

static void live_ui_toggle_awb_lock(LiveUiController *ui,
                                    CameraStream *camera) {
  ui->awb_locked = !ui->awb_locked;
  camera_stream_set_awb_lock(camera, ui->awb_locked);
  APP_LOG_INFO("[-] AWBロック: %s",
               ui->awb_locked ? "ON (現在の色合いで固定)" : "OFF (解除)");
}

static void live_ui_set_metering_index(LiveUiController *ui,
                                       CameraStream *camera, int idx) {
  ui->metering_preset_index = wrap_index(idx, METERING_PRESET_COUNT);
  CameraMeteringMode met_mode =
      METERING_PRESETS[ui->metering_preset_index].mode;
  camera_stream_set_metering_mode(camera, met_mode);
  APP_LOG_INFO("[-] 測光モード: %s",
               METERING_PRESETS[ui->metering_preset_index].name);
}

static void live_ui_set_quality_index(LiveUiController *ui, int idx) {
  ui->quality_preset_index = wrap_index(idx, JPEG_QUALITY_PRESET_COUNT);
  APP_LOG_INFO("[-] JPEG保存画質: %s",
               JPEG_QUALITY_PRESETS[ui->quality_preset_index].name);
}

static void live_ui_set_grid_index(LiveUiController *ui, int idx) {
  ui->grid_mode_index = wrap_index(idx, GRID_PRESET_COUNT);
  APP_LOG_INFO("[-] 構図ガイドグリッド: %s",
               GRID_PRESETS[ui->grid_mode_index].name);
}

static void live_ui_set_aspect_index(LiveUiController *ui, int idx) {
  ui->aspect_mask_index = wrap_index(idx, ASPECT_PRESET_COUNT);
  APP_LOG_INFO("[-] アスペクト比マスク (撮影クロップ連動): %s",
               ASPECT_PRESETS[ui->aspect_mask_index].name);
}

static void live_ui_set_drive_index(LiveUiController *ui, CameraStream *camera,
                                    int idx) {
  drive_controller_set_mode_index(&ui->drive, camera, &ui->audio,
                                  &ui->ev_step_index, idx);
}

static void live_ui_reset_all(LiveUiController *ui, CameraStream *camera) {
  drive_controller_reset(&ui->drive, camera, &ui->audio, &ui->ev_step_index);
  ui->ev_step_index = 0;
  ui->iso_preset_index = 0;
  ui->shutter_preset_index = 0;
  ui->wb_preset_index = 0;
  ui->wb_kelvin_value = 5500;
  ui->awb_locked = false;
  ui->metering_preset_index = 0;
  ui->quality_preset_index = 1;
  ui->grid_mode_index = 0;
  ui->aspect_mask_index = 0;
  ui->active_popup = LIVE_POPUP_NONE;
  ui->af_box_visible = false;
  camera_stream_set_ev(camera, 0.0f);
  camera_stream_set_iso(camera, 0);
  camera_stream_set_shutter_speed(camera, 0);
  camera_stream_set_wb_mode(camera, CAMERA_WB_MODE_AUTO);
  camera_stream_set_awb_lock(camera, false);
  camera_stream_set_metering_mode(camera, CAMERA_METERING_MATRIX);
  if (camera_stream_is_af_supported(camera)) {
    camera_stream_trigger_af(camera);
  }
  APP_LOG_INFO("[-] 露出・WB・測光・画質・構図・ドライブ設定をリセットしました "
               "(EV: 0.0, ISO: Auto, SS: Auto, WB: Auto, Met: Matrix, JPG: %s, "
               "Grid: Off, Aspect: Native, Drive: Single)",
               JPEG_QUALITY_PRESETS[ui->quality_preset_index].name);
}

static void trigger_shutter_blackout(LiveUiController *ui) {
  if (!ui) {
    return;
  }
  ui->shutter_blackout_active = true;
  ui->shutter_blackout_start_ms = SDL_GetTicks();
}

static void live_ui_request_shutter(LiveUiController *ui, CameraStream *camera,
                                    AsyncSaveQueue *save_queue) {
  bool was_pending = camera_stream_is_still_pending(camera);
  LiveDriveMode dmode = drive_controller_get_mode(&ui->drive);
  drive_controller_request_shutter(&ui->drive, camera, save_queue, &ui->audio,
                                   &ui->ev_step_index);
  if (!was_pending && dmode == LIVE_DRIVE_SINGLE &&
      camera_stream_is_still_pending(camera)) {
    trigger_shutter_blackout(ui);
  }
}

static void live_ui_trigger_af_at(LiveUiController *ui, CameraStream *camera,
                                  float norm_x, float norm_y) {
  if (!camera_stream_is_af_supported(camera)) {
    return;
  }
  if (norm_x < 0.0f || norm_y < 0.0f) {
    ui->af_box_norm_x = 0.5f;
    ui->af_box_norm_y = 0.5f;
    camera_stream_trigger_af(camera);
  } else {
    ui->af_box_norm_x = norm_x;
    ui->af_box_norm_y = norm_y;
    camera_stream_trigger_touch_af(camera, norm_x, norm_y);
  }
  ui->af_box_visible = true;
  ui->af_box_start_ms = SDL_GetTicks();
}

static void toggle_popup(LiveUiController *ui, LivePopupType type) {
  if (ui->active_popup == type) {
    ui->active_popup = LIVE_POPUP_NONE;
  } else {
    ui->active_popup = type;
  }
}

/* --------------------------------------------------------------------------
 * Table-driven Left-Column HUD Button Specifications
 * -------------------------------------------------------------------------- */

typedef struct LiveHudButtonSpec {
  LiveHudButtonId id;
  LivePopupType popup_type;
  void (*format_label)(const LiveUiController *ui,
                       const CameraExposureStatus *status, char *buf,
                       size_t buf_size);
  bool (*is_accent)(const LiveUiController *ui,
                    const CameraExposureStatus *status);
  void (*on_click)(LiveUiController *ui, CameraStream *camera);
  void (*on_step)(LiveUiController *ui, CameraStream *camera, int dir);
} LiveHudButtonSpec;

static void hud_fmt_ss(const LiveUiController *ui,
                       const CameraExposureStatus *status, char *buf,
                       size_t buf_size) {
  (void)ui;
  if (status->shutter_us_setting > 0) {
    char m_ss[24];
    ui_format_shutter_speed(status->shutter_us_setting, m_ss, sizeof(m_ss));
    snprintf(buf, buf_size, "SS:%s[M]", m_ss);
  } else {
    char a_ss[24];
    ui_format_shutter_speed(status->actual_exposure_us, a_ss, sizeof(a_ss));
    snprintf(buf, buf_size, "SS:Auto(%s)", a_ss);
  }
}

static bool hud_accent_ss(const LiveUiController *ui,
                          const CameraExposureStatus *status) {
  (void)ui;
  return status->shutter_us_setting > 0;
}

static void hud_step_ss(LiveUiController *ui, CameraStream *camera, int dir) {
  live_ui_set_shutter_index(ui, camera, ui->shutter_preset_index + dir);
}

static void hud_fmt_iso(const LiveUiController *ui,
                        const CameraExposureStatus *status, char *buf,
                        size_t buf_size) {
  (void)ui;
  if (status->iso_setting > 0) {
    snprintf(buf, buf_size, "ISO:%d[M]", status->iso_setting);
  } else {
    int actual_iso = (int)(status->actual_analogue_gain * 100.0f + 0.5f);
    if (actual_iso < 100) {
      actual_iso = 100;
    }
    actual_iso = ((actual_iso + 5) / 10) * 10;
    snprintf(buf, buf_size, "ISO:Auto(%d)", actual_iso);
  }
}

static bool hud_accent_iso(const LiveUiController *ui,
                           const CameraExposureStatus *status) {
  (void)ui;
  return status->iso_setting > 0;
}

static void hud_step_iso(LiveUiController *ui, CameraStream *camera, int dir) {
  live_ui_set_iso_index(ui, camera, ui->iso_preset_index + dir);
}

static void hud_fmt_ev(const LiveUiController *ui,
                       const CameraExposureStatus *status, char *buf,
                       size_t buf_size) {
  (void)ui;
  snprintf(buf, buf_size, "EV:%+.1f", status->ev_compensation);
}

static bool hud_accent_ev(const LiveUiController *ui,
                          const CameraExposureStatus *status) {
  (void)status;
  return ui->ev_step_index != 0;
}

static void hud_step_ev(LiveUiController *ui, CameraStream *camera, int dir) {
  live_ui_step_ev(ui, camera, dir);
}

static void hud_fmt_wb(const LiveUiController *ui,
                       const CameraExposureStatus *status, char *buf,
                       size_t buf_size) {
  int actual_k = (status->actual_colour_temp_k > 0)
                     ? ((status->actual_colour_temp_k + 50) / 100) * 100
                     : 5500;
  if (ui->awb_locked) {
    snprintf(buf, buf_size, "WB:LOCK(%dK)", actual_k);
  } else if (WB_PRESETS[ui->wb_preset_index].mode == CAMERA_WB_MODE_KELVIN) {
    snprintf(buf, buf_size, "WB:%dK[M]", ui->wb_kelvin_value);
  } else if (WB_PRESETS[ui->wb_preset_index].mode == CAMERA_WB_MODE_AUTO) {
    snprintf(buf, buf_size, "WB:AWB(%dK)", actual_k);
  } else {
    snprintf(buf, buf_size, "WB:%s", WB_PRESETS[ui->wb_preset_index].ui_label);
  }
}

static bool hud_accent_wb(const LiveUiController *ui,
                          const CameraExposureStatus *status) {
  (void)status;
  return ui->awb_locked || ui->wb_preset_index != 0;
}

static void hud_step_wb(LiveUiController *ui, CameraStream *camera, int dir) {
  live_ui_set_wb_index(ui, camera, ui->wb_preset_index + dir);
}

static void hud_fmt_met(const LiveUiController *ui,
                        const CameraExposureStatus *status, char *buf,
                        size_t buf_size) {
  (void)status;
  snprintf(buf, buf_size, "Met:%s",
           METERING_PRESETS[ui->metering_preset_index].ui_label);
}

static bool hud_accent_met(const LiveUiController *ui,
                           const CameraExposureStatus *status) {
  (void)status;
  return ui->metering_preset_index != 0;
}

static void hud_step_met(LiveUiController *ui, CameraStream *camera, int dir) {
  live_ui_set_metering_index(ui, camera, ui->metering_preset_index + dir);
}

static void hud_fmt_qual(const LiveUiController *ui,
                         const CameraExposureStatus *status, char *buf,
                         size_t buf_size) {
  (void)status;
  snprintf(buf, buf_size, "JPG:%s",
           JPEG_QUALITY_PRESETS[ui->quality_preset_index].hud_label);
}

static void hud_step_qual(LiveUiController *ui, CameraStream *camera, int dir) {
  (void)camera;
  live_ui_set_quality_index(ui, ui->quality_preset_index + dir);
}

static void hud_fmt_grid(const LiveUiController *ui,
                         const CameraExposureStatus *status, char *buf,
                         size_t buf_size) {
  (void)status;
  snprintf(buf, buf_size, "Grid:%s", GRID_PRESETS[ui->grid_mode_index].hud_label);
}

static bool hud_accent_grid(const LiveUiController *ui,
                            const CameraExposureStatus *status) {
  (void)status;
  return ui->grid_mode_index != 0;
}

static void hud_step_grid(LiveUiController *ui, CameraStream *camera, int dir) {
  (void)camera;
  live_ui_set_grid_index(ui, ui->grid_mode_index + dir);
}

static void hud_fmt_aspect(const LiveUiController *ui,
                           const CameraExposureStatus *status, char *buf,
                           size_t buf_size) {
  (void)status;
  snprintf(buf, buf_size, "Aspect:%s",
           ASPECT_PRESETS[ui->aspect_mask_index].hud_label);
}

static bool hud_accent_aspect(const LiveUiController *ui,
                              const CameraExposureStatus *status) {
  (void)status;
  return ui->aspect_mask_index != 0;
}

static void hud_step_aspect(LiveUiController *ui, CameraStream *camera,
                            int dir) {
  (void)camera;
  live_ui_set_aspect_index(ui, ui->aspect_mask_index + dir);
}

static const LiveHudButtonSpec HUD_BUTTON_SPECS[LIVE_HUD_BTN_COUNT] = {
    {LIVE_HUD_BTN_SS, LIVE_POPUP_SS, hud_fmt_ss, hud_accent_ss, NULL,
     hud_step_ss},
    {LIVE_HUD_BTN_ISO, LIVE_POPUP_ISO, hud_fmt_iso, hud_accent_iso, NULL,
     hud_step_iso},
    {LIVE_HUD_BTN_EV, LIVE_POPUP_EV, hud_fmt_ev, hud_accent_ev, NULL,
     hud_step_ev},
    {LIVE_HUD_BTN_WB, LIVE_POPUP_WB, hud_fmt_wb, hud_accent_wb, NULL,
     hud_step_wb},
    {LIVE_HUD_BTN_MET, LIVE_POPUP_MET, hud_fmt_met, hud_accent_met, NULL,
     hud_step_met},
    {LIVE_HUD_BTN_QUAL, LIVE_POPUP_QUAL, hud_fmt_qual, NULL, NULL,
     hud_step_qual},
    {LIVE_HUD_BTN_GRID, LIVE_POPUP_GRID, hud_fmt_grid, hud_accent_grid, NULL,
     hud_step_grid},
    {LIVE_HUD_BTN_ASPECT, LIVE_POPUP_ASPECT, hud_fmt_aspect, hud_accent_aspect,
     NULL, hud_step_aspect},
};

/* --------------------------------------------------------------------------
 * Overlays: Aspect Mask, Composition Grid, Touch AF Reticle, Drive Status
 * -------------------------------------------------------------------------- */

static void render_aspect_mask(SDL_Renderer *renderer, LiveUiController *ui) {
  if (!renderer || !ui) {
    return;
  }

  ui->active_frame_rect = ui->viewport_rect;
  if (ui->viewport_rect.w <= 0 || ui->viewport_rect.h <= 0 ||
      ui->aspect_mask_index <= 0 ||
      ui->aspect_mask_index >= ASPECT_PRESET_COUNT) {
    return;
  }

  int aspect_w = ASPECT_PRESETS[ui->aspect_mask_index].aspect_w;
  int aspect_h = ASPECT_PRESETS[ui->aspect_mask_index].aspect_h;
  if (aspect_w <= 0 || aspect_h <= 0) {
    return;
  }

  ui_calc_aspect_fit_rect(aspect_w, aspect_h, &ui->viewport_rect,
                          &ui->active_frame_rect);

  const SDL_Rect *vp = &ui->viewport_rect;
  const SDL_Rect *af = &ui->active_frame_rect;

  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SDL_SetRenderDrawColor(renderer, 0, 0, 0, 175);

  /* Top letterbox bar */
  if (af->y > vp->y) {
    SDL_Rect top_bar = {vp->x, vp->y, vp->w, af->y - vp->y};
    SDL_RenderFillRect(renderer, &top_bar);
  }
  /* Bottom letterbox bar */
  int af_bottom = af->y + af->h;
  int vp_bottom = vp->y + vp->h;
  if (af_bottom < vp_bottom) {
    SDL_Rect bot_bar = {vp->x, af_bottom, vp->w, vp_bottom - af_bottom};
    SDL_RenderFillRect(renderer, &bot_bar);
  }
  /* Left pillarbox bar */
  if (af->x > vp->x) {
    SDL_Rect left_bar = {vp->x, af->y, af->x - vp->x, af->h};
    SDL_RenderFillRect(renderer, &left_bar);
  }
  /* Right pillarbox bar */
  int af_right = af->x + af->w;
  int vp_right = vp->x + vp->w;
  if (af_right < vp_right) {
    SDL_Rect right_bar = {af_right, af->y, vp_right - af_right, af->h};
    SDL_RenderFillRect(renderer, &right_bar);
  }

  /* Subtle frame border around active aspect area */
  SDL_SetRenderDrawColor(renderer, 200, 220, 240, 150);
  SDL_RenderDrawRect(renderer, af);
}

static void draw_guide_line(SDL_Renderer *renderer, int x1, int y1, int x2,
                            int y2, SDL_Color fg) {
  int sx_off = (x1 == x2) ? 1 : 0;
  int sy_off = (y1 == y2) ? 1 : ((x1 != x2) ? 1 : 0);
  SDL_SetRenderDrawColor(renderer, 0, 0, 0, 145);
  SDL_RenderDrawLine(renderer, x1 + sx_off, y1 + sy_off, x2 + sx_off,
                     y2 + sy_off);
  SDL_SetRenderDrawColor(renderer, fg.r, fg.g, fg.b, fg.a);
  SDL_RenderDrawLine(renderer, x1, y1, x2, y2);
}

static void render_composition_grid(SDL_Renderer *renderer,
                                    const LiveUiController *ui) {
  if (!renderer || !ui || ui->grid_mode_index <= 0 ||
      ui->grid_mode_index >= GRID_PRESET_COUNT) {
    return;
  }

  const SDL_Rect *frame = (ui->active_frame_rect.w > 0 &&
                           ui->active_frame_rect.h > 0)
                              ? &ui->active_frame_rect
                              : &ui->viewport_rect;
  if (frame->w <= 8 || frame->h <= 8) {
    return;
  }

  LiveGridMode mode = GRID_PRESETS[ui->grid_mode_index].mode;
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);

  if (mode == LIVE_GRID_THIRDS || mode == LIVE_GRID_THIRDS_CROSS) {
    SDL_Color fg = {255, 255, 255, 175};
    int x1 = frame->x + frame->w / 3;
    int x2 = frame->x + (frame->w * 2) / 3;
    int y1 = frame->y + frame->h / 3;
    int y2 = frame->y + (frame->h * 2) / 3;

    draw_guide_line(renderer, x1, frame->y, x1, frame->y + frame->h - 1, fg);
    draw_guide_line(renderer, x2, frame->y, x2, frame->y + frame->h - 1, fg);
    draw_guide_line(renderer, frame->x, y1, frame->x + frame->w - 1, y1, fg);
    draw_guide_line(renderer, frame->x, y2, frame->x + frame->w - 1, y2, fg);
  } else if (mode == LIVE_GRID_GOLDEN) {
    /* Golden ratio conjugate: 1 / (1 + phi) ~= 0.381966f, phi / (1 + phi) ~=
     * 0.618034f */
    SDL_Color fg = {255, 225, 130, 185};
    int x1 = frame->x + (int)((float)frame->w * 0.381966f + 0.5f);
    int x2 = frame->x + (int)((float)frame->w * 0.618034f + 0.5f);
    int y1 = frame->y + (int)((float)frame->h * 0.381966f + 0.5f);
    int y2 = frame->y + (int)((float)frame->h * 0.618034f + 0.5f);

    draw_guide_line(renderer, x1, frame->y, x1, frame->y + frame->h - 1, fg);
    draw_guide_line(renderer, x2, frame->y, x2, frame->y + frame->h - 1, fg);
    draw_guide_line(renderer, frame->x, y1, frame->x + frame->w - 1, y1, fg);
    draw_guide_line(renderer, frame->x, y2, frame->x + frame->w - 1, y2, fg);
  }

  if (mode == LIVE_GRID_CROSSHAIR || mode == LIVE_GRID_THIRDS_CROSS) {
    SDL_Color fg = {255, 255, 255, 215};
    int cx = frame->x + frame->w / 2;
    int cy = frame->y + frame->h / 2;
    int arm = 24;
    int gap = 6;

    draw_guide_line(renderer, cx - arm, cy, cx - gap, cy, fg);
    draw_guide_line(renderer, cx + gap, cy, cx + arm, cy, fg);
    draw_guide_line(renderer, cx, cy - arm, cx, cy - gap, fg);
    draw_guide_line(renderer, cx, cy + gap, cx, cy + arm, fg);

    /* Center point tick */
    draw_guide_line(renderer, cx - 1, cy, cx + 1, cy, fg);
    draw_guide_line(renderer, cx, cy - 1, cx, cy + 1, fg);
  }
}

static void render_shutter_blackout(SDL_Renderer *renderer,
                                    LiveUiController *ui) {
  if (!renderer || !ui || !ui->shutter_blackout_active) {
    return;
  }

  const uint32_t SHUTTER_BLACKOUT_DURATION_MS = 90U;
  const uint32_t SHUTTER_BLACKOUT_HOLD_MS = 45U;
  uint32_t elapsed = SDL_GetTicks() - ui->shutter_blackout_start_ms;
  if (elapsed >= SHUTTER_BLACKOUT_DURATION_MS) {
    ui->shutter_blackout_active = false;
    return;
  }

  Uint8 alpha = 235;
  if (elapsed > SHUTTER_BLACKOUT_HOLD_MS) {
    uint32_t rem = SHUTTER_BLACKOUT_DURATION_MS - elapsed;
    uint32_t fade_dur = SHUTTER_BLACKOUT_DURATION_MS - SHUTTER_BLACKOUT_HOLD_MS;
    alpha = (Uint8)((235U * rem) / fade_dur);
  }

  const SDL_Rect *frame = (ui->active_frame_rect.w > 0 &&
                           ui->active_frame_rect.h > 0)
                              ? &ui->active_frame_rect
                              : &ui->viewport_rect;
  if (frame->w <= 0 || frame->h <= 0) {
    return;
  }

  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SDL_SetRenderDrawColor(renderer, 0, 0, 0, alpha);
  SDL_RenderFillRect(renderer, frame);
}

static void render_af_reticle(SDL_Renderer *renderer, LiveUiController *ui,
                              CameraStream *camera) {
  if (!ui || !ui->af_box_visible || !camera_stream_is_af_supported(camera)) {
    return;
  }

  uint32_t now = SDL_GetTicks();
  CameraAfStatus af_st = camera_stream_get_af_status(camera);
  uint32_t timeout_ms = (af_st == CAMERA_AF_STATUS_SCANNING) ? 2800U : 1600U;
  if (SDL_TICKS_PASSED(now, ui->af_box_start_ms + timeout_ms)) {
    ui->af_box_visible = false;
    return;
  }

  int box_w = 76;
  int box_h = 76;
  int cx = ui->viewport_rect.x +
           (int)(ui->af_box_norm_x * (float)ui->viewport_rect.w);
  int cy = ui->viewport_rect.y +
           (int)(ui->af_box_norm_y * (float)ui->viewport_rect.h);
  SDL_Rect box = {cx - box_w / 2, cy - box_h / 2, box_w, box_h};

  SDL_Color col = {255, 220, 40, 240}; /* Yellow: Scanning */
  if (af_st == CAMERA_AF_STATUS_FOCUSED) {
    col = (SDL_Color){60, 250, 100, 245}; /* Green: Focused */
  } else if (af_st == CAMERA_AF_STATUS_FAILED) {
    col = (SDL_Color){255, 70, 70, 245}; /* Red: Failed */
  }

  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SDL_SetRenderDrawColor(renderer, col.r, col.g, col.b, col.a);
  for (int i = 0; i < 2; ++i) {
    SDL_Rect r = {box.x - i, box.y - i, box.w + i * 2, box.h + i * 2};
    SDL_RenderDrawRect(renderer, &r);
  }

  /* Center crosshair ticks */
  SDL_RenderDrawLine(renderer, cx - 8, cy, cx + 8, cy);
  SDL_RenderDrawLine(renderer, cx, cy - 8, cx, cy + 8);
}

static void render_drive_status_overlay(SDL_Renderer *renderer,
                                        const LiveUiController *ui) {
  if (!renderer || !ui) {
    return;
  }

  const DriveController *dc = &ui->drive;
  const SDL_Rect *frame = (ui->active_frame_rect.w > 0 &&
                           ui->active_frame_rect.h > 0)
                              ? &ui->active_frame_rect
                              : &ui->viewport_rect;
  if (frame->w <= 0 || frame->h <= 0) {
    return;
  }

  uint32_t now = SDL_GetTicks();

  /* 1. Self-Timer Countdown Center Overlay */
  if (dc->timer_active) {
    uint32_t elapsed = now - dc->timer_start_ms;
    uint32_t rem_ms =
        (elapsed < dc->timer_duration_ms) ? (dc->timer_duration_ms - elapsed) : 0;
    uint32_t rem_sec = (rem_ms + 999U) / 1000U;
    if (rem_sec < 1U) {
      rem_sec = 1U;
    }

    int box_w = 240;
    int box_h = 112;
    int cx = frame->x + frame->w / 2;
    int cy = frame->y + frame->h / 2;
    SDL_Rect panel = {cx - box_w / 2, cy - box_h / 2, box_w, box_h};

    bool fast_blink = (rem_ms <= 2000U) && (((now / 125U) & 1U) != 0U);
    SDL_Color bg = {12, 16, 24, 225};
    SDL_Color bd = fast_blink ? (SDL_Color){255, 75, 75, 255}
                              : (SDL_Color){255, 210, 60, 240};
    text_renderer_draw_panel(renderer, &panel, bg, bd);

    /* Simulated tally LED indicator dot */
    SDL_Rect led_rect = {panel.x + 16, panel.y + 14, 12, 12};
    bool led_on = (rem_ms <= 2000U) ? (((now / 125U) & 1U) == 0U)
                                    : (((now / 500U) & 1U) == 0U);
    SDL_SetRenderDrawColor(renderer, led_on ? 255 : 90, led_on ? 50 : 30,
                           led_on ? 50 : 30, 255);
    SDL_RenderFillRect(renderer, &led_rect);

    char hdr[48];
    snprintf(hdr, sizeof(hdr), "SELF-TIMER (%us)", dc->timer_duration_ms / 1000U);
    SDL_Color hdr_col = {255, 225, 120, 255};
    text_renderer_draw_text(renderer, hdr, panel.x + 36, panel.y + 10, hdr_col,
                            NULL, NULL);

    char count_str[64];
    snprintf(count_str, sizeof(count_str), ">>>  %u s  <<<", rem_sec);
    int tw = 0;
    int th = 0;
    text_renderer_measure_text(count_str, &tw, &th);
    SDL_Color num_col = fast_blink ? (SDL_Color){255, 110, 110, 255}
                                   : (SDL_Color){255, 255, 255, 255};
    text_renderer_draw_text(renderer, count_str, panel.x + (box_w - tw) / 2,
                            panel.y + 42, num_col, NULL, NULL);

    /* Progress bar inside countdown panel */
    int bar_margin = 18;
    int bar_w = box_w - bar_margin * 2;
    int bar_h = 12;
    SDL_Rect bar_bg = {panel.x + bar_margin, panel.y + box_h - 26, bar_w,
                       bar_h};
    SDL_SetRenderDrawColor(renderer, 40, 48, 62, 230);
    SDL_RenderFillRect(renderer, &bar_bg);

    float ratio = (dc->timer_duration_ms > 0)
                      ? ((float)rem_ms / (float)dc->timer_duration_ms)
                      : 0.0f;
    if (ratio < 0.0f) {
      ratio = 0.0f;
    } else if (ratio > 1.0f) {
      ratio = 1.0f;
    }
    int fill_w = (int)((float)bar_w * ratio + 0.5f);
    if (fill_w > 0) {
      SDL_Rect bar_fg = {bar_bg.x, bar_bg.y, fill_w, bar_h};
      SDL_SetRenderDrawColor(renderer, bd.r, bd.g, bd.b, 240);
      SDL_RenderFillRect(renderer, &bar_fg);
    }
    SDL_SetRenderDrawColor(renderer, 180, 195, 215, 180);
    SDL_RenderDrawRect(renderer, &bar_bg);
  }

  /* 2. Active Burst / Interval / AEB Banner at Top-Center of Frame */
  char status_msg[96];
  status_msg[0] = '\0';
  SDL_Color fg = {255, 255, 255, 255};
  SDL_Color bg = {18, 24, 34, 230};
  SDL_Color bd = {90, 220, 255, 245};

  if (dc->burst_active) {
    snprintf(status_msg, sizeof(status_msg), "BURST SHOOTING: %d shots",
             dc->burst_shot_count);
    fg = (SDL_Color){255, 240, 240, 255};
    bg = (SDL_Color){150, 24, 32, 235};
    bd = (SDL_Color){255, 120, 120, 255};
  } else if (dc->interval_active) {
    uint32_t next_s = 0;
    if (!dc->interval_waiting_capture &&
        !SDL_TICKS_PASSED(now, dc->interval_next_shot_ms)) {
      next_s = (dc->interval_next_shot_ms - now + 999U) / 1000U;
    }
    if (dc->interval_target_shots > 0) {
      snprintf(status_msg, sizeof(status_msg),
               "INTERVAL: %d / %d shots (Next: %us)", dc->interval_shots_taken,
               dc->interval_target_shots, next_s);
    } else {
      snprintf(status_msg, sizeof(status_msg),
               "INTERVAL: %d / Inf shots (Next: %us)", dc->interval_shots_taken,
               next_s);
    }
    fg = (SDL_Color){230, 255, 235, 255};
    bg = (SDL_Color){18, 95, 48, 235};
    bd = (SDL_Color){100, 245, 140, 250};
  } else if (dc->aeb_active) {
    int idx = dc->aeb_shot_index;
    if (idx < 0 || idx > 2) {
      idx = 0;
    }
    float cur_ev = (float)dc->aeb_target_ev_steps[idx] / 3.0f;
    snprintf(status_msg, sizeof(status_msg), "AEB BRACKETING: %d / 3 (%+.1f EV)",
             idx + 1, cur_ev);
    fg = (SDL_Color){255, 240, 130, 255};
    bg = (SDL_Color){95, 65, 10, 235};
    bd = (SDL_Color){255, 205, 55, 250};
  }

  if (status_msg[0] != '\0') {
    int tw = 0;
    int th = 0;
    text_renderer_measure_text(status_msg, &tw, &th);
    int bx = frame->x + (frame->w - (tw + 24)) / 2;
    int by = frame->y + 52;
    if (by < 54) {
      by = 54;
    }
    text_renderer_draw_badge(renderer, status_msg, bx, by, fg, bg, bd, NULL);
  }
}

/* --------------------------------------------------------------------------
 * Table-driven Live View Popups
 * -------------------------------------------------------------------------- */

typedef struct {
  char label[48];
  int min_w;
  UiButtonStyle style;
  SDL_Rect *target_rect;
  bool force_new_row;
  int rel_x;
  int rel_y;
} PopupBtnItem;

#define LIVE_POPUP_MAX_ITEMS                                                   \
  (LIVE_POPUP_MAX_OPTIONS + LIVE_POPUP_MAX_SUB_OPTIONS)

typedef struct {
  PopupBtnItem items[LIVE_POPUP_MAX_ITEMS];
  int count;
} PopupItemList;

static bool popup_items_add(PopupItemList *list, const char *label, int min_w,
                            UiButtonStyle style, SDL_Rect *target_rect,
                            bool force_new_row) {
  if (!list || !label || list->count >= LIVE_POPUP_MAX_ITEMS) {
    return false;
  }
  PopupBtnItem *it = &list->items[list->count++];
  snprintf(it->label, sizeof(it->label), "%s", label);
  it->min_w = min_w;
  it->style = style;
  it->target_rect = target_rect;
  it->force_new_row = force_new_row;
  it->rel_x = 0;
  it->rel_y = 0;
  return true;
}

static bool popup_add_option(LiveUiController *ui, PopupItemList *list,
                             const char *label, int min_w, UiButtonStyle style,
                             bool force_new_row) {
  if (!ui || ui->popup_opt_count >= LIVE_POPUP_MAX_OPTIONS) {
    return false;
  }
  int idx = ui->popup_opt_count;
  if (!popup_items_add(list, label, min_w, style, &ui->popup_opt_rects[idx],
                       force_new_row)) {
    return false;
  }
  ui->popup_opt_count++;
  return true;
}

static bool popup_add_sub_option(LiveUiController *ui, PopupItemList *list,
                                 const char *label, int min_w,
                                 UiButtonStyle style, bool force_new_row) {
  if (!ui || ui->popup_sub_count >= LIVE_POPUP_MAX_SUB_OPTIONS) {
    return false;
  }
  int idx = ui->popup_sub_count;
  if (!popup_items_add(list, label, min_w, style, &ui->popup_sub_rects[idx],
                       force_new_row)) {
    return false;
  }
  ui->popup_sub_count++;
  return true;
}

typedef struct PresetPopupDesc {
  int (*get_count)(void);
  void (*format_option)(int idx, char *buf, size_t buf_size);
  bool (*is_selected)(const LiveUiController *ui, int idx);
  void (*on_select)(LiveUiController *ui, CameraStream *camera, int idx);
  int min_w;
} PresetPopupDesc;

typedef struct LivePopupSpec {
  LivePopupType type;
  const char *title;
  int anchor_hud_id;
  const PresetPopupDesc *preset_desc;
  void (*build_custom)(LiveUiController *ui, PopupItemList *list);
  bool (*click_custom)(LiveUiController *ui, CameraStream *camera, int sx,
                       int sy, int x, int y);
} LivePopupSpec;

/* Simple preset popup callbacks */
static int ss_popup_count(void) { return SHUTTER_PRESET_COUNT; }
static void ss_popup_fmt(int idx, char *buf, size_t buf_size) {
  snprintf(buf, buf_size, "%s", SHUTTER_PRESETS[idx].label);
}
static bool ss_popup_sel(const LiveUiController *ui, int idx) {
  return ui->shutter_preset_index == idx;
}
static void ss_popup_select(LiveUiController *ui, CameraStream *camera,
                            int idx) {
  live_ui_set_shutter_index(ui, camera, idx);
}

static int iso_popup_count(void) { return ISO_PRESET_COUNT; }
static void iso_popup_fmt(int idx, char *buf, size_t buf_size) {
  if (ISO_PRESETS[idx] == 0) {
    snprintf(buf, buf_size, "Auto");
  } else {
    snprintf(buf, buf_size, "ISO %d", ISO_PRESETS[idx]);
  }
}
static bool iso_popup_sel(const LiveUiController *ui, int idx) {
  return ui->iso_preset_index == idx;
}
static void iso_popup_select(LiveUiController *ui, CameraStream *camera,
                             int idx) {
  live_ui_set_iso_index(ui, camera, idx);
}

static int met_popup_count(void) { return METERING_PRESET_COUNT; }
static void met_popup_fmt(int idx, char *buf, size_t buf_size) {
  snprintf(buf, buf_size, "%s", METERING_PRESETS[idx].ui_label);
}
static bool met_popup_sel(const LiveUiController *ui, int idx) {
  return ui->metering_preset_index == idx;
}
static void met_popup_select(LiveUiController *ui, CameraStream *camera,
                             int idx) {
  live_ui_set_metering_index(ui, camera, idx);
}

static int qual_popup_count(void) { return JPEG_QUALITY_PRESET_COUNT; }
static void qual_popup_fmt(int idx, char *buf, size_t buf_size) {
  snprintf(buf, buf_size, "%s", JPEG_QUALITY_PRESETS[idx].name);
}
static bool qual_popup_sel(const LiveUiController *ui, int idx) {
  return ui->quality_preset_index == idx;
}
static void qual_popup_select(LiveUiController *ui, CameraStream *camera,
                              int idx) {
  (void)camera;
  live_ui_set_quality_index(ui, idx);
}

static int grid_popup_count(void) { return GRID_PRESET_COUNT; }
static void grid_popup_fmt(int idx, char *buf, size_t buf_size) {
  snprintf(buf, buf_size, "%s", GRID_PRESETS[idx].popup_label);
}
static bool grid_popup_sel(const LiveUiController *ui, int idx) {
  return ui->grid_mode_index == idx;
}
static void grid_popup_select(LiveUiController *ui, CameraStream *camera,
                              int idx) {
  (void)camera;
  live_ui_set_grid_index(ui, idx);
}

static int aspect_popup_count(void) { return ASPECT_PRESET_COUNT; }
static void aspect_popup_fmt(int idx, char *buf, size_t buf_size) {
  snprintf(buf, buf_size, "%s", ASPECT_PRESETS[idx].popup_label);
}
static bool aspect_popup_sel(const LiveUiController *ui, int idx) {
  return ui->aspect_mask_index == idx;
}
static void aspect_popup_select(LiveUiController *ui, CameraStream *camera,
                                int idx) {
  (void)camera;
  live_ui_set_aspect_index(ui, idx);
}

static const PresetPopupDesc POPUP_DESC_SS = {ss_popup_count, ss_popup_fmt,
                                            ss_popup_sel, ss_popup_select, 88};
static const PresetPopupDesc POPUP_DESC_ISO = {
    iso_popup_count, iso_popup_fmt, iso_popup_sel, iso_popup_select, 86};
static const PresetPopupDesc POPUP_DESC_MET = {
    met_popup_count, met_popup_fmt, met_popup_sel, met_popup_select, 116};
static const PresetPopupDesc POPUP_DESC_QUAL = {
    qual_popup_count, qual_popup_fmt, qual_popup_sel, qual_popup_select, 136};
static const PresetPopupDesc POPUP_DESC_GRID = {
    grid_popup_count, grid_popup_fmt, grid_popup_sel, grid_popup_select, 104};
static const PresetPopupDesc POPUP_DESC_ASPECT = {
    aspect_popup_count, aspect_popup_fmt, aspect_popup_sel, aspect_popup_select,
    96};

/* Custom popup builders and click handlers (EV, WB, DRIVE) */
static void popup_build_ev(LiveUiController *ui, PopupItemList *list) {
  popup_items_add(list, "- 1/3 EV", 96, UI_BTN_STYLE_DEFAULT,
                  &ui->popup_btn_minus, false);
  char reset_lbl[48];
  snprintf(reset_lbl, sizeof(reset_lbl), "Reset 0.0 (Now: %+.1f)",
           (float)ui->ev_step_index / 3.0f);
  popup_items_add(list, reset_lbl, 172,
                  ui->ev_step_index == 0 ? UI_BTN_STYLE_ACTIVE
                                         : UI_BTN_STYLE_DEFAULT,
                  &ui->popup_btn_reset, false);
  popup_items_add(list, "+ 1/3 EV", 96, UI_BTN_STYLE_DEFAULT,
                  &ui->popup_btn_plus, false);

  for (int i = 0; i < EV_QUICK_STEP_COUNT; ++i) {
    char lbl[48];
    snprintf(lbl, sizeof(lbl), "%+d.0 EV", EV_QUICK_STEPS[i] / 3);
    popup_add_option(ui, list, lbl, 76,
                     (ui->ev_step_index == EV_QUICK_STEPS[i])
                         ? UI_BTN_STYLE_ACTIVE
                         : UI_BTN_STYLE_DEFAULT,
                     (i == 0));
  }
}

static bool popup_click_ev(LiveUiController *ui, CameraStream *camera, int sx,
                           int sy, int x, int y) {
  if (ui_rect_clicked(&ui->popup_btn_minus, sx, sy, x, y)) {
    live_ui_step_ev(ui, camera, -1);
    return true;
  }
  if (ui_rect_clicked(&ui->popup_btn_plus, sx, sy, x, y)) {
    live_ui_step_ev(ui, camera, 1);
    return true;
  }
  if (ui_rect_clicked(&ui->popup_btn_reset, sx, sy, x, y)) {
    ui->ev_step_index = 0;
    camera_stream_set_ev(camera, 0.0f);
    APP_LOG_INFO("[-] 露出補正 (EV): +0.00 EV");
    return true;
  }
  int ev_opt_limit = ui->popup_opt_count;
  if (ev_opt_limit > EV_QUICK_STEP_COUNT) {
    ev_opt_limit = EV_QUICK_STEP_COUNT;
  }
  if (ev_opt_limit > LIVE_POPUP_MAX_OPTIONS) {
    ev_opt_limit = LIVE_POPUP_MAX_OPTIONS;
  }
  for (int i = 0; i < ev_opt_limit; ++i) {
    if (ui_rect_clicked(&ui->popup_opt_rects[i], sx, sy, x, y)) {
      ui->ev_step_index = EV_QUICK_STEPS[i];
      camera_stream_set_ev(camera, (float)ui->ev_step_index / 3.0f);
      APP_LOG_INFO("[-] 露出補正 (EV): %+.2f EV",
                   (float)ui->ev_step_index / 3.0f);
      return true;
    }
  }
  return false;
}

static void popup_build_wb(LiveUiController *ui, PopupItemList *list) {
  for (int i = 0; i < WB_PRESET_COUNT; ++i) {
    popup_add_option(ui, list, WB_PRESETS[i].ui_label, 90,
                     (ui->wb_preset_index == i && !ui->awb_locked)
                         ? UI_BTN_STYLE_ACTIVE
                         : UI_BTN_STYLE_DEFAULT,
                     false);
  }

  popup_items_add(list,
                  ui->awb_locked ? "AWB Lock: LOCKED [L]"
                                 : "AWB Lock: OFF [L]",
                  196,
                  ui->awb_locked ? UI_BTN_STYLE_ACCENT : UI_BTN_STYLE_DEFAULT,
                  &ui->popup_btn_toggle, true);

  if (WB_PRESETS[ui->wb_preset_index].mode == CAMERA_WB_MODE_KELVIN) {
    popup_items_add(list, "- 500K", 92, UI_BTN_STYLE_DEFAULT,
                    &ui->popup_btn_minus, true);
    char reset_lbl[48];
    snprintf(reset_lbl, sizeof(reset_lbl), "5500K (Now: %dK)",
             ui->wb_kelvin_value);
    popup_items_add(
        list, reset_lbl, 168,
        (!ui->awb_locked && ui->wb_kelvin_value == 5500) ? UI_BTN_STYLE_ACTIVE
                                                         : UI_BTN_STYLE_DEFAULT,
        &ui->popup_btn_reset, false);
    popup_items_add(list, "+ 500K", 92, UI_BTN_STYLE_DEFAULT,
                    &ui->popup_btn_plus, false);

    for (int i = 0; i < KELVIN_QUICK_PRESET_COUNT; ++i) {
      char lbl[48];
      snprintf(lbl, sizeof(lbl), "%dK", KELVIN_QUICK_PRESETS[i]);
      popup_add_sub_option(
          ui, list, lbl, 76,
          (!ui->awb_locked && ui->wb_kelvin_value == KELVIN_QUICK_PRESETS[i])
              ? UI_BTN_STYLE_ACTIVE
              : UI_BTN_STYLE_DEFAULT,
          (i == 0));
    }
  }
}

static bool popup_click_wb(LiveUiController *ui, CameraStream *camera, int sx,
                           int sy, int x, int y) {
  int wb_opt_limit = ui->popup_opt_count;
  if (wb_opt_limit > WB_PRESET_COUNT) {
    wb_opt_limit = WB_PRESET_COUNT;
  }
  if (wb_opt_limit > LIVE_POPUP_MAX_OPTIONS) {
    wb_opt_limit = LIVE_POPUP_MAX_OPTIONS;
  }
  for (int i = 0; i < wb_opt_limit; ++i) {
    if (ui_rect_clicked(&ui->popup_opt_rects[i], sx, sy, x, y)) {
      live_ui_set_wb_index(ui, camera, i);
      return true;
    }
  }

  if (ui_rect_clicked(&ui->popup_btn_toggle, sx, sy, x, y)) {
    live_ui_toggle_awb_lock(ui, camera);
    return true;
  }

  if (WB_PRESETS[ui->wb_preset_index].mode == CAMERA_WB_MODE_KELVIN) {
    if (ui_rect_clicked(&ui->popup_btn_minus, sx, sy, x, y)) {
      live_ui_set_kelvin(ui, camera, ui->wb_kelvin_value - 500);
      return true;
    }
    if (ui_rect_clicked(&ui->popup_btn_plus, sx, sy, x, y)) {
      live_ui_set_kelvin(ui, camera, ui->wb_kelvin_value + 500);
      return true;
    }
    if (ui_rect_clicked(&ui->popup_btn_reset, sx, sy, x, y)) {
      live_ui_set_kelvin(ui, camera, 5500);
      return true;
    }
    int k_sub_limit = ui->popup_sub_count;
    if (k_sub_limit > KELVIN_QUICK_PRESET_COUNT) {
      k_sub_limit = KELVIN_QUICK_PRESET_COUNT;
    }
    if (k_sub_limit > LIVE_POPUP_MAX_SUB_OPTIONS) {
      k_sub_limit = LIVE_POPUP_MAX_SUB_OPTIONS;
    }
    for (int i = 0; i < k_sub_limit; ++i) {
      if (ui_rect_clicked(&ui->popup_sub_rects[i], sx, sy, x, y)) {
        live_ui_set_kelvin(ui, camera, KELVIN_QUICK_PRESETS[i]);
        return true;
      }
    }
  }
  return false;
}

static void popup_build_drive(LiveUiController *ui, PopupItemList *list) {
  int drv_count = drive_preset_count();
  for (int i = 0; i < drv_count; ++i) {
    const DrivePreset *p = drive_preset_get(i);
    popup_add_option(ui, list, p->popup_label, 92,
                     (ui->drive.mode_index == i) ? UI_BTN_STYLE_ACTIVE
                                                 : UI_BTN_STYLE_DEFAULT,
                     false);
  }

  LiveDriveMode dmode = drive_controller_get_mode(&ui->drive);
  if (dmode == LIVE_DRIVE_INTERVAL) {
    popup_items_add(list, "Intvl -", 84, UI_BTN_STYLE_DEFAULT,
                    &ui->popup_btn_minus, true);
    char ir_lbl[48];
    snprintf(ir_lbl, sizeof(ir_lbl), "Interval: %s",
             drive_interval_sec_preset_get(ui->drive.interval_sec_index)->label);
    popup_items_add(list, ir_lbl, 148, UI_BTN_STYLE_ACCENT,
                    &ui->popup_btn_reset, false);
    popup_items_add(list, "Intvl +", 84, UI_BTN_STYLE_DEFAULT,
                    &ui->popup_btn_plus, false);

    popup_items_add(list, "Shots -", 84, UI_BTN_STYLE_DEFAULT,
                    &ui->popup_sub_minus, true);
    char sr_lbl[48];
    int scnt =
        drive_interval_shot_preset_get(ui->drive.interval_shots_index)->count;
    if (scnt == 0) {
      snprintf(sr_lbl, sizeof(sr_lbl), "Shots: Inf (Unlimited)");
    } else {
      snprintf(sr_lbl, sizeof(sr_lbl), "Shots: %d frames", scnt);
    }
    popup_items_add(list, sr_lbl, 148, UI_BTN_STYLE_ACCENT,
                    &ui->popup_sub_reset, false);
    popup_items_add(list, "Shots +", 84, UI_BTN_STYLE_DEFAULT,
                    &ui->popup_sub_plus, false);
  } else if (dmode == LIVE_DRIVE_AEB) {
    int aeb_count = drive_aeb_step_preset_count();
    for (int i = 0; i < aeb_count; ++i) {
      char lbl[48];
      snprintf(lbl, sizeof(lbl), "Step %s",
               drive_aeb_step_preset_get(i)->label);
      popup_add_sub_option(ui, list, lbl, 112,
                           (ui->drive.aeb_step_index == i)
                               ? UI_BTN_STYLE_ACCENT
                               : UI_BTN_STYLE_DEFAULT,
                           (i == 0));
    }
  }
}

static bool popup_click_drive(LiveUiController *ui, CameraStream *camera,
                              int sx, int sy, int x, int y) {
  int drv_opt_limit = ui->popup_opt_count;
  if (drv_opt_limit > LIVE_POPUP_MAX_OPTIONS) {
    drv_opt_limit = LIVE_POPUP_MAX_OPTIONS;
  }
  for (int i = 0; i < drv_opt_limit; ++i) {
    if (ui_rect_clicked(&ui->popup_opt_rects[i], sx, sy, x, y)) {
      live_ui_set_drive_index(ui, camera, i);
      return true;
    }
  }
  LiveDriveMode dmode = drive_controller_get_mode(&ui->drive);
  if (dmode == LIVE_DRIVE_INTERVAL) {
    if (ui_rect_clicked(&ui->popup_btn_minus, sx, sy, x, y)) {
      drive_controller_set_interval_sec_index(&ui->drive,
                                              ui->drive.interval_sec_index - 1);
      return true;
    }
    if (ui_rect_clicked(&ui->popup_btn_plus, sx, sy, x, y)) {
      drive_controller_set_interval_sec_index(&ui->drive,
                                              ui->drive.interval_sec_index + 1);
      return true;
    }
    if (ui_rect_clicked(&ui->popup_btn_reset, sx, sy, x, y)) {
      drive_controller_set_interval_sec_index(&ui->drive, 3); /* Default 5s */
      return true;
    }
    if (ui_rect_clicked(&ui->popup_sub_minus, sx, sy, x, y)) {
      drive_controller_set_interval_shots_index(
          &ui->drive, ui->drive.interval_shots_index - 1);
      return true;
    }
    if (ui_rect_clicked(&ui->popup_sub_plus, sx, sy, x, y)) {
      drive_controller_set_interval_shots_index(
          &ui->drive, ui->drive.interval_shots_index + 1);
      return true;
    }
    if (ui_rect_clicked(&ui->popup_sub_reset, sx, sy, x, y)) {
      drive_controller_set_interval_shots_index(&ui->drive,
                                                2); /* Default 30 shots */
      return true;
    }
  } else if (dmode == LIVE_DRIVE_AEB) {
    int sub_limit = ui->popup_sub_count;
    if (sub_limit > LIVE_POPUP_MAX_SUB_OPTIONS) {
      sub_limit = LIVE_POPUP_MAX_SUB_OPTIONS;
    }
    for (int i = 0; i < sub_limit; ++i) {
      if (ui_rect_clicked(&ui->popup_sub_rects[i], sx, sy, x, y)) {
        drive_controller_set_aeb_step_index(&ui->drive, i);
        return true;
      }
    }
  }
  return false;
}

static const LivePopupSpec POPUP_SPECS[] = {
    {LIVE_POPUP_SS, "Shutter Speed [S / Left / Right]", LIVE_HUD_BTN_SS,
     &POPUP_DESC_SS, NULL, NULL},
    {LIVE_POPUP_ISO, "ISO Sensitivity [I]", LIVE_HUD_BTN_ISO, &POPUP_DESC_ISO,
     NULL, NULL},
    {LIVE_POPUP_EV, "Exposure Compensation (EV) [Up / Down]", LIVE_HUD_BTN_EV,
     NULL, popup_build_ev, popup_click_ev},
    {LIVE_POPUP_WB, "White Balance [W / K / L]", LIVE_HUD_BTN_WB, NULL,
     popup_build_wb, popup_click_wb},
    {LIVE_POPUP_MET, "AE Metering Mode [M]", LIVE_HUD_BTN_MET, &POPUP_DESC_MET,
     NULL, NULL},
    {LIVE_POPUP_QUAL, "JPEG Quality [J]", LIVE_HUD_BTN_QUAL, &POPUP_DESC_QUAL,
     NULL, NULL},
    {LIVE_POPUP_GRID, "Composition Guide Grid [G]", LIVE_HUD_BTN_GRID,
     &POPUP_DESC_GRID, NULL, NULL},
    {LIVE_POPUP_ASPECT, "Aspect Ratio (Mask & Crop) [A]", LIVE_HUD_BTN_ASPECT,
     &POPUP_DESC_ASPECT, NULL, NULL},
    {LIVE_POPUP_DRIVE, "Drive Mode [D]", -1, NULL,
     popup_build_drive, popup_click_drive},
};
static const int POPUP_SPEC_COUNT =
    (int)(sizeof(POPUP_SPECS) / sizeof(POPUP_SPECS[0]));

static const LivePopupSpec *find_popup_spec(LivePopupType type) {
  for (int i = 0; i < POPUP_SPEC_COUNT; ++i) {
    if (POPUP_SPECS[i].type == type) {
      return &POPUP_SPECS[i];
    }
  }
  return NULL;
}

static void popup_build_preset_list(LiveUiController *ui,
                                    const PresetPopupDesc *desc,
                                    PopupItemList *list) {
  int count = desc->get_count();
  for (int i = 0; i < count; ++i) {
    char lbl[48];
    desc->format_option(i, lbl, sizeof(lbl));
    popup_add_option(ui, list, lbl, desc->min_w,
                     desc->is_selected(ui, i) ? UI_BTN_STYLE_ACTIVE
                                              : UI_BTN_STYLE_DEFAULT,
                     false);
  }
}

static bool handle_popup_click(LiveUiController *ui, CameraStream *camera,
                               int sx, int sy, int x, int y) {
  const LivePopupSpec *spec = find_popup_spec(ui->active_popup);
  if (!spec) {
    return false;
  }
  if (spec->click_custom) {
    return spec->click_custom(ui, camera, sx, sy, x, y);
  }
  if (spec->preset_desc) {
    int opt_limit = ui->popup_opt_count;
    if (opt_limit > LIVE_POPUP_MAX_OPTIONS) {
      opt_limit = LIVE_POPUP_MAX_OPTIONS;
    }
    for (int i = 0; i < opt_limit; ++i) {
      if (ui_rect_clicked(&ui->popup_opt_rects[i], sx, sy, x, y)) {
        spec->preset_desc->on_select(ui, camera, i);
        return true;
      }
    }
  }
  return false;
}

static int calc_button_width(const char *text, int min_w) {
  int tw = 0;
  int th = 0;
  if (!text_renderer_measure_text(text, &tw, &th)) {
    tw = (int)strlen(text) * 9;
  }
  int w = tw + 24; /* matches pad_x = 12 * 2 in text_renderer_draw_button */
  return (min_w > w) ? min_w : w;
}

static void render_live_popup(SDL_Renderer *renderer, LiveUiController *ui,
                              int win_w, int win_h) {
  ui->popup_panel_rect = (SDL_Rect){0, 0, 0, 0};
  ui->popup_btn_close = (SDL_Rect){0, 0, 0, 0};
  ui->popup_btn_minus = (SDL_Rect){0, 0, 0, 0};
  ui->popup_btn_plus = (SDL_Rect){0, 0, 0, 0};
  ui->popup_btn_reset = (SDL_Rect){0, 0, 0, 0};
  ui->popup_btn_toggle = (SDL_Rect){0, 0, 0, 0};
  ui->popup_sub_minus = (SDL_Rect){0, 0, 0, 0};
  ui->popup_sub_plus = (SDL_Rect){0, 0, 0, 0};
  ui->popup_sub_reset = (SDL_Rect){0, 0, 0, 0};
  ui->popup_sub_count = 0;
  ui->popup_opt_count = 0;

  const LivePopupSpec *spec = find_popup_spec(ui->active_popup);
  if (!spec) {
    for (int i = 0; i < LIVE_POPUP_MAX_OPTIONS; ++i) {
      ui->popup_opt_rects[i] = (SDL_Rect){0, 0, 0, 0};
    }
    for (int i = 0; i < LIVE_POPUP_MAX_SUB_OPTIONS; ++i) {
      ui->popup_sub_rects[i] = (SDL_Rect){0, 0, 0, 0};
    }
    return;
  }

  /* Determine right edge of the left vertical settings column across all HUD
   * buttons */
  int left_col_right = 152;
  for (int i = 0; i < LIVE_HUD_BTN_COUNT; ++i) {
    int r_edge = ui->hud_btn_rects[i].x + ui->hud_btn_rects[i].w;
    if (r_edge > left_col_right) {
      left_col_right = r_edge;
    }
  }

  int panel_x = left_col_right + 10;
  const char *title = spec->title;
  int anchor_y = 56;
  if (!ui->settings_visible && ui->active_popup == LIVE_POPUP_DRIVE &&
      ui->top_btn_drive.w > 0) {
    panel_x = ui->top_btn_drive.x;
    anchor_y = ui->top_btn_drive.y + ui->top_btn_drive.h + 8;
  } else if (spec->anchor_hud_id >= 0 &&
             spec->anchor_hud_id < LIVE_HUD_BTN_COUNT &&
             ui->hud_btn_rects[spec->anchor_hud_id].y > 0) {
    anchor_y = ui->hud_btn_rects[spec->anchor_hud_id].y;
  }

  int right_limit =
      (ui->btn_shutter.x > 0 ? ui->btn_shutter.x : (win_w - 110)) - 10;
  int max_panel_w = right_limit - panel_x;
  if (max_panel_w > 740) {
    max_panel_w = 740;
  }
  if (max_panel_w < 300) {
    max_panel_w = 300;
  }

  /* Build list of buttons for the active popup */
  PopupItemList list;
  list.count = 0;
  if (spec->build_custom) {
    spec->build_custom(ui, &list);
  } else if (spec->preset_desc) {
    popup_build_preset_list(ui, spec->preset_desc, &list);
  }

  /* Pass 1: Compute wrapped relative button positions within max_panel_w */
  const int pad_x = 12;
  const int header_h = 44;
  const int gap_x = 6;
  const int gap_y = 6;
  const int btn_h = 38;

  int cur_x = pad_x;
  int cur_y = header_h;
  int max_right_x = pad_x;

  for (int i = 0; i < list.count; ++i) {
    int bw = calc_button_width(list.items[i].label, list.items[i].min_w);
    if (list.items[i].force_new_row ||
        (cur_x > pad_x && cur_x + bw > max_panel_w - pad_x)) {
      cur_x = pad_x;
      cur_y += btn_h + gap_y;
    }
    list.items[i].rel_x = cur_x;
    list.items[i].rel_y = cur_y;
    if (cur_x + bw > max_right_x) {
      max_right_x = cur_x + bw;
    }
    cur_x += bw + gap_x;
  }

  int title_w = 0;
  int title_h = 0;
  if (!text_renderer_measure_text(title, &title_w, &title_h)) {
    title_w = (int)strlen(title) * 9;
  }
  int close_w = calc_button_width("Close [X]", 86);
  int min_header_w = pad_x + title_w + 16 + close_w + pad_x;

  int panel_w = max_right_x + pad_x;
  if (panel_w < min_header_w) {
    panel_w = min_header_w;
  }
  if (panel_w > max_panel_w) {
    panel_w = max_panel_w;
  }

  int panel_h = cur_y + btn_h + 12;
  int panel_y = anchor_y;
  int bottom_limit = win_h - 10;
  if (ui->bottom_status_rect.h > 0 &&
      ui->bottom_status_rect.y - 8 < bottom_limit) {
    bottom_limit = ui->bottom_status_rect.y - 8;
  }
  if (panel_y + panel_h > bottom_limit) {
    panel_y = bottom_limit - panel_h;
  }
  if (panel_y < 54) {
    panel_y = 54;
  }

  SDL_Rect panel = {panel_x, panel_y, panel_w, panel_h};
  ui->popup_panel_rect = panel;

  SDL_Color bg = {14, 18, 26, 235};
  SDL_Color bd = {100, 210, 255, 220};
  text_renderer_draw_panel(renderer, &panel, bg, bd);

  SDL_Color cyan = {130, 225, 255, 255};
  text_renderer_draw_text(renderer, title, panel.x + pad_x, panel.y + 10, cyan,
                          NULL, NULL);

  text_renderer_draw_button(
      renderer, "Close [X]", panel.x + panel.w - close_w - pad_x, panel.y + 6,
      86, 32, UI_BTN_STYLE_DEFAULT, live_btn_hovered(ui, &ui->popup_btn_close),
      live_btn_pressed(ui, &ui->popup_btn_close), &ui->popup_btn_close);

  /* Pass 2: Draw all buttons inside the fitted panel */
  for (int i = 0; i < list.count; ++i) {
    SDL_Rect r;
    text_renderer_draw_button(
        renderer, list.items[i].label, panel.x + list.items[i].rel_x,
        panel.y + list.items[i].rel_y, list.items[i].min_w, btn_h,
        list.items[i].style, live_btn_hovered(ui, list.items[i].target_rect),
        live_btn_pressed(ui, list.items[i].target_rect), &r);
    if (list.items[i].target_rect) {
      *(list.items[i].target_rect) = r;
    }
  }

  for (int i = ui->popup_opt_count; i < LIVE_POPUP_MAX_OPTIONS; ++i) {
    ui->popup_opt_rects[i] = (SDL_Rect){0, 0, 0, 0};
  }
  for (int i = ui->popup_sub_count; i < LIVE_POPUP_MAX_SUB_OPTIONS; ++i) {
    ui->popup_sub_rects[i] = (SDL_Rect){0, 0, 0, 0};
  }
}

static void handle_live_wheel_or_step(LiveUiController *ui,
                                      CameraStream *camera, int dir, int px,
                                      int py) {
  if (dir == 0) {
    return;
  }
  if (ui_rect_contains(&ui->top_btn_drive, px, py)) {
    live_ui_set_drive_index(ui, camera, ui->drive.mode_index + dir);
    return;
  }
  for (int i = 0; i < LIVE_HUD_BTN_COUNT; ++i) {
    const LiveHudButtonSpec *spec = &HUD_BUTTON_SPECS[i];
    if (ui_rect_contains(&ui->hud_btn_rects[i], px, py)) {
      if (spec->on_step) {
        spec->on_step(ui, camera, dir);
      }
      return;
    }
  }
  if (ui->active_popup == LIVE_POPUP_DRIVE) {
    live_ui_set_drive_index(ui, camera, ui->drive.mode_index + dir);
    return;
  }
  if (ui->active_popup == LIVE_POPUP_WB &&
      WB_PRESETS[ui->wb_preset_index].mode == CAMERA_WB_MODE_KELVIN) {
    live_ui_set_kelvin(ui, camera, ui->wb_kelvin_value + dir * 500);
    return;
  }
  for (int i = 0; i < LIVE_HUD_BTN_COUNT; ++i) {
    const LiveHudButtonSpec *spec = &HUD_BUTTON_SPECS[i];
    if (spec->popup_type != LIVE_POPUP_NONE &&
        ui->active_popup == spec->popup_type) {
      if (spec->on_step) {
        spec->on_step(ui, camera, dir);
      }
      return;
    }
  }
  /* Default wheel action on live viewfinder: adjust EV compensation */
  live_ui_step_ev(ui, camera, dir);
}

/* --------------------------------------------------------------------------
 * Public API
 * -------------------------------------------------------------------------- */

void live_ui_init(LiveUiController *ui) {
  if (!ui) {
    return;
  }
  memset(ui, 0, sizeof(*ui));
  ui->wb_kelvin_value = 5500;
  ui->quality_preset_index = 1; /* Default: Fine (90%) */
  drive_controller_init(&ui->drive);
  audio_beep_init(&ui->audio);
  ui_pointer_clear_hover(&ui->pointer);
}

void live_ui_destroy(LiveUiController *ui) {
  if (!ui) {
    return;
  }
  audio_beep_destroy(&ui->audio);
}

void live_ui_update(LiveUiController *ui, CameraStream *camera,
                    AsyncSaveQueue *save_queue) {
  if (!ui || !camera) {
    return;
  }
  drive_controller_update(&ui->drive, camera, save_queue, &ui->audio);
}

bool live_ui_on_still_captured(LiveUiController *ui, CameraStream *camera,
                               CameraCapturedStill *still) {
  if (!ui) {
    return true;
  }
  trigger_shutter_blackout(ui);
  return drive_controller_on_still_captured(&ui->drive, camera, &ui->audio,
                                            still, &ui->ev_step_index);
}

void live_ui_print_help(const CameraStream *camera) {
  printf("=========================================\n");
  printf(" [Space]        : 写真を撮影 (連写時は長押し / タイマー・インターバル時は開始/停止)\n");
  printf(" [D / Shift+D]  : ドライブモード切替 (単写 / 2秒・10秒タイマー / 連写 / インターバル / AEB)\n");
  printf(" [P]            : 再生・ギャラリーモード切替 "
         "(ズーム/グリッド/削除/保護)\n");
  if (camera && camera_stream_is_af_supported(camera)) {
    printf(" [F]            : オートフォーカス再調整 (ワンショットAF)\n");
  }
  printf(" [Up/Down, [/]] : 露出補正 (EV -3.0 ~ +3.0, 1/3ステップ)\n");
  printf(" [I / Shift+I]  : ISO感度切替 (Auto / 100 ~ 3200)\n");
  printf(" [S / Left/Rgt] : シャッター速度切替 (Auto / 1/2000s ~ 2.0s)\n");
  printf(" [W / Shift+W]  : ホワイトバランス切替 (Auto / 晴天 / 曇天 / 日陰 / "
         "白熱灯 / 蛍光灯 / 色温度K)\n");
  printf(" [K / Shift+K]  : 色温度 (K値) 手動調整 (2500K ~ 10000K, "
         "500Kステップ)\n");
  printf(" [L]            : AWBロック切替 "
         "(現在の色合いでホワイトバランスを固定/解除)\n");
  printf(" [M / Shift+M]  : 測光モード切替 (評価測光 Matrix / 中央重点 Center "
         "/ スポット Spot)\n");
  printf(" [J / Shift+J]  : JPEG保存画質切替 (SuperFine 98%% / Fine 90%% / "
         "Normal 80%%)\n");
  printf(" [G / Shift+G]  : 構図ガイドグリッド切替 (Off / 三分割 / 黄金比 / "
         "十字 / 三分割+十字)\n");
  printf(" [A / Shift+A]  : アスペクト比マスク&クロップ切替 (Native / 16:9 / "
         "4:3 / 3:2 / 1:1)\n");
  printf(" [R]            : 露出・WB・測光・画質・構図・ドライブ設定をリセット\n");
  printf(" [Q]            : アプリを終了\n");
  printf("=========================================\n");
}

int live_ui_get_jpeg_quality(const LiveUiController *ui) {
  if (!ui || ui->quality_preset_index < 0 ||
      ui->quality_preset_index >= JPEG_QUALITY_PRESET_COUNT) {
    return 90;
  }
  return JPEG_QUALITY_PRESETS[ui->quality_preset_index].quality;
}

void live_ui_apply_aspect_crop(const LiveUiController *ui,
                               CameraCapturedStill *still) {
  if (!ui || ui->aspect_mask_index <= 0 ||
      ui->aspect_mask_index >= ASPECT_PRESET_COUNT) {
    return;
  }
  const AspectPreset *ap = &ASPECT_PRESETS[ui->aspect_mask_index];
  image_utils_crop_still_aspect(still, ap->aspect_w, ap->aspect_h,
                                ap->hud_label);
}

bool live_ui_is_quit_requested(const LiveUiController *ui) {
  return ui && ui->quit_requested;
}

static void render_bottom_status_bar(SDL_Renderer *renderer,
                                     LiveUiController *ui,
                                     const CameraExposureStatus *status,
                                     int win_w, int win_h, int right_col_x) {
  int start_x = 14;
  int max_x = right_col_x - 10;
  if (max_x - start_x < 80 || win_h < 104) {
    ui->bottom_status_rect = (SDL_Rect){0, 0, 0, 0};
    return;
  }

  char labels[4][48];
  bool accents[4] = {false, false, false, false};

  if (status->shutter_us_setting > 0) {
    char m_ss[24];
    ui_format_shutter_speed(status->shutter_us_setting, m_ss, sizeof(m_ss));
    snprintf(labels[0], sizeof(labels[0]), "%s [M]", m_ss);
    accents[0] = true;
  } else {
    ui_format_shutter_speed(status->actual_exposure_us, labels[0],
                            sizeof(labels[0]));
  }

  if (status->iso_setting > 0) {
    snprintf(labels[1], sizeof(labels[1]), "ISO %d [M]", status->iso_setting);
    accents[1] = true;
  } else {
    int actual_iso = (int)(status->actual_analogue_gain * 100.0f + 0.5f);
    if (actual_iso < 100) {
      actual_iso = 100;
    }
    actual_iso = ((actual_iso + 5) / 10) * 10;
    snprintf(labels[1], sizeof(labels[1]), "ISO %d", actual_iso);
  }

  snprintf(labels[2], sizeof(labels[2]), "EV %+.1f", status->ev_compensation);
  accents[2] = (ui->ev_step_index != 0);

  int actual_k = (status->actual_colour_temp_k > 0)
                     ? ((status->actual_colour_temp_k + 50) / 100) * 100
                     : 5500;
  if (ui->awb_locked) {
    snprintf(labels[3], sizeof(labels[3]), "AWB LOCK %dK", actual_k);
    accents[3] = true;
  } else if (WB_PRESETS[ui->wb_preset_index].mode == CAMERA_WB_MODE_KELVIN) {
    snprintf(labels[3], sizeof(labels[3]), "%dK [M]", ui->wb_kelvin_value);
    accents[3] = true;
  } else if (WB_PRESETS[ui->wb_preset_index].mode == CAMERA_WB_MODE_AUTO) {
    snprintf(labels[3], sizeof(labels[3]), "AWB %dK", actual_k);
  } else {
    snprintf(labels[3], sizeof(labels[3]), "WB %s",
             WB_PRESETS[ui->wb_preset_index].ui_label);
    accents[3] = true;
  }

  int widths[4];
  int heights[4];
  int total_text_w = 0;
  int max_h = 0;
  for (int i = 0; i < 4; ++i) {
    if (!text_renderer_measure_text(labels[i], &widths[i], &heights[i])) {
      widths[i] = (int)strlen(labels[i]) * 9;
      heights[i] = 16;
    }
    total_text_w += widths[i];
    if (heights[i] > max_h) {
      max_h = heights[i];
    }
  }

  /* Subtle bottom-edge gradient (no box/border) behind OSD & Play button */
  const int grad_h = 48;
  const int steps = 12;
  int grad_top = win_h - grad_h;
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  for (int s = 0; s < steps; ++s) {
    int y0 = grad_top + (grad_h * s) / steps;
    int y1 = grad_top + (grad_h * (s + 1)) / steps;
    if (y1 <= y0) {
      continue;
    }
    Uint8 alpha = (Uint8)((145 * (s + 1) * (s + 1)) / (steps * steps));
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, alpha);
    SDL_Rect strip = {0, y0, win_w, y1 - y0};
    SDL_RenderFillRect(renderer, &strip);
  }

  int gap = 22;
  if (start_x + total_text_w + gap * 3 > max_x) {
    gap = 12;
  }

  int base_y = win_h - max_h - 12;
  SDL_Color col_normal = {240, 245, 252, 245};
  SDL_Color col_accent = {255, 215, 95, 255};
  SDL_Color col_shadow = {0, 0, 0, 215};

  int cur_x = start_x;
  int drawn_end_x = start_x;

  for (int i = 0; i < 4; ++i) {
    if (cur_x + widths[i] > max_x) {
      break;
    }
    int ty = base_y + (max_h - heights[i]) / 2;
    text_renderer_draw_text(renderer, labels[i], cur_x + 1, ty + 1, col_shadow,
                            NULL, NULL);
    text_renderer_draw_text(renderer, labels[i], cur_x, ty,
                            accents[i] ? col_accent : col_normal, NULL, NULL);
    cur_x += widths[i];
    drawn_end_x = cur_x;

    if (i < 3 && cur_x + gap + widths[i + 1] <= max_x) {
      int dot_x = cur_x + gap / 2 - 1;
      int dot_y = base_y + max_h / 2 - 1;
      SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
      SDL_SetRenderDrawColor(renderer, 0, 0, 0, 170);
      SDL_Rect dot_shadow = {dot_x + 1, dot_y + 1, 2, 2};
      SDL_RenderFillRect(renderer, &dot_shadow);
      SDL_SetRenderDrawColor(renderer, 190, 205, 225, 165);
      SDL_Rect dot = {dot_x, dot_y, 2, 2};
      SDL_RenderFillRect(renderer, &dot);
      cur_x += gap;
    }
  }

  if (drawn_end_x > start_x) {
    ui->bottom_status_rect = (SDL_Rect){
        start_x - 6, base_y - 6, (drawn_end_x - start_x) + 12, max_h + 12};
  } else {
    ui->bottom_status_rect = (SDL_Rect){0, 0, 0, 0};
  }
}

static void render_confirm_dialog(SDL_Renderer *renderer, LiveUiController *ui,
                                  int win_w, int win_h) {
  ui->confirm_dlg_rect = (SDL_Rect){0, 0, 0, 0};
  ui->confirm_btn_ok = (SDL_Rect){0, 0, 0, 0};
  ui->confirm_btn_cancel = (SDL_Rect){0, 0, 0, 0};

  if (!renderer || !ui || ui->confirm_dialog == LIVE_CONFIRM_NONE) {
    return;
  }

  /* Dim full screen behind modal */
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SDL_SetRenderDrawColor(renderer, 0, 0, 0, 150);
  SDL_Rect full = {0, 0, win_w, win_h};
  SDL_RenderFillRect(renderer, &full);

  int dlg_w = 420;
  if (dlg_w > win_w - 32) {
    dlg_w = win_w - 32;
  }
  if (dlg_w < 260) {
    dlg_w = 260;
  }
  int dlg_h = 164;
  SDL_Rect dlg = {(win_w - dlg_w) / 2, (win_h - dlg_h) / 2, dlg_w, dlg_h};
  ui->confirm_dlg_rect = dlg;

  bool is_quit = (ui->confirm_dialog == LIVE_CONFIRM_QUIT);
  SDL_Color bg = {22, 24, 30, 245};
  SDL_Color border = is_quit ? (SDL_Color){255, 110, 110, 230}
                             : (SDL_Color){255, 205, 80, 230};
  SDL_Color title_col = is_quit ? (SDL_Color){255, 150, 150, 255}
                                : (SDL_Color){255, 225, 120, 255};
  SDL_Color body_col = {225, 232, 242, 245};

  const char *title = is_quit ? "Quit RubusCam?" : "Reset All Settings?";
  const char *body = is_quit ? "Exit the application and stop camera?"
                             : "Restore exposure, WB, grid, aspect & drive?";
  const char *ok_label = is_quit ? "Quit [Enter]" : "Reset [Enter]";
  UiButtonStyle ok_style = is_quit ? UI_BTN_STYLE_DANGER : UI_BTN_STYLE_ACCENT;

  text_renderer_draw_panel(renderer, &dlg, bg, border);
  text_renderer_draw_text(renderer, title, dlg.x + 20, dlg.y + 18, title_col,
                          NULL, NULL);
  text_renderer_draw_text(renderer, body, dlg.x + 20, dlg.y + 52, body_col,
                          NULL, NULL);

  int btn_gap = 12;
  int btn_w = (dlg.w - 40 - btn_gap) / 2;
  int btn_h = 42;
  int btn_y = dlg.y + dlg.h - btn_h - 18;

  text_renderer_draw_button(
      renderer, "Cancel [Esc]", dlg.x + 20, btn_y, btn_w, btn_h,
      UI_BTN_STYLE_DEFAULT, live_btn_hovered(ui, &ui->confirm_btn_cancel),
      live_btn_pressed(ui, &ui->confirm_btn_cancel), &ui->confirm_btn_cancel);

  text_renderer_draw_button(
      renderer, ok_label, dlg.x + 20 + btn_w + btn_gap, btn_y, btn_w, btn_h,
      ok_style, live_btn_hovered(ui, &ui->confirm_btn_ok),
      live_btn_pressed(ui, &ui->confirm_btn_ok), &ui->confirm_btn_ok);
}

void live_ui_render(LiveUiController *ui, SDL_Renderer *renderer,
                    CameraStream *camera, const CameraExposureStatus *status,
                    int pending_saves, int win_w, int win_h) {
  if (!ui || !renderer || !camera || !status) {
    return;
  }

  bool af_supported = camera_stream_is_af_supported(camera);

  /* 1. Aspect ratio mask, composition guide grid, shutter blackout, Touch AF
   * reticle, and Drive status overlays */
  render_aspect_mask(renderer, ui);
  render_composition_grid(renderer, ui);
  render_shutter_blackout(renderer, ui);
  render_af_reticle(renderer, ui, camera);
  render_drive_status_overlay(renderer, ui);

  /* 2. Top action bar (Top-left: Settings + Drive [+ Reset], Top-right: Quit) */
  int tx = 12;
  int ty = 10;
  int tgap = 8;
  int th = 38;
  SDL_Rect r;

  text_renderer_draw_button(renderer, "Settings", tx, ty, 104, th,
                            ui->settings_visible ? UI_BTN_STYLE_ACTIVE
                                                 : UI_BTN_STYLE_DEFAULT,
                            live_btn_hovered(ui, &ui->top_btn_settings),
                            live_btn_pressed(ui, &ui->top_btn_settings), &r);
  ui->top_btn_settings = r;
  tx += r.w + tgap;

  char top_drv_str[40];
  snprintf(top_drv_str, sizeof(top_drv_str), "Drive:%s [D]",
           drive_controller_get_hud_label(&ui->drive));
  text_renderer_draw_button(
      renderer, top_drv_str, tx, ty, 128, th,
      ui->active_popup == LIVE_POPUP_DRIVE
          ? UI_BTN_STYLE_ACTIVE
          : (ui->drive.mode_index != 0 ? UI_BTN_STYLE_ACCENT
                                       : UI_BTN_STYLE_DEFAULT),
      live_btn_hovered(ui, &ui->top_btn_drive),
      live_btn_pressed(ui, &ui->top_btn_drive), &r);
  ui->top_btn_drive = r;
  tx += r.w + tgap;

  if (ui->settings_visible) {
    text_renderer_draw_button(renderer, "Reset [R]", tx, ty, 96, th,
                              UI_BTN_STYLE_DEFAULT,
                              live_btn_hovered(ui, &ui->top_btn_reset),
                              live_btn_pressed(ui, &ui->top_btn_reset), &r);
    ui->top_btn_reset = r;
    tx += r.w + tgap;
  } else {
    ui->top_btn_reset = (SDL_Rect){0, 0, 0, 0};
  }

  int right_col_w = 98;
  int right_col_x = win_w - right_col_w - 12;

  if (ui->settings_visible) {
    text_renderer_draw_button(
        renderer, "Quit [Q]", right_col_x, ty, right_col_w, th,
        UI_BTN_STYLE_DANGER, live_btn_hovered(ui, &ui->top_btn_quit),
        live_btn_pressed(ui, &ui->top_btn_quit), &ui->top_btn_quit);
  } else {
    ui->top_btn_quit = (SDL_Rect){0, 0, 0, 0};
  }

  if (pending_saves > 0) {
    char save_lbl[48];
    snprintf(save_lbl, sizeof(save_lbl), "Saving: %d", pending_saves);
    SDL_Color fg = {255, 235, 110, 255};
    SDL_Color bg = {70, 50, 0, 215};
    SDL_Color bd = {255, 200, 50, 230};
    text_renderer_draw_badge(renderer, save_lbl, tx + 6, ty + 3, fg, bg, bd,
                             NULL);
  }

  /* 3. Right-edge large floating Shutter Button + Focus Button + Bottom-Right
   * Play Button */
  bool still_busy = camera_stream_is_still_pending(camera);
  int sh_w = right_col_w;
  int sh_h = 84;
  int af_h = 52;
  int af_gap = 10;
  int right_group_h = af_supported ? (sh_h + af_gap + af_h) : sh_h;
  int sh_x = right_col_x;
  int sh_y = (win_h - right_group_h) / 2;

  const char *sh_label = "SHOT";
  UiButtonStyle sh_style = UI_BTN_STYLE_DANGER;
  if (ui->drive.timer_active) {
    sh_label = "CANCEL";
    sh_style = UI_BTN_STYLE_ACCENT;
  } else if (ui->drive.interval_active || ui->drive.aeb_active) {
    sh_label = "STOP";
    sh_style = UI_BTN_STYLE_ACCENT;
  } else if (ui->drive.burst_active) {
    sh_label = "BURST";
    sh_style = UI_BTN_STYLE_ACTIVE;
  } else if (still_busy) {
    sh_label = "WAIT...";
    sh_style = UI_BTN_STYLE_ACCENT;
  }

  text_renderer_draw_button(renderer, sh_label, sh_x, sh_y, sh_w, sh_h,
                            sh_style, live_btn_hovered(ui, &ui->btn_shutter),
                            live_btn_pressed(ui, &ui->btn_shutter),
                            &ui->btn_shutter);

  if (af_supported) {
    CameraAfStatus af_st = camera_stream_get_af_status(camera);
    const char *af_lbl = "AF [F]";
    UiButtonStyle af_style = UI_BTN_STYLE_DEFAULT;
    if (af_st == CAMERA_AF_STATUS_SCANNING) {
      af_lbl = "AF... [F]";
      af_style = UI_BTN_STYLE_ACCENT;
    } else if (af_st == CAMERA_AF_STATUS_FOCUSED) {
      af_lbl = "AF OK [F]";
      af_style = UI_BTN_STYLE_SUCCESS;
    }
    int af_y = sh_y + sh_h + af_gap;
    text_renderer_draw_button(renderer, af_lbl, sh_x, af_y, sh_w, af_h,
                              af_style, live_btn_hovered(ui, &ui->top_btn_af),
                              live_btn_pressed(ui, &ui->top_btn_af),
                              &ui->top_btn_af);
  } else {
    ui->top_btn_af = (SDL_Rect){0, 0, 0, 0};
  }

  if (!ui->settings_visible) {
    render_bottom_status_bar(renderer, ui, status, win_w, win_h, right_col_x);
  } else {
    ui->bottom_status_rect = (SDL_Rect){0, 0, 0, 0};
  }

  text_renderer_draw_button(
      renderer, "Play [P]", right_col_x, win_h - th - 10, right_col_w, th,
      UI_BTN_STYLE_ACTIVE, live_btn_hovered(ui, &ui->top_btn_play),
      live_btn_pressed(ui, &ui->top_btn_play), &ui->top_btn_play);

  /* 4. Left-edge vertical shooting parameter column (shown only when
   * settings_visible is true) */
  if (!ui->settings_visible) {
    for (int i = 0; i < LIVE_HUD_BTN_COUNT; ++i) {
      ui->hud_btn_rects[i] = (SDL_Rect){0, 0, 0, 0};
    }
    if (ui->active_popup != LIVE_POPUP_DRIVE) {
      ui->active_popup = LIVE_POPUP_NONE;
    }
  } else {
    int bx = 12;
    int by = 56;
    int avail_h = win_h - by - 10;
    int bgap = avail_h >= 460 ? 5 : 3;
    int bh = (avail_h - (LIVE_HUD_BTN_COUNT - 1) * bgap) / LIVE_HUD_BTN_COUNT;
    if (bh > 38) {
      bh = 38;
    }
    if (bh < 26) {
      bh = 26;
    }

    char hud_labels[LIVE_HUD_BTN_COUNT][48];
    int bw = 156;
    for (int i = 0; i < LIVE_HUD_BTN_COUNT; ++i) {
      HUD_BUTTON_SPECS[i].format_label(ui, status, hud_labels[i],
                                       sizeof(hud_labels[i]));
      int w = calc_button_width(hud_labels[i], bw);
      if (w > bw) {
        bw = w;
      }
    }

    for (int i = 0; i < LIVE_HUD_BTN_COUNT; ++i) {
      const LiveHudButtonSpec *spec = &HUD_BUTTON_SPECS[i];
      UiButtonStyle style = UI_BTN_STYLE_DEFAULT;
      if (spec->popup_type != LIVE_POPUP_NONE &&
          ui->active_popup == spec->popup_type) {
        style = UI_BTN_STYLE_ACTIVE;
      } else if (spec->is_accent && spec->is_accent(ui, status)) {
        style = UI_BTN_STYLE_ACCENT;
      }
      text_renderer_draw_button(renderer, hud_labels[i], bx, by, bw, bh, style,
                                live_btn_hovered(ui, &ui->hud_btn_rects[i]),
                                live_btn_pressed(ui, &ui->hud_btn_rects[i]),
                                &r);
      ui->hud_btn_rects[i] = r;
      by += r.h + bgap;
    }
  }

  /* 5. Active parameter popup selector and modal confirmation dialog */
  render_live_popup(renderer, ui, win_w, win_h);
  render_confirm_dialog(renderer, ui, win_w, win_h);
}

static void execute_confirm_dialog(LiveUiController *ui, CameraStream *camera) {
  if (!ui) {
    return;
  }
  LiveConfirmDialogType dlg = ui->confirm_dialog;
  ui->confirm_dialog = LIVE_CONFIRM_NONE;
  if (dlg == LIVE_CONFIRM_QUIT) {
    live_ui_cancel_active_drive(ui, camera);
    ui->quit_requested = true;
  } else if (dlg == LIVE_CONFIRM_RESET) {
    live_ui_reset_all(ui, camera);
  }
}

bool live_ui_handle_key(LiveUiController *ui, CameraStream *camera,
                        PlaybackManager *playback_mgr,
                        AsyncSaveQueue *save_queue, SDL_Renderer *renderer,
                        const SDL_KeyboardEvent *key_event) {
  if (!ui || !camera || !key_event) {
    return false;
  }

  if (ui->confirm_dialog != LIVE_CONFIRM_NONE) {
    switch (key_event->keysym.sym) {
    case SDLK_ESCAPE:
    case SDLK_n:
      ui->confirm_dialog = LIVE_CONFIRM_NONE;
      return true;
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
    case SDLK_y:
      execute_confirm_dialog(ui, camera);
      return true;
    default:
      return true;
    }
  }

  bool shift_held = (key_event->keysym.mod & KMOD_SHIFT) != 0;

  switch (key_event->keysym.sym) {
  case SDLK_ESCAPE:
    if (live_ui_cancel_active_drive(ui, camera)) {
      return true;
    }
    if (ui->active_popup != LIVE_POPUP_NONE) {
      ui->active_popup = LIVE_POPUP_NONE;
      return true;
    }
    return false;

  case SDLK_p:
    live_ui_cancel_active_drive(ui, camera);
    ui->active_popup = LIVE_POPUP_NONE;
    if (playback_mgr && renderer) {
      playback_manager_enter_playback(playback_mgr, renderer, NULL);
    }
    return true;

  case SDLK_f:
    live_ui_trigger_af_at(ui, camera, -1.0f, -1.0f);
    return true;

  case SDLK_UP:
  case SDLK_RIGHTBRACKET:
    live_ui_step_ev(ui, camera, 1);
    return true;

  case SDLK_DOWN:
  case SDLK_LEFTBRACKET:
    live_ui_step_ev(ui, camera, -1);
    return true;

  case SDLK_i:
    live_ui_set_iso_index(ui, camera,
                          ui->iso_preset_index + (shift_held ? -1 : 1));
    return true;

  case SDLK_s:
  case SDLK_RIGHT: {
    int step = (key_event->keysym.sym == SDLK_s && shift_held) ? -1 : 1;
    live_ui_set_shutter_index(ui, camera, ui->shutter_preset_index + step);
    return true;
  }

  case SDLK_LEFT:
    live_ui_set_shutter_index(ui, camera, ui->shutter_preset_index - 1);
    return true;

  case SDLK_w:
    live_ui_set_wb_index(ui, camera,
                         ui->wb_preset_index + (shift_held ? -1 : 1));
    return true;

  case SDLK_k:
    live_ui_set_kelvin(ui, camera,
                       ui->wb_kelvin_value + (shift_held ? -500 : 500));
    return true;

  case SDLK_l:
    live_ui_toggle_awb_lock(ui, camera);
    return true;

  case SDLK_m:
    live_ui_set_metering_index(
        ui, camera, ui->metering_preset_index + (shift_held ? -1 : 1));
    return true;

  case SDLK_j:
    live_ui_set_quality_index(ui,
                              ui->quality_preset_index + (shift_held ? -1 : 1));
    return true;

  case SDLK_g:
    live_ui_set_grid_index(ui, ui->grid_mode_index + (shift_held ? -1 : 1));
    return true;

  case SDLK_a:
    live_ui_set_aspect_index(ui,
                             ui->aspect_mask_index + (shift_held ? -1 : 1));
    return true;

  case SDLK_d:
    live_ui_set_drive_index(
        ui, camera, ui->drive.mode_index + (shift_held ? -1 : 1));
    return true;

  case SDLK_r:
    live_ui_reset_all(ui, camera);
    return true;

  case SDLK_SPACE:
    ui->active_popup = LIVE_POPUP_NONE;
    if (drive_controller_handle_burst_key_down(&ui->drive, camera,
                                               save_queue)) {
      return true;
    }
    if (key_event->repeat != 0) {
      return true;
    }
    live_ui_request_shutter(ui, camera, save_queue);
    return true;

  default:
    return false;
  }
}

bool live_ui_handle_key_up(LiveUiController *ui, CameraStream *camera,
                           const SDL_KeyboardEvent *key_event) {
  (void)camera;
  if (!ui || !key_event) {
    return false;
  }
  if (key_event->keysym.sym == SDLK_SPACE) {
    return drive_controller_handle_burst_key_up(&ui->drive);
  }
  return false;
}

void live_ui_handle_pointer_down(LiveUiController *ui, CameraStream *camera,
                                 AsyncSaveQueue *save_queue, int x, int y,
                                 uint8_t button) {
  if (!ui) {
    return;
  }
  if (ui->confirm_dialog != LIVE_CONFIRM_NONE) {
    if (button == SDL_BUTTON_LEFT) {
      ui->pointer.x = x;
      ui->pointer.y = y;
      ui->pointer.down = true;
      ui->pointer.down_x = x;
      ui->pointer.down_y = y;
    }
    return;
  }
  if (button == SDL_BUTTON_LEFT) {
    ui->pointer.x = x;
    ui->pointer.y = y;
    ui->pointer.down = true;
    ui->pointer.down_x = x;
    ui->pointer.down_y = y;
    if (camera && ui_rect_contains(&ui->btn_shutter, x, y) &&
        drive_controller_handle_burst_pointer_down(&ui->drive, camera,
                                                   save_queue)) {
      ui->active_popup = LIVE_POPUP_NONE;
    }
  } else if (button == SDL_BUTTON_RIGHT && camera) {
    /* Right click steps backward on hovered Live HUD button */
    handle_live_wheel_or_step(ui, camera, -1, x, y);
  }
}

void live_ui_handle_pointer_move(LiveUiController *ui, int x, int y) {
  if (!ui) {
    return;
  }
  ui->pointer.x = x;
  ui->pointer.y = y;
}

void live_ui_handle_pointer_up(LiveUiController *ui, CameraStream *camera,
                               PlaybackManager *playback_mgr,
                               AsyncSaveQueue *save_queue,
                               SDL_Renderer *renderer, int x, int y) {
  if (!ui || !camera) {
    return;
  }

  int sx = ui->pointer.down_x;
  int sy = ui->pointer.down_y;
  ui->pointer.x = x;
  ui->pointer.y = y;
  ui->pointer.down = false;

  if (drive_controller_handle_burst_pointer_up(&ui->drive, camera)) {
    return;
  }

  if (ui->confirm_dialog != LIVE_CONFIRM_NONE) {
    if (ui_rect_clicked(&ui->confirm_btn_ok, sx, sy, x, y)) {
      execute_confirm_dialog(ui, camera);
      return;
    }
    if (ui_rect_clicked(&ui->confirm_btn_cancel, sx, sy, x, y) ||
        !ui_rect_contains(&ui->confirm_dlg_rect, x, y)) {
      ui->confirm_dialog = LIVE_CONFIRM_NONE;
      return;
    }
    return;
  }

  /* Top-left Settings toggle button is always interactive */
  if (ui_rect_clicked(&ui->top_btn_settings, sx, sy, x, y)) {
    ui->settings_visible = !ui->settings_visible;
    if (!ui->settings_visible && ui->active_popup != LIVE_POPUP_DRIVE) {
      ui->active_popup = LIVE_POPUP_NONE;
    }
    return;
  }

  /* Top bar Drive button opens/toggles the Drive Mode popup */
  if (ui_rect_clicked(&ui->top_btn_drive, sx, sy, x, y)) {
    toggle_popup(ui, LIVE_POPUP_DRIVE);
    return;
  }

  /* 1. Check active popup buttons first if open */
  if (ui->active_popup != LIVE_POPUP_NONE) {
    if (ui_rect_clicked(&ui->popup_btn_close, sx, sy, x, y)) {
      ui->active_popup = LIVE_POPUP_NONE;
      return;
    }

    if (handle_popup_click(ui, camera, sx, sy, x, y)) {
      return;
    }

    /* Absorb clicks inside the popup panel background */
    if (ui_rect_contains(&ui->popup_panel_rect, x, y)) {
      return;
    }
  }

  /* 2. Top bar buttons */
  if (ui_rect_clicked(&ui->top_btn_play, sx, sy, x, y)) {
    live_ui_cancel_active_drive(ui, camera);
    ui->active_popup = LIVE_POPUP_NONE;
    if (playback_mgr && renderer) {
      playback_manager_enter_playback(playback_mgr, renderer, NULL);
    }
    return;
  }

  if (ui_rect_clicked(&ui->top_btn_af, sx, sy, x, y)) {
    live_ui_trigger_af_at(ui, camera, -1.0f, -1.0f);
    return;
  }

  if (ui_rect_clicked(&ui->top_btn_reset, sx, sy, x, y)) {
    ui->active_popup = LIVE_POPUP_NONE;
    ui->confirm_dialog = LIVE_CONFIRM_RESET;
    return;
  }

  if (ui_rect_clicked(&ui->top_btn_quit, sx, sy, x, y)) {
    ui->active_popup = LIVE_POPUP_NONE;
    ui->confirm_dialog = LIVE_CONFIRM_QUIT;
    return;
  }

  /* 3. Right-edge Shutter Button */
  if (ui_rect_clicked(&ui->btn_shutter, sx, sy, x, y)) {
    ui->active_popup = LIVE_POPUP_NONE;
    live_ui_request_shutter(ui, camera, save_queue);
    return;
  }

  /* 4. Left-edge HUD parameter buttons (table-driven) */
  for (int i = 0; i < LIVE_HUD_BTN_COUNT; ++i) {
    if (ui_rect_clicked(&ui->hud_btn_rects[i], sx, sy, x, y)) {
      const LiveHudButtonSpec *spec = &HUD_BUTTON_SPECS[i];
      if (spec->on_click) {
        spec->on_click(ui, camera);
      } else if (spec->popup_type != LIVE_POPUP_NONE) {
        toggle_popup(ui, spec->popup_type);
      }
      return;
    }
  }

  /* 5. If popup was open and user tapped outside, close popup */
  if (ui->active_popup != LIVE_POPUP_NONE) {
    ui->active_popup = LIVE_POPUP_NONE;
    return;
  }

  /* Ignore taps on the display-only bottom exposure status bar */
  if (ui_rect_contains(&ui->bottom_status_rect, x, y)) {
    return;
  }

  /* 6. Tapping inside the active camera preview frame triggers Touch AF */
  const SDL_Rect *af_bounds =
      (ui->active_frame_rect.w > 0 && ui->active_frame_rect.h > 0)
          ? &ui->active_frame_rect
          : &ui->viewport_rect;
  if (ui_rect_contains(af_bounds, x, y) && abs(x - sx) < 24 &&
      abs(y - sy) < 24 && ui->viewport_rect.w > 0 && ui->viewport_rect.h > 0) {
    float nx = (float)(x - ui->viewport_rect.x) / (float)ui->viewport_rect.w;
    float ny = (float)(y - ui->viewport_rect.y) / (float)ui->viewport_rect.h;
    live_ui_trigger_af_at(ui, camera, nx, ny);
  }
}

void live_ui_handle_wheel(LiveUiController *ui, CameraStream *camera,
                          int wheel_y, int pointer_x, int pointer_y) {
  if (!ui || !camera || wheel_y == 0 ||
      ui->confirm_dialog != LIVE_CONFIRM_NONE) {
    return;
  }
  handle_live_wheel_or_step(ui, camera, wheel_y > 0 ? 1 : -1, pointer_x,
                            pointer_y);
}

void live_ui_clear_hover(LiveUiController *ui) {
  if (ui) {
    ui_pointer_clear_hover(&ui->pointer);
  }
}

bool live_ui_is_pointer_down(const LiveUiController *ui) {
  return ui && ui->pointer.down;
}

bool live_ui_get_pointer_pos(const LiveUiController *ui, int *out_x,
                             int *out_y) {
  if (!ui || ui->pointer.x < 0 || ui->pointer.y < 0) {
    return false;
  }
  if (out_x) {
    *out_x = ui->pointer.x;
  }
  if (out_y) {
    *out_y = ui->pointer.y;
  }
  return true;
}

void live_ui_set_viewport(LiveUiController *ui, const SDL_Rect *viewport) {
  if (ui && viewport) {
    ui->viewport_rect = *viewport;
  }
}
