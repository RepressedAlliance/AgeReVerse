"""Reproduce PF special-image Load/Surface ordering with synthetic artwork."""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
from PIL import Image

ROOT = Path(__file__).resolve().parents[3]
RUNTIME = ROOT / "rUGP/runtime"


def run(zig: Path, output: Path, previous: Path | None = None, *,
        source_root: Path = RUNTIME / "src",
        include_root: Path = RUNTIME / "include",
        generated_root: Path = RUNTIME / "generated") -> dict:
    source_root = source_root.resolve(strict=True)
    include_root = include_root.resolve(strict=True)
    generated_root = generated_root.resolve(strict=True)
    output.mkdir(parents=True, exist_ok=False)
    headers = output / "generated"
    shutil.copytree(generated_root, headers)
    path = headers / "photon_v6_special57_table.generated.h"
    header = path.read_text("utf8")
    pixels = bytes(v for y in range(6) for x in range(8)
                   for v in (30+x*23, 40+y*31, 70+x*9, 255))
    def digest(data: bytes) -> str:
        return "{" + ",".join(f"0x{x:02X}" for x in hashlib.sha256(data).digest()) + "}"
    for resource in ("1c5e589c", "1cc0ea48"):
        png = output / f"payload/PF/pf_rio000_{resource}.png"
        png.parent.mkdir(parents=True, exist_ok=True)
        Image.frombytes("RGBA", (8,6), pixels).save(png)
        pattern = r'    \{\n        "pf:rio000:0x' + resource + r'",.*?\n    \},'
        match = re.search(pattern, header, re.S)
        if not match:
            raise ValueError(f"Missing reviewed special route {resource}")
        entry = match[0]
        entry = re.sub(r'1U, \d+U, UINT64_C\(0x[0-9A-F]+\),\n        \d+U, \d+U,',
                       '1U, 3U, UINT64_C(0xE71FA2190541574B),\n        8U, 6U,', entry, count=1)
        hashes = list(re.finditer(r'\{ 0x[0-9A-F].*?\}', entry))
        if len(hashes) != 2:
            raise ValueError("Special sidecar hash layout changed")
        for match_hash, data in reversed(list(zip(hashes, (png.read_bytes(), pixels)))):
            entry = entry[:match_hash.start()] + digest(data) + entry[match_hash.end():]
        header = header[:match.start()] + entry + header[match.end():]
    path.write_text(header, "utf8")
    support = ["photon_v6_pf_selector_adapter.c", "photon_v6_pf_native_runtime.S",
               "photon_v6_cpu_surface_rgba.c", "photon_v6_exact_rgba_sidecar_loader.c",
               "photon_pf_decoder_surface_view.c", "photon_v6_surface_transaction.c",
               "photon_v6_internal_route_gate.c", "photon_v6_exact_overlay_core.c",
               "photon_v6_special57_sidecar_loader.c"]
    common = [str(zig), "cc", "-target", "x86-windows-gnu", "-std=c11", "-O2",
              "-Wall", "-Wextra", "-Werror", "-municode", "-I", str(headers),
              "-I", str(include_root), "-DPHOTON_BUILD_PF=1",
              "-DPHOTON_V6_PRODUCTION_PF=1",
              "-DPHOTON_V6_PF_SELECTOR_ADAPTER=1", "-DPHOTON_V6_PF_SELECTOR_TEST_HOOKS=1",
              "-DPHOTON_V6_NATIVE_TEST_HOOKS=1",
              str(ROOT / "rUGP/tests/runtime/pf_selector_integration.c"),
              *[str(source_root / x) for x in support]]
    variants = {"fixed": source_root / "photon_v6_pf_native_runtime.c"}
    if previous:
        variants = {"previous": previous, **variants}
    results = {}
    for name, source in variants.items():
        exe = output / f"{name}.exe"
        c = subprocess.run(common + [str(source), "-o", str(exe), "-ladvapi32",
                                    "-lwindowscodecs", "-lole32"],
                           capture_output=True, encoding="utf8", timeout=180)
        (output / f"{name}-build.log").write_text(c.stdout + c.stderr, "utf8")
        if c.returncode:
            raise RuntimeError(c.stderr[-3000:])
        t = subprocess.run([str(exe),str(output),str(output),"unused","unused","synthetic-order"],
                           capture_output=True, encoding="utf8", timeout=30)
        results[name] = dict(exit_code=t.returncode, stdout=t.stdout, stderr=t.stderr)
        if name == "fixed" and (t.returncode or "PASS_SYNTHETIC_PF_LOAD_ORDER" not in t.stdout):
            raise AssertionError(results[name])
        if name == "previous" and (not t.returncode or "retail_composed_equals_uniform_background" not in t.stderr):
            raise AssertionError("Previous image write failure was not reproduced")
    report = dict(results=results, game_started=False, synthetic_art=True,
                  proprietary_decoder_executed=False, selector_lifecycle_bypassed=True,
                  source_root=str(source_root), include_root=str(include_root),
                  generated_root=str(generated_root),
                  fixture_generated_root=str(headers.resolve()))
    (output / "verification.json").write_text(json.dumps(report, indent=2), "utf8")
    return report


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--zig", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--previous-native-source", type=Path)
    parser.add_argument("--source-root", type=Path, default=RUNTIME / "src")
    parser.add_argument("--include-root", type=Path, default=RUNTIME / "include")
    parser.add_argument("--generated-root", type=Path, default=RUNTIME / "generated")
    args = parser.parse_args()
    print(json.dumps(run(args.zig, args.output, args.previous_native_source,
                         source_root=args.source_root, include_root=args.include_root,
                         generated_root=args.generated_root), indent=2))
