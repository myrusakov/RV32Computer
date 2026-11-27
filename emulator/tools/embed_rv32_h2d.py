"""Convert the fheroes2 H2D image archive to RV32 read-only data at build time."""

import argparse
import json
import struct
import zlib
from pathlib import Path


def read_images(source):
    archive = source.read_bytes()
    if archive[:4] != b"H2D\x02":
        raise ValueError("Expected an H2D version 2 archive")

    position = 8
    seen = set()
    for _ in range(struct.unpack_from("<I", archive, 4)[0]):
        offset, length, name_length = struct.unpack_from("<III", archive, position)
        position += 12
        name = archive[position : position + name_length].decode("ascii")
        position += name_length
        if not name.endswith(".image") or name in seen or offset + length > len(archive):
            raise ValueError(f"Invalid H2D image directory entry: {name!r}")
        seen.add(name)

        data = zlib.decompress(archive[offset : offset + length])
        width, height, x, y, single_layer = struct.unpack_from("<iiiiB", data)
        pixels = data[17:]
        if width <= 0 or height <= 0 or len(pixels) != width * height * (1 if single_layer else 2):
            raise ValueError(f"Invalid pixel data for {name!r}")
        yield name, width, height, x, y, bool(single_layer), pixels


def generate(source, destination):
    images = list(read_images(source))
    if not images:
        raise ValueError("The H2D archive has no images")

    with destination.open("w", encoding="utf-8", newline="\n") as cpp:
        cpp.write('// Generated from the fheroes2 H2D archive.\n#include "rv32_h2d.h"\n\nnamespace fheroes2::h2d {\n')
        for index, image in enumerate(images):
            pixels = image[-1]
            cpp.write(f"static constexpr uint8_t pixels{index}[] = {{\n")
            for start in range(0, len(pixels), 20):
                cpp.write("    " + ", ".join(f"0x{byte:02x}" for byte in pixels[start : start + 20]) + ",\n")
            cpp.write("};\n")

        cpp.write("\nconst EmbeddedImage embeddedImages[] = {\n")
        for index, (name, width, height, x, y, single_layer, _) in enumerate(images):
            cpp.write(f"    {{ {json.dumps(name)}, {width}, {height}, {x}, {y}, {str(single_layer).lower()}, pixels{index} }},\n")
        cpp.write("    {}\n};\n}\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    generate(args.source, args.destination)
