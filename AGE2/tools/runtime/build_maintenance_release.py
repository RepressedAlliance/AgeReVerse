"""Build the December 5 standalone installers from pinned external candidates."""

import argparse
from copy import copy
from hashlib import file_digest, sha256
import json
import os
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory
from zipfile import ZIP_DEFLATED, ZIP_STORED, ZipFile, ZipInfo

from .build_script import build_script
from .exe_delta import make_delta


AGE2 = Path(__file__).resolve().parents[2]
SPEC = AGE2 / 'packaging/releases/2026-12-05'
SOURCE = AGE2 / 'packaging/windows/maintenance'
REFERENCES = ('System.Windows.Forms', 'System.Drawing', 'System.Web.Extensions',
              'System.IO.Compression', 'System.IO.Compression.FileSystem')


def file_sha(path):
    with path.open('rb') as stream:
        return file_digest(stream, 'sha256').hexdigest()


def member_sha(archive, name):
    with archive.open(name) as stream:
        return file_digest(stream, 'sha256').hexdigest()


def read_inputs():
    return json.loads((SPEC / 'inputs.json').read_bytes())


def write_member(source, target, info):
    with source.open(info) as raw, target.open(copy(info), 'w') as out:
        shutil.copyfileobj(raw, out, 1024 * 1024)


def prepare_manifest(raw, game, spec):
    manifest = json.loads(raw)
    if (manifest['game'], manifest['version'], manifest['status']) != (
        game, spec['candidate_version'], 'candidate'
    ):
        raise ValueError('Unexpected candidate manifest')
    return raw.replace(spec['candidate_version'].encode(), spec['version'].encode()).replace(
        b'"status": "candidate"', b'"status": "BETA"'
    )


def build_native_delta(original, manifest):
    from .pe_loader import embed_runtime

    stock = original.read_bytes()
    if sha256(stock).hexdigest() != manifest['native']['original_sha256']:
        raise ValueError('The original EXE does not match the pinned Steam build')
    patched, _ = embed_runtime(stock)
    delta = make_delta(stock, patched)
    if delta['patched_sha256'] != manifest['native']['patched_sha256']:
        raise ValueError('The native loader output does not match the candidate')
    return json.dumps(delta, separators=(',', ':')).encode(), patched


def build_payload(candidate, game, spec, payload, original=None):
    if file_sha(candidate) != spec['candidate_sha256']:
        raise ValueError('Candidate SHA-256 does not match the release input')
    history = (SPEC / 'history' / f'{game}.json').read_text(encoding='utf-8')
    history_raw = history.replace('\n', '\r\n').encode()
    with ZipFile(candidate) as src:
        formal = prepare_manifest(src.read('manifest.json'), game, spec)
        manifest = json.loads(formal)
        runtime = build_script(game, manifest['native']['ready_rva'], AGE2 / 'runtime/hooks',
                               gallery_routes=True).replace('\n', '\r\n').encode()
        source_members = {'manifest.json': formal, 'game/age2-cn.js': runtime,
                          'upgrade-history.json': history_raw}
        patched = None
        if original:
            native, patched = build_native_delta(original, manifest)
            source_members['exe.delta.json'] = native
        else:
            source_members['exe.delta.json'] = src.read('exe.delta.json')
        for name, raw in source_members.items():
            if sha256(raw).hexdigest() != spec['source_member_sha256'][name]:
                raise ValueError(f'Rebuilt member does not match the release: {name}')
        if set(src.namelist()) != {'manifest.json', 'exe.delta.json', *(r['path'] for r in manifest['files'])}:
            raise ValueError('Candidate resources do not match the manifest')
        with ZipFile(payload, 'x') as dest:
            for info in src.infolist():
                if info.filename in source_members:
                    dest.writestr(copy(info), source_members[info.filename])
                else:
                    write_member(src, dest, info)
            info = ZipInfo('upgrade-history.json', tuple(spec['history_timestamp']))
            info.create_system = 0
            info.external_attr = spec['history_windows_attributes']
            dest.writestr(info, history_raw, ZIP_STORED)
    return manifest, patched


def compiler():
    return Path(os.environ['WINDIR']) / 'Microsoft.NET/Framework64/v4.0.30319/csc.exe'


def compile_installer(payload, installer, csc):
    subprocess.run([csc, '/nologo', '/target:winexe', '/platform:x64', f'/out:{installer}',
                    f'/resource:{payload},payload.zip',
                    *(f'/reference:{name}.dll' for name in REFERENCES),
                    SOURCE / 'Age2Installer.cs', SOURCE / 'Age2InstallEngine.cs'], check=True)


def build_complete(output, payload, installer, manifest, patched, readme):
    """Create the manual/installer ZIP layout used by the five releases."""
    if patched is None:
        raise ValueError('The Complete ZIP needs the pinned original executable')
    files = {row['path']: row['sha256'] for row in manifest['files']}
    exe_name = 'game/' + manifest['exe']
    files[exe_name] = sha256(patched).hexdigest()
    readme_name = '安装说明.txt'
    files[readme_name] = file_sha(readme)
    files[installer.name] = file_sha(installer)
    extra = {'.locale': b'ck'} if manifest['game'] == 'tda00' else {}
    files.update({name: sha256(raw).hexdigest() for name, raw in extra.items()})
    with ZipFile(payload) as src, ZipFile(output, 'x', ZIP_DEFLATED) as dest:
        for name in sorted(files):
            if name == exe_name:
                dest.writestr(name, patched)
            elif name == readme_name:
                dest.write(readme, readme_name)
            elif name == installer.name:
                dest.write(installer, name, compress_type=ZIP_STORED)
            elif name in extra:
                dest.writestr(name, extra[name])
            else:
                write_member(src, dest, src.getinfo(name))
    with ZipFile(output) as packed:
        if set(packed.namelist()) != set(files) or any(member_sha(packed, n) != h for n, h in files.items()):
            raise ValueError('The Complete ZIP did not verify')
    return file_sha(output)


def main():
    inputs = read_inputs()['games']
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--game', choices=inputs, required=True)
    parser.add_argument('--candidate', type=Path, required=True, help='Pinned candidate EXE (read as data)')
    parser.add_argument('--output', type=Path, required=True, help='New output directory')
    parser.add_argument('--original', type=Path, help='Original Steam EXE for native-delta reproduction')
    parser.add_argument('--complete-readme', type=Path, help='Include the supplied player readme in a Complete ZIP')
    parser.add_argument('--csc', type=Path, help='Override the Windows .NET Framework C# compiler')
    args = parser.parse_args()
    if args.complete_readme and not args.original:
        parser.error('--complete-readme needs --original')
    spec = inputs[args.game]
    args.output.mkdir(parents=True, exist_ok=False)
    installer = (args.output / spec['installer']).resolve()
    verify = args.output / 'verify.json'
    with TemporaryDirectory(prefix='age2-maintenance-') as tmp:
        payload = Path(tmp) / 'payload.zip'
        manifest, patched = build_payload(args.candidate, args.game, spec, payload, args.original)
        compile_installer(payload, installer, args.csc or compiler())
        subprocess.run([installer, '--verify', verify.resolve()], check=True, timeout=180)
        receipt = json.loads(verify.read_bytes())
        if not receipt['verified'] or Path(receipt['temporaryRoot']).exists():
            raise ValueError('The installer did not verify or left expanded files behind')
        result = {'installer_sha256': file_sha(installer), 'payload_sha256': file_sha(payload),
                  'native_delta_rebuilt': patched is not None, 'verify': True}
        if args.complete_readme:
            result['archive_sha256'] = build_complete(args.output / spec['archive'], payload, installer,
                                                      manifest, patched, args.complete_readme)
    print(json.dumps(result))


if __name__ == '__main__':
    main()
