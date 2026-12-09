"""Add the old-save dialogue fix to a staged, pinned PF or PM runtime."""
import hashlib
from collections import Counter
from pathlib import Path
import struct

HERE = Path(__file__).resolve().parent


def units_for_script(text):
    if not text:
        return None
    if text.endswith("\x01"):
        text = text[:-1] + "\x02"
    # CMessBox compiles authored line breaks and optional wraps separately.
    text = text.replace("\n", "\x01").replace("\x03", "\x05")
    return units_for_vector(text)


def units_for_vector(text):
    if not text or any(ord(c) < 32 and c not in "\x01\x05" and
                       (c != "\x02" or i + 1 != len(text)) for i, c in enumerate(text)):
        return None
    raw = text.encode("utf-16-le")
    return struct.unpack(f"<{len(raw)//2}H", raw)


def identity(units):
    return tuple(c for c in units if c not in (1, 5))


def key(units):
    value = 14695981039346656037
    for unit in identity(units):
        value = ((value ^ unit) * 1099511628211) & 0xffffffffffffffff
    return value


def make_table(rows):
    translations = {}
    digests = {}
    conflicts = set()
    stats = Counter()

    def register(jp, old, new):
        pair = key(jp), key(old)
        exact = identity(jp), identity(old)
        if pair in digests and digests[pair] != exact:
            raise ValueError("Save cache text identity collision")
        digests[pair] = exact
        # A key shared by conflicting variants cannot identify a replacement.
        if pair in translations and translations[pair] != new:
            conflicts.add(pair)
        translations[pair] = new

    for previous_jp, previous_en, chinese, _sites in rows:
        stats["script_message_variants"] += 1
        jp, en, cn = (units_for_script(value) for value in (previous_jp, previous_en, chinese))
        if jp is None or en is None or cn is None or not 4 < len(cn) < 65530:
            stats["unsupported_or_short"] += 1
            continue
        # Earlier patches could serialize the Chinese text with every hard
        # break converted to a soft wrap. The runtime checks that exact form.
        register(jp, cn, (cn, True) if 1 in cn else None)
        register(jp, en, (cn, False) if identity(en) != identity(cn) and
                 identity(jp) != identity(en) else None)
    selected = {pair: cn for pair, cn in sorted(translations.items())
                if cn is not None and pair not in conflicts}
    stats["ambiguous_keys"] = len(conflicts)
    stats["replaceable_keys"] = len(selected)
    if not selected:
        raise ValueError("Missing old and new dialogue pairs")
    return selected, dict(stats)


def write_table(path, selection):
    pool, offsets, entries = [], {}, []
    for (jp, en), (cn, legacy_wraps) in selection.items():
        if cn not in offsets:
            offsets[cn] = len(pool)
            pool.extend(cn)
        entries.append(f"    {{UINT64_C(0x{jp:016x}),UINT64_C(0x{en:016x}),"
                       f"{offsets[cn]},{len(cn)},{int(legacy_wraps)}}},")
    chunks = ["    " + ",".join(map(str, pool[i:i+16])) + "," for i in range(0, len(pool), 16)]
    lines = ["static const SavedDialogueEntry photon_saved_dialogue_entries[] = {",
             *entries, "};", "static const uint16_t photon_saved_dialogue_text[] = {",
             *chunks, "};", ""]
    path.write_bytes("\n".join(lines).encode("ascii"))


def read_published_table(image, layout, rdata):
    """Recover the exact ordered key and text data from the pinned release."""
    entry = struct.Struct("<QQIHH")
    start, stop = rdata
    index = layout["entries_offset"]
    index_stop = index + layout["entries_count"] * entry.size
    pool = layout["text_offset"]
    pool_stop = pool + layout["text_units"] * 2
    if not start <= pool < pool_stop <= index < index_stop <= stop:
        raise ValueError("Invalid published saved-dialogue layout")

    selected = {}
    offsets = {}
    previous = (0, 0)
    next_offset = 0
    for jp, translation, offset, units, legacy in entry.iter_unpack(image[index:index_stop]):
        key_pair = jp, translation
        if key_pair <= previous or not 4 < units < 65530 or legacy not in (0, 1):
            raise ValueError("Invalid published saved-dialogue entry")
        if offset + units > layout["text_units"]:
            raise ValueError("Published saved-dialogue entry exceeds the text pool")
        text = struct.unpack_from(f"<{units}H", image, pool + offset * 2)
        if text not in offsets:
            offsets[text] = next_offset
            next_offset += units
        if offsets[text] != offset:
            raise ValueError("Published saved-dialogue text order changed")
        selected[key_pair] = text, bool(legacy)
        previous = key_pair
    if next_offset != layout["text_units"]:
        raise ValueError("Unreferenced published saved-dialogue text")
    return selected, {
        "replaceable_keys": len(selected),
        "source_runtime_sha256": layout["runtime_sha256"],
        "published_entries_sha256": hashlib.sha256(image[index:index_stop]).hexdigest(),
        "published_text_sha256": hashlib.sha256(image[pool:pool_stop]).hexdigest(),
    }


def _insert(text, anchor, addition, after=False):
    if text.count(anchor) != 1:
        raise ValueError(f"Expected a unique staged runtime anchor: {anchor}")
    return text.replace(anchor, anchor + addition if after else addition + anchor)


ABI = r'''
#include "photon_v6_save_dialogue.h"

extern void photon_v6_saved_dialogue_end(void);
static void __attribute__((naked,noinline,used)) saved_dialogue_abi(void) {
    __asm__ volatile(
        "pushfl\n\t"
        "lock incl " PHOTON_SAVE_HOOK_INFLIGHT "\n\t"
        "pushal\n\t"
        "pushl %ebx\n\t"
        "call _refresh_saved_dialogue\n\t"
        "addl $4, %esp\n\t"
        "popal\n\t"
        "lock decl " PHOTON_SAVE_HOOK_INFLIGHT "\n\t"
        "popfl\n\t"
        "movl 0x34(%ebx), %esi\n\t"
        "movl %ebx, %ecx\n\t"
        "ret\n\t"
        ".globl _photon_v6_saved_dialogue_end\n\t"
        "_photon_v6_saved_dialogue_end:\n\t");
}

'''

PREPARE = '''
        static const BYTE dialogue_expected[] = {
            0x8b,0x73,0x34,0x8b,0xcb,0x8b,0x13,0x8b,0xc6,
            0x56,0x83,0xc8,0x04,0x50,0xff,0x52,0x3c,
        };
        if (!prepare_save_hook(&saved_dialogue_hook, PHOTON_SAVE_DIALOGUE_RVA,
                dialogue_expected, sizeof(dialogue_expected), saved_dialogue_abi))
            return 0;
'''

def enable(source, game, selected, stats):
    native = source / "src/photon_v6_pf_native_runtime.c"
    s = native.read_text(encoding="utf8")
    load_rva, realloc_rva, speaker_rva = {
        "pf": (0xae117, 0x2163c8, 0xb4f70),
        "pm": (0xafdc7, 0x2183cc, 0xb6c10),
    }[game]
    definitions = (f"\n#define PHOTON_SAVE_DIALOGUE_RVA 0x{load_rva:x}\n"
                   f"#define PHOTON_SAVE_DIALOGUE_REALLOC_RVA 0x{realloc_rva:x}\n"
                   f"#define PHOTON_SAVE_DIALOGUE_SPEAKER_RVA 0x{speaker_rva:x}\n")
    s = _insert(s, "static CallHook save_language_hook, save_graph_hook;\n",
                "static CallHook saved_dialogue_hook;\n" + definitions, after=True)
    s = _insert(s, "static int prepare_save_hook(", ABI)
    s = _insert(s, "real_save_graph_entry = save_graph_hook.site + 5 + offset;\n", PREPARE, after=True)
    s = _insert(s, "    if (eip_inside(eip, save_language_hook.site", '''
    if (eip_inside(eip, saved_dialogue_hook.site, saved_dialogue_hook.site + 5) ||
        eip_inside(eip, saved_dialogue_abi, photon_v6_saved_dialogue_end))
        return 1;
''')
    for anchor, addition in (
        ("    if (good) good = install_save_hook(&save_language_hook) && install_save_hook(&save_graph_hook);\n",
         "    if (good) good = install_save_hook(&saved_dialogue_hook);\n"),
        ("        restore_save_hook(&save_graph_hook);\n",
         "        restore_save_hook(&saved_dialogue_hook);\n"),
        ("    if (good) good = restore_save_hook(&save_graph_hook) && restore_save_hook(&save_language_hook);\n",
         "    if (good) good = restore_save_hook(&saved_dialogue_hook);\n"),
    ):
        s = _insert(s, anchor, addition, after=anchor.startswith("    if (good) good = install"))
    for anchor, addition in (
        ("    if (save_graph_hook.installed) ++count;\n", "    if (saved_dialogue_hook.installed) ++count;\n"),
        ("    InterlockedExchange(&save_graph_hook.journaled,0);\n",
         "    InterlockedExchange(&saved_dialogue_hook.journaled,0);\n"),
    ):
        s = _insert(s, anchor, addition, after=True)
    for anchor in ("installed_hook_count()!=PHOTON_NATIVE_EXPECTED_HOOK_COUNT",
                   "(LONG)PHOTON_NATIVE_EXPECTED_HOOK_COUNT ||",
                   "native_expected_hook_count=PHOTON_NATIVE_EXPECTED_HOOK_COUNT;"):
        s = _insert(s, anchor, "").replace(anchor, anchor.replace(
            "PHOTON_NATIVE_EXPECTED_HOOK_COUNT", "(PHOTON_NATIVE_EXPECTED_HOOK_COUNT + 1U)"))
    native.write_bytes(s.encode("utf8"))

    production = source / "src/photon_v6_runtime_production.c"
    s = production.read_text(encoding="utf8")
    old_count = "#define PHOTON_PRODUCTION_NATIVE_HOOK_COUNT UINT32_C(11)"
    if s.count(old_count) != 2:
        raise ValueError("Unexpected production PF/PM native hook count")
    production.write_bytes(s.replace(old_count, old_count.replace("(11)", "(12)")).encode("utf8"))
    base = HERE.parent.parent / "include" / "photon_v6_save_dialogue.h"
    (source / "include" / base.name).write_bytes(base.read_bytes())
    table = source / "include" / "photon_saved_dialogue.generated.h"
    write_table(table, selected)
    return dict(stats, table_sha256=hashlib.sha256(table.read_bytes()).hexdigest())
