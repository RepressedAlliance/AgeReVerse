"""Input selection and false-success rejection for the offline shared replay."""
from pathlib import Path
from copy import deepcopy
import tempfile
import unittest

from rUGP.tools.images.replay_shared_surfaces import rooted, select_rows, validate_cases
from rUGP.tools.images.pf_special_binding import parse_pf_special_bindings, authenticate_pf_special


class SharedSurfaceReplayContract(unittest.TestCase):
    def test_stable_ids_do_not_use_old_family_or_count(self):
        rows = {'rows': [{'game': 'pm', 'id': 'S05496', 'family': '补查来源38'},
                         {'game': 'PM', 'id': 'G4095'}]}
        result = select_rows(rows, 'PM', ['G4095', 'S05496'])
        self.assertEqual([row['id'] for row in result], ['G4095', 'S05496'])

    def test_missing_duplicate_or_wrong_game_ids_fail_closed(self):
        for rows in ([], [{'game': 'PF', 'id': 'G4095'}],
                     [{'game': 'PM', 'id': 'G4095'}] * 2):
            with self.subTest(rows=rows), self.assertRaises(ValueError):
                select_rows({'rows': rows}, 'PM', ['G4095'])
        with self.assertRaises(ValueError):
            select_rows({'rows': []}, 'PM', ['G4095', 'G4095'])

    def test_bundle_path_escape_fails_closed(self):
        root = Path.cwd().resolve()
        self.assertEqual(rooted(root, 'payload/PM/sample.png'),
                         root / 'payload/PM/sample.png')
        for name in ('..', '../outside.png', '.'):
            with self.subTest(name=name), self.assertRaises(ValueError):
                rooted(root, name)

    def test_one_selected_adoption_replays_all_its_distinct_physical_endpoints(self):
        rows = {'rows': [dict(game='PM', id='G1030', source_asset_id='pm:rio003:0x1', payload_bytes=10, payload_fnv1a64='A'),
                         dict(game='PM', id='G1030', source_asset_id='pm:rio003:0x2', payload_bytes=12, payload_fnv1a64='B')]}
        selected = select_rows(rows, 'PM', ['G1030'])
        self.assertEqual(len(selected), 2)
        self.assertEqual([r['source_asset_id'] for r in selected], ['pm:rio003:0x1', 'pm:rio003:0x2'])

    def test_empty_or_truncated_matrix_cannot_claim_success(self):
        for game, codec, count in (('PM', 'Cr6Ti', 19), ('PF', 'Cr6Ti', 36),
                                   ('PF', 'CRip008', 36)):
            for cases in ([], [{'case': i} for i in range(count - 1)],
                          [{'case': 0}] * count):
                with self.subTest(game=game, codec=codec, cases=len(cases)), self.assertRaises(ValueError):
                    validate_cases({'cases': cases, 'required_failures': 0}, game, codec, 0)

    def test_pf_special_matrix_checks_route_and_negative_scenarios(self):
        cases=[]
        for i in range(40):
            positive=i<32
            cases.append(dict(case=i,state=-1 if i==32 else 0 if i==33 else 1,
                provider=1 if i==39 else 0,active=(i&1)if positive else 0,
                alternate=((i>>1)&1)if positive else 0,compose=((i>>2)&1)if positive else 0,
                stride_sign=-1 if positive and i&8 else 1,slack=16 if positive and i&16 else 0,
                prepared=positive or 35<=i<=37,pixels_ok=True,guards_ok=True,
                before_clean=True,lease_released=True,passed=True))
        result=dict(cases=cases,provider=0,target_index=5,required_failures=0)
        validate_cases(result,'PF','Cr6Ti',0,'special',5)
        for mutation in ('truncated','secondary-positive','wrong-target','owner-prepared','expired-pixels','unreleased'):
            bad=deepcopy(result)
            if mutation=='truncated':bad['cases'].pop()
            elif mutation=='secondary-positive':bad['provider']=1
            elif mutation=='wrong-target':bad['target_index']=4
            elif mutation=='owner-prepared':bad['cases'][34]['prepared']=True
            elif mutation=='expired-pixels':bad['cases'][35]['pixels_ok']=False
            else:bad['cases'][0]['lease_released']=False
            with self.subTest(mutation=mutation),self.assertRaises(ValueError):
                validate_cases(bad,'PF','Cr6Ti',0,'special',5)

    def test_pf_special_requires_actual_active_source_context_and_full_payload(self):
        source=Path(__file__).resolve().parents[1]/'runtime/src'
        routes=parse_pf_special_bindings(source)
        self.assertEqual([(r['target_index'],r['role'])for r in routes],
            [(n,role)for n in range(5)for role in ('primary','secondary')]+[(5,'primary'),(6,'secondary')])
        r=next(r for r in routes if r['target_index'] == 5)
        target=dict(game='pf',transport='special',identity=dict(codec='Cr6Ti',source_asset_id=r['source_asset_id'],
            payload=dict(bytes=r['payload_bytes'],fnv1a64=r['payload_fnv1a64'],sha256=r['payload_sha256'])),
            language=dict(context=r['context_identity_key']))
        self.assertEqual(authenticate_pf_special(target,source)['target_index'],5)
        for field,value in (('source_asset_id','pf:rio000:0x1cc1685c'),('codec','CRip008')):
            bad=deepcopy(target);bad['identity'][field]=value
            with self.subTest(field=field),self.assertRaises(ValueError):authenticate_pf_special(bad,source)
        bad=deepcopy(target);bad['identity']['payload']['sha256']='00'*32
        with self.assertRaises(ValueError):authenticate_pf_special(bad,source)
        with tempfile.TemporaryDirectory()as tmp:
            root=Path(tmp)
            for name in ('photon_v6_pf_selector_adapter.c','photon_v6_pf_native_runtime.c'):
                (root/name).write_bytes((source/name).read_bytes())
            p=root/'photon_v6_pf_selector_adapter.c'
            original=p.read_text('utf-8')
            changed=original.replace('6,5,ROUTE_TRANSLATION_SECONDARY', '5,5,ROUTE_TRANSLATION_SECONDARY')
            self.assertNotEqual(original,changed)
            p.write_text(changed,'utf-8')
            with self.assertRaises(ValueError):parse_pf_special_bindings(root)


if __name__ == '__main__':
    unittest.main()
