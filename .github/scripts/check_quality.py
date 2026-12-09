"""Run the same checks as Quality, using the current host's toolchain."""

import argparse
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "rUGP/native/build"
WINDOWS = os.name == "nt"
SUITES = (
    "AGE2/tests",
    "rUGP/tests",
    "localization/tests",
    "docs/research/localization/tests",
    ".github/scripts/tests",
)


def run(label, *command, extra_env=None):
    print(f"== {label} ==", flush=True)
    subprocess.run(
        command, cwd=ROOT, check=True, env={**os.environ, **(extra_env or {})}
    )


def python(label, *args, extra_env=None):
    run(label, sys.executable, *args, extra_env=extra_env)


def skip(label, reason):
    print(f"SKIP {label}: {reason}", flush=True)


def native(zig):
    flags = [
        "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-ffp-contract=off",
        "-DNO_GZIP", "-Ithird_party/zlib",
    ]
    suffix = ".exe" if WINDOWS else ""
    if WINDOWS:
        flags.append("-municode")
    zlib = [f"third_party/zlib/{name}.c" for name in ("adler32", "deflate", "trees", "zutil")]
    BUILD.mkdir(parents=True, exist_ok=True)
    tool, tests = (BUILD / f"{name}{suffix}" for name in ("rugp-tools", "run-tests"))
    run("Build rugp-tools", zig, "cc", *flags, "rUGP/native/src/rugp_tools.c", *zlib, "-o", tool)
    run("Build native tests", zig, "cc", *flags, "rUGP/native/tests/run_tests.c", *zlib, "-o", tests)
    run("Run native tests", tests)
    return tool


def windows_checks(output, skip_installer):
    if skip_installer:
        skip("Synthetic Photon installer exercise", "--skip-player-installer")
    else:
        python("Synthetic Photon installer exercise", "-m", "rUGP.packaging.verify_player_installer",
               "--output", output / "photon-player-installer")

    compiler = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework/v4.0.30319/csc.exe"
    response = output / "photon-interface.rsp"
    response.write_text("\n".join((
        "/nologo", "/target:winexe", "/platform:anycpu",
        "/r:System.Windows.Forms.dll", "/r:System.Drawing.dll", "/r:System.Web.Extensions.dll",
        "/r:System.IO.Compression.dll", "/r:System.IO.Compression.FileSystem.dll",
        f'/out:"{output / "PhotonInstaller.exe"}"',
        f'"{ROOT / "rUGP/packaging/windows/PhotonInstaller.cs"}"',
    )) + "\n", encoding="utf-8-sig")
    run("Compile standalone Photon player interface", compiler, f"@{response}")


def runtime_checks(zig, output):
    def build(game, folder, *flags):
        python(f"Build Photon {folder}", "rUGP/runtime/build.py",
               "--game", game, "--zig", zig, "--output", output / folder / "Ages3ResT.dll",
               "--authorize-pinned-build", *flags)

    build("pf", "pf")
    build("pm", "pm")
    python("PM production image regression", "-m", "rUGP.tools.images.verify_pm_production",
           "--zig", zig, "--output", output / "pm-production-regression")

    for module, folder in (("verify_binding_order", "decoder-binding-order"),
                           ("verify_pf_load_order", "pf-load-order")):
        python(folder, "-m", f"rUGP.tools.images.{module}", "--zig", zig,
               "--source-root", "rUGP/runtime/src", "--include-root", "rUGP/runtime/include",
               "--generated-root", "rUGP/runtime/generated", "--output", output / folder)

    selector = output / "pf-selector-startup-retry.exe"
    selector_sources = (
        "photon_v6_pf_selector_adapter.c", "photon_v6_pf_native_runtime.c",
        "photon_v6_pf_native_runtime.S", "photon_v6_cpu_surface_rgba.c",
        "photon_v6_exact_rgba_sidecar_loader.c", "photon_pf_decoder_surface_view.c",
        "photon_v6_surface_transaction.c", "photon_v6_internal_route_gate.c",
        "photon_v6_exact_overlay_core.c", "photon_v6_special57_sidecar_loader.c",
    )
    run("Build PF selector cold-start retry fixture", zig, "cc", "-target", "x86-windows-gnu",
        "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-IrUGP/runtime/include",
        "-IrUGP/runtime/generated", "-DPHOTON_BUILD_PF=1", "-DPHOTON_V6_PRODUCTION_PF=1",
        "-DPHOTON_V6_PF_SELECTOR_ADAPTER=1", "-DPHOTON_V6_PF_SELECTOR_TEST_HOOKS=1",
        "rUGP/tests/runtime/pf_selector_startup_retry.c",
        *(f"rUGP/runtime/src/{source}" for source in selector_sources),
        "-o", selector, "-ladvapi32", "-lwindowscodecs", "-lole32")
    run("Test PF selector cold-start retry", selector)

    for game in ("PF", "PM"):
        fixture = output / f"{game.lower()}-empty-slot-label.exe"
        run(f"Build {game} empty-slot label fixture", zig, "cc", "-target", "x86-windows-gnu",
            "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror", "-IrUGP/runtime/include",
            f"-DPHOTON_BUILD_{game}=1", "rUGP/tests/runtime/photon_empty_slot_label.c", "-o", fixture)
        run(f"Test {game} empty-slot label", fixture)

    crsi_flags = ("-O2", "-ffp-contract=off", "-Wall", "-Wextra", "-Werror")
    crsi_sources = [f"rUGP/formats/video/crsi_{name}.c" for name in ("codec", "lossless", "container")]
    library = output / "crsi_codec.dll"
    run("Build independent CRsi library", zig, "cc", "-shared", *crsi_flags, *crsi_sources, "-o", library)
    run("Build independent CRsi CLI", zig, "cc", *crsi_flags, "-municode",
        "rUGP/tools/video/crsi_tool.c", *crsi_sources, "-o", output / "crsi_tool.exe")
    python("Test CRsi C ABI and video codec", "-m", "unittest", "discover",
           "-s", "rUGP/tests/formats/video", "-t", ".", "-v",
           extra_env={"RUGP_CRSI_LIBRARY": str(library)})

    build("pf", "pf-candidate", "--speaker-color-candidate")
    build("pm", "pm-candidate", "--speaker-color-candidate", "--pm-font-candidate")
    python("Build both diagnostic variants", "-m", "rUGP.tools.images.prepare_native_diagnostics",
           "--zig", zig, "--output", output / "diagnostics-ready")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--only", choices=("portable", "windows", "runtime", "native", "rugp"),
                        help="select one group (default: all checks supported by the host)")
    parser.add_argument("--skip-zig", action="store_true", help="skip Zig builds and tests that require them")
    parser.add_argument("--skip-player-installer", action="store_true",
                        help="skip execution of the Photon installer even on synthetic files")
    parser.add_argument("--zig", default="zig", help="Zig 0.16.0 executable (default: zig on PATH)")
    parser.add_argument("--output-dir", type=Path, help="parent for fresh Windows check outputs")
    args = parser.parse_args()
    if not WINDOWS and args.only in ("windows", "runtime"):
        parser.error(f"--only {args.only} requires Windows")

    portable = args.only in (None, "portable")
    windows = WINDOWS and args.only in (None, "windows")
    runtime = WINDOWS and args.only in (None, "runtime")
    build_native = portable or windows or args.only in ("native", "rugp")
    suites = SUITES if portable or windows else ("rUGP/tests",) if args.only == "rugp" else ()
    zig = shutil.which(args.zig)
    if (build_native or runtime) and not args.skip_zig and zig is None:
        parser.error("Zig 0.16.0 is required; install it, pass --zig, or explicitly use --skip-zig")

    tool = None
    if build_native and not args.skip_zig:
        tool = native(Path(zig).resolve())
    else:
        skip("rugp-tools build and C tests", "--skip-zig" if build_native else "group not selected")
    for suite in SUITES:
        if suite not in suites:
            skip(suite, "group not selected")
        elif suite == "rUGP/tests" and args.skip_zig:
            skip(suite, "requires rugp-tools built with Zig")
        else:
            env = {"RUGP_TOOLS": str(tool)} if suite == "rUGP/tests" else {}
            if suite == "rUGP/tests" and WINDOWS and args.skip_player_installer:
                skip("Run Photon installer VerifyPackage in rUGP tests", "--skip-player-installer")
                env["RUGP_SKIP_PLAYER_INSTALLER"] = "1"
            python(f"Test {suite}", "-m", "unittest", "discover", "-s", suite, "-p", "test_*.py", "-v",
                   extra_env=env)
    if portable:
        python("Compile Python sources", "-m", "compileall", "-q",
               "AGE2", "rUGP", "localization", "docs/research/localization", ".github/scripts")
        python("Verify repository policy", ".github/scripts/verify_repository.py")
        python("Check current player releases", ".github/scripts/sync_player_releases.py", "--check")
        python("Check language balance", ".github/scripts/check_language_balance.py")
    else:
        skip("Python compilation, repository policy, release sync and language balance", "portable group not selected")

    if windows or (runtime and not args.skip_zig):
        parent = (args.output_dir or BUILD).resolve()
        parent.mkdir(parents=True, exist_ok=True)
        output = Path(tempfile.mkdtemp(prefix="quality-", dir=parent))
        print(f"Windows check outputs: {output}", flush=True)
    if windows:
        windows_checks(output, args.skip_player_installer)
    else:
        skip("Windows installer and interface checks", "group not selected" if WINDOWS else "requires Windows")
    if runtime and not args.skip_zig:
        runtime_checks(Path(zig).resolve(), output)
    else:
        reason = ("requires Windows" if not WINDOWS else
                  "--skip-zig" if runtime else "group not selected")
        skip("Photon runtime and CRsi checks", reason)
    print("Selected quality checks passed.", flush=True)


if __name__ == "__main__":
    try:
        main()
    except (OSError, subprocess.CalledProcessError) as exc:
        print(exc, file=sys.stderr)
        sys.exit(1)
