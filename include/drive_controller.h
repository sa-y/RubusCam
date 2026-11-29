#ifndef DRIVE_CONTROLLER_H
#define DRIVE_CONTROLLER_H

#include <stdbool.h>
#include <stdint.h>

#include "async_save_queue.h"
#include "audio_beep.h"
#include "camera_stream.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Drive & special shooting modes (Phase 4).
 */
typedef enum LiveDriveMode {
  LIVE_DRIVE_SINGLE = 0,    /* Single shot (default) */
  LIVE_DRIVE_TIMER_2S = 1,  /* 2-second self-timer */
  LIVE_DRIVE_TIMER_10S = 2, /* 10-second self-timer */
  LIVE_DRIVE_BURST = 3,     /* Continuous burst shooting while held */
  LIVE_DRIVE_INTERVAL = 4,  /* Intervalometer (auto time-lapse stills) */
  LIVE_DRIVE_AEB = 5        /* Auto Exposure Bracketing (3 shots: 0, -, +) */
} LiveDriveMode;

typedef struct DrivePreset {
  LiveDriveMode mode;
  const char *name;
  const char *hud_label;
  const char *popup_label;
} DrivePreset;

typedef struct IntervalSecPreset {
  int seconds;
  const char *label;
} IntervalSecPreset;

typedef struct IntervalShotPreset {
  int count; /* 0 = Unlimited */
  const char *label;
} IntervalShotPreset;

typedef struct AebStepPreset {
  int ev_steps; /* in 1/3 EV increments */
  const char *label;
  const char *desc;
} AebStepPreset;

/*
 * State machine for self-timer, continuous burst, intervalometer, and AEB.
 */
typedef struct DriveController {
  /* Drive & sub-option preset indices */
  int mode_index;
  int interval_sec_index;
  int interval_shots_index;
  int aeb_step_index;

  /* Self-timer runtime state */
  bool timer_active;
  uint32_t timer_start_ms;
  uint32_t timer_duration_ms;
  uint32_t timer_last_beep_ms;

  /* Burst shooting runtime state */
  bool burst_active;
  bool burst_held_by_key;
  bool burst_keyup_pending;
  uint32_t burst_keyup_ms;
  bool burst_held_by_pointer;
  int burst_shot_count;

  /* Interval shooting runtime state */
  bool interval_active;
  int interval_shots_taken;
  int interval_target_shots;
  uint32_t interval_step_ms;
  uint32_t interval_next_shot_ms;
  bool interval_waiting_capture;

  /* Auto Exposure Bracketing (AEB) runtime state */
  bool aeb_active;
  int aeb_shot_index;
  int aeb_base_ev_step;
  int aeb_target_ev_steps[3];
  bool aeb_waiting_settle;
  bool aeb_waiting_capture;
  uint64_t aeb_settle_start_seq;
  uint32_t aeb_settle_start_ms;
} DriveController;

/* Preset metadata accessors */
int drive_preset_count(void);
const DrivePreset *drive_preset_get(int index);

int drive_interval_sec_preset_count(void);
const IntervalSecPreset *drive_interval_sec_preset_get(int index);

int drive_interval_shot_preset_count(void);
const IntervalShotPreset *drive_interval_shot_preset_get(int index);

int drive_aeb_step_preset_count(void);
const AebStepPreset *drive_aeb_step_preset_get(int index);

/* Lifecycle & configuration */
void drive_controller_init(DriveController *dc);
void drive_controller_reset(DriveController *dc, CameraStream *camera,
                            AudioBeep *audio, int *io_ev_step_index);

LiveDriveMode drive_controller_get_mode(const DriveController *dc);
const char *drive_controller_get_hud_label(const DriveController *dc);

void drive_controller_set_mode_index(DriveController *dc, CameraStream *camera,
                                     AudioBeep *audio, int *io_ev_step_index,
                                     int idx);
void drive_controller_set_interval_sec_index(DriveController *dc, int idx);
void drive_controller_set_interval_shots_index(DriveController *dc, int idx);
void drive_controller_set_aeb_step_index(DriveController *dc, int idx);

/* Active sequence & shutter control */
bool drive_controller_cancel(DriveController *dc, CameraStream *camera,
                             AudioBeep *audio, int *io_ev_step_index);
void drive_controller_request_shutter(DriveController *dc, CameraStream *camera,
                                      AsyncSaveQueue *save_queue,
                                      AudioBeep *audio, int *io_ev_step_index);

void drive_controller_start_burst(DriveController *dc, CameraStream *camera,
                                  AsyncSaveQueue *save_queue);
void drive_controller_stop_burst(DriveController *dc, CameraStream *camera);

bool drive_controller_handle_burst_key_down(DriveController *dc,
                                            CameraStream *camera,
                                            AsyncSaveQueue *save_queue);
bool drive_controller_handle_burst_key_up(DriveController *dc);
bool drive_controller_handle_burst_pointer_down(DriveController *dc,
                                                CameraStream *camera,
                                                AsyncSaveQueue *save_queue);
bool drive_controller_handle_burst_pointer_up(DriveController *dc,
                                              CameraStream *camera);

/* Per-frame update & capture completion hook */
void drive_controller_update(DriveController *dc, CameraStream *camera,
                             AsyncSaveQueue *save_queue, AudioBeep *audio);
bool drive_controller_on_still_captured(DriveController *dc,
                                        CameraStream *camera, AudioBeep *audio,
                                        CameraCapturedStill *still,
                                        int *io_ev_step_index);

#ifdef __cplusplus
}
#endif

#endif /* DRIVE_CONTROLLER_H */
