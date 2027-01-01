"""Read-only validation of an extracted OriginGF9 library. Python 3.10+."""
import argparse
from pathlib import Path
from struct import unpack_from
from zlib import crc32


def verify(root):
    lut = (root / "GF9LUTS.BIN").read_bytes()
    count, remainder = divmod(len(lut) - 32, 2960)
    if remainder or not 1 <= count <= 64:
        raise ValueError("Invalid LUT payload size")
    checksum = crc32(lut[32:])
    for index in range(count + 1):
        for kind, size in (("R", 39936), ("T", 14592)):
            name = f"G9{kind}{index:02}.BIN"
            tile = (root / "G9F" / name).read_bytes()
            if len(tile) != 16 + size:
                raise ValueError(f"{name}: unexpected length")
            fields = unpack_from("<4I", tile)
            expected = (0x37464347, checksum, ord(kind)*256 + index, crc32(tile[16:]))
            for label, actual, wanted in zip(("format", "library", "position", "CRC"), fields, expected):
                if actual != wanted:
                    raise ValueError(f"{name}: {label} mismatch")
    return count


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    try:
        total = verify(parser.parse_args().directory)
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(f"OK: {total} LUTs, {2*(total+1)} shelf tiles")
