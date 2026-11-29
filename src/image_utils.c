#include "image_utils.h"

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "app_log.h"
#include "text_renderer.h"

void image_utils_crop_still_aspect(CameraCapturedStill *still, int aspect_w,
                                   int aspect_h, const char *label) {
  if (!still || !still->data || still->width <= 0 || still->height <= 0 ||
      aspect_w <= 0 || aspect_h <= 0) {
    return;
  }

  SDL_Rect full_bounds = {0, 0, still->width, still->height};
  SDL_Rect crop_rect = {0, 0, still->width, still->height};
  ui_calc_aspect_fit_rect(aspect_w, aspect_h, &full_bounds, &crop_rect);

  /* Align cropped dimensions to even pixels for clean JPEG chroma subsampling */
  int crop_w = crop_rect.w & ~1;
  int crop_h = crop_rect.h & ~1;
  if (crop_w < 2) {
    crop_w = crop_rect.w;
  }
  if (crop_h < 2) {
    crop_h = crop_rect.h;
  }
  int crop_x = (still->width - crop_w) / 2;
  int crop_y = (still->height - crop_h) / 2;

  if (crop_w <= 0 || crop_h <= 0 ||
      (crop_w == still->width && crop_h == still->height)) {
    return;
  }

  int src_stride = still->stride > 0 ? still->stride : (still->width * 3);
  int dst_stride = crop_w * 3;

  for (int y = 0; y < crop_h; ++y) {
    const uint8_t *src_row = still->data +
                             (size_t)(crop_y + y) * (size_t)src_stride +
                             (size_t)crop_x * 3U;
    uint8_t *dst_row = still->data + (size_t)y * (size_t)dst_stride;
    if (dst_row != src_row) {
      memmove(dst_row, src_row, (size_t)dst_stride);
    }
  }

  still->width = crop_w;
  still->height = crop_h;
  still->stride = dst_stride;
  still->size = (size_t)dst_stride * (size_t)crop_h;
  if (label && label[0] != '\0') {
    APP_LOG_INFO("[-] アスペクト比クロップ適用 (%s): %dx%d", label, crop_w,
                 crop_h);
  }
}

SDL_Texture *image_utils_create_safe_texture(SDL_Renderer *renderer,
                                             SDL_Surface *surf,
                                             int max_target_w, int max_target_h,
                                             int *out_tex_w, int *out_tex_h) {
  if (!renderer || !surf) {
    return NULL;
  }

  int limit_w = 4096;
  int limit_h = 4096;
  SDL_RendererInfo info;
  if (SDL_GetRendererInfo(renderer, &info) == 0) {
    if (info.max_texture_width > 0) {
      limit_w = info.max_texture_width;
    }
    if (info.max_texture_height > 0) {
      limit_h = info.max_texture_height;
    }
  }

  if (max_target_w > 0 && max_target_w < limit_w) {
    limit_w = max_target_w;
  }
  if (max_target_h > 0 && max_target_h < limit_h) {
    limit_h = max_target_h;
  }

  if (surf->w <= limit_w && surf->h <= limit_h) {
    SDL_Texture *tex = SDL_CreateTextureFromSurface(renderer, surf);
    if (tex) {
      if (out_tex_w) {
        *out_tex_w = surf->w;
      }
      if (out_tex_h) {
        *out_tex_h = surf->h;
      }
      return tex;
    }
  }

  /* Scale down proportionally to fit within (limit_w, limit_h) */
  float scale_x = (float)limit_w / (float)surf->w;
  float scale_y = (float)limit_h / (float)surf->h;
  float scale = scale_x < scale_y ? scale_x : scale_y;
  int scaled_w = (int)((float)surf->w * scale);
  int scaled_h = (int)((float)surf->h * scale);
  if (scaled_w < 1) {
    scaled_w = 1;
  }
  if (scaled_h < 1) {
    scaled_h = 1;
  }

  Uint32 target_fmt = SDL_PIXELFORMAT_RGB24;
  SDL_Surface *src_surf = surf;
  SDL_Surface *converted_surf = NULL;

  if (surf->format && (surf->format->format == SDL_PIXELFORMAT_RGB24 ||
                       surf->format->format == SDL_PIXELFORMAT_BGR24)) {
    target_fmt = surf->format->format;
  } else {
    converted_surf = SDL_ConvertSurfaceFormat(surf, SDL_PIXELFORMAT_RGB24, 0);
    if (!converted_surf) {
      return NULL;
    }
    src_surf = converted_surf;
  }

  SDL_Surface *scaled_surf =
      SDL_CreateRGBSurfaceWithFormat(0, scaled_w, scaled_h, 24, target_fmt);
  if (!scaled_surf) {
    if (converted_surf) {
      SDL_FreeSurface(converted_surf);
    }
    return NULL;
  }

  SDL_BlitScaled(src_surf, NULL, scaled_surf, NULL);
  if (converted_surf) {
    SDL_FreeSurface(converted_surf);
  }

  SDL_Texture *tex = SDL_CreateTextureFromSurface(renderer, scaled_surf);
  if (tex) {
    if (out_tex_w) {
      *out_tex_w = scaled_w;
    }
    if (out_tex_h) {
      *out_tex_h = scaled_h;
    }
  }
  SDL_FreeSurface(scaled_surf);
  return tex;
}
