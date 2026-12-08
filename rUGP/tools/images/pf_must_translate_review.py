from __future__ import annotations

import argparse
import html
import json
from collections import Counter, defaultdict
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Iterable, Mapping


REVIEW_STATES = ("needed", "not_needed", "question", "undecided")

CATEGORY_LABELS = {
    "menu_action_buttons": "右键/系统菜单动作按钮",
    "title_and_navigation": "标题页、开始与返回导航",
    "display_settings": "显示模式与画面设置",
    "skip_auto_settings": "跳过、自动播放与保存行为设置",
    "language_settings": "语言选择与语言设置",
    "audio_settings": "音量与角色语音设置",
    "system_notifications": "保存等系统提示",
    "extras_gallery_controls": "相册、鉴赏与 Extras 控件",
    "control_legends": "操作说明与按键图例",
    "embedded_return_controls": "大图内嵌返回/关闭控件",
    "other_functional_ui": "其他功能性日文 UI",
    "intertitles_dates_locations": "过场标题、日期与地点卡",
    "story_extras_information_cards": "剧情/Extras 信息卡与说明页",
    "story_banners_labels": "剧情横幅与短标签",
    "story_extras_full_pages": "剧情/Extras 全屏文字页",
    "caution_information": "注意事项与重要信息页",
    "gameplay_information_pages": "玩法、系统与操作说明页",
    "story_newspaper_documents": "剧情报纸与文档画面",
    "embedded_story_text": "图中嵌入且影响理解的日文",
    "other_story_information": "其他剧情信息图",
    "character_name_cards": "角色名卡",
}

CATEGORY_ORDER = {name: index for index, name in enumerate(CATEGORY_LABELS)}

CORE_LABELS = {
    "functional_ui": "功能 UI",
    "story_information": "剧情与信息",
    "character_identity": "角色身份",
}

MENU_ACTION_TEXT = {
    "クイックセーブ",
    "セーブ",
    "オプション",
    "スキップ",
    "バックログ",
    "閉じる",
    "クイックロード",
    "ロード",
    "テキストを消す",
    "自動送り",
    "タイトル",
}

TITLE_NAV_TEXT = {
    "ゲームに戻る",
    "戻る",
    "タイトル選択へ",
    "最初から始める",
    "続きから",
}

DISPLAY_TEXT = {
    "フルスクリーン",
    "ウィンドウ",
    "高度な設定",
    "画面モード",
    "画面サイズ",
    "デフォルト設定",
}

SKIP_AUTO_TEXT = {
    "する",
    "しない",
    "短い",
    "普通",
    "長い",
    "既読のみ",
    "全て",
    "全ての操作で停止",
    "メニューから停止",
    "スキップ停止",
    "自動送り停止",
    "音声スキップ",
    "自動送り待ち時間",
    "自動スキップの停止",
    "自動送りの停止",
    "自動クイックセーブ　選択肢",
    "自動クイックセーブ　チャプター",
    "自動クイックセーブロード直前",
    "自動スキップモード",
}

LANGUAGE_TEXT = {
    "日本語",
    "英語",
    "ゲーム内画面の言語設定",
    "テキストの言語設定",
    "ゲーム内の画像言語の選択",
    "ドリルパンチ / 日本語",
}

AUDIO_TEXT = {
    "全体ボリューム",
    "BGMボリューム",
    "SEボリューム",
    "Voiceボリューム",
    "キャラ別音声 ON/OFF",
}

NOTIFICATION_TEXT = {"クイックセーブしました"}
EXTRAS_TEXT = {"アルバムモード"}

BUTTON_STATE_ORDER = {"dark": 0, "normal": 1, "bright": 2, "unknown": 3, "": 4}
BUTTON_TEXT_ORDER = {
    text: index
    for index, text in enumerate(
        (
            "クイックセーブ",
            "セーブ",
            "オプション",
            "スキップ",
            "スキップ停止",
            "自動送り",
            "自動送り停止",
            "バックログ",
            "閉じる",
            "クイックロード",
            "ロード",
            "テキストを消す",
            "タイトル",
        )
    )
}

VISUAL_SUITE_LABELS = {
    "hex_302_medium_buttons": "302×72 中型六边形按钮套装",
    "hex_244_small_buttons": "244×65 小型六边形按钮套装",
    "hex_340_right_menu_buttons": "340×128 右键菜单按钮套装",
    "nonhex_game_menu_labels_214x60": "214×60 游戏菜单标签套装",
    "nonhex_wide_menu_labels_460x64": "460×64 宽菜单标签套装",
    "nonhex_small_panel_188x60": "188×60 小型菜单面板套装",
    "nonhex_wide_text_label_380x52": "380×52 宽文字标签套装",
    "nonhex_rio002_compact_labels_220x43": "220×43 紧凑标签套装",
}


def _asset_id(volume_label: str, offset: int) -> str:
    return f"{volume_label}:0x{offset:08X}"


def load_translation_lookup(path: Path) -> dict[str, dict[str, Any]]:
    payload = json.loads(path.read_text(encoding="utf-8"))
    items = payload.get("items", payload) if isinstance(payload, dict) else payload
    result: dict[str, dict[str, Any]] = {}
    for item in items:
        volume = str(item.get("volume_label") or "unknown")
        offset = int(item.get("local_offset") or 0)
        result[_asset_id(volume, offset)] = {
            "jp_text": str(item.get("jp_text") or ""),
            "zh_text": str(item.get("zh_text") or ""),
            "translation_confidence": str(item.get("translation_confidence") or ""),
            "translation_note": str(item.get("translation_note") or ""),
        }
    return result


def load_shape_lookup(path: Path | None) -> dict[str, dict[str, Any]]:
    if path is None or not path.exists():
        return {}
    payload = json.loads(path.read_text(encoding="utf-8"))
    result: dict[str, dict[str, Any]] = {}
    for item in payload.get("items", []):
        volume = str(item.get("volume_label") or "unknown")
        offset_hex = str(item.get("local_offset_hex") or "0")
        asset_id = _asset_id(volume, int(offset_hex, 16))
        result[asset_id] = {
            "shape_group": str(item.get("shape_group") or ""),
            "visual_group": str(item.get("visual_group") or ""),
            "visual_decision": str(item.get("visual_decision") or ""),
        }
    return result


def load_button_state_lookup(path: Path | None) -> dict[str, dict[str, Any]]:
    if path is None or not path.exists():
        return {}
    payload = json.loads(path.read_text(encoding="utf-8"))
    result: dict[str, dict[str, Any]] = {}

    def add(item: Mapping[str, Any], button_id: str = "") -> None:
        if int(item.get("width") or 0) != 340 or int(item.get("height") or 0) != 128:
            return
        volume = str(item.get("volume_label") or "unknown")
        offset_hex = str(item.get("local_offset_hex") or "0")
        theme = str(item.get("inferred_theme") or "unknown")
        state = str(item.get("inferred_status") or "unknown")
        asset_id = _asset_id(volume, int(offset_hex, 16))
        result[asset_id] = {
            "button_id": button_id,
            "button_theme": theme,
            "button_state": state,
            "button_suite_id": f"right_click_340:{theme}",
            "button_suite_label": (
                "340×128 右键菜单 · 暖色套（暗/普通/亮）"
                if theme == "warm"
                else "340×128 右键菜单 · 冷色套（暗/普通/亮）"
                if theme == "cool"
                else "340×128 右键菜单 · 主题待确认"
            ),
        }

    for group in payload.get("groups", []):
        button_id = str(group.get("button_id") or "")
        for item in group.get("all_exact_variants", []):
            add(item, button_id)
    for item in payload.get("nearby_overlay_candidates", []):
        if int(item.get("width") or 0) == 340 and int(item.get("height") or 0) == 128:
            add(item)
    return result


def _functional_category(row: Mapping[str, Any], jp_text: str) -> str:
    if jp_text in MENU_ACTION_TEXT:
        return "menu_action_buttons"
    if jp_text in TITLE_NAV_TEXT:
        return "title_and_navigation"
    if jp_text in DISPLAY_TEXT:
        return "display_settings"
    if jp_text in SKIP_AUTO_TEXT:
        return "skip_auto_settings"
    if jp_text in LANGUAGE_TEXT:
        return "language_settings"
    if jp_text in AUDIO_TEXT:
        return "audio_settings"
    if jp_text in NOTIFICATION_TEXT:
        return "system_notifications"
    if jp_text in EXTRAS_TEXT:
        return "extras_gallery_controls"
    evidence = str(row.get("classification_evidence") or "").lower()
    recognized = str(row.get("recognized_japanese") or "")
    if "gallery control legend" in evidence:
        return "extras_gallery_controls"
    if "control legend" in evidence or "voice-playback" in evidence:
        return "control_legends"
    if "tiny japanese back" in evidence or "tiny japanese return" in evidence:
        return "embedded_return_controls"
    if "戻" in recognized:
        return "embedded_return_controls"
    return "other_functional_ui"


def _story_category(row: Mapping[str, Any]) -> str:
    old_category = str(row.get("old_ui_category") or "")
    width = int(row.get("width") or 0)
    height = int(row.get("height") or 0)
    evidence = str(row.get("classification_evidence") or "").lower()
    if old_category == "needs_translation_intertitle_date":
        return "intertitles_dates_locations"
    if old_category == "needs_translation_story_cards":
        if "gameplay/information" in evidence:
            return "gameplay_information_pages"
        if height <= 100:
            return "story_banners_labels"
        return "story_extras_information_cards"
    if "newspaper" in evidence:
        return "story_newspaper_documents"
    if old_category == "review_japanese_in_art":
        return "embedded_story_text"
    if "full japanese caution" in evidence:
        return "caution_information"
    if "gameplay/information" in evidence:
        return "gameplay_information_pages"
    if (width, height) == (1024, 600):
        return "story_extras_full_pages"
    if width >= 900 and height >= 600:
        return "gameplay_information_pages"
    if width >= 500 and height >= 200:
        return "story_extras_information_cards"
    return "other_story_information"


def _production_note(category: str, route: str) -> str:
    if category == "character_name_cards":
        return "按同一名卡模板批量替换姓名；先确认官方译名，再逐张编码并 roundtrip。"
    if route == "deterministic_small_text":
        return "小字透明素材：暂不使用整图 image-gen；按原字体层次重建文字，优先减少颜色残差并逐张 roundtrip。"
    if category in {"menu_action_buttons", "title_and_navigation"}:
        return "完整按钮：用原图做 image-gen 编辑，只改文字并保留轮廓、比例、花纹和状态；再选最接近原图且满足 payload 的编码候选。"
    if category in {"intertitles_dates_locations", "story_banners_labels"}:
        return "短标题/日期卡：整图 image-gen 或系列模板；保持版式，编码后逐张核对文字与背景。"
    return "整图 image-gen 为主，不拼回旧日文区域；恢复必要 alpha 后在 payload 预算内编码，并以 roundtrip 作为实机前检查图。"


def _review_group(row: Mapping[str, Any], category: str) -> str:
    if row.get("core_area") == "functional_ui":
        if row.get("button_suite_id"):
            return f"button_suite:{row['button_suite_id']}"
        if row.get("visual_group"):
            return f"visual_suite:{row['visual_group']}"
        if row.get("functional_suite_id"):
            return f"functional_suite:{row['functional_suite_id']}"
    if category == "character_name_cards":
        return f"character:{row.get('visual_family_id') or row.get('asset_id')}"
    family = str(row.get("visual_family_id") or "")
    if family:
        return f"{category}:{family}"
    width = int(row.get("width") or 0)
    height = int(row.get("height") or 0)
    return f"{category}:{row.get('volume_label')}:{width}x{height}"


def _group_label(row: Mapping[str, Any], category: str) -> str:
    if row.get("core_area") == "functional_ui":
        if row.get("button_suite_label"):
            return str(row["button_suite_label"])
        if row.get("button_suite_id"):
            theme = str(row.get("button_theme") or "unknown")
            theme_label = {"warm": "暖色套", "cool": "冷色套"}.get(theme, "主题待确认")
            return f"340×128 右键菜单 · {theme_label}（暗/普通/亮）"
        visual_group = str(row.get("visual_group") or "")
        if visual_group:
            return VISUAL_SUITE_LABELS.get(visual_group, visual_group)
        if row.get("functional_suite_label"):
            return str(row["functional_suite_label"])
    if category == "character_name_cards":
        family = str(row.get("visual_family_id") or row.get("asset_id"))
        return f"名卡视觉系列 {family.removeprefix('family:')}"
    width = int(row.get("width") or 0)
    height = int(row.get("height") or 0)
    family = str(row.get("visual_family_id") or row.get("asset_id"))
    return f"{width}×{height} · {family.removeprefix('family:')}"


def _assign_functional_suites(records: list[dict[str, Any]], gap_limit: int = 0x200000) -> None:
    pending: dict[tuple[str, int, int], list[dict[str, Any]]] = defaultdict(list)
    for row in records:
        if row.get("core_area") != "functional_ui":
            continue
        if row.get("button_suite_id") or row.get("visual_group"):
            continue
        key = (
            str(row.get("volume_label") or "unknown"),
            int(row.get("width") or 0),
            int(row.get("height") or 0),
        )
        pending[key].append(row)
    for (volume, width, height), rows in pending.items():
        ordered = sorted(rows, key=lambda row: int(row.get("local_offset") or 0))
        clusters: list[list[dict[str, Any]]] = []
        for row in ordered:
            offset = int(row.get("local_offset") or 0)
            if not clusters or offset - int(clusters[-1][-1].get("local_offset") or 0) > gap_limit:
                clusters.append([row])
            else:
                clusters[-1].append(row)
        for cluster in clusters:
            start = int(cluster[0].get("local_offset") or 0)
            end = int(cluster[-1].get("local_offset") or 0)
            suite_id = f"{volume}:{width}x{height}:0x{start:08X}"
            suite_label = f"{width}×{height} UI 套装 · {volume} 0x{start:08X}–0x{end:08X}"
            for row in cluster:
                row["functional_suite_id"] = suite_id
                row["functional_suite_label"] = suite_label


def enrich_records(
    records: Iterable[Mapping[str, Any]],
    translation_lookup: Mapping[str, Mapping[str, Any]],
    shape_lookup: Mapping[str, Mapping[str, Any]] | None = None,
    button_lookup: Mapping[str, Mapping[str, Any]] | None = None,
) -> list[dict[str, Any]]:
    shape_lookup = shape_lookup or {}
    button_lookup = button_lookup or {}
    enriched: list[dict[str, Any]] = []
    for source in records:
        row = dict(source)
        asset_id = str(row.get("asset_id") or "")
        translation = dict(translation_lookup.get(asset_id, {}))
        jp_text = str(translation.get("jp_text") or row.get("recognized_japanese") or "")
        zh_text = str(translation.get("zh_text") or "")
        role = str(row.get("content_role") or "")
        if role == "functional_ui":
            category = _functional_category(row, jp_text)
        elif role == "story_information":
            category = _story_category(row)
        elif role == "character_identity":
            category = "character_name_cards"
        else:
            raise ValueError(f"unsupported must-translate role for {asset_id}: {role}")
        route = str(row.get("production_route") or "")
        row.update(translation)
        row.update(shape_lookup.get(asset_id, {}))
        row.update(button_lookup.get(asset_id, {}))
        if role == "functional_ui" and row.get("button_suite_id"):
            category = "menu_action_buttons"
        row.update(
            {
                "core_area": role,
                "core_area_label": CORE_LABELS.get(role, role),
                "detail_category": category,
                "detail_category_label": CATEGORY_LABELS[category],
                "recommended_method": _production_note(category, route),
                "review_decision": "undecided",
            }
        )
        enriched.append(row)
    _assign_functional_suites(enriched)
    for row in enriched:
        category = str(row["detail_category"])
        row["review_group_id"] = _review_group(row, category)
        row["review_group_label"] = _group_label(row, category)
    enriched.sort(
        key=lambda row: (
            CATEGORY_ORDER[str(row["detail_category"])],
            str(row["review_group_label"]),
            BUTTON_STATE_ORDER.get(str(row.get("button_state") or ""), 9),
            BUTTON_TEXT_ORDER.get(str(row.get("jp_text") or ""), 99),
            str(row.get("volume_label") or ""),
            int(row.get("local_offset") or 0),
        )
    )
    return enriched


def validate_detailed_records(records: Iterable[Mapping[str, Any]], expected_count: int) -> None:
    materialized = list(records)
    if len(materialized) != expected_count:
        raise ValueError(f"expected {expected_count} detailed records, got {len(materialized)}")
    seen: set[str] = set()
    for row in materialized:
        asset_id = str(row.get("asset_id") or "")
        if asset_id in seen:
            raise ValueError(f"duplicate detailed asset: {asset_id}")
        seen.add(asset_id)
        for field in ("detail_category", "review_group_id", "recommended_method"):
            if not row.get(field):
                raise ValueError(f"missing {field} for {asset_id}")


def category_statistics(records: Iterable[Mapping[str, Any]]) -> dict[str, Any]:
    items = list(records)
    return {
        "total": len(items),
        "core_areas": dict(Counter(str(row["core_area"]) for row in items)),
        "detail_categories": dict(Counter(str(row["detail_category"]) for row in items)),
        "review_groups": len({str(row["review_group_id"]) for row in items}),
        "production_routes": dict(Counter(str(row.get("production_route") or "") for row in items)),
        "payload_risks": dict(Counter(str(row.get("payload_risk") or "") for row in items)),
    }


def _decision_buttons(scope: str) -> str:
    labels = {
        "needed": "需要",
        "not_needed": "不需要",
        "question": "有疑问",
        "undecided": "未决定",
    }
    return "".join(
        f"<button type='button' class='decision' data-scope='{scope}' data-state='{state}'>{labels[state]}</button>"
        for state in REVIEW_STATES
    )


def _card(row: Mapping[str, Any]) -> str:
    review_assets = row.get("review_assets") or {}
    checker = str(review_assets.get("checker") or "")
    image_url = f"review_assets/{checker}" if checker else ""
    original_url = str(row.get("original_href") or image_url).replace("\\", "/")
    asset_id = str(row.get("asset_id") or "")
    search = " ".join(
        str(row.get(field) or "")
        for field in (
            "asset_id",
            "local_offset_hex",
            "jp_text",
            "zh_text",
            "detail_category_label",
            "review_group_label",
            "classification_evidence",
        )
    ).lower()
    image = (
        f"<a href='{html.escape(original_url, quote=True)}'><img loading='lazy' src='{html.escape(image_url, quote=True)}' alt=''></a>"
        if image_url
        else "<div class='missing'>预览缺失</div>"
    )
    jp_text = html.escape(str(row.get("jp_text") or row.get("recognized_japanese") or "未识别"))
    zh_text = html.escape(str(row.get("zh_text") or "中文待定"))
    return (
        f"<article class='asset-card' data-asset-id='{html.escape(asset_id, quote=True)}' "
        f"data-group-id='{html.escape(str(row['review_group_id']), quote=True)}' "
        f"data-core-area='{html.escape(str(row['core_area']), quote=True)}' "
        f"data-category='{html.escape(str(row['detail_category']), quote=True)}' "
        f"data-route='{html.escape(str(row.get('production_route') or ''), quote=True)}' "
        f"data-risk='{html.escape(str(row.get('payload_risk') or ''), quote=True)}' "
        f"data-search='{html.escape(search, quote=True)}'>{image}"
        f"<div class='card-body'><h4>{html.escape(asset_id)}</h4>"
        f"<p class='translation'><span>{jp_text}</span><b>→</b><span>{zh_text}</span></p>"
        f"<dl><dt>尺寸</dt><dd>{row.get('width')}×{row.get('height')}</dd>"
        f"<dt>payload</dt><dd>{row.get('payload_length')}</dd>"
        f"<dt>格式</dt><dd>{html.escape(str(row.get('class') or ''))}</dd>"
        f"<dt>制作</dt><dd>{html.escape(str(row.get('production_route') or ''))}</dd>"
        f"<dt>套装</dt><dd>{html.escape(str(row.get('button_theme') or row.get('visual_group') or row.get('functional_suite_id') or ''))}</dd>"
        f"<dt>状态</dt><dd>{html.escape(str(row.get('button_state') or ''))}</dd>"
        f"<dt>风险</dt><dd>{html.escape(str(row.get('payload_risk') or ''))}</dd></dl>"
        f"<div class='decision-row item-decisions'>{_decision_buttons('item')}</div></div></article>"
    )


def render_review_html(records: Iterable[Mapping[str, Any]]) -> str:
    items = list(records)
    grouped: dict[str, dict[str, list[Mapping[str, Any]]]] = defaultdict(lambda: defaultdict(list))
    for row in items:
        grouped[str(row["core_area"])][str(row["review_group_id"])].append(row)
    sections: list[str] = []
    core_order = {"functional_ui": 0, "story_information": 1, "character_identity": 2}
    for core_area in sorted(grouped, key=lambda name: core_order.get(name, 99)):
        section_items = [row for rows in grouped[core_area].values() for row in rows]
        group_markup: list[str] = []
        for group_id, group_items in sorted(
            grouped[core_area].items(), key=lambda pair: str(pair[1][0]["review_group_label"])
        ):
            first = group_items[0]
            if first.get("button_suite_id"):
                group_items = sorted(
                    group_items,
                    key=lambda row: (
                        BUTTON_STATE_ORDER.get(str(row.get("button_state") or ""), 9),
                        BUTTON_TEXT_ORDER.get(str(row.get("jp_text") or ""), 99),
                        int(row.get("local_offset") or 0),
                    ),
                )
            else:
                group_items = sorted(group_items, key=lambda row: int(row.get("local_offset") or 0))
            category_labels = sorted(
                {str(row["detail_category_label"]) for row in group_items},
                key=lambda label: min(
                    CATEGORY_ORDER[str(row["detail_category"])]
                    for row in group_items
                    if str(row["detail_category_label"]) == label
                ),
            )
            cards = "".join(_card(row) for row in group_items)
            group_markup.append(
                f"<section class='review-group' data-group-id='{html.escape(group_id, quote=True)}'>"
                f"<div class='group-head'><div><h3>{html.escape(str(first['review_group_label']))}</h3>"
                f"<p>{len(group_items)} 张 · {' / '.join(html.escape(label) for label in category_labels)}<br>"
                f"{html.escape(str(first['recommended_method']))}</p></div>"
                f"<div class='decision-row group-decisions'>{_decision_buttons('group')}</div></div>"
                f"<div class='asset-grid'>{cards}</div></section>"
            )
        sections.append(
            f"<section class='category-section' data-core-section='{html.escape(core_area, quote=True)}'>"
            f"<div class='category-head'><h2>{html.escape(CORE_LABELS[core_area])}</h2>"
            f"<span>{len(section_items)} 张 / {len(grouped[core_area])} 套装或系列</span></div>{''.join(group_markup)}</section>"
        )
    options = {
        "core": sorted({(str(row["core_area"]), str(row["core_area_label"])) for row in items}),
        "category": sorted(
            {(str(row["detail_category"]), str(row["detail_category_label"])) for row in items},
            key=lambda pair: CATEGORY_ORDER[pair[0]],
        ),
        "route": sorted({(str(row.get("production_route") or ""), str(row.get("production_route") or "")) for row in items}),
        "risk": sorted({(str(row.get("payload_risk") or ""), str(row.get("payload_risk") or "")) for row in items}),
    }

    def select(name: str, label: str, values: Iterable[tuple[str, str]]) -> str:
        entries = "".join(
            f"<option value='{html.escape(value, quote=True)}'>{html.escape(text)}</option>" for value, text in values
        )
        return f"<label>{label}<select id='{name}'><option value=''>全部</option>{entries}</select></label>"

    stats = category_statistics(items)
    return f"""<!doctype html>
<html lang='zh-CN'><head><meta charset='utf-8'><meta name='viewport' content='width=device-width,initial-scale=1'>
<title>PF 必须汉化详细审核</title><style>
:root{{--bg:#f4f5f6;--panel:#fff;--text:#20242a;--muted:#66717d;--line:#cbd2da;--pink:#b51f58;--green:#13744a;--amber:#9b5b00;--red:#a42c34}}
*{{box-sizing:border-box}}body{{margin:0;background:var(--bg);color:var(--text);font:14px/1.45 Segoe UI,Microsoft YaHei,sans-serif;letter-spacing:0}}
header{{position:sticky;top:0;z-index:10;background:#fff;border-bottom:1px solid var(--line);padding:14px 18px}}h1{{font-size:24px;margin:0 0 4px}}header p{{margin:0 0 10px;color:var(--muted)}}
.toolbar{{display:flex;flex-wrap:wrap;gap:8px;align-items:end}}label{{display:grid;gap:3px;color:var(--muted);font-size:11px}}input,select,button{{font:inherit}}
input,select{{height:34px;border:1px solid #aeb7c1;background:#fff;padding:5px 8px;border-radius:4px}}#search{{width:min(360px,100%)}}
.command{{height:34px;border:1px solid #939eaa;background:#fff;padding:0 10px;border-radius:4px;cursor:pointer}}.command:hover{{border-color:#384552}}
main{{padding:18px}}.summary{{display:flex;gap:10px;flex-wrap:wrap;margin-bottom:16px}}.summary span{{background:#fff;border:1px solid var(--line);padding:6px 9px;border-radius:4px}}
.category-section{{border-top:3px solid #394652;padding-top:10px;margin:28px 0 42px}}.category-head{{display:flex;justify-content:space-between;align-items:baseline;gap:12px;margin-bottom:14px}}
.category-head h2{{font-size:22px;margin:0}}.category-head span{{color:var(--muted)}}.review-group{{padding:12px 0 22px;border-top:1px solid var(--line)}}
.group-head{{display:flex;justify-content:space-between;gap:16px;align-items:center;margin-bottom:10px}}.group-head h3{{font-size:17px;margin:0 0 3px}}.group-head p{{margin:0;color:var(--muted);max-width:900px}}
.decision-row{{display:flex;gap:3px;flex-wrap:wrap}}.decision{{height:30px;border:1px solid #aeb7c1;background:#fff;padding:0 8px;cursor:pointer}}
.decision:first-child{{border-radius:4px 0 0 4px}}.decision:last-child{{border-radius:0 4px 4px 0}}.decision.active[data-state=needed]{{background:#dff4e8;border-color:var(--green);color:#075d37}}
.decision.active[data-state=not_needed]{{background:#f8e2e4;border-color:var(--red);color:#842028}}.decision.active[data-state=question]{{background:#fff0ce;border-color:var(--amber);color:#704000}}
.decision.active[data-state=undecided]{{background:#e8ebee;border-color:#626e79}}.asset-grid{{display:grid;grid-template-columns:repeat(auto-fill,minmax(260px,1fr));gap:10px}}
.asset-card{{background:#fff;border:1px solid var(--line);border-radius:6px;overflow:hidden;min-width:0}}.asset-card img,.missing{{display:block;width:100%;height:180px;object-fit:contain;background:#fff}}
.missing{{display:grid;place-items:center;background:#20242a;color:#fff}}.card-body{{padding:9px}}.card-body h4{{margin:0 0 6px;font:600 13px Consolas,monospace;overflow-wrap:anywhere}}
.translation{{display:grid;grid-template-columns:1fr auto 1fr;gap:6px;align-items:center;margin:4px 0 8px;min-height:42px}}.translation span:last-child{{color:#8f1746;font-weight:600}}
dl{{display:grid;grid-template-columns:55px 1fr;gap:2px 6px;margin:0 0 8px}}dt{{color:var(--muted)}}dd{{margin:0;overflow-wrap:anywhere}}.item-decisions .decision{{font-size:12px;height:28px;padding:0 6px}}
.asset-card[data-review-state=needed]{{border-color:var(--green);box-shadow:inset 0 3px var(--green)}}.asset-card[data-review-state=not_needed]{{opacity:.58;border-color:var(--red)}}
.asset-card[data-review-state=question]{{border-color:var(--amber);box-shadow:inset 0 3px var(--amber)}}[hidden]{{display:none!important}}
@media(max-width:720px){{header{{position:static}}main{{padding:10px}}#search{{width:100%}}.group-head{{align-items:flex-start;flex-direction:column}}.asset-grid{{grid-template-columns:1fr}}}}
</style></head><body><header><h1>PF 必须汉化详细审核</h1><p>557 张按用途、文案和视觉系列重新分组。决定保存在本机浏览器，导出后再交给 Codex 回填。</p>
<div class='toolbar'><input id='search' type='search' placeholder='搜索 offset、日文、中文或类别'>
{select('coreFilter', '核心用途', options['core'])}{select('categoryFilter', '详细类别', options['category'])}
{select('routeFilter', '制作路线', options['route'])}{select('riskFilter', 'payload 风险', options['risk'])}
<label>审核状态<select id='stateFilter'><option value=''>全部</option><option value='undecided'>未决定</option><option value='needed'>需要</option><option value='not_needed'>不需要</option><option value='question'>有疑问</option></select></label>
<button class='command' id='exportDecisions' type='button'>导出决定 JSON</button><button class='command' id='copyDecisions' type='button'>复制决定</button>
<button class='command' id='clearDecisions' type='button'>清空决定</button></div></header>
<main><div class='summary'><span>总计 <b>{len(items)}</b></span><span>详细类别 <b>{len(stats['detail_categories'])}</b></span><span>按钮套装/视觉系列 <b>{stats['review_groups']}</b></span><span id='progress'>已决定 0 / {len(items)}</span><span id='shown'>显示 {len(items)}</span></div>{''.join(sections)}</main>
<script>
const STORAGE_KEY='pf.must_translate.review.v1';
const cards=[...document.querySelectorAll('.asset-card')];
const decisions=JSON.parse(localStorage.getItem(STORAGE_KEY)||'{{}}');
const filters={{search:document.querySelector('#search'),core:document.querySelector('#coreFilter'),category:document.querySelector('#categoryFilter'),route:document.querySelector('#routeFilter'),risk:document.querySelector('#riskFilter'),state:document.querySelector('#stateFilter')}};
function stateOf(card){{return decisions[card.dataset.assetId]||'undecided'}}
function save(){{localStorage.setItem(STORAGE_KEY,JSON.stringify(decisions));updateProgress()}}
function paintCard(card){{const state=stateOf(card);card.dataset.reviewState=state;card.querySelectorAll(".decision[data-scope='item']").forEach(button=>button.classList.toggle('active',button.dataset.state===state))}}
function paintGroup(group){{const groupCards=[...group.querySelectorAll('.asset-card')];const states=new Set(groupCards.map(stateOf));const state=states.size===1?[...states][0]:'';group.querySelectorAll(".decision[data-scope='group']").forEach(button=>button.classList.toggle('active',button.dataset.state===state))}}
function setCard(card,state){{if(state==='undecided')delete decisions[card.dataset.assetId];else decisions[card.dataset.assetId]=state;paintCard(card)}}
function updateProgress(){{const decided=cards.filter(card=>stateOf(card)!=='undecided').length;document.querySelector('#progress').textContent=`已决定 ${{decided}} / ${{cards.length}}`}}
function applyFilters(){{const q=filters.search.value.trim().toLowerCase();let shown=0;for(const card of cards){{const ok=(!q||card.dataset.search.includes(q))&&(!filters.core.value||card.dataset.coreArea===filters.core.value)&&(!filters.category.value||card.dataset.category===filters.category.value)&&(!filters.route.value||card.dataset.route===filters.route.value)&&(!filters.risk.value||card.dataset.risk===filters.risk.value)&&(!filters.state.value||stateOf(card)===filters.state.value);card.hidden=!ok;if(ok)shown++}}for(const group of document.querySelectorAll('.review-group'))group.hidden=![...group.querySelectorAll('.asset-card')].some(card=>!card.hidden);for(const section of document.querySelectorAll('.category-section'))section.hidden=![...section.querySelectorAll('.review-group')].some(group=>!group.hidden);document.querySelector('#shown').textContent=`显示 ${{shown}}`}}
document.addEventListener('click',event=>{{const button=event.target.closest('.decision');if(!button)return;const state=button.dataset.state;if(button.dataset.scope==='item'){{const card=button.closest('.asset-card');setCard(card,state);paintGroup(button.closest('.review-group'))}}else{{const group=button.closest('.review-group');group.querySelectorAll('.asset-card').forEach(card=>setCard(card,state));paintGroup(group)}}save();applyFilters()}});
Object.values(filters).forEach(control=>control.addEventListener(control===filters.search?'input':'change',applyFilters));
function exportPayload(){{return{{schema_version:1,source_count:cards.length,exported_at:new Date().toISOString(),decisions}}}}
document.querySelector('#exportDecisions').addEventListener('click',()=>{{const blob=new Blob([JSON.stringify(exportPayload(),null,2)],{{type:'application/json'}});const link=document.createElement('a');link.href=URL.createObjectURL(blob);link.download='pf_must_translate_decisions.json';link.click();URL.revokeObjectURL(link.href)}});
document.querySelector('#copyDecisions').addEventListener('click',async()=>{{await navigator.clipboard.writeText(JSON.stringify(exportPayload(),null,2));document.querySelector('#copyDecisions').textContent='已复制';setTimeout(()=>document.querySelector('#copyDecisions').textContent='复制决定',1200)}});
document.querySelector('#clearDecisions').addEventListener('click',()=>{{if(!confirm('清空本页保存的所有决定？'))return;for(const key of Object.keys(decisions))delete decisions[key];cards.forEach(paintCard);document.querySelectorAll('.review-group').forEach(paintGroup);save();applyFilters()}});
cards.forEach(paintCard);document.querySelectorAll('.review-group').forEach(paintGroup);updateProgress();applyFilters();
</script></body></html>"""


def _report(records: list[Mapping[str, Any]], stats: Mapping[str, Any]) -> str:
    category_counts = Counter(str(row["detail_category"]) for row in records)
    lines = [
        "# PF 必须汉化详细分类报告",
        "",
        f"- 总数：{len(records)}",
        f"- 核心用途：{len(stats['core_areas'])}",
        f"- 详细类别：{len(category_counts)}",
        f"- 按钮套装/视觉系列：{stats['review_groups']}",
        "- 本报告只整理 repo 内已解码图片，没有读写游戏 live 文件。",
        "",
        "## 详细类别",
        "",
    ]
    for category in sorted(category_counts, key=lambda name: CATEGORY_ORDER[name]):
        groups = {str(row["review_group_id"]) for row in records if row["detail_category"] == category}
        method = next(str(row["recommended_method"]) for row in records if row["detail_category"] == category)
        lines.extend(
            [
                f"### {CATEGORY_LABELS[category]} ({category_counts[category]} 张 / {len(groups)} 组)",
                "",
                method,
                "",
            ]
        )
    lines.extend(
        [
            "## 审核口径",
            "",
            "- `需要`：进入后续翻译和制作队列。",
            "- `不需要`：保留原图，不制作补丁。",
            "- `有疑问`：需要实机语境、译名或视觉确认。",
            "- `未决定`：尚未审核；不会自动当作需要或不需要。",
            "",
            "HTML 中的决定保存在浏览器 localStorage；导出的 JSON 才是可回填的审核结果。",
        ]
    )
    return "\n".join(lines) + "\n"


def write_outputs(records: Iterable[Mapping[str, Any]], out_dir: Path, source_manifest: str) -> None:
    items = list(records)
    out_dir.mkdir(parents=True, exist_ok=True)
    stats = category_statistics(items)
    (out_dir / "must_translate_detailed.json").write_text(
        json.dumps(items, ensure_ascii=False, indent=2), encoding="utf-8"
    )
    (out_dir / "must_translate_category_statistics.json").write_text(
        json.dumps(stats, ensure_ascii=False, indent=2), encoding="utf-8"
    )
    template = {
        "schema_version": 1,
        "source_manifest": source_manifest,
        "source_count": len(items),
        "review_states": list(REVIEW_STATES),
        "decisions": {},
    }
    (out_dir / "must_translate_decision_template.json").write_text(
        json.dumps(template, ensure_ascii=False, indent=2), encoding="utf-8"
    )
    (out_dir / "must_translate_detailed_report.md").write_text(_report(items, stats), encoding="utf-8")
    (out_dir / "must_translate_detailed.html").write_text(render_review_html(items), encoding="utf-8")


def add_main_index_link(index_path: Path) -> None:
    page = index_path.read_text(encoding="utf-8")
    if "must_translate_detailed.html" in page:
        return
    marker = "</h1>"
    link = (
        "</h1><p style='margin:6px 0 10px'><a href='must_translate_detailed.html' "
        "style='font-weight:700;color:#8f1746'>打开：557 张必须汉化详细分类与审核页</a></p>"
    )
    if marker not in page:
        raise ValueError(f"main index heading marker missing: {index_path}")
    index_path.write_text(page.replace(marker, link, 1), encoding="utf-8")


def run(repo_root: Path) -> dict[str, Any]:
    out_dir = repo_root / "artifacts/photon_resource_inventory/pf_ui_reclassification_20260710"
    source_path = out_dir / "must_translate.json"
    translation_path = (
        repo_root
        / "artifacts/photon_resource_patch/pf_ui_chn_patch/full_266_ui_text_20260706/translation_manifest.json"
    )
    shape_path = (
        repo_root
        / "artifacts/photon_resource_patch/pf_ui_chn_patch/a_group_102_shape_reclass_20260708/shape_reclass_manifest.json"
    )
    button_state_path = (
        repo_root
        / "artifacts/photon_resource_inventory/pf_button_state_audit_20260707/pf_button_groups.json"
    )
    source = json.loads(source_path.read_text(encoding="utf-8"))
    source_records = source.get("items", source) if isinstance(source, dict) else source
    records = enrich_records(
        source_records,
        load_translation_lookup(translation_path),
        load_shape_lookup(shape_path),
        load_button_state_lookup(button_state_path),
    )
    validate_detailed_records(records, expected_count=557)
    write_outputs(records, out_dir, source_manifest=str(source_path.relative_to(repo_root)).replace("\\", "/"))
    add_main_index_link(out_dir / "index.html")
    return {
        "generated_at": datetime.now(timezone.utc).isoformat(),
        "output_dir": str(out_dir),
        **category_statistics(records),
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="Build the PF must-translate detailed review catalog")
    parser.add_argument("--repo-root", type=Path, required=True, help="root of the restored legacy PF review inputs")
    args = parser.parse_args()
    print(json.dumps(run(args.repo_root.resolve()), ensure_ascii=False, indent=2))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
