import unittest

from AGE2.tools.runtime import gui_locale_slots

LAYOUT = 'root/assets/data_spec/gui/layers/main_h.gut'
SPEC = '../../../data_spec/gui/textures/main/'


def asset(label, path):
    return f'<ImageAsset>\r\n  <Label>{label}</Label>\r\n  <Path>{path}</Path>\r\n</ImageAsset>\r\n'


def layout(*assets):
    return ('<Layer>\r\n' + ''.join(asset(*a) for a in assets) + '</Layer>\r\n').encode()


class GuiLocaleSlotTests(unittest.TestCase):
    def test_shared_chinese_slot_moves_to_title_set(self):
        raw = layout(('13_bt020_ja', SPEC + '13_bt020_ja.png'), ('13_bt020_zh', 'main/13_bt020_zh.png'))
        members = {'root/assets/data_spec/gui/textures/main/13_bt020_zh.webp'}
        self.assertEqual(gui_locale_slots.misdirected(LAYOUT, raw),
                         [('13_bt020', 'main/13_bt020_zh.png', SPEC + '13_bt020_ja.png')])
        fixed, changes = gui_locale_slots.align(LAYOUT, raw, members)
        self.assertEqual(fixed, raw.replace(b'main/13_bt020_zh.png', (SPEC + '13_bt020_zh.png').encode()))
        self.assertEqual(changes, [('13_bt020', 'main/13_bt020_zh.png', SPEC + '13_bt020_zh.png')])
        self.assertEqual(gui_locale_slots.misdirected(LAYOUT, fixed), [])

    def test_aligned_and_shared_only_slots_are_kept(self):
        raw = layout(('13_bt060_ja', SPEC + '13_bt060_ja.png'), ('13_bt060_zh', SPEC + '13_bt060_zh.png'),
                     ('d_bg000_ja', 'common/d_bg000_ja.png'), ('d_bg000_zh', 'common/d_bg000_zh.png'))
        self.assertEqual(gui_locale_slots.align(LAYOUT, raw, set()), (raw, []))

    def test_missing_title_image_is_an_error(self):
        raw = layout(('13_bt020_ja', SPEC + '13_bt020_ja.png'), ('13_bt020_zh', 'main/13_bt020_zh.png'))
        with self.assertRaisesRegex(ValueError, 'no Chinese image'):
            gui_locale_slots.align(LAYOUT, raw, set())

    def test_layout_members(self):
        self.assertTrue(gui_locale_slots.is_layout(LAYOUT))
        self.assertTrue(gui_locale_slots.is_layout('root/assets/data_spec02/gui/layers/save_v.gut'))
        self.assertFalse(gui_locale_slots.is_layout('root/assets/data/gui/layers/save_h.gut'))


if __name__ == '__main__':
    unittest.main()
