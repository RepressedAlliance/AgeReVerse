"""Synchronize current player versions and links from docs/player/release-index.json."""

import argparse
from dataclasses import dataclass
from difflib import SequenceMatcher
from html import escape
import json
from pathlib import Path
import re
import sys
import tomllib
from urllib.parse import quote


ROOT = Path(__file__).resolve().parents[2]
INDEX = "docs/player/release-index.json"
BASE = "https://github.com/RepressedAlliance/AgeReVerse/releases"
SECTIONS = {"age2_player_packages": "AGE2", "photon_player_packages": "rUGP"}
PROJECT_NAMES = {"pf": "photonflowers", "pm": "photonmelodies"}
APP_LINK = re.compile(r"https://store\.steampowered\.com/app/(\d+)(?=[/)\"\s])")
HIDDEN = re.compile(r"<!--.*?-->|^ {0,3}(`{3,}|~{3,})[^\n]*\n.*?^ {0,3}\1[ \t]*$", re.M | re.S)
COMPONENT = re.compile(r"[A-Za-z0-9][A-Za-z0-9._+-]*")

# The download tables use different headings, labels and bolding in each locale.
# The Steam link in the first column identifies the game and stays in place.
DOWNLOAD_TABLES = {
    "docs/en/README.md": ("| Game | Version | Download |", "Download", "Notes", False),
    "docs/ja/README.md": ("| 作品 | バージョン | ダウンロード |", "ダウンロード", "更新内容", False),
    "docs/ru/README.md": ("| Игра | Версия | Скачать |", "Скачать", "Что нового", False),
    "docs/player/README.md": ("| 游戏 | 版本 | 下载 |", "下载汉化补丁", "发布说明", True),
    "docs/en/player-guide.md": (
        r"\| Game(?: / Steam title)? \| Version \| Download \|", "Download Chinese patch", "Release notes", True
    ),
    "docs/project/CHANGELOG.md": ("| 作品 / Game | 当前版本 / Version | 说明 / Notes |", "", "发布说明 / Release notes", True),
}


@dataclass(frozen=True)
class Release:
    game: str
    version: str
    tag: str
    asset: str
    name: str
    project: str
    app: str
    installer: str

    @property
    def download(self):
        return f"{BASE}/download/{self.tag}/{self.asset}"

    @property
    def notes(self):
        return f"{BASE}/tag/{self.tag}"

    @property
    def display(self):
        return f"{self.version}「{self.name}」" if self.name else self.version

    def link(self, label=None):
        return f"[{label or self.display}]({self.notes})"


def releases(document, root):
    if not isinstance(document, dict):
        raise ValueError(f"{INDEX}: expected a JSON object")
    by_game = {}
    tags, apps = set(), set()
    for section, engine in SECTIONS.items():
        items = document.get(section)
        if not isinstance(items, list) or not items:
            raise ValueError(f"{INDEX}: {section} must contain current packages")
        for index, info in enumerate(items):
            where = f"{INDEX}: {section}[{index}]"
            if not isinstance(info, dict):
                raise ValueError(f"{where}: expected a package object")
            game, version, tag, asset, url = (
                info.get(field) for field in ("game_id", "version", "release_tag", "asset_name", "asset_url")
            )
            if not all(isinstance(value, str) and value.strip() for value in (game, version, tag, asset, url)):
                raise ValueError(f"{where}: missing game_id, version, release_tag, asset_name or asset_url")
            if (not all(COMPONENT.fullmatch(value) for value in (game, tag, asset))
                    or not asset.lower().endswith(".zip")
                    or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9. +_-]*", version)):
                raise ValueError(f"{where}: invalid game ID, version, tag or ZIP filename")
            if url != f"{BASE}/download/{tag}/{asset}":
                raise ValueError(f"{where}: asset_url must match release_tag and asset_name")
            for field in ("checksum_url", "manifest_url"):
                if field in info and not re.fullmatch(re.escape(f"{BASE}/download/{tag}/") + COMPONENT.pattern,
                                                      str(info[field])):
                    raise ValueError(f"{where}: {field} must point to an attachment on {tag}")
            if game in by_game or tag in tags:
                raise ValueError(f"{where}: duplicate game ID or release tag")
            project = f"{engine}/games/{PROJECT_NAMES.get(game, game)}"
            manifest = tomllib.loads((root / project / "project.toml").read_text(encoding="utf-8"))
            app = str(manifest["steam_app_id"])
            if app in apps:
                raise ValueError(f"{where}: duplicate Steam App ID {app}")
            name = info.get("release_name", "")
            installer = info.get("installer_name", "")
            if not isinstance(name, str) or re.search(r"[\n\r\[\]|<>`*]", name):
                raise ValueError(f"{where}: invalid release_name")
            if not isinstance(installer, str) or (installer and (
                not COMPONENT.fullmatch(installer) or not installer.lower().endswith(".exe")
            )):
                raise ValueError(f"{where}: invalid installer_name")
            by_game[game] = Release(game, version, tag, asset, name, project, app, installer)
            tags.add(tag)
            apps.add(app)
    return by_game


def visible(text):
    return HIDDEN.sub(lambda match: re.sub(r"[^\n]", " ", match[0]), text)


class Document:
    def __init__(self, path, original):
        self.path = path
        self.newline = "\r\n" if "\r\n" in original and "\n" not in original.replace("\r\n", "") else "\n"
        self.original = original.replace("\r\n", "\n")
        self.text = self.original

    def fail(self, message, offset=0):
        line = self.text.count("\n", 0, offset) + 1
        raise ValueError(f"{self.path}:{line}: {message}")

    def edit(self, pattern, render, *, multiple=False):
        matches = list(re.finditer(pattern, visible(self.text), re.M))
        if not matches or (len(matches) != 1 and not multiple):
            self.fail(f"expected {'at least one' if multiple else 'one'} match for {pattern}")
        for match in reversed(matches):
            start, end = match.span()
            self.text = self.text[:start] + render(match) + self.text[end:]

    def field(self, before, after, value):
        self.edit(f"({before})[^\n]*?({after})", lambda match: match[1] + value + match[2])

    def markdown(self, header, packages, cells):
        seen = set()
        def table(match):
            rows = []
            offset = match.start(2)
            for line in self.text[match.start(2):match.end(2)].splitlines(keepends=True):
                app = APP_LINK.search(visible(line).split("|", 2)[1])
                if app is None or app[1] not in packages:
                    self.fail("current release row needs a Steam link for a game in the release index", offset)
                release = packages[app[1]]
                if release.game in seen:
                    self.fail(f"duplicate current release row for {release.game}", offset)
                seen.add(release.game)
                columns = cells(release)
                parts = line.rsplit("|", len(columns) + 1)
                if len(parts) != len(columns) + 2 or not parts[0].startswith("|"):
                    self.fail(f"missing version or link cells for {release.game}", offset)
                rows.append(parts[0] + "| " + " | ".join(columns) + " |" + parts[-1])
                offset += len(line)
            return match[1] + "".join(rows)
        self.edit(rf"(^(?:{header})\n^\|[ :|-]+\|\n)((?:^\|[^\n]*\|(?:\n|$))*)", table, multiple=True)
        self.require_rows(packages, seen)

    def require_rows(self, packages, seen):
        missing = {f"{p.game} ({p.version})" for p in packages.values() if p.game not in seen}
        if missing:
            self.fail("missing current release rows for " + ", ".join(sorted(missing)))

    def homepage(self, packages):
        seen = set()
        def table(match):
            def row(text, original, offset):
                cells = list(re.finditer(r"<td\b[^>]*>(.*?)</td>", text, re.S))
                app = APP_LINK.search(cells[0][1]) if cells else None
                if app is None and BASE not in original:  # Group labels and the external ATE patch
                    return original
                if app is None or app[1] not in packages or len(cells) != 3:
                    self.fail("current download row needs a Steam link, version and download cells", offset)
                release = packages[app[1]]
                if release.game in seen:
                    self.fail(f"duplicate current release row for {release.game}", offset)
                seen.add(release.game)
                return (original[:cells[1].start(1)] + f"<b>{escape(release.version)}</b>"
                        + original[cells[1].end(1):cells[2].start(1)]
                        + f'<b><a href="{release.download}">下载汉化补丁</a></b> · '
                        + f'<a href="{release.notes}">发布说明</a>' + original[cells[2].end(1):])
            parts = []
            previous = match.start()
            for item in re.finditer(r"<tr>.*?</tr>", match[0], re.S):
                start, end = (match.start() + position for position in item.span())
                parts.extend((self.text[previous:start], row(item[0], self.text[start:end], start)))
                previous = end
            return "".join(parts) + self.text[previous:match.end()]
        self.edit(r'^<table>\n  <tr><th width="48%">游戏</th>[^\n]*\n[\s\S]*?^</table>', table)
        self.require_rows(packages, seen)


def collect(document, root):
    games = releases(document, root)
    docs = {}

    def read(path):
        if path not in docs:
            docs[path] = Document(path, (root / path).read_bytes().decode("utf-8"))
        return docs[path]

    # Match rows by Steam App ID rather than by the release link being replaced.
    all_apps = {release.app: release for release in games.values()}
    read("README.md").homepage(all_apps)
    for path, (header, download, notes, bold) in DOWNLOAD_TABLES.items():
        def cells(release):
            version = f"**{release.version}**" if bold else release.version
            label = notes
            if release.game in PROJECT_NAMES:
                label = {"docs/player/README.md": "发布页", "docs/en/player-guide.md": "release"}.get(path, notes)
            link = release.link(label)
            if download:
                link = f"[{download}]({release.download}) · {link}"
            return version, link
        read(path).markdown(header if path == "docs/en/player-guide.md" else re.escape(header), all_apps, cells)

    for path, engine, heading in (
        ("AGE2/games/README.md", "AGE2", "| 游戏 | App ID | 主要文本 | 现行简体中文图片 | 玩家状态 |"),
        ("rUGP/games/README.md", "rUGP", "| 游戏 | App ID | 已审校文本 | 当前精确绑定 | 现行简体中文图片 | 玩家状态 |"),
        ("rUGP/README.md", "rUGP", "| 游戏 | 已审校文本 | 精确运行时绑定表 | 现行简体中文图片 | 玩家包 |"),
    ):
        apps = {app: p for app, p in all_apps.items() if p.project.startswith(engine + "/")}
        read(path).markdown(re.escape(heading), apps, lambda p: (p.link(),))

    for release in games.values():
        read(f"{release.project}/project.toml").field(r'^player_release_tag\s*=\s*"', '"', release.tag)
        project = read(f"{release.project}/README.md")
        if release.game in PROJECT_NAMES:
            project.edit(r"^- 当前版本 [^\n]+$", lambda _: f"- 当前版本 {release.link()}")
        elif release.game != "kiminozo":
            project.field(r"^- 当前玩家包：", r"；安装与恢复见", release.link())

    kiminozo = games["kiminozo"]
    if not kiminozo.installer:
        raise ValueError(f"{INDEX}: kiminozo needs installer_name for the installation guides")
    named = kiminozo.display
    installer = kiminozo.installer
    read("AGE2/games/kiminozo/README.md").field(r"^<strong>君望中文补丁 ", "</strong>", named)
    read("AGE2/games/kiminozo/README.md").field(r"^\*\*\[下载统一安装包\]\(", r"\)", kiminozo.download)
    read("AGE2/games/kiminozo/README.md").field(r"\[发布说明、校验值及适用版本\]\(", r"\)", kiminozo.notes)
    read("AGE2/games/kiminozo/README.md").field(r"解压运行 `", "`", installer)
    read("README.md").field(r"^- 安装：运行 `", "`", installer)
    read("README.md").field(r"^君望 ", r"承接木之 LE 汉化", named)
    read("README.md").field(r"\[君望正式版下载与安装\]\(", r"\)", kiminozo.notes)
    badge = ("君望", kiminozo.version + (f" {kiminozo.name}" if kiminozo.name else ""))
    read("README.md").edit(r'^  <img alt="君望 [^\n]+" src="https://img\.shields\.io/badge/[^\n]+$',
                           lambda _: f'  <img alt="{escape(" ".join(badge))}" src="https://img.shields.io/badge/'
                           f'{quote(badge[0])}-{quote(badge[1])}-d4232a?labelColor=141414">')

    for path, title, extract, execute in (
        ("docs/player/README.md", r"^\*\*《君望／愿此刻永恒／你所期望的永远》中文补丁 ", r"^3\. 解压 `", r"，运行 `"),
        ("docs/en/player-guide.md", r"^The unified \*\*", r"^3\. Extract `", r" and run `"),
    ):
        read(path).field(title, r"\*\*", named)
        read(path).field(extract, "`", kiminozo.asset)
        read(path).field(execute, "`", installer)

    for path, before, after, value in (
        ("docs/project/CHANGELOG.md", "^君望 ", "覆盖 EE", named),
        ("docs/project/CHANGELOG.md", r"^Kiminozo EE, optional community EER 1\.0 and AEC\+ are available in ", r"\. New text", kiminozo.version),
        ("docs/README.md", r"kiminozo/README\.md\)：", "与安装说明", named),
        ("AGE2/README.md", "君望已发布 ", "，采用独立", named),
        ("AGE2/README.md", r"^\| 君望及附加篇 [^\n]*\| ", r" \|$", kiminozo.link()),
        ("docs/research/repository-architecture.md", "已发布 ", "统一安装包", named),
        ("docs/player/game-names.md", "Steam 本篇，", "；可选社区", named),
        ("docs/player/game-names.md", "Steam 附加篇，由 ", " 统一安装器", kiminozo.version),
        ("docs/player/game-names.md", r"中文补丁统一为 ", "；普通 EE", kiminozo.link()),
        ("docs/project/ROADMAP.md", "available in unified ", r"\.$", named),
        ("docs/player/screenshots.md", r"^\*\*", r"\*\*支持 Steam 本篇 EE", named),
        ("docs/player/screenshots.md", r"^\[下载君望 ", r"\) · \[EE／可选 EER／AEC\+ 安装指南",
         f"{named}]({kiminozo.notes}"),
        ("docs/player/previews/kiminozo/README.md", r" · \[下载 ", r"\) · \[全部汉化效果展示",
         f"{named}]({kiminozo.notes}"),
        ("rUGP/games/photonflowers/README.md", "玩家请使用上面的 ", " 安装包", games["pf"].version),
        ("rUGP/games/photonmelodies/README.md", "^当前玩家包版本为 ", "，安装、恢复", games["pm"].version),
    ):
        read(path).field(before, after, value)
    pf, pm = games["pf"], games["pm"]
    same = pf.version == pm.version
    versions = pf.version if same else f"PF {pf.version} / PM {pm.version}"
    packages = f"Both games have separate {versions} packages" if same else f"PF has a {pf.version} package and PM has a {pm.version} package"
    read("rUGP/packaging/README.md").field("^## Current player releases: ", "$", versions)
    read("rUGP/packaging/README.md").field("^", "; see each release page", packages)
    return docs.values()


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    sys.stderr.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="report differences without writing")
    args = parser.parse_args()
    try:
        index = json.loads((ROOT / INDEX).read_text(encoding="utf-8"))
        # Render every file before making any changes. A broken table or index
        # entry prevents even otherwise valid changes from being written.
        docs = collect(index, ROOT)
    except (OSError, ValueError, KeyError) as exc:
        print(exc, file=sys.stderr)
        return 1
    changed = 0
    for doc in docs:
        if doc.original == doc.text:
            continue
        changed += 1
        if args.check:
            old, new = doc.original.splitlines(), doc.text.splitlines()
            for op, start, _, first, last in SequenceMatcher(None, old, new, autojunk=False).get_opcodes():
                if op != "equal":
                    for line_number, line in enumerate(new[first:last], start + 1):
                        print(f"{doc.path}:{line_number}: expected: {line}")
        else:
            (ROOT / doc.path).write_bytes(doc.text.replace("\n", doc.newline).encode("utf-8"))
            print(f"Updated {doc.path}")
    if args.check and changed:
        print("Run python .github/scripts/sync_player_releases.py to update these files.")
        return 1
    print(f"Current player releases are in sync ({len(docs)} files).")
    return 0


if __name__ == "__main__":
    sys.exit(main())
