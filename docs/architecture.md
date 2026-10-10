# Preliminary machine specification

This document is the common contract for the emulator, Logisim circuit and
future physical computer. Addresses and future devices remain provisional until
they are implemented and tested. The UART and virtual timer below are the
current emulator contract.

## CPU

- RISC-V RV32I, little-endian.
- Machine mode, no MMU.
- Optional RV32M support for comparison with software multiplication/division.

## Memory

- Boot ROM: 64 KiB starting at `0x00000000`.
- RAM: 128 MiB starting at `0x80000000`.
- Devices are controlled through memory-mapped I/O (MMIO).

## Current MMIO contract

- Debug UART transmit data at `0x10000000` and ready status at `0x10000004`.
- Read-only timer at `0x10001000`: 64-bit completed-cycle count at offsets
  `0x00`/`0x04`, 64-bit virtual microseconds at `0x08`/`0x0c`, and 64-bit
  configured frequency in hertz at `0x10`/`0x14`. Each half is read with a
  32-bit load.

## Planned devices

- 640 x 480, 8-bit indexed framebuffer and 256-color palette.
- Keyboard and mouse controller.
- Block storage backed by an SD card on hardware.
- Rectangle-copy/fill blitter with transparent-color support.

The emulator exposes instruction, cycle and memory-access counters and can model
unlimited or any positive integer MHz frequency. Real-time pacing is optional:
turbo mode runs at host speed while preserving virtual time at the selected
frequency.

