# Bare-metal firmware

The block-storage driver, FAT32 implementation, file-descriptor layer and PCM driver are
used by RV32 programs running in the emulator. They can also be built for the
physical computer once its devices implement the same MMIO interfaces.

The test programs and their boot and linker setup live in `../emulator/guest/`.

