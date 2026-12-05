"""Build and verify a PF/PM BETA 0.2.0 slot-title candidate from its release ZIP."""

from argparse import ArgumentParser
from hashlib import file_digest, sha256
import json
import os
from pathlib import Path
import shutil
import subprocess
from zipfile import ZipFile

from rUGP.packaging.build_player_exe import build


MANIFEST = "package_manifest.20260910.json"
SEAL = "package_seal.20260910.json"
DLL = "files/Ages3ResT.dll"
SOURCE = Path(__file__).parent / "windows/photon-beta-0.1.3/PhotonInstaller.cs"


def fingerprint(data):
    return {"bytes": len(data), "sha256": sha256(data).hexdigest().upper()}


def dump(value):
    return (json.dumps(value, ensure_ascii=False, indent=2) + "\n").encode("utf-8")


def file_sha(path):
    with path.open("rb") as stream:
        return file_digest(stream, "sha256").hexdigest().upper()


def prepare(archive, runtime, package, game, build_id):
    manifest = json.loads(archive.read(MANIFEST))
    seal = json.loads(archive.read(SEAL))
    row = next(x for x in manifest["files"] if x["target"] == "Ages3ResT.dll")
    baseline = fingerprint(archive.read(DLL))
    if manifest["game"].lower() != game or row["payload"] != {"path": DLL, **baseline}:
        raise ValueError("Wrong game or inconsistent baseline DLL declaration")
    candidate = fingerprint(runtime)
    if candidate == baseline:
        raise ValueError("Runtime did not change")
    known = {"exists": True, **baseline}
    if known not in row["accepted_bases"]:
        row["accepted_bases"].append(known)
    row["payload"].update(candidate)

    manifest.update(
        build_id=build_id,
        package_id=f"Photon-{game.upper()}-{build_id}",
        version="BETA 0.2.0",
    )
    manifest_bytes = dump(manifest)
    seal.update(package_id=manifest["package_id"],
                manifest={"path": MANIFEST, **fingerprint(manifest_bytes)})
    changes = {DLL: runtime, MANIFEST: manifest_bytes, SEAL: dump(seal)}
    for member in archive.infolist():
        item = Path(member.filename)
        if item.is_absolute() or item.drive or ".." in item.parts or member.is_dir():
            raise ValueError(f"Unexpected member in baseline package: {member.filename}")
        target = package / item
        target.parent.mkdir(parents=True, exist_ok=True)
        with target.open("xb") as out:
            if member.filename in changes:
                out.write(changes[member.filename])
            else:
                with archive.open(member) as source:
                    shutil.copyfileobj(source, out, 1024 * 1024)
    return changes, baseline, candidate


def compare_payload(archive, candidate, changes):
    with ZipFile(candidate) as built:
        if set(archive.namelist()) != set(built.namelist()):
            raise ValueError("Candidate member set changed")
        for record in archive.infolist():
            name = record.filename
            if name in changes:
                if built.read(name) != changes[name] or built.read(name) == archive.read(name):
                    raise ValueError(f"Unexpected candidate contents: {name}")
                continue
            with archive.open(name) as original, built.open(name) as new:
                if file_digest(original, "sha256").digest() != file_digest(new, "sha256").digest():
                    raise ValueError(f"Unrelated file changed: {name}")


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("--game", choices=("pf", "pm"), required=True)
    for name in ("release-zip", "runtime", "work", "output", "csc"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--build-id", required=True)
    args = parser.parse_args()
    args.work.mkdir(parents=True)
    baseline = args.work / "baseline.exe"
    candidate = args.work / args.output.name
    if args.output.exists():
        raise FileExistsError(args.output)
    with ZipFile(args.release_zip) as outer, baseline.open("xb") as out:
        exe, = [name for name in outer.namelist() if name.lower().endswith(".exe")]
        with outer.open(exe) as source:
            shutil.copyfileobj(source, out, 1024 * 1024)
    package = args.work / "package"
    with ZipFile(baseline) as archive:
        changes, old_runtime, new_runtime = prepare(
            archive, args.runtime.read_bytes(), package, args.game, args.build_id)
        receipt = build(package, candidate, args.work / "build", args.csc, source=SOURCE)
        compare_payload(archive, candidate, changes)

    verify = args.work / "verify.json"
    environment = os.environ.copy()
    environment["TEMP"] = environment["TMP"] = str(args.work.resolve())
    result = subprocess.run([str(candidate.resolve()), "--verify", str(verify.resolve())],
                            env=environment, creationflags=subprocess.CREATE_NO_WINDOW, timeout=300)
    if result.returncode or not json.loads(verify.read_text(encoding="utf-8-sig"))["verified"]:
        raise RuntimeError(verify.read_text(encoding="utf-8-sig"))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with candidate.open("rb") as source, args.output.open("xb") as out:
        shutil.copyfileobj(source, out, 1024 * 1024)
    if file_sha(args.output) != receipt["sha256"]:
        raise ValueError("Delivered candidate SHA-256 mismatch")
    report = dict(receipt, game=args.game, build_id=args.build_id, verified=True,
                  baseline_runtime=old_runtime, candidate_runtime=new_runtime,
                  baseline_installer_sha256=file_sha(baseline), changed_members=sorted(changes),
                  all_other_payload_members_sha256_equal=True)
    (args.output.parent / "封包与离线验证.json").write_bytes(dump(report))


if __name__ == "__main__":
    main()
