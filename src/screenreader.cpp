#include "screenreader.h"

#include "ocr.h"
#include "screenimage.h"
#include "screensession.h"
#include "theme.h"

#include <QLocale>
#include <QtConcurrent>

ScreenReader::ScreenReader(const QString &directory, ScreenDesk *desk, Theme *theme, QObject *parent)
    : QObject(parent), m_directory(directory), m_desk(desk), m_theme(theme) {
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
    connect(&m_capture, &ScreenCapture::failed, this,
            [this] { fail(tr("The screen could not be captured."), true); });

    connect(&m_preparing, &QFutureWatcherBase::finished, this, &ScreenReader::recognise);
    m_recogniser.setStandardErrorFile(QProcess::nullDevice());
    connect(&m_recogniser, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (m_state != Recognising)
            return;
        m_timeout.stop();
        if (status == QProcess::NormalExit && code == 0)
            onRecognised(m_recogniser.readAllStandardOutput());
        else
            fail(tr("The text there could not be recognised."), true);
    });
    connect(&m_recogniser, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && m_state == Recognising)
            fail(tr("The text there could not be recognised."), true);
    });

    m_timeout.setSingleShot(true);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        if (m_state == Failed)
            close();
        else if (m_state == Recognising)
            fail(tr("Recognising the text took too long. Choose a smaller region."), true);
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
    m_tesseract = PdfOcr::tesseract();
    m_languages = PdfOcr::chooseLanguages(PdfOcr::installedLanguages(m_tesseract), QLocale().name());
    if (m_tesseract.isEmpty())
        packages << "tesseract";
    if (m_languages.isEmpty())
        packages << "tesseract-data-eng";
    if (packages.isEmpty())
        return {};
    return tr("Reading the screen needs more packages. Install them with: omarchy-pkg-add %1").arg(packages.join(' '));
}

void ScreenReader::begin(const QRect &region) {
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
    // Again, over the picker, which has a pointer of its own.
    m_desk->hidePointer([this] {
        if (m_state == Picking)
            m_capture.capture(m_tools, m_output.name);
    });
}

void ScreenReader::onCaptured(const QImage &picture) {
    reach("captured");
    const QRect pixels = ScreenGeometry::toPixels(m_picked, m_output.geometry, picture.size());
    if (pixels.isEmpty()) {
        fail(tr("The screen could not be captured."), true);
        return;
    }
    // Only what was picked is kept, of the whole output the picture was of.
    m_whole = picture.size();
    m_corner = pixels.topLeft();
    m_picture = picture.copy(pixels).convertToFormat(QImage::Format_RGB32);
    m_region = ScreenGeometry::toLogical(pixels, m_output.geometry, m_whole);
    emit pictureChanged();
    setState(Recognising);
    m_desk->showPointer();
    m_timeout.start(RecogniseMs);
    m_preparing.setFuture(QtConcurrent::run(
        [picture = m_picture, scale = double(m_whole.width()) / m_output.geometry.width()] {
            return ScreenText::prepare(picture, scale);
        }));
}

void ScreenReader::recognise() {
    if (m_state != Recognising)
        return;
    m_prepared = m_preparing.result();
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    // One picture gains nothing from Tesseract's own threads, which mostly
    // wait for each other.
    environment.insert("OMP_THREAD_LIMIT", "1");
    environment.insert("TMPDIR", m_directory);
    m_recogniser.setProcessEnvironment(environment);
    m_recogniser.setChildProcessModifier(ScreenProcess::tied());
    m_recogniser.start(m_tesseract, ScreenText::arguments(m_languages, m_prepared));
    m_recogniser.write(m_prepared.image);
    m_recogniser.closeWriteChannel();
    m_prepared.image.clear();
    // While Tesseract reads, if there was no picker to do it behind.
    QTimer::singleShot(0, this, [] { AudioPlayer::warmUp(); });
}

void ScreenReader::onRecognised(const QByteArray &tsv) {
    reach("recognised");
    m_text = ScreenText::fromWords(ScreenText::parse(tsv, m_prepared));
    if (m_text.isEmpty()) {
        fail(tr("No text was found there. Choose a region with text in it."), true);
        return;
    }
    m_count = 0;
    for (const Sentence &sentence : m_text.book()->sentences)
        m_count += sentence.speakable();
    m_narrator.setBook(m_text.book());
    if (!m_quiet)
        m_narrator.play(0);
}

void ScreenReader::onNarrator() {
    if (m_state == Failed || m_state == Closed || m_state == Picking)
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
    if (m_narrator.active() && book && index >= 0 && index < book->sentenceCount() && !m_picture.isNull()) {
        const int paragraph = m_narrator.paragraph();
        const double scale = double(m_whole.width()) / m_output.geometry.width();
        // Boxes hug the letters; a little room around them reads better.
        const double room = 2 * scale;
        auto place = [&](const QRectF &box) {
            return QRectF(box.adjusted(-room, -room, room, room).toRect().intersected(m_picture.rect()));
        };
        auto logical = [&](const QRectF &pixels) {
            return ScreenGeometry::toLogical(pixels.translated(m_corner), m_output.geometry, m_whole);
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
                    {"image", ScreenImage::tinted(m_picture.copy(pixels.toRect()), accent, 0.26, radius)}});
            }
        }
        if (m_narrator.wordStart() >= 0) {
            const QColor ink(m_theme ? m_theme->accentForeground() : QString("black"));
            for (const QRectF &box : m_text.wordBoxes(paragraph, m_narrator.wordStart(), m_narrator.wordEnd())) {
                const QRectF pixels = place(box);
                word.append(QVariantMap{
                    {"rect", logical(pixels)},
                    {"image", ScreenImage::recoloured(m_picture.copy(pixels.toRect()), accent, ink, radius)}});
            }
        }
        m_number = 0;
        for (int i = 0; i <= index; ++i)
            m_number += book->sentences.at(i).speakable();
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
    begin();
}

void ScreenReader::halt() {
    m_timeout.stop();
    m_capture.release();
    m_desk->showPointer();
    m_preparing.waitForFinished();
    if (m_recogniser.state() != QProcess::NotRunning) {
        m_recogniser.kill();
        m_recogniser.waitForFinished(1000);
    }
    m_narrator.stop();
    m_narrator.setBook(nullptr); // and the voice with it
    m_text = {};
    m_picture = {};
    m_region = {};
    m_prepared = {};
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
