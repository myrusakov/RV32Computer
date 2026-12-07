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
- virtual timer, clock information and writable comparison value starting at
  `0x10001000`;
- machine-mode timer and storage-completion interrupts, CSR instructions,
  `MRET` and `WFI`;
- 640 x 480, 8-bit indexed framebuffer with a 256-color palette;
- keyboard and mouse event queues;
- asynchronous rectangle fill, copy, transparent-copy and fheroes2 transform-copy blitter;
- block storage backed by a host disk image, with DMA reads/writes and a
  comparable byte-wide PIO read mode;
- a small guest-side FAT32 driver with 8.3 writes, 8.3 and VFAT long-name
  reads, subdirectories, directory enumeration, cluster allocation and
  seekable Newlib file access;
- unlimited or any positive integer MHz pacing mode;
- instruction, cycle, memory, branch and MMIO counters;
- per-instruction RV32I/RV32M and per-frame profiling with console and JSON
  reports.

The current timing model charges one virtual cycle per instruction. The counters
and clock limiter are already separated from wall time so instruction- and
device-specific costs can be introduced when the hardware timing is known.

## Host build and tests

```powershell
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

## Rider

Open the `emulator` directory as a CMake project. The checked-in
`CMakePresets.json` provides `Debug` and `Release` profiles with separate build
directories. Select the profile in the first toolbar menu, then select one of
the shared run configurations in the next menu:

- `Hello RV32I`;
- `C++ runtime`;
- `fheroes2 image benchmark`;
- `fheroes2 image benchmark blitter`;
- `fheroes2 image benchmark blitter fill and copy`;
- `fheroes2 image benchmark transform blitter`;
- `Framebuffer RV32I`;
- `Blitter CPU baseline`;
- `Blitter accelerated`;
- `Timer interrupts`;
- `Block storage`;
- `Block storage interrupts`;
- `FAT32 demo`;
- `FAT32 PIO`;
- `fheroes2 AGG FAT32`;
- `fheroes2 resource initialization`;
- `fheroes2 real menu assets`;
- `fheroes2 RV32`;
- `fheroes2 main menu`;
- `Input RV32I`;
- `Framebuffer RV32IM`.

The hammer builds the selected profile. The green Run button also builds the
host emulator and the guest ELF required by the selected configuration before
launching it. Paths use Rider's current-CMake-build-directory macro, so the
same run configuration follows the selected `Debug` or `Release` profile.
The profile applies to both products: `Debug` builds the guest with `-O0`, while
`Release` builds it with `-O2`. Host optimization changes wall-clock emulator
speed; guest optimization changes the emulated instruction count.

Lowercase entries such as `riscv32-hello` and `riscv32-framebuffer-demo` are
CMake build targets, not runnable applications. Rider lists them automatically;
use the title-cased shared configurations above to run a guest.

The bug button debugs the host-side emulator. Guest RISC-V instructions are
currently interpreted, so ordinary Rider breakpoints cannot yet stop inside
the guest C or assembly sources.

### Integrated fheroes2 RV32 build

`fheroes2 RV32` is the port executable rather than another UI demonstration.
Its source manifest and RV32 entry point live in the `fheroes2` submodule on
the `rv32-port` branch. The emulator project supplies only bare-metal startup,
the C++ runtime and hardware-facing storage implementation.

Selecting `fheroes2 RV32` and pressing Run first builds
`guest/fheroes2.elf`, rebuilding only changed fheroes2 sources, and then starts
the host emulator with `guest/fheroes2-data.img` as its SD-card image. Sources
are compiled as separate cached objects, so Rider shows per-file progress and
unchanged reruns do not rebuild the whole port. Use the Release profile for
normal play and measurements: the unoptimized Debug guest intentionally needs
far more emulated instructions before its first frame. The
current port milestone mounts FAT32, initializes the original fheroes2 AGG
resource code and palette, and runs the game's own `Game::MainMenu()`,
`Game::NewGame()`, `Dialog::SelectScenario()` and scenario setup loops.
Its original buttons, cursor, hover/pressed states and lantern animation are
used. The RV32 `LocalEvent` backend converts USB HID key codes and the existing
mouse MMIO registers into normal fheroes2 input events, while the engine timing
classes read the virtual microsecond timer. `Display` is backed by the RV32
indexed framebuffer: the platform backend uploads the palette, copies changed
render regions with the blitter and writes the `PRESENT` register. Idle menu
iterations arm the machine timer and execute `WFI`, so waiting time appears as
idle cycles instead of fabricated guest instructions. The run
configuration opens the framebuffer window; the default N/L/H/C/Q and Escape
keys are available alongside mouse input.

The fheroes2 target uses Python 3 at build time to embed the project's H2D
images in the guest ELF. Heroes II AGG archives are still loaded from the
disk image.

The `fheroes2 RV32` Rider configuration follows the Debug or Release CMake
profile selected in Rider and includes `--disk-writeback`. It mounts
`guest/fheroes2-user-data.img` from that profile's build directory, a persistent
copy initialized from the generated base image. When the base image changes,
the build copies `/fheroes2.cfg` and the files in `/files/save` into a refreshed
image before replacing the persistent copy. The Save button or S opens a
scrollable list of 1,004 numbered slots. Use **Go to Slot** to enter a number,
or press Home or End to reach the first or last slot. F2 writes a quick save.
Standard, campaign and Hot Seat each have their own numbered slots and share
the disk's available space. Load Game lists occupied slots and offers a game-type choice when campaign
or Hot Seat saves are available and can still open the older `RV32SAVE.sav`.
The campaign loader also offers the most recent completed scenario. RV32 saves
go through a staging file before one FAT directory-entry replacement. The
window displays `Saving...` during this synchronous operation. Debug and
Release have separate build directories and therefore separate persistent disk
images. To start from a fresh image, move a profile's `fheroes2-user-data.img`
out of the build directory before rebuilding. The moved image keeps its saves.

The first run creates a configuration with the RV32 defaults, English and a
640×480 framebuffer. The game starts at the main menu. New Game → Game
Settings lets the player adjust music and effects. System Options in the
adventure map also includes audio settings.

New Game opens the original game-type dialog. Standard Game opens the original
scenario list and Battle Only opens the battle setup. Campaign Game uses the
original scenario, branch, difficulty and starting-bonus logic. It offers the
Succession Wars and, with its archive and maps installed, Price of Loyalty.
Campaigns use static selection and textual briefings on RV32. The desktop build
is where the Smacker cutscenes and map editor are available. Multiplayer on
RV32 is Hot Seat for two to six local players, with the original player
handoff screen and turn order.

The data image contains the `.MP2` and `.H2C` files found in `fheroes2/maps`.
CMake uses a local `fheroes2/data/HEROES2X.AGG` when present, or the archive
selected via `RISCV32_HEROES2X_AGG`, to add the expansion's `.MX2` and `.HXC`
maps. Selecting a standard map opens the original
scenario setup screen, where difficulty, human color, class and handicap can be
changed. Select reopens the original map list, Cancel returns to the main menu,
and Okay passes the selected map and player settings to the original
`World::LoadMapMP2()` implementation. The complete MP2 world is then present in
memory, including its tiles, castles and players. The original
`Interface::AdventureMap` then draws the first adventure-map frame: terrain,
objects, neutral monster armies and their shadows, heroes, castles, border and
the right-side control panels. The original timed map-object animation index is
advanced while the map is idle. The window remains open until Escape is
pressed. The first RV32 branch of the original
`Interface::AdventureMap::StartGame()` loop processes map, radar, hero/castle
icon, status-panel and eight-button-panel events. A hero or castle can be selected from the map or
the icon list, the radar recenters the viewport, and the map scrolls by mouse,
arrow keys or dragging. Selecting a destination displays the original path;
selecting the same destination again executes that path with the original hero
movement. RV32 starts at hero speed 10 so the route advances without the 32
costly per-pixel frames used by the desktop default speed 5; the setting can be
lowered from the now-connected System Options dialog. At speed 10 the original
movement routine still evaluates every tile, movement cost, fog update and
object action, but RV32 presents the completed route once instead of rebuilding
the viewport after each tile. Movement consumes the route's terrain-dependent
movement points, transfers the hero between world tiles, clears fog and updates
the map, radar, hero list and status panel. Reaching an interactive map object
now enters the original `Heroes::Action()` dispatcher. The port links the
original object rules, common dialogs, hero meeting screen and the complete
battle module with its battle AI. The RV32 entry point disables the engine's
first-run auto-resolve default, so encounters enter the manual battlefield;
the `AUTO` control can still enable AI combat from inside a battle. Per-object alpha fades
complete in one final redraw on RV32 instead of redrawing the full adventure
viewport thirteen times; the gameplay action itself remains original. Double
clicking a hero, or clicking an already focused hero on the map, opens the
original hero screen with the loaded army, artifacts and skills. Switching and
dismissal use the original hero-dialog results. Selecting an already focused
castle opens the original town screen, including its garrison, buildings,
resources, construction, tavern, well and mage-guild modules. The original
kingdom overview and adventure, file and system dialogs are linked too.
The End Turn button now enters the original strategic AI planner for every
active computer kingdom. Once all opponents finish, `World::NewDay()` applies
the original daily, weekly and monthly updates, including income, creature
growth and restored hero movement, before control returns to the human player.
The original victory and loss conditions are checked between turns. A campaign
victory advances to the next scenario or shows the campaign result.

The audio device plays original `M82` effects as 22,050 Hz PCM on one voice.
Music uses a second voice. When FFmpeg and local `fheroes2/music/homm2_NN.ogg`
files are available, CMake converts the original tracks to 8,000 Hz mono
unsigned 8-bit PCM and imports them into `/music`. The option
`RISCV32_HEROES2_PCM_MUSIC` controls this conversion. The Windows framebuffer
window uses the host audio output. Headless runs count the submitted samples
in `--stats` and keep the same guest-side playback state.

`riscv32-fheroes2-world-load-test` exercises the same boundary headlessly. It
chooses the first single-player MP2 map on the FAT32 image, loads it through the
original fheroes2 world code, validates that the resulting world has map
dimensions, tiles, castles and players, and renders one complete adventure-map
frame. It then finds an adjacent empty tile and sends two destination
selections through the original adventure-map cursor and click handlers. The
test verifies that the first selection creates a visible path, the second
starts movement, the source and destination tiles are updated and movement
points are deducted. It then locates a loose resource on the loaded map, runs
the original `Heroes::Action()` dispatcher and verifies that the kingdom funds
change and the collected object disappears. It also verifies that the loaded
hero has at least one valid army stack, that derived neutral-monster and dialog
button resources exist, and that the original hero and castle screens render
without entering their modal input loops. The test then replaces one neutral
stack with a deterministic one-peasant guard and passes the encounter through
the original `Heroes::Action()` and `Battle::Loader()` path in headless
auto-combat mode. It checks the gained experience, surviving army and removed
map object. Normal gameplay remains interactive. After advancing the world to
day two, the test runs a fully rendered field battle and a castle siege using
the original battle AI and interface. The siege includes a real hero commander,
catapult, walls and towers. It executes at a virtual 50 MHz with turbo pacing so
animation timers advance without throttling the host, and writes the final
frame to `guest/fheroes2-rendered-siege.ppm`. The test also runs every computer
kingdom through the original strategic AI and verifies the date and restored
human-hero movement:

```powershell
cmake --build cmake-build-release --target riscv32-fheroes2-world-load-test
ctest --test-dir cmake-build-release -R "^riscv32-fheroes2-world-load-test$" --output-on-failure
```

## Bare-metal C++ runtime

The `riscv32-cpp-runtime-test` target is the first C++17 guest. Startup code
clears BSS and invokes functions from `.init_array`, so global constructors run
before `main`. The linker reserves the top 1 MiB of RAM for the stack and a
separate 4 KiB guard immediately below it, then exports the remaining area
after static data as the heap. Both regular and RISC-V small-data sections
(`.data`/`.sdata` and `.bss`/`.sbss`) are included before that boundary, so the
allocator cannot overlap library globals. The small single-core runtime provides
a first-fit allocator backed by an explicit free list. Physical-neighbor links
make coalescing adjacent free blocks constant-time. It implements `malloc`,
`calloc`, `realloc`, `free`, and scalar/array `new` and `delete`.

On reset, the emulator fills the reserved stack and guard with distinct host-side
patterns; this costs no virtual guest instructions. Once startup loads `sp` with
`0x88000000`, the emulator tracks its lowest value and combines that with the
changed-pattern boundary to report stack high-water usage. Crossing the 1 MiB
limit or writing into the guard stops execution with a fault instead of silently
corrupting the heap. Console and JSON statistics include the reserved size,
high-water value and guard state.

The test exercises a global constructor, dynamic arrays, repeated allocation
and reuse, destructors, inheritance and virtual dispatch. It deliberately uses
no hosted operating-system service and is built for baseline RV32I:

```powershell
cmake --build build --target riscv32-cpp-runtime-test
build/riscv32-emulator.exe build/guest/cpp-runtime-test.elf --mhz 10 --turbo --stats
```

The Windows LLVM installation can compile freestanding RISC-V C++, but does
not contain RISC-V libc++ headers or libraries. The project-local xPack
toolchain described below provides the real Newlib and libstdc++ target
libraries needed by fheroes2 sources that use the STL.

## RISC-V C++ toolchain and fheroes2 image benchmark

The `riscv32-fheroes2-image-benchmark` target compiles the real
`fheroes2/src/engine/image.cpp` file from the checked-out submodule. It uses
`fheroes2::Image`, `std::vector`, dynamic allocation and the original CPU
`Blit` implementation to draw four deterministic 640 x 480 frames. Each frame
is copied to the emulated framebuffer and presented; a checksum of the final
image protects the benchmark from silent rendering regressions.

This target needs a complete RV32I/ILP32 C++ standard library, not only Clang's
code generator. On Windows, install the pinned portable xPack toolchain into
the ignored project-local `.tools` directory:

```powershell
powershell -ExecutionPolicy Bypass -File tools/install_riscv_toolchain.ps1
```

The download is about 444 MiB. The script verifies its SHA-256, extracts it and
deletes the archive. CMake discovers the extracted compiler automatically. An
existing installation can instead be selected with
`-DRISCV32_GUEST_TOOLCHAIN_ROOT=C:/path/to/toolchain` or by putting
`riscv-none-elf-g++` on `PATH`.

The benchmark is linked at `0x80000000` and runs from RAM. The 64 KiB ROM is
appropriate for future boot code, but is not large enough for an unoptimized
game executable. Run the Release profile for meaningful instruction counts:

```powershell
cmake --preset release
cmake --build cmake-build-release --target riscv32-fheroes2-image-benchmark
cmake-build-release/riscv32-emulator.exe `
  cmake-build-release/guest/fheroes2-image-benchmark.elf `
  --mhz 10 --turbo --stats --profile --profile-top 20 --window
```

The baseline copies each completed 640 x 480 image to the framebuffer with
RV32I loads, stores and loop instructions. A second target keeps the original
CPU `fheroes2::Blit` calls but offloads only that final full-frame copy to the
MMIO blitter:

```powershell
cmake --build cmake-build-release `
  --target riscv32-fheroes2-image-benchmark riscv32-fheroes2-image-benchmark-blitter
cmake-build-release/riscv32-emulator.exe `
  cmake-build-release/guest/fheroes2-image-benchmark-blitter.elf `
  --mhz 10 --turbo --stats --profile --profile-top 20 --window
```

The accelerated guest writes the source and destination addresses, strides,
width and height to the blitter registers, starts a normal copy command and
polls the busy bit before presenting the frame. The scene and final image
checksum remain identical to the CPU baseline. This isolates the value of a
simple RAM-to-framebuffer blitter without pretending that it already supports
the fheroes2 transform layer.

A third target also replaces the full-screen `Image::fill` with the existing
blitter fill command. It still runs every real `fheroes2::Blit` call on the
CPU, so the three targets separate the cost of CPU rendering, final frame copy
and background fill:

```powershell
cmake --build cmake-build-release `
  --target riscv32-fheroes2-image-benchmark-blitter-fill-copy
cmake-build-release/riscv32-emulator.exe `
  cmake-build-release/guest/fheroes2-image-benchmark-blitter-fill-copy.elf `
  --mhz 10 --turbo --stats --profile --profile-top 20 --window
```

A fourth target replaces the benchmark's sprite draws with the transform-copy
command as well. The command reads the real fheroes2 image and transform layers:
transform value 0 copies the image pixel and value 1 skips it. Values 2 through
15, which represent palette-based shadows and lighting, deliberately fault for
now instead of silently producing a wrong image.

```powershell
cmake --build cmake-build-release `
  --target riscv32-fheroes2-image-benchmark-transform-blitter
cmake-build-release/riscv32-emulator.exe `
  cmake-build-release/guest/fheroes2-image-benchmark-transform-blitter.elf `
  --mhz 10 --turbo --stats --profile --profile-top 20 --window
```

## Guest example

The optional `riscv32-hello` target is added when CMake finds either
`riscv64-unknown-elf-gcc`/`riscv32-unknown-elf-gcc`, or Clang together with LLD:

```powershell
cmake --build build --target riscv32-hello
build/riscv32-emulator.exe build/guest/hello.elf --mhz 10 --stats
```

The compiler must support the `riscv32-unknown-elf` target and
`-march=rv32i -mabi=ilp32`. Guests use `-O0` in a Debug build and `-O2` in a
Release build. For other build types the default is `-O2`. The optimization
level can always be overridden at configure time, for example with
`-DRISCV32_GUEST_OPTIMIZATION=-Os`.

No C library is needed. The small bare-metal runtime in `guest/runtime.S`
currently supplies `__mulsi3`, the compiler helper for 32-bit multiplication.
It uses only RV32I shifts and additions, so optimized guests do not silently
depend on the optional M extension. RV32M remains a separate comparison mode
enabled explicitly with `--enable-m` for ELF files built with `-march=rv32im`.
The guest writes directly to the UART MMIO register and ends with `EBREAK`.

The framebuffer demo has a separate RV32IM build for an instruction-count
comparison. It is never used by the default RV32I target:

```powershell
cmake --build build --target riscv32-framebuffer-demo-m
build/riscv32-emulator.exe build/guest/framebuffer-demo-m.elf --mhz unlimited --enable-m --stats
```

The framebuffer demo fills the palette and draws a gradient. Run it in turbo
mode and save the final frame as a binary PPM image:

```powershell
cmake --build build --target riscv32-framebuffer-demo
build/riscv32-emulator.exe build/guest/framebuffer-demo.elf --mhz 10 --turbo --stats --framebuffer-dump frame.ppm
```

On Windows, add `--window` to display the framebuffer while the guest runs. The
final frame remains visible after the guest stops until the window is closed:

```powershell
build/riscv32-emulator.exe build/guest/framebuffer-demo.elf --mhz 10 --turbo --stats --window
```

The interactive input demo changes the background when a key is pressed, draws
a mouse cursor, and exits on Escape:

```powershell
cmake --build build --target riscv32-input-demo
build/riscv32-emulator.exe build/guest/input-demo.elf --mhz 10 --stats --window
```

Use `--input-replay FILE` to test keyboard and mouse input headlessly. Each
non-empty line contains a virtual cycle number followed by `key HID_USAGE`
or `mouse X Y BUTTON_MASK`. Numbers are decimal and cycles must increase.
A key event queues both press and release. A mouse click uses two lines,
one for the press and one for the release. Use a fixed `--mhz` with
`--turbo` to retain guest timer behavior without real-time pacing.

The timer-interrupt demo programs a periodic comparison value, enables the
machine timer interrupt and sleeps with `WFI` between five ticks:

```powershell
cmake --build build --target riscv32-timer-interrupt-demo
build/riscv32-emulator.exe build/guest/timer-interrupt-demo.elf --mhz 10 --turbo --stats
```

The block-storage demo mounts a generated test image, asynchronously reads its
first 512-byte sector into RAM and verifies its contents:

```powershell
cmake --build build --target riscv32-block-storage-demo
build/riscv32-emulator.exe build/guest/block-storage-demo.elf --disk build/guest/block-storage-test.img --mhz 10 --turbo --stats
```

The interrupt variant performs the same read but sleeps with `WFI` while the
controller is busy. Completion raises a machine external interrupt, whose
handler acknowledges the controller before returning with `MRET`:

```powershell
cmake --build build --target riscv32-block-storage-interrupt-demo
build/riscv32-emulator.exe build/guest/block-storage-interrupt-demo.elf --disk build/guest/block-storage-test.img --mhz 10 --turbo --stats
```

The FAT32 demo mounts a generated 33 MiB FAT32 image, finds the 8.3 file
`HEROES.TXT` in the root directory, reads its 1,300 bytes through a three-cluster
FAT chain, then tests a range crossing cluster boundaries and resolves
`/DATA/TEST.AGG`. It also enumerates `DATA`, decodes the VFAT name
`Heroes II Data.agg`, and verifies that both the long name and its
`HEROES~1.AGG` alias resolve. The DMA and PIO targets run exactly the same
filesystem code and data workload:

```powershell
cmake --build build --target riscv32-fat32-demo
build/riscv32-emulator.exe build/guest/fat32-demo.elf --disk build/guest/fat32-test.img --mhz 10 --turbo --stats
cmake --build build --target riscv32-fat32-pio-demo
build/riscv32-emulator.exe build/guest/fat32-pio-demo.elf --disk build/guest/fat32-test.img --mhz 10 --turbo --stats
```

The C++ integration test mounts the same image and implements the fheroes2
`ListFiles` and `System` path-query interfaces on top of the RV32 filesystem.
It enumerates `.agg` files, corrects case-insensitive long and 8.3 paths,
distinguishes files from directories, and opens `/DATA/Heroes II Data.agg`
through Newlib `fopen`/`fread`/`fseek`. It then uses the unmodified
`fheroes2::AGGFile` implementation to locate and read `MENU.ICN` from the
synthetic archive:

```powershell
cmake --build build --target riscv32-fheroes2-agg-file-test
build/riscv32-emulator.exe build/guest/fheroes2-agg-file-test.elf --disk build/guest/fat32-test.img --mhz 10 --turbo --stats
```

The resource-initialization test goes one step further and compiles the
original fheroes2 `settings.cpp`, `agg.cpp`, `agg_file.cpp` and `tools.cpp`
for RV32. `Settings::FindFiles` discovers `DATA/HEROES2.AGG`, the unmodified
`AGGInitializer` opens it, and `AGG::getDataFromAggFile` reads `MENU.ICN`.
Only the OS-facing `System` and `ListFiles` implementations are replaced by
the RV32 platform layer:

```powershell
cmake --build build --target riscv32-fheroes2-resource-init-test
build/riscv32-emulator.exe build/guest/fheroes2-resource-init-test.elf --disk build/guest/fat32-test.img --mhz 10 --turbo --stats
```

The image builder can also import the user's original `HEROES2.AGG`. It first
validates the complete AGG directory, filename hashes and data ranges, and then
requires the resources used by the main menu, New Game dialog and Standard Game
scenario setup screen. This includes the original backgrounds, buttons, cursor,
normal and small fonts, and `KB.PAL`. The archive is copied to
`DATA/HEROES2.AGG` in a generated 128 MiB FAT32 image; the source archive and the
generated image are not added to Git. The same image also contains a small set
of original `.MP2` maps under `MAPS/` for exercising scenario discovery and
selection on RV32.

By default CMake uses `../fheroes2/data/HEROES2.AGG` when it exists. Otherwise,
copy the archive to the ignored `local-data/HEROES2.AGG` path or select another
location when configuring:

```powershell
cmake --preset release `
  -DRISCV32_HEROES2_AGG="D:/Games/Heroes II/DATA/HEROES2.AGG"
cmake --build cmake-build-release --target riscv32-fheroes2-menu-assets-test
cmake-build-release/riscv32-emulator.exe `
  cmake-build-release/guest/fheroes2-menu-assets-test.elf `
  --disk cmake-build-release/guest/fheroes2-data.img `
  --mhz 10 --turbo --stats
```

In Rider, reload CMake after placing or selecting the archive and run
`fheroes2 real menu assets`. The guest goes through the original fheroes2
`Settings`, `AGGInitializer` and `AGGFile` code and prints the byte size of each
resource found inside the emulated FAT32 storage. This verifies the complete
host-file to FAT32 to RV32 to fheroes2 path, but does not decode or draw the ICN
images yet.

The next target renders the first genuine Heroes II frame. It compiles the
original fheroes2 `image_tool.cpp` ICN decoder, `image.cpp` drawing operations
and `image_palette.cpp` palette handling for RV32. Small compile-only SDL
headers expose the types used by unrelated host image-loading functions; those
functions are removed by section garbage collection, so SDL is neither linked
nor emulated. The guest then:

1. loads the main-menu, New Game dialog, palette and cursor resources through
   the emulated FAT32 filesystem and the original AGG implementation;
2. decodes the background and button frames with `decodeICNSprite`;
3. composes the same background and frame indices used by
   `drawMainMenuScreen` into a 640 x 480 indexed image;
4. copies the completed image into the framebuffer with one blitter command,
   installs the real palette and presents the frame.

Run `fheroes2 main menu` in Rider to keep the rendered framebuffer open,
or use the command line:

```powershell
cmake --build cmake-build-release --target riscv32-fheroes2-menu-render-test
cmake-build-release/riscv32-emulator.exe `
  cmake-build-release/guest/fheroes2-menu-render-test.elf `
  --disk cmake-build-release/guest/fheroes2-data.img `
  --mhz 10 --stats --window
```

The same target also loads and decodes all 40 `SHNGANIM.ICN` frames once. It
uses the original 250 ms main-menu interval and cycles through frames 1 to 39,
matching `ICN::getAnimatedIcnIndex`. A machine timer interrupt wakes the CPU
from `WFI` for each update. The guest overlays only the next lantern sprite and
asks the blitter to copy that sprite's rectangle, rather than rebuilding or
copying the entire screen. The Rider configuration deliberately omits
`--turbo`, so the animation runs at its real virtual speed until the window is
closed. Automated tests use turbo mode and stop after 41 presented frames.

The menu is interactive. Its 60 Hz timer tick polls the existing mouse and
keyboard MMIO registers, which limits input latency to about 16.7 ms without
keeping the CPU in a busy loop. The original `ADVMCO.ICN` pointer is composed
over the current scene, while the framebuffer area under its previous position
is restored from a cursor-free image. Hovered and pressed buttons use the
original `BTNSHNGL.ICN` frames at offsets `+1` and `+2`. Releasing the left
button over the same menu item prints the selected action; Quit and Escape
stop the guest. Selecting New Game opens the original stone dialog assembled
from `BTNNEWGM.ICN`, `SURDRBKG.ICN`, `WINLOSE.ICN`, `STONEBAK.ICN` and
`REDBACK.ICN`. Its Campaign and Multi-Player actions are placeholders. Standard
Game opens the original map-selection panel from `REQSBKG.ICN`, populated from
real `.MP2` headers read through the emulated FAT32 filesystem. Selecting a row
and pressing Okay opens the scenario setup screen from `NGHSBKG.ICN`; its
Select button returns to the map list. The setup screen uses the selected map's
name and initial difficulty together with the original buttons, fonts and five
interactive difficulty choices. Starting the game remains a later milestone.
All decoded resources stay in RAM, so switching screens does not read
`HEROES2.AGG` again.
The lantern advances every 15 UI ticks, preserving its 250 ms interval. Only
changed button, cursor and lantern rectangles are sent through the blitter,
followed by one display present; a screen transition copies one complete
composed frame.

The blitter benchmark has CPU-only and accelerated builds generated from the
same source. They draw identical ten-frame scenes, so their guest instruction
counts and estimated frame rates can be compared directly:

```powershell
cmake --build build --target riscv32-blitter-demo-cpu riscv32-blitter-demo
build/riscv32-emulator.exe build/guest/blitter-demo-cpu.elf --mhz 10 --turbo --stats
build/riscv32-emulator.exe build/guest/blitter-demo.elf --mhz 10 --turbo --stats
```

## Command line

```text
riscv32-emulator <program.elf>
  [--mhz N|unlimited]
  [--ram-mib N]
  [--max-instructions N]
  [--max-frames N]
  [--enable-m]
  [--stats]
  [--stats-json FILE]
  [--framebuffer-dump FILE]
  [--disk FILE]
  [--disk-writeback]
  [--window]
  [--close-on-exit]
  [--turbo]
  [--profile]
  [--profile-top N]
```

`N` is any positive integer frequency in MHz, for example `1`, `10` or `50`.
Normally, the emulator waits so virtual time follows wall time. `--turbo`
removes that waiting while preserving the selected virtual frequency: guest
timer values and `virtual_seconds` remain the same, but the host completes the
run as fast as it can.

`--stats` prints totals and the nonzero instruction mix. `--stats-json FILE`
writes the complete profile, including zero-count instructions, configuration,
virtual time, wall time, memory traffic, blitter and storage activity, and
taken branches.
The JSON option can be used with or without console statistics:

```powershell
build/riscv32-emulator.exe build/guest/hello.elf --mhz unlimited --stats --stats-json hello-stats.json
```

`--profile` attributes every retired instruction to the sized function symbol
whose ELF address range contains that instruction. It prints the 20 hottest
functions by default; `--profile-top N` both enables profiling and changes that
limit. Instructions in startup assembly, linker gaps or symbols without a size
are reported as unattributed. C++ names are shortened to readable namespace and
function names in the table, while JSON schema 9 stores both the readable name
and the original ELF symbol. Optimized inline functions are naturally charged
to the containing compiled function because they have no independent address
range.

```powershell
build/riscv32-emulator.exe build/guest/fheroes2-image-benchmark.elf `
  --mhz unlimited --stats --profile --profile-top 30 `
  --stats-json fheroes2-profile.json
```

When a guest writes the display-present register, the emulator records a
completed frame. Statistics then include total, average, minimum, 95th
percentile and maximum instructions and cycles per frame, plus estimated FPS at
5, 10, 25 and 50 MHz. `--max-frames N` stops successfully after `N` complete
frames, which makes repeatable automated benchmarks possible. Startup work
before the first present is included in the first frame.

`--window` keeps the final framebuffer visible after the run. The Rider
configuration for fheroes2 adds `--close-on-exit` to close the window
automatically after statistics and disk writeback.

## Virtual timer and interrupts

The timer exposes eight 32-bit MMIO registers:

| Address | Access | Value |
| --- | --- | --- |
| `0x10001000` | read | completed virtual cycles, low 32 bits |
| `0x10001004` | read | completed virtual cycles, high 32 bits |
| `0x10001008` | read | virtual microseconds, low 32 bits |
| `0x1000100c` | read | virtual microseconds, high 32 bits |
| `0x10001010` | read | configured frequency in Hz, low 32 bits |
| `0x10001014` | read | configured frequency in Hz, high 32 bits |
| `0x10001018` | read/write | timer comparison value, low 32 bits |
| `0x1000101c` | read/write | timer comparison value, high 32 bits |

The cycle count is the source for virtual time, so turbo mode cannot make guest
time advance faster. To obtain a coherent 64-bit value while it is changing,
read high, then low, then high again and retry if the two high values differ.
With `--mhz unlimited`, frequency and virtual microseconds are zero; the cycle
counter still works.

To update the 64-bit comparison without a transient early interrupt, write
`0xffffffff` to the low half, then write the high half, then the final low
half. Its reset value is all ones, which leaves the timer interrupt disabled.

When the cycle count reaches the comparison value, bit 7 (`MTIP`) becomes
pending in `mip`. If bit 7 (`MTIE`) in `mie` and bit 3 (`MIE`) in `mstatus`
are both set, the CPU saves the interrupted PC in `mepc`, writes
`0x80000007` to `mcause`, disables nested machine interrupts and jumps to the
direct-mode address in `mtvec`. Storage completion similarly drives bit 11
(`MEIP`); with bit 11 (`MEIE`) enabled, it enters the same `mtvec` with
`mcause = 0x8000000b`. Machine external interrupts have priority over timer
interrupts. A handler identifies the source from `mcause`, acknowledges it at
the device, and returns with `MRET`.

The supported machine CSRs are `mstatus`, `mie`, `mtvec`, `mscratch`, `mepc`,
`mcause`, `mtval` and read-only `mip`. The emulator implements `CSRRW`,
`CSRRS`, `CSRRC` and their immediate forms. Only direct `mtvec` mode is
currently supported.

`WFI` fast-forwards virtual time to the next enabled timer comparison or
storage completion instead of executing a software polling loop. These skipped
cycles count as WFI idle cycles and continue advancing asynchronous devices
such as the blitter and storage controller. If no future enabled interrupt
exists, `WFI` behaves as a no-op rather than blocking the emulator forever.
Console and JSON statistics distinguish active CPI from effective CPI including
idle time and report timer and external interrupts separately.

## Display

The display is a fixed `640 x 480` 8-bit indexed framebuffer. Display metadata
is exposed as read-only 32-bit registers:

| Address | Value |
| --- | --- |
| `0x10002000` | width: 640 pixels |
| `0x10002004` | height: 480 pixels |
| `0x10002008` | stride: 640 bytes |
| `0x1000200c` | format: 1 (`INDEXED8`) |
| `0x10002010` | framebuffer base: `0x20000000` |
| `0x10002014` | palette base: `0x10003000` |
| `0x10002018` | write-only frame-present notification |

The framebuffer occupies 307,200 bytes starting at `0x20000000`. Each byte is
an index into the 256-entry palette. Palette entries are writable 32-bit
`0x00RRGGBB` values starting at `0x10003000`. Byte, half-word and word accesses
are supported for the framebuffer and palette.

Writing any 32-bit value to the frame-present register tells the emulator that
the guest has finished a logical frame. It does not copy framebuffer memory;
it marks a measurement boundary and requests an immediate window redraw.

`--framebuffer-dump FILE` converts the final indexed frame to a binary PPM
(`P6`) image. This is intentionally headless: it tests the guest-visible video
contract without introducing an SDL dependency. On Windows, `--window` uses the
native window system to show the same framebuffer live, with redraws limited to
approximately 60 Hz. Closing the window stops a running guest cleanly. Window
rendering adds host overhead, so omit `--window` for performance measurements.

## Blitter

The asynchronous 8-bit indexed-color blitter uses 32-bit MMIO registers:

| Address | Access | Value |
| --- | --- | --- |
| `0x10005000` | read/write | source byte address |
| `0x10005004` | read/write | destination byte address |
| `0x10005008` | read/write | source row stride in bytes |
| `0x1000500c` | read/write | destination row stride in bytes |
| `0x10005010` | read/write | rectangle width in pixels |
| `0x10005014` | read/write | rectangle height in pixels |
| `0x10005018` | read/write | fill palette index in bits 0-7 |
| `0x1000501c` | read/write | transparent palette index in bits 0-7 |
| `0x10005020` | write | command: 1 fill, 2 copy, 3 transparent copy, 4 transform copy |
| `0x10005024` | read | status: bit 0 is busy |
| `0x10005028` | read/write | transform-layer source byte address |
| `0x1000502c` | read/write | transform-layer row stride in bytes |

Sources may be in ROM, RAM or the framebuffer. Destinations may be in RAM or
the framebuffer. Width and height must be nonzero, each stride must be at least
the width, and a driver must wait for idle before changing registers or issuing
another command. Copies proceed from the top-left pixel in row-major order;
overlapping source and destination rectangles do not have `memmove` semantics.

The initial timing model performs one fill byte per virtual CPU cycle. Copy and
transparent copy take two cycles per pixel: one source read and one destination
phase. A transparent pixel still needs its read phase but skips the write.
Transform copy takes one cycle to read every transform value. A value of 1 then
skips the pixel; a value of 0 needs another source-read cycle and one write
cycle. The CPU continues executing while the blitter is busy, and the simple
demo polls the status register. This models an independent byte-wide blitter
port; future bus-contention measurements may refine the timing.

Statistics report command counts, requested/written/skipped pixels, transferred
bytes, busy cycles and the percentage of CPU cycles during which the blitter
was active. Blitter framebuffer traffic is also included in the general
framebuffer counters, but not in CPU load/store counts.

## Block storage

`--disk FILE` mounts a nonempty host file as a raw disk image. A final partial
sector is padded with zero bytes in memory, so the guest always sees an integer
number of 512-byte sectors. By default the host file is never modified.
`--disk-writeback` explicitly writes a dirty in-memory image back to the same
file when execution stops; it is rejected unless `--disk FILE` is present.

The asynchronous block controller uses 32-bit MMIO registers:

| Address | Access | Value |
| --- | --- | --- |
| `0x10006000` | read/write | starting sector, low 32 bits |
| `0x10006004` | read/write | starting sector, high 32 bits |
| `0x10006008` | read/write | RAM byte address: destination for reads, source for writes |
| `0x1000600c` | read/write | number of sectors to transfer |
| `0x10006010` | read/write | command: 1 DMA read, 2 PIO read, 3 DMA write |
| `0x10006014` | read | status: bit 0 present, bit 1 busy, bit 2 error, bit 3 PIO data ready |
| `0x10006018` | read | sector size: 512 bytes |
| `0x1000601c` | read | mounted sector count, low 32 bits |
| `0x10006020` | read | mounted sector count, high 32 bits |
| `0x10006024` | read | last error code |
| `0x10006028` | read/write | completion interrupt enable: bit 0 |
| `0x1000602c` | read/write | completion pending: bit 0; write 1 to acknowledge |
| `0x10006030` | read | PIO data byte in bits 0-7; reading consumes it |
| `0x10006034` | read | bytes remaining in the active PIO transfer |

The error codes are 0 for none, 1 for no media, 2 for a command or register
write while busy, 3 for an unknown command, 4 for a destination outside RAM,
and 5 for a zero-length or out-of-range request. Code 6 means that the PIO data
register was read when no byte was ready. Issuing the next command clears the
previous error before validating the new request.

Command 1 is the experimental DMA path. A driver sets the starting sector, RAM
destination and count, starts the command, and the controller writes one byte
per virtual cycle directly to RAM while the CPU may do other work. This needs a
second RAM port or bus arbitration in real hardware.

Command 2 is the minimal PIO path. It deliberately contains only a one-byte
latch: the controller sets `DATA_READY`, the CPU reads `PIO_DATA`, and the CPU
stores that byte in RAM itself. The controller does not produce the next byte
until the current one is consumed, so there is no hidden sector buffer and no
RAM-bus master in the device. This resembles a small handshaked SD/SPI front
end and is substantially easier to implement from simple logic, at the cost of
many CPU instructions per sector. Statistics split DMA and PIO command counts
so identical guests can be compared directly.

Command 3 copies one byte per virtual cycle from guest RAM into the mounted
image. It uses the same range checks and completion interrupt as DMA read. The
host file changes only when the emulator was started with `--disk-writeback`.

Polling remains supported. Alternatively, the guest clears a stale pending
bit, enables bit 0 at `0x10006028`, enables `MEIE` and global `MIE`, starts the
read and executes `WFI`. Completion latches bit 0 at `0x1000602c` and directly
raises the machine external interrupt (`MEIP`). The handler must write 1 back
to the pending register before `MRET`; otherwise the level-triggered interrupt
is immediately taken again. A new storage command also clears stale completion
pending state. There is no PLIC yet because storage is the only external
interrupt source. Completion interrupts are most useful for DMA. A PIO transfer
cannot finish while the CPU sleeps because each byte must be consumed by the
CPU; it therefore uses polling for the data-ready handshake.

### Guest FAT32 layer

`../firmware/block_storage.c` wraps both MMIO transfer modes behind the same
sector-read function. Defining `BLOCK_STORAGE_USE_PIO` selects PIO at compile
time; otherwise it uses DMA. `../firmware/fat32.c` builds a filesystem layer on top
without knowing which transport was selected. The current FAT32 subset:

- mounts a FAT32 volume stored directly in the image, without an MBR partition
  table;
- validates the 512-byte boot sector and FAT32 cluster count;
- traverses nested directories and matches long or 8.3 path components with
  ASCII case folding;
- validates and decodes chained VFAT UTF-16 long-name entries to UTF-8, while
  retaining access through their short aliases;
- enumerates files and directories for the RV32 implementation of the fheroes2
  `ListFiles` interface;
- follows FAT cluster chains and reads arbitrary byte ranges, including ranges
  that cross sectors and clusters;
- creates and truncates 8.3 files inside existing directories, allocates and
  links clusters in both FAT copies, and updates directory sizes;
- replaces an existing 8.3 file from a completed temporary file in the same
  directory, allowing save games to preserve the previous version until the
  new payload is complete;
- exposes eight read/write file descriptors through the Newlib calls used by
  `fopen`, `fread`, `fwrite`, `fseek`, `ftell` and `fclose`;
- rejects malformed chains and too-small destination buffers.

MBR/GPT partition tables, directory creation and creation of new VFAT long
names are not implemented yet. Writable filenames therefore use 8.3 aliases.
Decoded UTF-8 names are currently limited to 255 bytes. The deterministic test
image contains `DATA/TEST.AGG`, `DATA/HEROES2.AGG` and the VFAT-named
`DATA/Heroes II Data.agg`; it is generated during the build and lives only in
the selected CMake build directory. FAT sectors and the most recently resolved
file cluster are cached, so sequential reads and seeks through a large AGG do
not restart the cluster-chain traversal for every buffered `fread` call.

## Keyboard and mouse

Input uses 32-bit MMIO registers starting at `0x10004000`:

| Address | Access | Value |
| --- | --- | --- |
| `0x10004000` | read | keyboard queue count in bits 0-7; overflow in bit 31 |
| `0x10004004` | read | pop the oldest keyboard event, or zero if empty |
| `0x10004008` | read | oldest queued mouse event X coordinate, 0-639 |
| `0x1000400c` | read | oldest queued mouse event Y coordinate, 0-479 |
| `0x10004010` | read | oldest queued mouse event button bits: left, right, middle, X1, X2 |
| `0x10004014` | read | signed cumulative mouse-wheel steps |
| `0x10004018` | read | sequence of the oldest queued mouse event |
| `0x1000401c` | write | control bits: clear keyboard queue, overflow, wheel, or advance the mouse queue |

Keyboard events use USB HID usage codes in bits 0-15. Bit 16 means key down;
bit 17 marks an automatically repeated key-down event. The FIFO holds 64
events. The mouse FIFO preserves button-down and button-up transitions even if
both arrive before the guest polls the device; consecutive motion-only events
are coalesced. Bit 3 of the control register acknowledges the current mouse
event and advances the FIFO. Mouse coordinates are scaled from the current
window size back to the fixed `640 x 480` guest display.

`ECALL` and `EBREAK` currently stop the virtual machine successfully. Invalid
instructions, accesses outside the memory map, writes to ROM and misaligned
16/32-bit accesses stop it with a fault.
