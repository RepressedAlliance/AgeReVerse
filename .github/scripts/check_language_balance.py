"""Approximate GitHub's language statistics and keep C as the leading language.

GitHub uses Linguist to count the bytes of each language in the default
branch.  This script applies the subset of Linguist rules that matter for this
repository: programming and markup languages count, data and prose do not;
root ``docs/``, ``.github/``, third-party and similar paths are excluded; and
``linguist-generated``, ``linguist-vendored``, ``linguist-documentation`` and
``linguist-detectable`` attributes are honoured.  It is an approximation, so
compare it with ``gh api repos/<owner>/<repo>/languages`` after a release.

Exit status: 0 when C leads (a warning is printed when the lead over the next
language is below ``--min-lead``), 1 when another language has at least as
many bytes as C, 2 for usage or Git errors.  ``--report-only`` always exits 0
after printing the result.
"""
from __future__ import annotations

import argparse
import os
from pathlib import PurePosixPath
import re
import subprocess
import sys
from typing import NamedTuple


TARGET = "C"
DEFAULT_MIN_LEAD = 100_000

# Extension -> language.  Only programming and markup languages are listed:
# Linguist leaves data (JSON, YAML, CSV, TSV, TOML, XML, INI, SVG, Diff) and
# prose (Markdown, Text) out of the statistics.  Assembly dialects are shown
# under their "Assembly" group.
EXTENSIONS = {
    ".py": "Python", ".pyw": "Python", ".pyi": "Python",
    ".c": "C", ".h": "C",
    ".cpp": "C++", ".cc": "C++", ".cxx": "C++", ".hpp": "C++", ".hh": "C++", ".hxx": "C++",
    ".m": "Objective-C", ".mm": "Objective-C++",
    ".cs": "C#",
    ".ps1": "PowerShell", ".psm1": "PowerShell", ".psd1": "PowerShell",
    ".js": "JavaScript", ".cjs": "JavaScript", ".mjs": "JavaScript", ".jsx": "JavaScript",
    ".ts": "TypeScript", ".mts": "TypeScript", ".cts": "TypeScript", ".tsx": "TSX",
    ".s": "Assembly", ".asm": "Assembly", ".nasm": "Assembly",
    ".bat": "Batchfile", ".cmd": "Batchfile",
    ".sh": "Shell", ".bash": "Shell", ".zsh": "Shell",
    ".html": "HTML", ".htm": "HTML", ".xhtml": "HTML",
    ".css": "CSS", ".scss": "SCSS", ".sass": "Sass", ".less": "Less",
    ".ipynb": "Jupyter Notebook",
    ".tex": "TeX",
    ".lua": "Lua", ".rb": "Ruby", ".pl": "Perl", ".php": "PHP",
    ".java": "Java", ".kt": "Kotlin", ".go": "Go", ".rs": "Rust", ".zig": "Zig",
    ".swift": "Swift", ".vbs": "VBScript", ".nsi": "NSIS", ".iss": "Inno Setup",
    ".vue": "Vue",
}
FILENAMES = {"Makefile": "Makefile", "makefile": "Makefile", "Dockerfile": "Dockerfile",
             "CMakeLists.txt": "CMake"}
SHEBANGS = (
    (re.compile(r"\bpython[0-9.]*\b"), "Python"),
    (re.compile(r"\b(?:ba|z)?sh\b"), "Shell"),
    (re.compile(r"\bnode\b"), "JavaScript"),
    (re.compile(r"\bpwsh\b"), "PowerShell"),
)

# From Linguist's documentation.yml and vendor.yml (only rules that can apply
# to this repository; anchored rules match at the repository root only).
EXCLUDED_PATHS = tuple(re.compile(pattern) for pattern in (
    r"^[Dd]ocs?/", r"(^|/)[Dd]ocumentation/", r"(^|/)[Gg]roovydoc/", r"(^|/)[Jj]avadoc/",
    r"^[Mm]an/", r"^[Ee]xamples/", r"^[Dd]emos?/", r"(^|/)inst/doc/", r"^[Ss]amples?/",
    r"(^|/)\.github/", r"(3rd|[Tt]hird)[-_]?[Pp]arty/", r"(^|/)vendors?/", r"(^|/)[Vv]+endor/",
    r"(^|/)[Ee]xtern(als?)?/", r"^deps/", r"^[Dd]ependencies/", r"(^|/)node_modules/",
    r"(^|/)dist/", r"(^|/)cache/", r"(^|/)[Tt]ests?/fixtures/", r"(^|/)[Ss]pecs?/fixtures/",
    r"(^|/)testdata/", r"^debian/",
))

# Linguist's heuristics for ``.h``: Objective-C first, then C++, else C.
OBJC_HEADER = re.compile(
    r"^\s*(@(interface|class|protocol|property|end|synchronised|selector|implementation)\b"
    r"|#import\s+.+\.h[\">])", re.MULTILINE)
CPP_HEADER = re.compile(
    r"^\s*#\s*include <(cstdint|string|vector|map|list|array|bitset|queue|stack|forward_list"
    r"|unordered_map|unordered_set|(i|o|io)stream)>"
    r"|^\s*template\s*<|^[ \t]*(try|constexpr)\b|^[ \t]*catch\s*\("
    r"|^[ \t]*(class|(using[ \t]+)?namespace)\s+\w+|^[ \t]*(private|public|protected):$"
    r"|std::\w+", re.MULTILINE)
ATTRIBUTES = ("linguist-generated", "linguist-vendored", "linguist-documentation",
              "linguist-detectable", "linguist-language")


class Blob(NamedTuple):
    path: str
    object_id: str
    size: int


def git(root: str, *args: str, data: bytes | None = None) -> bytes:
    completed = subprocess.run(
        ["git", "-C", root, *args], input=data, capture_output=True, check=False)
    if completed.returncode:
        message = completed.stderr.decode("utf-8", "replace").strip()
        raise RuntimeError(f"git {' '.join(args)} failed: {message}")
    return completed.stdout


def list_blobs(root: str, rev: str) -> list[Blob]:
    blobs = []
    for entry in git(root, "ls-tree", "-r", "-l", "-z", rev).split(b"\0"):
        if not entry:
            continue
        meta, path = entry.split(b"\t", 1)
        mode, kind, object_id, size = meta.split()
        if kind != b"blob" or mode == b"120000":  # Linguist skips symbolic links.
            continue
        blobs.append(Blob(path.decode("utf-8"), object_id.decode("ascii"), int(size)))
    return blobs


def read_attributes(root: str, rev: str, paths: list[str]) -> dict[str, dict[str, str]]:
    data = b"".join(path.encode("utf-8") + b"\0" for path in paths)
    try:
        output = git(root, "check-attr", f"--source={rev}", "-z", "--stdin", *ATTRIBUTES, data=data)
    except RuntimeError:  # Git older than 2.40: fall back to the work tree's attributes.
        output = git(root, "check-attr", "-z", "--stdin", *ATTRIBUTES, data=data)
    fields = output.split(b"\0")
    result: dict[str, dict[str, str]] = {}
    for index in range(0, len(fields) - 2, 3):
        path, name, value = (field.decode("utf-8") for field in fields[index:index + 3])
        result.setdefault(path, {})[name] = value
    return result


def read_heads(root: str, blobs: list[Blob]) -> dict[str, bytes]:
    """Return each blob's content (for heuristics); objects are read in one batch."""
    if not blobs:
        return {}
    request = b"".join(blob.object_id.encode("ascii") + b"\n" for blob in blobs)
    output = git(root, "cat-file", "--batch", data=request)
    contents: dict[str, bytes] = {}
    position = 0
    for blob in blobs:
        header_end = output.index(b"\n", position)
        size = int(output[position:header_end].split()[2])
        start = header_end + 1
        contents[blob.object_id] = output[start:start + size]
        position = start + size + 1
    return contents


def flag(value: str | None) -> bool | None:
    if value in ("set", "true"):
        return True
    if value in ("unset", "false"):
        return False
    return None


def language_for(blob: Blob, content: bytes | None) -> str | None:
    name = PurePosixPath(blob.path).name
    if name in FILENAMES:
        return FILENAMES[name]
    suffix = PurePosixPath(blob.path).suffix.lower()
    if suffix:
        language = EXTENSIONS.get(suffix)
        if language == "C" and suffix == ".h" and content is not None:
            text = content.decode("utf-8", "replace")
            if OBJC_HEADER.search(text):
                return "Objective-C"
            if CPP_HEADER.search(text):
                return "C++"
        return language
    if content and content.startswith(b"#!"):
        first = content.split(b"\n", 1)[0].decode("utf-8", "replace")
        for pattern, language in SHEBANGS:
            if pattern.search(first):
                return language
    return None


def is_generated(blob: Blob, content: bytes) -> bool:
    suffix = PurePosixPath(blob.path).suffix.lower()
    first = content.split(b"\n", 1)[0]
    if suffix in (".js", ".cjs", ".mjs") and first.startswith(b"// Generated by"):
        return True
    if suffix in (".js", ".css"):  # Linguist treats long average lines as minified.
        lines = content.split(b"\n")
        if lines and sum(len(line) for line in lines) / len(lines) > 110:
            return True
    return False


def language_bytes(root: str, rev: str) -> dict[str, int]:
    blobs = list_blobs(root, rev)
    attributes = read_attributes(root, rev, [blob.path for blob in blobs])
    candidates = []
    for blob in blobs:
        attrs = attributes.get(blob.path, {})
        suffix = PurePosixPath(blob.path).suffix.lower()
        if (suffix in EXTENSIONS or PurePosixPath(blob.path).name in FILENAMES
                or not suffix or attrs.get("linguist-language") not in (None, "unspecified")):
            candidates.append(blob)
    contents = read_heads(root, candidates)
    totals: dict[str, int] = {}
    for blob in candidates:
        attrs = attributes.get(blob.path, {})
        content = contents[blob.object_id]
        if b"\0" in content[:8000]:  # binary
            continue
        if flag(attrs.get("linguist-generated")) or (
                flag(attrs.get("linguist-generated")) is None and is_generated(blob, content)):
            continue
        path_excluded = any(pattern.search(blob.path) for pattern in EXCLUDED_PATHS)
        vendored = flag(attrs.get("linguist-vendored"))
        documentation = flag(attrs.get("linguist-documentation"))
        if vendored or documentation:
            continue
        if path_excluded and vendored is None and documentation is None:
            continue
        override = attrs.get("linguist-language")
        language = (override if override not in (None, "unspecified", "set", "unset")
                    else language_for(blob, content))
        if language is None:
            continue
        if flag(attrs.get("linguist-detectable")) is False:
            continue
        totals[language] = totals.get(language, 0) + blob.size
    return totals


def verdict(totals: dict[str, int], min_lead: int) -> tuple[int, str]:
    target = totals.get(TARGET, 0)
    rivals = sorted(((size, name) for name, size in totals.items() if name != TARGET), reverse=True)
    if not rivals:
        return 0, f"{TARGET} is the only counted language."
    size, name = rivals[0]
    lead = target - size
    if lead <= 0:
        return 1, (f"FAIL: {name} has {size:,} bytes, {TARGET} has {target:,}; "
                   f"{TARGET} must stay the leading language.")
    if lead < min_lead:
        return 0, (f"WARNING: {TARGET} leads {name} by only {lead:,} bytes "
                   f"(below {min_lead:,}). See docs/research/repository-architecture.md.")
    return 0, f"OK: {TARGET} leads {name} by {lead:,} bytes."


def table(totals: dict[str, int], base: dict[str, int] | None = None) -> str:
    total = sum(totals.values()) or 1
    names = sorted(set(totals) | set(base or {}), key=lambda name: (-totals.get(name, 0), name))
    header = "| Language | Bytes | Share |" + (" Change |" if base is not None else "")
    rule = "| --- | ---: | ---: |" + (" ---: |" if base is not None else "")
    rows = [header, rule]
    for name in names:
        size = totals.get(name, 0)
        row = f"| {name} | {size:,} | {100 * size / total:.1f}% |"
        if base is not None:
            row += f" {size - base.get(name, 0):+,} |"
        rows.append(row)
    return "\n".join(rows)


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.split("\n", 1)[0])
    parser.add_argument("--repo", default=".", help="Git repository root (default: current directory)")
    parser.add_argument("--rev", default="HEAD",
                        help="commit or tree to measure; use $(git write-tree) for staged changes")
    parser.add_argument("--base", default=os.environ.get("QUALITY_BASE", ""),
                        help="optional commit to compare against (default: $QUALITY_BASE)")
    parser.add_argument("--min-lead", type=int, default=DEFAULT_MIN_LEAD,
                        help=f"warn when C leads by fewer bytes (default: {DEFAULT_MIN_LEAD:,})")
    parser.add_argument("--report-only", action="store_true",
                        help="print the result but always exit 0")
    args = parser.parse_args(argv)
    try:
        totals = language_bytes(args.repo, args.rev)
        base = None
        if re.fullmatch(r"[0-9a-f]{40}", args.base or "") and set(args.base) != {"0"}:
            try:
                base = language_bytes(args.repo, args.base)
            except RuntimeError as exc:  # The base commit may not be fetched locally.
                print(f"Base comparison skipped: {exc}")
    except RuntimeError as exc:
        print(exc, file=sys.stderr)
        return 2
    status, message = verdict(totals, args.min_lead)
    report = f"{table(totals, base)}\n\n{message}"
    print(report)
    summary = os.environ.get("GITHUB_STEP_SUMMARY")
    if summary:
        with open(summary, "a", encoding="utf-8") as stream:
            stream.write(f"### Language balance\n\n{report}\n")
    return 0 if args.report_only else status


if __name__ == "__main__":
    raise SystemExit(main())
