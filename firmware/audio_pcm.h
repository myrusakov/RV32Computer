#ifndef RV32_AUDIO_PCM_H
#define RV32_AUDIO_PCM_H

#include <stdint.h>

// The caller must retain the buffer until playback stops or another buffer is submitted.
enum
{
    RV32_AUDIO_EFFECT = 0,
    RV32_AUDIO_MUSIC = 1,
    RV32_AUDIO_MAX_BYTES = 8 * 1024 * 1024
};

static inline volatile uint32_t* rv32_audio_registers(void)
{
    return (volatile uint32_t*)(uintptr_t)0x10007000u;
}

static inline int rv32_audio_present(void)
{
    return (rv32_audio_registers()[6] & 1u) != 0u;
}

static inline int rv32_audio_playing(unsigned voice)
{
    volatile uint32_t* audio = rv32_audio_registers();
    audio[3] = voice;
    return (audio[6] & 2u) != 0u;
}

static inline void rv32_audio_stop(unsigned voice)
{
    volatile uint32_t* audio = rv32_audio_registers();
    audio[3] = voice;
    audio[5] = 1u;
}

static inline void rv32_audio_play(unsigned voice, const uint8_t* samples, uint32_t length, uint32_t rate,
                                   unsigned volume, int loop)
{
    volatile uint32_t* audio = rv32_audio_registers();
    audio[0] = (uint32_t)(uintptr_t)samples;
    audio[1] = length;
    audio[2] = rate;
    audio[3] = voice;
    audio[4] = volume;
    audio[5] = loop ? 3u : 2u;
}

#endif
