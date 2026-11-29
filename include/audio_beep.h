#ifndef AUDIO_BEEP_H
#define AUDIO_BEEP_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * SDL2 audio device wrapper for synthesized self-timer and shutter beep tones.
 */
typedef struct AudioBeep {
  uint32_t audio_dev;
} AudioBeep;

/*
 * Initialize SDL2 audio subsystem and open the default mono playback device.
 * Silently falls back to no-op mode if no audio output device is available.
 */
void audio_beep_init(AudioBeep *ab);

/*
 * Close the opened SDL2 audio device if any.
 */
void audio_beep_destroy(AudioBeep *ab);

/*
 * Clear any queued audio samples on the beep device.
 */
void audio_beep_clear(AudioBeep *ab);

/*
 * Synthesize and queue a short sine-wave beep tone with 5ms fade in/out.
 */
void audio_beep_play(AudioBeep *ab, float freq_hz, int duration_ms,
                     float volume);

#ifdef __cplusplus
}
#endif

#endif /* AUDIO_BEEP_H */
