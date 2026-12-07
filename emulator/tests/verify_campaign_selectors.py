import subprocess
import sys
import tempfile
from pathlib import Path


def bright_fraction(pixels, first_row, last_row):
    # Sample the interior common to every button without depending on the exact artwork.
    bright = 0
    for y in range(first_row, last_row):
        for x in range(493, 556):
            offset = 3 * (y * 640 + x)
            red, green, blue = pixels[offset : offset + 3]
            bright += red >= 170 and green >= 135 and blue >= 95
    return bright / (63 * (last_row - first_row))


def verify_selector(emulator, elf, disk, directory, name, family_y, button_count):
    replay = directory / "campaign-picker.replay"
    replay.write_text(
        "70000000 key 17\n135000000 key 6\n"
        f"200000000 mouse 525 {family_y} 1\n201000000 mouse 525 {family_y} 0\n",
        encoding="ascii",
    )
    frame = directory / "campaign-picker.ppm"
    result = subprocess.run(
        [emulator, elf, "--disk", disk, "--mhz", "50", "--turbo", "--max-instructions", "250000000",
         "--input-replay", str(replay), "--framebuffer-dump", str(frame)],
        capture_output=True, text=True, timeout=60, check=False,
    )
    if result.returncode != 3:
        raise RuntimeError(f"{name} selector did not wait for input\n{result.stdout}{result.stderr}")

    magic, size, maximum, pixels = frame.read_bytes().split(b"\n", 3)
    if (magic, size, maximum) != (b"P6", b"640 480", b"255") or len(pixels) != 640 * 480 * 3:
        raise RuntimeError(f"{name} selector returned an unexpected framebuffer")

    for index in range(button_count):
        y = 58 + index * 35
        if bright_fraction(pixels, y - 8, y + 8) < 0.4:
            raise RuntimeError(f"{name} selector button {index + 1} is not visible")
        if index + 1 < button_count and bright_fraction(pixels, y + 15, y + 19) > 0.35:
            raise RuntimeError(f"{name} selector has no gap after button {index + 1}")


if __name__ == "__main__":
    emulator, elf, disk = sys.argv[1:]
    with tempfile.TemporaryDirectory(prefix="campaign-picker-", dir=Path(elf).parent) as temporary:
        directory = Path(temporary)
        verify_selector(emulator, elf, disk, directory, "Original Campaign", 73, 3)
        verify_selector(emulator, elf, disk, directory, "Expansion Campaign", 139, 5)
