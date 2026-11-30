#include "drive_controller.h"

#include <string.h>

#include <SDL2/SDL.h>

#include "app_log.h"

static const DrivePreset DRIVE_PRESETS[] = {
    {LIVE_DRIVE_SINGLE, "Single (単写)", "Single", "Single"},
    {LIVE_DRIVE_TIMER_2S, "Self-Timer 2s (2秒セルフタイマー)", "Timer 2s",
     "Timer 2s"},
    {LIVE_DRIVE_TIMER_10S, "Self-Timer 10s (10秒セルフタイマー)", "Timer 10s",
     "Timer 10s"},
    {LIVE_DRIVE_BURST, "Burst (連写モード)", "Burst", "Burst"},
    {LIVE_DRIVE_INTERVAL, "Interval (インターバル撮影)", "Interval",
     "Interval"},
    {LIVE_DRIVE_AEB, "AEB (3枚オートブラケティング)", "AEB(3f)", "AEB (3f)"},
};
static const int DRIVE_PRESET_COUNT =
    (int)(sizeof(DRIVE_PRESETS) / sizeof(DRIVE_PRESETS[0]));

static const IntervalSecPreset INTERVAL_SEC_PRESETS[] = {
    {1, "1s"},     {2, "2s"},     {3, "3s"},     {5, "5s"},
    {10, "10s"},   {30, "30s"},   {60, "1m"},    {300, "5m"},
    {600, "10m"},  {1800, "30m"}, {3600, "60m"},
};
static const int INTERVAL_SEC_PRESET_COUNT =
    (int)(sizeof(INTERVAL_SEC_PRESETS) / sizeof(INTERVAL_SEC_PRESETS[0]));

static const IntervalShotPreset INTERVAL_SHOT_PRESETS[] = {
    {5, "5f"},     {10, "10f"},   {30, "30f"},     {60, "60f"},
    {120, "120f"}, {300, "300f"}, {0, "Inf"},
};
static const int INTERVAL_SHOT_PRESET_COUNT =
    (int)(sizeof(INTERVAL_SHOT_PRESETS) / sizeof(INTERVAL_SHOT_PRESETS[0]));

static const AebStepPreset AEB_STEP_PRESETS[] = {
    {1, "+/-0.3 EV", "±0.3 EV (1/3 EV)"},
    {2, "+/-0.7 EV", "±0.7 EV (2/3 EV)"},
    {3, "+/-1.0 EV", "±1.0 EV"},
    {6, "+/-2.0 EV", "±2.0 EV"},
};
static const int AEB_STEP_PRESET_COUNT =
    (int)(sizeof(AEB_STEP_PRESETS) / sizeof(AEB_STEP_PRESETS[0]));

static int wrap_index(int idx, int count) {
  if (count <= 0) {
    return 0;
  }
  return (idx % count + count) % count;
}

static bool trigger_single_capture(CameraStream *camera,
                                   AsyncSaveQueue *save_queue,
                                   AudioBeep *audio) {
  if (camera_stream_is_still_pending(camera)) {
    APP_LOG_INFO("[-] 撮影処理中です...");
    return false;
  }
  if (async_save_queue_get_pending_count(save_queue) >=
      ASYNC_SAVE_QUEUE_CAPACITY) {
    APP_LOG_WARN("[警告] 保存キューが満杯です。書き込み完了をお待ちください。");
    return false;
  }
  if (camera_stream_request_still(camera)) {
    audio_beep_play(audio, 1320.0f, 55, 0.25f);
    return true;
  }
  return false;
}

int drive_preset_count(void) { return DRIVE_PRESET_COUNT; }

const DrivePreset *drive_preset_get(int index) {
  if (index < 0 || index >= DRIVE_PRESET_COUNT) {
    return &DRIVE_PRESETS[0];
  }
  return &DRIVE_PRESETS[index];
}

int drive_interval_sec_preset_count(void) { return INTERVAL_SEC_PRESET_COUNT; }

const IntervalSecPreset *drive_interval_sec_preset_get(int index) {
  if (index < 0 || index >= INTERVAL_SEC_PRESET_COUNT) {
    return &INTERVAL_SEC_PRESETS[3];
  }
  return &INTERVAL_SEC_PRESETS[index];
}

int drive_interval_shot_preset_count(void) {
  return INTERVAL_SHOT_PRESET_COUNT;
}

const IntervalShotPreset *drive_interval_shot_preset_get(int index) {
  if (index < 0 || index >= INTERVAL_SHOT_PRESET_COUNT) {
    return &INTERVAL_SHOT_PRESETS[2];
  }
  return &INTERVAL_SHOT_PRESETS[index];
}

int drive_aeb_step_preset_count(void) { return AEB_STEP_PRESET_COUNT; }

const AebStepPreset *drive_aeb_step_preset_get(int index) {
  if (index < 0 || index >= AEB_STEP_PRESET_COUNT) {
    return &AEB_STEP_PRESETS[2];
  }
  return &AEB_STEP_PRESETS[index];
}

void drive_controller_init(DriveController *dc) {
  if (!dc) {
    return;
  }
  memset(dc, 0, sizeof(*dc));
  dc->mode_index = 0;
  dc->interval_sec_index = 3;   /* Default: 5s */
  dc->interval_shots_index = 2; /* Default: 30 shots */
  dc->aeb_step_index = 2;       /* Default: +/-1.0 EV */
}

void drive_controller_reset(DriveController *dc, CameraStream *camera,
                            AudioBeep *audio, int *io_ev_step_index) {
  if (!dc) {
    return;
  }
  drive_controller_cancel(dc, camera, audio, io_ev_step_index);
  dc->mode_index = 0;
  dc->interval_sec_index = 3;   /* 5s */
  dc->interval_shots_index = 2; /* 30 shots */
  dc->aeb_step_index = 2;       /* +/-1.0 EV */
}

LiveDriveMode drive_controller_get_mode(const DriveController *dc) {
  if (!dc || dc->mode_index < 0 || dc->mode_index >= DRIVE_PRESET_COUNT) {
    return LIVE_DRIVE_SINGLE;
  }
  return DRIVE_PRESETS[dc->mode_index].mode;
}

const char *drive_controller_get_hud_label(const DriveController *dc) {
  if (!dc || dc->mode_index < 0 || dc->mode_index >= DRIVE_PRESET_COUNT) {
    return DRIVE_PRESETS[0].hud_label;
  }
  return DRIVE_PRESETS[dc->mode_index].hud_label;
}

void drive_controller_set_mode_index(DriveController *dc, CameraStream *camera,
                                     AudioBeep *audio, int *io_ev_step_index,
                                     int idx) {
  if (!dc) {
    return;
  }
  drive_controller_cancel(dc, camera, audio, io_ev_step_index);
  dc->mode_index = wrap_index(idx, DRIVE_PRESET_COUNT);
  APP_LOG_INFO("[-] ドライブモード: %s", DRIVE_PRESETS[dc->mode_index].name);
}

void drive_controller_set_interval_sec_index(DriveController *dc, int idx) {
  if (!dc) {
    return;
  }
  dc->interval_sec_index = wrap_index(idx, INTERVAL_SEC_PRESET_COUNT);
  APP_LOG_INFO("[-] インターバル撮影間隔: %s (%d秒)",
               INTERVAL_SEC_PRESETS[dc->interval_sec_index].label,
               INTERVAL_SEC_PRESETS[dc->interval_sec_index].seconds);
}

void drive_controller_set_interval_shots_index(DriveController *dc, int idx) {
  if (!dc) {
    return;
  }
  dc->interval_shots_index = wrap_index(idx, INTERVAL_SHOT_PRESET_COUNT);
  int cnt = INTERVAL_SHOT_PRESETS[dc->interval_shots_index].count;
  if (cnt == 0) {
    APP_LOG_INFO("[-] インターバル総撮影枚数: 無制限 (Inf)");
  } else {
    APP_LOG_INFO("[-] インターバル総撮影枚数: %d枚", cnt);
  }
}

void drive_controller_set_aeb_step_index(DriveController *dc, int idx) {
  if (!dc) {
    return;
  }
  dc->aeb_step_index = wrap_index(idx, AEB_STEP_PRESET_COUNT);
  APP_LOG_INFO("[-] オートブラケティング (AEB) ステップ幅: %s",
               AEB_STEP_PRESETS[dc->aeb_step_index].desc);
}

bool drive_controller_cancel(DriveController *dc, CameraStream *camera,
                             AudioBeep *audio, int *io_ev_step_index) {
  if (!dc) {
    return false;
  }
  bool cancelled = false;
  if (dc->timer_active) {
    dc->timer_active = false;
    audio_beep_clear(audio);
    audio_beep_play(audio, 440.0f, 80, 0.20f);
    APP_LOG_INFO("[-] セルフタイマーをキャンセルしました。");
    cancelled = true;
  }
  if (dc->burst_active || dc->burst_held_by_key || dc->burst_held_by_pointer) {
    dc->burst_active = false;
    dc->burst_held_by_key = false;
    dc->burst_keyup_pending = false;
    dc->burst_held_by_pointer = false;
    if (camera) {
      camera_stream_set_burst_mode(camera, false);
    }
    APP_LOG_INFO("[-] 連写終了 (計 %d 枚撮影)。", dc->burst_shot_count);
    cancelled = true;
  }
  if (dc->interval_active) {
    dc->interval_active = false;
    dc->interval_waiting_capture = false;
    audio_beep_play(audio, 440.0f, 80, 0.20f);
    APP_LOG_INFO("[-] インターバル撮影を停止しました (計 %d 枚撮影)。",
                 dc->interval_shots_taken);
    cancelled = true;
  }
  if (dc->aeb_active) {
    dc->aeb_active = false;
    dc->aeb_waiting_settle = false;
    dc->aeb_waiting_capture = false;
    if (io_ev_step_index) {
      *io_ev_step_index = dc->aeb_base_ev_step;
    }
    float restored_ev = (float)dc->aeb_base_ev_step / 3.0f;
    if (camera) {
      camera_stream_set_ev(camera, restored_ev);
    }
    audio_beep_play(audio, 440.0f, 80, 0.20f);
    APP_LOG_INFO("[-] オートブラケティング (AEB) を中断し、基準EV (%+.1f) "
                 "を復元しました。",
                 restored_ev);
    cancelled = true;
  }
  return cancelled;
}

static void drive_controller_start_burst(DriveController *dc,
                                         CameraStream *camera,
                                         AsyncSaveQueue *save_queue) {
  if (!dc || !camera || dc->burst_active) {
    return;
  }
  if (async_save_queue_get_pending_count(save_queue) >=
      ASYNC_SAVE_QUEUE_CAPACITY) {
    APP_LOG_WARN("[警告] 保存キューが満杯です。書き込み完了をお待ちください。");
    return;
  }
  dc->burst_active = true;
  dc->burst_shot_count = 0;
  camera_stream_set_burst_mode(camera, true);
  APP_LOG_INFO("[-] 連写モード開始 (シャッター長押し中)...");
}

static void drive_controller_stop_burst(DriveController *dc,
                                        CameraStream *camera) {
  if (!dc || !dc->burst_active) {
    return;
  }
  dc->burst_active = false;
  if (camera) {
    camera_stream_set_burst_mode(camera, false);
  }
  APP_LOG_INFO("[-] 連写モード終了 (計 %d 枚撮影)。", dc->burst_shot_count);
}

bool drive_controller_handle_burst_key_down(DriveController *dc,
                                            CameraStream *camera,
                                            AsyncSaveQueue *save_queue) {
  if (!dc || drive_controller_get_mode(dc) != LIVE_DRIVE_BURST) {
    return false;
  }
  dc->burst_held_by_key = true;
  dc->burst_keyup_pending = false;
  if (!dc->burst_active) {
    drive_controller_start_burst(dc, camera, save_queue);
  }
  return true;
}

bool drive_controller_handle_burst_key_up(DriveController *dc) {
  if (!dc || !dc->burst_held_by_key) {
    return false;
  }
  dc->burst_keyup_pending = true;
  dc->burst_keyup_ms = SDL_GetTicks();
  return true;
}

bool drive_controller_handle_burst_pointer_down(DriveController *dc,
                                                CameraStream *camera,
                                                AsyncSaveQueue *save_queue) {
  if (!dc || !camera || drive_controller_get_mode(dc) != LIVE_DRIVE_BURST) {
    return false;
  }
  dc->burst_held_by_pointer = true;
  drive_controller_start_burst(dc, camera, save_queue);
  return true;
}

bool drive_controller_handle_burst_pointer_up(DriveController *dc,
                                              CameraStream *camera) {
  if (!dc || !dc->burst_held_by_pointer) {
    return false;
  }
  dc->burst_held_by_pointer = false;
  if (!dc->burst_held_by_key) {
    drive_controller_stop_burst(dc, camera);
  }
  return true;
}

void drive_controller_request_shutter(DriveController *dc, CameraStream *camera,
                                      AsyncSaveQueue *save_queue,
                                      AudioBeep *audio, int *io_ev_step_index) {
  if (!dc || !camera) {
    return;
  }

  /* If a timer, interval, or AEB sequence is currently active, pressing
   * shutter cancels/stops it. */
  if (dc->timer_active || dc->interval_active || dc->aeb_active) {
    drive_controller_cancel(dc, camera, audio, io_ev_step_index);
    return;
  }

  LiveDriveMode dmode = drive_controller_get_mode(dc);
  switch (dmode) {
  case LIVE_DRIVE_TIMER_2S:
  case LIVE_DRIVE_TIMER_10S: {
    uint32_t dur_ms = (dmode == LIVE_DRIVE_TIMER_2S) ? 2000U : 10000U;
    dc->timer_active = true;
    dc->timer_duration_ms = dur_ms;
    dc->timer_start_ms = SDL_GetTicks();
    dc->timer_last_beep_ms = dc->timer_start_ms;
    audio_beep_play(audio, 880.0f, 70, 0.25f);
    APP_LOG_INFO("[-] セルフタイマー開始 (%u秒)... "
                 "[Space/Esc/CANCELで中断]",
                 dur_ms / 1000U);
    break;
  }

  case LIVE_DRIVE_BURST:
    /* If triggered as a single tap without hold state, take 1 shot */
    if (!dc->burst_active) {
      trigger_single_capture(camera, save_queue, audio);
    }
    break;

  case LIVE_DRIVE_INTERVAL: {
    int sec = INTERVAL_SEC_PRESETS[dc->interval_sec_index].seconds;
    int target = INTERVAL_SHOT_PRESETS[dc->interval_shots_index].count;
    dc->interval_active = true;
    dc->interval_shots_taken = 0;
    dc->interval_target_shots = target;
    dc->interval_step_ms = (uint32_t)sec * 1000U;
    dc->interval_next_shot_ms = SDL_GetTicks();
    dc->interval_waiting_capture = false;
    audio_beep_play(audio, 987.77f, 65, 0.25f);
    if (target > 0) {
      APP_LOG_INFO(
          "[-] インターバル撮影を開始しました (間隔: %d秒, 総枚数: %d枚)",
          sec, target);
    } else {
      APP_LOG_INFO(
          "[-] インターバル撮影を開始しました (間隔: %d秒, 枚数: 無制限)",
          sec);
    }
    break;
  }

  case LIVE_DRIVE_AEB: {
    if (camera_stream_is_still_pending(camera) ||
        async_save_queue_get_pending_count(save_queue) >=
            ASYNC_SAVE_QUEUE_CAPACITY - 2) {
      APP_LOG_WARN(
          "[警告] AEB撮影を開始できません (カメラまたは保存キューが処理中"
          "です)。");
      return;
    }
    int step = AEB_STEP_PRESETS[dc->aeb_step_index].ev_steps;
    int base = io_ev_step_index ? *io_ev_step_index : 0;
    int under = base - step;
    if (under < -9) {
      under = -9;
    }
    int over = base + step;
    if (over > 9) {
      over = 9;
    }
    dc->aeb_base_ev_step = base;
    dc->aeb_target_ev_steps[0] = base;
    dc->aeb_target_ev_steps[1] = under;
    dc->aeb_target_ev_steps[2] = over;
    dc->aeb_shot_index = 0;
    dc->aeb_active = true;

    APP_LOG_INFO(
        "[-] オートブラケティング (AEB) 3枚連続撮影を開始します "
        "(1枚目: %+.1f EV, 2枚目: %+.1f EV, 3枚目: %+.1f EV)...",
        (float)base / 3.0f, (float)under / 3.0f, (float)over / 3.0f);

    if (camera_stream_request_still(camera)) {
      dc->aeb_waiting_settle = false;
      dc->aeb_waiting_capture = true;
      audio_beep_play(audio, 1200.0f, 45, 0.24f);
    } else {
      dc->aeb_waiting_settle = true;
      dc->aeb_waiting_capture = false;
      dc->aeb_settle_start_seq = camera_stream_get_frame_sequence(camera);
      dc->aeb_settle_start_ms = SDL_GetTicks();
    }
    break;
  }

  case LIVE_DRIVE_SINGLE:
  default:
    trigger_single_capture(camera, save_queue, audio);
    break;
  }
}

void drive_controller_update(DriveController *dc, CameraStream *camera,
                             AsyncSaveQueue *save_queue, AudioBeep *audio) {
  if (!dc || !camera) {
    return;
  }

  uint32_t now = SDL_GetTicks();

  /* 1. Self-timer countdown & synthesized sine-wave beep */
  if (dc->timer_active) {
    uint32_t elapsed = now - dc->timer_start_ms;
    if (elapsed >= dc->timer_duration_ms) {
      dc->timer_active = false;
      trigger_single_capture(camera, save_queue, audio);
    } else {
      uint32_t rem_ms = dc->timer_duration_ms - elapsed;
      uint32_t beep_interval = (rem_ms <= 2000U) ? 250U : 1000U;
      if (SDL_TICKS_PASSED(now, dc->timer_last_beep_ms + beep_interval)) {
        dc->timer_last_beep_ms = now;
        if (rem_ms <= 2000U) {
          audio_beep_play(audio, 1046.5f, 45, 0.25f);
        } else {
          audio_beep_play(audio, 880.0f, 65, 0.22f);
        }
      }
    }
  }

  /* 2. Continuous Burst Mode management */
  if (dc->burst_active) {
    if (dc->burst_held_by_key && dc->burst_keyup_pending &&
        SDL_TICKS_PASSED(now, dc->burst_keyup_ms + 120U)) {
      dc->burst_held_by_key = false;
      dc->burst_keyup_pending = false;
    }
    if (!dc->burst_held_by_key && !dc->burst_held_by_pointer) {
      drive_controller_stop_burst(dc, camera);
    } else {
      int pending = async_save_queue_get_pending_count(save_queue);
      if (pending >= ASYNC_SAVE_QUEUE_CAPACITY - 1) {
        /* Temporarily throttle burst stream when save queue is full */
        if (camera_stream_is_burst_mode(camera)) {
          camera_stream_set_burst_mode(camera, false);
        }
      } else {
        if (!camera_stream_is_burst_mode(camera)) {
          camera_stream_set_burst_mode(camera, true);
        }
      }
    }
  }

  /* 3. Interval shooting scheduler */
  if (dc->interval_active && !dc->interval_waiting_capture) {
    if (SDL_TICKS_PASSED(now, dc->interval_next_shot_ms)) {
      if (!camera_stream_is_still_pending(camera) &&
          async_save_queue_get_pending_count(save_queue) <
              ASYNC_SAVE_QUEUE_CAPACITY) {
        if (camera_stream_request_still(camera)) {
          dc->interval_waiting_capture = true;
          dc->interval_next_shot_ms = now + dc->interval_step_ms;
          audio_beep_play(audio, 1320.0f, 45, 0.22f);
        }
      }
    }
  }

  /* 4. Auto Exposure Bracketing (AEB) exposure settle & trigger */
  if (dc->aeb_active && dc->aeb_waiting_settle && !dc->aeb_waiting_capture) {
    uint64_t cur_seq = camera_stream_get_frame_sequence(camera);
    bool frames_settled = (cur_seq >= dc->aeb_settle_start_seq + 4ULL);
    bool time_settled = SDL_TICKS_PASSED(now, dc->aeb_settle_start_ms + 150U);
    if ((frames_settled || time_settled) &&
        !camera_stream_is_still_pending(camera) &&
        async_save_queue_get_pending_count(save_queue) <
            ASYNC_SAVE_QUEUE_CAPACITY) {
      if (camera_stream_request_still(camera)) {
        dc->aeb_waiting_settle = false;
        dc->aeb_waiting_capture = true;
        audio_beep_play(audio, 1200.0f, 45, 0.24f);
      }
    }
  }
}

bool drive_controller_on_still_captured(DriveController *dc,
                                        CameraStream *camera, AudioBeep *audio,
                                        CameraCapturedStill *still,
                                        int *io_ev_step_index) {
  if (!dc) {
    return true;
  }

  /* 1. Burst Mode: count shot, click sound, suppress Quick Review while held */
  if (dc->burst_active ||
      drive_controller_get_mode(dc) == LIVE_DRIVE_BURST) {
    dc->burst_shot_count++;
    audio_beep_play(audio, 1480.0f, 22, 0.16f);
    APP_LOG_INFO("[-] 連写キャプチャ: %d 枚目", dc->burst_shot_count);
    if (dc->burst_active) {
      return false;
    }
    return true;
  }

  /* 2. Interval Shooting: advance counter, suppress Quick Review until final
   * shot */
  if (dc->interval_active) {
    dc->interval_waiting_capture = false;
    dc->interval_shots_taken++;
    if (dc->interval_target_shots > 0) {
      APP_LOG_INFO("[-] インターバル撮影: %d / %d 枚目完了",
                   dc->interval_shots_taken, dc->interval_target_shots);
      if (dc->interval_shots_taken >= dc->interval_target_shots) {
        dc->interval_active = false;
        audio_beep_play(audio, 1567.98f, 110, 0.28f);
        APP_LOG_INFO("[-] インターバル撮影が完了しました (計 %d 枚)。",
                     dc->interval_shots_taken);
        return true;
      }
    } else {
      APP_LOG_INFO("[-] インターバル撮影: %d 枚目完了 (無制限モード)",
                   dc->interval_shots_taken);
    }
    return false;
  }

  /* 3. Auto Exposure Bracketing (AEB): advance across 3 bracketed shots */
  if (dc->aeb_active) {
    dc->aeb_waiting_capture = false;
    int idx = dc->aeb_shot_index;
    if (idx < 0 || idx > 2) {
      idx = 0;
    }
    float shot_ev = (float)dc->aeb_target_ev_steps[idx] / 3.0f;
    if (still) {
      still->exp_status.ev_compensation = shot_ev;
    }
    APP_LOG_INFO("[-] AEB撮影: %d / 3 枚目完了 (%+.1f EV)", idx + 1, shot_ev);

    if (idx < 2) {
      dc->aeb_shot_index = idx + 1;
      float next_ev = (float)dc->aeb_target_ev_steps[dc->aeb_shot_index] / 3.0f;
      if (camera) {
        camera_stream_set_ev(camera, next_ev);
        dc->aeb_settle_start_seq = camera_stream_get_frame_sequence(camera);
      }
      dc->aeb_settle_start_ms = SDL_GetTicks();
      dc->aeb_waiting_settle = true;
      return false;
    } else {
      /* 3rd shot complete: restore base EV */
      dc->aeb_active = false;
      dc->aeb_waiting_settle = false;
      if (io_ev_step_index) {
        *io_ev_step_index = dc->aeb_base_ev_step;
      }
      float restored_ev = (float)dc->aeb_base_ev_step / 3.0f;
      if (camera) {
        camera_stream_set_ev(camera, restored_ev);
      }
      audio_beep_play(audio, 1567.98f, 100, 0.26f);
      APP_LOG_INFO(
          "[-] AEB 3枚連続撮影が完了しました (基準EV %+.1f に復帰)。",
          restored_ev);
      return true;
    }
  }

  return true;
}
