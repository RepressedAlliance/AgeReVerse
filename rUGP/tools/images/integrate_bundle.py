"""Resolve explicit adopted images into a new, local-only runtime test bundle.

This is an image integration entry point, not a player patch publisher. It never
discovers a 'latest' image, scans an output directory into a package, or installs.
"""
from __future__ import annotations

import argparse
from collections import defaultdict
from io import BytesIO
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import subprocess
import sys

from PIL import Image

from rUGP.runtime.build import validate_exact_rgba_tables
from rUGP.tools import native_tools


SCHEMA = "photon-image-integration/v1"
BLOCK = re.compile(r"    \{(?:\n.*?\n    \},|[^\n]*\},)", re.S)
ARRAY = re.compile(r"\{\s*(?:0x[0-9A-Fa-f]{2}\s*,?\s*){32}\}")
ORDINARY = re.compile(
    r"UINT32_C\((\d+)\),\s*UINT64_C\(0x([0-9A-Fa-f]+)\),\s*"
    r"UINT32_C\((\d+)\),\s*UINT32_C\((\d+)\)")
SPECIAL = re.compile(
    r'"([^"\n]+)",\s*"([^"\n]*)",\s*L"([^"\n]+)",\s*'
    r'(\d+)U,\s*(\d+)U,\s*UINT64_C\(0x([0-9A-Fa-f]+)\),\s*'
    r'(\d+)U,\s*(\d+)U,')


def digest(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def locked_file(spec: dict, root: Path) -> bytes:
    path = root / spec["path"]
    data = path.read_bytes()
    if digest(data) != spec["sha256"].lower():
        raise ValueError(f"content changed: {path}")
    return data


class ExistingBindingError(ValueError):
    """The declared established route does not match its actual baseline/evidence."""


def _pointer(document: object, pointer: object) -> object:
    """Follow an exact JSON pointer into historical evidence."""
    if not (isinstance(pointer, str) and (pointer == "" or pointer.startswith("/"))):
        raise ExistingBindingError("invalid exact JSON evidence pointer")
    if not pointer:
        return document
    try:
        for part in pointer[1:].split("/"):
            key = part.replace("~1", "/").replace("~0", "~")
            if isinstance(document, list):
                if not key.isdecimal():
                    raise ExistingBindingError("evidence array pointer is invalid")
                document = document[int(key)]
            else:
                document = document[key]
    except (KeyError, IndexError, TypeError) as error:
        raise ExistingBindingError("exact evidence pointer is absent") from error
    return document


# Tests put stand-in BETA012 profiles here ({game: {sha256, table_offset, count}}).
EXISTING_BINDING_PINS: dict[str, dict] = {}
_BINDING_ERRORS = {error.__name__: error for error in (
    ExistingBindingError, KeyError, TypeError, AttributeError, IndexError, ValueError, RuntimeError,
    RecursionError, OSError, UnicodeDecodeError, json.JSONDecodeError)}


def authenticate_existing_binding(identity: dict, root: Path = Path(".")) -> dict:
    """Authenticate an established exclusive Translation binding (rugp-tools existing-binding)."""
    request = json.dumps(dict(identity=identity, root=str(Path(root)), pins=EXISTING_BINDING_PINS))
    result = native_tools.run("existing-binding", stdin=request)
    if result.returncode == 0:
        return json.loads(result.stdout)
    if result.returncode != 1:
        raise RuntimeError(f"rugp-tools existing-binding failed: {result.stderr.strip()}")
    error = json.loads(result.stderr)
    raise _BINDING_ERRORS[error["type"]](*(bytes.fromhex(arg["hex"]) if isinstance(arg, dict) else arg
                                           for arg in error["args"]))


def safe_target(value: str) -> str:
    path = PurePosixPath(value)
    if (not value or "\\" in value or re.search(r'[<>:"|?*\x00-\x1f]', value) or path.is_absolute()
            or any(p in ("", ".", "..") or p.endswith((" ", "."))
                   or re.fullmatch(r"(?i:CON|PRN|AUX|NUL|COM[1-9]|LPT[1-9])(?:\..*)?", p)
                   for p in value.split("/"))):
        raise ValueError(f"unsafe bundle target: {value!r}")
    return path.as_posix()


def physical_target_key(target: dict) -> str:
    key = f"{target['game']}:{safe_target(target['path'])}"
    if target["transport"] == "crmt":
        key += "#" + target["crmt"]["object_id"]
    return key


def runtime_image_binding(target: dict) -> tuple:
    identity = target["identity"]
    payload = identity["payload"]
    special = target["transport"] == "special"
    return (target["transport"], payload["bytes"], payload["fnv1a64"].upper(),
            identity["source_asset_id"] if special else None,
            target["language"]["context"] if special else None)


def png_info(data: bytes) -> tuple[list[int], str]:
    with Image.open(BytesIO(data)) as image:
        if image.format != "PNG":
            raise ValueError("selected image must be a PNG")
        return list(image.size), digest(image.convert("RGBA").tobytes())


def array_hash(array: str) -> str:
    return "".join(re.findall(r"0x([0-9A-Fa-f]{2})", array)).lower()


def c_array(value: str) -> str:
    return "{" + ",".join("0x" + value[i:i+2].upper() for i in range(0, 64, 2)) + "}"


def effective_header(text: str, game: str) -> str:
    text = text.replace("\r\n", "\n")
    # These are the two forms used by the sealed snapshots. Reject unhandled
    # build selectors instead of counting both branches as effective entries.
    text = re.sub(
        r"#if defined\(PHOTON_BUILD_PM\)\s*\n(.*?)#else\s*\n(.*?)#endif /\* installed snapshot selection \*/",
        lambda m: m[1 if game == "pm" else 2], text, flags=re.S)
    text = re.sub(r"#if defined\(PHOTON_BUILD_PM\)\s*\n(.*?)#endif",
                  lambda m: m[1] if game == "pm" else "", text, flags=re.S)
    if re.search(r"#if.*PHOTON_BUILD_", text):
        raise ValueError("unhandled generated build selector")
    return text


def table_rows(text: str, table: str) -> list[dict]:
    rows = []
    for match in BLOCK.finditer(text):
        block = match[0]
        identity = (SPECIAL if table == "special" else ORDINARY).search(block)
        if identity is None:
            raise ValueError(f"unrecognized {table} table row")
        hashes = list(ARRAY.finditer(block))
        if len(hashes) != 2:
            raise ValueError("expected PNG and RGBA digests")
        if table == "special":
            asset, context, relative, game, size, fnv, width, height = identity.groups()
            game = {"1": "pf", "2": "pm"}[game]
            target = "PhotonR2Assets/v6/" + relative.replace("\\\\", "/")
        else:
            size, fnv, width, height = identity.groups()
            game, asset, context = table, None, None
            target = f"PhotonR2Assets/v6/sidecars/{game.upper()}/{int(size):010d}_{fnv.upper()}.png"
        rows.append(dict(game=game, path=safe_target(target), payload_bytes=int(size),
                         payload_fnv1a64=fnv.upper(), size=[int(width), int(height)],
                         png_sha256=array_hash(hashes[0][0]),
                         rgba_sha256=array_hash(hashes[1][0]), asset=asset,
                         context=context, start=match.start(), end=match.end(), block=block))
    if not rows:
        raise ValueError(f"empty {table} table")
    return rows


def authenticate_identity(identity: dict, root: Path) -> bytes:
    if not identity.get("source_asset_id") or not identity.get("archive"):
        raise ValueError("archive and native source_asset_id are required")
    record = identity["record"]
    physical = identity.get("physical_source_asset_id", identity["source_asset_id"])
    if physical != identity["source_asset_id"]:
        proof = identity.get("physical_binding_evidence")
        if proof is None:
            raise ValueError("logical/physical source difference requires exact historical evidence")
        document = json.loads(locked_file(proof, root))
        row = _pointer(document, proof["pointer"])
        payload = identity["payload"]
        if proof.get("kind") == "pm-tutorial-translation-field":
            if (document.get("schema") != "photon-pm-watermelon-timer-runtime-routes/v2"
                    or document.get("game") != "PM" or identity["codec"] != "Cr6Ti"
                    or not identity["source_asset_id"].startswith("pm:")
                    or row.get("kind") != "embedded_tutorial_frame"
                    or row.get("route_authority") != "official_pm_raw_locale_table_source_then_translation_field"
                    or row.get("semantic_peer_proven") is not True
                    or row.get("selected_transport") != "special57_context_gated"
                    or not 40 <= row.get("appended_special_target_stable_id", 0) <= 50
                    or row["source_asset_id"] != identity["source_asset_id"] or row["target_asset_id"] != physical
                    or row["context_identity_key"] != identity["context_identity_key"]
                    or row["payload_bytes"] != payload["bytes"]
                    or row["payload_fnv1a64"].upper() != payload["fnv1a64"].upper()
                    or row["payload_sha256"].lower() != payload["sha256"].lower()):
                raise ValueError("tutorial logical/physical endpoint differs from its historical relationship")
        elif proof.get("kind") == "pm-provider-translation":
            from rUGP.tools.images.provider_binding import authenticate_provider_endpoint
            authenticate_provider_endpoint(document, row, identity, root)
        elif proof.get("kind") == "pf-autoread-secondary":
            from rUGP.tools.images.pf_special_binding import authenticate_autoread_secondary
            authenticate_autoread_secondary(document, row, identity, root)
        elif proof.get("kind") not in (None, "special57-translation-endpoint"):
            raise ValueError("unsupported logical/physical binding evidence kind")
        else:
            _authenticate_special57_endpoint(row, identity, physical)

    native = re.fullmatch(r"(pf|pm):rio(\d{3}):0x([0-9a-fA-F]+)", physical)
    suffix = ".rio" if native and native[2] == "000" else ".rio." + (native[2] if native else "")
    if (native is None or int(native[3], 16) != record.get("archive_offset", record["offset"])
            or not identity["archive"].endswith(suffix)):
        raise ValueError("native source asset does not identify the declared archive record")
    if record["offset"] < 0 or record["bytes"] <= 0:
        raise ValueError("invalid record extent")
    with (root / record["path"]).open("rb") as stream:
        stream.seek(record["offset"])
        data = stream.read(record["bytes"])
    if len(data) != record["bytes"] or digest(data) != record["sha256"].lower():
        raise ValueError("original record identity mismatch")
    payload = identity["payload"]
    start, count = payload["offset"], payload["bytes"]
    if start < 0 or count <= 0 or start + count > len(data):
        raise ValueError("payload is outside the exact record")
    data = data[start:start+count]
    fnv = 14695981039346656037
    for byte in data:
        fnv = ((fnv ^ byte) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
    if (digest(data) != payload["sha256"].lower()
            or f"{fnv:016X}" != payload["fnv1a64"].upper()):
        raise ValueError("original payload identity mismatch")
    return data


def _authenticate_special57_endpoint(row: dict, identity: dict, physical: str) -> None:
    record = identity["record"]
    endpoint = row["physical_translation_endpoint"]
    payload = identity["payload"]
    if (row["source_asset_id"] != identity["source_asset_id"] or row["target_asset_id"] != physical
            or row["context_identity_key"] != identity["context_identity_key"]
            or row["selected_codec"] != identity["codec"]
            or row["game"].lower() != identity["source_asset_id"].split(":")[0]
            or endpoint["archive_basename"] != identity["archive"]
            or endpoint["local_offset"] != record.get("archive_offset", record["offset"])
            or endpoint["record_bytes"] != record["bytes"]
            or endpoint["record_sha256"].lower() != record["sha256"].lower()
            or endpoint["payload_bytes"] != payload["bytes"]
            or endpoint["payload_fnv1a64"].upper() != payload["fnv1a64"].upper()
            or endpoint["payload_sha256"].lower() != payload["sha256"].lower()):
        raise ValueError("logical/physical endpoint differs from its historical relationship")


def authenticate_selector(target: dict, headers: dict, *, source_root: Path | None = None,
                          siblings: list[dict] | None = None) -> dict | None:
    """A special PNG row cannot stand in for the selector's payload authority."""
    if target["transport"] == "ordinary" and target["language"]["mode"] == "shared":
        game = target["game"]
        if game == "pm" and target["identity"].get("codec") != "CRip008":
            raise ValueError("PM shared ordinary bindings only support CRip008")
        payload = target["identity"]["payload"]
        codec = {"Cr6Ti": 1, "CRip008": 2}[target["identity"]["codec"]]
        text = headers.get(f"photon_v6_{game}_shared_image_table.h", "")
        pattern = r"\{\s*(\d+)U,\s*(\d+)U,\s*UINT64_C\(0x([0-9a-fA-F]+)\),\s*(\{[^}]+\})\s*\}"
        candidates = [(int(c), int(n), f.upper(), array_hash(a)) for c, n, f, a in re.findall(pattern, text)]
        wanted = (codec, payload["bytes"], payload["fnv1a64"].upper(), payload["sha256"].lower())
        count = re.search(rf"#define PHOTON_V6_{game.upper()}_SHARED_IMAGE_COUNT (\d+)", text)
        if count is None or int(count[1]) != len(candidates) or candidates.count(wanted) != 1:
            raise ValueError(f"{game.upper()} shared target lacks exact language lease table authority")
        return
    if target['game'] == 'pf' and target['transport'] == 'special':
        from rUGP.tools.images.pf_special_binding import authenticate_pf_special
        actual_source = source_root or Path(__file__).resolve().parents[2] / 'runtime/src'
        try:
            authority = authenticate_pf_special(target, actual_source)
            return dict(status='active-native-special', **authority)
        except ValueError as error:
            if not str(error).startswith('PF special binding is not an active'):
                raise
            counterparts = [t for t in siblings or [] if t['game'] == 'pf' and t['transport'] == 'ordinary'
                            and t['language']['mode'] == 'shared' and t['identity']['codec'] == target['identity']['codec']
                            and t['identity']['payload'] == target['identity']['payload']
                            and t['placement'] == target['placement']]
            if len(counterparts) != 1:
                raise ValueError('inactive PF special target lacks an actual same-image source route') from error
            authenticate_selector(counterparts[0], headers, source_root=source_root, siblings=siblings)
            return dict(status='dormant-legacy-special', active_transport='ordinary', active_path=counterparts[0]['path'])
    if target["game"] != "pm" or target["transport"] != "special":
        return
    identity, language = target["identity"], target["language"]
    payload = identity["payload"]
    if identity.get("codec") == "CRip008":
        # The retained special57 PNG belongs to the old fixed CRip008 branch.
        # Current PM builds use the ordinary table; it is not a Cr6Ti selector.
        source_root = source_root or Path(__file__).resolve().parents[2] / "runtime/src"
        source = (source_root / "photon_v6_pm_native_runtime.c").read_bytes()
        text = source.decode("utf-8")
        required = {
            "PHOTON_NATIVE_HAS_CRIP008_EXACT_OVERLAY": "1",
            "PHOTON_NATIVE_CRIP008_ORDINARY_TABLE": "1",
            "PHOTON_NATIVE_CRIP008_PAYLOAD_BYTES": f"UINT32_C({payload['bytes']})",
            "PHOTON_NATIVE_CRIP008_PAYLOAD_FNV1A64": f"UINT64_C(0x{payload['fnv1a64'].upper()})",
            "PHOTON_NATIVE_CRIP008_WIDTH": f"UINT32_C({target['placement']['size'][0]})",
            "PHOTON_NATIVE_CRIP008_HEIGHT": f"UINT32_C({target['placement']['size'][1]})",
        }
        for name, value in required.items():
            definitions = re.findall(r"^#define " + name + r"[ \t]+([^\r\n]+)", text, re.M)
            if definitions != [value]:
                raise ValueError("PM CRip008 legacy route requires the exact active ordinary source configuration")
        expected_context = f"PM_CRIP008:{payload['bytes']}:{payload['fnv1a64'].upper()}:{payload['sha256'].upper()}"
        counterparts = [t for t in siblings or [] if t["game"] == "pm"
                        and t["transport"] == "ordinary" and t["language"]["mode"] == "translation"
                        and t["identity"].get("codec") == "CRip008"
                        and t["identity"]["payload"] == payload and t["placement"] == target["placement"]]
        if language["context"] != expected_context or len(counterparts) != 1:
            raise ValueError("PM CRip008 legacy target lacks its exact active ordinary counterpart")
        return dict(status="dormant-legacy-special", active_transport="ordinary",
                    active_path=counterparts[0]["path"], source_sha256=digest(source))
    if identity.get("codec") != "Cr6Ti":
        raise ValueError("unsupported PM special selector codec")
    text = headers["photon_v6_pm_special40_table.generated.h"]
    found = []
    for ordinal, match in enumerate(BLOCK.finditer(text), start=1):
        block = match[0]
        key = re.search(r'(\d+)U,\s*UINT64_C\(0x([0-9A-Fa-f]+)\)', block)
        if key and (int(key[1]), key[2].upper()) == (payload["bytes"], payload["fnv1a64"].upper()):
            array = list(ARRAY.finditer(block))
            strings = re.findall(r'"([^"\n]*)"', block)
            stable = re.search(r'",\s*(\d+)U\s*\n', block)
            if (len(array) != 1 or array_hash(array[0][0]) != payload["sha256"].lower()
                    or strings != [identity["source_asset_id"], language["context"]]
                    or stable is None):
                raise ValueError("PM selector full payload/source/context mismatch")
            if int(stable[1]) != ordinal:
                raise ValueError("PM selector stable identity differs from the runtime table position")
            found.append(ordinal)
    if len(found) != 1 or found[0] != target["stable_identity"]:
        raise ValueError("PM selector stable identity is missing or ambiguous")
    if language.get("translation_witness") != (40 <= found[0] <= 50):
        raise ValueError("PM witness declaration differs from fixed indices 39..49")
    return dict(status='active-native-special', target_index=found[0] - 1)


def resolve(spec: dict, root: Path, *, source_root: Path | None = None) -> dict:
    """Validate all declared inputs before creating any bundle output."""
    if spec.get("schema") != SCHEMA or spec.get("unresolved"):
        raise ValueError("unsupported contract or unresolved image decisions")
    rows = spec["rows"]
    ids = [row["id"] for row in rows]
    if len(set(ids)) != len(ids) or set(ids) != set(spec["scope_ids"]):
        raise ValueError("scope_ids must exactly cover unique adoption rows")
    if not spec["baseline"].get("id"):
        raise ValueError("explicit package baseline is required")
    files, generated, resolved, claims, payloads = {}, {}, [], defaultdict(dict), {}
    crmt_claims = {}
    windows_targets, baseline_specs = set(), {}
    for anchor in spec["baseline"].get("anchors", []):
        locked_file(anchor, root)
    for item in spec["baseline"]["files"]:
        key = item["game"], safe_target(item["target"])
        windows_key = (key[0], key[1].casefold())
        if (key[0] not in ("pf", "pm") or key in files
                or windows_key in windows_targets
                or not (key[1].endswith(".png") or re.search(r"\.rio\.ruo\d+$", key[1]))):
            raise ValueError("duplicate/invalid baseline file")
        windows_targets.add(windows_key)
        files[key] = locked_file(item, root)
        baseline_specs[key] = item
    for game, headers in spec["baseline"]["generated"].items():
        if game not in ("pf", "pm"):
            raise ValueError("invalid generated build game")
        generated[game] = {}
        for header in headers:
            name = safe_target(header["target"])
            if "/" in name or not name.endswith(".h") or name in generated[game]:
                raise ValueError("duplicate/invalid generated header")
            generated[game][name] = effective_header(locked_file(header, root).decode("utf-8-sig"), game)
    registrations = []
    for row in rows:
        for target in row["targets"]:
            if target.get("registration"):
                if row["decision"]["action"] != "adopt":
                    raise ValueError("a new registration requires an explicit adoption")
                registrations.append(dict(id=row["id"], selected=row["selected"], target=target))
    from rUGP.tools.images.register_bindings import register_headers
    registration_reports = register_headers(generated, registrations, root)
    baseline_files = dict(files)
    for row in rows:
        decision = row["decision"]
        if decision.get("action") not in ("adopt", "inherit", "defer") or not decision.get("evidence"):
            raise ValueError(f"{row['id']}: explicit adoption/retention decision required")
        targets = row["targets"]
        keys = [physical_target_key(t) for t in targets]
        if (len(set(keys)) != len(keys) or not keys
                or set(keys) != set(row["required_targets"])):
            raise ValueError(f"{row['id']}: required physical targets are incomplete")
        adopted = decision["action"] == "adopt"
        selected = row.get("selected")
        image = locked_file(selected, root) if adopted else None
        if adopted and png_info(image)[0] != selected["size"]:
            raise ValueError(f"{row['id']}: selected image dimensions changed")
        for target in targets:
            key = target["game"], safe_target(target["path"])
            windows_key = key[0], key[1].casefold()
            if windows_key in windows_targets and key not in files:
                raise ValueError("target path aliases another Windows file with different casing")
            windows_targets.add(windows_key)
            if key[0] not in generated:
                raise ValueError("target game lacks an explicit generated configuration")
            if target.get("integration") not in ("existing", "new") or not target.get("binding_evidence"):
                raise ValueError(f"{row['id']}: {key[0]}:{key[1]}: integration and binding evidence must be explicit")
            if target["transport"] == "crmt":
                expected_ruo = {"pm": "photonmelodies11.rio.ruo1", "pf": "photonflowers11.rio.ruo1"}[key[0]]
                if key[1] != expected_ruo or key not in baseline_files:
                    raise ValueError("CRmt target lacks the declared, game-loaded baseline RUO")
                from rUGP.formats.rio.ruo import read_footer
                read_footer(root / baseline_specs[key]["path"], 4)
                crmt = target["crmt"]
                source = crmt["source"]
                raw_key = source["raw_key"]
                physical = (key[0], int(raw_key, 0) if isinstance(raw_key, str) else int(raw_key))
                if physical in crmt_claims:
                    raise ValueError("duplicate/conflicting CRmt physical record adoption or retention")
                crmt_claims[physical] = row["id"]
                if crmt["id"] != row["id"] or crmt["game"] != key[0]:
                    raise ValueError("CRmt contract ID/game mismatch")
                if not adopted:
                    if key not in files:
                        raise ValueError("retained CRmt target is absent from baseline")
                else:
                    if crmt["selected_png"]["sha256"].lower() != selected["sha256"].lower():
                        raise ValueError("CRmt proof is not bound to the currently adopted PNG")
                resolved.append(dict(id=row["id"], target=target, decision=decision,
                                     selected_sha256=selected["sha256"] if adopted else None,
                                     native_display_verified=False))
                continue
            if target["transport"] not in ("ordinary", "special"):
                raise ValueError("unsupported transport: requires a new integration contract")
            native_payload = None
            if target["identity"].get("origin") == "existing-runtime-binding":
                identity = target["identity"]
                if (target["integration"] != "existing" or target["transport"] != "ordinary"
                        or target["language"]["mode"] != "translation"
                        or identity["selected_id"] != row["id"] or identity["game"] != key[0]
                        or identity["target"]["path"] != key[1]
                        or identity["target"]["size"] != target["placement"]["size"]):
                    raise ValueError("existing-runtime binding cannot authorize a new/shared/special or mismatched target")
                binding_report = authenticate_existing_binding(identity, root=root)
            elif target["identity"].get("origin") == "retained-native-candidate":
                from rUGP.tools.images.retained_binding import authenticate_retained_binding
                binding_report = authenticate_retained_binding(target, row['id'], targets, generated[key[0]], root, source_root)
            else:
                binding_report = None
                try:
                    native_payload = authenticate_identity(target["identity"], root)
                except (ValueError, OSError) as error:
                    raise ValueError(f"{row['id']}: {key[0]}:{key[1]}: {error}") from error
            if not target["identity"]["source_asset_id"].startswith(key[0] + ":"):
                raise ValueError("native identity belongs to a different game")
            try:
                selector_route = authenticate_selector(target, generated[key[0]],
                                                       source_root=source_root, siblings=targets)
            except ValueError as error:
                raise ValueError(f"{row['id']}: {key[0]}:{key[1]}: {error}") from error
            if not target.get("language") or not target.get("placement"):
                raise ValueError("language/context and placement contract are required")
            language = target["language"]
            if target["identity"].get("physical_binding_evidence") and language["context"] != target["identity"]["context_identity_key"]:
                raise ValueError("physical endpoint relationship belongs to a different selector context")
            if language.get("mode") not in ("translation", "shared") or "context" not in language:
                raise ValueError("explicit language relation and context are required")
            binding = runtime_image_binding(target)
            if not adopted:
                if key not in baseline_files:
                    raise ValueError("retained target is absent from baseline")
                data = baseline_files[key]
            else:
                data = image
                previous = target.get("previous")
                if key not in baseline_files:
                    if not (target["integration"] == "new" and target.get("registration")
                            and previous == {"exists": False}):
                        raise ValueError("missing baseline target requires an explicit new registration")
                else:
                    if previous is None or digest(baseline_files[key]) != previous["sha256"].lower():
                        raise ValueError("existing target baseline mismatch")
                    if png_info(baseline_files[key])[0] != selected["size"]:
                        raise ValueError("geometry change requires a new integration")
            size, rgba = png_info(data)
            placement = target["placement"]
            if (placement.get("size") != size or "clip" not in placement or placement["clip"] is not None
                    or placement.get("alpha") != "straight-rgba"):
                raise ValueError("invalid surface geometry/clip/alpha contract")
            claim = dict(id=row["id"], target=target, decision=decision,
                         png_sha256=digest(data), rgba_sha256=rgba, size=size,
                         adoption_applied=adopted, native_display_verified=False)
            if binding_report:
                claim["existing_binding"] = binding_report
            if selector_route:
                claim["selector_route"] = selector_route
            physical_claims = claims[key]
            if binding in physical_claims:
                other = physical_claims[binding]
                prior = other["target"]
                if (other["png_sha256"] != claim["png_sha256"]
                        or prior["identity"]["payload"]["sha256"].lower()
                        != target["identity"]["payload"]["sha256"].lower()
                        or prior["language"] != target["language"]
                        or prior["placement"] != target["placement"]
                        or prior.get("stable_identity") != target.get("stable_identity")):
                    raise ValueError(f"conflicting selections for shared target: {key}")
            elif physical_claims:
                other = next(iter(physical_claims.values()))
                prior = other["target"]
                if not (key[0] == "pm" and other["png_sha256"] == claim["png_sha256"]
                        and prior["transport"] == target["transport"] == "special"
                        and prior["integration"] == target["integration"] == "existing"
                        and prior["identity"]["codec"] == target["identity"]["codec"] == "Cr6Ti"
                        and prior["identity"]["source_asset_id"] == target["identity"]["source_asset_id"]
                        and all(existing[-1] != binding[-1] for existing in physical_claims)):
                    raise ValueError(f"conflicting bindings for shared target: {key}")
            physical_claims[binding] = claim
            payloads[key, binding] = native_payload
            files[key] = data
            resolved.append(claim)
    # The very same resolved rows drive file bytes and both effective hash tables.
    matched_bindings = set()
    for buildgame, headers in generated.items():
        for name, text in list(headers.items()):
            ordinary = re.fullmatch(r"photon_v6_(pf|pm)_exact_rgba_table.generated.h", name)
            table = ordinary[1] if ordinary else "special" if name == "photon_v6_special57_table.generated.h" else None
            if table is None:
                continue
            entries = table_rows(text, table)
            for entry in reversed(entries):
                key = entry["game"], entry["path"]
                if entry["game"] != buildgame:
                    continue
                physical_claims = claims.get(key)
                if physical_claims:
                    transport = "special" if table == "special" else "ordinary"
                    binding = (transport, entry["payload_bytes"], entry["payload_fnv1a64"],
                               entry["asset"], entry["context"])
                    claim = physical_claims.get(binding)
                    if not claim or claim["size"] != entry["size"] or (key, binding) in matched_bindings:
                        raise ValueError("target/table physical identity mismatch")
                    block = entry["block"]
                    for part, value in reversed(list(zip(ARRAY.finditer(block),
                            (claim["png_sha256"], claim["rgba_sha256"])))):
                        block = block[:part.start()] + c_array(value) + block[part.end():]
                    text = text[:entry["start"]] + block + text[entry["end"]:]
                    matched_bindings.add((key, binding))
                else:
                    if key not in files:
                        raise ValueError(f"effective table target missing from declared baseline: {key}")
                    data = files[key]
                    if (digest(data) != entry["png_sha256"]
                            or png_info(data) != (entry["size"], entry["rgba_sha256"])):
                        raise ValueError(f"inherited effective PNG mismatch: {key}")
            headers[name] = text
    for key, physical_claims in claims.items():
        for binding in physical_claims:
            if (key, binding) not in matched_bindings:
                raise ValueError(f"target has no effective runtime entry: {key}")
    return dict(files=files, generated=generated, rows=resolved, payloads=payloads,
                registrations=registration_reports)


def assemble(spec: dict, root: Path, output: Path, *, zig: Path | None = None,
             source_root: Path | None = None, include_root: Path | None = None,
             additional_native: list[dict] | None = None) -> dict:
    if output.exists():
        raise ValueError("output must be a new directory; residual files are never admitted")
    plan = resolve(spec, root, source_root=source_root)
    crmt_rows = [r["target"]["crmt"] for r in plan["rows"]
                 if r["target"]["transport"] == "crmt" and r["decision"]["action"] == "adopt"]
    crmt_results = []
    if crmt_rows:
        from rUGP.tools.images.integration_crmt import prepare_crmt_targets
        crmt_results = prepare_crmt_targets(crmt_rows, root=root)
    from rUGP.tools.resources.merge_records import read_baseline, validate_merge, merge_records
    baseline_specs = {(r["game"], r["target"]): r for r in spec["baseline"]["files"]}
    native_baselines = {}
    grouped = defaultdict(list)
    for raw, record, report in crmt_results:
        target = next(r["target"] for r in plan["rows"] if r["id"] == report["id"]
                      and r["target"]["game"] == report["game"] and r["target"]["transport"] == "crmt"
                      and r["target"]["crmt"]["object_id"] == report["object_id"])
        key = report["game"], target["path"]
        if key not in native_baselines:
            native_baselines[key] = read_baseline(baseline_specs[key], root)[1]
        previous = native_baselines[key]["records"].get(raw)
        expected = dict(exists=previous is not None)
        if previous:
            expected["record_sha256"] = digest(previous["record"])
        grouped[key].append(dict(game=key[0], target=key[1], raw_key=raw, record=record,
                                 expected_previous=expected, report=report))
    crmt_keys = set()
    for row in plan["rows"]:
        if row["target"]["transport"] == "crmt":
            raw = row["target"]["crmt"]["source"]["raw_key"]
            crmt_keys.add((row["target"]["game"], int(raw, 0) if isinstance(raw, str) else raw))
    for item in additional_native or []:
        if (item["game"], item["raw_key"]) in crmt_keys:
            raise ValueError("additional native resource conflicts with an adopted or retained CRmt target")
        grouped[item["game"], item["target"]].append(item)
    for key, replacements in grouped.items():
        if key not in baseline_specs:
            raise ValueError("native resource lacks declared baseline RUO")
        validate_merge(baseline_specs[key], replacements, root)
    output.mkdir(parents=True)
    for (game, target), data in plan["files"].items():
        path = output / "files" / game / target
        path.parent.mkdir(parents=True, exist_ok=True)
        if (game, target) not in grouped:
            path.write_bytes(data)
    ruo_reports = []
    for (game, target), replacements in grouped.items():
        path = output / "files" / game / target
        ruo_reports.append(merge_records(baseline_specs[game, target], replacements, root, path))
        plan["files"][game, target] = path.read_bytes()
    builds = []
    for game, headers in plan["generated"].items():
        folder = output / "generated" / game
        folder.mkdir(parents=True)
        for name, text in headers.items():
            (folder / name).write_text(text, encoding="utf-8", newline="\n")
        validate_exact_rgba_tables(folder)
        if zig is not None:
            runtime = Path(__file__).resolve().parents[2] / "runtime"
            command = [sys.executable, str(runtime / "build.py"), "--game", game,
                       "--zig", str(zig), "--generated-root", str(folder),
                       "--source-root", str(source_root or runtime / "src"),
                       "--include-root", str(include_root or runtime / "include"),
                       "--output", str(output / "files" / game / "Ages3ResT.dll"),
                       "--manifest", str(output / f"{game}-runtime-build.json"),
                       "--authorize-pinned-build"]
            if spec.get("runtime", {}).get("speaker_color_candidate", False):
                command.append("--speaker-color-candidate")
            if game == "pm" and spec.get("runtime", {}).get("pm_font_candidate", False):
                command.append("--pm-font-candidate")
            if spec.get("runtime", {}).get("diagnostic_native_trace", False):
                command.append("--diagnostic-native-trace")
            subprocess.run(command, check=True, capture_output=True, text=True)
            builds.append(json.loads((output / f"{game}-runtime-build.json").read_text(encoding="utf-8")))
            plan["files"][game, "Ages3ResT.dll"] = (output / "files" / game / "Ages3ResT.dll").read_bytes()
    replay_rows = []
    for number, row in enumerate(plan["rows"]):
        target = row["target"]
        route = row.get("selector_route", {})
        if route.get("status") == "dormant-legacy-special":
            continue
        pf_special = target['game'] == 'pf' and route.get('status') == 'active-native-special'
        if not ((target["game"] == "pm" and target["transport"] == "special"
                 and target["language"].get("translation_witness") is False)
                or (target["transport"] == "ordinary"
                    and target["language"]["mode"] == "shared") or pf_special):
            continue
        payload = target["identity"]["payload"]
        path = output / "replay-payloads" / f"{number:04d}.payload"
        path.parent.mkdir(exist_ok=True)
        key = target["game"], target["path"]
        path.write_bytes(plan["payloads"][key, runtime_image_binding(target)])
        replay = dict(id=row["id"], game=target["game"].upper(),
                      source_asset_id=target["identity"]["source_asset_id"], source_size=row["size"],
                      payload_path=path.relative_to(output).as_posix(), payload_bytes=payload["bytes"],
                      payload_fnv1a64=payload["fnv1a64"], payload_sha256=payload["sha256"],
                      relative_path=target["path"].removeprefix("PhotonR2Assets/v6/"),
                      png_sha256=row["png_sha256"], codec=target["identity"]["codec"])
        if target["game"] == "pm" and target["transport"] == "ordinary":
            replay.update(transport="ordinary")
        elif target["game"] == "pm":
            replay.update(stable_identity=target["stable_identity"],
                          context_identity_key=target["language"]["context"], translation_witness=False)
        elif pf_special:
            replay.update(transport='special', target_index=route['target_index'],
                          context_identity_key=route['context_identity_key'])
        replay_rows.append(replay)
    (output / "replay-bindings.json").write_text(json.dumps(dict(rows=replay_rows), indent=2), encoding="utf-8")
    report = dict(schema=SCHEMA, status="local_image_test_bundle", baseline=spec["baseline"]["id"],
                  contract_sha256=digest(json.dumps(spec, ensure_ascii=False, sort_keys=True).encode()),
                  baseline_anchors=spec["baseline"].get("anchors", []),
                  registrations=plan["registrations"],
                  scope_ids=spec["scope_ids"], rows=plan["rows"],
                  files=[dict(game=g, path=p, sha256=digest(data)) for (g, p), data in sorted(plan["files"].items())],
                  runtime_builds=builds, crmt=[r for _, _, r in crmt_results], ruo=ruo_reports,
                  generated=[dict(game=g, path=n, sha256=digest(t.encode("utf-8")))
                             for g, headers in plan["generated"].items() for n, t in headers.items()],
                  installed=False, native_display_verified=False, player_patch=False)
    (output / "manifest.json").write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    return report


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--zig", type=Path)
    parser.add_argument("--source-root", type=Path)
    parser.add_argument("--include-root", type=Path)
    args = parser.parse_args()
    report = assemble(json.loads(args.manifest.read_text(encoding="utf-8-sig")),
                      args.manifest.resolve().parent, args.output.resolve(), zig=args.zig,
                      source_root=args.source_root, include_root=args.include_root)
    print(json.dumps(dict(status=report["status"], rows=len(report["rows"]),
                          files=len(report["files"]), native_display_verified=False)))


if __name__ == "__main__":
    main()
