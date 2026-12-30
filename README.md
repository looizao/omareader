# omareader

![omareader reading Alice's Adventures in Wonderland aloud, with the spoken word highlighted](docs/screenshot.png)

An ebook reader for [Omarchy](https://omarchy.org) that reads your books aloud
with [Kokoro](https://huggingface.co/hexgrad/Kokoro-82M) and highlights each
word as it's spoken, so you can follow along. Inspired by
[Readest](https://readest.com), built the way Omarchy's own apps are: one
window, C++ and Qt Quick, driven from the keyboard, following your theme and
language.

Everything runs on your machine. omareader has no accounts and talks to the
network only when you ask it to (setup, adding a web page, browsing a
library you added, and a pre-processing server you paired): books are
parsed locally and the voice is
[Kokoros](https://github.com/lucasjinreal/Kokoros), a Rust build of Kokoro that
runs on the CPU. If you have an NVIDIA GPU, you can add
[Qwen3-TTS](https://github.com/QwenLM/Qwen3-TTS) as a second voice engine,
for a more natural, expressive reading.

## Install

```sh
git clone https://github.com/looizao/omareader.git
cd omareader
bin/install          # builds it and installs it for you, no sudo
omareader setup      # once: builds Kokoros and downloads the model
```

`bin/install` puts the binary in `~/.local/bin` and the icon and launcher
entry in `~/.local/share`; `bin/install --uninstall` removes them. It needs
the packages in the PKGBUILD's `depends` and prints the `pacman` command for
any that are missing. To install system-wide instead, build the package with
`cd pkgbuild && makepkg -si`, or use the one from a GitHub release.

`omareader setup` is the only step that uses the network. It builds the `koko`
command into `~/.local/bin` from a pinned Kokoros commit and downloads the
Kokoro v1.0 model with word timestamps (about 330 MB) into
`~/.local/share/omareader/models`, checking both downloads against pinned
SHA-256 sums. Run `omareader setup --dry-run` to see what it would do, and
`omareader doctor` to check the result. Building Kokoros needs
`omarchy-pkg-add rust pkgconf opus`.

### Qwen3-TTS (optional)

```sh
omareader setup --engine qwen              # the 0.6B model, fits a 6 GB GPU
omareader setup --engine qwen --model 1.7b # richer, needs about 7 GB free
omareader doctor --engine qwen             # is it ready, and will it fit?
```

This builds a private Python 3.12 environment with PyTorch in
`~/.local/share/omareader/qwen` (about 14 GB, mostly CUDA libraries) and
downloads the CustomVoice model and the forced aligner, which times each
spoken word, into `~/.local/share/omareader/models/qwen`. Every package and
model file is pinned to a version and checked against its SHA-256 sum, and
rerunning the setup keeps what is already there and verified. It needs
`omarchy-pkg-add uv curl`. Afterwards Qwen3-TTS runs fully offline.

It wants an NVIDIA GPU with about 4 GB free for the 0.6B model;
`omareader doctor` says how much is free and what that means. Without enough,
it runs on the CPU, about three times slower than real time: fine for an
export left running, too slow to listen along. Kokoro stays the default and
keeps working whatever happens to Qwen3-TTS, and omareader never switches
engines on its own.

omareader then shows up in the app launcher (Super + Space). You can also run
`omareader book.epub`.

## Books

| Format | How it opens |
| --- | --- |
| EPUB | Parsed directly, with the table of contents and cover |
| PDF | Text through poppler's `pdftotext`, reflowed into paragraphs; scanned pages recognised with Tesseract, if installed |
| FB2, DOCX, ODT | Parsed directly |
| Markdown, HTML, plain text | Parsed directly; Project Gutenberg headers are dropped |
| MOBI, AZW3 and other Kindle formats | Converted once through Calibre's `ebook-convert`, if installed |

Every format becomes the same reflowable text in your chosen size, spacing,
column width and typeface. Books are never modified or copied; the library
only remembers where they are and where you stopped.

What sounds bad spoken stays on the page but isn't read aloud: footnote and
citation markers ("failure.1", "[12]", "[Bro96]", "(Smith et al., 2020)"),
web addresses, editorial asides such as "[sic]" and "[citation needed]",
and cross-references such as "(see Figure 2-3)" or "(p. 12)". The highlight
passes over them. In PDFs, page numbers and running heads and feet are left
out of the text, and footnotes are gathered from the foot of each page into
smaller, quieter notes the voice skips, so a paragraph that runs over the
page break reads as one. `omareader text --spoken` prints a book as the voice
reads it.

### Scanned PDFs

A scanned book is pictures of its pages with no text in them. omareader
recognises the text on your computer with
[Tesseract](https://github.com/tesseract-ocr/tesseract), so nothing is sent
anywhere. Install it with the language data for your books:

```sh
omarchy-pkg-add tesseract tesseract-data-eng   # tesseract-data-por, -spa, ...
```

It reads in the window's language and English, those of them installed. The
first time you open a scanned book, a card shows how many pages are done;
it takes about a minute for a 300-page book on an 8-core laptop. The text is
then kept in `~/.local/share/omareader/omareader/ocr`, under a hash of the
book, so it opens at once from then on, wherever you move the file. Stop
(or Esc) keeps the pages already done, and opening the book again picks up
after them. The PDF is only read, never changed. `omareader info` and
`omareader text` recognise a scanned book the same way, printing the
progress.

## Organising the library

As the library grows, collections and sorting keep the book you want close
at hand. Press C on a book (or right-click its card) to tick the collections
it belongs in, or type a name to start a new one with it; a book can sit in
any number of them. The tabs above the books show every book or one
collection at a time: click one, or move between them with `[` and `]`.
Right-click a collection's tab to rename or delete it. Deleting a collection
keeps its books in the library.

Press / (or Ctrl+F) to filter the books shown by title, author or site; case
and accents don't matter, so "jose" finds "José", and Esc clears it. Press S,
or use Sort by, to order the books by when you last opened them (the
default), title, author or how far you've read. The order and the
collections are kept with the rest of the library in
`~/.local/share/omareader/omareader/library.json`; your book files are never
touched.

## Pasted text

For an article, a note or a message with no book file, press N in the library
(or Ctrl+V to paste the clipboard straight in), or click Add text. The text is
saved in `~/.local/share/omareader/omareader/texts`, readable only by you, and reads
aloud like any book, with its place remembered. Removing it (Delete, or the
× on its card, after a confirmation) moves it to the trash, so it can still
be restored.

Pasted text is read as Markdown, as text from chat apps and notes often is:
`**bold**`, `*italic*`, `` `code` ``, `~~struck~~`, headings, lists and links
show formatted, and the voice reads the words, never the marks. Headings stay
headings, but the text stays one chapter. Code blocks are skipped, as in
Markdown books. Lines with no blank line between them stay
separate paragraphs.

The title starts as the text's first few words (or its heading, when it opens
with one), and you can type your own.
If a coding agent with a read-only headless mode is installed (Claude Code,
Codex, Gemini or Cursor, with Omarchy's default agent first), the dialog
offers to have it suggest a title. That is off until you tick it, because the
agent sends the start of the text to its provider; omareader itself still
makes no network connection. The agent runs one turn in an empty folder with
no tools, and if it isn't signed in, fails or takes longer than 45 seconds,
the first words stay as the title.

## Web pages

To read an article from the web, press U in the library (or Ctrl+V with its
link copied), or click Add web page, and give its address. omareader fetches
that one page, finds the article in it the way Firefox's Reader View does,
and shows you its text and title to check before anything is saved. The
site's menus, adverts, sidebars, comments and related links are left out;
headings, paragraphs, lists and bold or italic words stay.

The page is fetched only when you press Fetch, and only the page itself:
nothing it links to (images, styles, scripts) is loaded, none of its scripts
run, and no cookies are kept from one fetch to the next. Redirects are
followed only to other web pages, never from https down to http. Once added,
it is kept like pasted text, with the address it came from, and reads
offline from then on; it is never fetched again. Pages that need a login, or
that build their text with scripts, have nothing to add, and the dialog says
so. Esc stops a fetch that is taking too long.

## OPDS libraries (Kavita)

If your books live on a server, such as [Kavita](https://www.kavitareader.com),
Calibre-Web or Komga, omareader can read them from its OPDS catalogue. Press
L in the library (or click Libraries), then Add library, and paste the
catalogue's address. For Kavita, the admin turns OPDS on under Server
settings, and each reader copies their own OPDS address from their account
settings; it ends in that reader's key.

The address is kept in your keyring (gnome-keyring on Omarchy), never in a
plain file, and is shown with its key cut short. A catalogue that asks for a
user name and password takes them in the address
(`https://user:password@host/opds`).

Each library is a tab. A Kavita library opens on all its books at once,
every library's in turn, with a menu to show only one of its lists instead
(On Deck, Want to Read, a collection…). A series of a single book shows as
that book and opens it. Any other catalogue opens on its first page, whose
folders open like folders. Backspace goes back and / searches, when the
server offers search. Only EPUB and PDF books are listed, since comic
archives have no text to read aloud. Opening a book downloads it once into
`~/.local/share/omareader/omareader/remote`, and it joins your library like
any other book, opening offline from then on. Forgetting it in the library
moves that copy to the trash; the book on the server is never touched.

omareader talks to a catalogue only while you browse it or open one of its
books, only on the catalogue's own site (it never follows a link, a redirect
or a cover to another site), and keeps no cookies.

### Where you got to, in step with Kavita

A book from a Kavita library keeps its place in step with Kavita, through
the KOReader sync that Kavita serves with the same key. omareader tells
Kavita where you are at most once a minute while you read, and at once when
the voice pauses or the book closes. When you open the book and Kavita has
you further on, say from reading on another device, a note offers to go
there; omareader never moves your place on its own. Places are only as fine
as KOReader's: an EPUB's inner file (often a chapter) or a PDF's page. Kavita
knows a book by a sum of its file, which it works out when it scans the
library; if a book was added before Kavita did this, a forced scan of its
series in Kavita fixes it.

## A pre-processing server

A computer of yours, such as a desktop or a home server, can read your books
aloud ahead of time, with both engines, so reading on a laptop starts at
once and never waits for the voice. It runs the same omareader, without a
window:

```sh
omareader setup && omareader setup --engine qwen   # the engines, on the server
omareader serve --lan --install                    # runs now and at every login
omareader pair                                     # prints a code, valid 5 minutes
```

On the laptop, open Libraries (L), then Server, and give the server's
address and the code. Then press P on a book in the library, or the server
button in the reader, to send it. The server reads the whole book with
Kokoro first, being quicker, then with Qwen3-TTS from where you are, each in
its default voice, or the first that reads the book's language. It works
through the book even without an NVIDIA GPU, just slowly with Qwen3-TTS
(about three times the book's length on a CPU), which is why it happens
ahead of time. Its progress shows on the book's card. The Server dialog
says which engines it reads with, both until you choose.

The audio of the books you start reading comes back to the laptop as it is
made, into the same store the app keeps what it heard in, so they play at
once and offline. It is used whenever the laptop's voice settings for that
engine are its defaults; with others, the laptop's voice reads as before.

For a book, or a part of one, the server hasn't reached yet, the Server
dialog's "Read aloud through the server what isn't ready yet" asks it for
the sentences about to be heard as you listen, ahead of any book it is
pre-processing, and keeps what comes like anything else heard. Whatever the
server can't say (it is away, its voice isn't set up, it stops answering)
the laptop's own voice says, from the first sentence not yet heard, so the
reading never waits on the server. It is off by default: worth turning on
when the server is much faster than the laptop.

The server listens on its own computer only unless started with `--lan`,
and then answers only private addresses: your home network and a tailnet
(Tailscale gives it HTTPS too). Nothing reaches it without pairing: the code
works once, for five minutes, and a few wrong guesses use it up; the laptop
keeps the token it gets in the keyring, and the server keeps only a hash of
it. `omareader pair --list` shows the paired computers and
`omareader pair --revoke NAME` unpairs one. Books sent to it are kept, as
sent, in `~/.local/share/omareader/omareader/server` on the server, and are
checked against their fingerprint on arrival.

## Reading aloud

Press Space. Kokoros synthesises ahead of you in batches of sentences, and as
each sentence plays, its words light up in the theme's accent. Click any word
to start reading from there. The view follows the voice; scroll away and it
stays put until you press F.

Kokoro's voices cover American and British English, Spanish, French, Hindi,
Italian, Japanese, Brazilian Portuguese and Mandarin; pick one that matches
the book's language. Qwen3-TTS has nine voices that each read English,
Portuguese, Spanish, French, German, Italian, Russian, Chinese, Japanese and
Korean; pick the language separately.

When a book seems to be in a language the voice doesn't read, a notice above
the controls says so and offers a voice that does, with one click: another
Kokoro voice, Qwen3-TTS set to that language, or the other engine if it is
installed. It only offers voices already on your computer, and says which
engine would read the book if none is. The language comes from the book's
metadata, or, when it has none, from its script and its commonest words,
all worked out offline. Dismissing the
notice keeps it away for that book; `omareader info` shows the language it
found.

Press A for the voice settings. Engine, voice, language and speed sit at the
top, with a preview button and a reset to the recommended settings. Advanced
opens the rest, each with its range, current value and what it does: volume
and pauses for both engines, a second voice to blend for Kokoro, and for
Qwen3-TTS the model, the device, how varied the intonation is, and a take
number for another reading of the same text. Each engine remembers its own
settings. Changing one while reading rebuilds the audio ahead from the
sentence you are on.

The pauses set the silence after a sentence, a paragraph, a heading and a
chapter, so a long listen breathes like an audiobook. A sentence pause comes
on top of the voice's own breath, only where a sentence really ends (not
where a long one is broken for the voice), and a break the voice skips over,
such as a PDF footnote at the end of a chapter, still gets its pause.
Exports leave exactly the same silences as reading aloud, so each chapter
of an exported audiobook ends with the chapter pause.

### Audio kept for what you've heard

Every sentence the voice reads is kept on disk, compressed as Opus (about
14 MB an hour of speech), under `~/.local/share/omareader/omareader/audio`.
Going back to anything already heard, or reading a book again, plays at
once instead of waiting for the voice. The audio is found by exactly what
the voice was given, so a sentence whose text or pronunciation changed is
made again, and a different voice or tuning keeps its own. Speed and volume
are applied as it plays, so changing them keeps what was kept; exports use
it too. The voice settings (A) say how much is kept for the open book, with
a button to clear it, and a book's audio goes when the book leaves the
library.

### Dialogue in a second voice

Stories are easier to follow by ear when the characters don't sound like
the narrator. Under the voice, pick a Dialogue voice (it starts as Same as
narration, which reads everything in one voice) and what the characters say
is read in that voice, in narration and exports alike, with the highlight
following each word as before. omareader finds the speech offline, from the
punctuation alone:

- quotation marks of every kind: “curly”, "straight", « guillemets »,
  „German“ and »Danish« quotes, and ‘single’ quotes in books that use them
  for speech (then “double” ones inside are left to the speaker);
- the dialogue dash of Portuguese, Spanish, French and Russian books, where
  a paragraph that opens with a dash is speech and each dash after it
  switches between speaker and narrator ("— Olá — disse ele. — Tudo bem?");
- a speech that runs over several paragraphs, each reopening the quote and
  only the last closing it.

An apostrophe, an inch mark or a dash inside a word ("well—known") isn't
taken for speech. It tells speech from narration, not one character from
another, and it also voices quoted words in non-fiction ("so-called
“features”"), so it suits novels and stories best. With Kokoro the second
voice reads in the narration's language, whatever language it was made
for; the preview asks its closing question in it. The two voices take
turns on the same engine, so reading needs no more CPU or GPU; Kokoro loads
its model a second time for them, Qwen3-TTS shares its one.
`omareader text book.epub --spoken --dialogue` marks what the second voice
would read, and `--dialogue-voice` sets it for an export.

### Pronunciation

When the voice gets a name, a place or a term wrong, teach it: press P on
the word being read (or the one under the mouse), use Fix how it's said in a
word's dictionary card, or select a phrase and choose Pronunciation. Type
how it sounds, spelled out ("Her-my-oh-nee" for Hermione, "sequel" for SQL),
press Hear it to try it with the current voice, and save. From then on the
voice says it that way wherever the word is written, in every book, reading
aloud and in exports, while the page keeps the book's spelling and the
highlight still lights the word. Words match whole and in any case, and a
possessive keeps its ending ("Hermione's"); a word saved in capitals, such
as "US", matches only in capitals, so the ordinary "us" stays as it is.

The voice panel (A) lists every pronunciation; click one to change or remove
it. They are kept in `~/.local/share/omareader/omareader/pronunciations.json`,
and `omareader pronounce` lists and edits them from a terminal. A change made
while the voice reads is heard from the next sentences it prepares.

### Sleep timer

To fall asleep listening, press C (or the moon in the bar below the text)
and choose how long to keep reading, from 10 minutes to an hour and a half,
or to stop at the end of the chapter. The moon lights up and the time left
counts down beside it. Only listening counts: while the voice is paused, the
timer waits too. When the time is up the voice finishes its sentence and
pauses, so Space goes on from there; at the end of a chapter it pauses before
the next one begins. The timer then turns itself off, and opening another
book turns it off too.

## Focus mode

If your attention drifts while you read, press Z (or the ◎ button) for focus
mode, which quiets everything that competes with the words being read. While
the voice reads, it can:

- **Spotlight** the paragraph or the sentence being read, dimming the rest.
- **Fade what was read**, so your eye is drawn forward rather than back.
- **Hold the spoken line steady** about a third of the way down, scrolling
  the text smoothly under it line by line instead of jumping.
- **Hide the controls** while the voice plays; move the mouse or press any
  key to bring them back for a moment.

Choose which of these focus mode turns on under Focus in the settings (A).
The Page settings also choose what the highlight marks (the word, the
sentence or both) and how strongly, with or without focus mode.

## RSVP

RSVP (rapid serial visual presentation) shows the book one word at a time,
always in the same place, so your eyes never move along a line. Press R (or
the RSVP button in the title bar) and the page gives way to a single word.
One of its letters, about a third of the way in, is tinted in the accent and
pinned to the spot between two small ticks, whatever the length of the word.
Press R or Esc to go back to the page, at the last word shown.

The words are the ones the voice reads, each with its punctuation, so
citation markers, links and PDF footnotes are skipped here too. Space starts
and pauses, and the Read aloud switch in the bar below chooses what sets the
pace:

- **Off**, words flash silently at a rate you set, from 100 to 1000 words a
  minute (`[` and `]` change it in steps of 25). Long words and punctuation
  get a little longer, the end of a sentence or a paragraph longer still, and
  the rate counts those pauses, so 300 words a minute really reads 300. The
  first few words after you press play run slower, so you don't miss them.
- **On**, each word appears as the voice says it, with the narration's own
  speed and voice. Switching it on or off while reading carries on from the
  same place.

While paused, the sentence shows faintly beneath the word; click any of its
words to move there. ↑ and ↓ (or the mouse wheel) step one word at a time,
`,` and `.` a sentence, ← and → a chapter, and `+` and `−` change the size
of the word. D looks the word up, P fixes how it's said and M bookmarks it,
as on the page. Under RSVP in the settings (A) you can show up to two or
three words at a time; a group never runs past punctuation, the end of a
sentence or the start of a character's speech. Silent RSVP counts as reading
time in the statistics, and the sleep timer counts only the voice.


Right-click a word to look it up, or press D for the word the voice is
reading (or, with the voice stopped, the one under the mouse). A card opens
beside the word with what each of your dictionaries says about it, and the
voice pauses until you close it (Esc, D, or a click elsewhere). A
bilingual dictionary translates the word, which helps when you read a book
in a language you are learning. When a dictionary has no article for the
word as written, omareader tries its base form, so "running" finds "run",
"houses" "house" and "animais" "animal"; the card shows which form it found.

The dictionaries are offline, read straight from their files: nothing is
sent anywhere, and no dictionary server runs. Install one of
[FreeDict](https://freedict.org)'s 300-odd bilingual dictionaries with

```sh
omareader dictionaries --available        # every language pair, with sizes
omareader setup --dictionary eng-por      # English to Portuguese (en-pt works too)
```

which downloads it into `~/.local/share/omareader/dictionaries`, pinned to a
release and checked against its SHA-512. omareader also reads any
dictionary you already have in StarDict format (as sdcv, GoldenDict and
KOReader use, in `~/.stardict/dic` or `/usr/share/stardict/dic`) or dictd
format (as the `dict-*` packages install in `/usr/share/dictd`, such as
WordNet or GCIDE for English definitions).

## Searching a book

Press / (or Ctrl+F, or the magnifying glass in the title bar) to find a word
or a phrase anywhere in the open book. Case and accents don't matter, and
neither do curly quotes or the kind of dash, so `coracao` finds "Coração"
and `don't` finds "don’t". Each match is listed with its chapter and the
words around it. Return goes to the next match after where you are reading
and tints it in the text; Shift+Return, or the ▶ beside a match, reads aloud
from there. F3 and Shift+F3 (or Ctrl+G and Ctrl+Shift+G) step through the
rest without opening the drawer, and Esc takes the tint away. Space after
going to a match reads from it too.

## Bookmarks, highlights and notes

Press M (or the ribbon in the title bar) to bookmark the sentence being
read, or the top of the page when nothing is; a ribbon then marks it in the
margin, and M again removes it. Drag over the text to select a passage, even
across paragraphs, and choose Highlight, Add a note, Copy or Read aloud. A
highlight is tinted with the theme's accent, and one with a note is
underlined; click it to read or change the note, remove it, or read aloud
from there. A highlight that runs into another one takes it in, note and all.

Press N for the book's bookmarks, highlights and notes in reading order, in
the same drawer as the contents (T). Enter goes to one, Delete removes it.

They are kept for each book in
`~/.local/share/omareader/omareader/annotations`, readable only by you,
under a hash of the book's file rather than its path, so the same book
finds them wherever it is. Each one also keeps the words it marks, so if a
book's text comes out a little differently after an update to omareader,
they find their place again.

### Keeping them in step across computers

omareader has no accounts and doesn't go online for this. Instead, at the
foot of the notes (N), choose a folder that you already keep in step between
your computers with Syncthing, Nextcloud, a network share or the like.
omareader writes each book's notes there as `omareader/<hash>/<computer>.json`
and reads what your other computers wrote, picking up their changes as soon
as the files arrive, even with the book open. Each computer writes only its
own file, so the sync tool never has to choose between two versions; when
the same note was changed in two places, the later change wins, and a
removal reaches every computer. The notes stay on each computer too, so
reading works the same when the folder isn't there.

## Reading the screen

![omareader reading a web page in Chromium aloud over a frozen picture of it, with the spoken word lit](docs/screen.png)

`omareader screen` reads aloud the text in any app: a browser, a terminal, a
chat, a picture of a page. Choose a part of the screen and each word lights
up where it is as Kokoro says it. It isn't the ebook reader's window but a
mode of its own, best started from a shortcut. Add this to
`~/.config/hypr/bindings.lua`:

```lua
o.bind("SUPER + ALT + R", "Read the screen aloud", "omareader screen")
```

Drag over a region, click a window (or press Enter for the one under the
pointer), or press Ctrl+Enter for the whole monitor. Then Space pauses, ← and
→ move by sentence and Esc closes, at any point. It closes by itself at the
end, and the app underneath has the keyboard again.

What you see while it reads is a frozen picture of what you chose, so the
words stay under the highlight even if the app scrolls or changes. The
picture also takes the clicks and scrolling meant for what it covers; the
rest of the screen keeps working with the mouse. It reads what is visible, on
one monitor at a time, unless you ask for the whole page (below). Of a window
you click, it reads the title and text that show and not the tabs, menus and
panels around them; of a region you drag, everything in it. Text in columns is
read a column at a time, but choosing one column is surer, and a monitor with
several windows on it brings their menus, tabs and notifications along. If the
monitor changes scale or turns while it reads, it
stops rather than light the wrong words.

It uses the Kokoro voice, speed and pronunciations you set for books, even
when Qwen3-TTS reads those. The text is recognised with Tesseract, in your
language and English, so install the language data for others
(`tesseract-data-por` for Portuguese). It needs:

```sh
omarchy-pkg-add tesseract tesseract-data-eng grim slurp hyprpicker layer-shell-qt
```

Nothing it reads is kept or sent anywhere. The picture and the text stay in
memory; the sentences and audio Kokoros works with go in a directory only you
can read under `$XDG_RUNTIME_DIR`, which is memory too, and are deleted when
the reading ends, even by a crash. There is no history, cache or log of it,
and the clipboard isn't touched. Without such a directory it won't run.

### The whole page

Press W (or the button) while it reads to have the whole web page, Google Docs
tab or PDF that scrolls there, not only what shows. `omareader screen --whole`
starts that way, and can have a shortcut of its own:

```lua
o.bind("SUPER + ALT + SHIFT + R", "Read the whole page aloud", "omareader screen --whole")
```

It goes to the top of the page and scrolls down to its end, taking pictures as
it goes, puts the page back where it was, and then reads from the top: a second
or two for each screen of it. Meanwhile the bar counts the screens; Enter
reads what there is so far, and Esc stops at once and leaves the page where it
got to. The frozen page follows the voice. Look around in it with the wheel or
↑, ↓, Page Up and Page Down; it follows again once the reading is in sight.

- Choose the page, or just click its window. The page is taken at the width
  you choose and the full height of its window.
- Only the title and the text of the page are read. The browser's tabs and
  address, an editor's menus and rulers, the site's menus, panels beside the
  text, captions the text runs around, share buttons, an article's list of
  references and the foot of the page are left out. It works this out from how
  the page is laid out, so an unusual one can bring something extra; a page it
  can't make sense of is read whole. A title that isn't written on the page,
  such as the name of a Google Doc, comes from the window's title and is said
  with nothing lit.
- To have everything in a place read, drag over just that place with
  `omareader screen`, without the whole page.
- In a document with sheets, a header or footer they repeat is read once and
  page numbers not at all.
- It turns the mouse wheel over the middle of what you chose, and never clicks
  or types. The app can tell that it was scrolled: a chat may mark messages as
  read, and a page may load more as it goes.
- It joins two pictures only when it is sure how they fit. Where it can't be,
  such as past a stretch of blank page taller than the window, it ends there
  and says so in the bar. It also stops when another window comes in between,
  after 50 screens or a minute.
- Zoom in first where the letters are tiny, as in a PDF shown a whole sheet at
  a time: below about 10 pixels tall they can't be recognised well.
- In a narrow window Google Docs cuts the lines off at its right edge while its
  outline is open. Close the outline, or make the window wider, first.
- Terminals aren't scrolled, as the wheel can mean keys to the program in one.
  It needs Hyprland.

For ordinary articles in the browser, the bookmark of `omareader serve --web`
is quicker and surer still, as it reads the page itself and not a picture.

## Exporting audio

Press E (or the ⤓ button) to turn the whole book into audio for your phone, a
podcast app or an audiobook player. Choose one file with chapter markers or a
folder with one file per chapter, as MP3 (plays everywhere) or M4B (an AAC
audiobook). The files use the voice and speed you read with, carry the title,
author, track numbers and cover, and land in `~/Music/Audiobooks` unless you
pick another folder.

The voice reads the whole book first, which takes a while for a long book
(Kokoros runs several times faster than real time on a recent CPU, Qwen3-TTS
about twice as fast on a laptop GPU). An export keeps the voice settings it
started with, whatever you change afterwards. The export keeps
going after you close the dialog, at a lower priority so reading aloud stays
smooth. It is built in a hidden folder and renamed into place at the end, so
a cancelled export leaves nothing behind and an earlier export is never
replaced. Exports need `ffmpeg`.

## Reading statistics

Press I (or the bars button in the title bar, or Statistics in the library)
to see where your reading time goes. For the open book: the time spent with
it, read on screen and heard aloud, how long the rest of it takes at the
voice's current speed, and how many days you have read it on. For every book:
today, the last seven days as bars, the days in a row you have read, the time
in all, and, in the library, the books with the most time.

Heard time is the audio the voice actually played, so waiting for it to
catch up never counts. Read time counts while the voice is quiet, the window
is in front and you scroll, press keys or move the mouse; a book left open
and untouched stops counting five minutes after the last input. Two
omareader windows open at once add their time up rather than saving over
each other. The numbers live in
`~/.local/share/omareader/omareader/stats.json` and never leave your
computer. Removing a book from the library forgets its time, though the days
it was read on keep theirs.

## Keyboard

| Key | Action |
| --- | --- |
| Space | Read aloud, pause, resume |
| Click a word | Read aloud from there |
| Right-click a word | Look it up in your dictionaries |
| D | Look up the word being read, or the one under the mouse |
| P | Fix how the word being read, or the one under the mouse, is said |
| `,` / `.` | Previous / next sentence |
| `[` / `]` | Slower / faster |
| S | Stop reading aloud |
| C | Sleep timer: stop reading aloud after a while |
| F | Back to the voice after scrolling |
| Z | Focus mode |
| R | RSVP: one word at a time, in one place |
| ↑ / ↓ | In RSVP: previous / next word |
| ← / → (or H / L) | Previous / next chapter |
| ↑ ↓ (or K / J), PgUp, PgDn | Scroll |
| T | Contents |
| / or Ctrl+F | Search the book |
| F3 / Shift+F3 | Next / previous match |
| M | Bookmark this place, or remove its bookmark |
| Drag over text | Highlight it, add a note, copy it, read it aloud or fix how it's said |
| Click a highlight | Its note |
| N | Bookmarks, highlights and notes |
| A | Voice and appearance |
| E | Export as audio |
| I | Reading statistics: time spent and time left |
| + / − | Bigger / smaller text |
| O | Open a book |
| N, Ctrl+V | In the library: add pasted text |
| U, Ctrl+V with a link | In the library: add a web page |
| L | In the library: OPDS libraries such as Kavita, and back |
| P | In the library: pre-process the selected book on your server |
| B or Backspace | Back to the library |
| Enter, Delete | In the library: open, remove a book after a confirmation (the file stays; pasted text goes to the trash) |
| C, right-click a book | In the library: put the selected book in collections |
| `[` / `]` | In the library: previous / next collection |
| / or Ctrl+F | In the library: filter by title, author or site |
| S | In the library: change the order |
| Esc | Close panels and messages |
| ? | Show every shortcut |
| Q | Quit |

## Command line

Except for `screen`, the commands need no display, so scripts and coding agents can use them. Each
exits 0 or 1 with errors on stderr, and `--json` prints one JSON object.

```sh
omareader info book.epub --json          # metadata, language and chapters
omareader text book.epub --chapter 3     # the text as omareader shows it
omareader text book.pdf --spoken         # as the voice reads it, clutter left out
omareader rsvp book.epub --wpm 400       # RSVP's flashes, with how long each stays up
omareader pronounce SQL sequel           # say SQL as "sequel"; no arguments lists them
omareader notes book.epub --json         # its bookmarks, highlights and notes
omareader fetch https://example.com/post # a web page's article, without adding it
omareader lookup running                 # what the installed dictionaries say
omareader dictionaries --available       # dictionaries setup can install
omareader setup --dictionary eng-por     # install one (uses the network)
omareader export book.epub --split       # audio, one MP3 per chapter
omareader export book.epub --format m4b  # one M4B audiobook with chapters
omareader export book.epub --engine qwen --voice ryan --tune temperature=0.7
omareader export story.epub --dialogue-voice bm_george # characters in a second voice
omareader text story.epub --spoken --dialogue # «marks» what the second voice reads
omareader voices --engine qwen           # voices, languages and tuning ranges
omareader doctor --json                  # is read-aloud ready?
omareader screen                         # read a part of the screen aloud
omareader screen --region "100,200 640x480" --timings
omareader screen --whole                 # the whole page that scrolls there
omareader serve --web                    # read web pages aloud from a bookmark
omareader skill install                  # agent skill for ~/.claude/skills
```

## How it works

- `src/bookloader.cpp` reduces every format to chapters of plain paragraphs;
  `src/book.cpp` splits those into sentences and words.
- `src/kokoro.cpp` runs `koko file` with `--timestamps` on a batch of
  sentences, one per line, and picks up each sentence's WAV and word-timing TSV
  as Kokoros writes them. Kokoros would download a missing model by itself, so
  omareader only starts it once both model files are already on disk.
- `src/qwen-worker.py` keeps Qwen3-TTS loaded in one Python process for the
  whole app; `src/qwen.cpp` feeds it batches of sentences, whatever someone
  is listening to first and exports in the gaps, and cancels what nobody
  needs any more. The forced aligner gives each word its real start and end.
- `src/synthesizer.cpp` puts both engines behind one contract, a sentence's
  audio plus its word timings, which narration, the preview and exports all
  use. It applies the speed (Qwen3-TTS is time-stretched, its word times
  scaled to match) and the volume.
- `src/audiocache.cpp` keeps each heard sentence as an Opus record, with
  its words and their times, in one growing pack per book and voice, found
  by a hash of what the voice was given. `CachedSynthesizer` wraps the
  voice: kept sentences come from the pack, only as fast as the listener
  needs them, and the rest from the voice, kept as they arrive.
- `src/preprocessserver.cpp` is `omareader serve`: pairing, an HTTP API
  (`src/httpserver.cpp`) that keeps to private addresses, and a queue that
  reads each book with every engine into the same packs, whose new bytes the
  laptop fetches. `src/remoteserver.cpp` is the laptop's side: it sends
  books, follows each job by long-polling, and appends what arrives to a
  copy of the server's pack beside its own. `src/remotesynthesizer.cpp`
  reads aloud through the server sentence by sentence, long-polling for each
  one's audio, and hands whatever is left to the local voice when the server
  can't go on.
- `src/dialogue.cpp` finds where characters speak, from quotation marks and
  dialogue dashes, and cuts sentences where speech starts and stops; the
  synthesizer reads those pieces in two voices of the same engine and joins
  each sentence's pieces back into one, trimming the silence where they
  meet and moving their word times along.
- `src/voicesettings.cpp` lists each engine's voices, languages and tuning,
  with ranges and recommended values, and remembers them per engine.
- `src/book.cpp` splits paragraphs into sentences and words, leaving out of
  the words the clutter `Text::clutter` finds (citation markers, links,
  cross-references), so the voice never reads it and the highlight skips it.
- `src/pronunciation.cpp` puts the reader's respellings into the text each
  engine is given, and maps the words heard back onto the words on the page.
- `src/speech.cpp` matches the spoken words back onto the words on the page and
  decodes the audio; `src/narrator.cpp` plays the sentences as one stream and
  maps the playback position to the word being heard.
- `src/library.cpp` keeps pasted text as small JSON files the loader reads
  like plain text, and the collections, filter and order the library is
  shown in; `src/titleagent.cpp` asks a coding agent for a title.
- `src/webimport.cpp` fetches a web page the user asked for, and only that
  page; `src/article.cpp` parses it without running anything, scores its
  blocks as Mozilla's Readability does to find the article, and writes it
  out as the Markdown pasted text is kept in.
- `src/opds.cpp` reads OPDS catalogues (Atom feeds and OpenSearch
  descriptions), dropping any link to another site; `src/catalogs.cpp`
  browses them and downloads books, with each catalogue's address kept in
  the keyring through `src/tokenstore.cpp`. `src/progresssync.cpp` keeps a
  Kavita book's place in step with Kavita over KOReader's sync protocol,
  naming the book by KOReader's partial MD5 of its file.
- `src/rsvp.cpp` cuts the book's spoken words into RSVP's flashes, finds
  each one's recognition point and weighs how long it stays up, then shows
  them one by one on a clock of its own or following the voice's word.
- `src/dictionary.cpp` reads StarDict and dictd dictionaries itself,
  inflating only the chunk of a dictzip file an article sits in, and turns
  their HTML into plain lines, so a dictionary can never load an image or
  open a link. It tries a word's base forms when the word as written is
  missing.
- `src/highlight.cpp` colours that word inside the paragraph, and in focus
  mode fades the text around it, without changing its layout. The reader's
  own highlights, the selection being dragged and a search match are drawn
  the same way. `src/reader.cpp` searches the book through `Text::fold`,
  which lowers the case and drops accents while keeping where each folded
  letter came from, so a match lands on the right words in the book.
- `src/annotations.cpp` keeps the bookmarks, highlights and notes: it finds
  each one's words in the book again, and merges the files other computers
  leave in the sync folder, the latest change to each one winning.
- `src/stats.cpp` counts the time spent with each book and on each day,
  read or heard, in short slices while a book is open, and leaves out the
  time nobody was there.
- `src/screenapp.cpp` is `omareader screen`, which runs in a process of its
  own under a guard (`src/screensession.cpp`) that ends whatever it leaves
  behind, however it ends. `src/screencapture.cpp` picks with
  `omarchy-capture-region` and takes one picture with `grim` through a pipe;
  `src/screentext.cpp` readies it for Tesseract and turns the words it finds
  into a book in memory, remembering which piece of the picture each
  character came from. `src/screenreader.cpp` hands that to the same
  narrator, which here keeps nothing on disk, and lights the boxes of the
  word being heard. The view (`src/ScreenView.qml`) is a layer surface over
  the output. For a whole page, `src/screenscroll.cpp` decides what to turn
  and when, `src/screenwheel.cpp` turns the wheel with a virtual pointer that
  can do nothing else, `src/screencontent.cpp` picks the page's title and
  text out of what was recognised, `src/screenpage.cpp` joins the pictures and keeps the
  page compressed in memory, and `src/screenrecogniser.cpp` recognises it
  piece by piece while the rest is still being taken.
- `src/exporter.cpp` synthesises the book for exports and pipes the
  samples into `ffmpeg`, then joins the chapters into one file with chapter
  markers, or keeps them as a folder of tracks.

## Development

```sh
bin/build        # build/omareader
bin/test         # Qt Test suite, offscreen
bin/install      # ~/.local/bin and ~/.local/share, no sudo
```

CI builds and tests every push and pull request in an Arch Linux container,
builds the package, and lints the shell scripts, all at once, with a
compiler cache kept between runs. The container image already holds the
dependencies; it is built from `.github/ci-image` and rebuilt every week.
Every push to main is a release: `bin/release patch` (or `minor` for a new feature) bumps
`VERSION` and the PKGBUILD, commits, and pushes, and CI tags the version and
publishes a GitHub release with the source tarball, the Arch package, and a
PKGBUILD that builds from the tarball. A push to main without a bump fails.

## License

MIT. The theme, language and file-chooser code follows Omacut and Monologue by
David Heinemeier Hansson, also MIT.
