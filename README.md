# FH2 RV32 Computer

This directory groups the three parts of the project for a custom RV32
computer capable of running a bare-metal port of fheroes2.

## Layout

- `fheroes2/` - the game engine and the future bare-metal platform layer.
- `emulator/` - the host-side RV32 emulator and guest test firmware.
- `hardware/logisim/` - Logisim circuit files for the processor and computer.
- `firmware/` - boot code, board support code and other bare-metal software.
- `docs/` - the shared hardware/software specification.

The emulator and Logisim circuit are independent implementations of the same
machine specification. Neither one is embedded into the other.

## Git layout

This directory is the main repository for the computer. The emulator,
firmware, hardware circuits and documentation are tracked directly here.
`fheroes2/` is a Git submodule linked to the separate fheroes2 repository.

Changes inside `fheroes2/` must first be committed in that repository. Then
commit the updated `fheroes2` pointer in this repository. Original Heroes II
game resources and generated build files are intentionally not tracked.

## Rider

Open `fheroes2/fheroes2.sln` for the game and open `emulator/CMakeLists.txt`
as a separate Rider project for the emulator. Keeping two Rider windows avoids
mixing the Visual Studio and CMake build configurations.

