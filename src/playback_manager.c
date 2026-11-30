#include "playback_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>

#include "app_log.h"
#include "image_utils.h"
#include "text_renderer.h"

static const float ZOOM_FACTORS[] = {1.0f, 2.0f, 4.0f, 8.0f};
static const int ZOOM_STEP_COUNT =
    (int)(sizeof(ZOOM_FACTORS) / sizeof(ZOOM_FACTORS[0]));

int playback_get_zoom_step_count(void) { return ZOOM_STEP_COUNT; }

float playback_get_zoom_factor(int zoom_step_index) {
  if (zoom_step_index < 0 || zoom_step_index >= ZOOM_STEP_COUNT) {
    return ZOOM_FACTORS[0];
  }
  return ZOOM_FACTORS[zoom_step_index];
}

int playback_get_grid_cells_per_page(PlayViewMode view_mode) {
  if (view_mode == PLAY_VIEW_GRID_4X4) {
    return 16;
  }
  return 9; /* PLAY_VIEW_GRID_3X3 */
}

int playback_get_grid_columns(PlayViewMode view_mode) {
  if (view_mode == PLAY_VIEW_GRID_4X4) {
    return 4;
  }
  return 3; /* PLAY_VIEW_GRID_3X3 */
}

static void set_toast(PlaybackManager *pm, const char *msg,
                      uint32_t duration_ms) {
  if (!pm || !msg) {
    return;
  }
  snprintf(pm->toast_message, sizeof(pm->toast_message), "%s", msg);
  pm->toast_expire_ms = SDL_GetTicks() + duration_ms;
}

static void free_current_texture(PlaybackManager *pm) {
  if (!pm) {
    return;
  }
  if (pm->current_texture) {
    SDL_DestroyTexture(pm->current_texture);
    pm->current_texture = NULL;
  }
  pm->current_tex_w = 0;
  pm->current_tex_h = 0;
}

static void free_grid_textures(PlaybackManager *pm) {
  if (!pm) {
    return;
  }
  for (int i = 0; i < PLAYBACK_MAX_GRID_CELLS; ++i) {
    if (pm->grid_textures[i]) {
      SDL_DestroyTexture(pm->grid_textures[i]);
      pm->grid_textures[i] = NULL;
    }
    pm->grid_tex_w[i] = 0;
    pm->grid_tex_h[i] = 0;
  }
  pm->cached_grid_page = -1;
}

/* --------------------------------------------------------------------------
 * Metadata Cache & Exif Resolution
 * -------------------------------------------------------------------------- */

static void parse_jpeg_metadata(PlaybackManager *pm, const DcfMediaEntry *entry,
                                PhotoMetadata *out_meta) {
  memset(out_meta, 0, sizeof(*out_meta));
  if (!entry) {
    return;
  }

  /* 1. Check in-session capture metadata cache first as baseline */
  if (pm) {
    for (size_t i = 0; i < PLAYBACK_META_CACHE_SIZE; ++i) {
      const CaptureMetaRecord *rec = &pm->meta_cache[i];
      if (rec->filepath[0] != '\0' &&
          strcmp(rec->filepath, entry->filepath) == 0) {
        exif_reader_populate_from_exposure(out_meta, rec->width, rec->height,
                                           &rec->exp_status);
        snprintf(out_meta->camera_model, sizeof(out_meta->camera_model),
                 "RubusCam (libcamera)");
        break;
      }
    }
  }

  /* 2. Inspect JPEG markers (SOF0/SOF2 for dimensions, APP1 for Exif) */
  exif_reader_parse_jpeg(entry->filepath, out_meta);

  /* 3. Format fallback timestamp from file mtime if Exif DateTime was absent */
  if (out_meta->datetime_str[0] == '\0' && entry->mtime_sec > 0) {
    time_t t = (time_t)entry->mtime_sec;
    struct tm tm_buf;
    localtime_r(&t, &tm_buf);
    strftime(out_meta->datetime_str, sizeof(out_meta->datetime_str),
             "%Y:%m:%d %H:%M:%S", &tm_buf);
  }
}

static void record_capture_metadata(PlaybackManager *pm, const char *filepath,
                                    int width, int height,
                                    const CameraExposureStatus *exp_status) {
  if (!pm || !filepath) {
    return;
  }
  CaptureMetaRecord *rec = &pm->meta_cache[pm->meta_cache_next];
  pm->meta_cache_next = (pm->meta_cache_next + 1) % PLAYBACK_META_CACHE_SIZE;

  snprintf(rec->filepath, sizeof(rec->filepath), "%s", filepath);
  rec->width = width;
  rec->height = height;
  if (exp_status) {
    rec->exp_status = *exp_status;
  } else {
    memset(&rec->exp_status, 0, sizeof(rec->exp_status));
  }
}

/* --------------------------------------------------------------------------
 * Zoom/Pan & Image / Thumbnail Loading
 * -------------------------------------------------------------------------- */

void playback_reset_zoom_and_pan(PlaybackManager *pm) {
  if (!pm) {
    return;
  }
  pm->zoom_step_index = 0;
  pm->pan_center_x = 0.5f;
  pm->pan_center_y = 0.5f;
}

void playback_clamp_pan_center(PlaybackManager *pm) {
  if (!pm) {
    return;
  }
  float zoom = playback_get_zoom_factor(pm->zoom_step_index);
  if (zoom <= 1.0f) {
    pm->pan_center_x = 0.5f;
    pm->pan_center_y = 0.5f;
    return;
  }
  float half_span = 0.5f / zoom;
  if (pm->pan_center_x < half_span) {
    pm->pan_center_x = half_span;
  } else if (pm->pan_center_x > 1.0f - half_span) {
    pm->pan_center_x = 1.0f - half_span;
  }
  if (pm->pan_center_y < half_span) {
    pm->pan_center_y = half_span;
  } else if (pm->pan_center_y > 1.0f - half_span) {
    pm->pan_center_y = 1.0f - half_span;
  }
}

bool playback_load_current_photo(PlaybackManager *pm, SDL_Renderer *renderer) {
  if (!pm || !renderer) {
    return false;
  }

  free_current_texture(pm);
  playback_reset_zoom_and_pan(pm);
  memset(&pm->current_meta, 0, sizeof(pm->current_meta));

  if (pm->current_index < 0 ||
      (size_t)pm->current_index >= pm->media_list.count) {
    return false;
  }

  DcfMediaEntry *entry = &pm->media_list.entries[pm->current_index];
  entry->is_protected = dcf_storage_is_protected(entry->filepath);

  parse_jpeg_metadata(pm, entry, &pm->current_meta);

  SDL_Surface *surf = IMG_Load(entry->filepath);
  if (!surf) {
    APP_LOG_ERROR("[エラー] 画像の読み込みに失敗しました (%s): %s",
                  entry->filepath, IMG_GetError());
    return false;
  }

  if (pm->current_meta.width <= 0 || pm->current_meta.height <= 0) {
    pm->current_meta.width = surf->w;
    pm->current_meta.height = surf->h;
  }

  pm->current_texture = image_utils_create_safe_texture(
      renderer, surf, 0, 0, &pm->current_tex_w, &pm->current_tex_h);
  SDL_FreeSurface(surf);

  return pm->current_texture != NULL;
}

void playback_ensure_grid_page_loaded(PlaybackManager *pm,
                                      SDL_Renderer *renderer) {
  if (!pm || !renderer || pm->media_list.count == 0 || pm->current_index < 0) {
    return;
  }

  int per_page = playback_get_grid_cells_per_page(pm->view_mode);
  int page = pm->current_index / per_page;

  if (pm->cached_grid_page == page && pm->cached_grid_mode == pm->view_mode) {
    return;
  }

  free_grid_textures(pm);
  pm->cached_grid_page = page;
  pm->cached_grid_mode = pm->view_mode;

  int start_idx = page * per_page;
  for (int i = 0; i < per_page; ++i) {
    int media_idx = start_idx + i;
    if ((size_t)media_idx >= pm->media_list.count) {
      break;
    }
    const char *path = pm->media_list.entries[media_idx].filepath;
    /* Try embedded Exif IFD1 thumbnail first; fallback to full JPEG decode */
    SDL_Surface *surf = exif_reader_load_thumbnail_surface(path);
    if (!surf) {
      surf = IMG_Load(path);
    }
    if (!surf) {
      continue;
    }
    pm->grid_textures[i] = image_utils_create_safe_texture(
        renderer, surf, 320, 200, &pm->grid_tex_w[i], &pm->grid_tex_h[i]);
    SDL_FreeSurface(surf);
  }
}

/* --------------------------------------------------------------------------
 * Public Lifecycle & State Transition Functions
 * -------------------------------------------------------------------------- */

void playback_manager_init(PlaybackManager *pm, DcfStorage *dcf) {
  if (!pm) {
    return;
  }
  memset(pm, 0, sizeof(*pm));
  pm->mode = APP_MODE_LIVE;
  pm->view_mode = PLAY_VIEW_SINGLE;
  pm->dcf = dcf;
  pm->save_queue = NULL;
  pm->quick_review_duration_ms = PLAYBACK_DEFAULT_QUICK_REVIEW_MS;
  pm->current_index = -1;
  pm->show_detail_info = true;
  pm->cached_grid_page = -1;
  ui_pointer_clear_hover(&pm->pointer);
  playback_reset_zoom_and_pan(pm);
}

void playback_manager_set_save_queue(PlaybackManager *pm,
                                     AsyncSaveQueue *save_queue) {
  if (!pm) {
    return;
  }
  pm->save_queue = save_queue;
}

void playback_manager_destroy(PlaybackManager *pm) {
  if (!pm) {
    return;
  }
  free_current_texture(pm);
  free_grid_textures(pm);
  dcf_storage_free_media_list(&pm->media_list);
}

AppMode playback_manager_get_mode(const PlaybackManager *pm) {
  return pm ? pm->mode : APP_MODE_LIVE;
}

void playback_manager_start_quick_review(
    PlaybackManager *pm, SDL_Renderer *renderer, const char *filepath,
    const uint8_t *raw_data, int width, int height, int stride, bool is_bgr,
    const CameraExposureStatus *exp_status) {
  if (!pm || !renderer || !filepath) {
    return;
  }

  record_capture_metadata(pm, filepath, width, height, exp_status);

  free_current_texture(pm);
  free_grid_textures(pm);

  snprintf(pm->quick_review_filepath, sizeof(pm->quick_review_filepath), "%s",
           filepath);
  pm->quick_review_protected = dcf_storage_is_protected(filepath);
  pm->quick_review_start_ms = SDL_GetTicks();

  memset(&pm->current_meta, 0, sizeof(pm->current_meta));
  exif_reader_populate_from_exposure(&pm->current_meta, width, height,
                                     exp_status);

  /*
   * UI layout and pointer coordinates use logical window size (via
   * SDL_RenderSetScale), whereas the Quick Review texture cap uses the physical
   * renderer output size to preserve crispness on HiDPI displays.
   */
  int qr_max_w = 1280;
  int qr_max_h = 720;
  if (SDL_GetRendererOutputSize(renderer, &qr_max_w, &qr_max_h) != 0 ||
      qr_max_w <= 0 || qr_max_h <= 0) {
    qr_max_w = 1280;
    qr_max_h = 720;
  }

  if (raw_data && width > 0 && height > 0) {
    int eff_stride = stride > 0 ? stride : (width * 3);
    Uint32 fmt = is_bgr ? SDL_PIXELFORMAT_BGR24 : SDL_PIXELFORMAT_RGB24;
    SDL_Surface *surf = SDL_CreateRGBSurfaceWithFormatFrom(
        (void *)raw_data, width, height, 24, eff_stride, fmt);
    if (surf) {
      pm->current_texture = image_utils_create_safe_texture(
          renderer, surf, qr_max_w, qr_max_h, &pm->current_tex_w,
          &pm->current_tex_h);
      SDL_FreeSurface(surf);
    }
  }

  /* Fallback to loading from disk if raw buffer was not provided */
  if (!pm->current_texture) {
    SDL_Surface *surf = IMG_Load(filepath);
    if (surf) {
      pm->current_texture = image_utils_create_safe_texture(
          renderer, surf, qr_max_w, qr_max_h, &pm->current_tex_w,
          &pm->current_tex_h);
      SDL_FreeSurface(surf);
    }
  }

  pm->mode = APP_MODE_QUICK_REVIEW;
}

void playback_manager_enter_playback(PlaybackManager *pm,
                                     SDL_Renderer *renderer,
                                     const char *focus_filepath) {
  if (!pm || !renderer) {
    return;
  }

  /* Ensure any in-flight background JPEG writes complete before scanning DCIM
   */
  if (pm->save_queue) {
    async_save_queue_wait_idle(pm->save_queue);
  }

  free_current_texture(pm);
  free_grid_textures(pm);
  dcf_storage_free_media_list(&pm->media_list);

  dcf_storage_scan_media(pm->dcf, &pm->media_list);

  pm->mode = APP_MODE_PLAYBACK;
  pm->view_mode = PLAY_VIEW_SINGLE;
  pm->delete_dialog_open = false;
  playback_reset_zoom_and_pan(pm);

  if (pm->media_list.count == 0) {
    pm->current_index = -1;
    return;
  }

  /* Select focus_filepath if specified, otherwise select the latest image */
  pm->current_index = (int)pm->media_list.count - 1;
  if (focus_filepath && focus_filepath[0] != '\0') {
    for (size_t i = 0; i < pm->media_list.count; ++i) {
      if (strcmp(pm->media_list.entries[i].filepath, focus_filepath) == 0) {
        pm->current_index = (int)i;
        break;
      }
    }
  }

  playback_load_current_photo(pm, renderer);
}

void playback_manager_return_to_live(PlaybackManager *pm) {
  if (!pm) {
    return;
  }
  free_current_texture(pm);
  free_grid_textures(pm);
  dcf_storage_free_media_list(&pm->media_list);
  pm->mode = APP_MODE_LIVE;
  pm->view_mode = PLAY_VIEW_SINGLE;
  pm->delete_dialog_open = false;
  playback_reset_zoom_and_pan(pm);
}

void playback_manager_update(PlaybackManager *pm, SDL_Renderer *renderer) {
  (void)renderer;
  if (!pm) {
    return;
  }

  if (pm->mode == APP_MODE_QUICK_REVIEW) {
    uint32_t elapsed = SDL_GetTicks() - pm->quick_review_start_ms;
    if (elapsed >= pm->quick_review_duration_ms) {
      playback_manager_return_to_live(pm);
    }
  }
}

/* --------------------------------------------------------------------------
 * Media Actions (Protect & Delete)
 * -------------------------------------------------------------------------- */

void playback_quick_review_discard_photo(PlaybackManager *pm) {
  if (!pm) {
    return;
  }
  if (pm->quick_review_protected) {
    set_toast(pm, "[WARN] Protected photo cannot be deleted", 2200);
  } else if (async_save_queue_cancel_or_delete(pm->save_queue, pm->dcf,
                                               pm->quick_review_filepath)) {
    APP_LOG_INFO("[-] クイックレビュー: 直前の撮影画像を破棄しました (%s)",
                 pm->quick_review_filepath);
    set_toast(pm, "Discarded last captured photo", 2200);
    playback_manager_return_to_live(pm);
  }
}

void playback_quick_review_toggle_protection(PlaybackManager *pm) {
  if (!pm) {
    return;
  }
  bool next_prot = !pm->quick_review_protected;
  if (async_save_queue_set_protected(pm->save_queue, pm->quick_review_filepath,
                                     next_prot)) {
    pm->quick_review_protected = next_prot;
    /* Extend review timer slightly so user sees confirmation */
    pm->quick_review_start_ms = SDL_GetTicks();
    set_toast(pm,
              next_prot ? "[PROTECTED] Last captured photo protected"
                        : "Photo protection removed",
              2000);
  }
}

void playback_toggle_current_protection(PlaybackManager *pm) {
  if (!pm || pm->current_index < 0 ||
      (size_t)pm->current_index >= pm->media_list.count) {
    return;
  }

  DcfMediaEntry *entry = &pm->media_list.entries[pm->current_index];
  bool new_state = !entry->is_protected;
  if (dcf_storage_set_protected(entry->filepath, new_state)) {
    entry->is_protected = new_state;
    if (new_state) {
      set_toast(pm, "[PROTECTED] Photo protected (Delete lock ON)", 2200);
      APP_LOG_INFO("[-] プロテクト ON: %s", entry->filepath);
    } else {
      set_toast(pm, "[UNPROTECTED] Photo protection removed", 2200);
      APP_LOG_INFO("[-] プロテクト OFF: %s", entry->filepath);
    }
  } else {
    set_toast(pm, "[ERROR] Failed to change protection state", 2500);
  }
}

static void rescan_and_reload_after_delete(PlaybackManager *pm,
                                           SDL_Renderer *renderer,
                                           int desired_index) {
  free_current_texture(pm);
  free_grid_textures(pm);
  dcf_storage_free_media_list(&pm->media_list);
  dcf_storage_scan_media(pm->dcf, &pm->media_list);

  if (pm->media_list.count == 0) {
    pm->current_index = -1;
    return;
  }
  if (desired_index < 0 || (size_t)desired_index >= pm->media_list.count) {
    pm->current_index = (int)pm->media_list.count - 1;
  } else {
    pm->current_index = desired_index;
  }
  playback_load_current_photo(pm, renderer);
}

void playback_execute_delete_single(PlaybackManager *pm,
                                    SDL_Renderer *renderer) {
  if (!pm || pm->current_index < 0 ||
      (size_t)pm->current_index >= pm->media_list.count) {
    return;
  }

  DcfMediaEntry *entry = &pm->media_list.entries[pm->current_index];
  if (entry->is_protected || dcf_storage_is_protected(entry->filepath)) {
    entry->is_protected = true;
    set_toast(pm, "[WARN] Protected photo cannot be deleted ([L] to unlock)",
              2800);
    return;
  }

  char deleted_name[256];
  snprintf(deleted_name, sizeof(deleted_name), "%s", entry->filename);

  if (!dcf_storage_delete_file(pm->dcf, entry->filepath)) {
    set_toast(pm, "[ERROR] Failed to delete file", 2500);
    return;
  }

  APP_LOG_INFO("[-] 削除しました: %s", entry->filepath);

  rescan_and_reload_after_delete(pm, renderer, pm->current_index);

  char msg[320];
  snprintf(msg, sizeof(msg), "Deleted: %s", deleted_name);
  set_toast(pm, msg, 2200);
}

void playback_execute_delete_all_unprotected(PlaybackManager *pm,
                                             SDL_Renderer *renderer) {
  if (!pm) {
    return;
  }

  int deleted = dcf_storage_delete_all_unprotected(pm->dcf);
  if (deleted < 0) {
    set_toast(pm, "[ERROR] Failed to delete all photos", 2500);
    return;
  }

  APP_LOG_INFO("[-] 未保護の画像を一括削除しました (%d 枚)", deleted);

  rescan_and_reload_after_delete(pm, renderer, -1);

  char msg[128];
  if (deleted == 0) {
    snprintf(msg, sizeof(msg),
             "No photos to delete (All photos are protected)");
  } else {
    snprintf(msg, sizeof(msg),
             "Deleted %d unprotected photo(s) (%zu remaining)", deleted,
             pm->media_list.count);
  }
  set_toast(pm, msg, 2800);
}
