#include "playback_internal.h"

#include <stdio.h>

#include <SDL2/SDL.h>

#include "exif_writer.h"
#include "text_renderer.h"

static void render_zoom_pip_map(SDL_Renderer *renderer, int win_w, int win_h,
                                PlaybackManager *pm) {
  if (!renderer || !pm || pm->zoom_step_index <= 0) {
    if (pm) {
      pm->pb_pip_rect = (SDL_Rect){0, 0, 0, 0};
    }
    return;
  }

  float zoom = playback_get_zoom_factor(pm->zoom_step_index);
  int map_w = 140;
  int map_h = 84;
  if (pm->current_meta.width > 0 && pm->current_meta.height > 0) {
    map_h = (int)((float)map_w * (float)pm->current_meta.height /
                  (float)pm->current_meta.width);
    if (map_h < 50) {
      map_h = 50;
    } else if (map_h > 120) {
      map_h = 120;
    }
  }

  SDL_Rect outer = {win_w - map_w - 16, win_h - map_h - 64, map_w, map_h};
  pm->pb_pip_rect = outer;
  SDL_Color bg = {0, 0, 0, 180};
  SDL_Color border = {200, 200, 200, 180};
  text_renderer_draw_panel(renderer, &outer, bg, border);

  /* Compute normalized visible window inside [0..1] */
  float span = 1.0f / zoom;
  float x0 = pm->pan_center_x - span * 0.5f;
  float y0 = pm->pan_center_y - span * 0.5f;
  if (x0 < 0.0f) {
    x0 = 0.0f;
  }
  if (y0 < 0.0f) {
    y0 = 0.0f;
  }

  SDL_Rect inner = {outer.x + (int)(x0 * (float)outer.w),
                    outer.y + (int)(y0 * (float)outer.h),
                    (int)(span * (float)outer.w), (int)(span * (float)outer.h)};
  if (inner.w < 6) {
    inner.w = 6;
  }
  if (inner.h < 6) {
    inner.h = 6;
  }

  SDL_SetRenderDrawColor(renderer, 255, 215, 0, 240);
  SDL_RenderDrawRect(renderer, &inner);

  char zoom_label[32];
  snprintf(zoom_label, sizeof(zoom_label), "ZOOM %.0fx", zoom);
  SDL_Color yellow = {255, 225, 60, 255};
  text_renderer_draw_text(renderer, zoom_label, outer.x + 6, outer.y + 4,
                          yellow, NULL, NULL);
}

static void render_single_view(PlaybackManager *pm, SDL_Renderer *renderer,
                               int win_w, int win_h) {
  SDL_Rect screen_bounds = {0, 0, win_w, win_h};
  SDL_Rect viewport_rect;
  ui_calc_aspect_fit_rect(pm->current_tex_w, pm->current_tex_h, &screen_bounds,
                          &viewport_rect);
  pm->pb_viewport_rect = viewport_rect;

  float zoom = playback_get_zoom_factor(pm->zoom_step_index);
  if (pm->current_texture && pm->current_tex_w > 0 && pm->current_tex_h > 0) {
    int src_w = (int)((float)pm->current_tex_w / zoom);
    int src_h = (int)((float)pm->current_tex_h / zoom);
    if (src_w < 1) {
      src_w = 1;
    }
    if (src_h < 1) {
      src_h = 1;
    }

    int src_x = (int)(pm->pan_center_x * (float)pm->current_tex_w) - src_w / 2;
    int src_y = (int)(pm->pan_center_y * (float)pm->current_tex_h) - src_h / 2;
    if (src_x < 0) {
      src_x = 0;
    } else if (src_x + src_w > pm->current_tex_w) {
      src_x = pm->current_tex_w - src_w;
    }
    if (src_y < 0) {
      src_y = 0;
    } else if (src_y + src_h > pm->current_tex_h) {
      src_y = pm->current_tex_h - src_h;
    }

    SDL_Rect src_rect = {src_x, src_y, src_w, src_h};
    SDL_RenderCopy(renderer, pm->current_texture, &src_rect, &viewport_rect);
  }

  const DcfMediaEntry *entry = &pm->media_list.entries[pm->current_index];

  /* Top interactive toolbar buttons */
  int bx = 12;
  int by = 10;
  int gap = 8;
  int btn_h = 38;
  SDL_Rect r;

  text_renderer_draw_button(renderer, "Live [P]", bx, by, 86, btn_h,
                            UI_BTN_STYLE_ACTIVE,
                            playback_btn_hovered(pm, &pm->pb_btn_live),
                            playback_btn_pressed(pm, &pm->pb_btn_live), &r);
  pm->pb_btn_live = r;
  bx += r.w + gap;

  text_renderer_draw_button(renderer, "Grid [G]", bx, by, 86, btn_h,
                            UI_BTN_STYLE_DEFAULT,
                            playback_btn_hovered(pm, &pm->pb_btn_grid),
                            playback_btn_pressed(pm, &pm->pb_btn_grid), &r);
  pm->pb_btn_grid = r;
  bx += r.w + gap;

  text_renderer_draw_button(renderer, "Zoom+ [+]", bx, by, 90, btn_h,
                            pm->zoom_step_index > 0 ? UI_BTN_STYLE_ACTIVE
                                                    : UI_BTN_STYLE_DEFAULT,
                            playback_btn_hovered(pm, &pm->pb_btn_zoom_in),
                            playback_btn_pressed(pm, &pm->pb_btn_zoom_in), &r);
  pm->pb_btn_zoom_in = r;
  bx += r.w + gap;

  text_renderer_draw_button(renderer, "Zoom- [-]", bx, by, 90, btn_h,
                            UI_BTN_STYLE_DEFAULT,
                            playback_btn_hovered(pm, &pm->pb_btn_zoom_out),
                            playback_btn_pressed(pm, &pm->pb_btn_zoom_out), &r);
  pm->pb_btn_zoom_out = r;
  bx += r.w + gap;

  if (pm->zoom_step_index > 0) {
    text_renderer_draw_button(
        renderer, "1:1 [0]", bx, by, 72, btn_h, UI_BTN_STYLE_DEFAULT,
        playback_btn_hovered(pm, &pm->pb_btn_zoom_reset),
        playback_btn_pressed(pm, &pm->pb_btn_zoom_reset), &r);
    pm->pb_btn_zoom_reset = r;
    bx += r.w + gap;
  } else {
    pm->pb_btn_zoom_reset = (SDL_Rect){0, 0, 0, 0};
  }

  text_renderer_draw_button(renderer, "Info [I]", bx, by, 80, btn_h,
                            pm->show_detail_info ? UI_BTN_STYLE_ACTIVE
                                                 : UI_BTN_STYLE_DEFAULT,
                            playback_btn_hovered(pm, &pm->pb_btn_info),
                            playback_btn_pressed(pm, &pm->pb_btn_info), &r);
  pm->pb_btn_info = r;
  bx += r.w + gap;

  text_renderer_draw_button(
      renderer, entry->is_protected ? "Locked [L]" : "Lock [L]", bx, by, 92,
      btn_h, entry->is_protected ? UI_BTN_STYLE_ACCENT : UI_BTN_STYLE_DEFAULT,
      playback_btn_hovered(pm, &pm->pb_btn_lock),
      playback_btn_pressed(pm, &pm->pb_btn_lock), &r);
  pm->pb_btn_lock = r;
  bx += r.w + gap;

  text_renderer_draw_button(renderer, "Delete [Del]", bx, by, 104, btn_h,
                            UI_BTN_STYLE_DANGER,
                            playback_btn_hovered(pm, &pm->pb_btn_delete),
                            playback_btn_pressed(pm, &pm->pb_btn_delete), &r);
  pm->pb_btn_delete = r;

  /* Left/Right previous/next navigation buttons in 1x mode */
  if (pm->zoom_step_index == 0 && pm->media_list.count > 1) {
    int nav_y = (win_h - 68) / 2;
    text_renderer_draw_button(
        renderer, "<", 12, nav_y, 48, 68, UI_BTN_STYLE_DEFAULT,
        playback_btn_hovered(pm, &pm->pb_btn_prev),
        playback_btn_pressed(pm, &pm->pb_btn_prev), &pm->pb_btn_prev);
    text_renderer_draw_button(
        renderer, ">", win_w - 60, nav_y, 48, 68, UI_BTN_STYLE_DEFAULT,
        playback_btn_hovered(pm, &pm->pb_btn_next),
        playback_btn_pressed(pm, &pm->pb_btn_next), &pm->pb_btn_next);
  } else {
    pm->pb_btn_prev = (SDL_Rect){0, 0, 0, 0};
    pm->pb_btn_next = (SDL_Rect){0, 0, 0, 0};
  }

  SDL_Color white = {255, 255, 255, 255};
  SDL_Color panel_bg = {0, 0, 0, 185};
  SDL_Color panel_border = {255, 255, 255, 70};

  /* Detailed Exif / Metadata Panel (bottom-left when enabled) */
  if (pm->show_detail_info) {
    char line1[640];
    char line2[256];
    char line3[256];

    double mib = (double)entry->file_size / (1024.0 * 1024.0);
    double mp =
        ((double)pm->current_meta.width * (double)pm->current_meta.height) /
        1000000.0;

    snprintf(line1, sizeof(line1), "[%d / %zu]  %s   (%s)%s%s",
             pm->current_index + 1, pm->media_list.count, entry->display_name,
             entry->is_protected ? "Protected" : "Normal",
             pm->current_meta.camera_model[0] != '\0' ? "   |   Model: " : "",
             pm->current_meta.camera_model[0] != '\0'
                 ? pm->current_meta.camera_model
                 : "");

    snprintf(
        line2, sizeof(line2),
        "Resolution: %d x %d (%.1f MP)   |   Size: %.2f MiB   |   Date: %s",
        pm->current_meta.width, pm->current_meta.height, mp, mib,
        pm->current_meta.datetime_str[0] != '\0' ? pm->current_meta.datetime_str
                                                 : "---");

    char ss_buf[32];
    ui_format_shutter_speed(pm->current_meta.exposure_us, ss_buf,
                            sizeof(ss_buf));
    char iso_buf[32];
    if (pm->current_meta.iso_value > 0) {
      snprintf(iso_buf, sizeof(iso_buf), "%d", pm->current_meta.iso_value);
    } else {
      snprintf(iso_buf, sizeof(iso_buf), "---");
    }

    char optics_buf[64] = "";
    if (pm->current_meta.f_number > 0.0f &&
        pm->current_meta.focal_length_mm > 0.0f) {
      snprintf(optics_buf, sizeof(optics_buf), "   |   F%.1f  %.2fmm",
               pm->current_meta.f_number, pm->current_meta.focal_length_mm);
    }
    const char *wb_label = exif_wb_label(pm->current_meta.wb_mode,
                                         pm->current_meta.light_source);
    const char *met_label =
        exif_metering_mode_label(pm->current_meta.metering_mode);

    snprintf(line3, sizeof(line3),
             "Exif: SS %s  |  ISO %s  |  EV %+.1f%s  |  WB %s  |  Met %s  |  "
             "Zoom %.0fx",
             ss_buf, iso_buf, pm->current_meta.ev_bias, optics_buf, wb_label,
             met_label, zoom);

    int w1 = 0, w2 = 0, w3 = 0, lh = 20;
    text_renderer_measure_text(line1, &w1, &lh);
    text_renderer_measure_text(line2, &w2, NULL);
    text_renderer_measure_text(line3, &w3, NULL);
    int max_w = w1 > w2 ? w1 : w2;
    if (w3 > max_w) {
      max_w = w3;
    }

    int pad_x = 14;
    int pad_y = 8;
    int line_gap = 4;
    int box_h = lh * 3 + line_gap * 2 + pad_y * 2;
    SDL_Rect info_box = {12, win_h - box_h - 12, max_w + pad_x * 2, box_h};
    text_renderer_draw_panel(renderer, &info_box, panel_bg, panel_border);

    SDL_Color cyan = {130, 220, 255, 255};
    SDL_Color light_gray = {225, 225, 225, 255};
    text_renderer_draw_text(renderer, line1, info_box.x + pad_x,
                            info_box.y + pad_y, cyan, NULL, NULL);
    text_renderer_draw_text(renderer, line2, info_box.x + pad_x,
                            info_box.y + pad_y + lh + line_gap, white, NULL,
                            NULL);
    text_renderer_draw_text(renderer, line3, info_box.x + pad_x,
                            info_box.y + pad_y + (lh + line_gap) * 2,
                            light_gray, NULL, NULL);
  } else {
    char compact[640];
    snprintf(compact, sizeof(compact), "[%d/%zu] %s  (%.0fx)",
             pm->current_index + 1, pm->media_list.count, entry->display_name,
             zoom);
    text_renderer_draw_badge(renderer, compact, 12, win_h - 44, white, panel_bg,
                             panel_border, NULL);
  }

  /* Render PiP navigation map when zoomed in */
  render_zoom_pip_map(renderer, win_w, win_h, pm);
}

static void render_grid_view(PlaybackManager *pm, SDL_Renderer *renderer,
                             int win_w, int win_h) {
  playback_ensure_grid_page_loaded(pm, renderer);

  int cols = playback_get_grid_columns(pm->view_mode);
  int rows = cols;
  int per_page = playback_get_grid_cells_per_page(pm->view_mode);
  int total_pages = ((int)pm->media_list.count + per_page - 1) / per_page;
  int cur_page = pm->current_index / per_page;
  int start_idx = cur_page * per_page;

  /* Top interactive toolbar */
  int bx = 12;
  int by = 10;
  int gap_btn = 8;
  int btn_h = 38;
  SDL_Rect r;

  text_renderer_draw_button(renderer, "Live [P]", bx, by, 86, btn_h,
                            UI_BTN_STYLE_ACTIVE,
                            playback_btn_hovered(pm, &pm->grid_btn_live),
                            playback_btn_pressed(pm, &pm->grid_btn_live), &r);
  pm->grid_btn_live = r;
  bx += r.w + gap_btn;

  char mode_lbl[32];
  snprintf(mode_lbl, sizeof(mode_lbl), "Grid %dx%d [G]", cols, rows);
  text_renderer_draw_button(renderer, mode_lbl, bx, by, 114, btn_h,
                            UI_BTN_STYLE_DEFAULT,
                            playback_btn_hovered(pm, &pm->grid_btn_mode),
                            playback_btn_pressed(pm, &pm->grid_btn_mode), &r);
  pm->grid_btn_mode = r;
  bx += r.w + gap_btn;

  const DcfMediaEntry *cur_sel =
      (pm->current_index >= 0 &&
       (size_t)pm->current_index < pm->media_list.count)
          ? &pm->media_list.entries[pm->current_index]
          : NULL;

  text_renderer_draw_button(
      renderer, (cur_sel && cur_sel->is_protected) ? "Locked [L]" : "Lock [L]",
      bx, by, 92, btn_h,
      (cur_sel && cur_sel->is_protected) ? UI_BTN_STYLE_ACCENT
                                         : UI_BTN_STYLE_DEFAULT,
      playback_btn_hovered(pm, &pm->grid_btn_lock),
      playback_btn_pressed(pm, &pm->grid_btn_lock), &r);
  pm->grid_btn_lock = r;
  bx += r.w + gap_btn;

  text_renderer_draw_button(renderer, "Delete [Del]", bx, by, 104, btn_h,
                            UI_BTN_STYLE_DANGER,
                            playback_btn_hovered(pm, &pm->grid_btn_delete),
                            playback_btn_pressed(pm, &pm->grid_btn_delete), &r);
  pm->grid_btn_delete = r;
  bx += r.w + gap_btn;

  char page_badge[96];
  snprintf(page_badge, sizeof(page_badge), "Page %d/%d (%zu)", cur_page + 1,
           total_pages, pm->media_list.count);
  SDL_Color white = {255, 255, 255, 255};
  SDL_Color panel_bg = {0, 0, 0, 190};
  SDL_Color panel_border = {255, 255, 255, 70};
  text_renderer_draw_badge(renderer, page_badge, bx, by + 3, white, panel_bg,
                           panel_border, NULL);

  /* Left/Right vertically centered page navigation buttons */
  int nav_h = 68;
  int nav_w = 48;
  int nav_y = (win_h - nav_h) / 2;
  text_renderer_draw_button(
      renderer, "<", 12, nav_y, nav_w, nav_h, UI_BTN_STYLE_DEFAULT,
      playback_btn_hovered(pm, &pm->grid_btn_prev_page),
      playback_btn_pressed(pm, &pm->grid_btn_prev_page),
      &pm->grid_btn_prev_page);
  text_renderer_draw_button(
      renderer, ">", win_w - nav_w - 12, nav_y, nav_w, nav_h,
      UI_BTN_STYLE_DEFAULT, playback_btn_hovered(pm, &pm->grid_btn_next_page),
      playback_btn_pressed(pm, &pm->grid_btn_next_page),
      &pm->grid_btn_next_page);

  int margin_x = 68;
  int top_y = 56;
  int bottom_y = win_h - 46;
  int avail_w = win_w - margin_x * 2;
  int avail_h = bottom_y - top_y;
  int gap = 10;

  for (int i = 0; i < PLAYBACK_MAX_GRID_CELLS; ++i) {
    pm->grid_cell_rects[i] = (SDL_Rect){0, 0, 0, 0};
    pm->grid_cell_media_indices[i] = -1;
  }

  int cell_w = (avail_w - gap * (cols - 1)) / cols;
  int cell_h = (avail_h - gap * (rows - 1)) / rows;
  if (cell_w < 32 || cell_h < 32) {
    return;
  }

  for (int i = 0; i < per_page; ++i) {
    int media_idx = start_idx + i;
    if ((size_t)media_idx >= pm->media_list.count) {
      break;
    }

    int r_idx = i / cols;
    int c_idx = i % cols;
    SDL_Rect cell_rect = {margin_x + c_idx * (cell_w + gap),
                          top_y + r_idx * (cell_h + gap), cell_w, cell_h};
    pm->grid_cell_rects[i] = cell_rect;
    pm->grid_cell_media_indices[i] = media_idx;

    bool cell_hovered = playback_btn_hovered(pm, &cell_rect);
    SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
    if (cell_hovered) {
      SDL_SetRenderDrawColor(renderer, 46, 52, 66, 255);
    } else {
      SDL_SetRenderDrawColor(renderer, 28, 28, 34, 255);
    }
    SDL_RenderFillRect(renderer, &cell_rect);

    if (pm->grid_textures[i]) {
      SDL_Rect inner_bounds = {cell_rect.x + 4, cell_rect.y + 4,
                               cell_rect.w - 8, cell_rect.h - 8};
      SDL_Rect fit_rect;
      ui_calc_aspect_fit_rect(pm->grid_tex_w[i], pm->grid_tex_h[i],
                              &inner_bounds, &fit_rect);
      SDL_RenderCopy(renderer, pm->grid_textures[i], NULL, &fit_rect);
    }

    const DcfMediaEntry *entry = &pm->media_list.entries[media_idx];

    /* Label strip at bottom of cell */
    SDL_Rect strip = {cell_rect.x, cell_rect.y + cell_rect.h - 24, cell_rect.w,
                      24};
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 170);
    SDL_RenderFillRect(renderer, &strip);

    char cell_label[300];
    snprintf(cell_label, sizeof(cell_label), "#%d %s", media_idx + 1,
             entry->filename);
    text_renderer_draw_text(renderer, cell_label, cell_rect.x + 6,
                            cell_rect.y + cell_rect.h - 22, white, NULL, NULL);

    /* Protected badge on thumbnail */
    if (entry->is_protected) {
      SDL_Color lock_fg = {255, 225, 60, 255};
      SDL_Color lock_bg = {80, 50, 0, 210};
      SDL_Color lock_bd = {255, 200, 40, 220};
      text_renderer_draw_badge(renderer, "LOCK", cell_rect.x + 6,
                               cell_rect.y + 6, lock_fg, lock_bg, lock_bd,
                               NULL);
    }

    /* Highlight border for selected or hovered thumbnail */
    if (media_idx == pm->current_index) {
      SDL_SetRenderDrawColor(renderer, 0, 220, 255, 255);
      for (int b = 0; b < 3; ++b) {
        SDL_Rect sel_rect = {cell_rect.x - b, cell_rect.y - b,
                             cell_rect.w + b * 2, cell_rect.h + b * 2};
        SDL_RenderDrawRect(renderer, &sel_rect);
      }
    } else if (cell_hovered) {
      SDL_SetRenderDrawColor(renderer, 140, 210, 255, 230);
      SDL_RenderDrawRect(renderer, &cell_rect);
    } else {
      SDL_SetRenderDrawColor(renderer, 90, 90, 100, 200);
      SDL_RenderDrawRect(renderer, &cell_rect);
    }
  }

  /* Bottom selected file summary */
  if (pm->current_index >= 0 &&
      (size_t)pm->current_index < pm->media_list.count) {
    const DcfMediaEntry *sel = &pm->media_list.entries[pm->current_index];
    char footer[640];
    snprintf(footer, sizeof(footer),
             "Selected [%d/%zu]: %s   (%.2f MiB)%s   (Tap thumbnail to open)",
             pm->current_index + 1, pm->media_list.count, sel->display_name,
             (double)sel->file_size / (1024.0 * 1024.0),
             sel->is_protected ? "   [PROTECTED]" : "");
    text_renderer_draw_badge(renderer, footer, 12, win_h - 38, white, panel_bg,
                             panel_border, NULL);
  }
}

static void render_delete_dialog(PlaybackManager *pm, SDL_Renderer *renderer,
                                 int win_w, int win_h) {
  if (!pm || !pm->delete_dialog_open || pm->current_index < 0 ||
      (size_t)pm->current_index >= pm->media_list.count) {
    return;
  }

  /* Dim full screen behind modal */
  SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND);
  SDL_SetRenderDrawColor(renderer, 0, 0, 0, 150);
  SDL_Rect full = {0, 0, win_w, win_h};
  SDL_RenderFillRect(renderer, &full);

  int dlg_w = 500;
  int dlg_h = 240;
  SDL_Rect dlg = {(win_w - dlg_w) / 2, (win_h - dlg_h) / 2, dlg_w, dlg_h};
  pm->dlg_rect = dlg;
  SDL_Color bg = {22, 24, 30, 245};
  SDL_Color border = {255, 110, 110, 230};
  text_renderer_draw_panel(renderer, &dlg, bg, border);

  const DcfMediaEntry *entry = &pm->media_list.entries[pm->current_index];
  char title[640];
  snprintf(title, sizeof(title), "Delete Photo Confirmation (%s)",
           entry->display_name);

  SDL_Color title_col = {255, 150, 150, 255};
  text_renderer_draw_text(renderer, title, dlg.x + 20, dlg.y + 18, title_col,
                          NULL, NULL);

  const char *options[3] = {"[1] Delete Current Photo",
                            "[2] Delete All Unprotected Photos", "[3] Cancel"};

  for (int i = 0; i < 3; ++i) {
    SDL_Rect row = {dlg.x + 20, dlg.y + 58 + i * 44, dlg.w - 40, 38};
    pm->dlg_option_rects[i] = row;
    bool selected = (pm->delete_dialog_selection == i);
    bool hovered = playback_btn_hovered(pm, &row);
    bool pressed = playback_btn_pressed(pm, &row);
    UiButtonStyle style = UI_BTN_STYLE_DEFAULT;
    if (selected) {
      style = (i == 2) ? UI_BTN_STYLE_ACTIVE : UI_BTN_STYLE_DANGER;
    }
    text_renderer_draw_button(renderer, options[i], row.x, row.y, row.w, row.h,
                              style, hovered, pressed,
                              &pm->dlg_option_rects[i]);
  }

  SDL_Color hint_col = {190, 195, 205, 255};
  text_renderer_draw_text(
      renderer, "Tap option or [Up/Down]:Select  [Enter]:Confirm  [Esc]:Cancel",
      dlg.x + 20, dlg.y + dlg.h - 28, hint_col, NULL, NULL);
}

static void render_quick_review(PlaybackManager *pm, SDL_Renderer *renderer,
                                int win_w, int win_h) {
  SDL_Rect screen_bounds = {0, 0, win_w, win_h};
  SDL_Rect viewport_rect;
  ui_calc_aspect_fit_rect(pm->current_tex_w, pm->current_tex_h, &screen_bounds,
                          &viewport_rect);
  if (pm->current_texture) {
    SDL_RenderCopy(renderer, pm->current_texture, NULL, &viewport_rect);
  }

  uint32_t elapsed = SDL_GetTicks() - pm->quick_review_start_ms;
  uint32_t remain_ms = elapsed < pm->quick_review_duration_ms
                           ? (pm->quick_review_duration_ms - elapsed)
                           : 0;

  char banner[640];
  snprintf(banner, sizeof(banner), "[QUICK REVIEW %.1fs] Saved: %s (%dx%d)",
           (double)remain_ms / 1000.0, pm->quick_review_filepath,
           pm->current_meta.width, pm->current_meta.height);

  SDL_Color green = {120, 255, 150, 255};
  SDL_Color bg = {0, 0, 0, 190};
  SDL_Color border = {120, 255, 150, 160};
  text_renderer_draw_badge(renderer, banner, 12, 12, green, bg, border, NULL);

  /* Bottom interactive action buttons for Quick Review */
  int bx = 12;
  int by = win_h - 50;
  int gap = 10;
  int btn_h = 40;
  SDL_Rect r;

  text_renderer_draw_button(renderer, "Delete [Del]", bx, by, 128, btn_h,
                            UI_BTN_STYLE_DANGER,
                            playback_btn_hovered(pm, &pm->qr_btn_delete),
                            playback_btn_pressed(pm, &pm->qr_btn_delete), &r);
  pm->qr_btn_delete = r;
  bx += r.w + gap;

  text_renderer_draw_button(
      renderer, pm->quick_review_protected ? "Protected [L]" : "Protect [L]",
      bx, by, 134, btn_h,
      pm->quick_review_protected ? UI_BTN_STYLE_ACCENT : UI_BTN_STYLE_DEFAULT,
      playback_btn_hovered(pm, &pm->qr_btn_protect),
      playback_btn_pressed(pm, &pm->qr_btn_protect), &r);
  pm->qr_btn_protect = r;
  bx += r.w + gap;

  text_renderer_draw_button(renderer, "Playback [P]", bx, by, 134, btn_h,
                            UI_BTN_STYLE_ACTIVE,
                            playback_btn_hovered(pm, &pm->qr_btn_playback),
                            playback_btn_pressed(pm, &pm->qr_btn_playback), &r);
  pm->qr_btn_playback = r;
  bx += r.w + gap;

  text_renderer_draw_button(renderer, "Live View [Space]", bx, by, 156, btn_h,
                            UI_BTN_STYLE_SUCCESS,
                            playback_btn_hovered(pm, &pm->qr_btn_live),
                            playback_btn_pressed(pm, &pm->qr_btn_live), &r);
  pm->qr_btn_live = r;
}

static void render_empty_gallery(PlaybackManager *pm, SDL_Renderer *renderer,
                                 int win_w, int win_h) {
  const char *empty_msg =
      "No Images in DCIM  -  Tap or Press [P / Space] to Return to Live View";
  int tw = 0;
  int th = 0;
  text_renderer_measure_text(empty_msg, &tw, &th);
  int bw = tw + 40;
  int bh = 48;
  int bx = (win_w - bw) / 2;
  int by = (win_h - bh) / 2;
  text_renderer_draw_button(
      renderer, empty_msg, bx, by, bw, bh, UI_BTN_STYLE_ACTIVE,
      playback_btn_hovered(pm, &pm->empty_btn_live),
      playback_btn_pressed(pm, &pm->empty_btn_live), &pm->empty_btn_live);
}

void playback_manager_render(PlaybackManager *pm, SDL_Renderer *renderer,
                             int win_w, int win_h) {
  if (!pm || !renderer) {
    return;
  }

  SDL_SetRenderDrawColor(renderer, 10, 10, 12, 255);
  SDL_RenderClear(renderer);

  if (pm->mode == APP_MODE_QUICK_REVIEW) {
    render_quick_review(pm, renderer, win_w, win_h);
    playback_manager_render_toast(pm, renderer, win_w, win_h);
    return;
  }

  /* APP_MODE_PLAYBACK */
  if (pm->media_list.count == 0 || pm->current_index < 0) {
    render_empty_gallery(pm, renderer, win_w, win_h);
    playback_manager_render_toast(pm, renderer, win_w, win_h);
    return;
  }

  if (pm->view_mode == PLAY_VIEW_SINGLE) {
    render_single_view(pm, renderer, win_w, win_h);
  } else {
    render_grid_view(pm, renderer, win_w, win_h);
  }

  if (pm->delete_dialog_open) {
    render_delete_dialog(pm, renderer, win_w, win_h);
  }

  playback_manager_render_toast(pm, renderer, win_w, win_h);
}

void playback_manager_render_toast(PlaybackManager *pm, SDL_Renderer *renderer,
                                   int win_w, int win_h) {
  (void)win_h;
  if (!pm || !renderer || pm->toast_message[0] == '\0') {
    return;
  }

  uint32_t now = SDL_GetTicks();
  if (SDL_TICKS_PASSED(now, pm->toast_expire_ms)) {
    pm->toast_message[0] = '\0';
    return;
  }

  int tw = 0;
  int th = 0;
  text_renderer_measure_text(pm->toast_message, &tw, &th);
  int x = (win_w - (tw + 28)) / 2;
  if (x < 12) {
    x = 12;
  }

  SDL_Color fg = {255, 245, 190, 255};
  SDL_Color bg = {35, 30, 10, 230};
  SDL_Color bd = {255, 210, 70, 230};
  text_renderer_draw_badge(renderer, pm->toast_message, x, 52, fg, bg, bd,
                           NULL);
}
