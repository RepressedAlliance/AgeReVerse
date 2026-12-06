<p align="center">
  <img src="../player/showcase/banner.jpg" alt="AgeReVerse — китайская локализация игр âge: THE DAY AFTER 00–03, The Imperial Capital Burns, photonflowers*, photonmelodies♮ и Kimi ga Nozomu Eien. RepressedAlliance" width="100%">
</p>

<h3 align="center">Muv-Luv полностью на китайском — и открытые инструменты для вашего перевода</h3>

<p align="center">
  <a href="../../README.md">简体中文</a> · <a href="../en/README.md">English</a> · <a href="../ja/README.md">日本語</a> · <b>Русский</b>
</p>

<p align="center">
  <img src="../player/showcase/hero_ru.webp" alt="Пять сцен по очереди переключаются с оригинала на упрощённый китайский: логотип The Imperial Capital Burns, газета из photonflowers*, экран обратного отсчёта из photonflowers*, финальные титры photonmelodies♮ и карточка локации THE DAY AFTER 03" width="100%">
</p>

**Хотите, чтобы THE DAY AFTER, photonflowers\* или photonmelodies♮ заговорили на вашем языке?** Мы полностью перевели эти игры на китайский и выложили всё, что для этого понадобилось: разбор форматов, инструменты, способы сборки патчей и порядок работы над переводом. Начинать с нуля не придётся.

- **[С чего начать свой перевод](#start)** — форматы и инструменты для движков AGE2 и rUGP
- **[Чего можно добиться](#showcase)** — перерисованные вывески, газеты, логотипы и субтитры в видео
- **[На чём мы спотыкались](#postmortems)** — разборы реальных проблем движков
- **[Китайские патчи](#chinese-patches)** — для друзей, которые читают по-китайски

Патчи бесплатные, неофициальные и некоммерческие, для них нужны оригинальные игры из Steam. Файлы игр здесь не распространяются.

<a id="start"></a>

## С чего начать свой перевод

Большая часть заметок по движкам написана на китайском; основной порядок работы над переводом и карта ресурсов есть на английском.

| Если нужно… | Читайте |
| --- | --- |
| Попробовать инструменты без файлов игры | [Первые десять минут (кит.)](../research/quick-start.md) |
| Пропатчить игру на AGE2 (THE DAY AFTER 00–03, The Imperial Capital Burns, Kimi ga Nozomu Eien): FPD, EGPACK, языковые слоты, подмена файлов | [`AGE2/` (кит.)](../../AGE2/README.md) |
| Пропатчить игру на rUGP (photonflowers\*, photonmelodies♮): ICI, RIO, CRsa, RUO, картинки и шрифты во время работы игры | [`rUGP/` (кит.)](../../rUGP/README.md) |
| Пройти весь путь: перевод с помощью ИИ и независимой проверкой, глоссарии, текст на картинках, шрифты, тестирование, коллективная вычитка | [Порядок работы (англ.)](../../Localization-MakeGamesSpeak/Text-AITranslationWorthReading/workflow.en.md) · [весь раздел о локализации](../../Localization-MakeGamesSpeak/README.md) |
| Начать перевод на новый язык | [Starting a new language (англ.)](../../Localization-MakeGamesSpeak/Text-AITranslationWorthReading/new-locale.md) |
| Найти, где лежат тексты, картинки, шрифты и инструменты | [Карта ресурсов (англ.)](../en/asset-map.md) · [указатель исследований (англ.)](../en/research-index.md) |

Ресурсы игр извлекаются локально из вашей собственной копии и в репозиторий не попадают.

<a id="showcase"></a>

## Чего можно добиться

Мы переводили всё, что видит игрок: текст, имена, меню, настройки, субтитры и надписи, нарисованные прямо на картинках. Такие надписи стираются и рисуются заново — тем же типом шрифта, в той же перспективе и фактуре, с учётом того, что их заслоняет.

<table>
  <tr><th width="50%">Японский оригинал</th><th width="50%">Упрощённый китайский</th></tr>
  <tr>
    <td><a href="../player/screenshots/imperial-capital-burns/shop-shelf-ja.jpg"><img src="../player/screenshots/imperial-capital-burns/shop-shelf-ja.jpg" alt="The Imperial Capital Burns, полка со сладостями, японский" width="100%"></a></td>
    <td><a href="../player/screenshots/imperial-capital-burns/shop-shelf.jpg"><img src="../player/screenshots/imperial-capital-burns/shop-shelf.jpg" alt="The Imperial Capital Burns, полка со сладостями, китайский" width="100%"></a></td>
  </tr>
  <tr><td colspan="2" align="center"><sub><b>The Imperial Capital Burns · Полка со сладостями</b>　надпись на каждой коробке перерисована в её собственном рукописном стиле, реплика внизу тоже</sub></td></tr>
  <tr>
    <td><a href="../player/screenshots/tda02/market-ja.jpg"><img src="../player/screenshots/tda02/market-ja.jpg" alt="THE DAY AFTER 02, зимний рынок, японский" width="100%"></a></td>
    <td><a href="../player/screenshots/tda02/market.jpg"><img src="../player/screenshots/tda02/market.jpg" alt="THE DAY AFTER 02, зимний рынок, китайский" width="100%"></a></td>
  </tr>
  <tr><td colspan="2" align="center"><sub><b>THE DAY AFTER 02 · Зимний рынок</b>　вывески по обе стороны и ценник на прилавке</sub></td></tr>
  <tr>
    <td><a href="../player/previews/kiminozo/festival-original.jpg"><img src="../player/previews/kiminozo/festival-original.jpg" alt="Kimi ga Nozomu Eien, праздничные лавки, японский" width="100%"></a></td>
    <td><a href="../player/previews/kiminozo/festival-localized.jpg"><img src="../player/previews/kiminozo/festival-localized.jpg" alt="Kimi ga Nozomu Eien, праздничные лавки, китайский" width="100%"></a></td>
  </tr>
  <tr><td colspan="2" align="center"><sub><b>Kimi ga Nozomu Eien · Праздничные лавки</b>　вывески и ценники повторяют складки ткани и свет фонарей</sub></td></tr>
</table>

<p align="center">
  <img src="../player/screenshots/photonmelodies/video-rebirth.webp" alt="photonmelodies♮, сюжетное видео, около 16 секунд: сверху английский оригинал, снизу упрощённый китайский, синхронно" width="100%"><br>
  <sub><b>photonmelodies♮ · Сюжетное видео</b>　сверху английский оригинал, снизу китайская версия, кадр в кадр (без звука). Меняются только субтитры с пояснениями; технические подписи и цены были на английском и в японском оригинале, поэтому оставлены</sub>
</p>

Больше сравнений: [меню, диалоги, интерфейс кабины, фуригана (страница на китайском)](../player/screenshots.md).

<a id="postmortems"></a>

## На чём мы спотыкались

Короткие разборы из реальной работы над патчами (на китайском) — пригодятся, если вы упрётесь в ту же стену:

- AGE2: [кэш при смене языка](../../AGE2/docs/postmortems/language-switch-cache.md) · [вёрстка субтитров](../../AGE2/docs/postmortems/caption-layout.md) · [вёрстка картинок](../../AGE2/docs/postmortems/image-layout.md) · [границы подмены файлов](../../AGE2/docs/postmortems/loose-overlay-boundary.md) · [все разборы AGE2](../../AGE2/docs/postmortems/README.md)
- rUGP: [шрифты во время работы игры](../../rUGP/docs/postmortems/font-runtime.md) · [передача картинок во время работы игры](../../rUGP/docs/postmortems/image-transport-runtime.md) · [запись CRsa](../../rUGP/docs/postmortems/crsa-writeback.md) · [наложение RUO](../../rUGP/docs/postmortems/ruo-overlay.md) · [все разборы rUGP](../../rUGP/docs/postmortems/README.md)
- Известные ограничения: [AGE2](../../AGE2/docs/limitations.md) · [rUGP](../../rUGP/docs/limitations.md)

<a id="chinese-patches"></a>

## Китайские патчи

Для каждой игры свой патч; выбирайте тот, что точно совпадает с игрой. Установка описана в [руководстве для игроков (англ.)](../en/player-guide.md).

| Игра | Версия | Скачать |
| --- | --- | --- |
| [THE DAY AFTER - Episode 00 REMASTERED](https://store.steampowered.com/app/1407100/) | BETA 0.3.0 | [Скачать](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda00-BETA-0.3.0/TDA00-CN-BETA-0.3.0-Complete.zip) · [Что нового](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda00-BETA-0.3.0) |
| [THE DAY AFTER - Episode 01 REMASTERED](https://store.steampowered.com/app/1407090/) | BETA 0.4.0 | [Скачать](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda01-BETA-0.4.0/TDA01-CN-BETA-0.4.0-Patch.zip) · [Что нового](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda01-BETA-0.4.0) |
| [THE DAY AFTER - Episode 02 REMASTERED](https://store.steampowered.com/app/1342410/) | BETA 0.3.0 | [Скачать](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda02-BETA-0.3.0/TDA02-CN-BETA-0.3.0-Patch.zip) · [Что нового](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda02-BETA-0.3.0) |
| [THE DAY AFTER - Episode 03 REMASTERED](https://store.steampowered.com/app/789830/) | BETA 0.3.0 | [Скачать](https://github.com/RepressedAlliance/AgeReVerse/releases/download/tda03-BETA-0.3.0/TDA03-CN-BETA-0.3.0-Patch.zip) · [Что нового](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/tda03-BETA-0.3.0) |
| [The Imperial Capital Burns](https://store.steampowered.com/app/2630300/) | BETA 0.3.0 | [Скачать](https://github.com/RepressedAlliance/AgeReVerse/releases/download/imperial-capital-burns-BETA-0.3.0/TM-CN-BETA-0.3.0-Patch.zip) · [Что нового](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/imperial-capital-burns-BETA-0.3.0) |
| [Muv-Luv photonflowers\*](https://store.steampowered.com/app/889700/) | BETA 0.2.0 | [Скачать](https://github.com/RepressedAlliance/AgeReVerse/releases/download/pf-BETA-0.2.0/MuvLuv_PF_CN_Patch_BETA_0.2.0.zip) · [Что нового](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/pf-BETA-0.2.0) |
| [Muv-Luv photonmelodies♮](https://store.steampowered.com/app/889710/) | BETA 0.2.0 | [Скачать](https://github.com/RepressedAlliance/AgeReVerse/releases/download/pm-BETA-0.2.0/MuvLuv_PM_CN_Patch_BETA_0.2.0.zip) · [Что нового](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/pm-BETA-0.2.0) |
| [Kimi ga Nozomu Eien: Enhanced Edition](https://store.steampowered.com/app/1777440/) + [AEC+](https://store.steampowered.com/app/3112140/) | 1.0.0 | [Скачать](https://github.com/RepressedAlliance/AgeReVerse/releases/download/kiminozo-1.0.0/KimiNozo-CN-1.0.0.zip) · [Что нового](https://github.com/RepressedAlliance/AgeReVerse/releases/tag/kiminozo-1.0.0) |

Китайский патч для *Muv-Luv Alternative Total Eclipse Remastered* делает другая команда, 主任保护协会: [страница релиза](https://www.moyu.moe/galgame/5364?tab=resource). Из их патча мы взяли один приём — подмену ресурсов игры отдельными файлами, и с него началась наша работа над локализацией. Извлечение, перевод, инструменты и сами патчи мы сделали сами.

## Авторы и благодарности

[RepressedAlliance / 压抑同盟](https://github.com/RepressedAlliance). Перевод сначала делает ИИ, затем мейнтейнер проверяет терминологию, исправляет ошибки и принимает решения по спорным местам; после этого идёт коллективная вычитка на ParaTranz. Kimi ga Nozomu Eien основан на ручном переводе Muzhi. Подробнее: [источники перевода и ручная проверка (англ.)](../en/translation-and-review.md).

Отдельное спасибо **Muv-Luv Verse Team, Lemonov и TotSamiyMisha** за общественный EER Patch и помощь с китайской адаптацией. Спасибо также 主任保护协会 и авторам GARbro, AFHook/AFEditor, rugptools, alterdec, RioX и FatePackageManager за открытые технические наработки. Полный список: [участники](../project/CONTRIBUTORS.md) · [источники](../research/references.md).

Вопросы, сообщения об ошибках и предложения о совместной работе над переводом на другой язык — в [Issues](https://github.com/RepressedAlliance/AgeReVerse/issues/new?template=question.yml), лучше на английском.

## Лицензия

Собственный код распространяется по [лицензии MIT](../../LICENSE). Она не распространяется на содержимое игр, тексты перевода, шрифты, производные изображения, релизные пакеты и сторонние компоненты; см. [политику по ресурсам и релизам](../project/asset-and-release-policy.md), [сторонние компоненты](../legal/THIRD_PARTY.md) и [правовое уведомление](../legal/NOTICE.md).
