# omareader for agents

omareader is an offline ebook reader for Omarchy (C++17, Qt 6 Quick, qmake)
that reads books aloud with Kokoros and highlights each word as it's spoken.
`README.md` covers what it does and how the pieces fit together.

## How every change ships

Every new feature, bugfix, or other change goes through all of these steps,
in order, before it counts as done:

1. **Test it locally.**
   - Add or update tests in `tests/omareader_tests.cpp` for the behavior you
     changed: a failing test first for a bugfix, and new cases for a feature.
   - Run `bin/build` and `bin/test`; both must pass with no failures.
   - Local runs are the quick check. The full CI (shell lint, the Arch
     container build and tests, the package, the release) runs on GitHub,
     and only a green GitHub run counts. Don't stand in for it by running
     the workflow locally (act, podman, docker).
   - When the change touches the window, test what is drawn, not just the
     logic. `AppWindow` in `tests/omareader_tests.cpp` loads the real
     `qrc:/Main.qml` offscreen with everything `main()` gives it; add a test
     that grabs it and checks the pixels (see
     `libraryRemoveButtonDrawsItsCrossCentred`, which measures where the
     cross is drawn inside its circle). Then look at it yourself:
     `OMAREADER_SCREENSHOTS=<folder> bin/test <test>` saves each shot.
     Crop and enlarge small controls (icons, badges, buttons) before
     judging them; at full size an off-centre glyph looks fine. When it touches
     narration, run it against the real `koko` with the audio sink muted
     (`wpctl set-mute @DEFAULT_AUDIO_SINK@ 1`, unmuted afterwards).
   - For changes to how books are parsed, check `omareader info` and
     `omareader text` against real books, such as the ones in
     `~/Documents/books`.
2. **Commit it** with a short imperative message ("Skip code listings in
   PDFs").
3. **Release it to main.** Every push to main is a release, so ship with
   `bin/release patch` for a fix or small change, or `bin/release minor`
   for a new feature (see Releases). Then wait for the full CI run on
   GitHub (`.github/workflows/ci.yml`) to finish green: every job,
   including the release, not just the first. If it fails, fix
   it, release again, and wait again.
4. **Install it locally** so the user can test it: run `bin/install`. It
   needs no sudo: it builds and copies the binary to `~/.local/bin` and the
   icon and launcher entry under `~/.local/share`. If it reports missing
   dependencies, give the user the `sudo pacman -S` command it prints rather
   than running it. Check that `omareader version` resolves to
   `~/.local/bin/omareader`.

Then tell the user what changed, how it was tested, and what to try.

## Releases

The version lives in `VERSION` (and `pkgbuild/PKGBUILD`), and each push to
main publishes it. Rebase onto `origin/main` first; `bin/release
patch|minor` then bumps both files from main's version, commits "Release
v<x.y.z>", and pushes `HEAD` to main, from main or any branch. CI then builds and tests,
tags `v<x.y.z>`, and publishes the GitHub release with the Arch package. A
push to main without a bump fails the release job.

You choose the bump: patch for fixes, polish, docs, and other small
changes; minor for anything a user would call a new feature. Leave major
alone unless the user asks. Commits pushed together share one release, so
release once per push, not once per commit.

## Conventions

- Follow the Omarchy app conventions: C++ owns logic, QML owns layout and
  keys, every visible string goes through `qsTr()`/`tr()` with a pt-BR entry
  in `src/i18n/pt-BR.json`, and the theme accent and `theme.radius` style
  everything.
- The app touches the network only when the user asks. Kokoros downloads a
  missing model on its own, so synthesis only starts once both model files
  exist (`KokoroSetup`). `omareader setup` downloads the engine, and
  `omareader setup --dictionary` a dictionary; looking a word up reads
  installed dictionaries and never fetches anything. Adding a
  web page (`WebImport`) fetches that one page when the user presses Fetch,
  loads nothing it links to, runs none of its scripts and keeps no cookies;
  its text is then kept and never fetched again. An OPDS catalogue
  (`Catalogs`) is fetched only while the user browses it or opens one of its
  books, never beyond its own site, and its address, which carries a key,
  lives in the keyring (`TokenStore`), never in a file or a log. A book
  from a Kavita catalogue sends its place to Kavita and asks for Kavita's
  (`ProgressSync`) while it is open, and nothing else. A pre-processing
  server (`RemoteServer`) is reached only once the user pairs it, and then
  only for the books they send it and its audio for books they open; its
  token lives in the keyring. `omareader serve` answers only paired
  computers, and only on private addresses. The title
  agent for pasted text (`TitleAgent`) runs a coding agent that may use the
  network, so it stays off until the user turns it on in the dialog.
- What `omareader screen` reads may be anything on the screen, so it stays
  in memory and in the `ScreenSession` directory: never in the library, the
  audio cache, the settings, the clipboard, general temporary files, a log
  or an error message, and never on the network. A program it starts gets
  `ScreenProcess::tied()`, so it can't outlive the reading. What it sends
  to the app it reads is the mouse wheel and nothing else (`ScreenWheel` has
  no button and no key), only for a whole page the user asked for, only over
  the window it started on, and never after Esc.
- Never modify the user's books; save app data atomically (`QSaveFile`).
- A source file whose header has `Q_OBJECT` ends with
  `#include "moc_<name>.cpp"`, so moc's output is compiled with it instead
  of as one more file reading the same Qt headers.
- A package the build or the tests need goes in `.github/ci-image/packages`
  (and in the PKGBUILD's `depends` when the app needs it to run). CI
  installs it on the spot until the image is rebuilt, which the push to
  main starts.
- Comments explain why, in full sentences. No em dashes in prose.

## Traps found so far

- moc fails silently on XML raw-string literals in a file with `Q_OBJECT`;
  keep fixtures in `tests/fixtures.cpp`.
- Don't name QML files after Qt Quick types: `Palette.qml` broke every
  colour, hence `Colors.qml`.
- The offscreen renderer drops Material's elevated button backgrounds; draw
  prominent buttons yourself (`AccentButton.qml`).
- Material's `Button` lays its `contentItem` out with paddings of its own,
  even with `padding: 0`, so a drawn icon there ends up off centre. Draw
  icons on the `background` instead, as the library's remove button does.
- Tests point `HOME` and `XDG_*` at temp directories so they never see the
  real library or the installed model; keep it that way.
- A window opens on the output its layer shell attached property names, not
  the one `QWindow::setScreen` does; `ScreenWindow.qml` sets
  `LayerShell.Window.screen`. Check anything about `omareader screen` with
  two outputs, a fractional scale and a rotated one: a nested or headless
  Hyprland does, and keeps your own desktop out of it.
- A compositor that draws the pointer itself puts it in the pictures `grim`
  and `hyprpicker` take, over the text. `ScreenDesk::hidePointer` covers it
  first.
- What part of a window takes the mouse changes when the compositor gets to
  its next frame, some time after Qt says the frame was drawn. `Desk::turn`
  doesn't wait a fixed time for that: it puts the pointer on the spot and
  goes on when the window hears it leave, or enter again.
- Pictures that look alike at a distance (blank stretches, flat colours, a
  table's rows) join at any distance. `ScreenStitcher` only counts rows that
  differ from the one above, and gives up rather than guess; try changes to
  it on `scrollFixtures()`.
- Windows opened for tests with Chromium's `--app` have no tabs and no address
  bar, and pages without side menus move all together; both hid real faults of
  whole pages. Test them in ordinary windows with a few tabs, on a page that
  doesn't scroll, and on a site with a banner and menus on both sides.
- `ScreenContent` must not lose any of the text. After changing it, compare
  what it keeps with everything recognised on real pages, and look at what is
  gone: only menus, captions and the like should be.
- Qt takes half a second to find the audio outputs the first time it is
  asked; `AudioPlayer::warmUp` does it while there is something to wait for.
- A raw string ends at the first `)"`, so a regex written as
  `R"((?:a|b))"` loses its last parenthesis and fails to compile at run
  time, matching nothing, with no warning. Check a new pattern with
  `isValid()` or a test that it matches.
