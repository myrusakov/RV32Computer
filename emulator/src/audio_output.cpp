#include "riscv32/audio_output.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <mmsystem.h>

#include "riscv32/machine.h"

#include <array>
#include <limits>
#include <vector>
#endif

namespace riscv32
{
struct AudioOutput::Impl
{
#if defined(_WIN32)
    struct Voice
    {
        HWAVEOUT output = nullptr;
        WAVEHDR header{};
        std::vector<uint8_t> samples;

        ~Voice()
        {
            stop();
        }

        void stop()
        {
            if (output != nullptr)
            {
                waveOutReset(output);
                if ((header.dwFlags & WHDR_PREPARED) != 0)
                {
                    waveOutUnprepareHeader(output, &header, sizeof(header));
                }
                waveOutClose(output);
                output = nullptr;
                header = {};
            }
        }
    };

    std::array<Voice, AUDIO_VOICE_COUNT> voices;
#endif
};

AudioOutput::AudioOutput() : _impl(std::make_unique<Impl>())
{}

AudioOutput::~AudioOutput() = default;

void AudioOutput::play(const uint32_t channel, const uint8_t* samples, const uint32_t length,
                       const uint32_t rate, const uint32_t volume, const bool loop)
{
#if defined(_WIN32)
    if (channel >= _impl->voices.size())
    {
        return;
    }
    Impl::Voice& voice = _impl->voices[channel];
    voice.stop();
    if (samples == nullptr)
    {
        return;
    }

    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = 1;
    format.nSamplesPerSec = rate;
    format.nAvgBytesPerSec = rate;
    format.nBlockAlign = 1;
    format.wBitsPerSample = 8;
    if (waveOutOpen(&voice.output, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
    {
        voice.output = nullptr;
        return;
    }
    voice.samples.resize(length);
    for (uint32_t i = 0; i < length; ++i)
    {
        voice.samples[i] = static_cast<uint8_t>(128 + (static_cast<int>(samples[i]) - 128) * static_cast<int>(volume) / 100);
    }
    voice.header.lpData = reinterpret_cast<char*>(voice.samples.data());
    voice.header.dwBufferLength = length;
    if (loop)
    {
        voice.header.dwFlags = WHDR_BEGINLOOP | WHDR_ENDLOOP;
        voice.header.dwLoops = std::numeric_limits<DWORD>::max();
    }
    if (waveOutPrepareHeader(voice.output, &voice.header, sizeof(voice.header)) != MMSYSERR_NOERROR ||
        waveOutWrite(voice.output, &voice.header, sizeof(voice.header)) != MMSYSERR_NOERROR)
    {
        voice.stop();
    }
#else
    (void)channel;
    (void)samples;
    (void)length;
    (void)rate;
    (void)volume;
    (void)loop;
#endif
}
} // namespace riscv32
