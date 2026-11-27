#pragma once

#include <cstdint>
#include <memory>

namespace riscv32
{
class AudioOutput
{
  public:
    AudioOutput();
    ~AudioOutput();

    void play(uint32_t channel, const uint8_t* samples, uint32_t length, uint32_t rate, uint32_t volume, bool loop);

  private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};
} // namespace riscv32
