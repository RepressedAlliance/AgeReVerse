# PF Chronicles Inheritance title

The scripts named here were archived on 2026-12-09; their last version is at [commit `4309290`](https://github.com/RepressedAlliance/AgeReVerse/tree/4309290513a766701d35b7c60f792832f031ef23/rUGP/evidence/photon/images/menu-r54/pf-inheritance). `parameters.json` and the PNGs stay here.

`render_inheritance.py` renders the PF chapter title and selection thumbnail from
the supplied Japanese originals and the prepared textless PNGs. It uses the
project's Noto Serif SC variable font and the settings in `parameters.json`.
The clean plates, registered ImageGen inputs and visual comparison are in the
local `继承重做/B线` and `继承重做/B线工作` handoff folders.

Run with Python, Pillow, NumPy and SciPy.

```text
python -B prepare_plates.py --source <originals> --registered <registered-patches> --out <plates>
python -B render_inheritance.py --source <originals> --plates <plates> --out <output>
```

Use the G1277 and G458 mappings in `../PF.json` for integration. Both aliases
of each image use the same replacement PNG. Rebuild the runtime image checksum
table against the integrated payload.
