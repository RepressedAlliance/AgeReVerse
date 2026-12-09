from concurrent.futures import ThreadPoolExecutor
from hashlib import file_digest, sha256
from pathlib import Path
from shutil import copyfileobj, which
import json
import os
import subprocess
import sys
from zipfile import ZipFile

build = Path(__file__).resolve().parent
root = build.parent
# Set PHOTON_ZIG to the pinned Zig 0.16.0 zig.exe; candidate.py checks its SHA-256.
zig = Path(os.environ.get("PHOTON_ZIG") or which("zig") or "zig.exe")
rebuild = build / "source-021/rUGP/runtime/releases/photon-beta-0.1.3/rebuild.py"
runtime = "files/Ages3ResT.dll"

def digest(path):
    with path.open("rb") as stream:
        return file_digest(stream, "sha256").hexdigest().upper()

def extract(release, game):
    checks = dict(line.split(maxsplit=1)[::-1] for line in (release / "SHA256SUMS").read_text(encoding="utf-8-sig").splitlines() if line)
    for name, expected in checks.items():
        if (release / name).is_file():
            assert digest(release / name) == expected.upper(), name
    manifest_path = release / f"{game}-release-manifest.json"
    assert manifest_path.name in checks
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    archive = release / manifest["asset"]
    assert archive.name in checks and digest(archive) == manifest["sha256"].upper()
    with ZipFile(archive) as zip_file:
        installer = release / manifest["installer"]
        with zip_file.open(installer.name) as stream, installer.open("wb") as target:
            copyfileobj(stream, target, 1024 * 1024)
    assert digest(installer) == manifest["installer_sha256"].upper()
    with ZipFile(installer) as payload:
        data = payload.read(runtime)
    assert sha256(data).hexdigest().upper() == manifest["runtime_dll_sha256"].upper()
    dll = release / "Ages3ResT.dll"
    dll.write_bytes(data)
    print(release.name, "verified", archive.name, flush=True)
    return installer, dll

def prepare(game):
    _, dll020 = extract(build / "baseline" / (game + "020"), game)
    extract(build / "baseline" / game, game)
    stage = build / "controls" / game
    base = stage / "013" / "Ages3ResT.dll"
    control = stage / "020" / "Ages3ResT.dll"
    common = [sys.executable, str(rebuild), "--game", game, "--zig", str(zig)]
    if not base.exists():
        subprocess.run([*common, "--output", str(base)], cwd=root, check=True)
    if not control.exists():
        subprocess.run([*common, "--output", str(control), "--previous-dll", str(base),
                        "--save-dialogue-from-020", str(dll020), "--slot-chapter-names"], cwd=root, check=True)

if __name__ == "__main__":
    with ThreadPoolExecutor(max_workers=2) as workers:
        list(workers.map(prepare, ("pf", "pm")))
