# Speaker colours: match Chinese names against the active style list

`千鶴` → `千鹤`, `純夏` → `纯夏` and `みちる` → `美知留` change the displayed name. The original engine matcher can then miss its Japanese alias and leave the name white. Translating the label does not automatically extend colour lookup.

## Use the current native style

Replacing a root default alias table did not establish that it became the active game's table. The runtime instead tries original matching first, then retries an exact reviewed Chinese name through its Japanese counterpart against the **current** native alias list. The native style entry supplies colour and effects; the hook does not rewrite the palette, dialogue, save data or style order, and does not grow the native 32-WCHAR alias storage.

Both pinned executables use a 217-byte UTF-16 matcher: displayed name in ECX, colon-separated aliases in EDX and boolean result in EAX.

| Game | Matcher RVA | CALL RVA | Original CALL bytes |
| --- | --- | --- | --- |
| PF | `0xB4E80` | `0xB4FEA` | `E8 91 FE FF FF` |
| PM | `0xB6B30` | `0xB6C8A` | `E8 A1 FE FF FF` |

The proxy verifies the host hash, instruction context and original target before replacing that CALL. Matcher SHA-256: `2C9D152FA5885E8EBD76CB6595D99DC1EA2FA2783FE29CD0E85EE5FDCBD4DF97`. Addresses are version-specific; see [runtime build options](../../runtime/README.md) for configuration and package identities.

## Refresh the restored message's style

Loading a save restores the Japanese and Translation message vectors, including their cached speaker style operands. Startup resume uses the same archive reader. Switching the text language displays the other vector. These paths do not rerun the name matcher for an already compiled message.

The first 0.2.1 build refreshed the speaker operand only after a legacy text replacement. Already translated records could retain style 1, the native default. The archive also stores vectors beginning with `0, 0x0a, layout, 0x0b, style`, so the leading zero must be kept in the vector and skipped when computing the legacy text identity. In a PM No.19 trace, the cached operands were 1 for `沃肯` and 62 for `ウォーケン`. No.20 held 1 for `速濑` and 24 for `速瀬`. The old refresh left both caches unchanged. Normal generation of the PF No.77 line matched `千鹤` against `榊:千鶴:Chizuru` and selected style 38.

With saved-dialogue repair and speaker colours enabled together, the archive hook refreshes a default Translation operand from the bracketed name, using the native selector and the same hooked matcher as normal dialogue. This also prepares the Translation cache when the save opens in Japanese. The paired text keys and exact soft-wrap check still govern legacy text replacement. The feature-disabled build retains the historical archive path.

## Rebind text repairs instead of overwriting whole records

Malformed `姓名【正文】` must be restored to `【姓名】「正文」`; a missing speaker wrapper must also be restored. Run `rugp-tools rebase-speaker-prefix-repairs` on the effective destination record and give its output entries to the native-field writer (`rugp-tools build-crsa-native-increment` or `build-crsa-native-volume-patch`). It preserves current body wording and U+0003/U+000A decisions, rejects other drift, and treats already repaired fields as no-ops.

Do not copy an old complete RIO/RUO over newer layout work. PM later-volume edits retain the fixed-extent storage route. The known JP/EN speaker discrepancy is still separate from colour matching; see [source alignment](../../../docs/research/localization/source-alignment.md).

## Check both matches and non-matches

Run the original matcher with native aliases, reviewed Chinese aliases and a source name that has no matching style. Recognize numeric prefixes such as `3:` and `10:` without swallowing the actual name. Sample colour restoration has been confirmed in both games; it does not establish every old-save transition, backlog state or newly added name. Test these conditions when changing aliases or integrating a new build.
