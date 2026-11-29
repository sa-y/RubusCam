#include "audio_beep.h"

#include <math.h>
#include <stdlib.h>

#include <SDL2/SDL.h>

void audio_beep_init(AudioBeep *ab) {
  if (!ab) {
    return;
  }
  ab->audio_dev = 0;

  /* Initialize SDL2 Audio for synthesized self-timer & shutter beep tones
   * (graceful silent fallback if no audio output device is available) */
  if ((SDL_WasInit(SDL_INIT_AUDIO) & SDL_INIT_AUDIO) == 0) {
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) < 0) {
      return;
    }
  }
  SDL_AudioSpec want;
  SDL_AudioSpec have;
  SDL_zero(want);
  SDL_zero(have);
  want.freq = 44100;
  want.format = AUDIO_S16SYS;
  want.channels = 1;
  want.samples = 1024;
  want.callback = NULL;
  SDL_AudioDeviceID dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
  if (dev > 0) {
    SDL_PauseAudioDevice(dev, 0);
    ab->audio_dev = (uint32_t)dev;
  }
}

void audio_beep_destroy(AudioBeep *ab) {
  if (!ab) {
    return;
  }
  if (ab->audio_dev != 0) {
    SDL_CloseAudioDevice((SDL_AudioDeviceID)ab->audio_dev);
    ab->audio_dev = 0;
  }
}

void audio_beep_clear(AudioBeep *ab) {
  if (!ab || ab->audio_dev == 0) {
    return;
  }
  SDL_ClearQueuedAudio((SDL_AudioDeviceID)ab->audio_dev);
}

void audio_beep_play(AudioBeep *ab, float freq_hz, int duration_ms,
                     float volume) {
  if (!ab || ab->audio_dev == 0 || duration_ms <= 0 || freq_hz <= 20.0f) {
    return;
  }
  if (duration_ms > 500) {
    duration_ms = 500;
  }
  const int sample_rate = 44100;
  int total_samples = (sample_rate * duration_ms) / 1000;
  if (total_samples <= 0) {
    return;
  }
  int16_t *buf = (int16_t *)malloc((size_t)total_samples * sizeof(int16_t));
  if (!buf) {
    return;
  }
  int fade_samples = (sample_rate * 5) / 1000; /* 5ms fade in/out */
  if (fade_samples * 2 > total_samples) {
    fade_samples = total_samples / 2;
  }
  const float two_pi = 6.283185307f;
  float amp = volume * 28000.0f;
  for (int i = 0; i < total_samples; ++i) {
    float env = 1.0f;
    if (fade_samples > 0) {
      if (i < fade_samples) {
        env = (float)i / (float)fade_samples;
      } else if (i >= total_samples - fade_samples) {
        env = (float)(total_samples - 1 - i) / (float)fade_samples;
      }
    }
    float s = sinf(two_pi * freq_hz * ((float)i / (float)sample_rate));
    buf[i] = (int16_t)(s * amp * env);
  }
  SDL_QueueAudio((SDL_AudioDeviceID)ab->audio_dev, buf,
                 (Uint32)((size_t)total_samples * sizeof(int16_t)));
  free(buf);
}
