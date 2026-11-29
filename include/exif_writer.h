#ifndef EXIF_WRITER_H
#define EXIF_WRITER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "camera_stream.h"

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Maximum size in bytes of the generated JPEG APP1 (Exif 2.3) segment,
 * including an embedded IFD1 JPEG thumbnail (up to the 64 KB APP1 limit).
 */
#define EXIF_MAX_APP1_BYTES 65536

/*
 * Target dimensions and JPEG quality for the embedded Exif IFD1 thumbnail.
 */
#define EXIF_THUMB_MAX_W 320
#define EXIF_THUMB_MAX_H 200
#define EXIF_THUMB_JPEG_QUALITY 75

/*
 * TIFF data type identifiers used in Exif 2.3 IFDs.
 */
#define EXIF_TIFF_TYPE_ASCII 2U
#define EXIF_TIFF_TYPE_SHORT 3U
#define EXIF_TIFF_TYPE_LONG 4U
#define EXIF_TIFF_TYPE_RATIONAL 5U
#define EXIF_TIFF_TYPE_UNDEFINED 7U
#define EXIF_TIFF_TYPE_SRATIONAL 10U

/*
 * Exif 2.3 / TIFF tag identifiers.
 */
#define EXIF_TAG_COMPRESSION 0x0103U
#define EXIF_TAG_MAKE 0x010FU
#define EXIF_TAG_MODEL 0x0110U
#define EXIF_TAG_ORIENTATION 0x0112U
#define EXIF_TAG_X_RESOLUTION 0x011AU
#define EXIF_TAG_Y_RESOLUTION 0x011BU
#define EXIF_TAG_RESOLUTION_UNIT 0x0128U
#define EXIF_TAG_SOFTWARE 0x0131U
#define EXIF_TAG_DATETIME 0x0132U
#define EXIF_TAG_THUMB_OFFSET 0x0201U
#define EXIF_TAG_THUMB_LENGTH 0x0202U
#define EXIF_TAG_EXPOSURE_TIME 0x829AU
#define EXIF_TAG_FNUMBER 0x829DU
#define EXIF_TAG_EXIF_IFD_POINTER 0x8769U
#define EXIF_TAG_ISO_SPEED_RATINGS 0x8827U
#define EXIF_TAG_EXIF_VERSION 0x9000U
#define EXIF_TAG_DATETIME_ORIGINAL 0x9003U
#define EXIF_TAG_DATETIME_DIGITIZED 0x9004U
#define EXIF_TAG_EXPOSURE_BIAS 0x9204U
#define EXIF_TAG_METERING_MODE 0x9207U
#define EXIF_TAG_LIGHT_SOURCE 0x9208U
#define EXIF_TAG_FOCAL_LENGTH 0x920AU
#define EXIF_TAG_COLOR_SPACE 0xA001U
#define EXIF_TAG_PIXEL_X_DIM 0xA002U
#define EXIF_TAG_PIXEL_Y_DIM 0xA003U
#define EXIF_TAG_EXPOSURE_MODE 0xA402U
#define EXIF_TAG_WHITE_BALANCE 0xA403U

/*
 * Exif 2.3 enumerated field values.
 */
#define EXIF_METERING_UNKNOWN 0U
#define EXIF_METERING_CENTER_WEIGHTED 2U
#define EXIF_METERING_SPOT 3U
#define EXIF_METERING_PATTERN 5U

#define EXIF_LIGHT_SOURCE_UNKNOWN 0U
#define EXIF_LIGHT_SOURCE_DAYLIGHT 1U
#define EXIF_LIGHT_SOURCE_FLUORESCENT 2U
#define EXIF_LIGHT_SOURCE_TUNGSTEN 3U
#define EXIF_LIGHT_SOURCE_CLOUDY 10U
#define EXIF_LIGHT_SOURCE_SHADE 11U
#define EXIF_LIGHT_SOURCE_OTHER 255U

#define EXIF_WB_AUTO 0U
#define EXIF_WB_MANUAL 1U

#define EXIF_EXP_MODE_AUTO 0U
#define EXIF_EXP_MODE_MANUAL 1U

/*
 * Exif 2.3 metadata fields to embed into a captured JPEG file.
 */
typedef struct ExifMetadata {
  char make[64];          /* Camera manufacturer, e.g. "Raspberry Pi" */
  char model[64];         /* Camera sensor/model name, e.g. "RP_imx708" */
  char software[64];      /* Application name, e.g. "RubusCam" */
  char datetime_str[20];  /* Capture timestamp "YYYY:MM:DD HH:MM:SS" */
  int width;              /* Image width in pixels */
  int height;             /* Image height in pixels */
  int32_t exposure_us;    /* Exposure time in microseconds */
  int iso_value;          /* ISO sensitivity (e.g. 100 .. 3200) */
  float ev_bias;          /* Exposure compensation in EV (-3.0 .. +3.0) */
  float f_number;         /* Lens aperture F-number (e.g. 1.8) */
  float focal_length_mm;  /* Lens focal length in mm (e.g. 4.74) */
  uint16_t metering_mode; /* Exif MeteringMode (0x9207): 2=Center, 3=Spot,
                             5=Pattern */
  uint16_t
      light_source; /* Exif LightSource (0x9208): 0=Unknown, 1=Daylight, etc. */
  uint16_t wb_mode; /* White balance mode: 0 = Auto, 1 = Manual */
  uint16_t exp_mode; /* Exposure mode: 0 = Auto, 1 = Manual */
} ExifMetadata;

/*
 * Apply live CameraExposureStatus values (exposure time, ISO, EV, metering,
 * white balance, and light source) onto an ExifMetadata struct.
 */
void exif_apply_exposure_status(ExifMetadata *meta,
                                const CameraExposureStatus *exp_status);

/*
 * Return a short human-readable label for an Exif MeteringMode value.
 */
const char *exif_metering_mode_label(uint16_t metering_mode);

/*
 * Return a short human-readable label for Exif WhiteBalance / LightSource.
 */
const char *exif_wb_label(uint16_t wb_mode, uint16_t light_source);

/*
 * Populate ExifMetadata with current timestamp, camera sensor optical defaults,
 * and live exposure parameters from CameraExposureStatus.
 */
void exif_metadata_init(ExifMetadata *meta, const char *camera_model, int width,
                        int height, const CameraExposureStatus *exp_status);

/*
 * Build a complete JPEG APP1 (0xFFE1) Exif 2.3 segment in out_buf.
 * Returns the number of bytes written to out_buf, or 0 on error.
 */
size_t exif_build_app1_segment(const ExifMetadata *meta, uint8_t *out_buf,
                               size_t out_buf_capacity);

/*
 * Build a complete JPEG APP1 (0xFFE1) Exif 2.3 segment in out_buf, optionally
 * embedding a compressed JPEG thumbnail in IFD1 when thumb_jpeg is non-NULL
 * and fits within the APP1 segment.
 * Returns the number of bytes written to out_buf, or 0 on error.
 */
size_t exif_build_app1_segment_with_thumbnail(const ExifMetadata *meta,
                                              const uint8_t *thumb_jpeg,
                                              size_t thumb_size,
                                              uint8_t *out_buf,
                                              size_t out_buf_capacity);

/*
 * Write a JPEG buffer (already encoded in memory starting with 0xFFD8) to
 * filepath while injecting the Exif APP1 segment immediately after the SOI
 * marker (replacing any pre-existing Exif APP1 segments). Writes via a
 * temporary file and renames atomically.
 * Returns true on success, false on failure.
 */
bool exif_write_jpeg_with_app1(const char *filepath, const uint8_t *jpeg_data,
                               size_t jpeg_size, const ExifMetadata *meta);

/*
 * Same as exif_write_jpeg_with_app1, but also embeds an optional compressed
 * JPEG thumbnail into IFD1 of the Exif APP1 segment.
 */
bool exif_write_jpeg_with_app1_and_thumbnail(
    const char *filepath, const uint8_t *jpeg_data, size_t jpeg_size,
    const ExifMetadata *meta, const uint8_t *thumb_jpeg, size_t thumb_size);

/*
 * Inject (or replace) an Exif APP1 segment into an existing JPEG file on disk
 * atomically.
 * Returns true on success, false on failure.
 */
bool exif_inject_into_jpeg_file(const char *filepath, const ExifMetadata *meta);

#ifdef __cplusplus
}
#endif

#endif /* EXIF_WRITER_H */
