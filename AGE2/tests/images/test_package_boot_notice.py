import tempfile
import unittest
from io import BytesIO
from pathlib import Path

from PIL import Image

from AGE2.tools.images.package_boot_notice import encode_notices


class BootNoticeTest(unittest.TestCase):
    def test_encodes_each_complete_canvas_pixel_for_pixel(self):
        landscape = Image.new('RGB', (1920, 1440), (15, 25, 35))
        landscape.paste((95, 39, 170), (40, 2, 85, 12))
        portrait = Image.new('RGBA', (1440, 1920), (26, 35, 134, 255))
        portrait.paste((192, 19, 52, 0), (30, 1600, 45, 1900))
        with tempfile.TemporaryDirectory() as folder:
            horizontal, vertical = (Path(folder) / name for name in ('h.png', 'v.png'))
            landscape.save(horizontal)
            portrait.save(vertical)
            results = encode_notices(horizontal, vertical)
        self.assertEqual(set(results), {'00_note000_zh.webp', '00_v_note000_zh.webp'})
        for member, expected in [('00_note000_zh.webp', landscape), ('00_v_note000_zh.webp', portrait)]:
            with Image.open(BytesIO(results[member])) as actual:
                self.assertEqual((actual.format, actual.size), ('WEBP', expected.size))
                self.assertEqual(actual.convert(expected.mode).tobytes(), expected.tobytes())

    def test_rejects_the_old_16_by_9_preview(self):
        with tempfile.TemporaryDirectory() as folder:
            preview = Path(folder) / 'preview.png'
            Image.new('RGB', (1920, 1080)).save(preview)
            with self.assertRaisesRegex(ValueError, '1920x1440'):
                encode_notices(preview, preview)
