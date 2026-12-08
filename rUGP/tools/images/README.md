# rUGP image tools

The cross-format entry point is [`resources.integrate`](../../docs/resource-integration.md):
images, native records and videos share one collision-checked cumulative RUO.

For explicit adoption pointers, physical targets, actual package baselines and
isolated runtime test bundles, use [`integrate_bundle`](../../docs/image-integration.md).
It generates matching PNG/table/RUO manifests and never publishes or installs a
player patch. CRmt contracts and shared Surface replays are linked from that guide.

- [光子开机声明页 v3](boot-notice-v3.md) · 用审核底图复现 PF／PM 底部署名。
- [PF 篇章标题配方](photon_chapter_titles/README.md) · 《继承》《赎罪》与樱花篇的横幅、缩略图和全屏标题。

## Current static review

```powershell
python -m rUGP.tools.images.build_static_review --catalog "X:\review-input\catalog.json" --asset-map "X:\review-input\PRIVATE-asset-map.json" --font "X:\fonts\cjk.ttf" --output "X:\review-output\new-review" --atlas --columns 10
python -m rUGP.tools.images.verify_pm_production --zig "X:\zig\zig.exe" --output "X:\checks\new-pm-regression"
```

The first tool needs Pillow and an explicit local font with the required glyphs.
It performs no game discovery or installation. Its schema is documented by the
[current metadata catalog](../../evidence/photon/images/static-review-20260909/README.md).
The private asset map is a JSON object mapping each uppercase SHA-256 to a local
filename (absolute, or relative to that map). Generate it with the
[provenance exporter](../provenance/export_static_review.py). Do not commit it.

The `official.jp`/`official.en` labels identify edition use, not visible language.
Verify them against language slots, indices/script selection and shared/fallback
routes before export; the renderer authenticates files, dimensions and pixels,
not language-route provenance. Provide lettering, partial translation/romanization,
reuse and Chinese-scope explanations in existing notes or attachments.
For verified English reuse, `official.en` may reference the actual reused Japanese/
shared image identity; no separate file or invented object is needed. Retain the
route explanation, and never fill a missing English role by copying Japanese
merely because the mapping is unknown.
The legacy `shared_native` flag validates equal decoded pixels only. Both edition
roles remain visible with an equality label; this does not prove shared resource
identity. Missing or unclassified counterparts remain explicitly unresolved.

Missing, changed or wrongly sized inputs and falsely declared equal-pixel
images fail validation before rendering. Existing output directories are rejected.
If generation fails, its partial output directory is not a finished review: use
a new directory on retry and require `verification.json`. Cards retain equal scale
across each row's edition panels but are thumbnails, not native-resolution QA.
An additional unclassified official image is shown in a fourth panel when a
confirmed Japanese reference already occupies the first one. Declared counts
must match the complete row set; an omitted row cannot silently retain stale totals.
The atlas streams horizontal strips; `--columns` accepts 1–10. Derived PNGs and
HTML are local-only artifacts. The HTML uses no external service or library.

版本归属先按语言槽、索引／脚本选择和共用／回退关系核实，不根据图内文字填写
`official.jp`／`official.en`。此工具核对文件、尺寸和像素，不自动验证语言路由。
`shared_native` 沿用旧字段名，仅验证解码像素相同；页面保留日英两个版本用途，
不将同像素升级为共用同一资源。图内语言、局部英译／罗马字、沿用关系与中文处理范围
可用现有备注或附件补充，未核实对应不能写成不存在。
已核实英文路由沿用日版／共用图时，`official.en` 可引用实际沿用的图片身份，不必另造
文件或对象；说明对应路由依据。关系未确认时不能自动复制日文身份来补英文栏。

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

- [`trace_pending_script_references.py`](trace_pending_script_references.py) re-reads the 13 source-archive owners of the first capture's 40 CRip008 and four 光子旋律 load-only follow-ups. It verifies typed resource fields, bounded helper calls, mapping-table bytes and source-hash-matched Chinese scene cues. Run with `--census-root <private-census-directory> --output <report.json>`. Static registration does not establish a runtime draw; see the [entry-point report](../../docs/postmortems/pending-hook-entry-points-20260909.md).
- [`decode_record.py`](decode_record.py) is the read-only first-step tool: combine an exact ICI-catalogued volume/offset/extent with the matching supported codec and create a review PNG plus portable JSON evidence.
- [`export_crmt_layers.py`](export_crmt_layers.py) exports **all inline CRmti layers** from an exact, SHA-256-locked CRmt extent to a new directory. It does not fetch external references or treat mips as animation frames.
- [`decode_crmti.py`](decode_crmti.py) handles a class-confirmed standalone CRmti extent at its full serialized dimensions; its framing differs from an inline child.
- [`inspect_crimp.py`](inspect_crimp.py) reports typed properties from one exact CRimp extent. It never generates a PNG or infers an owner from adjacency.
- [`check_localized_image.py`](check_localized_image.py) measures dimensions, transparency and RGBA changes outside explicitly allowed text regions. Mechanical success is not translation or runtime acceptance.
- [`replace_crmt.py`](replace_crmt.py) regenerates all template mips, checks native capacity and independently decodes a new standalone replacement. It does not install or inject it.
- [`sanitize_route_closure.py`](sanitize_route_closure.py) projects a private route-working set into the path-redacted public route contract.
- [`verify_route_closure.py`](verify_route_closure.py) verifies the frozen 1,490-row Photon route closure.
- [`audit_installed_routes.py`](audit_installed_routes.py) reads both locale banks from the installed ICI/RIO and current RUO. It compares those exact records with the approved sidecars and native textures in the image bundle.
- [`build_saved_route_table.py`](build_saved_route_table.py) emits the compatible bidirectional save-reference table. It leaves conflicting art, class changes and different placements in its report for review.
- [`build_static_review.py`](build_static_review.py) verifies a portable current catalog against explicit local images, then generates categorized HTML cards and an optional streamed full PNG atlas.
- [`verify_pm_production.py`](verify_pm_production.py) reproduces the 光子旋律 7/9-hook admission failure and verifies the repair using only a synthetic Windows host and artwork.
- [`verify_binding_order.py`](verify_binding_order.py) checks pooled decoder address reuse in PF/PM and the PM generated-table admission contract, including rejected witness-range, duplicate-payload and stable-ID changes. [`verify_pf_load_order.py`](verify_pf_load_order.py) checks first/cached PF special-image loads when identity becomes available at Surface. Both accept `--source-root`, `--include-root` and `--generated-root` to test the selected final runtime inputs; `--previous-native-source` adds a failing old-source control. These are synthetic process fixtures, not game validation. The PF fixture supplies synthetic artwork and bypasses selector lifecycle preparation; neither executes the proprietary decoder or the complete live assembly write chain.

Codec implementations and their proven boundaries live in [`rUGP/formats/images`](../../formats/images/README.md). These tools do not infer a locale peer, choose a writer or authorize a package merely because an image decodes successfully.

See the [CRmt family workflow](../../docs/crmt-family.md) for CLI examples, locale pairing, external-image boundaries, metadata pitfalls and release gates.
`decode_record --codec crmt` returns the top preview only; use `export_crmt_layers` for the complete inline chain.

## Legacy PF UI review

The July 2026 PF workflow classifies locally decoded UI images, builds a review
atlas and groups items that still need translation. It is intended for archived
inputs from that workflow. Run the current static review above for the current
catalog.

```powershell
python -m rUGP.tools.images.pf_ui_reclassification --decode-dir "X:\legacy\decode" --old-classification "X:\legacy\classification_manifest.json" --out-dir "X:\legacy\artifacts\photon_resource_inventory\pf_ui_reclassification_20260710"
python -m rUGP.tools.images.pf_must_translate_review --repo-root "X:\legacy"
```

The first command requires Pillow, a decode inventory with its local images,
and the legacy classification manifest. Match those inputs to the same source
snapshot. The second command expects the complete archived 557-item review
queue and its translation data in the original directory layout below
`--repo-root`. Keep those inputs and the generated images and pages local.
