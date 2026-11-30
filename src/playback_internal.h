#ifndef PLAYBACK_INTERNAL_H
#define PLAYBACK_INTERNAL_H

#include "playback_manager.h"

/*
 * Shared internal helpers used across playback_manager.c, playback_render.c,
 * and playback_input.c.
 */

int playback_get_zoom_step_count(void);
float playback_get_zoom_factor(int zoom_step_index);

int playback_get_grid_cells_per_page(PlayViewMode view_mode);
int playback_get_grid_columns(PlayViewMode view_mode);

void playback_reset_zoom_and_pan(PlaybackManager *pm);
void playback_clamp_pan_center(PlaybackManager *pm);

bool playback_load_current_photo(PlaybackManager *pm, SDL_Renderer *renderer);
void playback_ensure_grid_page_loaded(PlaybackManager *pm,
                                      SDL_Renderer *renderer);

void playback_quick_review_discard_photo(PlaybackManager *pm);
void playback_quick_review_toggle_protection(PlaybackManager *pm);
void playback_toggle_current_protection(PlaybackManager *pm);
void playback_execute_delete_single(PlaybackManager *pm,
                                    SDL_Renderer *renderer);
void playback_execute_delete_all_unprotected(PlaybackManager *pm,
                                             SDL_Renderer *renderer);

static inline bool playback_btn_hovered(const PlaybackManager *pm,
                                        const SDL_Rect *r) {
  return pm && ui_pointer_hovered(&pm->pointer, r);
}

static inline bool playback_btn_pressed(const PlaybackManager *pm,
                                        const SDL_Rect *r) {
  return pm && ui_pointer_pressed(&pm->pointer, r);
}

#endif /* PLAYBACK_INTERNAL_H */
