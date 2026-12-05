"""Encode the two approved native AGE2 boot-notice canvases as lossless WebP."""

import argparse
from io import BytesIO
from pathlib import Path

from PIL import Image


NOTICE_DIR = Path('assets/data/gui/textures/boot')
NOTICE_CANVASES = {
    '00_note000_zh.webp': (1920, 1440),
    '00_v_note000_zh.webp': (1440, 1920),
}


def load_canvas(path, size):
    with Image.open(path) as source:
        if source.format != 'PNG' or source.size != size or source.mode not in ('RGB', 'RGBA'):
            raise ValueError(f'Expected a {size[0]}x{size[1]} RGB or RGBA PNG: {path}')
        return source.copy()


def verify_pixels(raw, canvas):
    with Image.open(BytesIO(raw)) as decoded:
        if (decoded.format != 'WEBP' or decoded.size != canvas.size or
                decoded.convert(canvas.mode).tobytes() != canvas.tobytes()):
            raise ValueError('WebP pixels differ from the approved canvas')


def encode_notices(landscape, portrait):
    notices = {}
    for path, (name, size) in zip((landscape, portrait), NOTICE_CANVASES.items(), strict=True):
        canvas = load_canvas(path, size)
        stream = BytesIO()
        canvas.save(stream, format='WEBP', lossless=True, exact=True, method=6)
        raw = stream.getvalue()
        verify_pixels(raw, canvas)
        notices[name] = raw
    return notices


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--landscape', type=Path, required=True)
    parser.add_argument('--portrait', type=Path, required=True)
    parser.add_argument('--root', type=Path, required=True)
    args = parser.parse_args()
    notices = encode_notices(args.landscape, args.portrait)
    folder = args.root / NOTICE_DIR
    folder.mkdir(parents=True, exist_ok=True)
    for name, raw in notices.items():
        (folder / name).write_bytes(raw)


if __name__ == '__main__':
    main()
