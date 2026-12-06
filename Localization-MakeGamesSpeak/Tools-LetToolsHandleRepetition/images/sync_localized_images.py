#!/usr/bin/env python3
"""Import one game's reviewed Chinese image ZIP or verify an existing import."""

from __future__ import annotations

import argparse
import csv
import hashlib
import io
import re
from pathlib import Path, PurePosixPath
from tempfile import NamedTemporaryFile
from zipfile import BadZipFile, ZipFile


ROOT = Path(__file__).resolve().parents[3]
GAMES = {
    "tda00": ("AGE2", "TDA00"),
    "tda01": ("AGE2", "TDA01"),
    "tda02": ("AGE2", "TDA02"),
    "tda03": ("AGE2", "TDA03"),
    "imperial-capital-burns": ("AGE2", "TM"),
    "photonflowers": ("rUGP", "PF"),
    "photonmelodies": ("rUGP", "PM"),
}
IMAGE_ROOTS = {game: f"{engine}/games/{game}/images/zh-Hans" for game, (engine, _) in GAMES.items()}
FORMATS = {".png": "PNG", ".webp": "WEBP", ".jpg": "JPEG", ".jpeg": "JPEG", ".avif": "AVIF"}
MAX_FILE_BYTES = 10 * 1024 * 1024
INDEX = "images-index.csv"
FIELDS = ["游戏内路径", "SHA-256", "宽", "高", "类别", "仓库来源记录"]
SHA256 = re.compile("[a-fA-F0-9]{64}")
RESERVED = re.compile(r"(?i)(?:CON|PRN|AUX|NUL|COM[1-9¹²³]|LPT[1-9¹²³])(?:\.|$)")


def image_scope(relative: str) -> str | None:
    return next((scope for scope in IMAGE_ROOTS.values() if relative.startswith(scope + "/")), None)


def game_prefix(game: str) -> str:
    return "assets" if GAMES[game][0] == "AGE2" else "PhotonR2Assets"


def safe_member_path(name: str) -> bool:
    return all(
        part not in ("", ".", "..")
        and not part.endswith((".", " "))
        and not re.search(r'[<>:"\\|?*\x00-\x1f\x7f]', part)
        and not RESERVED.match(part)
        for part in name.split("/")
    )


def parse_index(raw: bytes, prefix: str) -> dict[str, list[str]]:
    content = csv.reader(io.StringIO(raw.decode("utf-8-sig"), newline=""), strict=True)
    if next(content, []) != FIELDS:
        raise ValueError("unexpected image index columns")
    rows = {}
    seen = set()
    directories = {}
    for line, row in enumerate(content, 2):
        if len(row) != len(FIELDS):
            raise ValueError(f"index row {line}: expected {len(FIELDS)} fields")
        name, digest, width, height, _, _ = row
        if (
            not name.startswith(prefix + "/")
            or not safe_member_path(name)
            or PurePosixPath(name).suffix.casefold() not in FORMATS
        ):
            raise ValueError(f"index row {line}: invalid image path: {name!r}")
        if name.casefold() in seen:
            raise ValueError(f"index row {line}: duplicate image path: {name!r}")
        for parent in PurePosixPath(name).parents:
            directory = parent.as_posix()
            if directories.setdefault(directory.casefold(), directory) != directory:
                raise ValueError(f"index row {line}: inconsistent directory case: {name!r}")
        if not SHA256.fullmatch(digest):
            raise ValueError(f"index row {line}: invalid SHA-256: {name}")
        if not all(re.fullmatch(r"[1-9][0-9]{0,8}", value) for value in (width, height)):
            raise ValueError(f"index row {line}: invalid dimensions: {name}")
        seen.add(name.casefold())
        rows[name] = row
    if not rows:
        raise ValueError("image index is empty")
    if collisions := seen.intersection(directories):
        raise ValueError(f"image path also used as a directory: {min(collisions)}")
    return rows


def verify_image(data: bytes, row: list[str]) -> None:
    from PIL import Image

    name, digest, width, height, _, _ = row
    if len(data) > MAX_FILE_BYTES:
        raise ValueError(f"{name}: exceeds 10 MiB")
    if hashlib.sha256(data).hexdigest() != digest.lower():
        raise ValueError(f"{name}: SHA-256 mismatch")
    try:
        with Image.open(io.BytesIO(data)) as image:
            expected_format = FORMATS[PurePosixPath(name).suffix.casefold()]
            if image.format != expected_format:
                raise ValueError(f"expected {expected_format} data, found {image.format}")
            if image.size != (int(width), int(height)):
                raise ValueError(f"dimensions differ from index: {image.size[0]}x{image.size[1]}")
            image.verify()
    except (OSError, SyntaxError, ValueError, Image.DecompressionBombError) as exc:
        raise ValueError(f"{name}: invalid image: {exc}") from exc


def destination(root: Path, name: str) -> Path:
    path = root / name
    if path.resolve() != path:
        raise ValueError(f"symbolic link or redirected path: {name}")
    return path


def bounded_read(path: Path) -> bytes:
    with path.open("rb") as source:
        return source.read(MAX_FILE_BYTES + 1)


def check_indexed_images(root: Path, files: set[str], errors: list[str]) -> None:
    for game, scope in IMAGE_ROOTS.items():
        index = f"{scope}/{INDEX}"
        images = {
            name for name in files
            if name.startswith(scope + "/") and PurePosixPath(name).suffix.casefold() in FORMATS
        }
        if not images and index not in files:
            continue
        if index not in files:
            errors.append(f"{index}: missing index for {len(images)} image(s)")
            continue
        try:
            rows = parse_index(bounded_read(destination(root, index)), f"{scope}/{game_prefix(game)}")
        except (OSError, ValueError, csv.Error) as exc:
            errors.append(f"{index}: {exc}")
            continue
        for name in sorted(images - rows.keys()):
            errors.append(f"{name}: missing from {index}")
        for name in sorted(rows.keys() - images):
            errors.append(f"{index}: indexed image missing: {name}")
        for name in sorted(images & rows.keys()):
            try:
                verify_image(bounded_read(destination(root, name)), rows[name])
            except (OSError, ValueError) as exc:
                errors.append(str(exc))


def metadata(game: str, package: ZipFile, rows: dict[str, list[str]], digest: str) -> dict[str, bytes]:
    scope = IMAGE_ROOTS[game]
    source = package.read("README.txt").decode("utf-8-sig")
    code = GAMES[game][1]
    match = re.match(
        r"([^\r\n]+)（" + code + r"）简体中文图片包\r?\n对应补丁版本：(BETA \d+\.\d+\.\d+)\r?\n",
        source,
    )
    if not match:
        raise ValueError(f"README.txt does not identify a {code} image package and version")
    title, version = match.groups()
    archive_name = f"{code}-CN-Images-{version.replace(' ', '-')}.zip"
    table = io.StringIO(newline="")
    writer = csv.writer(table, lineterminator="\n")
    writer.writerow(FIELDS)
    writer.writerows([f"{scope}/{name}", *row[1:]] for name, row in rows.items())
    readme = f"""# {title}简体中文图片

本目录收录 {version} 中文补丁中的 {len(rows):,} 张汉化图。导入自 `{archive_name}`，图片逐字节保留游戏使用的编码。来源包 SHA-256 为 `{digest}`。

在 GitHub 打开[图片索引]({INDEX})搜索路径或类别，再到 [{game_prefix(game)}/]({game_prefix(game)}/) 打开单张图。文件页的 **History** 可查看修改历史。索引沿用图片包列名，「游戏内路径」列在仓库中记完整仓库相对路径。去掉本目录前缀即为补丁内路径。

提交换图 PR 时，写清索引路径、修改原因和所用字体（或注明未改字），附修改前后对照，并同步更新索引的 SHA-256。保留资源的路径、格式及尺寸。批量更新见[图片同步工具](../../../../../Localization-MakeGamesSpeak/Tools-LetToolsHandleRepetition/images/sync-localized-images.md)。

原作与派生素材的相关权利归原权利人。本目录仅供非商业汉化研究、版本对照与修订使用，收录汉化图，排除日文原图。游玩请使用[对应作品的补丁](../../../../../docs/player/README.md)。
"""
    return {f"{scope}/{INDEX}": table.getvalue().encode(), f"{scope}/README.md": readme.encode()}


def write_replacement(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    with NamedTemporaryFile(dir=path.parent, delete=False) as output:
        staged = Path(output.name)
        try:
            output.write(data)
        except OSError:
            output.close()
            staged.unlink()
            raise
    try:
        staged.replace(path)
    finally:
        staged.unlink(missing_ok=True)


def sync(root: Path, game: str, archive: Path, expected_digest: str | None, apply: bool) -> tuple[int, int]:
    scope = IMAGE_ROOTS[game]
    with archive.open("rb") as source:
        archive_digest = hashlib.file_digest(source, "sha256").hexdigest()
        if expected_digest is not None and archive_digest != expected_digest.lower():
            raise ValueError("source ZIP SHA-256 differs from the approved package")
        source.seek(0)
        with ZipFile(source) as package:
            entries = [info for info in package.infolist() if not info.is_dir()]
            names = {info.filename for info in entries}
            if len(names) != len(entries):
                raise ValueError("duplicate member in the source ZIP")
            for info in entries:
                if info.file_size > MAX_FILE_BYTES:
                    raise ValueError(f"ZIP member exceeds 10 MiB: {info.filename}")
            rows = parse_index(package.read(INDEX), game_prefix(game))
            if names != rows.keys() | {INDEX, "README.txt"}:
                raise ValueError("ZIP members differ from the image index and the two metadata files")
            extra = metadata(game, package, rows, archive_digest)
            expected = set(extra) | {f"{scope}/{name}" for name in rows}
            folder = destination(root, scope)
            stale = sorted(
                path.relative_to(root).as_posix()
                for path in folder.rglob("*")
                if (path.is_file() or path.is_symlink() or path.is_junction())
                and path.relative_to(root).as_posix() not in expected
            )
            if stale:
                raise ValueError(f"files outside the incoming inventory require review: {', '.join(stale)}")
            changed = []
            # Check the entire archive before making any changes.
            for name, row in rows.items():
                target = destination(root, f"{scope}/{name}")
                data = package.read(name)
                verify_image(data, row)
                if not target.is_file() or bounded_read(target) != data:
                    changed.append(name)
            altered_metadata = {
                path: data for name, data in extra.items()
                if not (path := destination(root, name)).is_file() or bounded_read(path) != data
            }
            if apply:
                for name in changed:
                    write_replacement(root / scope / name, package.read(name))
                for path, data in altered_metadata.items():
                    write_replacement(path, data)
            elif changed or altered_metadata:
                raise ValueError(
                    f"{len(changed)} image(s) and {len(altered_metadata)} metadata file(s) differ. "
                    "Review the source and use --apply to synchronize."
                )
    return len(rows), len(changed) + len(altered_metadata)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--game", required=True, choices=GAMES)
    parser.add_argument("--archive", required=True, type=Path, help="reviewed CN-Images ZIP")
    parser.add_argument("--archive-sha256", help="expected SHA-256 of the reviewed ZIP")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true", help="compare against the ZIP without writing (default)")
    mode.add_argument("--apply", action="store_true", help="import changed images and regenerate metadata")
    args = parser.parse_args()
    if args.archive_sha256 and not SHA256.fullmatch(args.archive_sha256):
        parser.error("--archive-sha256 must have 64 hexadecimal digits")
    try:
        count, changed = sync(ROOT, args.game, args.archive, args.archive_sha256, args.apply)
    except (OSError, KeyError, ValueError, csv.Error, BadZipFile) as exc:
        parser.exit(1, f"{args.game}: {exc}\n")
    print(f"{args.game}: {count} image(s) verified against the source ZIP. Files written: {changed}.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
