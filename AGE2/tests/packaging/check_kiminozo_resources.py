"""Read-only KimiNozo post-1.0.0 resource checks. No game, profile or network access."""
import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
from xml.etree import ElementTree as ET


GUI = 'root/assets/data_spec/gui/layers/'
# A change here means "review the new art or scope", not "the new art is wrong".
# The digests bind the case-folded path and bytes, including the XML sidecars.
FAMILIES = {
    'KZ-01': ('00孝之正面_標準_スカテン_ck', 4, 'd6d37c1898f70bf6ce3a8e4dfaec67436d82a63fe6a51254f1c9eac669b57360'),
    'KZ-02': ('bg_015', 8, 'f7f1880f5e219a79900f3f466bec949575f040992e792ead1107074aa3e5083a'),
    'KZ-05': ('遙伝説002_ハト4_ck', 1, 'd28bde14ae6e5dd8cdcb033ce1a3c77f270afebd85988882e43b1fe19ecff60c'),
}
AEC_SHELF = ('bg_015', 1, '6560783fe0d84f6f5a330f080c35130de350f01137329d7bb3dcd88f4a96bba5')
GALLERY = {
    'EE': (38, '4f1d33ceff87664616d644e293b1a640ce68ed0718ec5e20081a5103b3405b41'),
    'EER': (42, 'cedd5b15f21c79649bac65f67a06ba1070332af7c19fe3b987b357c9e03b521a'),
}
SCENE = 'root/assets/data_spec/adv/game/'
THUMBNAILS = 'bg/cg鑑賞モードサムネイル/'
# Independent of the JS allowlist. Includes every reviewed view, extension and placement
# file, so dropping a file AND its registration or putting the original back fails too.
SCENE_REVIEW = {
    'EE': (460, '7e217678985d494c07aa230b58bb459dc8c897bee074acaac52d49ee6942d469'),
    'EER': (487, 'c53bac95715a055378e5459a32e6aefd1ea6aa7a76dd0ec25fed3b95430cdde3'),
    'AEC+': (92, '497c88e5b9e0d45ac9772c624abe4a1f1aca8ff1fa097190b9324eefc4c1f72a'),
}


def require(test, reason):
    if not test:
        raise ValueError(reason)


def digest(lines):
    return hashlib.sha256(('\n'.join(sorted(lines)) + '\n').encode()).hexdigest()


class Component:
    """Read only the installer-manifest members used by each check."""

    def __init__(self, location, version):
        self.root = location.resolve(strict=True)
        manifest = json.loads((self.root / 'manifest.json').read_text(encoding='utf-8-sig'))
        require(manifest['version'] == version, 'component version mismatch')
        self.files = {}
        for row in manifest['files']:
            key = row['path'].lower()
            require(key not in self.files, 'duplicate member: ' + key)
            self.files[key] = row

    def data(self, key):
        row = self.files[key.lower()]
        name = row['path']
        require(name.startswith(('root/', 'game/')) and not any(x in name for x in ('\\', ':', '..')), name)
        source = (self.root / name).resolve(strict=True)
        require(source.is_relative_to(self.root), 'member outside staging')
        data = source.read_bytes()
        require(len(data) == row['size'] and hashlib.sha256(data).hexdigest() == row['sha256'], name)
        return data

    def family(self, prefix, count, expected):
        members = [k for k in self.files if PurePosixPath(k).name.startswith(prefix)]
        require(len(members) == count, f'{prefix}: expected {count}, got {len(members)}')
        checked = [k + ' ' + hashlib.sha256(self.data(k)).hexdigest() for k in members]
        require(digest(checked) == expected, prefix + ': review changed images or placement files')

    def gallery(self, edition):
        script = self.data('game/age2-cn.js').decode('utf-8-sig')
        tables = re.findall(r'^const kiminozoGalleryNames = new Set\((\[.+\])\);', script, re.M)
        require(len(tables) == 1, 'missing or repeated localized CG list')
        names = json.loads(tables[0])
        n, expected = GALLERY[edition]
        require(len(names) == len(set(names)) == n and digest(names) == expected, 'review CG coverage')
        branch = script.partition('else dest=kiminozoGalleryImage(path);')
        require(branch[1] and 'if(language()!==9)return;' in branch[0], 'check language selection')
        for uri in names:
            require(uri.endswith('.webp'), uri)
            image = self.data('root/' + uri[:-5] + '_ck.webp')
            require(image[:4] == b'RIFF' and image[8:12] == b'WEBP', 'invalid CG: ' + uri)

    def scene_members(self):
        return {k for k in self.files if k.startswith(SCENE) and k.endswith(('.webp', '.png', '.xml'))}

    def scene_art(self, edition):
        members = self.scene_members()
        count, expected = SCENE_REVIEW[edition]
        require(len(members) == count, f'{edition}: expected {count} scene members, got {len(members)}')
        checked = []
        for name in sorted(members):
            data = self.data(name)
            if name.endswith('.xml'):
                require(name[:-4] + '.webp' in members, 'orphan placement: ' + name)
                require(ET.fromstring(data).tag == 'image', 'unexpected placement: ' + name)
            checked.append(name + ' ' + hashlib.sha256(data).hexdigest())
        require(digest(checked) == expected, f'{edition}: review scene artwork and placement changes')

    def scene_routes(self, edition):
        script = self.data('game/age2-cn.js').decode('utf-8-sig')
        routes = set()
        for group in ('SCENE', 'STAFFROLL'):
            matches = re.findall(r'^const KIMINOZO_' + group + r'_ASSETS=(\[.*\]);', script, re.M)
            require(len(matches) == 1, 'missing or multiple resource lists: ' + group)
            for key in json.loads(matches[0]):
                require(key not in routes, 'repeated route: ' + key)
                kind = key.partition('/')[0]
                allowed = ('staffroll',) if group == 'STAFFROLL' else ('bg', 'chr', 'pattern')
                require(kind in allowed and key == key.lower() and '\\' not in key, 'bad route: ' + key)
                routes.add(key)
        images = set()
        for name in self.scene_members():
            if name.endswith('.xml'):
                continue
            match = re.fullmatch(r'(.+)_ck(?:!\d+)?\.(?:webp|png)', name[len(SCENE):])
            require(match is not None, 'nonlocalized scene member: ' + name)
            images.add(match.group(1))
        require(not images - routes, 'missing route: ' + ', '.join(sorted(images - routes)[:3]))
        require(not routes - images, 'missing image: ' + ', '.join(sorted(routes - images)[:3]))
        if edition == 'EER':
            tables = re.findall(r'^const kiminozoGalleryThumbnails = new Set\((\[.*\])\);', script, re.M)
            require(len(tables) == 1, 'missing or repeated EER thumbnail list')
            names = json.loads(tables[0])
            expected = {SCENE[5:] + k + '.webp' for k in images if k.startswith(THUMBNAILS)}
            require(set(names) == expected and len(names) == len(expected), 'review EER thumbnail routes')
            require('!kiminozoGalleryThumbnails.has(relative)' in script, 'thumbnail list unused')

    def empty_slots(self, edition):
        script = self.data('game/age2-cn.js').decode('utf-8-sig')
        require('09_thumb000' not in script, 'do not redirect the shared JA / EN empty-slot texture')
        for layer in ('gallery_h', 'gallery_v', 'clearlist_h', 'clearlist_v'):
            root = ET.fromstring(self.data(GUI + layer + '.gut'))
            assets = {x.findtext('Label'): x.findtext('Path') for x in root.iter('ImageAsset')}
            for lang in ('ja', 'en', 'zh'):
                label = '09_thumb000_' + lang
                require(assets.get(label) == 'gallery/' + label + '.png', layer + ': ' + label)
        self.data('root/assets/data_spec/gui/textures/gallery/09_thumb000_zh.png')
        special = 'theater_h_ck.gut'
        require((special in script) == (edition == 'EER'), 'check theater locale selection')
        if edition == 'EER':
            native = self.data(GUI + 'theater_h.gut')
            old = b'<ImageAssetLabel>09_thumb000_ja</ImageAssetLabel>'
            require(native.count(old) == 2 and self.data(GUI + special) == native.replace(
                old, old.replace(b'_ja', b'_zh')), 'review EER theater empty slots')

    def runtime_fix(self, name):
        hook = Path(__file__).resolve().parents[2] / 'runtime/hooks' / f'kiminozo_{name}.js'
        fragment = hook.read_text(encoding='utf-8').strip()
        script = self.data('game/age2-cn.js').decode('utf-8-sig').replace('\r\n', '\n')
        require(script.count(fragment) == 1, f'expected the reviewed {name} fix exactly once')

    def window_title(self):
        folder = Path(__file__).resolve().parents[2] / 'runtime/hooks'
        script = self.data('game/age2-cn.js').decode('utf-8-sig').replace('\r\n', '\n')
        shared, title = [(folder / f'{name}.js').read_text(encoding='utf-8').strip()
                         for name in ('window_title', 'kiminozo_title')]
        require(script.count(shared) == script.count(title) == 1, 'missing or repeated title hook')
        require(0 <= script.find('globalThis.age2RuntimeAllocations=keep;') < script.index(shared) <
                script.index(title) < script.find('Interceptor.flush()'), 'review window title initialization')

    def voice(self, orientation):
        root = ET.fromstring(self.data(GUI + 'advance_option_' + orientation + '.gut'))
        sliders = [x for x in root.iter('MagneticSliderComponentNode') if x.findtext('Tag') == 'vost']
        require(len(sliders) == 1, 'expected one voice-stop slider')
        nodes = {x.findtext('Name'): x for x in sliders[0].iter() if x.find('Name') is not None}

        def number(name, field='Position/X'):
            return int(nodes[name].findtext(field))

        start = number('vost')
        marks = [number('ninegrid') + 16, number('image') + number('image', 'Size/Width') // 2,
                 number('ninegrid') + number('ninegrid', 'Size/Width') - 16]
        spans, baselines, sizes = [], set(), set()
        for i, (key, chars) in enumerate(zip(('every', 'play', 'spk'), (5, 10, 15))):
            hit, txt, label = 'hit' + str(i+1), 'txt' + str(i+1), 'text_vost' + key
            require(nodes[label].findtext('Tag') == 'msg_vost' + key, 'voice option order')
            pos = number(txt) + number(label) + number(label, 'Center/X')
            require(pos == marks[i] == number(hit) + number(hit, 'Size/Width') // 2, 'voice click/label/mark')
            size = number(label, 'FontSize')
            sizes.add(size)
            baselines.add(number(txt, 'Position/Y'))
            spans.append((start + pos - size*chars/2, start + pos + size*chars/2))
        low, high = (480, 1440) if orientation == 'h' else (320, 1120)
        gaps = [b[0] - a[1] for a, b in zip(spans, spans[1:])]
        require(len(baselines) == len(sizes) == 1 and min(sizes) >= 22, 'review text alignment/size')
        require(min(gaps) >= 28 and spans[0][0] >= low+18 and spans[-1][1] <= high-18,
                f'voice option spacing {orientation}: {gaps}')


def run(stage):
    top = json.loads((stage / 'manifest.json').read_text(encoding='utf-8-sig'))
    require(top['game'] == 'kiminozo' and top['format'] == 'age2-cn-variants-1', 'expected KimiNozo staging')
    results = []
    for edition, relative in [('EE', 'variants/ee'), ('EER', 'variants/eer'), ('AEC+', 'kiminoaz')]:
        component = Component(stage / relative, top['version'])
        families = {'KZ-02': AEC_SHELF} if edition == 'AEC+' else FAMILIES
        tests = [(k, component.family, spec) for k, spec in families.items()]
        tests.extend(('KZ-04', component.voice, (side,)) for side in ('h', 'v'))
        if edition in GALLERY:
            tests.extend([('KZ-03', component.gallery, (edition,)), ('KZ-06', component.empty_slots, (edition,))])
        tests.extend([('KZ-07', component.runtime_fix, ('exit',)), ('KZ-08', component.runtime_fix, ('window',))])
        tests.append(('KZ-09', component.window_title, ()))
        tests.extend([('KZ-10', component.scene_routes, (edition,)), ('KZ-11', component.scene_art, (edition,))])
        for code, check, args in tests:
            detail = ''
            try:
                check(*args)
            except (OSError, ValueError, KeyError, TypeError, ET.ParseError) as exc:
                detail = type(exc).__name__ + ' ' + str(exc)
            results.append((edition, code, check.__name__ + ('_' + args[0] if code in ('KZ-04', 'KZ-07', 'KZ-08') else ''), detail))
    return results


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--staging', type=Path, required=True)
    rows = run(parser.parse_args().staging)
    for product, issue, test, reason in rows:
        print(product, issue, test, reason or 'OK')
    raise SystemExit(1 if any(row[3] for row in rows) else 0)
