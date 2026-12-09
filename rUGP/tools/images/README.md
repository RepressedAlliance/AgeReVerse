# rUGP image tools

The cross-format entry point is [`resources.integrate`](../../docs/resource-integration.md):
images, native records and videos share one collision-checked cumulative RUO.

For explicit adoption pointers, physical targets, actual package baselines and
isolated runtime test bundles, use [`integrate_bundle`](../../docs/image-integration.md).
It generates matching PNG/table/RUO manifests and never publishes or installs a
player patch. CRmt contracts and shared Surface replays are linked from that guide.

- [光子开机声明页 v3](boot-notice-v3.md) · 用审核底图复现 PF／PM 底部署名。
- [PF 篇章标题配方](photon_chapter_titles/README.md) · 《继承》《赎罪》与樱花篇的横幅、缩略图和全屏标题。

## PM production regression

```powershell
python -m rUGP.tools.images.verify_pm_production --zig "X:\zig\zig.exe" --output "X:\checks\new-pm-regression"
```

The static review builder (`build_static_review.py`) and its asset-map exporter produced the
[2026-09-09 review catalog](../../evidence/photon/images/static-review-20260909/README.md).
Both were archived on 2026-12-09; their last version, with the full input rules, is at
[commit `4309290`](https://github.com/RepressedAlliance/AgeReVerse/blob/4309290513a766701d35b7c60f792832f031ef23/rUGP/tools/images/README.md).

The 光子旋律 regression requires Windows and Zig 0.16.0. It exercises real production
admission and sidecar surface transactions; it does not execute the proprietary
decoder or run a game. See the [failure analysis](../../docs/postmortems/pm-image-admission-20260909.md).

## Resource tools

### Private CRip008 binding replay

```powershell
python -m rUGP.tools.images.replay_crip008_routes --manifest "X:\private\manifest.json" --pf-root "X:\games\PF" --pm-root "X:\games\PM" --zig "X:\zig\zig.exe" --output "X:\checks\new-crip008-replay"
```

Requires Windows, Zig 0.16.0, the private installation manifest with detailed
`runtime_identity` entries, original archives, and installed exact sidecars.
The runner verifies record/payload/PNG hashes and runs the production C
prepare/commit functions for each detailed CRip008 binding. It does not start
or modify a game. Output includes private payloads and executables: keep the
whole output directory local and ignored. A failed run's `progress.json` is
not a completed report; require `verification.json` and zero required failures.

Each binding receives 48 cases: direct/indexed entry, both stride signs, tight
or padded rows, exact length, +2/+3/+4 bytes, wrong identity, and mutation
between prepare/commit. +2/+3 rejection is recorded as a safe coverage gap;
it is not evidence of a retail caller failure. Tests check pixel identity,
outside-rectangle preservation, row/outer guards, and no premature writes.
Runtime initialization, assembly wrappers, original decoders and actual caller
arguments are outside this fixture. See the [runtime validation guide](../../docs/postmortems/runtime-validation.md).

### Native call sites, diagnostics and trace reconciliation

```powershell
python -m rUGP.tools.images.replay_cr6ti_routes --manifest "X:\private\manifest.json" --pf-root "X:\games\PF" --pm-root "X:\games\PM" --zig "X:\zig\zig.exe" --output "X:\checks\new-cr6ti-replay"
python -m rUGP.tools.images.verify_native_sites --pf-exe "X:\games\PF\Muv-Luv_PF.exe" --pm-exe "X:\games\PM\Muv-Luv_PM.exe" --zig "X:\zig\zig.exe" --output "X:\checks\new-native-sites"
python -m rUGP.tools.images.prepare_native_diagnostics --zig "X:\zig\zig.exe" --output "X:\checks\new-diagnostics"
python -m rUGP.tools.images.reconcile_native_trace --manifest "X:\private\manifest.json" --trace "X:\capture\session.ndjson" --game PF --capture-build-sha256 <captured-DLL-SHA256> --output "X:\checks\new-trace-report"
```

These commands never install DLLs or launch games. Cr6Ti replay authenticates
payloads and installed sidecars, tests both C decoder entry families, active-scope
and decoder-member recovery, copy and blend modes, stride directions and row
padding. Owner objects and original decoder writes are synthetic. Five standard
records and four inline parents lack predeclared whole-record hashes; payload
SHA-256/FNV and parsed geometry remain required. Newly measured record hashes
are labelled accordingly. Keep output payloads and binaries local and ignored.

The site fixture maps EXE bytes as non-executable data and invokes actual native
and selector preconditions with one-byte negative controls. Four assembly decoder
wrappers run with a synthetic decoder and disabled write gate, checking registers,
return values, stack arguments and in-flight balance. This does not execute the
original decoder or test a live selector owner graph.

Diagnostic preparation builds each game twice using existing instrumentation;
output DLLs are diagnostic-only and remain local. The trace stops at 8,192 events
per process. Before a future capture, select the game/session, record its DLL
identity, and preserve/restore the normal installed file. A capped or untriggered
capture cannot establish full coverage. Preparation failures and commit outcomes
are logged; a successful decision snapshot alone does not establish that
preparation or writing succeeded.

Native diagnostic events retain the selector decisions already obtained at
Load, Surface and special prepare/commit. They include language state/generation,
target and payload identity, object generation, exact-scope flags and native
binding sequence. They do not issue extra selector queries. PM language
establishment, witness bootstrap and identity revocation also produce events
after the selector lock is released. Source identifiers use a restricted JSON-safe
alphabet; context identities are fingerprints. These fields are diagnostic-only;
the normal runtime has no trace writer. The special commit event reports success
as `overlay_status=1`; ordinary commits use `0`. Reconciliation accepts each
event's own status only with successful write/readback fields and never upgrades
a historical capture to current-build acceptance.

Reconciliation requires one identified capture, matches exact identities (plus
labelled CRip008 zero-padding candidates), and credits a commit only with
successful write/readback fields. Identical repeated events are not double-counted;
contradictory sessions are rejected. Unseen, ambiguous and failed bindings remain
separate. See the [runtime validation guide](../../docs/postmortems/runtime-validation.md).

### Other tools

- `rugp-tools decode-record` ([rUGP/native](../../native/README.md)) is the read-only first-step tool: combine an exact ICI-catalogued volume/offset/extent with the matching supported codec and create a review PNG plus portable JSON evidence. [`decode_record.py`](decode_record.py) keeps the shared Python helpers (`read_exact_extent`, `decode_record`, `write_new_outputs`).
- `rugp-tools export-crmt-layers` exports **all inline CRmti layers** from an exact, SHA-256-locked CRmt extent to a new directory. It does not fetch external references or treat mips as animation frames.
- `rugp-tools decode-crmti` handles a class-confirmed standalone CRmti extent at its full serialized dimensions; its framing differs from an inline child.
- `rugp-tools inspect-crimp` ([C source](../../native/src/tools/inspect_crimp.c)) reports typed properties from one exact CRimp extent. It never generates a PNG or infers an owner from adjacency.
- [`check_localized_image.py`](check_localized_image.py) measures dimensions, transparency and RGBA changes outside explicitly allowed text regions. Mechanical success is not translation or runtime acceptance.
- [`replace_crmt.py`](replace_crmt.py) regenerates all template mips, checks native capacity and independently decodes a new standalone replacement. It does not install or inject it.
- `rugp-tools verify-route-closure` ([C source](../../native/src/tools/verify_route_closure.c)) verifies the frozen 1,490-row Photon route closure.
- [`audit_installed_routes.py`](audit_installed_routes.py) reads both locale banks from the installed ICI/RIO and current RUO. It compares those exact records with the approved sidecars and native textures in the image bundle.
- [`build_saved_route_table.py`](build_saved_route_table.py) emits the compatible bidirectional save-reference table. It leaves conflicting art, class changes and different placements in its report for review.
- [`verify_pm_production.py`](verify_pm_production.py) reproduces the 光子旋律 7/9-hook admission failure and verifies the repair using only a synthetic Windows host and artwork.
- [`verify_binding_order.py`](verify_binding_order.py) checks pooled decoder address reuse in PF/PM and the PM generated-table admission contract, including rejected witness-range, duplicate-payload and stable-ID changes. [`verify_pf_load_order.py`](verify_pf_load_order.py) checks first/cached PF special-image loads when identity becomes available at Surface. Both accept `--source-root`, `--include-root` and `--generated-root` to test the selected final runtime inputs; `--previous-native-source` adds a failing old-source control. These are synthetic process fixtures, not game validation. The PF fixture supplies synthetic artwork and bypasses selector lifecycle preparation; neither executes the proprietary decoder or the complete live assembly write chain.

Codec implementations and their proven boundaries live in [`rUGP/formats/images`](../../formats/images/README.md). These tools do not infer a locale peer, choose a writer or authorize a package merely because an image decodes successfully.

See the [CRmt family workflow](../../docs/crmt-family.md) for CLI examples, locale pairing, external-image boundaries, metadata pitfalls and release gates.
`rugp-tools decode-record --codec crmt` returns the top preview only; use `rugp-tools export-crmt-layers` for the complete inline chain.
