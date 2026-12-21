#!/bin/sh
# Checks the app's screens on a PC and writes pictures of them to
# preview/out/. Needs a C compiler and python3.
set -e
cd "$(dirname "$0")"
rm -rf out
mkdir out
${CC:-cc} -std=gnu11 -Wall -Wextra -Wno-unused-parameter -Werror -g \
    -fsanitize=address,undefined -I../../include -I.. -o out/preview \
    preview.c ../ui.c ../gfx.c ../padview.c ../assets.c
out/preview out
python3 - out/*.ppm <<'PY'
import struct, sys, zlib
from pathlib import Path


def chunk(tag, data):
    return (struct.pack(">I", len(data)) + tag + data +
            struct.pack(">I", zlib.crc32(tag + data)))


for name in sys.argv[1:]:
    head, px = Path(name).read_bytes().split(b"\n", 1)
    w, h = map(int, head.split()[1:3])
    raw = b"".join(b"\0" + px[y * w * 3:(y + 1) * w * 3] for y in range(h))
    Path(name).with_suffix(".png").write_bytes(
        b"\x89PNG\r\n\x1a\n" +
        chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
        chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))
    Path(name).unlink()
PY
echo "Pictures are in $(pwd)/out"
