# RV32 emulator prototype

This standalone CMake project is the first executable model of the proposed
fheroes2 target computer. It deliberately has no dependency on the main game or
SDL.

Implemented in v0.1:

- RV32I integer instructions, little-endian memory and 32 integer registers;
- optional RV32M instructions (`--enable-m`);
- 64 KiB read-only ROM at `0x00000000`;
- 128 MiB RAM at `0x80000000` by default;
- ELF32 little-endian RISC-V executable loader;
- transmit-only UART data register at `0x10000000` and ready status at
  `0x10000004` (bit 0 is always one);
- read-only virtual timer and clock information starting at `0x10001000`;
- unlimited or any positive integer MHz pacing mode;
- instruction, cycle, memory, branch and MMIO counters;
- per-instruction RV32I/RV32M profiling with console and JSON reports.

The current timing model charges one virtual cycle per instruction. The counters
and clock limiter are already separated from wall time so instruction- and
device-specific costs can be introduced when the hardware timing is known.

## Host build and tests

```powershell
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

## Guest example

The optional `riscv32-hello` target is added when CMake finds either
`riscv64-unknown-elf-gcc`/`riscv32-unknown-elf-gcc`, or Clang together with LLD:

```powershell
cmake --build build --target riscv32-hello
build/riscv32-emulator.exe build/guest/hello.elf --mhz 10 --stats
```

The compiler must support the `riscv32-unknown-elf` target and
`-march=rv32i -mabi=ilp32`. No C library is needed. The guest writes directly
to the UART MMIO register and ends with `EBREAK`.

## Command line

```text
riscv32-emulator <program.elf>
  [--mhz N|unlimited]
  [--ram-mib N]
  [--max-instructions N]
  [--enable-m]
  [--stats]
  [--stats-json FILE]
  [--turbo]
```

`N` is any positive integer frequency in MHz, for example `1`, `10` or `50`.
Normally, the emulator waits so virtual time follows wall time. `--turbo`
removes that waiting while preserving the selected virtual frequency: guest
timer values and `virtual_seconds` remain the same, but the host completes the
run as fast as it can.

`--stats` prints totals and the nonzero instruction mix. `--stats-json FILE`
writes the complete profile, including zero-count instructions, configuration,
virtual time, wall time, memory traffic and taken branches. The JSON option can
be used with or without console statistics:

```powershell
build/riscv32-emulator.exe build/guest/hello.elf --mhz unlimited --stats --stats-json hello-stats.json
```

## Virtual timer

The timer exposes six read-only 32-bit MMIO registers:

| Address | Value |
| --- | --- |
| `0x10001000` | completed virtual cycles, low 32 bits |
| `0x10001004` | completed virtual cycles, high 32 bits |
| `0x10001008` | virtual microseconds, low 32 bits |
| `0x1000100c` | virtual microseconds, high 32 bits |
| `0x10001010` | configured frequency in Hz, low 32 bits |
| `0x10001014` | configured frequency in Hz, high 32 bits |

The cycle count is the source for virtual time, so turbo mode cannot make guest
time advance faster. To obtain a coherent 64-bit value while it is changing,
read high, then low, then high again and retry if the two high values differ.
With `--mhz unlimited`, frequency and virtual microseconds are zero; the cycle
counter still works.

`ECALL` and `EBREAK` currently stop the virtual machine successfully. Invalid
instructions, accesses outside the memory map, writes to ROM and misaligned
16/32-bit accesses stop it with a fault.
