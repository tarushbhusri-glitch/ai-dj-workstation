# Licensing preparation (Milestone 7)

This is the checklist for choosing how AI DJ Workstation is licensed and sold. It is not legal
advice; confirm the final choice with a lawyer before a public release.

## 1. The deciding dependency: JUCE 9

JUCE is offered under **AGPLv3** or a **commercial JUCE licence** (https://juce.com/legal/juce-9-licence/).

| Option | What it means for this app | Cost |
|---|---|---|
| A. AGPLv3 | The whole app must be released as AGPLv3: anyone who receives it (or uses it over a network) can get the complete source code and redistribute it. Selling copies is allowed, but competitors may rebuild it for free. | none |
| B. JUCE commercial licence (Indie / Pro, depending on revenue) | The app can be closed source under your own licence (EULA). Keep the JUCE licence active while you distribute. | yearly or perpetual fee per JUCE's price list |

Until this is decided, builds are marked **pre-release for private testing** (`installer/LICENSE.txt`)
and must not be distributed publicly.

## 2. Everything else is permissive

| Component | Licence | Obligation |
|---|---|---|
| Signalsmith Stretch, Signalsmith Linear | MIT | keep the copyright notice (THIRD_PARTY_NOTICES.txt) |
| SQLite | public domain | none |
| FLAC, Ogg, Vorbis, Opus, HarfBuzz (inside JUCE) | BSD-3 / MIT | keep the notices (THIRD_PARTY_NOTICES.txt) |
| Windows Media Foundation | part of Windows | none |
| Catch2 | BSL-1.0 | tests only, not shipped |
| Inno Setup (installer builder) | Inno Setup licence (free, commercial use allowed) | build tool only |

`THIRD_PARTY_NOTICES.txt` is generated from the exact sources used in the build
(`cmake/ThirdPartyNotices.cmake`) and installed next to the program.

## 3. AI models

No machine-learning weights are shipped: analysis is signal processing written for this project.
Popular music-AI weights are **not** commercially usable (Demucs/MUSDB18-trained stem models,
madmom, Essentia models: non-commercial terms). See `docs/AI_RESEARCH.md` before adding any model;
Beat This! (MIT code and weights) is the preferred candidate for a learned beat tracker.

## 4. Content and services

* The app ships no music. Demo tracks are synthesised by the app itself.
* Streaming services are not integrated (no agreements); the UI says so. Adding one needs that
  service's written permission and API terms that allow DJ use.
* MIDI: no vendor mappings are bundled (mappings are learned by the user), so no controller
  maker's trademarks or files are used.

## 5. Before a public release

1. Choose option A or B above; if B, buy the JUCE licence and write the EULA (replace
   `installer/LICENSE.txt`).
2. Pick a product name and check trademarks; set `COMPANY_NAME` / `AppPublisher`.
3. Get a code-signing certificate (see `docs/RELEASE.md`) so Windows SmartScreen trusts the installer.
4. Write a privacy notice (the app collects nothing; the optional update check sends a normal
   HTTPS request to your update server).
5. If AGPLv3: publish the source for every released version and add the licence text and a
   "source code" link in Settings > About.
