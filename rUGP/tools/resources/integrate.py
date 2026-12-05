"""One explicit entry for image, CRmt, native-image and video test integration.

Phase one uses this command for isolated bundles. Player installer assembly is
a separate, subsequent consumer of its verified manifest, never an output scan.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path

from rUGP.tools.images.integrate_bundle import assemble as assemble_images, digest, locked_file
from rUGP.tools.images.integration_native import prepare_native_images
from rUGP.tools.resources.merge_records import OVERLAYS
from rUGP.tools.video.integration_contract import prepare_video_targets


SCHEMA = "photon-resource-integration/v1"


def assemble_resources(spec: dict, root: Path, output: Path, *, zig: Path | None = None,
                       source_root: Path | None = None, include_root: Path | None = None) -> dict:
    if spec.get("schema") != SCHEMA or spec.get("unresolved"):
        raise ValueError("unsupported resource contract or unresolved inputs")
    if output.exists():
        raise ValueError("resource output must be new")
    images = json.loads(locked_file(spec["images"], root))
    # Relative paths in the embedded image contract are relative to that file.
    # Native/video contracts retain the outer manifest's explicit root.
    image_root = (root / spec["images"]["path"]).resolve().parent
    videos, native = spec.get("videos", []), spec.get("native_images", [])
    expected = spec["required_resources"]
    actual = ["image:" + row["id"] for row in images["rows"]]
    actual += ["video:" + row["id"] for row in videos]
    actual += ["native-image:" + row["id"] for row in native]
    if len(set(actual)) != len(actual) or set(actual) != set(expected):
        raise ValueError("resource rows do not exactly cover the declared required resources")
    prepared, reports = [], []
    for raw, record, report in prepare_video_targets(videos, root):
        prepared.append(dict(game=report["game"], target=report["overlay_target"], raw_key=raw,
                             record=record, expected_previous=report["expected_previous"], report=report))
        reports.append(report)
    for source, (raw, record, report) in zip(native, prepare_native_images(native, root=root), strict=True):
        prepared.append(dict(game=report["game"], target=OVERLAYS[report["game"]], raw_key=raw,
                             record=record, expected_previous=source["expected_previous"], report=report))
        reports.append(report)
    for row in videos:
        base = next((item for item in images["baseline"]["files"]
                     if item["game"] == row["game"] and item["target"] == OVERLAYS[row["game"]]), None)
        if base is None or base["sha256"].lower() != row["baseline"]["sha256"].lower():
            raise ValueError("video and image contracts specify different baseline overlays")
    report = assemble_images(images, image_root, output, zig=zig, source_root=source_root,
                             include_root=include_root, additional_native=prepared)
    resource_report = dict(schema=SCHEMA, status="isolated_resource_test_bundle",
        contract_sha256=digest(json.dumps(spec, sort_keys=True, ensure_ascii=False).encode()),
        required_resources=expected, resources=reports, image_manifest="manifest.json",
        files=report["files"], runtime_builds=report["runtime_builds"], ruo=report["ruo"],
        installed=False, player_patch=False, native_display_verified=False)
    (output / "resource-manifest.json").write_text(json.dumps(resource_report, ensure_ascii=False, indent=2), encoding="utf-8")
    return resource_report


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--zig", type=Path)
    parser.add_argument("--source-root", type=Path)
    parser.add_argument("--include-root", type=Path)
    args = parser.parse_args()
    report = assemble_resources(json.loads(args.manifest.read_text(encoding="utf-8-sig")),
                                args.manifest.resolve().parent, args.output.resolve(), zig=args.zig,
                                source_root=args.source_root, include_root=args.include_root)
    print(json.dumps(dict(status=report["status"], required=len(report["required_resources"]),
                          files=len(report["files"]), player_patch=False)))


if __name__ == "__main__":
    main()
