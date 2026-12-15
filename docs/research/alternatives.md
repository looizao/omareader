# Open-source apps like omareader, and which could be extended

Research date: 2026-12-14. Every claim links to the project's own repository,
source code, docs or release notes. Source links are pinned to the commit that
was read, so line numbers stay valid. Anything not checked against a primary
source is marked **unverified**. Contributor counts come from the GitHub
contributors API (anonymous authors included), so read them as rough sizes.

## 1. Short answer

**Does anything already do offline neural TTS with per-word highlighting?**
Yes, two projects do, apart from omareader:

- **OpenReader** (MIT) runs Kokoro-82M locally and highlights word by word
  using the phoneme durations Kokoro itself returns, the same idea omareader
  relies on through Kokoros' timestamped model
  ([engine.ts L1-13](https://github.com/richardr1126/openreader/blob/189e7ef7443c0b4deb1c91ade57392db2b8f4713/packages/compute-worker/src/inference/kokoro/engine.ts#L1-L13)).
  It is a Next.js web app with an Electron desktop build, not a native app.
- **Lue** (GPL-3.0) is a terminal reader that takes word timings from the
  Python Kokoro pipeline
  ([kokoro_tts.py L176-219](https://github.com/paulilaaso/lue/blob/e00458946092540dc760aa754cfd841e62dc845b/lue/tts/kokoro_tts.py#L176-L219)).
  That pipeline only produces timestamps for English
  ([kokoro pipeline.py L384-395](https://github.com/hexgrad/kokoro/blob/dfb907a02bba8152ca444717ca5d78747ccb4bec/kokoro/pipeline.py#L384-L395)),
  and Lue's default voice is the online Edge TTS
  ([README](https://github.com/paulilaaso/lue#readme)).

Close behind: **calibre's viewer** has shipped local Kokoro and Piper voices
since 9.16.0 (2026-10-09), but highlights only the sentence being read
([Changelog.txt](https://github.com/kovidgoyal/calibre/blob/afcf83ab3e132a0299b0420218ef0ebb691ffb1d/Changelog.txt#L415-L422),
[types.py L276-292](https://github.com/kovidgoyal/calibre/blob/afcf83ab3e132a0299b0420218ef0ebb691ffb1d/src/calibre/gui2/tts/types.py#L276-L292)).
**Readest** highlights word by word with Kokoro and Qwen3-TTS, but only
through its paid cloud service, Readest Voice
([v0.12.16 release notes](https://github.com/readest/readest/releases/tag/v0.12.16)).

**The best candidates to extend, in order:**

1. **Readest** (AGPL-3.0): the most active reader by far (1,234 commits in the
   last three months), and omareader's own inspiration. It has a clean engine
   seam (`SpeechProvider`) that already carries word timings, and its
   maintainer has said a local engine is under consideration
   ([issue #6805](https://github.com/readest/readest/issues/6805)). The catches
   for Omarchy: Edge (cloud) is the default engine, telemetry is on by
   default, local custom TTS servers are a paid feature in official builds,
   and the Linux build needs XWayland. Upstream work here reaches the most
   people.
2. **calibre viewer** (GPL-3.0): it already runs Kokoro in-process on the CPU
   with ONNX Runtime, so word tracking would be a contained upstream change:
   read Kokoro's duration output as well as the audio. It is Qt 6, offline
   once voices are downloaded, and has customisable keyboard shortcuts. The
   catch is that calibre is a large application run by one maintainer, with
   bugs on Launchpad and GitHub used only for pull requests
   ([README](https://github.com/kovidgoyal/calibre/blob/afcf83ab3e132a0299b0420218ef0ebb691ffb1d/README.md)).
3. **OpenReader** (MIT): the closest in features today (local Kokoro, word
   highlighting, EPUB/PDF/TXT/MD/DOCX, M4B/MP3 export, skipping citations).
   It is the right project to study or borrow from (it's MIT), but a weak base
   for an Omarchy app. It is a web stack with a job-queue worker and automatic
   updates on by default, local Kokoro covers five languages, and about eleven
   contributors maintain it.

None of them follows the Omarchy theme, runs natively on Wayland from a
single Qt binary, or has omareader's offline guarantee as a design rule.
Extending one would add omareader's features to an app that is otherwise
much bigger, not replace omareader as an Omarchy app. Section 4 compares the
two directions.

## 2. Comparison table

"Highlight" means what lights up as the voice reads, on Linux. "Offline"
means whether reading aloud works with no network once set up. Activity is
commits to the default branch between 2026-09-14 and 2026-12-14.

| Name | License | Stack | TTS engines | Highlight granularity | Offline | Extensibility (TTS seam) | Last release / activity |
| --- | --- | --- | --- | --- | --- | --- | --- |
| **omareader** (for reference) | MIT | C++17, Qt 6 Quick, qmake | Kokoros (Kokoro-82M, CPU); Qwen3-TTS (NVIDIA GPU) | Word, from TTS timestamps | Yes, by design; network only on request | In-tree engines | v0.19.0 |
| **Readest** | AGPL-3.0 | TypeScript, Next.js 16, Tauri v2 (CEF on Linux, X11 only) | Edge TTS (cloud, default); Web Speech; Speech Dispatcher (Linux); custom OpenAI-compatible servers (paid in official builds); Readest Voice (paid cloud Kokoro and Qwen3-TTS); EPUB 3 Media Overlays | Word for Edge, Readest Voice, Fish Audio, ElevenLabs. Sentence for Speech Dispatcher, Web Speech and other custom servers (Kokoro-FastAPI included) | Only through Speech Dispatcher, or a local server in a paid or self-hosted build | `SpeechProvider` interface (`services/tts/providers/types.ts`), `capabilities.wordBoundaries` | v0.12.26, 2026-11-26; 1,234 commits; ~199 contributors |
| **calibre viewer** | GPL-3.0 | Python and C++, Qt 6; viewer UI in RapydScript on QtWebEngine | In-process "Neural engine" (Kokoro and Piper on ONNX Runtime); Speech Dispatcher; flite | Sentence for Kokoro and Piper; word for Speech Dispatcher when its module reports marks (espeak-ng does) | Yes, once voices are downloaded (downloaded automatically on first use) | `TTSBackend` and `available_engines()` in `gui2/tts/types.py`; Kokoro inference in `utils/tts/piper.cpp`; no TTS plugin API | v9.20.0, 2026-12-04; 1,968 commits; ~520 contributors |
| **OpenReader** | MIT | TypeScript, Next.js; Electron desktop app; Node worker with onnxruntime-node | Local Kokoro-82M; self-hosted OpenAI-compatible (Kokoro-FastAPI, KittenTTS, Orpheus, Supertonic); cloud (OpenAI, Replicate, Google AI Studio, Fish Audio, OpenRouter) | Word: Kokoro durations for local Kokoro, ONNX Whisper alignment for others | Yes with local Kokoro, after a ~319 MB model download; auto-updates on by default | Provider catalog in `packages/tts`; inference in `packages/compute-worker` | v5.7.1, 2026-12-12; 221 commits; ~11 contributors |
| **Foliate** | GPL-3.0 (foliate-js: MIT) | GJS, GTK 4, libadwaita, WebKitGTK | Speech Dispatcher only (SSIP, SSML mode) | Word if the Speech Dispatcher module reports SSML marks: espeak-ng yes; Piper through Pied or speechd's own Piper module no (**inferred from source, not tested**) | Yes | `SSIPClient` in `src/speech.js`; foliate-js `tts.js` turns text into SSML with word marks | 3.3.0, 2025-04-01; last commit 2026-04-08; none in the last three months; ~108 contributors |
| **Thorium Reader** | BSD-3-Clause | TypeScript, Electron, Readium (r2-navigator-js) | Web Speech API (Chromium, which uses Speech Dispatcher on Linux); EPUB 3 Media Overlays | Word where the voice emits boundary events. On Linux Chromium sends plain text and emits no word events, so sentence or utterance (**inferred from Chromium source, not tested**) | Yes with local Speech Dispatcher modules | `readaloud.ts` in the vendored navigator; no plugin system | v3.5.1, 2026-09-02; 350 commits; ~53 contributors |
| **Lue** | GPL-3.0 | Python, terminal UI | Edge TTS (cloud, default); Kokoro (local, optional) | Word (Edge; Kokoro in English only) and sentence, toggleable | Only with Kokoro configured | `TTSBase` in `lue/tts/base.py`, with a developer guide for new models | v0.6.0, 2026-12-08; 3 commits; a couple of contributors |
| **Sioyek** | GPL-3.0 | C++, Qt 6, MuPDF (PDF-first) | Qt TextToSpeech (Speech Dispatcher on Linux) | Moves a line ruler; per-word callbacks only when the engine reports `WordByWordProgress`, which Qt's speechd engine does not | Yes | `TextToSpeechHandler` abstract class (`pdf_viewer/utils.h`) | Stable v2.0.0, 2022-12-16; TTS only in the sioyek3 alpha (2024) and `development` branch; 17 commits; ~57 contributors |
| **Okular** | GPL-2.0-or-later (KDE) | C++, Qt 6, KDE Frameworks | Qt TextToSpeech | None: `say()` only, no word signal used | Yes | `OkularTTS` in `part/tts.cpp`; Qt TTS has no documented third-party engine API | Ships with KDE Gear; master is 27.03.70 dev, last commit 2026-12-13 |
| **Speech Note (dsnote)** | MPL-2.0 | C++, Qt | Piper, Kokoro (CPU, CUDA, ROCm), Qwen3-TTS, Coqui, espeak-ng, RHVoice, F5, Parler and more | None found (not an ebook reader) | Yes, entirely offline | `tts_engine` base class (`src/tts_engine.hpp`) | b4.9.1-1, 2026-09-05; 133 commits; ~23 contributors |
| **KOReader** | AGPL-3.0 | Lua, own UI toolkit (e-ink first) | None in core; an open PR adds an Android-only TTS plugin | n/a | n/a | `.koplugin` plugin system | v2026.07.1, 2026-08-01; 259 commits; ~476 contributors |
| **Bookworm (blindpandas)** | GPL-2.0-or-later | Python, wxPython | SAPI, OneCore, Piper | Not checked | Yes | `platforms/win32/speech_engines` | 2026.2, 2026-07-31; distributed for Windows only |

Audiobook generators and engines (no reading view, but relevant as engines or
as a pre-generation route):

| Name | License | Stack | TTS engines | Timing output | Offline | Last release / activity |
| --- | --- | --- | --- | --- | --- | --- |
| **Kokoros** | Apache-2.0 | Rust CLI and OpenAI-compatible server | Kokoro-82M (ONNX) | `--timestamps` writes a word TSV; the HTTP server returns none | Yes | No releases; last commit 2026-10-05; ~34 contributors |
| **Kokoro-FastAPI** | Apache-2.0 | Python, FastAPI | Kokoro-82M | `/dev/captioned_speech` returns word timestamps | Yes (self-hosted) | v0.10.0, 2026-11-08 |
| **abogen** | MIT | Python, PyQt6 GUI and Flask web UI | Kokoro-82M (Supertonic in the web UI) | Subtitles per word, sentence or line (SRT, ASS) | Yes, with an option to stop Kokoro downloading | v1.3.1, 2026-02-06; 40 commits |
| **audiblez** | MIT | Python, CLI and simple GUI | Kokoro-82M | None found | Yes | No releases; last commit 2026-02-27 |
| **epub2tts** | Apache-2.0 | Python CLI | Coqui (XTTS, VITS), Kokoro, Edge (cloud), OpenAI (cloud) | None found | With Coqui or Kokoro | No releases; last commit 2026-02-08 |
| **ebook2audiobook** | Apache-2.0 | Python, Gradio web UI | Over 50 engines, Kokoro, Piper, XTTSv2 and Qwen3 TTS among them | None found | Yes, models can be preloaded | v26.12.12, 2026-12-13 |
| **Storyteller** | MIT | TypeScript server, web and mobile apps | None: aligns audiobooks you already own | Forced alignment into EPUB 3 Media Overlays | Yes (self-hosted) | No GitHub releases (GitLab is the home); last commit 2026-12-12 |
| **Speech Dispatcher** | GPL/LGPL | C daemon and modules | espeak-ng, Piper (native module in master, unreleased), Kitten, generic command modules | Index marks from espeak-ng and Kitten; none from Piper or generic modules | Yes | 0.12.1, 2025-05-06 |
| **Pied** | GPL-3.0 | Dart, Flutter | Installs Piper voices into Speech Dispatcher | None (generic module) | Yes | v0.3.2, 2026-10-10 |

## 3. Candidates in detail

### Readest

- **What it is.** "A modern rewrite of Foliate" on Next.js 16 and Tauri v2,
  for macOS, Windows, Linux, Android, iOS and the web
  ([README L8](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/README.md?plain=1#L8)).
  It reads EPUB, PDF, MOBI, AZW3, FB2, CBZ, TXT, HTML and Markdown, and has
  full keyboard navigation
  ([README L50-68](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/README.md?plain=1#L50-L68)).
  It renders books with a fork of foliate-js
  ([.gitmodules](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/.gitmodules)).
  License AGPL-3.0 (GitHub API).
- **Linux and Wayland.** The Linux builds, Flatpak included, use CEF with an
  X11 window backend, so Wayland sessions need XWayland
  ([README L204-225](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/README.md?plain=1#L204-L225)).
- **TTS engines.** The controller builds Web Speech, Edge, Readest Voice, a
  custom OpenAI-compatible client, a native client (Android, iOS, or Speech
  Dispatcher on Linux) and a Media Overlay client, and tries Edge first when it
  is reachable
  ([TTSController.ts L348-376 and L620-655](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/apps/readest-app/src/services/tts/TTSController.ts#L348-L376)).
  Edge is Microsoft's online service
  ([providers/edge.ts](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/apps/readest-app/src/services/tts/providers/edge.ts)).
  Speech Dispatcher support arrived in v0.12.20 ("read aloud with Speech
  Dispatcher voices on Linux", PR #7314,
  [release notes](https://github.com/readest/readest/releases/tag/v0.12.20)),
  through a Rust SSIP client in a Tauri plugin
  ([speech_dispatcher.rs](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/apps/readest-app/src-tauri/plugins/tauri-plugin-native-tts/src/speech_dispatcher.rs)).
  Readest Voice ("premium read-aloud voices for Plus and Pro") and custom
  OpenAI-compatible services came in v0.12.16
  ([release notes](https://github.com/readest/readest/releases/tag/v0.12.16)).
  The Readest Voice catalogue includes Kokoro voices
  ([catalog.ts L30-32](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/apps/readest-app/src/libs/readestVoice/catalog.ts#L30-L32)),
  synthesised on Readest's GPU workers
  ([providers/readest.ts L19-38](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/apps/readest-app/src/services/tts/providers/readest.ts#L19-L38)).
- **Highlight granularity.** The client reports a `wordBoundaries`
  capability. When it is true, the controller highlights word by word and
  drops the sentence highlight
  ([TTSClient.ts L13-16](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/apps/readest-app/src/services/tts/TTSClient.ts#L13-L16)).
  The buffered client (Edge, Readest Voice, custom services) says true
  ([BufferedTTSClient.ts L925](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/apps/readest-app/src/services/tts/BufferedTTSClient.ts#L925)).
  Native and Web Speech say false
  ([NativeTTSClient.ts L372](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/apps/readest-app/src/services/tts/NativeTTSClient.ts#L372),
  [WebSpeechClient.ts L308](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/apps/readest-app/src/services/tts/WebSpeechClient.ts#L308)).
  The Linux doc says: "There are no word timings or downloadable audio for
  these voices"
  ([linux-system-tts.md L21](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/apps/readest-app/docs/linux-system-tts.md#L21)).
  Among custom services, "Only Fish and ElevenLabs return word timings; the
  others highlight sentences", Kokoro-FastAPI included
  ([openaiCompatible.ts L1-8](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/apps/readest-app/src/services/tts/providers/openaiCompatible.ts#L1-L8)).
- **Offline.** With the defaults, it is not offline. Edge (cloud) is preferred.
  Telemetry defaults to on (`telemetryEnabled: true`,
  [constants.ts L282](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/apps/readest-app/src/services/constants.ts#L282)),
  sent with PostHog
  ([package.json](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/apps/readest-app/package.json)),
  and it can be switched off in settings. Custom TTS services, the
  way to point Readest at a local Kokoro server, are gated as a premium
  feature: allowed on a paid plan, after a one-off purchase, or in a
  self-hosted build
  ([access.ts L189-228](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/apps/readest-app/src/utils/access.ts#L189-L228)).
- **Extensibility.** The cleanest TTS seam of any candidate. `SpeechProvider`
  turns text into compressed audio plus word boundaries "and nothing else".
  Scheduling, playback, time-stretch and word tracking live above it, so "a
  new engine ... is one adapter implementing this contract"
  ([providers/types.ts L1-14 and L70-120](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/apps/readest-app/src/services/tts/providers/types.ts#L1-L14)).
  Boundaries use Edge's shape (100 ns ticks, verbatim text spans), and a
  provider that leaves them out falls back to sentence highlighting.
- **Maintainer stance.** On a request for local desktop TTS, the maintainer
  pointed to system voices and custom servers ("for example a local Kokoro or
  Piper server"), and added: "We will certainly consider shipping a local TTS
  engine with some voices on capable devices"
  ([issue #6805](https://github.com/readest/readest/issues/6805)). A Piper
  request was closed as a duplicate of Kokoro support
  ([issue #2590](https://github.com/readest/readest/issues/2590)).
- **Health.** v0.12.26 on 2026-11-26, 1,234 commits in the last three months,
  about 199 contributors (GitHub API).
- **Gaps against omareader.** Cloud TTS by default, telemetry on by default,
  X11/XWayland only on Linux, local word highlighting not possible without
  code changes, local servers paid in official builds. No OCR for scanned
  PDFs, dialogue voice or pronunciation lexicon turned up in a code search
  (**unverified**: absent from a search is not proof of absence). DOCX and ODT
  are not in its format list.

### calibre E-book viewer

- **What it is.** Part of calibre (GPL-3.0, Python and C++ on Qt 6). The
  viewer "can view all the major e-book formats", and the word or sentence
  being read is highlighted. Shortcuts "can be customised in the viewer
  Preferences" ([viewer manual](https://manual.calibre-ebook.com/viewer.html)).
  The manual doesn't say whether the viewer opens PDFs directly
  (**unverified**).
- **TTS engines.** `available_engines()` offers the Qt engines (flite on
  Linux), a "Neural Engine (Kokoro and Piper voices)" whose networks "are
  run locally on your computer", and Speech Dispatcher on Linux
  ([types.py L220-313](https://github.com/kovidgoyal/calibre/blob/afcf83ab3e132a0299b0420218ef0ebb691ffb1d/src/calibre/gui2/tts/types.py#L220-L313)).
  The neural engine is the default when present
  ([types.py L316-325](https://github.com/kovidgoyal/calibre/blob/afcf83ab3e132a0299b0420218ef0ebb691ffb1d/src/calibre/gui2/tts/types.py#L316-L325)).
  Kokoro arrived in 9.16.0 (2026-10-09). "The voice will be automatically
  downloaded the first time it is used"
  ([Changelog.txt L415-422](https://github.com/kovidgoyal/calibre/blob/afcf83ab3e132a0299b0420218ef0ebb691ffb1d/Changelog.txt#L415-L422)).
  Kokoro runs in calibre's own C++ extension on ONNX Runtime, with a G2P
  ported from misaki and espeak-ng as fallback
  ([piper.cpp L176-210](https://github.com/kovidgoyal/calibre/blob/afcf83ab3e132a0299b0420218ef0ebb691ffb1d/src/calibre/utils/tts/piper.cpp#L176-L210),
  [kokoro.py L1-9](https://github.com/kovidgoyal/calibre/blob/afcf83ab3e132a0299b0420218ef0ebb691ffb1d/src/calibre/utils/tts/kokoro.py#L1-L9)).
  The editor can also add narration to a book ("Edit book: Add text
  narration",
  [Changelog.txt L1638](https://github.com/kovidgoyal/calibre/blob/afcf83ab3e132a0299b0420218ef0ebb691ffb1d/Changelog.txt#L1638)),
  and the viewer has audio ebook controls
  ([Changelog.txt L163](https://github.com/kovidgoyal/calibre/blob/afcf83ab3e132a0299b0420218ef0ebb691ffb1d/Changelog.txt#L163)).
- **Highlight granularity.** The neural engine is declared
  `TrackingCapability.Sentence`. Speech Dispatcher is `WordByWord`, though "it
  depends on the underlying output module. The default espeak output module
  does support it"
  ([types.py L28-32 and L276-310](https://github.com/kovidgoyal/calibre/blob/afcf83ab3e132a0299b0420218ef0ebb691ffb1d/src/calibre/gui2/tts/types.py#L276-L310)).
- **Why Kokoro is only per sentence.** The inference call asks ONNX Runtime
  for output 0 alone, the waveform
  ([piper.cpp L197-205](https://github.com/kovidgoyal/calibre/blob/afcf83ab3e132a0299b0420218ef0ebb691ffb1d/src/calibre/utils/tts/piper.cpp#L197-L205)).
  Kokoro exports that also return per-phoneme durations make word timings
  possible with no second model: OpenReader does this
  ([engine.ts L8-9](https://github.com/richardr1126/openreader/blob/189e7ef7443c0b4deb1c91ade57392db2b8f4713/packages/compute-worker/src/inference/kokoro/engine.ts#L8-L9)),
  and so does Kokoros' timestamped model
  ([Kokoros README L157-159](https://github.com/lucasjinreal/Kokoros/blob/dda39518d210ba48a63782e524eaee435eab17a7/README.md?plain=1#L157-L159)).
- **Extensibility.** Backends subclass `TTSBackend`
  ([types.py L335-396](https://github.com/kovidgoyal/calibre/blob/afcf83ab3e132a0299b0420218ef0ebb691ffb1d/src/calibre/gui2/tts/types.py#L335-L396)).
  The viewer's read-aloud UI lives in
  [read_aloud.pyj](https://github.com/kovidgoyal/calibre/blob/afcf83ab3e132a0299b0420218ef0ebb691ffb1d/src/pyj/read_book/read_aloud.pyj).
  No plugin hook for TTS engines turned up, so changes go upstream. "GitHub is
  only used for code hosting and pull requests"; bugs and feature requests go
  to Launchpad
  ([README L32-33](https://github.com/kovidgoyal/calibre/blob/afcf83ab3e132a0299b0420218ef0ebb691ffb1d/README.md?plain=1#L32-L33)).
- **Health.** v9.20.0 on 2026-12-04, 1,968 commits in the last three months,
  about 520 contributors (GitHub API).
- **Gaps against omareader.** Sentence highlighting only with neural voices.
  The viewer is one window inside a large library manager. It doesn't follow
  the Omarchy theme. omareader's extras (footnote and citation skipping,
  dialogue voice, pronunciation lexicon, RSVP, OCR, Qwen3-TTS) were not
  looked for in calibre (**unverified**).

### OpenReader

- **What it is.** "An open-source, self-host-friendly text-to-speech document
  reader built with Next.js for EPUB, PDF, TXT, MD, and DOCX with
  multilingual, synchronized read-along playback". MIT. There is a desktop app
  for macOS, Windows and Linux (AppImage and .deb)
  ([README](https://github.com/richardr1126/openreader/blob/189e7ef7443c0b4deb1c91ade57392db2b8f4713/README.md)),
  built on Electron 45
  ([desktop/package.json](https://github.com/richardr1126/openreader/blob/189e7ef7443c0b4deb1c91ade57392db2b8f4713/desktop/package.json)).
- **TTS engines.** Local Kokoro with no API key; self-hosted OpenAI-compatible
  servers (Kokoro-FastAPI, KittenTTS-FastAPI, Orpheus-FastAPI, Supertonic);
  cloud APIs (OpenAI, Replicate, Google AI Studio, Fish Audio, OpenRouter)
  ([README](https://github.com/richardr1126/openreader/blob/189e7ef7443c0b4deb1c91ade57392db2b8f4713/README.md)).
  Local Kokoro runs on onnxruntime-node in its own worker thread, with a
  misaki port for English and learned tables for Spanish, Hindi, Italian and
  Portuguese ("no espeak, no GPL phonemizer")
  ([engine.ts L1-13](https://github.com/richardr1126/openreader/blob/189e7ef7443c0b4deb1c91ade57392db2b8f4713/packages/compute-worker/src/inference/kokoro/engine.ts#L1-L13)).
  The desktop build speaks English, Spanish, Italian, Brazilian Portuguese and
  Hindi with Kokoro, after a ~319 MB download on first launch
  ([desktop-app.mdx L31-33](https://github.com/richardr1126/openreader/blob/189e7ef7443c0b4deb1c91ade57392db2b8f4713/docs-site/content/docs/(guide)/desktop-app.mdx)).
- **Highlight granularity.** Word: "Word-by-word highlighting from local
  Kokoro's own phoneme durations, or ONNX Whisper alignment for other
  providers"
  ([README](https://github.com/richardr1126/openreader/blob/189e7ef7443c0b4deb1c91ade57392db2b8f4713/README.md)).
  The code maps duration frames to words
  ([engine.ts L175-250](https://github.com/richardr1126/openreader/blob/189e7ef7443c0b4deb1c91ade57392db2b8f4713/packages/compute-worker/src/inference/kokoro/engine.ts#L175-L250)).
  PDF highlighting follows layout detected with PP-DocLayoutV3.
- **Offline.** Reading with local Kokoro needs no network once the model is
  downloaded. The desktop app checks GitHub Releases and downloads updates in
  the background by default; this can be turned off in Settings
  ([desktop-app.mdx L52-54](https://github.com/richardr1126/openreader/blob/189e7ef7443c0b4deb1c91ade57392db2b8f4713/docs-site/content/docs/(guide)/desktop-app.mdx),
  [updates.mjs L16](https://github.com/richardr1126/openreader/blob/189e7ef7443c0b4deb1c91ade57392db2b8f4713/desktop/src/updates.mjs#L16)).
- **Extensibility.** TTS providers sit in `packages/tts/src` (provider
  catalog, policy, generation) and local inference in
  `packages/compute-worker/src/inference`. The worker runs on a NATS
  JetStream-backed control plane (README). Adding Qwen3-TTS or another local
  model means a new inference module in the worker.
- **Health.** v5.7.1 on 2026-12-12, 221 commits in the last three months, about
  11 contributors (GitHub API).
- **Gaps against omareader.** No MOBI/AZW3, FB2 or ODT. No OCR for scanned
  PDFs found. No keyboard-first design found in the docs (**unverified**). A
  web stack rather than a native Wayland Qt app. Local Kokoro is limited to
  five languages (omareader's Kokoros also covers French, Japanese and
  Mandarin). No GPU voice.

### Foliate

- **What it is.** A GTK 4/libadwaita reader in GJS on WebKitGTK, GPL-3.0
  ([README L14-23](https://github.com/johnfactotum/foliate/blob/67b6676d3f936c5edea91d4d903385ef39dd25c0/README.md?plain=1#L14-L23)).
  Its engine, foliate-js (MIT), reads EPUB, MOBI, KF8 (AZW3), FB2, CBZ and PDF
  ("experimental")
  ([foliate-js README L6](https://github.com/johnfactotum/foliate-js/blob/78914aef4466eb960965702401634c2cb348e9b1/README.md?plain=1#L6)).
- **TTS.** "For text-to-speech support, install `speech-dispatcher` and output
  modules such as `espeak-ng`" (README L23). Foliate talks SSIP itself, turns
  SSML mode on and listens for all notifications
  ([speech.js L69-91](https://github.com/johnfactotum/foliate/blob/67b6676d3f936c5edea91d4d903385ef39dd25c0/src/speech.js#L69-L91)).
  Each reported mark becomes a highlight
  ([tts.js L66-76](https://github.com/johnfactotum/foliate/blob/67b6676d3f936c5edea91d4d903385ef39dd25c0/src/tts.js#L66-L76)).
- **Highlight granularity.** foliate-js wraps each word (default granularity
  `word`) in an SSML `<mark>`
  ([view.js L584-589](https://github.com/johnfactotum/foliate-js/blob/78914aef4466eb960965702401634c2cb348e9b1/view.js#L584-L589),
  [tts.js L24-33 and L99-115](https://github.com/johnfactotum/foliate-js/blob/78914aef4466eb960965702401634c2cb348e9b1/tts.js#L24-L33)),
  so words light up only if the Speech Dispatcher module reports index marks.
  espeak-ng does
  ([speechd espeak.c](https://github.com/brailcom/speechd/blob/c5016a0c5b8a80c956076f5eb902a2072c27abc9/src/modules/espeak.c)).
  Neural options do not: Pied sets Piper up as a `sd_generic` module
  ([templates.dart L5 and L42](https://github.com/Elleo/pied/blob/9c13e6a0bd9b012e81b821854a92eb54af944126/lib/templates.dart#L5)),
  and generic modules report no marks
  ([generic.c](https://github.com/brailcom/speechd/blob/c5016a0c5b8a80c956076f5eb902a2072c27abc9/src/modules/generic.c)).
  Speech Dispatcher's new native Piper module strips the SSML
  ([piper.cpp L241](https://github.com/brailcom/speechd/blob/c5016a0c5b8a80c956076f5eb902a2072c27abc9/src/modules/piper.cpp#L241)).
  So with Piper, Foliate highlights nothing per word (**inferred from source,
  not tested**). Users ask about Piper in open issues
  ([#1370](https://github.com/johnfactotum/foliate/issues/1370),
  [#1569](https://github.com/johnfactotum/foliate/issues/1569)).
- **Extensibility.** The TTS layer is small (`speech.js`, `tts.js`). A Kokoro
  backend could replace `SSIPClient` with a process client that yields marks
  as timestamps arrive. The other way is a Speech Dispatcher module (see
  section 4).
- **Health.** Last release 3.3.0 on 2025-04-01, last commit 2026-04-08, no
  commits in the last three months, about 108 contributors. Readest describes
  itself as Foliate's modern rewrite, which is where the momentum went.

### Thorium Reader

- **What it is.** EDRLab's EPUB reader for Windows, macOS and Linux
  ([README](https://github.com/edrlab/thorium-reader/blob/01bec38465df3e9173eaa8301ba03058b4c8a3d9/README.md)),
  Electron 44 with Readium's navigator and `@readium/speech`
  ([package.json L455 and L586](https://github.com/edrlab/thorium-reader/blob/01bec38465df3e9173eaa8301ba03058b4c8a3d9/package.json#L455)).
  BSD-3-Clause.
- **TTS.** Web Speech API: `speechSynthesis.speak` with an `onboundary`
  handler for word positions
  ([readaloud.ts L1649 and L1718](https://github.com/edrlab/thorium-reader/blob/01bec38465df3e9173eaa8301ba03058b4c8a3d9/src/r2-xxx-js/r2-navigator-js/electron/renderer/webview/readaloud.ts#L1649)).
  On Linux, Chromium's Speech Dispatcher backend is switched on at startup
  ([main.ts L108](https://github.com/edrlab/thorium-reader/blob/01bec38465df3e9173eaa8301ba03058b4c8a3d9/src/main.ts#L108)).
  Thorium also plays EPUB 3 Media Overlays
  ([media-overlays.ts](https://github.com/edrlab/thorium-reader/blob/01bec38465df3e9173eaa8301ba03058b4c8a3d9/src/r2-xxx-js/r2-navigator-js/electron/renderer/media-overlays.ts)).
- **Highlight granularity on Linux.** Chromium sends Speech Dispatcher plain
  text (`SPD_TEXT`), and turns an index mark into a "marker" event with
  no word length
  ([tts_linux.cc L235 and L379-383](https://github.com/chromium/chromium/blob/02f1d0d20a9811031800a86566a4e11933533184/content/browser/speech/tts_linux.cc#L379-L383)).
  So no word boundary events reach Thorium, and it highlights the sentence or
  utterance (**inferred from source, not tested**). On Windows and macOS it
  highlights words.
- **Extensibility.** No plugin system. Kokoro would replace the
  `speechSynthesis` path in the vendored `readaloud.ts`.
- **Health.** v3.5.1 on 2026-09-02, 350 commits in the last three months,
  about 53 contributors.

### Lue

- Terminal reader for EPUB, PDF, DOCX, HTML, RTF, TXT and MD; GPL-3.0; a
  "Modular TTS System" with Edge TTS (default, online) and Kokoro
  (local/offline); word and sentence highlighting toggled with `w` and `s`;
  a single-word speed-reading mode
  ([README](https://github.com/paulilaaso/lue/blob/e00458946092540dc760aa754cfd841e62dc845b/README.md)).
- Word timings come from the Python Kokoro pipeline's `token.start_ts`
  ([kokoro_tts.py L176-219](https://github.com/paulilaaso/lue/blob/e00458946092540dc760aa754cfd841e62dc845b/lue/tts/kokoro_tts.py#L176-L219)),
  which Kokoro computes only for English
  ([pipeline.py L384-395](https://github.com/hexgrad/kokoro/blob/dfb907a02bba8152ca444717ca5d78747ccb4bec/kokoro/pipeline.py#L384-L395)).
- Engines subclass `TTSBase`
  ([lue/tts/base.py](https://github.com/paulilaaso/lue/blob/e00458946092540dc760aa754cfd841e62dc845b/lue/tts/base.py)).
- v0.6.0 on 2026-12-08, but only 3 commits in the last three months and a
  couple of contributors. The repository moved from
  `superstarryeyes/lue` to `paulilaaso/lue` (GitHub redirect).
- A useful proof that Kokoro word highlighting works in a terminal UI. Too
  small and too different to build on.

### Sioyek

- Keyboard-driven PDF viewer in C++ and Qt 6 on MuPDF, GPL-3.0.
- TTS goes through an abstract `TextToSpeechHandler`, with Qt and Android
  implementations
  ([utils.h L450-497](https://github.com/ahrm/sioyek/blob/9b0ebb23b14ff46bd2d50a280eec27c4b67afe88/pdf_viewer/utils.h#L450-L497)).
  The Qt handler forwards `sayingWord` positions and checks
  `WordByWordProgress`
  ([utils.cpp L4300-4345](https://github.com/ahrm/sioyek/blob/9b0ebb23b14ff46bd2d50a280eec27c4b67afe88/pdf_viewer/utils.cpp#L4300-L4345)).
  The viewer uses those positions to move its line ruler
  ([main_widget.cpp L8860-8900](https://github.com/ahrm/sioyek/blob/9b0ebb23b14ff46bd2d50a280eec27c4b67afe88/pdf_viewer/main_widget.cpp#L8860-L8900)).
  Qt's speechd engine "does not have the WordByWordProgress or Synthesize
  capabilities" ([Qt TextToSpeech engines](https://doc.qt.io/qt-6/qttexttospeech-engines.html)),
  so on Linux there are no word callbacks.
- A Kokoro subclass of `TextToSpeechHandler` would be a small, well-defined
  job, and the codebase is close to omareader's (C++/Qt). But TTS exists only
  on the `development` branch and in the sioyek3 alpha (2024-09-11). The last
  stable release is v2.0.0 from 2022-12-16. It reads PDFs first, not
  reflowable books.

### Okular

- KDE's document viewer. The Speak menu (whole document, from the current
  page, current page, stop, pause) calls `OkularTTS::say()` on a
  `QTextToSpeech`
  ([part/tts.cpp L16-67](https://invent.kde.org/graphics/okular/-/blob/518e5cc44915c29d5589de89574dc5760430adcd/part/tts.cpp#L16-67),
  [part.cpp L3442-3447](https://invent.kde.org/graphics/okular/-/blob/518e5cc44915c29d5589de89574dc5760430adcd/part/part.cpp#L3442-3447)).
  It never connects `sayingWord`, so nothing is highlighted.
- Qt documents no API for third-party TTS engines
  ([Qt TextToSpeech engines](https://doc.qt.io/qt-6/qttexttospeech-engines.html)),
  so a Kokoro engine for Qt (which would benefit Okular, Sioyek and any Qt
  app) would mean Qt's private plugin interfaces or a patch to Qt itself
  (**unverified** whether out-of-tree engine plugins are supported in
  practice).

### Speech Note (dsnote)

- "Linux desktop and Sailfish OS app for note taking, reading and translating
  with offline Speech to Text, Text to Speech and Machine Translation";
  "No data is sent to the Internet"; MPL-2.0
  ([README L1-30](https://github.com/mkiol/dsnote/blob/79610d986c85509903264fd3d5d17f01691696ad/README.md?plain=1#L1-L30)).
- TTS engines include Kokoro, Qwen3-TTS, Piper, Coqui, RHVoice and espeak-ng,
  each a subclass of `tts_engine`
  ([tts_engine.hpp L25 and L234-238](https://github.com/mkiol/dsnote/blob/79610d986c85509903264fd3d5d17f01691696ad/src/tts_engine.hpp#L25),
  [kokoro_engine.cpp](https://github.com/mkiol/dsnote/blob/79610d986c85509903264fd3d5d17f01691696ad/src/kokoro_engine.cpp)).
  It can generate subtitles synchronised to speech
  ([tts_engine.hpp L64-71](https://github.com/mkiol/dsnote/blob/79610d986c85509903264fd3d5d17f01691696ad/src/tts_engine.hpp#L64-L71)).
- It isn't an ebook reader: no EPUB or PDF handling and no read-along
  highlighting in the source. It's a good reference for wrapping many local
  engines in C++, not a base for a reader.

### KOReader

- No TTS in core. The 2014 TTS issue is closed
  ([#545](https://github.com/koreader/koreader/issues/545)), and an open PR
  adds an Android-only "Read Aloud" plugin
  ([PR #14946](https://github.com/koreader/koreader/pull/14946)). The plugin
  list in the tree has no TTS plugin
  ([plugins/](https://github.com/koreader/koreader/tree/master/plugins)).
  Built for e-ink devices; not a fit.

### Others checked briefly

- **Bookworm (blindpandas)**: an accessible reader with SAPI, OneCore and Piper
  engines and Tesseract OCR, "distributed for Microsoft Windows" only
  ([readme.md](https://github.com/blindpandas/bookworm/blob/ec58abd8aad2a23e65e10df6ddf8355cec375bfb/readme.md)).
  **Bookworm (babluboy)**, the elementary OS reader, has had no release since
  1.1.2 in 2019, and a code search found no TTS.
- **Speechfony** ([pguso/speechfony](https://github.com/pguso/speechfony)): a
  Tauri PDF reader with local Kokoro, sentence-level by its description; 15
  stars (**unverified** beyond the GitHub description).
- **Read Aloud** browser extension: includes Piper and Supertonic engines
  ([js/tts-engines.js](https://github.com/Read-Aloud/read-aloud/blob/master/js/tts-engines.js)),
  but it reads web pages, not a local library.
- **Librera Reader** (GPL-3.0) is Android only. **Moon+ Reader** is not open
  source. Both are out of scope.

### Audiobook generators and engines

- **Kokoros** (Apache-2.0, the engine omareader uses): `--timestamps` writes a
  TSV of word, start and end
  ([README L157-159](https://github.com/lucasjinreal/Kokoros/blob/dda39518d210ba48a63782e524eaee435eab17a7/README.md?plain=1#L157-L159)).
  Its OpenAI-compatible server returns no timings: the timing code is not
  in `kokoros-openai/src/lib.rs`.
- **Kokoro-FastAPI** (Apache-2.0): `POST /dev/captioned_speech` returns "audio
  with word-level timestamps"
  ([development.py L208-215](https://github.com/remsky/Kokoro-FastAPI/blob/b59f648ba180460f7768c523d277d3c3c9c5a3a9/api/src/routers/development.py#L208-L215)).
- **abogen** (MIT): Kokoro to audio plus subtitles, from "1 word" up to
  sentence entries, with an option to stop Kokoro downloading
  ([README L13 and L215-255](https://github.com/denizsafak/abogen/blob/6ee5bfd46effc351124097412346636d5835ec82/README.md?plain=1#L215-L255)).
- **audiblez** (MIT): EPUB to audiobook with Kokoro
  ([README](https://github.com/santinic/audiblez#readme)); last commit
  2026-02-27, no releases.
- **epub2tts** (Apache-2.0): Coqui, Kokoro, Edge and OpenAI engines
  ([README](https://github.com/aedocw/epub2tts#readme)); last commit
  2026-02-08.
- **ebook2audiobook** (Apache-2.0): Gradio app with over 50 engines, Kokoro,
  Piper and Qwen3 TTS among them, and many input formats through Calibre
  ([README](https://github.com/DrewThomasson/ebook2audiobook#readme)).
- **Storyteller** (MIT): aligns an audiobook you own to its ebook by forced
  alignment and plays the result as a read-along
  ([README](https://github.com/smoores-dev/storyteller#readme),
  [the algorithm](https://storyteller-platform.dev/docs/the-algorithm)).
  Readest can play its output
  ([Readest README L65](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/README.md?plain=1#L65)).
- **Speech Dispatcher**: the Kitten module plays audio and reports each index
  mark as it goes
  ([kitten_worker.c L450-454](https://github.com/brailcom/speechd/blob/c5016a0c5b8a80c956076f5eb902a2072c27abc9/src/modules/kitten_worker.c#L450-L454)).
  It is the template for a neural module that would give word highlighting to
  every Speech Dispatcher client. The native Piper and Kitten modules are in
  master. The latest release is 0.12.1 (2025-05-06), so they have not shipped
  yet.

## 4. What extending would take

### Readest: a local Kokoro `SpeechProvider`

Two routes, both above the existing seam:

1. **Small upstream patch.** Teach `openaiCompatible.ts` to call Kokoro-FastAPI's
   `/dev/captioned_speech`, as it already does for Fish Audio and ElevenLabs
   timestamped routes
   ([openaiCompatible.ts L103-105](https://github.com/readest/readest/blob/29ef99a38f244b461dc8e11a14b14b5e37572e8c/apps/readest-app/src/services/tts/providers/openaiCompatible.ts#L103-L105)).
   It would convert `word_timestamps` to Edge-shaped boundaries (100 ns
   ticks). Local Kokoro servers would then highlight per word. Still gated to
   paid or self-hosted builds, and the user runs a Python server.
2. **Bundled engine.** A new `SpeechProvider` backed by a Tauri command that
   runs Kokoros (or ONNX Runtime in Rust) with the timestamped model, returns
   audio plus word boundaries, and caches like the other buffered engines. It
   fits the maintainer's "shipping a local TTS engine" remark
   ([#6805](https://github.com/readest/readest/issues/6805)), but needs model
   download UI and agreement upstream first. A fork would also have to carry
   the CEF/X11 Linux build, the telemetry default and the premium gates.

### calibre: word tracking for Kokoro

In `run_kokoro_inference`, ask for the duration output alongside the audio.
That means a Kokoro ONNX export that has one, such as Kokoros' timestamped
model. Then map phoneme frames back to words in the text calibre sent, and
report word positions, declaring the neural engine `WordByWord` in `types.py`
for Kokoro voices. Piper would stay per sentence. This is a single upstream
pull request in C++ and Python, but it needs Kovid Goyal's agreement on
changing the model file calibre downloads.

### Foliate and every Speech Dispatcher client: a Kokoro module

A Speech Dispatcher output module modelled on the Kitten module would bring
word highlighting with a neural voice to Foliate and calibre's speechd
backend. Thorium would not gain it, because Chromium drops word positions on
Linux. It would run Kokoro, keep the SSML marks with
their text positions, and call `module_report_index_mark` as each word's audio
starts. Readest's Speech Dispatcher path would still not highlight words,
because it declares no word timings. This is the most widely useful
contribution, but it lives in C in a slow-releasing project. Foliate itself
has had no commits since April 2026.

### What omareader has that none of them combine

- Local neural TTS with per-word highlighting in every Kokoro language Kokoros
  supports, plus an optional GPU engine (Qwen3-TTS) with forced-alignment word
  timings. OpenReader comes closest (local Kokoro, five languages, no GPU
  voice).
- A no-network-unless-asked rule as a design constraint: no telemetry, no
  update checks, no cloud default. Readest and OpenReader both reach the
  network by default (telemetry, Edge, update checks).
- Native Wayland through Qt 6 on Omarchy, following the desktop theme and
  driven from the keyboard. Readest needs XWayland; OpenReader and Thorium are
  Electron.
- Tesseract OCR for scanned PDFs, plus DOCX, ODT and FB2 in one reader.
  OpenReader lacks FB2, ODT, Kindle formats and OCR.
- Footnote, citation and URL skipping, a dialogue voice, a pronunciation
  lexicon, RSVP synced to the voice, and a sleep timer. Among the
  candidates only OpenReader advertises skipping citations; the rest were not
  found in a search of their code (**unverified** as absent).

The trade-off: extending Readest or calibre puts word-highlighted local Kokoro
in front of far more readers, and comes with library, sync, OPDS and format
work omareader would otherwise do alone. It does not produce an Omarchy app.
Keeping omareader and contributing the engine piece upstream (the Readest
provider, the calibre duration patch or a Speech Dispatcher module) gives
both.

## 5. Sources

Repositories (metadata, releases and commit counts from the GitHub REST API,
2026-12-14):

- Readest: https://github.com/readest/readest (source read at `29ef99a`)
- calibre: https://github.com/kovidgoyal/calibre (source read at `afcf83a`);
  manual: https://manual.calibre-ebook.com/viewer.html
- OpenReader: https://github.com/richardr1126/openreader (source read at `189e7ef`)
- Foliate: https://github.com/johnfactotum/foliate (`67b6676`);
  foliate-js: https://github.com/johnfactotum/foliate-js (`78914ae`)
- Thorium Reader: https://github.com/edrlab/thorium-reader (`01bec38`)
- Chromium Linux TTS: https://github.com/chromium/chromium/blob/02f1d0d20a9811031800a86566a4e11933533184/content/browser/speech/tts_linux.cc
- Lue: https://github.com/paulilaaso/lue (`e004589`)
- Kokoro (hexgrad): https://github.com/hexgrad/kokoro (`dfb907a`)
- Sioyek: https://github.com/ahrm/sioyek (`9b0ebb2`, `development` branch)
- Okular: https://invent.kde.org/graphics/okular (`518e5cc`)
- Qt TextToSpeech engines: https://doc.qt.io/qt-6/qttexttospeech-engines.html
- Speech Note: https://github.com/mkiol/dsnote (`79610d9`)
- KOReader: https://github.com/koreader/koreader
- Bookworm (blindpandas): https://github.com/blindpandas/bookworm (`ec58abd`);
  Bookworm (babluboy): https://github.com/babluboy/bookworm
- Speech Dispatcher: https://github.com/brailcom/speechd (`c5016a0`)
- Pied: https://github.com/Elleo/pied (`9c13e6a`)
- Kokoros: https://github.com/lucasjinreal/Kokoros (`dda3951`)
- Kokoro-FastAPI: https://github.com/remsky/Kokoro-FastAPI (`b59f648`)
- abogen: https://github.com/denizsafak/abogen (`6ee5bfd`)
- audiblez: https://github.com/santinic/audiblez
- epub2tts: https://github.com/aedocw/epub2tts
- ebook2audiobook: https://github.com/DrewThomasson/ebook2audiobook
- Storyteller: https://github.com/smoores-dev/storyteller (mirror of
  https://gitlab.com/storyteller-platform/storyteller)
- Read Aloud: https://github.com/Read-Aloud/read-aloud
- Speechfony: https://github.com/pguso/speechfony
- Librera Reader: https://github.com/foobnix/LibreraReader
