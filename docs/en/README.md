<p align="center">
  <img src="../player/showcase/banner.jpg" alt="AgeReVerse — Chinese localization of âge games: Muv-Luv THE DAY AFTER 00–03, The Imperial Capital Burns, photonflowers*, photonmelodies♮ and Kimi ga Nozomu Eien. RepressedAlliance" width="100%">
</p>

<h3 align="center">Muv-Luv, fully in Chinese — and the open tools to put it in your language</h3>

<p align="center">
  <a href="../../README.md">简体中文</a> · <b>English</b> · <a href="../ja/README.md">日本語</a> · <a href="../ru/README.md">Русский</a>
</p>

<p align="center">
  <img src="../player/showcase/hero_en.webp" alt="Five scenes switching from the original to Simplified Chinese: The Imperial Capital Burns title logo, a photonflowers* newspaper, the photonflowers* countdown screen, photonmelodies♮ ending subtitles and a THE DAY AFTER 03 location card" width="100%">
</p>

**You don't need a Chinese patch to play Muv-Luv** — the games have official English releases. So here is what this repository has for you:

- **[See how far a fan localization can go](#see-how-far-a-fan-localization-can-go)** — not only the script: signs, newspapers, maps, title logos and burned-in video subtitles are redrawn in Chinese.
- **[Localize these games into your own language](#localize-these-games-into-your-own-language)** — formats, tools, patch methods and a reusable workflow for âge's AGE2 and rUGP engines.
- **[Read what broke and how we fixed it](#read-what-broke-and-how-we-fixed-it)** — engine quirks we hit along the way.
- **[Point a Chinese-speaking friend to the patches](#chinese-patches)** — downloads for seven Muv-Luv titles and Kimi ga Nozomu Eien.

The patches are free, unofficial and non-commercial, and need the original Steam games. No game files are distributed here.

## See how far a fan localization can go

Every piece of text a player can see is meant to be Chinese: story text, names, menus, settings and subtitles, and the lettering painted into the artwork. Text in images is erased and redrawn to match the original's typeface, perspective, texture and occlusion, as if it had always been there.

<table>
  <tr><th width="50%">Japanese original</th><th width="50%">Simplified Chinese</th></tr>
  <tr>
    <td><a href="../player/screenshots/imperial-capital-burns/shop-shelf-ja.jpg"><img src="../player/screenshots/imperial-capital-burns/shop-shelf-ja.jpg" alt="The Imperial Capital Burns snack shelf, Japanese" width="100%"></a></td>
    <td><a href="../player/screenshots/imperial-capital-burns/shop-shelf.jpg"><img src="../player/screenshots/imperial-capital-burns/shop-shelf.jpg" alt="The Imperial Capital Burns snack shelf, Chinese" width="100%"></a></td>
  </tr>
  <tr><td colspan="2" align="center"><sub><b>The Imperial Capital Burns · Snack shelf</b>　every box redrawn in its own hand-lettered style, and the line of dialogue too</sub></td></tr>
  <tr>
    <td><a href="../player/screenshots/tda02/market-ja.jpg"><img src="../player/screenshots/tda02/market-ja.jpg" alt="THE DAY AFTER 02 winter market, Japanese" width="100%"></a></td>
    <td><a href="../player/screenshots/tda02/market.jpg"><img src="../player/screenshots/tda02/market.jpg" alt="THE DAY AFTER 02 winter market, Chinese" width="100%"></a></td>
  </tr>
  <tr><td colspan="2" align="center"><sub><b>THE DAY AFTER 02 · Winter market</b>　shop signs on both sides and the price board on the stall</sub></td></tr>
  <tr>
    <td><a href="../player/screenshots/photonflowers/chronicles-title-ja.jpg"><img src="../player/screenshots/photonflowers/chronicles-title-ja.jpg" alt="photonflowers* chapter title, Japanese" width="100%"></a></td>
    <td><a href="../player/screenshots/photonflowers/chronicles-title.jpg"><img src="../player/screenshots/photonflowers/chronicles-title.jpg" alt="photonflowers* chapter title, Chinese" width="100%"></a></td>
  </tr>
  <tr><td colspan="2" align="center"><sub><b>photonflowers* · Chapter title</b>　the series logo stays; only the chapter name is redrawn</sub></td></tr>
  <tr>
    <td><a href="../player/previews/kiminozo/festival-original.jpg"><img src="../player/previews/kiminozo/festival-original.jpg" alt="Kimi ga Nozomu Eien festival stalls, Japanese" width="100%"></a></td>
    <td><a href="../player/previews/kiminozo/festival-localized.jpg"><img src="../player/previews/kiminozo/festival-localized.jpg" alt="Kimi ga Nozomu Eien festival stalls, Chinese" width="100%"></a></td>
  </tr>
  <tr><td colspan="2" align="center"><sub><b>Kimi ga Nozomu Eien · Festival stalls</b>　signs and price tags follow the folds and lighting of the scene</sub></td></tr>
</table>

<p align="center">
  <img src="../player/screenshots/photonmelodies/video-rebirth.webp" alt="photonmelodies♮ story video, about 16 seconds: English original on top, Simplified Chinese below, playing in sync" width="100%"><br>
  <sub><b>photonmelodies♮ · Story video</b>　English original on top, Chinese below, frame for frame (no sound). Only the narration subtitles change; the English spec labels and prices are English in the Japanese original too, so they stay</sub>
</p>

More: [every comparison, including menus, dialogue, cockpit HUDs and furigana (Chinese page)](../player/screenshots.md).

## Localize these games into your own language

THE DAY AFTER and the photon games have no official release in many languages. Everything we built to make the Chinese version is public, so a Korean, Russian, Spanish or any other team can start from here instead of from zero. Most engine notes are written in Chinese; the translation workflow, asset map and research index are in English.

| If you want to… | Start here |
| --- | --- |
| Get a feel for the tools without game files | [First ten minutes](../research/quick-start.md) (Chinese) |
| Patch an AGE2 game (THE DAY AFTER 00–03, The Imperial Capital Burns, Kimi ga Nozomu Eien): FPD, EGPACK, per-language slots, loose-file overlays | [`AGE2/`](../../AGE2/README.md) (Chinese) |
| Patch an rUGP game (photonflowers\*, photonmelodies♮): ICI, RIO, CRsa, RUO, images and fonts at runtime | [`rUGP/`](../../rUGP/README.md) (Chinese) |
| Follow a complete workflow: AI-assisted translation with independent review, glossaries, in-image text, fonts, testing, community proofreading | **[Make Games Speak Your Language](../../Localization-MakeGamesSpeak/README.md)** · [workflow in English](../../Localization-MakeGamesSpeak/Text-AITranslationWorthReading/workflow.en.md) |
| Start a new target language | [Starting a new language](../../Localization-MakeGamesSpeak/Text-AITranslationWorthReading/new-locale.md) |
| Find where text, images, fonts and tools live | [Asset map](asset-map.md) · [Research index](research-index.md) |

Method notes that apply to any engine live in `Localization-MakeGamesSpeak/`; anything tied to a game's resource IDs, paths or codecs lives under that game's `AGE2/games/` or `rUGP/games/` folder. Official assets are extracted locally from your own copy and are never committed.

## Read what broke and how we fixed it

Short case studies from real patch work (in Chinese) — useful if you hit the same wall:

- AGE2: [language-switch cache](../../AGE2/docs/postmortems/language-switch-cache.md) · [caption layout](../../AGE2/docs/postmortems/caption-layout.md) · [image layout](../../AGE2/docs/postmortems/image-layout.md) · [loose-overlay boundary](../../AGE2/docs/postmortems/loose-overlay-boundary.md) · [all AGE2 notes](../../AGE2/docs/postmortems/README.md)
- rUGP: [font runtime](../../rUGP/docs/postmortems/font-runtime.md) · [image transport at runtime](../../rUGP/docs/postmortems/image-transport-runtime.md) · [CRsa write-back](../../rUGP/docs/postmortems/crsa-writeback.md) · [RUO overlay](../../rUGP/docs/postmortems/ruo-overlay.md) · [all rUGP notes](../../rUGP/docs/postmortems/README.md)
- Known limits: [AGE2](../../AGE2/docs/limitations.md) · [rUGP](../../rUGP/docs/limitations.md)

<a id="chinese-patches"></a>

## Chinese patches

For players who own the Steam games. Each title has its own patch; pick the one that matches the game exactly. Installation steps are in the **[player guide](player-guide.md)**.

| Game | Version | Download |
| --- | --- | --- |
| [\[TDA00\] Muv-Luv Unlimited: THE DAY AFTER - Episode 00 REMASTERED](https://store.steampowered.com/app/1407100/) | BETA 0.3.0 | [Download](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda00-BETA-0.3.0/TDA00-CN-BETA-0.3.0-Complete.zip) · [Notes](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda00-BETA-0.3.0) |
| [\[TDA01\] Muv-Luv Unlimited: THE DAY AFTER - Episode 01 REMASTERED](https://store.steampowered.com/app/1407090/) | BETA 0.4.0 | [Download](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda01-BETA-0.4.0/TDA01-CN-BETA-0.4.0-Patch.zip) · [Notes](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda01-BETA-0.4.0) |
| [\[TDA02\] Muv-Luv Unlimited: THE DAY AFTER - Episode 02 REMASTERED](https://store.steampowered.com/app/1342410/) | BETA 0.3.0 | [Download](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda02-BETA-0.3.0/TDA02-CN-BETA-0.3.0-Patch.zip) · [Notes](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda02-BETA-0.3.0) |
| [\[TDA03\] Muv-Luv Unlimited: THE DAY AFTER - Episode 03 REMASTERED](https://store.steampowered.com/app/789830/) | BETA 0.3.0 | [Download](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda03-BETA-0.3.0/TDA03-CN-BETA-0.3.0-Patch.zip) · [Notes](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda03-BETA-0.3.0) |
| [The Imperial Capital Burns - Muv-Luv Alternative Total Eclipse](https://store.steampowered.com/app/2630300/) | BETA 0.3.0 | [Download](https://github.com/RepressedAlliance/AgeReVerse/releases/download/imperial-capital-burns-BETA-0.3.0/TM-CN-BETA-0.3.0-Patch.zip) · [Notes](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/imperial-capital-burns-BETA-0.3.0) |
| [Muv-Luv photonflowers\*](https://store.steampowered.com/app/889700/) | BETA 0.2.0 | [Download](https://github.com/RepressedAlliance/AgeReVerse/releases/download/pf-BETA-0.2.0/MuvLuv_PF_CN_Patch_BETA_0.2.0.zip) · [Notes](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/pf-BETA-0.2.0) |
| [Muv-Luv photonmelodies♮](https://store.steampowered.com/app/889710/) | BETA 0.2.0 | [Download](https://github.com/RepressedAlliance/AgeReVerse/releases/download/pm-BETA-0.2.0/MuvLuv_PM_CN_Patch_BETA_0.2.0.zip) · [Notes](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/pm-BETA-0.2.0) |
| [Kimi ga Nozomu Eien: Enhanced Edition](https://store.steampowered.com/app/1777440/) + [AEC+](https://store.steampowered.com/app/3112140/) | 1.0.0 | [Download](https://github.com/RepressedAlliance/AgeReVerse/releases/download/kiminozo-1.0.0/KimiNozo-CN-1.0.0.zip) · [Notes](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/kiminozo-1.0.0) |

The Chinese patch for *Muv-Luv Alternative Total Eclipse Remastered* is made by another group, 主任保护协会: [original release page](https://www.moyu.moe/galgame/5364?tab=resource). We borrowed one technique from their patch, overriding game resources with loose files, and it is how we got into localization. Extraction, translation, tools and the patches themselves are our own work.

## Who made this

[RepressedAlliance / 压抑同盟](https://github.com/RepressedAlliance). Translation is AI-first with human terminology decisions, corrections and review, followed by community proofreading on ParaTranz; Kimi ga Nozomu Eien builds on Muzhi's human translation. Details: [translation sources and human review](../project/translation-and-review.md).

Thanks to 主任保护协会, to the **Muv-Luv Verse Team, Lemonov and TotSamiyMisha** for the community EER Patch and their support with the Chinese adaptation, and to GARbro, AFHook/AFEditor, rugptools, alterdec, RioX and FatePackageManager for public technical groundwork. Full list: [contributors](../project/CONTRIBUTORS.md) · [references](../research/references.md).

Questions, bug reports or collaboration on another language are welcome in English: [open an issue](https://github.com/RepressedAlliance/AgeReVerse/issues/new?template=question.yml).

## License

Original code is under the [MIT License](../../LICENSE). It does not cover game content, translation text, fonts, derivative images, release packages or third-party components; see the [asset and release policy](../project/asset-and-release-policy.md), [third-party notices](../legal/THIRD_PARTY.md) and [legal notice](../legal/NOTICE.md).
