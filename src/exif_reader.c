#include "exif_reader.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL2/SDL_image.h>

#include "exif_writer.h"

/*
 * Overflow-safe range check for 32-bit platforms: ensures [offset, offset + len)
 * fits within [0, total] without wrapping size_t on addition.
 */
static bool exif_range_in_bounds(size_t offset, size_t len, size_t total) {
  return offset <= total && len <= total - offset;
}

static uint16_t read_u16(const uint8_t *p, bool little_endian) {
  if (little_endian) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
  }
  return ((uint16_t)p[0] << 8) | (uint16_t)p[1];
}

static uint32_t read_u32(const uint8_t *p, bool little_endian) {
  if (little_endian) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
  }
  return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
         ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

typedef bool (*JpegSegmentCallback)(uint8_t marker, const uint8_t *seg_data,
                                    size_t seg_payload_len, void *user_data);

/*
 * Scan JPEG header segments (up to SOS/EOI or 66,560 bytes) and invoke cb
 * for each marker segment. Stops early if cb returns false.
 */
static bool scan_jpeg_file_segments(const char *filepath,
                                    JpegSegmentCallback cb, void *user_data) {
  if (!filepath || filepath[0] == '\0' || !cb) {
    return false;
  }

  FILE *fp = fopen(filepath, "rb");
  if (!fp) {
    return false;
  }

  const size_t buf_cap = 66560U;
  uint8_t *buf = (uint8_t *)malloc(buf_cap);
  if (!buf) {
    fclose(fp);
    return false;
  }

  size_t nread = fread(buf, 1, buf_cap, fp);
  fclose(fp);

  if (nread < 4U || buf[0] != 0xFF || buf[1] != 0xD8) {
    free(buf);
    return false;
  }

  size_t pos = 2U;
  while (exif_range_in_bounds(pos, 4U, nread)) {
    if (buf[pos] != 0xFF) {
      pos++;
      continue;
    }
    while (pos < nread && buf[pos] == 0xFF) {
      pos++;
    }
    if (pos >= nread) {
      break;
    }
    uint8_t marker = buf[pos++];
    if (marker == 0xD9 || marker == 0xDA) {
      /* EOI or SOS (Start of Scan): metadata headers end here */
      break;
    }
    if (!exif_range_in_bounds(pos, 2U, nread)) {
      break;
    }
    uint16_t seg_len = ((uint16_t)buf[pos] << 8) | (uint16_t)buf[pos + 1];
    if (seg_len < 2U || !exif_range_in_bounds(pos, (size_t)seg_len, nread)) {
      break;
    }

    const uint8_t *seg_data = buf + pos + 2U;
    size_t seg_payload_len = (size_t)seg_len - 2U;
    if (!cb(marker, seg_data, seg_payload_len, user_data)) {
      break;
    }

    pos += (size_t)seg_len;
  }

  free(buf);
  return true;
}

/*
 * Validate an APP1 Exif segment payload and extract the TIFF base pointer,
 * length, endianness flag, and IFD0 offset.
 */
static bool parse_exif_tiff_header(const uint8_t *seg_data,
                                   size_t seg_payload_len,
                                   const uint8_t **out_tiff_base,
                                   size_t *out_tiff_len, bool *out_le,
                                   uint32_t *out_ifd0_off) {
  if (!seg_data || seg_payload_len <= 14U ||
      memcmp(seg_data, "Exif\0\0", 6) != 0) {
    return false;
  }
  const uint8_t *tiff_base = seg_data + 6;
  size_t tiff_len = seg_payload_len - 6U;
  bool le = (tiff_base[0] == 'I' && tiff_base[1] == 'I');
  bool be = (tiff_base[0] == 'M' && tiff_base[1] == 'M');
  if ((!le && !be) || read_u16(tiff_base + 2, le) != 0x002A) {
    return false;
  }
  *out_tiff_base = tiff_base;
  *out_tiff_len = tiff_len;
  *out_le = le;
  *out_ifd0_off = read_u32(tiff_base + 4, le);
  return true;
}

static bool copy_exif_ascii(const uint8_t *tiff_base, size_t tiff_len,
                            size_t entry_pos, uint32_t count,
                            uint32_t val_offset, char *dst, size_t dst_size) {
  if (!dst || dst_size == 0U || count == 0U) {
    return false;
  }
  const uint8_t *str_ptr = NULL;
  if (count <= 4U) {
    str_ptr = tiff_base + entry_pos + 8U;
  } else if (exif_range_in_bounds((size_t)val_offset, (size_t)count,
                                  tiff_len)) {
    str_ptr = tiff_base + val_offset;
  }
  if (!str_ptr) {
    return false;
  }
  size_t copy_len =
      ((size_t)count < dst_size - 1U) ? (size_t)count : (dst_size - 1U);
  memcpy(dst, str_ptr, copy_len);
  dst[copy_len] = '\0';
  return true;
}

static void parse_exif_ifd(const uint8_t *tiff_base, size_t tiff_len,
                           uint32_t ifd_offset, bool le, PhotoMetadata *meta,
                           int depth) {
  if (depth > 3 ||
      !exif_range_in_bounds((size_t)ifd_offset, 2U, tiff_len)) {
    return;
  }

  uint16_t num_entries = read_u16(tiff_base + ifd_offset, le);
  size_t pos = (size_t)ifd_offset + 2U;

  for (uint16_t i = 0; i < num_entries; ++i, pos += 12U) {
    if (!exif_range_in_bounds(pos, 12U, tiff_len)) {
      break;
    }
    uint16_t tag = read_u16(tiff_base + pos, le);
    uint16_t type = read_u16(tiff_base + pos + 2, le);
    uint32_t count = read_u32(tiff_base + pos + 4, le);
    uint32_t val_offset = read_u32(tiff_base + pos + 8, le);

    if (tag == EXIF_TAG_EXIF_IFD_POINTER &&
        (type == EXIF_TIFF_TYPE_LONG || type == EXIF_TIFF_TYPE_SHORT)) {
      /* Exif SubIFD pointer */
      parse_exif_ifd(tiff_base, tiff_len, val_offset, le, meta, depth + 1);
    } else if (tag == EXIF_TAG_MODEL && type == EXIF_TIFF_TYPE_ASCII) {
      if (copy_exif_ascii(tiff_base, tiff_len, pos, count, val_offset,
                          meta->camera_model, sizeof(meta->camera_model))) {
        meta->has_exif = true;
      }
    } else if ((tag == EXIF_TAG_DATETIME_ORIGINAL || tag == EXIF_TAG_DATETIME) &&
               type == EXIF_TIFF_TYPE_ASCII) {
      if (tag == EXIF_TAG_DATETIME && meta->datetime_str[0] != '\0') {
        continue;
      }
      if (copy_exif_ascii(tiff_base, tiff_len, pos, count, val_offset,
                          meta->datetime_str, sizeof(meta->datetime_str))) {
        meta->has_exif = true;
      }
    } else if (tag == EXIF_TAG_ISO_SPEED_RATINGS) {
      /* ISOSpeedRatings (SHORT or LONG) */
      if (type == EXIF_TIFF_TYPE_SHORT) {
        meta->iso_value = (int)read_u16(tiff_base + pos + 8, le);
      } else if (type == EXIF_TIFF_TYPE_LONG) {
        meta->iso_value = (int)val_offset;
      }
      meta->has_exif = true;
    } else if (tag == EXIF_TAG_EXPOSURE_TIME &&
               type == EXIF_TIFF_TYPE_RATIONAL &&
               exif_range_in_bounds((size_t)val_offset, 8U, tiff_len)) {
      /* ExposureTime (RATIONAL: num / den seconds) */
      uint32_t num = read_u32(tiff_base + val_offset, le);
      uint32_t den = read_u32(tiff_base + val_offset + 4, le);
      if (den > 0) {
        double secs = (double)num / (double)den;
        meta->exposure_us = (int32_t)(secs * 1000000.0 + 0.5);
        meta->has_exif = true;
      }
    } else if (tag == EXIF_TAG_FNUMBER && type == EXIF_TIFF_TYPE_RATIONAL &&
               exif_range_in_bounds((size_t)val_offset, 8U, tiff_len)) {
      /* FNumber (RATIONAL) */
      uint32_t num = read_u32(tiff_base + val_offset, le);
      uint32_t den = read_u32(tiff_base + val_offset + 4, le);
      if (den > 0) {
        meta->f_number = (float)num / (float)den;
        meta->has_exif = true;
      }
    } else if (tag == EXIF_TAG_EXPOSURE_BIAS &&
               type == EXIF_TIFF_TYPE_SRATIONAL &&
               exif_range_in_bounds((size_t)val_offset, 8U, tiff_len)) {
      /* ExposureBiasValue (SRATIONAL) */
      int32_t num = (int32_t)read_u32(tiff_base + val_offset, le);
      int32_t den = (int32_t)read_u32(tiff_base + val_offset + 4, le);
      if (den != 0) {
        meta->ev_bias = (float)num / (float)den;
        meta->has_exif = true;
      }
    } else if (tag == EXIF_TAG_METERING_MODE && type == EXIF_TIFF_TYPE_SHORT) {
      /* MeteringMode (SHORT: 2=Center, 3=Spot, 5=Pattern) */
      meta->metering_mode = read_u16(tiff_base + pos + 8, le);
      meta->has_exif = true;
    } else if (tag == EXIF_TAG_LIGHT_SOURCE && type == EXIF_TIFF_TYPE_SHORT) {
      /* LightSource (SHORT) */
      meta->light_source = read_u16(tiff_base + pos + 8, le);
      meta->has_exif = true;
    } else if (tag == EXIF_TAG_FOCAL_LENGTH &&
               type == EXIF_TIFF_TYPE_RATIONAL &&
               exif_range_in_bounds((size_t)val_offset, 8U, tiff_len)) {
      /* FocalLength (RATIONAL) */
      uint32_t num = read_u32(tiff_base + val_offset, le);
      uint32_t den = read_u32(tiff_base + val_offset + 4, le);
      if (den > 0) {
        meta->focal_length_mm = (float)num / (float)den;
        meta->has_exif = true;
      }
    } else if (tag == EXIF_TAG_PIXEL_X_DIM && meta->width <= 0) {
      /* PixelXDimension (SHORT or LONG) */
      int w = (type == EXIF_TIFF_TYPE_SHORT)
                  ? (int)read_u16(tiff_base + pos + 8, le)
                  : (int)val_offset;
      if (w > 0) {
        meta->width = w;
      }
    } else if (tag == EXIF_TAG_PIXEL_Y_DIM && meta->height <= 0) {
      /* PixelYDimension (SHORT or LONG) */
      int h = (type == EXIF_TIFF_TYPE_SHORT)
                  ? (int)read_u16(tiff_base + pos + 8, le)
                  : (int)val_offset;
      if (h > 0) {
        meta->height = h;
      }
    } else if (tag == EXIF_TAG_WHITE_BALANCE && type == EXIF_TIFF_TYPE_SHORT) {
      /* WhiteBalance (SHORT: 0 = Auto, 1 = Manual) */
      meta->wb_mode = read_u16(tiff_base + pos + 8, le);
      meta->has_exif = true;
    }
  }
}

static bool metadata_segment_cb(uint8_t marker, const uint8_t *seg_data,
                                size_t seg_payload_len, void *user_data) {
  PhotoMetadata *out_meta = (PhotoMetadata *)user_data;
  if ((marker == 0xC0 || marker == 0xC2) && seg_payload_len >= 5U) {
    /* SOF0 (Baseline) or SOF2 (Progressive) */
    out_meta->height = ((int)seg_data[1] << 8) | (int)seg_data[2];
    out_meta->width = ((int)seg_data[3] << 8) | (int)seg_data[4];
  } else if (marker == 0xE1) {
    const uint8_t *tiff_base = NULL;
    size_t tiff_len = 0;
    bool le = false;
    uint32_t ifd0_off = 0;
    if (parse_exif_tiff_header(seg_data, seg_payload_len, &tiff_base, &tiff_len,
                               &le, &ifd0_off)) {
      parse_exif_ifd(tiff_base, tiff_len, ifd0_off, le, out_meta, 0);
    }
  }
  return true;
}

static bool thumbnail_segment_cb(uint8_t marker, const uint8_t *seg_data,
                                 size_t seg_payload_len, void *user_data) {
  if (marker != 0xE1) {
    return true;
  }

  const uint8_t *tiff_base = NULL;
  size_t tiff_len = 0;
  bool le = false;
  uint32_t ifd0_off = 0;
  if (!parse_exif_tiff_header(seg_data, seg_payload_len, &tiff_base, &tiff_len,
                              &le, &ifd0_off)) {
    return true;
  }

  if (!exif_range_in_bounds((size_t)ifd0_off, 2U, tiff_len)) {
    return true;
  }
  uint16_t ifd0_count = read_u16(tiff_base + ifd0_off, le);
  size_t entries_bytes = (size_t)ifd0_count * 12U;
  if (!exif_range_in_bounds((size_t)ifd0_off + 2U, entries_bytes, tiff_len)) {
    return true;
  }
  size_t ifd1_ptr_off = (size_t)ifd0_off + 2U + entries_bytes;
  if (!exif_range_in_bounds(ifd1_ptr_off, 4U, tiff_len)) {
    return true;
  }
  uint32_t ifd1_off = read_u32(tiff_base + ifd1_ptr_off, le);
  if (ifd1_off == 0 || !exif_range_in_bounds((size_t)ifd1_off, 2U, tiff_len)) {
    return true;
  }

  uint16_t ifd1_count = read_u16(tiff_base + ifd1_off, le);
  size_t epos = (size_t)ifd1_off + 2U;
  uint32_t thumb_off = 0;
  uint32_t thumb_len = 0;

  for (uint16_t i = 0; i < ifd1_count; ++i, epos += 12U) {
    if (!exif_range_in_bounds(epos, 12U, tiff_len)) {
      break;
    }
    uint16_t tag = read_u16(tiff_base + epos, le);
    uint16_t type = read_u16(tiff_base + epos + 2, le);
    uint32_t val = (type == EXIF_TIFF_TYPE_SHORT)
                       ? (uint32_t)read_u16(tiff_base + epos + 8, le)
                       : read_u32(tiff_base + epos + 8, le);
    if (tag == EXIF_TAG_THUMB_OFFSET) {
      /* JPEGInterchangeFormat (thumbnail offset in TIFF) */
      thumb_off = val;
    } else if (tag == EXIF_TAG_THUMB_LENGTH) {
      /* JPEGInterchangeFormatLength (thumbnail byte size) */
      thumb_len = val;
    }
  }

  if (thumb_off > 0 && thumb_len >= 4U &&
      exif_range_in_bounds((size_t)thumb_off, (size_t)thumb_len, tiff_len) &&
      tiff_base[thumb_off] == 0xFF && tiff_base[thumb_off + 1] == 0xD8) {
    SDL_RWops *rw = SDL_RWFromConstMem(tiff_base + thumb_off, (int)thumb_len);
    if (rw) {
      SDL_Surface **out_surf = (SDL_Surface **)user_data;
      *out_surf = IMG_Load_RW(rw, 1);
      if (*out_surf) {
        return false; /* Found and decoded thumbnail; stop scanning */
      }
    }
  }
  return true;
}

void exif_reader_populate_from_exposure(
    PhotoMetadata *meta, int width, int height,
    const CameraExposureStatus *exp_status) {
  if (!meta) {
    return;
  }
  meta->width = width;
  meta->height = height;
  if (!exp_status) {
    return;
  }

  ExifMetadata exif;
  memset(&exif, 0, sizeof(exif));
  exif_apply_exposure_status(&exif, exp_status);
  meta->exposure_us = exif.exposure_us;
  meta->iso_value = exif.iso_value;
  meta->ev_bias = exif.ev_bias;
  meta->metering_mode = exif.metering_mode;
  meta->light_source = exif.light_source;
  meta->wb_mode = exif.wb_mode;
}

bool exif_reader_parse_jpeg(const char *filepath, PhotoMetadata *out_meta) {
  if (!filepath || !out_meta) {
    return false;
  }
  return scan_jpeg_file_segments(filepath, metadata_segment_cb, out_meta);
}

SDL_Surface *exif_reader_load_thumbnail_surface(const char *filepath) {
  SDL_Surface *thumb_surf = NULL;
  scan_jpeg_file_segments(filepath, thumbnail_segment_cb, &thumb_surf);
  return thumb_surf;
}
