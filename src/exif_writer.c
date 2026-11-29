#include "exif_writer.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

/* TIFF Data Types are defined as EXIF_TIFF_TYPE_* in exif_writer.h */

static void write_le16(uint8_t *p, uint16_t v) {
  p[0] = (uint8_t)(v & 0xFFU);
  p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static void write_le32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)(v & 0xFFU);
  p[1] = (uint8_t)((v >> 8) & 0xFFU);
  p[2] = (uint8_t)((v >> 16) & 0xFFU);
  p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static uint32_t gcd_u32(uint32_t a, uint32_t b) {
  while (b != 0) {
    uint32_t t = a % b;
    a = b;
    b = t;
  }
  return a == 0 ? 1 : a;
}

static bool contains_substr_ci(const char *haystack, const char *needle) {
  if (!haystack || !needle || needle[0] == '\0') {
    return false;
  }
  size_t nlen = strlen(needle);
  for (const char *p = haystack; *p != '\0'; ++p) {
    size_t i = 0;
    while (i < nlen && p[i] != '\0' &&
           tolower((unsigned char)p[i]) == tolower((unsigned char)needle[i])) {
      ++i;
    }
    if (i == nlen) {
      return true;
    }
  }
  return false;
}

void exif_apply_exposure_status(ExifMetadata *meta,
                                const CameraExposureStatus *exp_status) {
  if (!meta || !exp_status) {
    return;
  }

  meta->exposure_us = exp_status->actual_exposure_us > 0
                          ? exp_status->actual_exposure_us
                          : exp_status->shutter_us_setting;
  if (exp_status->iso_setting > 0) {
    meta->iso_value = exp_status->iso_setting;
  } else {
    int actual_iso = (int)(exp_status->actual_analogue_gain * 100.0f + 0.5f);
    meta->iso_value = actual_iso >= 100 ? actual_iso : 100;
  }
  meta->ev_bias = exp_status->ev_compensation;
  meta->exp_mode =
      (exp_status->iso_setting > 0 || exp_status->shutter_us_setting > 0)
          ? EXIF_EXP_MODE_MANUAL
          : EXIF_EXP_MODE_AUTO;

  switch (exp_status->metering_mode) {
  case CAMERA_METERING_CENTRE_WEIGHTED:
    meta->metering_mode = EXIF_METERING_CENTER_WEIGHTED;
    break;
  case CAMERA_METERING_SPOT:
    meta->metering_mode = EXIF_METERING_SPOT;
    break;
  case CAMERA_METERING_MATRIX:
  default:
    meta->metering_mode = EXIF_METERING_PATTERN;
    break;
  }

  if (exp_status->awb_locked || exp_status->wb_mode != CAMERA_WB_MODE_AUTO) {
    meta->wb_mode = EXIF_WB_MANUAL;
  } else {
    meta->wb_mode = EXIF_WB_AUTO;
  }

  switch (exp_status->wb_mode) {
  case CAMERA_WB_MODE_DAYLIGHT:
    meta->light_source = EXIF_LIGHT_SOURCE_DAYLIGHT;
    break;
  case CAMERA_WB_MODE_FLUORESCENT:
    meta->light_source = EXIF_LIGHT_SOURCE_FLUORESCENT;
    break;
  case CAMERA_WB_MODE_TUNGSTEN:
    meta->light_source = EXIF_LIGHT_SOURCE_TUNGSTEN;
    break;
  case CAMERA_WB_MODE_CLOUDY:
    meta->light_source = EXIF_LIGHT_SOURCE_CLOUDY;
    break;
  case CAMERA_WB_MODE_SHADE:
    meta->light_source = EXIF_LIGHT_SOURCE_SHADE;
    break;
  case CAMERA_WB_MODE_KELVIN:
    meta->light_source = EXIF_LIGHT_SOURCE_OTHER;
    break;
  case CAMERA_WB_MODE_AUTO:
  default:
    meta->light_source = EXIF_LIGHT_SOURCE_UNKNOWN;
    break;
  }
}

const char *exif_metering_mode_label(uint16_t metering_mode) {
  switch (metering_mode) {
  case EXIF_METERING_CENTER_WEIGHTED:
    return "Center";
  case EXIF_METERING_SPOT:
    return "Spot";
  default:
    return "Matrix";
  }
}

const char *exif_wb_label(uint16_t wb_mode, uint16_t light_source) {
  switch (light_source) {
  case EXIF_LIGHT_SOURCE_DAYLIGHT:
    return "Daylight";
  case EXIF_LIGHT_SOURCE_FLUORESCENT:
    return "Fluoresc";
  case EXIF_LIGHT_SOURCE_TUNGSTEN:
    return "Tungsten";
  case EXIF_LIGHT_SOURCE_CLOUDY:
    return "Cloudy";
  case EXIF_LIGHT_SOURCE_SHADE:
    return "Shade";
  default:
    return (wb_mode == EXIF_WB_MANUAL) ? "Manual" : "Auto";
  }
}

void exif_metadata_init(ExifMetadata *meta, const char *camera_model, int width,
                        int height, const CameraExposureStatus *exp_status) {
  if (!meta) {
    return;
  }
  memset(meta, 0, sizeof(*meta));

  snprintf(meta->make, sizeof(meta->make), "Raspberry Pi");
  if (camera_model && camera_model[0] != '\0') {
    snprintf(meta->model, sizeof(meta->model), "%s", camera_model);
  } else {
    snprintf(meta->model, sizeof(meta->model), "RubusCam (libcamera)");
  }
  snprintf(meta->software, sizeof(meta->software), "RubusCam");

  time_t now = time(NULL);
  struct tm tm_buf;
  localtime_r(&now, &tm_buf);
  strftime(meta->datetime_str, sizeof(meta->datetime_str), "%Y:%m:%d %H:%M:%S",
           &tm_buf);

  meta->width = width > 0 ? width : 0;
  meta->height = height > 0 ? height : 0;

  /* Optical defaults based on Raspberry Pi Camera Module generation */
  if (contains_substr_ci(meta->model, "imx708")) {
    /* Camera Module 3 (IMX708): F1.8, 4.74mm */
    meta->f_number = 1.8f;
    meta->focal_length_mm = 4.74f;
  } else if (contains_substr_ci(meta->model, "imx219")) {
    /* Camera Module v2 (IMX219): F2.0, 3.04mm */
    meta->f_number = 2.0f;
    meta->focal_length_mm = 3.04f;
  } else if (contains_substr_ci(meta->model, "ov5647")) {
    /* Camera Module v1 (OV5647): F2.9, 3.60mm */
    meta->f_number = 2.9f;
    meta->focal_length_mm = 3.60f;
  } else {
    /* Default to Camera Module 3 optical specs */
    meta->f_number = 1.8f;
    meta->focal_length_mm = 4.74f;
  }

  meta->metering_mode = EXIF_METERING_PATTERN;
  meta->light_source = EXIF_LIGHT_SOURCE_UNKNOWN;
  meta->wb_mode = EXIF_WB_AUTO;
  meta->exp_mode = EXIF_EXP_MODE_AUTO;

  if (exp_status) {
    exif_apply_exposure_status(meta, exp_status);
  } else {
    meta->exposure_us = 16667;
    meta->iso_value = 100;
    meta->ev_bias = 0.0f;
  }
}

/*
 * Helper functions for writing TIFF IFD entries & out-of-line payloads.
 */
static void put_ifd_short(uint8_t *entry_ptr, uint16_t tag, uint16_t value) {
  write_le16(entry_ptr + 0, tag);
  write_le16(entry_ptr + 2, EXIF_TIFF_TYPE_SHORT);
  write_le32(entry_ptr + 4, 1);
  write_le16(entry_ptr + 8, value);
  write_le16(entry_ptr + 10, 0);
}

static void put_ifd_long(uint8_t *entry_ptr, uint16_t tag, uint32_t value) {
  write_le16(entry_ptr + 0, tag);
  write_le16(entry_ptr + 2, EXIF_TIFF_TYPE_LONG);
  write_le32(entry_ptr + 4, 1);
  write_le32(entry_ptr + 8, value);
}

static void put_ifd_undefined4(uint8_t *entry_ptr, uint16_t tag,
                               const char bytes[4]) {
  write_le16(entry_ptr + 0, tag);
  write_le16(entry_ptr + 2, EXIF_TIFF_TYPE_UNDEFINED);
  write_le32(entry_ptr + 4, 4);
  memcpy(entry_ptr + 8, bytes, 4);
}

static bool put_ifd_ascii(uint8_t *tiff_base, size_t tiff_cap,
                          uint8_t *entry_ptr, uint16_t tag, const char *str,
                          size_t *io_data_off) {
  if (!str) {
    str = "";
  }
  size_t count = strlen(str) + 1; /* Include NUL terminator */

  write_le16(entry_ptr + 0, tag);
  write_le16(entry_ptr + 2, EXIF_TIFF_TYPE_ASCII);
  write_le32(entry_ptr + 4, (uint32_t)count);

  if (count <= 4) {
    memset(entry_ptr + 8, 0, 4);
    memcpy(entry_ptr + 8, str, count);
    return true;
  }

  size_t off = *io_data_off;
  if (off + count > tiff_cap) {
    return false;
  }
  write_le32(entry_ptr + 8, (uint32_t)off);
  memcpy(tiff_base + off, str, count);
  off += count;
  if (off & 1U) {
    if (off < tiff_cap) {
      tiff_base[off] = 0;
    }
    off++;
  }
  *io_data_off = off;
  return true;
}

static bool put_ifd_rational(uint8_t *tiff_base, size_t tiff_cap,
                             uint8_t *entry_ptr, uint16_t tag, uint32_t num,
                             uint32_t den, size_t *io_data_off) {
  size_t off = *io_data_off;
  if (off + 8 > tiff_cap) {
    return false;
  }
  write_le16(entry_ptr + 0, tag);
  write_le16(entry_ptr + 2, EXIF_TIFF_TYPE_RATIONAL);
  write_le32(entry_ptr + 4, 1);
  write_le32(entry_ptr + 8, (uint32_t)off);

  write_le32(tiff_base + off, num);
  write_le32(tiff_base + off + 4, den);
  *io_data_off = off + 8;
  return true;
}

static bool put_ifd_srational(uint8_t *tiff_base, size_t tiff_cap,
                              uint8_t *entry_ptr, uint16_t tag, int32_t num,
                              int32_t den, size_t *io_data_off) {
  size_t off = *io_data_off;
  if (off + 8 > tiff_cap) {
    return false;
  }
  write_le16(entry_ptr + 0, tag);
  write_le16(entry_ptr + 2, EXIF_TIFF_TYPE_SRATIONAL);
  write_le32(entry_ptr + 4, 1);
  write_le32(entry_ptr + 8, (uint32_t)off);

  write_le32(tiff_base + off, (uint32_t)num);
  write_le32(tiff_base + off + 4, (uint32_t)den);
  *io_data_off = off + 8;
  return true;
}

size_t exif_build_app1_segment_with_thumbnail(const ExifMetadata *meta,
                                              const uint8_t *thumb_jpeg,
                                              size_t thumb_size,
                                              uint8_t *out_buf,
                                              size_t out_buf_capacity) {
  if (!meta || !out_buf || out_buf_capacity < 512) {
    return 0;
  }

  memset(out_buf, 0, out_buf_capacity);

  /* Reserve 10 bytes for APP1 header: FF E1 <len_hi> <len_lo> "Exif\0\0" */
  uint8_t *tiff_base = out_buf + 10;
  size_t tiff_cap = out_buf_capacity - 10;

  /* 1. TIFF Header (8 bytes, Little Endian 'II') */
  tiff_base[0] = 'I';
  tiff_base[1] = 'I';
  write_le16(tiff_base + 2, 0x002A);
  write_le32(tiff_base + 4, 8); /* Offset to IFD0 */

  /* 2. IFD0 (9 entries, sorted by tag in ascending order) */
  const uint16_t ifd0_count = 9;
  size_t ifd0_off = 8;
  write_le16(tiff_base + ifd0_off, ifd0_count);

  uint8_t *ifd0_entries = tiff_base + ifd0_off + 2;
  size_t ifd0_next_ptr_off = ifd0_off + 2 + (size_t)ifd0_count * 12;
  write_le32(tiff_base + ifd0_next_ptr_off, 0); /* Updated below if IFD1 fits */

  size_t data_off = ifd0_next_ptr_off + 4;

  const char *dt_str = meta->datetime_str[0] != '\0' ? meta->datetime_str
                                                     : "2026:01:01 00:00:00";

  /* IFD0 Entry 0: Make */
  if (!put_ifd_ascii(tiff_base, tiff_cap, ifd0_entries + 0 * 12, EXIF_TAG_MAKE,
                     meta->make, &data_off)) {
    return 0;
  }
  /* IFD0 Entry 1: Model */
  if (!put_ifd_ascii(tiff_base, tiff_cap, ifd0_entries + 1 * 12, EXIF_TAG_MODEL,
                     meta->model, &data_off)) {
    return 0;
  }
  /* IFD0 Entry 2: Orientation (1 = normal) */
  put_ifd_short(ifd0_entries + 2 * 12, EXIF_TAG_ORIENTATION, 1);
  /* IFD0 Entry 3: XResolution (72/1) */
  if (!put_ifd_rational(tiff_base, tiff_cap, ifd0_entries + 3 * 12,
                        EXIF_TAG_X_RESOLUTION, 72, 1, &data_off)) {
    return 0;
  }
  /* IFD0 Entry 4: YResolution (72/1) */
  if (!put_ifd_rational(tiff_base, tiff_cap, ifd0_entries + 4 * 12,
                        EXIF_TAG_Y_RESOLUTION, 72, 1, &data_off)) {
    return 0;
  }
  /* IFD0 Entry 5: ResolutionUnit (2 = inches) */
  put_ifd_short(ifd0_entries + 5 * 12, EXIF_TAG_RESOLUTION_UNIT, 2);
  /* IFD0 Entry 6: Software */
  if (!put_ifd_ascii(tiff_base, tiff_cap, ifd0_entries + 6 * 12,
                     EXIF_TAG_SOFTWARE, meta->software, &data_off)) {
    return 0;
  }
  /* IFD0 Entry 7: DateTime */
  if (!put_ifd_ascii(tiff_base, tiff_cap, ifd0_entries + 7 * 12,
                     EXIF_TAG_DATETIME, dt_str, &data_off)) {
    return 0;
  }

  /* SubIFD starts right after IFD0's data area */
  size_t subifd_off = data_off;
  /* IFD0 Entry 8: ExifIFDPointer */
  put_ifd_long(ifd0_entries + 8 * 12, EXIF_TAG_EXIF_IFD_POINTER,
               (uint32_t)subifd_off);

  /* 3. Exif SubIFD (15 entries, sorted by tag in ascending order) */
  const uint16_t sub_count = 15;
  size_t sub_next_ptr_off = subifd_off + 2 + (size_t)sub_count * 12;
  if (sub_next_ptr_off + 4 > tiff_cap) {
    return 0;
  }

  write_le16(tiff_base + subifd_off, sub_count);
  uint8_t *sub_entries = tiff_base + subifd_off + 2;
  write_le32(tiff_base + sub_next_ptr_off, 0);

  data_off = sub_next_ptr_off + 4;

  /* SubIFD Entry 0: ExposureTime (RATIONAL) */
  uint32_t exp_num =
      meta->exposure_us > 0 ? (uint32_t)meta->exposure_us : 16667U;
  uint32_t exp_den = 1000000U;
  uint32_t g = gcd_u32(exp_num, exp_den);
  exp_num /= g;
  exp_den /= g;
  if (!put_ifd_rational(tiff_base, tiff_cap, sub_entries + 0 * 12,
                        EXIF_TAG_EXPOSURE_TIME, exp_num, exp_den, &data_off)) {
    return 0;
  }

  /* SubIFD Entry 1: FNumber (RATIONAL) */
  uint32_t f_num =
      meta->f_number > 0.0f ? (uint32_t)(meta->f_number * 100.0f + 0.5f) : 180U;
  if (!put_ifd_rational(tiff_base, tiff_cap, sub_entries + 1 * 12,
                        EXIF_TAG_FNUMBER, f_num, 100U, &data_off)) {
    return 0;
  }

  /* SubIFD Entry 2: ISOSpeedRatings (SHORT) */
  uint16_t iso_u16 =
      meta->iso_value > 0
          ? (meta->iso_value > 65535 ? 65535U : (uint16_t)meta->iso_value)
          : 100U;
  put_ifd_short(sub_entries + 2 * 12, EXIF_TAG_ISO_SPEED_RATINGS, iso_u16);

  /* SubIFD Entry 3: ExifVersion (UNDEFINED "0230") */
  put_ifd_undefined4(sub_entries + 3 * 12, EXIF_TAG_EXIF_VERSION, "0230");

  /* SubIFD Entry 4: DateTimeOriginal */
  if (!put_ifd_ascii(tiff_base, tiff_cap, sub_entries + 4 * 12,
                     EXIF_TAG_DATETIME_ORIGINAL, dt_str, &data_off)) {
    return 0;
  }

  /* SubIFD Entry 5: DateTimeDigitized */
  if (!put_ifd_ascii(tiff_base, tiff_cap, sub_entries + 5 * 12,
                     EXIF_TAG_DATETIME_DIGITIZED, dt_str, &data_off)) {
    return 0;
  }

  /* SubIFD Entry 6: ExposureBiasValue (SRATIONAL, in 1/30 EV units) */
  int32_t ev_num = (int32_t)roundf(meta->ev_bias * 30.0f);
  int32_t ev_den = 30;
  if (!put_ifd_srational(tiff_base, tiff_cap, sub_entries + 6 * 12,
                         EXIF_TAG_EXPOSURE_BIAS, ev_num, ev_den, &data_off)) {
    return 0;
  }

  /* SubIFD Entry 7: MeteringMode (SHORT: 2=Center, 3=Spot, 5=Pattern) */
  put_ifd_short(sub_entries + 7 * 12, EXIF_TAG_METERING_MODE,
                meta->metering_mode > 0 ? meta->metering_mode
                                        : EXIF_METERING_PATTERN);

  /* SubIFD Entry 8: LightSource (SHORT) */
  put_ifd_short(sub_entries + 8 * 12, EXIF_TAG_LIGHT_SOURCE,
                meta->light_source);

  /* SubIFD Entry 9: FocalLength (RATIONAL) */
  uint32_t fl_num = meta->focal_length_mm > 0.0f
                        ? (uint32_t)(meta->focal_length_mm * 100.0f + 0.5f)
                        : 474U;
  if (!put_ifd_rational(tiff_base, tiff_cap, sub_entries + 9 * 12,
                        EXIF_TAG_FOCAL_LENGTH, fl_num, 100U, &data_off)) {
    return 0;
  }

  /* SubIFD Entry 10: ColorSpace (1 = sRGB) */
  put_ifd_short(sub_entries + 10 * 12, EXIF_TAG_COLOR_SPACE, 1);

  /* SubIFD Entry 11: PixelXDimension (LONG) */
  put_ifd_long(sub_entries + 11 * 12, EXIF_TAG_PIXEL_X_DIM,
               meta->width > 0 ? (uint32_t)meta->width : 0U);

  /* SubIFD Entry 12: PixelYDimension (LONG) */
  put_ifd_long(sub_entries + 12 * 12, EXIF_TAG_PIXEL_Y_DIM,
               meta->height > 0 ? (uint32_t)meta->height : 0U);

  /* SubIFD Entry 13: ExposureMode (0 = Auto, 1 = Manual) */
  put_ifd_short(sub_entries + 13 * 12, EXIF_TAG_EXPOSURE_MODE, meta->exp_mode);

  /* SubIFD Entry 14: WhiteBalance (0 = Auto, 1 = Manual) */
  put_ifd_short(sub_entries + 14 * 12, EXIF_TAG_WHITE_BALANCE, meta->wb_mode);

  /* 4. Optional IFD1 (Compressed JPEG Thumbnail, 6 entries sorted by tag) */
  if (thumb_jpeg && thumb_size >= 4 && thumb_jpeg[0] == 0xFF &&
      thumb_jpeg[1] == 0xD8) {
    if (data_off & 1U) {
      data_off++;
    }
    const uint16_t ifd1_count = 6;
    size_t ifd1_off = data_off;
    size_t ifd1_next_ptr_off = ifd1_off + 2 + (size_t)ifd1_count * 12;
    size_t ifd1_data_off = ifd1_next_ptr_off + 4;
    size_t needed_end = ifd1_data_off + 16 + thumb_size;

    if (needed_end <= tiff_cap && (2 + 6 + needed_end) <= 65535) {
      /* Link IFD0 -> IFD1 */
      write_le32(tiff_base + ifd0_next_ptr_off, (uint32_t)ifd1_off);

      write_le16(tiff_base + ifd1_off, ifd1_count);
      uint8_t *ifd1_entries = tiff_base + ifd1_off + 2;
      write_le32(tiff_base + ifd1_next_ptr_off, 0);

      /* IFD1 Entry 0: Compression (6 = JPEG) */
      put_ifd_short(ifd1_entries + 0 * 12, EXIF_TAG_COMPRESSION, 6);
      /* IFD1 Entry 1: XResolution (72/1) */
      put_ifd_rational(tiff_base, tiff_cap, ifd1_entries + 1 * 12,
                       EXIF_TAG_X_RESOLUTION, 72, 1, &ifd1_data_off);
      /* IFD1 Entry 2: YResolution (72/1) */
      put_ifd_rational(tiff_base, tiff_cap, ifd1_entries + 2 * 12,
                       EXIF_TAG_Y_RESOLUTION, 72, 1, &ifd1_data_off);
      /* IFD1 Entry 3: ResolutionUnit (2 = inches) */
      put_ifd_short(ifd1_entries + 3 * 12, EXIF_TAG_RESOLUTION_UNIT, 2);
      /* IFD1 Entry 4: JPEGInterchangeFormat (offset from tiff_base) */
      put_ifd_long(ifd1_entries + 4 * 12, EXIF_TAG_THUMB_OFFSET,
                   (uint32_t)ifd1_data_off);
      /* IFD1 Entry 5: JPEGInterchangeFormatLength */
      put_ifd_long(ifd1_entries + 5 * 12, EXIF_TAG_THUMB_LENGTH,
                   (uint32_t)thumb_size);

      memcpy(tiff_base + ifd1_data_off, thumb_jpeg, thumb_size);
      data_off = ifd1_data_off + thumb_size;
    }
  }

  /* 5. Finalize APP1 Marker Header */
  size_t tiff_len = data_off;
  size_t app1_payload_len =
      2 + 6 + tiff_len; /* length field + "Exif\0\0" + TIFF */
  if (app1_payload_len > 65535) {
    return 0;
  }

  out_buf[0] = 0xFF;
  out_buf[1] = 0xE1;
  out_buf[2] = (uint8_t)((app1_payload_len >> 8) & 0xFFU);
  out_buf[3] = (uint8_t)(app1_payload_len & 0xFFU);
  memcpy(out_buf + 4, "Exif\0\0", 6);

  return 2 + app1_payload_len;
}

size_t exif_build_app1_segment(const ExifMetadata *meta, uint8_t *out_buf,
                               size_t out_buf_capacity) {
  return exif_build_app1_segment_with_thumbnail(meta, NULL, 0, out_buf,
                                                out_buf_capacity);
}

bool exif_write_jpeg_with_app1_and_thumbnail(
    const char *filepath, const uint8_t *jpeg_data, size_t jpeg_size,
    const ExifMetadata *meta, const uint8_t *thumb_jpeg, size_t thumb_size) {
  if (!filepath || !jpeg_data || jpeg_size < 4 || jpeg_data[0] != 0xFF ||
      jpeg_data[1] != 0xD8) {
    return false;
  }

  uint8_t *app1_buf = (uint8_t *)malloc(EXIF_MAX_APP1_BYTES);
  if (!app1_buf) {
    return false;
  }

  size_t app1_len = 0;
  if (meta) {
    app1_len = exif_build_app1_segment_with_thumbnail(
        meta, thumb_jpeg, thumb_size, app1_buf, EXIF_MAX_APP1_BYTES);
  }

  char tmp_path[540];
  int written = snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", filepath);
  if (written < 0 || (size_t)written >= sizeof(tmp_path)) {
    free(app1_buf);
    return false;
  }

  FILE *fp = fopen(tmp_path, "wb");
  if (!fp) {
    free(app1_buf);
    return false;
  }

  bool ok = true;
  /* 1. Write SOI marker (0xFF 0xD8) */
  if (fwrite(jpeg_data, 1, 2, fp) != 2) {
    ok = false;
  }

  /* 2. Write Exif APP1 segment immediately after SOI */
  if (ok && app1_len > 0) {
    if (fwrite(app1_buf, 1, app1_len, fp) != app1_len) {
      ok = false;
    }
  }
  free(app1_buf);
  app1_buf = NULL;

  /* 3. Write remainder of JPEG stream after SOI, skipping any pre-existing
   * Exif APP1 ("Exif\0\0") segments to prevent duplicate APP1 headers. */
  size_t pos = 2;
  while (ok && pos + 4 <= jpeg_size && jpeg_data[pos] == 0xFF) {
    size_t marker_start = pos;
    while (pos < jpeg_size && jpeg_data[pos] == 0xFF) {
      pos++;
    }
    if (pos >= jpeg_size) {
      pos = marker_start;
      break;
    }

    uint8_t marker = jpeg_data[pos++];
    /* Stop header scan at SOS (0xDA), EOI (0xD9), or standalone markers */
    if (marker == 0xDA || marker == 0xD9 || marker == 0x00 || marker == 0x01 ||
        (marker >= 0xD0 && marker <= 0xD8)) {
      pos = marker_start;
      break;
    }

    if (pos + 2 > jpeg_size) {
      pos = marker_start;
      break;
    }
    uint16_t seg_len =
        ((uint16_t)jpeg_data[pos] << 8) | (uint16_t)jpeg_data[pos + 1];
    if (seg_len < 2 || pos + seg_len > jpeg_size) {
      pos = marker_start;
      break;
    }

    size_t seg_end = pos + seg_len;
    bool is_exif_app1 = (app1_len > 0 && marker == 0xE1 && seg_len >= 8 &&
                         memcmp(jpeg_data + pos + 2, "Exif\0\0", 6) == 0);

    if (!is_exif_app1) {
      size_t chunk_len = seg_end - marker_start;
      if (fwrite(jpeg_data + marker_start, 1, chunk_len, fp) != chunk_len) {
        ok = false;
        break;
      }
    }
    pos = seg_end;
  }

  if (ok && pos < jpeg_size) {
    size_t rem = jpeg_size - pos;
    if (fwrite(jpeg_data + pos, 1, rem, fp) != rem) {
      ok = false;
    }
  }

  if (fflush(fp) != 0) {
    ok = false;
  }
  fclose(fp);

  if (!ok) {
    unlink(tmp_path);
    return false;
  }

  if (rename(tmp_path, filepath) != 0) {
    unlink(tmp_path);
    return false;
  }

  return true;
}

bool exif_write_jpeg_with_app1(const char *filepath, const uint8_t *jpeg_data,
                               size_t jpeg_size, const ExifMetadata *meta) {
  return exif_write_jpeg_with_app1_and_thumbnail(filepath, jpeg_data, jpeg_size,
                                                 meta, NULL, 0);
}

bool exif_inject_into_jpeg_file(const char *filepath,
                                const ExifMetadata *meta) {
  if (!filepath || !meta) {
    return false;
  }

  FILE *in_fp = fopen(filepath, "rb");
  if (!in_fp) {
    return false;
  }

  if (fseek(in_fp, 0, SEEK_END) != 0) {
    fclose(in_fp);
    return false;
  }
  long file_len = ftell(in_fp);
  if (file_len < 4) {
    fclose(in_fp);
    return false;
  }
  if (fseek(in_fp, 0, SEEK_SET) != 0) {
    fclose(in_fp);
    return false;
  }

  uint8_t *jpeg_buf = (uint8_t *)malloc((size_t)file_len);
  if (!jpeg_buf) {
    fclose(in_fp);
    return false;
  }

  size_t nread = fread(jpeg_buf, 1, (size_t)file_len, in_fp);
  fclose(in_fp);

  if (nread != (size_t)file_len) {
    free(jpeg_buf);
    return false;
  }

  bool ok = exif_write_jpeg_with_app1(filepath, jpeg_buf, nread, meta);
  free(jpeg_buf);
  return ok;
}
