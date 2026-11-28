# Preliminary machine specification

This document is the common contract for the emulator, Logisim circuit and
future physical computer. Addresses and future devices remain provisional until
they are implemented and tested. The UART and virtual timer below are the
current emulator contract.

## CPU

- RISC-V RV32I, little-endian.
- Machine mode, no MMU.
- Minimal machine-mode timer and external interrupt support with direct
  `mtvec`, the required machine CSRs, CSR read/modify/write instructions,
  `MRET` and `WFI`. Storage completion currently drives `MEIP` directly; a PLIC
  is deferred until more external interrupt sources exist.
- Bare-metal guest runtime implements compiler arithmetic helpers in RV32I
  software; optimized guest builds therefore remain valid for the base ISA.
- Bare-metal C++ startup invokes global constructors. A first-fit coalescing
  heap supplies C allocation functions and scalar/array `new` and `delete`,
  with the upper 1 MiB of RAM reserved for the stack and a 4 KiB diagnostic
  guard below it. The emulator tracks stack high-water usage and faults on
  guard crossing; this is a development aid rather than required hardware. A
  target C++ standard library is intentionally not reimplemented and remains a
  toolchain dependency for fheroes2. The emulator build can use an external
  RV32I/ILP32 Newlib and libstdc++ toolchain; the first integration benchmark
  compiles the real fheroes2 `image.cpp`, including `std::vector` and the
  original CPU `Blit` path. The emulator can attribute retired instructions to
  sized ELF function symbols, which identifies rendering hot spots without
  changing guest code. A comparison build offloads only the final
  RAM-to-framebuffer copy to the existing MMIO blitter while keeping the real
  fheroes2 `Blit` implementation on the CPU.
  A third comparison additionally uses the same blitter's fill command to
  clear the RAM-backed screen image, without extending the MMIO contract.
  A fourth comparison offloads transform-layer sprite drawing for the common
  fheroes2 transform values 0 (copy) and 1 (skip). Palette transformations
  2 through 15 remain explicit faults until their hardware cost is measured.
- The shared firmware reads and writes FAT32 over the block-storage MMIO
  contract. It supports partitioned and unpartitioned volumes, directory
  traversal and growth, long names on reads and 8.3 names for newly created files.
- Optional RV32M support for comparison with software multiplication/division.

## Memory

- Boot ROM: 64 KiB starting at `0x00000000`.
- RAM: 128 MiB starting at `0x80000000`.
- Application ELFs may execute directly from RAM. The 64 KiB ROM layout remains
  available for small standalone guests and future boot code; the fheroes2
  image benchmark uses a RAM linker layout because real game code is larger
  than the boot ROM.
- Devices are controlled through memory-mapped I/O (MMIO).

## Current MMIO contract

### PCM audio

The emulator exposes two mono unsigned 8-bit PCM voices at `0x10007000`. The
voices carry effects and music independently. The guest retains each buffer in
RAM until playback stops or it submits a replacement.

| Offset | Register | Value |
| --- | --- | --- |
| `0x00` | Source | Address of samples in guest RAM |
| `0x04` | Length | Number of bytes, up to 8 MiB |
| `0x08` | Sample rate | 8,000 to 48,000 Hz |
| `0x0c` | Voice | 0 for effects, 1 for music |
| `0x10` | Volume | 0 to 100 |
| `0x14` | Control | 1 stop, 2 play once, 3 loop |
| `0x18` | Status | Bit 0 device present, bit 1 selected voice playing |

Registers use aligned 32-bit accesses. The emulator supplies the Windows sink
and advances the playback status in virtual time. The physical audio device
can use the same guest interface.

- Debug UART transmit data at `0x10000000` and ready status at `0x10000004`.
- Timer at `0x10001000`: 64-bit completed-cycle count at offsets
  `0x00`/`0x04`, 64-bit virtual microseconds at `0x08`/`0x0c`, and 64-bit
  configured frequency in hertz at `0x10`/`0x14`. A writable 64-bit comparison
  value at `0x18`/`0x1c` raises the machine timer interrupt when the cycle count
  reaches it. Each half uses a 32-bit access.
- Read-only display description at `0x10002000`: width, height, stride, format,
  framebuffer base and palette base at consecutive 32-bit offsets, followed by
  a write-only frame-present notification at offset `0x18`.
- 256 writable `0x00RRGGBB` palette entries starting at `0x10003000`.
- `640 x 480`, 8-bit indexed framebuffer at `0x20000000`, with a 640-byte
  stride and a total size of 307,200 bytes.
- Input controller at `0x10004000`, containing a 64-entry USB HID keyboard
  event FIFO plus polled mouse coordinates, buttons, wheel and change sequence.
- Asynchronous rectangle blitter at `0x10005000`, supporting fill, copy,
  transparent copy and fheroes2 transform copy. Sources may reside in ROM, RAM
  or the framebuffer; destinations may reside in RAM or the framebuffer. The
  initial timing model transfers one fill byte per cycle, uses separate
  read/write cycles for copies, and charges transform copy one transform read
  plus a source read and destination write for each nontransparent pixel while
  the CPU continues to run.
- Read-only block storage controller at `0x10006000`. A host raw image models
  the future SD card. Command 1 is an experimental DMA path that transfers one
  byte per virtual cycle directly into RAM. Command 2 is the minimal hardware
  baseline: a one-byte PIO latch with a data-ready handshake, from which the CPU
  reads each byte and stores it in RAM. The PIO path needs no sector buffer and
  makes the controller no RAM-bus master. Optional completion-enable and
  write-one-to-clear pending registers at offsets `0x28` and `0x2c` raise a
  machine external interrupt. DMA can be awaited with `WFI`; PIO must be
  serviced by the CPU while data is arriving.

The emulator exposes instruction, cycle and memory-access counters and can model
unlimited or any positive integer MHz frequency. Real-time pacing is optional:
turbo mode runs at host speed while preserving virtual time at the selected
frequency.

