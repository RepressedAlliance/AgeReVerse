# Public rUGP tools

Only portable, supported commands live here. Format implementations live in `rUGP/formats/`; production runtime and packaging have their own directories. Format-level command-line tools are C subcommands of `rugp-tools`; see [`../native/README.md`](../native/README.md).

- `text/export_translation_sources.py`: export/check public portable translation tables from a sealed private audit.
- `text/export_reviewed_translation.py`: deterministically redact a complete reviewed comparison table to stable identity, exact source-text hash, and translated text; the 57,547-row Photon authorities use this path.
- [`rugp-tools extract-crsa-text`](text/README.md): consume a read-only RIO catalog plus explicit local volume bindings and emit a local CRsa source audit and/or hash-only translation template.
- The one-off provenance tools (Photon V6 archive verification, portable snapshot export, locale-binding audit and CRmt evidence exporters) were archived on 2026-12-09; their last version is at [commit `4309290`](https://github.com/RepressedAlliance/AgeReVerse/tree/4309290513a766701d35b7c60f792832f031ef23/rUGP/tools/provenance).
- `catalog/rio_inventory.py`: read an ICI plus user-supplied RIO volumes and export the logical resource/type/volume/offset/extent catalog without modifying game files.
- `rugp-tools decode-record`, `decode-crmti` and `export-crmt-layers` ([C tool](../native/README.md), see [images](images/README.md)): turn one exact catalogued Cr6Ti/CRip007/CRip008/CRmt/CRmti extent into review PNGs and a portable metadata report without writing the archive. `images/decode_record.py` keeps the shared Python helpers.
- `rugp-tools verify-route-closure`: prove that all 1,490 approved Photon image identities have an authenticated translation-peer or shared/common semantic endpoint.
- [`fonts/repair_pm_vertical_metrics.py`](fonts/README.md): reproduce the fix for the known PM font's vertical metrics, pinned to its historical input/output digests; not a general font repair tool.
- `runtime/rebind_photon_font.py`: replace the one pinned font SHA-256 inside a known Photon runtime's read-only data and write a new candidate; runtime checks stay enabled and nothing is installed. See the [PF font coverage postmortem](../docs/postmortems/pf-font-coverage-20260914.md).
- [`video/`](video/README.md): offline CRsi tools to extract, losslessly export, edit, encode and verify story videos from locally held resources.

Historical probes, per-image candidate builders, runtime bisects and developer-machine installers were deliberately not promoted. Their lasting conclusions are in docs, production code, manifests, and tests.
