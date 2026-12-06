"""Freeze explicit effective headers and their exact actual package PNGs.

This inventories inputs, not adoption decisions or evidence of native display.
It does not choose artwork by dates, classification, or visual similarity.
"""
from __future__ import annotations

import argparse
import json
from pathlib import Path

from rUGP.tools.images.integrate_bundle import digest, effective_header, png_info, table_rows


def freeze(baseline_id: str, generated_roots: dict[str, Path],
           asset_roots: dict[str, list[Path]]) -> dict:
    if not baseline_id or not generated_roots:
        raise ValueError("a named baseline and explicit generated roots are required")
    headers, files = {}, {}
    for game, folder in generated_roots.items():
        if game not in ("pf", "pm") or not asset_roots.get(game):
            raise ValueError("each build needs explicit actual package asset roots")
        headers[game] = []
        texts = {}
        for path in sorted(folder.glob("*.h")):
            data = path.read_bytes()
            headers[game].append(dict(path=str(path.resolve()), target=path.name, sha256=digest(data)))
            texts[path.name] = effective_header(data.decode("utf-8-sig"), game)
        entries = table_rows(texts[f"photon_v6_{game}_exact_rgba_table.generated.h"], game)
        entries += [r for r in table_rows(texts["photon_v6_special57_table.generated.h"], "special") if r["game"] == game]
        for row in entries:
            key = game, row["path"]
            matches = []
            for root in asset_roots[game]:
                source = root / row["path"]
                if source.is_file():
                    data = source.read_bytes()
                    if (digest(data) == row["png_sha256"]
                            and png_info(data) == (row["size"], row["rgba_sha256"])):
                        matches.append(source)
            if not matches:
                raise ValueError(f"no exact actual package PNG for {key}")
            item = dict(game=game, target=row["path"], path=str(matches[0].resolve()), sha256=row["png_sha256"])
            if key in files and files[key]["sha256"] != item["sha256"]:
                raise ValueError(f"conflicting effective target: {key}")
            files[key] = item
    return dict(id=baseline_id, generated=headers, files=[files[k] for k in sorted(files)])


def parse_root(value: str) -> tuple[str, Path]:
    game, path = value.split("=", 1)
    if game not in ("pf", "pm"):
        raise argparse.ArgumentTypeError("root must use pf=<path> or pm=<path>")
    return game, Path(path).resolve(strict=True)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--id", required=True)
    parser.add_argument("--generated-root", action="append", type=parse_root, required=True)
    parser.add_argument("--asset-root", action="append", type=parse_root, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    generated, assets = {}, {}
    for game, path in args.generated_root:
        if game in generated:
            raise ValueError("each game must have exactly one generated root")
        generated[game] = path
    for game, path in args.asset_root:
        assets.setdefault(game, []).append(path)
    baseline = freeze(args.id, generated, assets)
    with args.output.open("x", encoding="utf-8") as stream:
        json.dump(baseline, stream, ensure_ascii=False, indent=2)
    print(json.dumps(dict(files=len(baseline["files"]), games=sorted(generated))))


if __name__ == "__main__":
    main()
