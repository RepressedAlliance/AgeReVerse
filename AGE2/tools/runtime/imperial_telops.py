"""Keep raised TM voice captions inside the cropped game viewport."""

from functools import cache
from io import BytesIO
import re

from PIL import Image


GAME = 'root/assets/data_spec/adv/game/'
CHARA = re.compile(rb'<chara\b[^>]*>')
CAPTION = re.compile(rb'\simg_base="00no_text_telop/(add_telop_[0-9]+[ab]?)"')
POSITION = re.compile(rb'\spos="0,(-?\d+),723"')

# At z=723 the ordinary caption plane maps the 1280x720 image 1:1.
# The widest game viewport crops about 65 px off each vertical edge.
BASE_Y = -1550
TOP = 96
# In the two overlapping helmet close-ups the eyes occupy the top band.
# Keep the captions below the face and clear of the dialogue at the bottom.
BELOW_FACE = {b'add_telop_95', b'add_telop_96'}


def edit_raised_captions(source):
    """Patch just the Y field in both copies of the seven 0.3.1 scenes."""
    changes = {}
    calls = 0

    @cache
    def offset(asset):
        path = f'{GAME}chr/00no_text_telop/{asset.decode("ascii")}_ck.webp'
        with Image.open(BytesIO(source.read(path))) as image:
            box = image.getbbox()
            if image.size != (1280, 720) or not box or box[3] != 673:
                raise ValueError(f'Unexpected TM caption layout: {path}')
            top = 410 if asset in BELOW_FACE else TOP
            return str(BASE_Y + top - box[1]).encode('ascii')

    def adjust(match):
        nonlocal calls
        tag = match.group()
        caption = CAPTION.search(tag)
        if not caption:
            return tag
        pos = POSITION.search(tag)
        if not pos or int(pos[1]) not in (BASE_Y, -2145, -2170):
            raise ValueError(f'Unexpected TM caption position: {tag!r}')
        if int(pos[1]) == BASE_Y:
            return tag
        calls += 1
        return tag[:pos.start(1)] + offset(caption[1]) + tag[pos.end(1):]

    for name in source.namelist():
        if name.startswith(GAME + 'scr/') and name.endswith('.xml'):
            raw = source.read(name)
            fixed = CHARA.sub(adjust, raw)
            if fixed != raw:
                changes[name] = fixed
    if (len(changes), calls, offset.cache_info().currsize) != (14, 52, 19):
        raise ValueError('Unexpected TM 0.3.1 raised caption scope')
    return changes
