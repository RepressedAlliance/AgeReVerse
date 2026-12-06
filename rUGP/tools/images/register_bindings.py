"""Extend explicit image configuration from source-authenticated registrations.

Registration authority is a declared static binding contract with locked source
evidence. It does not certify a retail draw or reinterpret artwork approval.
"""
from __future__ import annotations

import json
from pathlib import Path
import re


def _replace_pf_special(headers: dict, target: dict, authority: dict) -> None:
    from rUGP.tools.images.integrate_bundle import SPECIAL, table_rows

    identity, language = target['identity'], target['language']
    payload = identity['payload']
    previous = authority.get('replaces_payload', {})
    if (authority.get('admission') != 'active-native-special-replacement'
            or language['mode'] != 'shared' or identity['codec'] != 'Cr6Ti'
            or type(previous.get('bytes')) is not int
            or not re.fullmatch(r'[0-9A-F]{16}', previous.get('fnv1a64', ''))):
        raise ValueError('PF special rebinding requires the exact prior physical identity')
    name = 'photon_v6_special57_table.generated.h'
    table = headers[name]
    entries = [entry for entry in table_rows(table, 'special') if entry['game'] == 'pf']
    matches = [entry for entry in entries if entry['asset'] == identity['source_asset_id']]
    if len(matches) != 1:
        raise ValueError('PF special source must select one loader row')
    entry = matches[0]
    if (entry['path'] != target['path'] or entry['context'] != language['context']
            or entry['size'] != target['placement']['size']
            or entry['payload_bytes'] != previous['bytes']
            or entry['payload_fnv1a64'] != previous['fnv1a64']):
        raise ValueError('PF special loader baseline differs from the declared prior binding')
    block = entry['block']
    match = SPECIAL.search(block)
    assert match is not None  # table_rows parsed this same block with SPECIAL.
    block = block[:match.start(5)] + (
        f"{payload['bytes']}U, UINT64_C(0x{payload['fnv1a64'].upper()}") + block[match.end(6):]
    headers[name] = table[:entry['start']] + block + table[entry['end']:]


def register_headers(generated: dict, registrations: list[dict], root: Path) -> list[dict]:
    # Local import avoids making the existing v1 image entry depend on this
    # extension until an explicitly declared registration is present.
    from rUGP.tools.images.integrate_bundle import (
        BLOCK, authenticate_identity, c_array, digest, locked_file,
        png_info, safe_target, table_rows,
    )
    results, physical = [], set()
    for item in sorted(registrations, key=lambda r: (r["target"]["game"], r["target"].get("stable_identity", 0), r["id"])):
        target, selected = item["target"], item["selected"]
        game, transport = target["game"], target["transport"]
        identity, language = target["identity"], target["language"]
        existing = target["integration"] == "existing"
        shared_ordinary = transport == "ordinary" and language["mode"] == "shared"
        if shared_ordinary and game == "pm" and identity["codec"] != "CRip008":
            raise ValueError("PM shared ordinary registration only supports CRip008")
        if target["integration"] != "new" and not (existing and shared_ordinary):
            raise ValueError("registration requires a new binding or an existing shared ordinary binding")
        if transport not in ("ordinary", "special"):
            raise ValueError("registration requires an ordinary or special binding")
        payload = identity["payload"]
        authenticate_identity(identity, root)
        data = locked_file(selected, root)
        size, rgba = png_info(data)
        if size != selected["size"] or target["placement"]["size"] != size:
            raise ValueError("registered source/adoption geometry differs")
        registration = target["registration"]
        authority = json.loads(locked_file(registration["authority"], root))
        expected = dict(game=game, source_asset_id=identity["source_asset_id"],
                        payload_bytes=payload["bytes"], payload_fnv1a64=payload["fnv1a64"].upper(),
                        payload_sha256=payload["sha256"].lower(), codec=identity["codec"],
                        size=size, transport=transport, language_mode=language["mode"],
                        context=language["context"])
        if authority.get("schema") != "photon-static-binding-authority/v1" or any(
                authority.get(key) != value for key, value in expected.items()):
            raise ValueError("registration authority differs from the exact source/route contract")
        evidence = authority.get("evidence", [])
        if not evidence:
            raise ValueError("new binding lacks locked static source/caller evidence")
        for proof in evidence:
            locked_file(proof, root)
        key = (game, payload["bytes"], payload["fnv1a64"].upper())
        if key in physical:
            raise ValueError("duplicate registration payload identity")
        physical.add(key)
        headers = generated[game]
        path = safe_target(target["path"])
        if transport == "ordinary":
            if language["mode"] != "translation" and not shared_ordinary:
                raise ValueError("new shared bindings require separately reviewed language admission")
            # A Translation endpoint must have explicit exclusive-route evidence;
            # a differently named PNG or an _en suffix cannot establish it.
            if shared_ordinary:
                if (authority.get('admission') != 'translation-state-required'
                        or authority.get(f'requires_{game}_language_lease') is not True
                        or identity['codec'] not in ('Cr6Ti', 'CRip008')):
                    raise ValueError('shared registration lacks an exact Translation language lease')
            elif authority.get("admission") != "exclusive-translation-endpoint":
                raise ValueError("ordinary registration lacks exclusive Translation authority")
            wanted = f"PhotonR2Assets/v6/sidecars/{game.upper()}/{payload['bytes']:010d}_{payload['fnv1a64'].upper()}.png"
            if path != wanted:
                raise ValueError("ordinary registration path differs from the production loader")
            name = f"photon_v6_{game}_exact_rgba_table.generated.h"
            text = headers[name]
            entries = table_rows(text, game)
            prior = [row for row in entries if (row["payload_bytes"], row["payload_fnv1a64"]) == key[1:]]
            if existing:
                if (len(prior) != 1 or prior[0]["size"] != size
                        or prior[0]["png_sha256"] != target.get("previous", {}).get("sha256", "").lower()
                        or authority.get("existing_sidecar_requires_lease") is not True):
                    raise ValueError("existing shared route differs from its authorized baseline")
            else:
                if prior:
                    raise ValueError("identity already registered; update its existing route explicitly")
                block = ("    {\n" + f"        UINT32_C({payload['bytes']}), UINT64_C(0x{payload['fnv1a64'].upper()}),\n"
                         + f"        UINT32_C({size[0]}), UINT32_C({size[1]}),\n"
                         + f"        {c_array(digest(data))},\n        {c_array(rgba)},\n    }},")
                blocks = {(r["payload_bytes"], r["payload_fnv1a64"]): r["block"] for r in entries}
                blocks[key[1:]] = block
                text = text[:entries[0]["start"]] + "\n".join(blocks[k] for k in sorted(blocks)) + text[entries[-1]["end"]:]
                text, count = re.subn(rf"(photon_v6_{game}_exact_rgba_count\s*=\s*UINT32_C\()\d+(\))",
                                     lambda m: m[1] + str(len(blocks)) + m[2], text)
                if count != 1:
                    raise ValueError("ordinary generated count layout changed")
                headers[name] = text
            if shared_ordinary:
                lease_name = f'photon_v6_{game}_shared_image_table.h'
                count_name = f'PHOTON_V6_{game.upper()}_SHARED_IMAGE_COUNT'
                array_name = f'photon_v6_{game}_shared_images'
                type_name = f'PhotonV6{game.title()}SharedImageIdentity'
                lease = headers.get(lease_name, '')
                pattern = r'\{\s*(\d+)U,\s*(\d+)U,\s*UINT64_C\(0x([0-9a-fA-F]+)\),\s*(\{[^}]+\})\s*\}'
                entries = list(re.finditer(pattern, lease))
                count_match = re.search(rf'#define {count_name} (\d+)', lease)
                if count_match is None or int(count_match[1]) != len(entries):
                    raise ValueError('shared lease table count/layout changed')
                if any((int(m[2]), m[3].upper()) == key[1:] for m in entries):
                    raise ValueError('shared lease identity is already registered')
                codec = {'Cr6Ti': 1, 'CRip008': 2}[identity['codec']]
                entry = f"\n    {{ {codec}U, {payload['bytes']}U, UINT64_C(0x{payload['fnv1a64'].upper()}), {c_array(payload['sha256'])} }},"
                if entries:
                    insert = lease.index(',', entries[-1].end()) + 1
                    lease = lease[:insert] + entry + lease[insert:]
                else:
                    if lease.count('#endif') != 1 or array_name in lease:
                        raise ValueError('empty shared lease header layout changed')
                    declaration = ('#include <stdint.h>\n'
                        f'typedef struct {type_name} {{\n'
                        '    uint32_t codec; uint32_t payload_bytes; uint64_t payload_fnv1a64;\n'
                        '    uint8_t payload_sha256[32];\n'
                        f'}} {type_name};\n'
                        f'static const {type_name} {array_name}[] = {{'
                        + entry + '\n};\n')
                    lease = lease.replace('#endif', declaration + '#endif')
                lease = re.sub(rf'(#define {count_name} )\d+',
                               lambda m: m[1] + str(len(entries) + 1), lease)
                headers[lease_name] = lease
        elif game == 'pf':
            _replace_pf_special(headers, target, authority)
        else:
            if game != "pm" or language["mode"] != "shared" or language.get("translation_witness") is not False:
                raise ValueError("new special registrations require PM shared, non-witness admission")
            if authority.get("admission") != "translation-state-required":
                raise ValueError("special registration lacks explicit language admission")
            reuse_sidecar = registration.get("reuse_existing_sidecar") is True
            ordinary_path = path.startswith("PhotonR2Assets/v6/sidecars/PM/")
            if not path.startswith("PhotonR2Assets/v6/payload/PM/") and not (reuse_sidecar and ordinary_path):
                raise ValueError("special registration must use a declared PM payload path")
            selector_name = "photon_v6_pm_special40_table.generated.h"
            selector = headers[selector_name]
            entries = list(BLOCK.finditer(selector))
            if not entries:
                raise ValueError("empty PM selector table")
            stable = target["stable_identity"]
            if stable != len(entries) + 1:
                raise ValueError("new PM stable identity must append to the current table")
            if not re.search(r"PHOTON_V6_PM_TRANSLATION_WITNESS_FIRST_INDEX UINT32_C\(39\)", selector) or not re.search(
                    r"PHOTON_V6_PM_TRANSLATION_WITNESS_COUNT UINT32_C\(11\)", selector):
                raise ValueError("PM witness range changed")
            for entry in entries:
                m = re.search(r"(\d+)U,\s*UINT64_C\(0x([0-9A-Fa-f]+)\)", entry[0])
                if m and (int(m[1]), m[2].upper()) == key[1:]:
                    raise ValueError("selector payload is already registered")
            source, context = identity["source_asset_id"], language["context"]
            if not re.fullmatch(r"[A-Za-z0-9:_.-]+", source) or not re.fullmatch(r"[A-Za-z0-9:_.-]+", context):
                raise ValueError("registration identifiers are outside the C literal alphabet")
            selector_entry = ("\n    {\n" + f"        {payload['bytes']}U, UINT64_C(0x{payload['fnv1a64'].upper()}),\n"
                              + f"        {c_array(payload['sha256'])},\n"
                              + f'        "{source}", "{context}", {stable}U\n    }},')
            insert = entries[-1].end()
            headers[selector_name] = selector[:insert] + selector_entry + selector[insert:]
            special_name = "photon_v6_special57_table.generated.h"
            special = headers[special_name]
            existing = table_rows(special, "special")
            if any((r["game"], r["payload_bytes"], r["payload_fnv1a64"]) == key for r in existing):
                raise ValueError("special loader binding already exists")
            path_owners = table_rows(headers["photon_v6_pm_exact_rgba_table.generated.h"], "pm") if ordinary_path else existing
            siblings = [r for r in path_owners if r["game"] == game and r["path"].casefold() == path.casefold()]
            if siblings:
                if not reuse_sidecar:
                    raise ValueError("special sidecar path already exists")
                if any((r["size"], r["png_sha256"], r["rgba_sha256"]) !=
                       (size, digest(data), rgba) for r in siblings):
                    raise ValueError("reused special sidecar differs from its existing binding")
            elif reuse_sidecar:
                raise ValueError("the requested existing sidecar has no current binding")
            relative = path.removeprefix("PhotonR2Assets/v6/").replace("/", "\\\\")
            entry = ("\n    {\n" + f'        "{source}",\n        "{context}",\n        L"{relative}",\n'
                     + f"        2U, {payload['bytes']}U, UINT64_C(0x{payload['fnv1a64'].upper()}),\n"
                     + f"        {size[0]}U, {size[1]}U,\n        {c_array(digest(data))},\n        {c_array(rgba)},\n"
                     + "        1U, 1U, 0U\n    },")
            insert = existing[-1]["end"]
            headers[special_name] = special[:insert] + entry + special[insert:]
        results.append(dict(id=item["id"], game=game, path=path, transport=transport,
                            source_asset_id=identity["source_asset_id"],
                            authority_sha256=registration["authority"]["sha256"],
                            proof_scope="declared-static-binding-contract", native_display_verified=False))
    return results
