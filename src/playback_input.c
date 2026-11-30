#include "playback_internal.h"

#include <stdlib.h>

#include <SDL2/SDL.h>

/* --------------------------------------------------------------------------
 * Keyboard Input Handlers
 * -------------------------------------------------------------------------- */

static bool handle_key_quick_review(PlaybackManager *pm, SDL_Renderer *renderer,
                                    SDL_Keycode sym) {
  switch (sym) {
  case SDLK_DELETE:
  case SDLK_BACKSPACE:
  case SDLK_d:
    playback_quick_review_discard_photo(pm);
    return true;

  case SDLK_l:
    playback_quick_review_toggle_protection(pm);
    return true;

  case SDLK_p:
    playback_manager_enter_playback(pm, renderer, pm->quick_review_filepath);
    return true;

  case SDLK_LEFT:
  case SDLK_RIGHT:
    playback_manager_enter_playback(pm, renderer, pm->quick_review_filepath);
    if (pm->media_list.count > 1) {
      int dir = (sym == SDLK_LEFT) ? -1 : 1;
      pm->current_index =
          (pm->current_index + dir + (int)pm->media_list.count) %
          (int)pm->media_list.count;
      playback_load_current_photo(pm, renderer);
    }
    return true;

  case SDLK_z:
  case SDLK_PLUS:
  case SDLK_EQUALS:
  case SDLK_KP_PLUS:
    playback_manager_enter_playback(pm, renderer, pm->quick_review_filepath);
    pm->zoom_step_index = 1; /* 2.0x */
    return true;

  case SDLK_SPACE:
  case SDLK_ESCAPE:
  case SDLK_RETURN:
    playback_manager_return_to_live(pm);
    return true;

  default:
    return false;
  }
}

static bool handle_key_delete_dialog(PlaybackManager *pm,
                                     SDL_Renderer *renderer, SDL_Keycode sym) {
  switch (sym) {
  case SDLK_UP:
  case SDLK_LEFT:
    pm->delete_dialog_selection = (pm->delete_dialog_selection + 2) % 3;
    return true;

  case SDLK_DOWN:
  case SDLK_RIGHT:
  case SDLK_TAB:
    pm->delete_dialog_selection = (pm->delete_dialog_selection + 1) % 3;
    return true;

  case SDLK_1:
  case SDLK_y:
    pm->delete_dialog_open = false;
    playback_execute_delete_single(pm, renderer);
    return true;

  case SDLK_2:
    pm->delete_dialog_open = false;
    playback_execute_delete_all_unprotected(pm, renderer);
    return true;

  case SDLK_3:
  case SDLK_n:
  case SDLK_ESCAPE:
    pm->delete_dialog_open = false;
    return true;

  case SDLK_RETURN:
  case SDLK_KP_ENTER:
  case SDLK_SPACE:
    pm->delete_dialog_open = false;
    if (pm->delete_dialog_selection == 0) {
      playback_execute_delete_single(pm, renderer);
    } else if (pm->delete_dialog_selection == 1) {
      playback_execute_delete_all_unprotected(pm, renderer);
    }
    return true;

  default:
    return true;
  }
}

static bool handle_key_grid_view(PlaybackManager *pm, SDL_Renderer *renderer,
                                 SDL_Keycode sym) {
  int count = (int)pm->media_list.count;
  int cols = playback_get_grid_columns(pm->view_mode);
  int per_page = playback_get_grid_cells_per_page(pm->view_mode);

  switch (sym) {
  case SDLK_LEFT:
    pm->current_index = (pm->current_index - 1 + count) % count;
    return true;

  case SDLK_RIGHT:
    pm->current_index = (pm->current_index + 1) % count;
    return true;

  case SDLK_UP:
    if (pm->current_index - cols >= 0) {
      pm->current_index -= cols;
    } else {
      pm->current_index = 0;
    }
    return true;

  case SDLK_DOWN:
    if (pm->current_index + cols < count) {
      pm->current_index += cols;
    } else {
      pm->current_index = count - 1;
    }
    return true;

  case SDLK_PAGEUP:
    pm->current_index -= per_page;
    if (pm->current_index < 0) {
      pm->current_index = 0;
    }
    return true;

  case SDLK_PAGEDOWN:
    pm->current_index += per_page;
    if (pm->current_index >= count) {
      pm->current_index = count - 1;
    }
    return true;

  case SDLK_RETURN:
  case SDLK_KP_ENTER:
  case SDLK_z:
  case SDLK_PLUS:
  case SDLK_EQUALS:
  case SDLK_KP_PLUS:
  case SDLK_ESCAPE:
    pm->view_mode = PLAY_VIEW_SINGLE;
    playback_load_current_photo(pm, renderer);
    return true;

  case SDLK_MINUS:
  case SDLK_KP_MINUS:
    if (pm->view_mode == PLAY_VIEW_GRID_3X3) {
      pm->view_mode = PLAY_VIEW_GRID_4X4;
    }
    return true;

  default:
    return true;
  }
}

static bool handle_key_single_view(PlaybackManager *pm, SDL_Renderer *renderer,
                                   SDL_Keycode sym) {
  int count = (int)pm->media_list.count;
  int zoom_count = playback_get_zoom_step_count();
  float pan_step = 0.08f / playback_get_zoom_factor(pm->zoom_step_index);

  switch (sym) {
  case SDLK_z:
    pm->zoom_step_index = (pm->zoom_step_index + 1) % zoom_count;
    playback_clamp_pan_center(pm);
    return true;

  case SDLK_PLUS:
  case SDLK_EQUALS:
  case SDLK_KP_PLUS:
    if (pm->zoom_step_index < zoom_count - 1) {
      pm->zoom_step_index++;
      playback_clamp_pan_center(pm);
    }
    return true;

  case SDLK_MINUS:
  case SDLK_KP_MINUS:
    if (pm->zoom_step_index > 0) {
      pm->zoom_step_index--;
      playback_clamp_pan_center(pm);
    } else {
      /* Zooming out from 1.0x switches to 3x3 Thumbnail Grid */
      pm->view_mode = PLAY_VIEW_GRID_3X3;
    }
    return true;

  case SDLK_0:
    playback_reset_zoom_and_pan(pm);
    return true;

  case SDLK_ESCAPE:
    if (pm->zoom_step_index > 0) {
      playback_reset_zoom_and_pan(pm);
    } else {
      playback_manager_return_to_live(pm);
    }
    return true;

  case SDLK_LEFT:
    if (pm->zoom_step_index > 0) {
      pm->pan_center_x -= pan_step;
      playback_clamp_pan_center(pm);
    } else if (count > 0) {
      pm->current_index = (pm->current_index - 1 + count) % count;
      playback_load_current_photo(pm, renderer);
    }
    return true;

  case SDLK_RIGHT:
    if (pm->zoom_step_index > 0) {
      pm->pan_center_x += pan_step;
      playback_clamp_pan_center(pm);
    } else if (count > 0) {
      pm->current_index = (pm->current_index + 1) % count;
      playback_load_current_photo(pm, renderer);
    }
    return true;

  case SDLK_UP:
    if (pm->zoom_step_index > 0) {
      pm->pan_center_y -= pan_step;
      playback_clamp_pan_center(pm);
    }
    return true;

  case SDLK_DOWN:
    if (pm->zoom_step_index > 0) {
      pm->pan_center_y += pan_step;
      playback_clamp_pan_center(pm);
    }
    return true;

  default:
    return false;
  }
}

bool playback_manager_handle_key(PlaybackManager *pm, SDL_Renderer *renderer,
                                 const SDL_KeyboardEvent *key_event) {
  if (!pm || !renderer || !key_event || key_event->type != SDL_KEYDOWN) {
    return false;
  }

  SDL_Keycode sym = key_event->keysym.sym;

  /* 1. Handle Quick Review mode keys */
  if (pm->mode == APP_MODE_QUICK_REVIEW) {
    return handle_key_quick_review(pm, renderer, sym);
  }

  if (pm->mode != APP_MODE_PLAYBACK) {
    return false;
  }

  /* 2. Handle Delete Confirmation Modal Dialog if open */
  if (pm->delete_dialog_open) {
    return handle_key_delete_dialog(pm, renderer, sym);
  }

  /* 3. Mode exit keys (P or Space returns to Live Viewfinder) */
  if (sym == SDLK_p || sym == SDLK_SPACE) {
    playback_manager_return_to_live(pm);
    return true;
  }

  /* If DCIM has no images, Escape also returns to Live Viewfinder */
  if (pm->media_list.count == 0) {
    if (sym == SDLK_ESCAPE) {
      playback_manager_return_to_live(pm);
    }
    return true;
  }

  /* 4. Common Playback keys (Protect, Delete, Info, Grid toggle) */
  if (sym == SDLK_l) {
    playback_toggle_current_protection(pm);
    return true;
  }

  if (sym == SDLK_DELETE || sym == SDLK_BACKSPACE || sym == SDLK_d) {
    pm->delete_dialog_open = true;
    pm->delete_dialog_selection = 0;
    return true;
  }

  if (sym == SDLK_i) {
    pm->show_detail_info = !pm->show_detail_info;
    return true;
  }

  if (sym == SDLK_g) {
    playback_reset_zoom_and_pan(pm);
    if (pm->view_mode == PLAY_VIEW_SINGLE) {
      pm->view_mode = PLAY_VIEW_GRID_3X3;
    } else if (pm->view_mode == PLAY_VIEW_GRID_3X3) {
      pm->view_mode = PLAY_VIEW_GRID_4X4;
    } else {
      pm->view_mode = PLAY_VIEW_SINGLE;
      playback_load_current_photo(pm, renderer);
    }
    return true;
  }

  /* 5. Grid Index View navigation */
  if (pm->view_mode != PLAY_VIEW_SINGLE) {
    return handle_key_grid_view(pm, renderer, sym);
  }

  /* 6. Single Photo View: Zoom & Pan or Previous/Next Photo */
  return handle_key_single_view(pm, renderer, sym);
}

/* --------------------------------------------------------------------------
 * Pointer & Wheel Input Handlers
 * -------------------------------------------------------------------------- */

static void update_pip_pan_from_point(PlaybackManager *pm, int x, int y) {
  if (!pm || pm->pb_pip_rect.w <= 0 || pm->pb_pip_rect.h <= 0) {
    return;
  }
  float nx = (float)(x - pm->pb_pip_rect.x) / (float)pm->pb_pip_rect.w;
  float ny = (float)(y - pm->pb_pip_rect.y) / (float)pm->pb_pip_rect.h;
  pm->pan_center_x = nx;
  pm->pan_center_y = ny;
  playback_clamp_pan_center(pm);
}

void playback_manager_clear_hover(PlaybackManager *pm) {
  if (pm) {
    ui_pointer_clear_hover(&pm->pointer);
  }
}

bool playback_manager_is_pointer_down(const PlaybackManager *pm) {
  return pm && pm->pointer.down;
}

bool playback_manager_handle_pointer_down(PlaybackManager *pm,
                                          SDL_Renderer *renderer, int x,
                                          int y) {
  (void)renderer;
  if (!pm || pm->mode == APP_MODE_LIVE) {
    return false;
  }

  pm->pointer.x = x;
  pm->pointer.y = y;
  pm->pointer.down = true;
  pm->pointer.down_x = x;
  pm->pointer.down_y = y;
  pm->last_drag_x = x;
  pm->last_drag_y = y;
  pm->is_dragging = false;
  pm->dragging_pip_map = false;

  if (pm->mode == APP_MODE_PLAYBACK && !pm->delete_dialog_open &&
      pm->view_mode == PLAY_VIEW_SINGLE && pm->zoom_step_index > 0 &&
      ui_rect_contains(&pm->pb_pip_rect, x, y)) {
    pm->dragging_pip_map = true;
    pm->is_dragging = true;
    update_pip_pan_from_point(pm, x, y);
  }

  return true;
}

bool playback_manager_handle_pointer_move(PlaybackManager *pm,
                                          SDL_Renderer *renderer, int x,
                                          int y) {
  (void)renderer;
  if (!pm) {
    return false;
  }

  pm->pointer.x = x;
  pm->pointer.y = y;

  if (pm->mode == APP_MODE_LIVE) {
    return false;
  }

  if (pm->delete_dialog_open) {
    for (int i = 0; i < 3; ++i) {
      if (ui_rect_contains(&pm->dlg_option_rects[i], x, y)) {
        pm->delete_dialog_selection = i;
        break;
      }
    }
    return true;
  }

  if (!pm->pointer.down) {
    return true;
  }

  if (pm->dragging_pip_map) {
    update_pip_pan_from_point(pm, x, y);
    return true;
  }

  int total_dx = x - pm->pointer.down_x;
  int total_dy = y - pm->pointer.down_y;
  if (!pm->is_dragging && (abs(total_dx) > 10 || abs(total_dy) > 10)) {
    pm->is_dragging = true;
  }

  if (pm->is_dragging && pm->mode == APP_MODE_PLAYBACK &&
      pm->view_mode == PLAY_VIEW_SINGLE && pm->zoom_step_index > 0) {
    int dx = x - pm->last_drag_x;
    int dy = y - pm->last_drag_y;
    float zoom = playback_get_zoom_factor(pm->zoom_step_index);
    int vw = pm->pb_viewport_rect.w > 0 ? pm->pb_viewport_rect.w : 1024;
    int vh = pm->pb_viewport_rect.h > 0 ? pm->pb_viewport_rect.h : 600;
    pm->pan_center_x -= (float)dx / ((float)vw * zoom);
    pm->pan_center_y -= (float)dy / ((float)vh * zoom);
    playback_clamp_pan_center(pm);
  }

  pm->last_drag_x = x;
  pm->last_drag_y = y;
  return true;
}

static void handle_pointer_up_quick_review(PlaybackManager *pm,
                                           SDL_Renderer *renderer, int start_x,
                                           int start_y, int x, int y,
                                           bool was_dragging) {
  if (ui_rect_clicked(&pm->qr_btn_delete, start_x, start_y, x, y)) {
    playback_quick_review_discard_photo(pm);
    return;
  }

  if (ui_rect_clicked(&pm->qr_btn_protect, start_x, start_y, x, y)) {
    playback_quick_review_toggle_protection(pm);
    return;
  }

  if (ui_rect_clicked(&pm->qr_btn_playback, start_x, start_y, x, y)) {
    playback_manager_enter_playback(pm, renderer, pm->quick_review_filepath);
    return;
  }

  if (ui_rect_clicked(&pm->qr_btn_live, start_x, start_y, x, y)) {
    playback_manager_return_to_live(pm);
    return;
  }

  /* Tapping outside buttons on the Quick Review image returns to Live View */
  if (!was_dragging) {
    playback_manager_return_to_live(pm);
  }
}

static void handle_pointer_up_delete_dialog(PlaybackManager *pm,
                                            SDL_Renderer *renderer, int start_x,
                                            int start_y, int x, int y) {
  for (int i = 0; i < 3; ++i) {
    if (ui_rect_clicked(&pm->dlg_option_rects[i], start_x, start_y, x, y)) {
      pm->delete_dialog_open = false;
      if (i == 0) {
        playback_execute_delete_single(pm, renderer);
      } else if (i == 1) {
        playback_execute_delete_all_unprotected(pm, renderer);
      }
      return;
    }
  }
  /* Tapping outside the modal dialog box cancels it */
  if (!ui_rect_contains(&pm->dlg_rect, x, y) &&
      !ui_rect_contains(&pm->dlg_rect, start_x, start_y)) {
    pm->delete_dialog_open = false;
  }
}

static void handle_pointer_up_grid_view(PlaybackManager *pm,
                                        SDL_Renderer *renderer, int start_x,
                                        int start_y, int x, int y,
                                        bool was_dragging) {
  int count = (int)pm->media_list.count;
  int per_page = playback_get_grid_cells_per_page(pm->view_mode);

  /* Swipe gesture in grid view switches page */
  if (was_dragging) {
    int dx = x - start_x;
    int dy = y - start_y;
    if (abs(dx) >= 48 && abs(dx) > abs(dy)) {
      if (dx < 0 && pm->current_index + per_page < count) {
        pm->current_index += per_page;
      } else if (dx > 0 && pm->current_index - per_page >= 0) {
        pm->current_index -= per_page;
      }
    } else if (abs(dy) >= 48 && abs(dy) > abs(dx)) {
      if (dy < 0 && pm->current_index + per_page < count) {
        pm->current_index += per_page;
      } else if (dy > 0 && pm->current_index - per_page >= 0) {
        pm->current_index -= per_page;
      }
    }
    return;
  }

  if (ui_rect_clicked(&pm->grid_btn_live, start_x, start_y, x, y)) {
    playback_manager_return_to_live(pm);
    return;
  }

  if (ui_rect_clicked(&pm->grid_btn_mode, start_x, start_y, x, y)) {
    if (pm->view_mode == PLAY_VIEW_GRID_3X3) {
      pm->view_mode = PLAY_VIEW_GRID_4X4;
    } else {
      pm->view_mode = PLAY_VIEW_GRID_3X3;
    }
    return;
  }

  if (ui_rect_clicked(&pm->grid_btn_prev_page, start_x, start_y, x, y)) {
    pm->current_index -= per_page;
    if (pm->current_index < 0) {
      pm->current_index = 0;
    }
    return;
  }

  if (ui_rect_clicked(&pm->grid_btn_next_page, start_x, start_y, x, y)) {
    pm->current_index += per_page;
    if (pm->current_index >= count) {
      pm->current_index = count - 1;
    }
    return;
  }

  if (ui_rect_clicked(&pm->grid_btn_lock, start_x, start_y, x, y)) {
    playback_toggle_current_protection(pm);
    return;
  }

  if (ui_rect_clicked(&pm->grid_btn_delete, start_x, start_y, x, y)) {
    pm->delete_dialog_open = true;
    pm->delete_dialog_selection = 0;
    return;
  }

  /* Single tap on any thumbnail cell selects it and immediately opens 1x view */
  for (int i = 0; i < per_page; ++i) {
    int media_idx = pm->grid_cell_media_indices[i];
    if (media_idx >= 0 && media_idx < count &&
        ui_rect_clicked(&pm->grid_cell_rects[i], start_x, start_y, x, y)) {
      pm->current_index = media_idx;
      pm->view_mode = PLAY_VIEW_SINGLE;
      playback_load_current_photo(pm, renderer);
      return;
    }
  }
}

static void handle_pointer_up_single_view(PlaybackManager *pm,
                                          SDL_Renderer *renderer, int start_x,
                                          int start_y, int x, int y,
                                          bool was_dragging) {
  int count = (int)pm->media_list.count;
  int zoom_count = playback_get_zoom_step_count();

  if (was_dragging) {
    /* In 1x mode, horizontal swipe switches previous/next photo */
    if (pm->zoom_step_index == 0 && count > 1) {
      int dx = x - start_x;
      int dy = y - start_y;
      if (abs(dx) >= 48 && abs(dx) > abs(dy)) {
        if (dx < 0) {
          /* Swiped left -> next photo */
          pm->current_index = (pm->current_index + 1) % count;
          playback_load_current_photo(pm, renderer);
        } else {
          /* Swiped right -> previous photo */
          pm->current_index = (pm->current_index - 1 + count) % count;
          playback_load_current_photo(pm, renderer);
        }
      }
    }
    return;
  }

  /* Top toolbar buttons in Single View */
  if (ui_rect_clicked(&pm->pb_btn_live, start_x, start_y, x, y)) {
    playback_manager_return_to_live(pm);
    return;
  }

  if (ui_rect_clicked(&pm->pb_btn_grid, start_x, start_y, x, y)) {
    playback_reset_zoom_and_pan(pm);
    pm->view_mode = PLAY_VIEW_GRID_3X3;
    return;
  }

  if (ui_rect_clicked(&pm->pb_btn_zoom_in, start_x, start_y, x, y)) {
    if (pm->zoom_step_index < zoom_count - 1) {
      pm->zoom_step_index++;
      playback_clamp_pan_center(pm);
    }
    return;
  }

  if (ui_rect_clicked(&pm->pb_btn_zoom_out, start_x, start_y, x, y)) {
    if (pm->zoom_step_index > 0) {
      pm->zoom_step_index--;
      playback_clamp_pan_center(pm);
    } else {
      pm->view_mode = PLAY_VIEW_GRID_3X3;
    }
    return;
  }

  if (ui_rect_clicked(&pm->pb_btn_zoom_reset, start_x, start_y, x, y)) {
    playback_reset_zoom_and_pan(pm);
    return;
  }

  if (ui_rect_clicked(&pm->pb_btn_info, start_x, start_y, x, y)) {
    pm->show_detail_info = !pm->show_detail_info;
    return;
  }

  if (ui_rect_clicked(&pm->pb_btn_lock, start_x, start_y, x, y)) {
    playback_toggle_current_protection(pm);
    return;
  }

  if (ui_rect_clicked(&pm->pb_btn_delete, start_x, start_y, x, y)) {
    pm->delete_dialog_open = true;
    pm->delete_dialog_selection = 0;
    return;
  }

  /* Left/Right previous/next buttons when at 1x zoom */
  if (pm->zoom_step_index == 0 && count > 1) {
    if (ui_rect_clicked(&pm->pb_btn_prev, start_x, start_y, x, y)) {
      pm->current_index = (pm->current_index - 1 + count) % count;
      playback_load_current_photo(pm, renderer);
      return;
    }
    if (ui_rect_clicked(&pm->pb_btn_next, start_x, start_y, x, y)) {
      pm->current_index = (pm->current_index + 1) % count;
      playback_load_current_photo(pm, renderer);
      return;
    }
  }

  /* Double-tap on photo to zoom in/out centered at tapped point */
  if (ui_rect_contains(&pm->pb_viewport_rect, x, y) &&
      pm->pb_viewport_rect.w > 0 && pm->pb_viewport_rect.h > 0) {
    uint32_t now = SDL_GetTicks();
    if (pm->last_tap_ms > 0 && !SDL_TICKS_PASSED(now, pm->last_tap_ms + 360) &&
        abs(x - pm->last_tap_x) < 36 && abs(y - pm->last_tap_y) < 36) {
      pm->last_tap_ms = 0;
      if (pm->zoom_step_index == 0) {
        /* Zoom into 2x centered on the tapped point */
        float rel_x =
            (float)(x - pm->pb_viewport_rect.x) / (float)pm->pb_viewport_rect.w;
        float rel_y =
            (float)(y - pm->pb_viewport_rect.y) / (float)pm->pb_viewport_rect.h;
        pm->zoom_step_index = 1;
        pm->pan_center_x = rel_x;
        pm->pan_center_y = rel_y;
        playback_clamp_pan_center(pm);
      } else {
        playback_reset_zoom_and_pan(pm);
      }
      return;
    }
    pm->last_tap_ms = now;
    pm->last_tap_x = x;
    pm->last_tap_y = y;
  }
}

bool playback_manager_handle_pointer_up(PlaybackManager *pm,
                                        SDL_Renderer *renderer, int x, int y) {
  if (!pm || !renderer || pm->mode == APP_MODE_LIVE) {
    return false;
  }

  pm->pointer.x = x;
  pm->pointer.y = y;
  bool was_dragging = pm->is_dragging;
  bool was_pip = pm->dragging_pip_map;
  int start_x = pm->pointer.down_x;
  int start_y = pm->pointer.down_y;
  pm->pointer.down = false;
  pm->is_dragging = false;
  pm->dragging_pip_map = false;

  if (was_pip) {
    return true;
  }

  /* 1. Quick Review mode */
  if (pm->mode == APP_MODE_QUICK_REVIEW) {
    handle_pointer_up_quick_review(pm, renderer, start_x, start_y, x, y,
                                   was_dragging);
    return true;
  }

  /* 2. Delete Confirmation Modal Dialog */
  if (pm->delete_dialog_open) {
    handle_pointer_up_delete_dialog(pm, renderer, start_x, start_y, x, y);
    return true;
  }

  /* 3. Empty DCIM state */
  if (pm->media_list.count == 0 || pm->current_index < 0) {
    if (ui_rect_contains(&pm->empty_btn_live, x, y) || !was_dragging) {
      playback_manager_return_to_live(pm);
    }
    return true;
  }

  /* 4. Grid View (3x3 / 4x4) */
  if (pm->view_mode != PLAY_VIEW_SINGLE) {
    handle_pointer_up_grid_view(pm, renderer, start_x, start_y, x, y,
                                was_dragging);
    return true;
  }

  /* 5. Single Photo View (PLAY_VIEW_SINGLE) */
  handle_pointer_up_single_view(pm, renderer, start_x, start_y, x, y,
                                was_dragging);
  return true;
}

bool playback_manager_handle_wheel(PlaybackManager *pm, SDL_Renderer *renderer,
                                   int wheel_y, int pointer_x, int pointer_y) {
  if (!pm || !renderer || pm->mode != APP_MODE_PLAYBACK || wheel_y == 0) {
    return false;
  }

  pm->pointer.x = pointer_x;
  pm->pointer.y = pointer_y;

  if (pm->delete_dialog_open) {
    if (wheel_y > 0) {
      pm->delete_dialog_selection = (pm->delete_dialog_selection + 2) % 3;
    } else {
      pm->delete_dialog_selection = (pm->delete_dialog_selection + 1) % 3;
    }
    return true;
  }

  int count = (int)pm->media_list.count;
  if (count <= 0) {
    return true;
  }

  if (pm->view_mode != PLAY_VIEW_SINGLE) {
    int per_page = playback_get_grid_cells_per_page(pm->view_mode);
    if (wheel_y > 0) {
      pm->current_index -= per_page;
      if (pm->current_index < 0) {
        pm->current_index = 0;
      }
    } else {
      pm->current_index += per_page;
      if (pm->current_index >= count) {
        pm->current_index = count - 1;
      }
    }
    return true;
  }

  /* In Single Photo View: mouse wheel zooms in/out around cursor */
  int zoom_count = playback_get_zoom_step_count();
  if (wheel_y > 0) {
    if (pm->zoom_step_index < zoom_count - 1) {
      if (pm->zoom_step_index == 0 &&
          ui_rect_contains(&pm->pb_viewport_rect, pointer_x, pointer_y) &&
          pm->pb_viewport_rect.w > 0 && pm->pb_viewport_rect.h > 0) {
        pm->pan_center_x = (float)(pointer_x - pm->pb_viewport_rect.x) /
                           (float)pm->pb_viewport_rect.w;
        pm->pan_center_y = (float)(pointer_y - pm->pb_viewport_rect.y) /
                           (float)pm->pb_viewport_rect.h;
      }
      pm->zoom_step_index++;
      playback_clamp_pan_center(pm);
    }
  } else {
    if (pm->zoom_step_index > 0) {
      pm->zoom_step_index--;
      playback_clamp_pan_center(pm);
    } else {
      pm->view_mode = PLAY_VIEW_GRID_3X3;
    }
  }
  return true;
}
