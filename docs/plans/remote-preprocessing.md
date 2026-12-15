# Plan: OPDS libraries, Kavita progress, and a pre-processing server

Status: built, all five phases released (v0.20.0 to v0.24.0). Research behind it:
[alternatives.md](../research/alternatives.md) for other readers, and notes on
T3 Code's server (`pingdotgg/t3code` at `6f457bc`) and Kavita's API
(`Kareadita/Kavita` at `85721e1`) summarised below.

## What we're building

1. **External libraries over OPDS.** Attach a Kavita library (or any OPDS
   catalogue) and read its EPUBs and PDFs in omareader.
2. **Reading progress back to Kavita**, so Kavita's own reader and omareader
   agree on where you stopped.
3. **A Pre-process button** that sends a book to a server you own. The server
   parses it, runs OCR when needed, and synthesises every sentence with
   **both** Kokoro and Qwen3-TTS, so later you can compare them and keep one.
4. **Audio kept on the laptop** for the books you start reading, so jumps and
   replays are instant and work offline.

## Decisions so far

| Question | Decision |
| --- | --- |
| Server GPU | None. Qwen3-TTS runs on the server's CPU, about 3 times slower than real time, which is why pre-processing is a button and not live streaming. |
| Catalogue protocol | OPDS (works with Kavita, Calibre-Web, Komga and others). |
| Progress to Kavita | Yes. |
| Voice | Each engine's default voice (Kokoro `af_heart`, Qwen3-TTS `ryan`). If it doesn't read the book's language, the first of that engine's voices that does. |
| Audio on the laptop | Kept for the books you start reading. |

## Today's baseline

- Every play or jump restarts `koko` from that sentence. Measured on this
  laptop (16 cores): 1.8 s to the first word, then about 3.5 times faster
  than real time. Nothing is kept between runs (`Narrator::play`,
  `RunLength = 120`, `HoldAhead = 24` in `src/narrator.h`).
- The laptop's RTX 4050 has about 0.8 GB free, so Qwen3-TTS falls back to the
  CPU here too.
- A book's identity is already a hash of its file (`Book::fingerprint`), used
  for notes and the OCR cache. Everything below keys on it.

## Phase 1: OPDS catalogues (client only, minor release)

- **Adding one:** Settings gets "Add a library" for a catalogue URL. For
  Kavita that's the OPDS URL from its user settings, which looks like
  `https://kavita.example/api/opds/<apiKey>` (Kavita's admin must have OPDS
  turned on: `ServerSettingKey.EnableOpds`). The URL holds the API key, so it
  is a secret: stored through the Secret Service over D-Bus (QtDBus is already
  linked), never written to settings files or logs.
- **Browsing:** the library shows the catalogue as a source beside local books,
  with its navigation feeds (libraries, collections, reading lists, on deck,
  recently added) as tabs and its OpenSearch as the search box. Parse OPDS 1.2
  Atom with `QXmlStreamReader`; follow `rel="next"` for paging; list only
  entries with an `application/epub+zip` or `application/pdf` acquisition link
  (Kavita also serves comic archives, which have no text to read).
- **Opening a book** downloads it once into
  `~/.local/share/omareader/remote/<catalogue>/<fingerprint>.<ext>` with
  `QSaveFile`. From then on it is an ordinary library entry that remembers its
  catalogue and entry id, and opens offline. This is the first time omareader
  stores a copy of a book; the original on the server is never touched.
- **Network rule:** the catalogue is fetched only when you open its tab or
  refresh, and a book only when you open it. AGENTS.md's network section gets
  a line for it.
- **Tests:** an in-process fake OPDS server (`QTcpServer`) serving fixture
  feeds from `tests/fixtures.cpp`; a window test that the source and its tabs
  draw; `omareader opds <url>` on the CLI to list a feed, checked against a
  real Kavita.

## Phase 2: progress to Kavita (patch or minor)

Kavita implements KOReader's sync protocol (`KoreaderController`), which needs
only the API key already in the OPDS URL:

- `PUT /api/Koreader/{apiKey}/syncs/progress` with `document` (KOReader's
  partial MD5 of the file, which hashes a few 1 KiB samples spread through
  it; see `KoreaderHelper.HashContents`), `progress`, and `percentage`.
- `GET /api/Koreader/{apiKey}/syncs/progress/{hash}` to read Kavita's position.

For EPUBs, `progress` is `/body/DocFragment[n]/body/<xpath>`, where `n` is the
spine file. omareader's chapters don't record their spine file or element
paths today, so the first version sends `DocFragment[n]` for the chapter and
the percentage. Paragraph-level positions (keeping each paragraph's element
path when parsing) can follow. For PDFs it is the 1-based page; unverified
whether Kavita computes the KOReader hash for PDFs (its comment says "Only
applies to epub files").

- **When:** on pause, on closing the book, and at most once a minute while
  reading. On opening a Kavita book, if Kavita's position is further on and
  newer, offer to jump there (never jump on its own).
- **Tests:** the hash against KOReader's known values; the fake server checks
  the requests.

## Phase 3: the audio cache on the laptop (minor)

Useful on its own, with no server: anything heard once replays instantly.

- **Content-addressed:** each sentence's audio is keyed by a hash of exactly
  what the engine was given (the utterance after pronunciation respellings)
  plus the engine, voice and tuning. Audio is stored at speed 1.0 and full
  volume; the speed and volume you choose are applied at playback with the
  existing time-stretch and gain (`Synthesizer::deliver`). So a parsing change
  that leaves a sentence's text alone keeps its audio, and one that changes it
  misses instead of playing the wrong words.
- **On disk:** per book and voice, one Opus file per chapter (encoded with
  ffmpeg, already a dependency; about 11 MB per hour of speech at 24 kbit/s)
  plus an index of each sentence's sample range and word timings. Written with
  `QSaveFile`. Raw PCM would be about 170 MB per hour, too much to keep.
- **Narration reads the cache first:** a hit plays at once; a miss goes to the
  engine as today, and what it makes is added to the cache.
- **Kept** for books you've started (opened and played). Settings shows the
  space used per book, with a button to clear it.
- **Risk to test first:** sample-exact sentence boundaries after an Opus round
  trip (encoder pre-skip). If they drift, store per-sentence offsets measured
  after decoding.

## Phase 4: the pre-processing server (minor)

### The server

- `omareader serve`: the same binary, headless, using the same `BookLoader`
  and `Synthesizer`, so the server and the app split a book into exactly the
  same sentences.
- `omareader serve --install` sets it up as a systemd user service
  (`Restart=always`), like `t3 up`.
- HTTP with `qt6-httpserver` (new dependency, in Arch's extra repo; added to
  `.github/ci-image/packages` and the PKGBUILD). No WebSocket needed: progress
  is a long-poll, as T3 does for word timings.
- Listens only on the same machine by default. `--lan` accepts private
  addresses only, and warns that pairing over plain HTTP can be overheard;
  Tailscale is the recommended way in, giving HTTPS for free.
- Needs both engines installed on the server: `omareader setup` and
  `omareader setup --engine qwen`. The Qwen setup installs CUDA builds of
  PyTorch (about 14 GB); a CPU-only server should get a CPU build instead,
  which `setup-qwen.sh` doesn't offer yet.

### Pairing (from T3 Code)

- `omareader pair` on the server prints a 12-character code, valid for
  5 minutes and usable once, plus a QR code.
- The app trades it for a long-lived token, stored in the Secret Service; the
  server keeps only a hash of it. `omareader pair --list` and
  `--revoke <device>` manage them.
- Before sending its token, the app checks the server's public descriptor
  (`/.well-known/omareader`: server id, protocol version, engines and voices),
  so it never hands a token to the wrong server.

### Jobs

- **Pre-process** (a button on the book's card and in the reader, plus a key)
  uploads the book and its pronunciation list, then queues a job. The app
  uploads the file it already has, so the server never needs the Kavita key.
- A job's request carries an id the app makes, so a retry after a dropped
  connection never queues it twice.
- **Order:** Kokoro for the whole book first (hours, so it's usable soon),
  then Qwen3-TTS starting from where you are reading. Each sentence is saved
  as it's done, so a restart picks up where it stopped.
- **Progress:** `GET /jobs/{id}?after=N` answers when something changes or
  after 10 s, with numbered events (T3's pattern), so the app can reconnect
  and catch up. The card shows a bar per engine ("Kokoro 100%, Qwen 34%").
- **Results** are chapters in the Phase 3 format. For books you've started,
  the app downloads the engine you're listening with as chapters finish; the
  other engine stays on the server until you switch to it. When you settle on
  one engine, a server setting stops the second pass.

### Fallback

The narrator asks, in order: the cache on the laptop, then local synthesis as
today. A server that isn't reachable just means the second.

## Phase 5: listen now from the server

For a part not processed yet, stream from the server the way T3's read-aloud
does (`packages/contracts/src/readAloud.ts`): one request returns a
single-purpose token, the audio is one progressive stream with a seek
parameter, word timings come by long-poll, and `from=` starts mid-text while
still giving the voice the text before it. Worth it only if the server's CPU
is much faster than the laptop's.

## What changes in the project's rules

- AGENTS.md's network section: catalogues, Kavita progress, and the server
  are contacted only after you add or pair them, and only for the book you
  open, pre-process or read.
- The README gets sections for external libraries and the server.

## Open points

- Where the Kavita server lives (for writing the README and testing against a
  real one).
- Whether Qwen3-TTS on the server's CPU is fast enough to bother finishing
  long books, once measured there.
