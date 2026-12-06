"""Rasterize a local notice template without using the player's Chrome profile."""

import subprocess
from pathlib import Path
from tempfile import TemporaryDirectory

from PIL import Image


def font_face(family: str, weight: int, path: Path) -> str:
    uri = path.resolve(strict=True).as_uri()
    return f'@font-face{{font-family:{family};src:url("{uri}");font-weight:{weight}}}'


def screenshot_notice(chrome: Path, html: str, size: tuple[int, int], mode: str,
                      *, local_background: bool = False) -> Image.Image:
    chrome = chrome.resolve(strict=True)
    width, height = size
    with TemporaryDirectory(prefix="notice-render-") as directory:
        work = Path(directory)
        page = work / "notice.html"
        page.write_text(html, encoding="utf-8")
        screenshot = work / "notice.png"
        command = [
            str(chrome), "--headless=new", "--disable-gpu", "--hide-scrollbars",
            "--force-device-scale-factor=2", f"--window-size={width},{height}",
            "--virtual-time-budget=8000", f"--user-data-dir={work / 'profile'}",
            f"--screenshot={screenshot}",
        ]
        if local_background:
            command.append("--allow-file-access-from-files")
        completed = subprocess.run([*command, page.as_uri()], capture_output=True, timeout=120)
        if completed.returncode or not screenshot.is_file():
            detail = completed.stderr.decode("utf-8", errors="replace")
            raise RuntimeError(f"Chrome screenshot failed ({completed.returncode}): {detail}")
        with Image.open(screenshot) as image:
            if image.size != (2 * width, 2 * height):
                raise ValueError(f"Unexpected Chrome screenshot size: {image.size}")
            return image.convert(mode).resize(size, Image.Resampling.LANCZOS)
