from __future__ import annotations

import html
import json
import math
import re
from pathlib import Path
from typing import Any, Iterable, Mapping

from PIL import Image, ImageDraw, ImageFont


FILTER_FIELDS = (
    "localization_decision",
    "content_role",
    "japanese_presence",
    "visual_family_id",
    "production_route",
    "payload_risk",
    "volume_label",
    "class",
)


def _safe_stem(value: str) -> str:
    return re.sub(r"[^A-Za-z0-9_.-]+", "_", value.replace(":0x", "_"))


def _checker(size: tuple[int, int], square: int = 12) -> Image.Image:
    width, height = size
    canvas = Image.new("RGBA", size, (245, 245, 245, 255))
    draw = ImageDraw.Draw(canvas)
    for y in range(0, height, square):
        for x in range(0, width, square):
            if (x // square + y // square) % 2:
                draw.rectangle((x, y, min(width, x + square) - 1, min(height, y + square) - 1), fill=(214, 214, 214, 255))
    return canvas


def _composite(image: Image.Image, color: tuple[int, int, int, int]) -> Image.Image:
    background = Image.new("RGBA", image.size, color)
    background.alpha_composite(image)
    return background.convert("RGB")


def render_review_asset(source: Path, output_dir: Path, asset_id: str) -> dict[str, str]:
    output_dir.mkdir(parents=True, exist_ok=True)
    stem = _safe_stem(asset_id)
    with Image.open(source) as opened:
        rgba = opened.convert("RGBA")

    preview = rgba.copy()
    preview.thumbnail((640, 360), Image.Resampling.LANCZOS)

    checker = _checker(preview.size)
    checker.alpha_composite(preview)
    light = _composite(preview, (255, 255, 255, 255))
    dark = _composite(preview, (24, 26, 30, 255))

    factor = max(1, math.ceil(320 / max(1, rgba.width)), math.ceil(96 / max(1, rgba.height)))
    factor = min(factor, 8)
    zoom_size = (rgba.width * factor, rgba.height * factor)
    if max(zoom_size) <= 1600:
        source_checker = _checker(rgba.size)
        source_checker.alpha_composite(rgba)
        zoom = source_checker.resize(zoom_size, Image.Resampling.NEAREST)
    else:
        zoom = checker.copy()

    names = {
        "checker": f"{stem}_checker.png",
        "light": f"{stem}_light.png",
        "dark": f"{stem}_dark.png",
        "zoom": f"{stem}_zoom{factor}x.png",
    }
    checker.convert("RGB").save(output_dir / names["checker"], optimize=True)
    if rgba.getchannel("A").getextrema()[0] < 255:
        light.save(output_dir / names["light"], optimize=True)
        dark.save(output_dir / names["dark"], optimize=True)
    else:
        names["light"] = names["checker"]
        names["dark"] = names["checker"]
    if zoom.size != checker.size:
        zoom.convert("RGB").save(output_dir / names["zoom"], optimize=True)
    else:
        names["zoom"] = names["checker"]
    return names


def write_contact_sheets(records: Iterable[Mapping[str, Any]], out_dir: Path, per_sheet: int = 24) -> list[str]:
    items = list(records)
    sheet_dir = out_dir / "contact_sheets" / "all_images"
    sheet_dir.mkdir(parents=True, exist_ok=True)
    generated: list[str] = []
    cols = 4
    cell_w, image_h, label_h = 320, 190, 78
    font = ImageFont.load_default()
    for sheet_index in range(math.ceil(len(items) / per_sheet)):
        chunk = items[sheet_index * per_sheet : (sheet_index + 1) * per_sheet]
        rows = math.ceil(len(chunk) / cols)
        canvas = Image.new("RGB", (cols * cell_w, rows * (image_h + label_h)), (238, 241, 244))
        draw = ImageDraw.Draw(canvas)
        for index, row in enumerate(chunk):
            x = (index % cols) * cell_w
            y = (index // cols) * (image_h + label_h)
            review = row.get("review_assets") or {}
            preview_rel = review.get("checker")
            preview_path = out_dir / "review_assets" / preview_rel if preview_rel else None
            draw.rectangle((x + 5, y + 5, x + cell_w - 5, y + image_h - 5), fill=(255, 255, 255), outline=(198, 205, 214))
            if preview_path and preview_path.exists():
                with Image.open(preview_path) as opened:
                    preview = opened.convert("RGB")
                    preview.thumbnail((cell_w - 20, image_h - 20), Image.Resampling.LANCZOS)
                    canvas.paste(preview, (x + (cell_w - preview.width) // 2, y + (image_h - preview.height) // 2))
            labels = (
                str(row.get("asset_id") or ""),
                f"{row.get('class')} {row.get('width')}x{row.get('height')} payload={row.get('payload_length')}",
                f"{row.get('localization_decision')} / {row.get('content_role')}",
                f"JP={row.get('japanese_presence')} {str(row.get('recognized_japanese') or '')[:24]}",
            )
            for line_index, line in enumerate(labels):
                draw.text((x + 9, y + image_h + 4 + line_index * 17), line, fill=(24, 29, 35), font=font)
        name = f"all_images_sheet_{sheet_index + 1:04d}.png"
        canvas.save(sheet_dir / name, optimize=True)
        generated.append(f"contact_sheets/all_images/{name}")
    return generated


def _filter_options(records: list[Mapping[str, Any]]) -> dict[str, list[str]]:
    return {
        field: sorted({str(row.get(field) or "") for row in records if str(row.get(field) or "")})
        for field in FILTER_FIELDS
    }


def _card(row: Mapping[str, Any], out_dir: Path) -> str:
    review = row.get("review_assets") or {}
    checker = review.get("checker") or ""
    checker_url = f"review_assets/{checker}" if checker else ""
    original_url = str(row.get("original_href") or checker_url).replace("\\", "/")
    attrs = " ".join(
        f"data-{field.replace('_', '-')}='{html.escape(str(row.get(field) or ''), quote=True)}'" for field in FILTER_FIELDS
    )
    search = " ".join(
        str(row.get(field) or "")
        for field in ("asset_id", "local_offset_hex", "recognized_japanese", "classification_evidence", "visual_family_id")
    ).lower()
    image_markup = (
        f"<a href='{html.escape(original_url, quote=True)}'><img loading='lazy' src='{html.escape(checker_url, quote=True)}' alt=''></a>"
        if checker_url
        else "<div class='missing'>preview missing</div>"
    )
    modes = " ".join(
        f"<a href='review_assets/{html.escape(value, quote=True)}'>{html.escape(key)}</a>"
        for key, value in review.items()
    )
    recognized = html.escape(str(row.get("recognized_japanese") or "未识别"))
    return (
        f"<article class='card' data-search='{html.escape(search, quote=True)}' data-asset-id='{html.escape(str(row.get('asset_id') or ''), quote=True)}' {attrs}>"
        f"{image_markup}<div class='modes'>{modes}</div>"
        f"<h3>{html.escape(str(row.get('asset_id') or ''))}</h3>"
        f"<p class='jp'>{recognized}</p>"
        f"<dl><dt>决定</dt><dd>{html.escape(str(row.get('localization_decision') or ''))}</dd>"
        f"<dt>用途</dt><dd>{html.escape(str(row.get('content_role') or ''))}</dd>"
        f"<dt>尺寸</dt><dd>{row.get('width')}x{row.get('height')}</dd>"
        f"<dt>payload</dt><dd>{row.get('payload_length')}</dd>"
        f"<dt>制作</dt><dd>{html.escape(str(row.get('production_route') or ''))}</dd>"
        f"<dt>风险</dt><dd>{html.escape(str(row.get('payload_risk') or ''))}</dd></dl>"
        f"<p class='evidence'>{html.escape(str(row.get('classification_evidence') or ''))}</p></article>"
    )


def _page(records: list[Mapping[str, Any]], stats: Mapping[str, Any], title: str, include_pass: bool) -> str:
    visible = records if include_pass else [row for row in records if not str(row.get("localization_decision") or "").startswith("pass_")]
    options = _filter_options(records)
    controls = ["<input id='search' type='search' placeholder='搜索 offset、日文或 family'>"]
    for field in FILTER_FIELDS:
        entries = "".join(f"<option value='{html.escape(value, quote=True)}'>{html.escape(value)}</option>" for value in options[field])
        controls.append(f"<label>{field}<select data-field='{field}'><option value=''>全部</option>{entries}</select></label>")
    cards = "".join(_card(row, Path(".")) for row in visible)
    stats_json = html.escape(json.dumps(dict(stats), ensure_ascii=False))
    return f"""<!doctype html>
<html lang='zh-CN'><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>
<title>{html.escape(title)}</title><style>
:root{{--bg:#f3f5f7;--panel:#fff;--text:#20242a;--muted:#647080;--line:#ccd3dc;--accent:#b51f58}}
*{{box-sizing:border-box}}body{{margin:0;background:var(--bg);color:var(--text);font:14px/1.45 Segoe UI,Microsoft YaHei,sans-serif}}
header{{position:sticky;top:0;z-index:5;background:#fff;border-bottom:1px solid var(--line);padding:14px 18px}}h1{{font-size:24px;margin:0 0 10px}}
.controls{{display:flex;gap:8px;flex-wrap:wrap;align-items:end}}label{{font-size:11px;color:var(--muted);display:grid;gap:3px}}
input,select{{height:34px;border:1px solid #aeb8c4;background:#fff;padding:5px 8px;border-radius:4px}}#search{{min-width:290px}}
main{{padding:16px}}.summary{{margin:0 0 14px;color:var(--muted)}}.grid{{display:grid;grid-template-columns:repeat(auto-fill,minmax(286px,1fr));gap:12px}}
.card{{background:var(--panel);border:1px solid var(--line);border-radius:6px;padding:10px;min-width:0}}.card img{{width:100%;height:190px;object-fit:contain;background:#fff;display:block}}
.card h3{{font:600 14px Consolas,monospace;margin:8px 0 2px;overflow-wrap:anywhere}}.jp{{font-size:17px;margin:3px 0;color:#74143d;min-height:25px}}
.modes{{display:flex;gap:9px;margin-top:5px;font-size:12px}}.modes a{{color:#165b88}}dl{{display:grid;grid-template-columns:58px 1fr;margin:7px 0;gap:2px 6px}}dt{{color:var(--muted)}}dd{{margin:0;overflow-wrap:anywhere}}
.evidence{{border-top:1px solid #e1e5ea;padding-top:6px;color:var(--muted);font-size:12px}}.missing{{height:190px;display:grid;place-items:center;background:#222;color:#fff}}
@media(max-width:640px){{header{{position:static}}#search{{min-width:100%;width:100%}}main{{padding:10px}}}}
</style></head><body><header><h1>{html.escape(title)}</h1><div class='controls'>{''.join(controls)}</div></header>
<main><p class='summary' id='summary' data-stats='{stats_json}'>显示 {len(visible)} / {len(records)} 张</p><section class='grid'>{cards}</section></main>
<script>
const cards=[...document.querySelectorAll('.card')], search=document.querySelector('#search'), selects=[...document.querySelectorAll('select[data-field]')];
function apply(){{const q=search.value.trim().toLowerCase();let shown=0;for(const card of cards){{let ok=!q||card.dataset.search.includes(q);for(const select of selects){{if(!select.value)continue;const key=select.dataset.field.replaceAll('_','-');if(card.dataset[key]!==select.value)ok=false}}card.hidden=!ok;if(ok)shown++}}document.querySelector('#summary').textContent=`显示 ${{shown}} / ${{cards.length}} 张`;}}
search.addEventListener('input',apply);selects.forEach(item=>item.addEventListener('change',apply));
</script></body></html>"""


def write_html(records: Iterable[Mapping[str, Any]], out_dir: Path, stats: Mapping[str, Any]) -> None:
    out_dir.mkdir(parents=True, exist_ok=True)
    materialized = list(records)
    (out_dir / "index.html").write_text(_page(materialized, stats, "PF 需汉化与审核总览 20260710", False), encoding="utf-8")
    (out_dir / "all_images.html").write_text(_page(materialized, stats, "PF 全部 2680 张图片审计 20260710", True), encoding="utf-8")
