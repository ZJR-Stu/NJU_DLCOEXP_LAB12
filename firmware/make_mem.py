"""Convert a linked little-endian RV32I section to a Vivado BRAM image."""
import re
from pathlib import Path
import struct
import sys

source, target = map(Path, sys.argv[1:3])
# The linker script owns the bank size, so the image always matches the RAM depth.
linker = Path(sys.argv[3]) if len(sys.argv) > 3 else source.parent / "sections.ld"
region = "ROM" if target.name == "program.mem" else "RAM"
match = re.search(rf"^\s*{region}\s*\([^)]*\)\s*:\s*ORIGIN\s*=\s*[^,\n]+,\s*LENGTH\s*=\s*(\d+)\s*([KM]?)",
                  linker.read_text(encoding="utf-8"), re.MULTILINE)
if match is None:
    raise ValueError(f"{linker} has no {region} region")
bank = int(match.group(1)) * {"": 1, "K": 1024, "M": 1024 * 1024}[match.group(2)]
data = source.read_bytes()
if len(data) > bank or len(data) % 4:
    raise ValueError(f"{source} must be word-aligned and fit in a {bank} byte bank")
words = struct.iter_unpack("<I", data.ljust(bank, b"\0"))
target.write_text("".join(f"{word:08x}\n" for (word,) in words), encoding="ascii")
