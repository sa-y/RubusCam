#ifndef IMAGE_UTILS_H
#define IMAGE_UTILS_H

#include <SDL2/SDL.h>

#include "camera_stream.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Crop a captured RGB24/BGR24 still frame in-place to match the specified
 * aspect ratio (aspect_w : aspect_h), aligning cropped dimensions to even
 * pixels for clean JPEG chroma subsampling. No-op if inputs are invalid or
 * dimensions already match.
 */
void image_utils_crop_still_aspect(CameraCapturedStill *still, int aspect_w,
                                   int aspect_h, const char *label);

/*
 * Create a GPU texture from an SDL_Surface, automatically downscaling if the
 * surface exceeds the hardware renderer's max_texture_width/max_texture_height
 * or the optional (max_target_w, max_target_h) limits.
 */
SDL_Texture *image_utils_create_safe_texture(SDL_Renderer *renderer,
                                             SDL_Surface *surf,
                                             int max_target_w, int max_target_h,
                                             int *out_tex_w, int *out_tex_h);

#ifdef __cplusplus
}
#endif

#endif /* IMAGE_UTILS_H */
