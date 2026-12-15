from io import BytesIO
from pathlib import Path
import unittest
from zipfile import ZipFile

from AGE2.tools.runtime.imperial_telops import GAME, edit_raised_captions


IMAGES = Path(__file__).resolve().parents[2] / 'games/imperial-capital-burns/images/zh-Hans'


def tag(number, y):
    return f'<chara img_base="00no_text_telop/add_telop_{number}" pos="0,{y},723"/>'.encode()


class RaisedCaptionTests(unittest.TestCase):
    def test_both_script_trees_and_repeated_calls(self):
        # Actual call order, including both shots around game_t04336 (#89).
        scenes = [[32, 33, 34, 34], [39, 39, 40, 41], [59, 60, 61, 61, 61, 62],
                  [63], [73], [81, 81], [92, 92, 93, 93, 94, 95, 96, 97]]
        single = {32, 33, 34, 39, 41, 59, 60, 62, 92, 94}
        positions = {n: -2084 for n in single}
        positions.update({73: -2008, 95: -1732, 96: -1732})
        unchanged = (tag(79, -1550) + b'<message text="$game_t04336"/>'
                     b'<chara img_base="" pos="0,-2170,723"/>')
        expected = {}
        with ZipFile(BytesIO(), 'w') as source:
            for number in set().union(*scenes):
                name = f'{GAME}chr/00no_text_telop/add_telop_{number}_ck.webp'
                source.writestr(name, (IMAGES / name.removeprefix('root/')).read_bytes())
            for folder in ('scr/', 'scr/localized/'):
                for index, scene in enumerate(scenes):
                    name = f'{GAME}{folder}{index}.xml'
                    y = -2170 if index == 5 else -2145
                    source.writestr(name, unchanged + b''.join(tag(n, y) for n in scene))
                    expected[name] = unchanged + b''.join(
                        tag(n, positions.get(n, -2046))
                        for n in scene)
            self.assertEqual(edit_raised_captions(source), expected)

    def test_rejects_unexpected_position_or_incomplete_baseline(self):
        with ZipFile(BytesIO(), 'w') as source:
            with self.assertRaisesRegex(ValueError, 'scope'):
                edit_raised_captions(source)
            source.writestr(GAME + 'scr/test.xml', tag(81, -1999))
            with self.assertRaisesRegex(ValueError, 'position'):
                edit_raised_captions(source)
