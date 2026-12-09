from pathlib import Path
import json
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]


class SpeakerPolicyTests(unittest.TestCase):
    def test_compiled_aliases_match_reviewed_game_specific_pairs(self):
        header = (ROOT/'runtime/include/photon_speaker_aliases.h').read_text(encoding='utf-8')
        for game, title in [('PF', 'photonflowers'), ('PM', 'photonmelodies')]:
            block = header.split('defined(PHOTON_BUILD_'+game+')', 1)[1].split('#', 1)[0]
            compiled = [(json.loads(cn), json.loads(jp)) for cn, jp in re.findall(
                r'\{L("[^"\n]+"), L("[^"\n]+")\}', block)]
            reviewed = json.loads((ROOT/'games'/title/'text-data/increments/speaker-colors-20260906.json').read_text(encoding='utf-8'))
            latest = json.loads((ROOT/'evidence/photon/text/latin-decisions-20260909.json').read_text(encoding='utf-8'))
            expected = [(r['target'], r['source']) for r in reviewed['aliases']]
            expected += [(r['target'], r['source']) for r in latest['speaker_aliases'] if r['game'] == title]
            round2 = json.loads((ROOT/'evidence/photon/text/latin-decisions-20260909-round2.json').read_text(encoding='utf-8'))
            expected += [(r['target'], r['source']) for r in round2['speaker_aliases'] if r['game'] == title]
            alignment = json.loads((ROOT/'evidence/photon/text/speaker-alignment-20260909.json').read_text(encoding='utf-8'))
            self.assertEqual(compiled, [tuple(p) for p in alignment[title]] + expected)

    # The reviewed speaker-prefix repairs (structural only and idempotent, 53 PF + 1 PM)
    # are checked by rUGP/native/tests/test_rebase_speaker_prefix_repairs.c.


if __name__ == '__main__':
    unittest.main()
