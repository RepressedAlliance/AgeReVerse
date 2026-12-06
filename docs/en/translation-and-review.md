# Translation sources, image production and human review

[Back to the English overview](README.md#translation-sources-and-human-review) · [简体中文](../project/translation-and-review.md) · [Player guide](player-guide.md) · [Contributors](../project/CONTRIBUTORS.md)

## Translation sources by project

Kiminozo primarily carries forward Muzhi's human LE translation. AI-assisted
corrections to that legacy text were reviewed and revised by Muzhi. Only the
limited new/adjusted material uses the GPT-6 Sol / GPT-6 Astra translation and
independent-review workflow, followed by Muzhi's full human proofreading of that
material. The other seven patches primarily use AI-first translation and review,
with the maintainer's human decisions and subsequent community corrections;
separately supplied human translations are credited where applicable.

For text requiring an AI-first translation, the maintained process is: establish story context and terminology; produce a
first translation; independently classify every row as
`keep`/`revise`/`question`; resolve questions; bind through the correct engine;
run in-game QA; and feed player reports back into maintained source.

- [Complete English workflow](../../Localization-MakeGamesSpeak/Text-AITranslationWorthReading/workflow.en.md)
- [Start Korean, Russian, or another locale](../../Localization-MakeGamesSpeak/Text-AITranslationWorthReading/new-locale.md)
- [Localized image and Image 2 workflow](../../Localization-MakeGamesSpeak/Images-MakeItLookNative/tools.md)
- [Chinese workflow](../../Localization-MakeGamesSpeak/Text-AITranslationWorthReading/workflow.md)

## Text and image workflow

AI participates in text translation across the project; its output is reviewed and revised before
publication. Image work combines manual production, tools and AI assistance as appropriate to each asset.

**Text translation — five main stages:**

1. Understand the Japanese story, audio and visual context; establish character relationships and terminology, using official English as a reference where available.
2. Draft Chinese by scene, recording questions and intentional source-language retention.
3. Independently review against Japanese text/audio, recording what to keep, revise or clarify.
4. Resolve questions, align terminology and related passages, then write back and check engine constraints, fonts, layout and in-game display.
5. The maintainer checks and corrects issues, verifies the revisions and releases the version. AI review and human review remain separate.

**Image localization — five stages:**

1. Extract and classify resources; find existing outputs and sources, then decide what to localize, reuse or intentionally retain.
2. Confirm copy, fonts and style, including the authoring base, font sources and representative samples.
3. Produce or revise images, replacing the intended lettering and matching the artwork while preserving unrelated content and approved effects.
4. Self-review and repair each image and related group, including Simplified Chinese glyphs, layout, and layer composition or animation where applicable.
5. Present source evidence and current Chinese, with official English and previous Chinese where available, plus clear explanations. After maintainer approval, bind the images to the game, check actual display and complete final human corrections and verification before release.

Many images were first made by the maintainer earlier and later revised, supplemented or repaired.
Today's workflow grew from that work; it does not mean every historical image used today's process
or models. Suitable outputs are reused, while affected stages are revisited for repairs. Known issues
in older assets remain issues to address.

Published patches already include the maintainer's reviews and corrections implemented before that
version's release. Later feedback and ParaTranz edits feed future versions. This does not imply every
historical test package has had full human proofreading or full-route validation. Some TDA passages
have been human-proofread; some text in *Before the Cherry Blossoms Bloom* was provided by 红桃皇后假说.

See the [complete text workflow](../../Localization-MakeGamesSpeak/Text-AITranslationWorthReading/workflow.en.md)
and [five-stage image workflow](../../Localization-MakeGamesSpeak/Images-MakeItLookNative/README.md).

To work on another language, reconstruct Japanese source from your own lawful game copy, preserve
stable identities and source hashes, and create separate target-language files. The current tools
are reusable components; they do not yet provide a universal one-command finished patch pipeline.
