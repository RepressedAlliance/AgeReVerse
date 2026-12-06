"""Reproduce established local CRmt edit recipes from current, frozen inputs."""
from __future__ import annotations

from io import BytesIO
import math
from typing import Sequence

import numpy as np
from PIL import Image, ImageFilter

from rUGP.formats.images.crmti_decode import CrmtiLevel, decode_level, profile_for


def derive_localized_levels(*, source_levels: Sequence[CrmtiLevel],
                            top_rgba: bytes, top_size: tuple[int, int], strategy: str,
                            mask_png: bytes | None = None, box: Sequence[int] | None = None
                            ) -> tuple[list[bytes], bool, list[bytes] | None]:
    """Return codec inputs, decoded-input mode, and protected-region masks.

    Masked-native uses the previously audited nearest 5-bit alpha / RGB mask
    recipe. Boxed edits use the existing scaled rectangle + 2px mip margin.
    Both keep the source's actual low-mip pixels outside their declared edits.
    """
    if not source_levels or top_size != (source_levels[0].width, source_levels[0].height):
        raise ValueError('localized source geometry differs from selected PNG')
    top = Image.frombytes('RGBA', top_size, top_rgba)
    mask = None
    if strategy == 'masked-native-lanczos':
        if mask_png is None or box is not None:
            raise ValueError('masked-native-lanczos needs exactly one frozen PNG mask')
        with Image.open(BytesIO(mask_png)) as image:
            if image.format != 'PNG' or image.size != top_size:
                raise ValueError('localized PNG mask dimensions/format differ')
            mask = image.convert('L')
    elif strategy == 'boxed-lanczos':
        if mask_png is not None or box is None or len(box) != 4 or any(type(v) is not int for v in box):
            raise ValueError('boxed-lanczos needs exactly one integer rectangle')
        x0, y0, x1, y1 = box
        if not (0 <= x0 < x1 <= top_size[0] and 0 <= y0 < y1 <= top_size[1]):
            raise ValueError('localized edit box is outside the selected PNG')
    elif strategy != 'native-lanczos' or mask_png is not None or box is not None:
        raise ValueError('unsupported localized mip strategy')
    source_top = decode_level(source_levels[0]).rgba
    if mask is not None:
        top_allowed = np.asarray(mask) > 0
    elif box is not None:
        top_allowed = np.zeros((top_size[1], top_size[0]), dtype=bool)
        top_allowed[box[1]:box[3], box[0]:box[2]] = True
    else:
        top_allowed = None
    if top_allowed is not None:
        before = np.frombuffer(source_top, dtype=np.uint8).reshape(top_size[1], top_size[0], 4)
        selected = np.frombuffer(top_rgba, dtype=np.uint8).reshape(top_size[1], top_size[0], 4)
        if not np.array_equal(before[~top_allowed], selected[~top_allowed]):
            raise ValueError('selected PNG changes pixels outside its declared edit region')
    alpha_values = np.array(list(range(0, 249, 8)) + [255], dtype=np.int16)
    alpha_lut = alpha_values[np.abs(np.arange(256, dtype=np.int16)[:, None] - alpha_values).argmin(axis=1)].astype(np.uint8)
    inputs, masks = [], []
    for level in source_levels:
        size = level.width, level.height
        scaled = np.array(top.resize(size, Image.Resampling.LANCZOS))
        if strategy != 'boxed-lanczos':
            profile = profile_for(level.meta)
            if profile.alpha_bits != 5:
                raise ValueError('localized native quantization requires audited five-bit alpha')
            scaled[:, :, 3] = alpha_lut[scaled[:, :, 3]]
            scaled[:, :, :3] &= profile.color_mask
            scaled[scaled[:, :, 3] == 0] = 0
        if mask is not None:
            active = mask if level.index == 0 else mask.resize(size, Image.Resampling.LANCZOS).filter(ImageFilter.MaxFilter(5))
            allowed = np.asarray(active) > 0
        elif box is not None:
            margin = 0 if level.index == 0 else 2
            x0 = max(0, math.floor(box[0] * size[0] / top_size[0]) - margin)
            y0 = max(0, math.floor(box[1] * size[1] / top_size[1]) - margin)
            x1 = min(size[0], math.ceil(box[2] * size[0] / top_size[0]) + margin)
            y1 = min(size[1], math.ceil(box[3] * size[1] / top_size[1]) + margin)
            allowed = np.zeros((size[1], size[0]), dtype=bool)
            allowed[y0:y1, x0:x1] = True
        else:
            allowed = None
        if allowed is not None:
            original = np.frombuffer(decode_level(level).rgba, dtype=np.uint8).reshape(size[1], size[0], 4).copy()
            original[allowed] = scaled[allowed]
            inputs.append(original.tobytes())
            masks.append(allowed.astype(np.uint8).tobytes())
        else:
            inputs.append(scaled.tobytes())
    return inputs, strategy != 'boxed-lanczos', masks if top_allowed is not None else None
