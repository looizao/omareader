#include "screenreader.h"

#include "ocr.h"
#include "screencontent.h"
#include "screenimage.h"
#include "screensession.h"
#include "theme.h"

#include <QLocale>
#include <QSettings>
#include <cmath>

ScreenReader::ScreenReader(const QString &directory, ScreenDesk *desk, Theme *theme, QObject *parent)
    : QObject(parent), m_directory(directory), m_desk(desk), m_theme(theme), m_recogniser(directory), m_scroll(this) {
    // Kokoro as the user has set it up, whichever engine reads their books.
    m_narrator.setTransient(VoiceSettings::load(Engine::Kokoro), directory);
    connect(&m_narrator, &Narrator::stateChanged, this, &ScreenReader::onNarrator);
    // An error before it ever starts, such as no audio output, changes no
    // state.
    connect(&m_narrator, &Narrator::errorChanged, this, &ScreenReader::onNarrator);
    connect(&m_narrator, &Narrator::positionChanged, this, &ScreenReader::updateHighlight);
    connect(&m_narrator, &Narrator::wordChanged, this, &ScreenReader::updateHighlight);
    // Heard to the end: the screen is given back.
    connect(&m_narrator, &Narrator::finishedBook, this, &ScreenReader::close);
    if (m_theme)
        connect(m_theme, &Theme::changed, this, [this] {
            m_tinted = -1;
            updateHighlight();
        });

    connect(&m_capture, &ScreenCapture::picked, this, &ScreenReader::place);
    connect(&m_capture, &ScreenCapture::cancelled, this, &ScreenReader::close);
    connect(&m_capture, &ScreenCapture::captured, this, &ScreenReader::onCaptured);
    connect(&m_capture, &ScreenCapture::failed, this, [this] {
        if (const auto grabbed = std::exchange(m_grabbed, nullptr))
            grabbed({});
        else
            fail(tr("The screen could not be captured."), true);
    });

    connect(&m_recogniser, &ScreenRecogniser::finished, this, &ScreenReader::onRecognised);
    connect(&m_recogniser, &ScreenRecogniser::failed, this, [this](bool tooLong) {
        fail(tooLong ? tr("Recognising the text took too long. Choose a smaller region.")
                     : tr("The text there could not be recognised."),
             true);
    });
    // What is known of the page is recognised while the rest is taken.
    connect(&m_scroll, &ScreenScroll::grown, this, [this] {
        m_recogniser.add(m_scroll.page(), false, scale());
        emit captureChanged();
    });
    connect(&m_scroll, &ScreenScroll::finished, this, &ScreenReader::onPage);
    connect(&m_scroll, &ScreenScroll::failed, this,
            [this] { fail(tr("The screen could not be captured."), true); });

    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        if (m_state == Failed)
            close();
        else if (m_state == Preparing)
            fail(tr("The voice took too long to start."), true);
    });
}

ScreenReader::~ScreenReader() {
    m_state = Closed;
    halt();
}

QString ScreenReader::missing() {
    const QString voice = KokoroSetup::find(QSettings().value("voice/koko").toString(),
                                            QSettings().value("voice/models").toString()).problem();
    if (!voice.isEmpty())
        return voice;
    m_tools = ScreenCapture::Tools::find();
    QStringList packages = m_tools.missing;
    const QString tesseract = PdfOcr::tesseract();
    const QString languages = PdfOcr::chooseLanguages(PdfOcr::installedLanguages(tesseract), QLocale().name());
    m_recogniser.setTools(tesseract, languages);
    if (tesseract.isEmpty())
        packages << "tesseract";
    if (languages.isEmpty())
        packages << "tesseract-data-eng";
    if (packages.isEmpty())
        return {};
    return tr("Reading the screen needs more packages. Install them with: omarchy-pkg-add %1").arg(packages.join(' '));
}

void ScreenReader::begin(const QRect &region, bool whole) {
    m_whole = whole;
    const QString problem = missing();
    if (!problem.isEmpty()) {
        fail(problem);
        return;
    }
    m_picked = {};
    if (region.isValid()) {
        place(region);
        return;
    }
    m_desk->hidePointer([this] {
        if (m_state != Picking)
            return;
        m_capture.pick(m_tools);
        // While the user is choosing.
        QTimer::singleShot(0, this, [] { AudioPlayer::warmUp(); });
    });
}

void ScreenReader::reach(const QString &stage) { m_timings.append({stage, m_clock.elapsed()}); }

void ScreenReader::place(const QRect &region) {
    m_clock.start();
    m_timings.clear();
    const QList<ScreenDesk::Output> outputs = m_desk->outputs();
    QList<QRect> places;
    for (const ScreenDesk::Output &output : outputs)
        places.append(output.geometry);
    const int index = ScreenGeometry::outputFor(region, places);
    if (index == ScreenGeometry::Several) {
        fail(tr("That region is on more than one monitor. Choose a smaller one."), true);
        return;
    }
    if (index == ScreenGeometry::Nowhere) {
        fail(tr("That region is not on any monitor."), true);
        return;
    }
    m_output = outputs.at(index);
    m_picked = region;
    if (m_whole) {
        takePage();
        return;
    }
    // A window that was clicked, or the monitor it fills: its page is what
    // is wanted, and not its tabs and menus. All of a part that was drawn is.
    const ScreenDesk::Target target = m_desk->under(region.center());
    const QRect window = target.area.intersected(m_output.geometry);
    if (!target.terminal && !window.isEmpty() && region.adjusted(-4, -4, 4, 4).contains(window)
        && qint64(window.width()) * window.height() * 5 > qint64(region.width()) * region.height() * 4) {
        m_window = window;
        m_title = target.title;
    }
    // Again, over the picker, which has a pointer of its own.
    m_desk->hidePointer([this] {
        if (m_state == Picking)
            m_capture.capture(m_tools, m_output.name);
    });
}

double ScreenReader::scale() const {
    return m_output.geometry.isEmpty() || m_size.isEmpty() ? 1 : double(m_size.width()) / m_output.geometry.width();
}

void ScreenReader::onCaptured(const QImage &picture) {
    const QRect pixels = ScreenGeometry::toPixels(m_picked, m_output.geometry, picture.size());
    m_size = picture.size();
    m_corner = pixels.topLeft();
    // Only what was picked is kept, of the whole output the picture was of.
    const QImage kept = pixels.isEmpty() ? QImage() : picture.copy(pixels).convertToFormat(QImage::Format_RGB32);
    if (const auto grabbed = std::exchange(m_grabbed, nullptr)) {
        grabbed(kept);
        return;
    }
    reach("captured");
    if (kept.isNull()) {
        fail(tr("The screen could not be captured."), true);
        return;
    }
    m_picture = kept;
    m_region = ScreenGeometry::toLogical(pixels, m_output.geometry, m_size);
    emit pictureChanged();
    setState(Recognising);
    m_desk->showPointer();
    m_recogniser.add(m_picture, 0, scale());
    m_recogniser.close();
    // While Tesseract reads, if there was no picker to do it behind.
    QTimer::singleShot(0, this, [] { AudioPlayer::warmUp(); });
}

void ScreenReader::takePage() {
    // The freeze and the sheets over the pointer: what is scrolled has to be
    // the real thing.
    m_capture.release();
    m_desk->showPointer();
    const ScreenDesk::Target target = m_desk->under(m_picked.center());
    if (target.id.isEmpty()) {
        fail(tr("There is no window there to scroll. Choose the page inside one."), true);
        return;
    }
    // The wheel in a terminal can be keys to the program in it.
    if (target.terminal) {
        fail(tr("A terminal can't be scrolled for you. Read what it shows instead."), true);
        return;
    }
    m_target = target.id;
    m_title = target.title;
    m_wheelAt = m_picked.center();
    // The page's first and last lines may only ever show above and below
    // what was picked, so it is taken as tall as its window. What doesn't
    // scroll there is left out later.
    const QRect tall(m_picked.x(), target.area.y(), m_picked.width(), target.area.height());
    const int picked = m_picked.intersected(m_output.geometry).height();
    if (target.area.isValid())
        m_picked = tall.intersected(m_output.geometry);
    m_uncovered = false;
    m_region = QRectF(m_picked.intersected(m_output.geometry).translated(-m_output.geometry.topLeft()));
    emit pictureChanged();
    emit captureChanged();
    setState(Capturing);
    // The bar is outside the page when there is room, and otherwise over the
    // bottom of it, where the pictures leave it out.
    const double height = m_output.geometry.height();
    const bool beside = m_region.bottom() + BarGap + BarHeight <= height - 6 || m_region.top() - BarGap - BarHeight >= 6;
    m_grabbed = [this, beside, picked](const QImage &picture) {
        if (picture.isNull()) {
            fail(tr("The screen could not be captured."), true);
            return;
        }
        m_scroll.start(beside ? 0 : int(std::ceil((BarHeight + 20) * scale())), int(picked * scale()), m_limits);
    };
    // Once the window over it is up. This first picture is only for the
    // output's scale.
    QTimer::singleShot(150, this, [this] {
        if (m_state == Capturing && m_grabbed)
            m_capture.capture(m_tools, m_output.name);
        AudioPlayer::warmUp();
    });
}

void ScreenReader::grab(const std::function<void(const QImage &)> &done) {
    m_grabbed = done;
    m_capture.capture(m_tools, m_output.name);
}

void ScreenReader::turn(int notches, const std::function<void(bool)> &done) {
    // Looked at each time: another window there would be scrolled instead.
    if (m_desk->under(m_wheelAt).id != m_target) {
        done(false);
        return;
    }
    m_desk->turn(m_wheelAt - m_output.geometry.topLeft(), notches, done);
}

void ScreenReader::uncover(const std::function<void()> &done) {
    m_uncovered = true;
    emit captureChanged();
    QTimer::singleShot(80, &m_scroll, done);
}

void ScreenReader::onPage(ScreenScroll::End end) {
    reach("captured");
    m_desk->stopTurning();
    switch (end) {
    case ScreenScroll::Bottom:
    case ScreenScroll::Asked:
        break;
    case ScreenScroll::Unmoved:
        m_notice = tr("Nothing there scrolls, so this is what was showing.");
        break;
    case ScreenScroll::Limit:
        m_notice = tr("The page is very long, so only its first part is here.");
        break;
    case ScreenScroll::Lost:
        m_notice = tr("The page is here up to where it could no longer be followed.");
        break;
    case ScreenScroll::Stopped:
        m_notice = tr("Something changed on the screen, so the page is only here up to then.");
        break;
    }
    if (m_notice.isEmpty() && !m_scroll.fromTop())
        m_notice = tr("The top of the page could not be reached.");
    if (m_notice.isEmpty() && !m_scroll.restored())
        m_notice = tr("The page was left scrolled.");
    m_region = ScreenGeometry::toLogical(m_scroll.area().translated(m_corner), m_output.geometry, m_size);
    emit pictureChanged();
    setState(Recognising);
    m_recogniser.add(m_scroll.page(), true, scale());
    m_recogniser.close();
}

void ScreenReader::readWhole() {
    if (m_whole || m_state == Picking || m_state == Capturing || m_state == Failed || m_state == Closed)
        return;
    const QRect picked = m_picked;
    // First, so nothing that stops now is taken for progress.
    m_state = Capturing;
    halt();
    emit highlightChanged();
    m_whole = true;
    m_state = Picking;
    emit stateChanged();
    place(picked);
}

void ScreenReader::readNow() {
    if (m_state == Capturing)
        m_scroll.readNow();
}

void ScreenReader::onRecognised() {
    if (m_state != Recognising)
        return;
    reach("recognised");
    QList<RecognisedWord> words = m_recogniser.words();
    // Of a whole page, its title and its text, without what is around them.
    if (m_whole)
        words = ScreenText::withoutSheets(ScreenContent::pick(words, ScreenContent::title(m_title), m_scroll.area().top() == 0), scale());
    else if (m_window.isValid()) {
        // Of a window, the same, but for a title that isn't in sight: this
        // reads what shows, which can be the middle of a page.
        const QRectF window = QRectF(ScreenGeometry::toPixels(m_window, m_output.geometry, m_size)).translated(-m_corner);
        words.removeIf([&](const RecognisedWord &word) { return !window.contains(word.box.center()); });
        words = ScreenContent::pick(words, ScreenContent::title(m_title));
        words.removeIf([](const RecognisedWord &word) { return word.box.isEmpty(); });
    }
    m_text = ScreenText::fromWords(words);
    if (m_text.isEmpty()) {
        fail(tr("No text was found there. Choose a region with text in it."), true);
        return;
    }
    m_count = 0;
    m_numbers.clear();
    for (const Sentence &sentence : m_text.book()->sentences)
        m_numbers.append(m_count += sentence.speakable());
    m_narrator.setBook(m_text.book());
    if (!m_quiet)
        m_narrator.play(0);
}

QImage ScreenReader::piece(const QRect &pixels) const {
    return whole() ? m_scroll.page().copy(pixels) : m_picture.copy(pixels);
}

void ScreenReader::onNarrator() {
    if (m_state == Failed || m_state == Closed || m_state == Picking || m_state == Capturing)
        return;
    switch (m_narrator.state()) {
    case Narrator::Preparing:
        setState(Preparing);
        m_timeout.start(VoiceMs);
        break;
    case Narrator::Playing:
        m_timeout.stop();
        if (m_timings.isEmpty() || m_timings.last().first != "speaking")
            reach("speaking");
        setState(Playing);
        break;
    case Narrator::Paused:
        m_timeout.stop();
        setState(Paused);
        break;
    case Narrator::Stopped:
        // Between two sentences moved to, or at the end, when the narrator
        // says so next. With an error, it gave up.
        if (!m_narrator.error().isEmpty()) {
            const QString error = m_narrator.error();
            // Not from inside the narrator, which is still stopping.
            QTimer::singleShot(0, this, [this, error] {
                if (m_state != Failed && m_state != Closed)
                    fail(error, true);
            });
        }
        break;
    }
}

void ScreenReader::updateHighlight() {
    QVariantList word;
    const int index = m_narrator.sentence();
    const auto book = m_text.book();
    if (m_narrator.active() && book && index >= 0 && index < book->sentenceCount() && (whole() || !m_picture.isNull())) {
        const int paragraph = m_narrator.paragraph();
        const double scale = this->scale();
        const QRect bounds = whole() ? QRect(QPoint(), m_scroll.page().size()) : m_picture.rect();
        // Boxes hug the letters; a little room around them reads better.
        const double room = 2 * scale;
        auto place = [&](const QRectF &box) {
            return QRectF(box.adjusted(-room, -room, room, room).toRect().intersected(bounds));
        };
        auto logical = [&](const QRectF &pixels) {
            if (whole())
                return QRectF(m_region.x() + pixels.x() / scale, pixels.y() / scale, pixels.width() / scale,
                              pixels.height() / scale);
            return ScreenGeometry::toLogical(pixels.translated(m_corner), m_output.geometry, m_size);
        };
        const QColor accent(m_theme ? m_theme->accent() : QString("#FFD60A"));
        const double radius = m_theme ? qMin(4, m_theme->radius()) * scale : 0;
        if (m_tinted != index) {
            m_tinted = index;
            m_sentence.clear();
            for (const QRectF &box : m_text.lineBoxes(paragraph, m_narrator.sentenceStart(), m_narrator.sentenceEnd())) {
                const QRectF pixels = place(box);
                m_sentence.append(QVariantMap{
                    {"rect", logical(pixels)},
                    {"image", ScreenImage::tinted(piece(pixels.toRect()), accent, 0.26, radius)}});
            }
        }
        if (m_narrator.wordStart() >= 0) {
            const QColor ink(m_theme ? m_theme->accentForeground() : QString("black"));
            for (const QRectF &box : m_text.wordBoxes(paragraph, m_narrator.wordStart(), m_narrator.wordEnd())) {
                const QRectF pixels = place(box);
                word.append(QVariantMap{
                    {"rect", logical(pixels)},
                    {"image", ScreenImage::recoloured(piece(pixels.toRect()), accent, ink, radius)}});
            }
        }
        m_number = m_numbers.value(index);
    } else {
        m_sentence.clear();
        m_tinted = -1;
    }
    m_word = word;
    emit highlightChanged();
}

void ScreenReader::toggle() {
    if (m_state == Preparing || m_state == Playing || m_state == Paused)
        m_narrator.toggle(m_narrator.sentence());
}

void ScreenReader::previous() {
    if (m_state != Preparing && m_state != Playing && m_state != Paused)
        return;
    if (m_number > 1) {
        m_narrator.skip(-1);
        return;
    }
    // From the first sentence, back to its start.
    const bool paused = m_state == Paused;
    m_narrator.play(m_narrator.sentence());
    if (paused)
        m_narrator.pause();
}

void ScreenReader::next() {
    if (m_state == Preparing || m_state == Playing || m_state == Paused)
        m_narrator.skip(1);
}

void ScreenReader::retry() {
    if (m_state != Failed || !m_canRetry)
        return;
    m_timeout.stop();
    m_message.clear();
    m_canRetry = false;
    setState(Picking);
    begin({}, m_whole);
}

void ScreenReader::halt() {
    m_timeout.stop();
    m_capture.release();
    m_desk->showPointer();
    m_desk->stopTurning();
    m_grabbed = nullptr;
    m_scroll.clear();
    m_recogniser.cancel();
    m_narrator.stop();
    m_narrator.setBook(nullptr); // and the voice with it
    m_text = {};
    m_picture = {};
    m_region = {};
    m_notice.clear();
    m_title.clear();
    m_window = {};
    m_numbers.clear();
    m_uncovered = false;
    m_sentence.clear();
    m_word.clear();
    m_tinted = -1;
    m_number = m_count = 0;
}

void ScreenReader::fail(const QString &message, bool canRetry) {
    if (m_state == Closed)
        return;
    // First, so nothing that stops now is taken for progress.
    m_state = Failed;
    halt();
    m_message = message;
    m_canRetry = canRetry;
    emit pictureChanged();
    emit highlightChanged();
    emit stateChanged();
    m_timeout.start(MessageMs);
}

void ScreenReader::displayChanged() {
    if (m_state != Picking && m_state != Failed && m_state != Closed)
        fail(tr("The display changed, so the picture no longer lines up with it."), true);
}

void ScreenReader::close() {
    if (m_state == Closed)
        return;
    const bool failed = m_state == Failed;
    m_state = Closed;
    halt();
    emit pictureChanged();
    emit highlightChanged();
    emit stateChanged();
    emit closed(failed ? 1 : 0);
}

void ScreenReader::setState(State state) {
    if (state == m_state)
        return;
    m_state = state;
    emit stateChanged();
}

// Compiled as part of this file, not on its own; see omareader.pro.
#include "moc_screenreader.cpp"
