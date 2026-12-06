<p align="center">
  <img src="../player/showcase/banner.jpg" alt="AgeReVerse — âge 作品の簡体字中国語化：THE DAY AFTER 00〜03、帝都燃ゆ、photonflowers*、photonmelodies♮、君が望む永遠。RepressedAlliance" width="100%">
</p>

<h3 align="center">マブラヴを、画面の文字まで中国語に。</h3>

<p align="center">
  <a href="../../README.md">简体中文</a> · <a href="../en/README.md">English</a> · <b>日本語</b> · <a href="../ru/README.md">Русский</a>
</p>

<p align="center">
  <img src="../player/showcase/hero_ja.webp" alt="五つの場面が原作から簡体字中国語に切り替わります：帝都燃ゆのタイトル、photonflowers* の新聞、photonflowers* のカウントダウン画面、photonmelodies♮ のエンディング字幕、THE DAY AFTER 03 の地名カード" width="100%">
</p>

âge 作品の Steam 版に向けて、有志で制作している**非公式・無料の簡体字中国語パッチ**です。台詞やメニューだけでなく、背景の看板や新聞、タイトルロゴ、映像に焼き込まれた字幕まで、原作の見た目に合わせて中国語に描き直しています。

- **[原作の画面がどう変わったかを見る](#compare)** — 原作と中国語版の比較
- **[何を中国語にしているか](#coverage)** — 本文から画像の中の文字、映像まで
- **[中国語圏の友人にすすめる](#chinese-patches)** — 各作品のパッチのダウンロード
- **[解析資料とツール](#research)** — AGE2・rUGP エンジンの解析、ツール、制作手順

遊ぶには Steam 版の購入が必要です。このリポジトリではゲームのデータを配布していません。

<a id="compare"></a>

## 原作の画面は、こう変わります

文字の入った画像は、原作の文字を消してから、元の書体・遠近・質感・手前の物との重なりに合わせて中国語を描き直しています。最初からそこにあったように見えることを目指しています。

<table>
  <tr><th width="50%">日本語版（原作）</th><th width="50%">簡体字中国語</th></tr>
  <tr>
    <td><a href="../player/screenshots/imperial-capital-burns/shop-shelf-ja.jpg"><img src="../player/screenshots/imperial-capital-burns/shop-shelf-ja.jpg" alt="帝都燃ゆ お菓子の棚（日本語）" width="100%"></a></td>
    <td><a href="../player/screenshots/imperial-capital-burns/shop-shelf.jpg"><img src="../player/screenshots/imperial-capital-burns/shop-shelf.jpg" alt="帝都燃ゆ お菓子の棚（中国語）" width="100%"></a></td>
  </tr>
  <tr><td colspan="2" align="center"><sub><b>帝都燃ゆ · お菓子の棚</b>　箱ごとの手描き文字を、それぞれの書き味で。下の台詞も中国語に</sub></td></tr>
  <tr>
    <td><a href="../player/screenshots/tda02/market-ja.jpg"><img src="../player/screenshots/tda02/market-ja.jpg" alt="THE DAY AFTER 02 冬の市場（日本語）" width="100%"></a></td>
    <td><a href="../player/screenshots/tda02/market.jpg"><img src="../player/screenshots/tda02/market.jpg" alt="THE DAY AFTER 02 冬の市場（中国語）" width="100%"></a></td>
  </tr>
  <tr><td colspan="2" align="center"><sub><b>THE DAY AFTER 02 · 冬の市場</b>　両側の看板と、露店の値札</sub></td></tr>
  <tr>
    <td><a href="../player/screenshots/photonflowers/chronicles-title-ja.jpg"><img src="../player/screenshots/photonflowers/chronicles-title-ja.jpg" alt="photonflowers* 章タイトル（日本語）" width="100%"></a></td>
    <td><a href="../player/screenshots/photonflowers/chronicles-title.jpg"><img src="../player/screenshots/photonflowers/chronicles-title.jpg" alt="photonflowers* 章タイトル（中国語）" width="100%"></a></td>
  </tr>
  <tr><td colspan="2" align="center"><sub><b>photonflowers* · 章タイトル</b>　シリーズのロゴはそのまま、章の名前だけを中国語に</sub></td></tr>
  <tr>
    <td><a href="../player/previews/kiminozo/festival-original.jpg"><img src="../player/previews/kiminozo/festival-original.jpg" alt="君が望む永遠 お祭りの屋台（日本語）" width="100%"></a></td>
    <td><a href="../player/previews/kiminozo/festival-localized.jpg"><img src="../player/previews/kiminozo/festival-localized.jpg" alt="君が望む永遠 お祭りの屋台（中国語）" width="100%"></a></td>
  </tr>
  <tr><td colspan="2" align="center"><sub><b>君が望む永遠 · お祭りの屋台</b>　看板や値札も、布のたるみや提灯の明かりに合わせて</sub></td></tr>
</table>

<p align="center">
  <img src="../player/screenshots/photonmelodies/video-rebirth.webp" alt="photonmelodies♮ ストーリー映像、約 16 秒。上が英語版（原作）、下が簡体字中国語で同時に再生" width="100%"><br>
  <sub><b>photonmelodies♮ · ストーリー映像</b>　上が英語版（原作）、下が簡体字中国語。同じフレームを同時に再生（音声なし）。中国語にしたのは解説の字幕で、英語の仕様表記と価格は日本語版でも英語なのでそのまま</sub>
</p>

もっと見る：[メニュー、会話、コックピット HUD、振り仮名などの比較（中国語ページ）](../player/screenshots.md)

<a id="coverage"></a>

## 何を中国語にしているか

- **本文と画面表示**：本文、人名、メニュー、設定、字幕。改行と句読点は中国語の組み方に合わせています。
- **画像の中の文字**：背景の看板、小道具、地図、コックピット HUD、擬音。原作の文字を消して描き直しています。
- **タイトルと映像**：作品タイトルと章タイトルのロゴ。photon の二作は、一部のストーリー映像も中国語にしています。
- **フォント**：作品ごとに合う中国語フォントを選び、振り仮名など原作の表記は残しています。

<a id="chinese-patches"></a>

## 中国語圏の友人にすすめるなら

Steam 版の作品ごとに専用のパッチがあります。インストール手順は[中国語](../../README.md#安装升级与恢复)と[英語](../en/player-guide.md)で用意しています。

| 作品 | バージョン | ダウンロード |
| --- | --- | --- |
| [THE DAY AFTER 00 REMASTERED](https://store.steampowered.com/app/1407100/) | BETA 0.3.0 | [ダウンロード](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda00-BETA-0.3.0/TDA00-CN-BETA-0.3.0-Complete.zip) · [更新内容](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda00-BETA-0.3.0) |
| [THE DAY AFTER 01 REMASTERED](https://store.steampowered.com/app/1407090/) | BETA 0.4.0 | [ダウンロード](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda01-BETA-0.4.0/TDA01-CN-BETA-0.4.0-Patch.zip) · [更新内容](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda01-BETA-0.4.0) |
| [THE DAY AFTER 02 REMASTERED](https://store.steampowered.com/app/1342410/) | BETA 0.3.0 | [ダウンロード](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda02-BETA-0.3.0/TDA02-CN-BETA-0.3.0-Patch.zip) · [更新内容](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda02-BETA-0.3.0) |
| [THE DAY AFTER 03 REMASTERED](https://store.steampowered.com/app/789830/) | BETA 0.3.0 | [ダウンロード](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda03-BETA-0.3.0/TDA03-CN-BETA-0.3.0-Patch.zip) · [更新内容](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda03-BETA-0.3.0) |
| [帝都燃ゆ](https://store.steampowered.com/app/2630300/) | BETA 0.3.0 | [ダウンロード](https://github.com/RepressedAlliance/AgeReVerse/releases/download/imperial-capital-burns-BETA-0.3.0/TM-CN-BETA-0.3.0-Patch.zip) · [更新内容](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/imperial-capital-burns-BETA-0.3.0) |
| [photonflowers\*](https://store.steampowered.com/app/889700/) | BETA 0.2.0 | [ダウンロード](https://github.com/RepressedAlliance/AgeReVerse/releases/download/pf-BETA-0.2.0/MuvLuv_PF_CN_Patch_BETA_0.2.0.zip) · [更新内容](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/pf-BETA-0.2.0) |
| [photonmelodies♮](https://store.steampowered.com/app/889710/) | BETA 0.2.0 | [ダウンロード](https://github.com/RepressedAlliance/AgeReVerse/releases/download/pm-BETA-0.2.0/MuvLuv_PM_CN_Patch_BETA_0.2.0.zip) · [更新内容](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/pm-BETA-0.2.0) |
| [君が望む永遠 Enhanced Edition](https://store.steampowered.com/app/1777440/) + [AEC+](https://store.steampowered.com/app/3112140/) | 1.0.0 | [ダウンロード](https://github.com/RepressedAlliance/AgeReVerse/releases/download/kiminozo-1.0.0/KimiNozo-CN-1.0.0.zip) · [更新内容](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/kiminozo-1.0.0) |

『トータル・イクリプス』リマスター版の中国語パッチは、別のグループ「主任保护协会」が制作しています（[配布ページ](https://www.moyu.moe/galgame/5364?tab=resource)）。私たちはこのパッチから、ゲームのリソースをルーズファイルで上書きするやり方を参考にしました。翻訳を始めるきっかけにもなりました。抽出、翻訳、ツール、パッチ制作は私たち自身で行っています。

<a id="research"></a>

## 解析資料とツール

âge の二つのエンジン、AGE2 と rUGP について、ファイル形式、ツール、パッチの手法、翻訳の手順を公開しています。資料は主に中国語で、英語の入口もあります。

| 知りたいこと | 入口 |
| --- | --- |
| ゲームのファイルなしでツールを試す | [十分間の入門（中国語）](../research/quick-start.md) |
| AGE2（THE DAY AFTER 00〜03、帝都燃ゆ、君が望む永遠）：FPD、EGPACK、言語スロット、ファイルの上書き | [`AGE2/`（中国語）](../../AGE2/README.md) |
| rUGP（photonflowers\*、photonmelodies♮）：ICI、RIO、CRsa、RUO、画像とフォント | [`rUGP/`（中国語）](../../rUGP/README.md) |
| 翻訳から画像、フォント、テスト、校正までの流れ | [ゲームローカライズの手引き](../../Localization-MakeGamesSpeak/README.md) · [英語版の手順](../../Localization-MakeGamesSpeak/Text-AITranslationWorthReading/workflow.en.md) |
| 解析で困ったことと、その解決 | [AGE2 の事例](../../AGE2/docs/postmortems/README.md) · [rUGP の事例](../../rUGP/docs/postmortems/README.md)（中国語） |
| テキスト・画像・フォント・ツールの置き場所 | [資産マップ（英語）](../en/asset-map.md) |

## 制作

[RepressedAlliance／压抑同盟](https://github.com/RepressedAlliance)。翻訳は AI による初訳と相互チェックをもとに、メンテナーが用語、誤訳、訳の取捨を確認し、ParaTranz でのコミュニティ校正を経ています。『君が望む永遠』は木之さんによる人の手の翻訳を土台にしています。詳しくは[翻訳の出典と人の手によるチェック（英語）](../en/translation-and-review.md)をご覧ください。

主任保护协会、コミュニティ EER Patch を制作し中国語対応にも協力してくれた **Muv-Luv Verse Team・Lemonov・TotSamiyMisha**、そして技術の先例を公開している GARbro、AFHook／AFEditor、rugptools、alterdec、RioX、FatePackageManager に感謝します。全員の名前は[貢献者一覧](../project/CONTRIBUTORS.md)と[参考資料](../research/references.md)にあります。

ご質問や不具合の報告は [Issue](https://github.com/RepressedAlliance/AgeReVerse/issues/new?template=question.yml) へどうぞ。

## ライセンス

自作のコードは [MIT License](../../LICENSE) です。ゲームの内容、翻訳テキスト、フォント、派生画像、配布パッケージ、第三者のコンポーネントには適用されません。[素材と配布の方針](../project/asset-and-release-policy.md)、[第三者の権利表記](../legal/THIRD_PARTY.md)、[法的事項](../legal/NOTICE.md)をご覧ください。
