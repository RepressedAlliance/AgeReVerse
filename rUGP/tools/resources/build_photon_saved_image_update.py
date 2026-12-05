"""Build the Photon old-save image update for the existing player packager."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
import subprocess
import sys

from rUGP.tools.images.integrate_bundle import digest
from rUGP.tools.images.register_installed_locale_peers import prepare, write_json


RUNTIME = Path(__file__).resolve().parents[2] / "runtime"


def build(game: str, installed: Path, generated: Path, census: Path, output: Path, zig: Path,
          *, speaker_colors: bool, saves: Path | None = None) -> dict:
    output.mkdir(exist_ok=False)
    if game == "pm":
        from rUGP.tools.images.register_pm_tutorial_saved_images import register
        tutorial = output / "tutorial"
        register(installed, generated, tutorial)
        generated = tutorial / "generated"
    staged = output / "images"
    image_receipt = prepare(census, game, installed, generated, staged, saves=saves)
    binary = staged / "files" / game / "Ages3ResT.dll"
    binary.parent.mkdir(parents=True, exist_ok=True)
    receipt_path = output / "runtime-build.json"
    command = [sys.executable, str(RUNTIME / "build.py"), "--game", game, "--zig", str(zig),
               "--generated-root", str(staged / "generated"), "--output", str(binary),
               "--manifest", str(receipt_path), "--authorize-pinned-build"]
    if speaker_colors:
        command.append("--speaker-color-candidate")
    subprocess.run(command, check=True, capture_output=True, text=True)
    receipt = json.loads(receipt_path.read_bytes())
    sha256 = digest(binary.read_bytes())
    if (sha256 != receipt["output"]["sha256"].lower()
            or "-DPHOTON_V6_NATIVE_DIAGNOSTIC_TRACE=1" in receipt["compile"]["flags"]):
        raise ValueError("Player runtime differs from the build receipt")
    files = [*image_receipt["files"], {"game": game, "path": binary.name, "sha256": sha256}]
    manifest = {"schema": "photon-resource-integration/v1", "status": "isolated_resource_test_bundle",
                "files": files, "image_routes": "peer-bindings.json", "player_patch": False,
                "runtime_sha256": sha256, "native_display_verified": False}
    write_json(staged / "resource-manifest.json", manifest)
    return manifest


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", choices=("pf", "pm"), required=True)
    for name in ("installed", "generated", "census", "output", "zig"):
        parser.add_argument("--" + name, type=Path, required=True)
    parser.add_argument("--speaker-colors", action="store_true")
    parser.add_argument("--saves", type=Path, help="read-only directory of ordinary Photon save samples")
    args = parser.parse_args()
    result = build(args.game, args.installed.resolve(strict=True), args.generated.resolve(strict=True),
                   args.census.resolve(strict=True), args.output.resolve(), args.zig.resolve(strict=True),
                   speaker_colors=args.speaker_colors, saves=args.saves)
    print(json.dumps({"game": args.game, "runtime": result["runtime_sha256"],
                      "resource_files": len(result["files"])}))


if __name__ == "__main__":
    main()
