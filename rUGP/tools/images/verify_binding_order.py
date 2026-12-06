"""Check pooled decoder bindings in PF and PM without starting either game.

Optionally compare a previous native source. All executable objects and decoder
addresses are synthetic; no proprietary decoder is executed.
"""
from __future__ import annotations
import argparse
import json
from pathlib import Path
import re
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[3]
RUNTIME = ROOT / "rUGP/runtime"


def verify_diagnostic_trace(zig: Path, output: Path, source_root: Path,
                            include_root: Path, generated_root: Path,
                            support: list[str]) -> dict:
    root = output / "diagnostic-trace"
    root.mkdir()
    exe = root / "trace.exe"
    command = [str(zig), "cc", "-target", "x86-windows-gnu", "-std=c11",
               "-O2", "-Wall", "-Wextra", "-Werror", "-municode",
               "-I", str(source_root), "-I", str(generated_root),
               "-I", str(include_root), "-DPHOTON_BUILD_PM=1",
               "-DPHOTON_V6_PRODUCTION_PM=1", "-DPHOTON_V6_NATIVE_DIAGNOSTIC_TRACE=1",
               str(ROOT / "rUGP/tests/runtime/native_trace_diagnostic.c"),
               str(source_root / "photon_v6_pm_native_runtime.S"),
               *[str(source_root / name) for name in support],
               "-o", str(exe), "-ladvapi32", "-luser32", "-lgdi32",
               "-lwindowscodecs", "-lole32"]
    built = subprocess.run(command, capture_output=True, encoding="utf8", timeout=180)
    (root / "build.log").write_text(built.stdout + built.stderr, encoding="utf8")
    if built.returncode:
        raise RuntimeError(built.stderr[-3000:])
    subprocess.run([str(exe), str(root.resolve())], check=True, timeout=15)
    events = [json.loads(line) for line in
              (root / "photon_v6_native_image_trace.ndjson").read_text("utf8").splitlines()]
    if [event["event"] for event in events] != ["decode_special_commit", "unsafe_identifier",
                                                "no_selector", "pm_language_setter"]:
        raise AssertionError("Diagnostic event sequence or cap changed")
    commit, unsafe, absent, language = events
    expected = dict(binding_sequence=17, binding_special_tracked=1,
                    selector_present=1, language_state=1, language_state_sequence=3,
                    language_state_known=1, target_index=78, object_generation=12,
                    selected_surface_sequence=9, source_asset_id="pm:rio003:0x41b74520",
                    selector_payload_bytes=44674,
                    selector_payload_fnv1a64="F2294F909433DF9A",
                    selector_payload_sha256="AB" + "00" * 31,
                    overlay_status=1, transaction_status=0, destination_committed=1,
                    requested_rgba_fnv1a64="1234567890ABCDEF",
                    readback_rgba_fnv1a64="1234567890ABCDEF")
    if any(commit.get(key) != value for key, value in expected.items()):
        raise AssertionError(f"Diagnostic snapshot lost: {commit}")
    if unsafe["source_asset_id"] or absent["selector_present"] or absent["target_index"] != 0xFFFFFFFF:
        raise AssertionError("Unsafe text or absent selector was misrepresented")
    if language["language_this"] != "0x00001234" or language["language_state_sequence"] != 3:
        raise AssertionError("PM language transition snapshot lost")
    return dict(events=len(events), passed=True, synthetic=True,
                proprietary_decoder_executed=False)


def verify_pm_table(zig: Path, output: Path, source_root: Path,
                    include_root: Path, generated_root: Path) -> dict:
    """Exercise production admission on the selected table and invalid peers."""
    header_name = "photon_v6_pm_special40_table.generated.h"
    header = (generated_root / header_name).read_text("utf8")
    witness, changed = re.subn(
        r"(PHOTON_V6_PM_TRANSLATION_WITNESS_FIRST_INDEX UINT32_C\()39(\))",
        r"\g<1>38\2", header, count=1)
    if changed != 1:
        raise ValueError("PM witness declaration changed; review the fixture")
    identities = list(re.finditer(r"\d+U, UINT64_C\(0x[0-9A-F]+\)", header))
    if len(identities) < 2:
        raise ValueError("PM table identity layout changed")
    second = identities[1]
    duplicate = header[:second.start()] + identities[0][0] + header[second.end():]
    stable, changed = re.subn(
        r'("[^"\n]*",\s*)1U(\s*\n\s*\},)',
        r"\g<1>2U\2", header, count=1)
    if changed != 1:
        raise ValueError("PM stable identity layout changed; review the fixture")
    results = {}
    for name, content in {"selected": header, "invalid-witness": witness,
                          "duplicate-payload": duplicate,
                          "invalid-stable-id": stable}.items():
        headers = output / f"pm-table-{name}"
        headers.mkdir()
        (headers / header_name).write_text(content, "utf8")
        exe = output / f"pm-table-{name}.exe"
        command = [str(zig), "cc", "-target", "x86-windows-gnu", "-std=c11",
                   "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(source_root),
                   "-I", str(headers), "-I", str(include_root),
                   "-DPHOTON_BUILD_PM=1", "-DPHOTON_V6_PRODUCTION_PM=1",
                   "-DPHOTON_V6_PM_SELECTOR_ADAPTER=1",
                   str(ROOT / "rUGP/tests/runtime/pm_special_table_validation.c"),
                   "-o", str(exe), "-ladvapi32"]
        built = subprocess.run(command, capture_output=True, encoding="utf8", timeout=180)
        (output / f"pm-table-{name}-build.log").write_text(
            built.stdout + built.stderr, encoding="utf8")
        if built.returncode:
            raise RuntimeError(built.stderr[-3000:])
        tested = subprocess.run([str(exe)], capture_output=True, encoding="utf8", timeout=15)
        results[name] = dict(exit_code=tested.returncode, checks=json.loads(tested.stdout))
        if tested.returncode != (0 if name == "selected" else 1):
            raise AssertionError(f"Unexpected PM table admission: {results[name]}")
    return results


def verify_pm_language_diagnostics(zig: Path, output: Path, source_root: Path,
                                   include_root: Path, generated_root: Path) -> dict:
    exe = output / "pm-language-diagnostic.exe"
    command = [str(zig), "cc", "-target", "x86-windows-gnu", "-std=c11",
               "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(source_root),
               "-I", str(generated_root), "-I", str(include_root),
               "-DPHOTON_BUILD_PM=1", "-DPHOTON_V6_PRODUCTION_PM=1",
               "-DPHOTON_V6_PM_SELECTOR_ADAPTER=1", "-DPHOTON_V6_NATIVE_DIAGNOSTIC_TRACE=1",
               str(ROOT / "rUGP/tests/runtime/pm_selector_diagnostic.c"),
               "-o", str(exe), "-ladvapi32"]
    built = subprocess.run(command, capture_output=True, encoding="utf8", timeout=180)
    (output / "pm-language-diagnostic-build.log").write_text(
        built.stdout + built.stderr, encoding="utf8")
    if built.returncode:
        raise RuntimeError(built.stderr[-3000:])
    tested = subprocess.run([str(exe)], capture_output=True, encoding="utf8", timeout=15)
    if tested.returncode:
        raise AssertionError(tested.stderr)
    return json.loads(tested.stdout)


def run(zig: Path, output: Path, previous: Path | None = None, *,
        source_root: Path = RUNTIME / "src",
        include_root: Path = RUNTIME / "include",
        generated_root: Path = RUNTIME / "generated") -> dict:
    source_root = source_root.resolve(strict=True)
    include_root = include_root.resolve(strict=True)
    generated_root = generated_root.resolve(strict=True)
    output.mkdir(parents=True, exist_ok=False)
    variants = {"fixed": source_root}
    if previous:
        old = output / "previous-src"
        old.mkdir()
        shutil.copyfile(previous, old / "photon_v6_pf_native_runtime.c")
        shutil.copyfile(source_root / "photon_v6_pm_native_runtime.c",
                        old / "photon_v6_pm_native_runtime.c")
        variants = {"previous": old, **variants}
    support = ["photon_v6_cpu_surface_rgba.c", "photon_v6_exact_rgba_sidecar_loader.c",
               "photon_pf_decoder_surface_view.c", "photon_v6_surface_transaction.c",
               "photon_v6_internal_route_gate.c", "photon_v6_exact_overlay_core.c",
               "photon_v6_special57_sidecar_loader.c"]
    results = {}
    for variant, source in variants.items():
        for game in ("pf", "pm"):
            name = f"{variant}-{game}"
            exe = output / f"{name}.exe"
            command = [str(zig), "cc", "-target", "x86-windows-gnu", "-std=c11",
                       "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(source),
                       "-I", str(include_root), "-I", str(generated_root),
                       f"-DPHOTON_BUILD_{game.upper()}=1",
                       f"-DPHOTON_V6_PRODUCTION_{game.upper()}=1",
                       str(ROOT / "rUGP/tests/runtime/decoder_binding_reuse.c"),
                       str(source_root / f"photon_v6_{game}_native_runtime.S"),
                       *[str(source_root / x) for x in support],
                       "-o", str(exe), "-ladvapi32", "-luser32", "-lgdi32",
                       "-lwindowscodecs", "-lole32"]
            c = subprocess.run(command, capture_output=True, encoding="utf8", timeout=180)
            (output / f"{name}-build.log").write_text(c.stdout + c.stderr, encoding="utf8")
            if c.returncode:
                raise RuntimeError(c.stderr[-3000:])
            t = subprocess.run([str(exe)], capture_output=True, encoding="utf8", timeout=15)
            results[name] = dict(exit_code=t.returncode, checks=json.loads(t.stdout))
            expected = 1 if variant == "previous" else 0
            if t.returncode != expected:
                raise AssertionError(f"Unexpected {name} result: {results[name]}")
    table_results = verify_pm_table(zig, output, source_root, include_root, generated_root)
    diagnostic_result = verify_diagnostic_trace(
        zig, output, source_root, include_root, generated_root, support)
    language_result = verify_pm_language_diagnostics(
        zig, output, source_root, include_root, generated_root)
    report = dict(results=results, pm_table=table_results,
                  diagnostic_trace=diagnostic_result,
                  pm_language_diagnostics=language_result,
                  game_started=False, synthetic_objects=True,
                  source_root=str(source_root), include_root=str(include_root),
                  generated_root=str(generated_root),
                  proprietary_decoder_executed=False)
    (output / "verification.json").write_text(json.dumps(report, indent=2), encoding="utf8")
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
