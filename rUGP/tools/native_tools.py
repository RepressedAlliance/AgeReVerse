"""Run rugp-tools, the C command-line tool built from rUGP/native/."""

from __future__ import annotations

import os
from pathlib import Path
import subprocess

BUILT = Path(__file__).resolve().parents[1] / "native" / "build" / ("rugp-tools.exe" if os.name == "nt" else "rugp-tools")


def run(command: str, *args: object, stdin: str | None = None) -> subprocess.CompletedProcess[str]:
    """Run one subcommand; RUGP_TOOLS overrides the default build path."""
    tool = Path(os.environ.get("RUGP_TOOLS") or BUILT)
    if not tool.is_file():
        raise FileNotFoundError(f"{tool} is missing; build it as rUGP/native/README.md describes or set RUGP_TOOLS")
    return subprocess.run([str(tool), command, *map(str, args)], input=stdin, capture_output=True,
                          text=True, encoding="utf-8", check=False)
