#ifndef EXIF_READER_H
#define EXIF_READER_H

#include <stdbool.h>
#include <stdint.h>

#include <SDL2/SDL.h>

#include "camera_stream.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Parsed Exif / image metadata for a captured or stored JPEG photo.
 */
typedef struct {
  int width;
  int height;
  bool has_exif;
  char camera_model[64];
  char datetime_str[32];
  int32_t exposure_us;
  int iso_value;
  float ev_bias;
  float f_number;
  float focal_length_mm;
  uint16_t metering_mode;
  uint16_t light_source;
  uint16_t wb_mode;
} PhotoMetadata;

/*
 * Populate PhotoMetadata exposure fields and image dimensions from a
 * CameraExposureStatus snapshot (used as baseline for in-session captures).
 */
void exif_reader_populate_from_exposure(PhotoMetadata *meta, int width,
                                        int height,
                                        const CameraExposureStatus *exp_status);

/*
 * Parse JPEG SOF0/SOF2 dimensions and Exif 2.3 APP1 metadata from filepath
 * into out_meta. Does not clear pre-populated fields in out_meta, allowing
 * callers to seed fallback metadata beforehand.
 * Returns true if the JPEG header was read and scanned successfully.
 */
bool exif_reader_parse_jpeg(const char *filepath, PhotoMetadata *out_meta);

/*
 * Fast-path thumbnail loader: reads only the JPEG header, locates an embedded
 * Exif 2.3 IFD1 JPEG thumbnail (tags 0x0201 / 0x0202), and decodes it from
 * memory without decoding the primary image. Returns NULL if absent.
 */
SDL_Surface *exif_reader_load_thumbnail_surface(const char *filepath);

#ifdef __cplusplus
}
#endif

#endif /* EXIF_READER_H */
