# Preliminary machine specification

This document is the common contract for the emulator, Logisim circuit and
future physical computer. Addresses and devices remain provisional until they
are implemented and tested.

## CPU

- RISC-V RV32I, little-endian.
- Machine mode, no MMU.
- Optional RV32M support for comparison with software multiplication/division.

## Memory

- Boot ROM: 64 KiB starting at `0x00000000`.
- RAM: 128 MiB starting at `0x80000000`.
- Devices are controlled through memory-mapped I/O (MMIO).

## Planned devices

- Debug UART.
- Timer.
- 640 x 480, 8-bit indexed framebuffer and 256-color palette.
- Keyboard and mouse controller.
- Block storage backed by an SD card on hardware.
- Rectangle-copy/fill blitter with transparent-color support.

The emulator must expose instruction, cycle and memory-access counters and be
able to model unlimited, 5, 10, 25 and 50 MHz operation.

