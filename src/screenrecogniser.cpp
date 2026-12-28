#include "screenrecogniser.h"

#include "screensession.h"

#include <QFutureWatcher>
#include <QtConcurrent>

struct ScreenRecogniser::Worker {
    QProcess process;
    QTimer timeout;
    QFutureWatcher<ScreenText::Prepared> preparing;
    ScreenText::Prepared prepared;
    int index = -1; // the piece it is on
    int top = 0;
};

ScreenRecogniser::ScreenRecogniser(const QString &directory, QObject *parent) : QObject(parent), m_directory(directory) {
    for (int i = 0; i < Workers; ++i) {
        m_workers.push_back(std::make_unique<Worker>());
        Worker *worker = m_workers.back().get();
        worker->process.setStandardErrorFile(QProcess::nullDevice());
        worker->timeout.setSingleShot(true);
        worker->timeout.setInterval(PieceMs);
        connect(&worker->timeout, &QTimer::timeout, this, [this] { fail(true); });
        connect(&worker->preparing, &QFutureWatcherBase::finished, this, [this, worker] {
            if (worker->index < 0)
                return;
            worker->prepared = worker->preparing.result();
            QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
            // One picture gains nothing from Tesseract's own threads, which
            // mostly wait for each other.
            environment.insert("OMP_THREAD_LIMIT", "1");
            environment.insert("TMPDIR", m_directory);
            worker->process.setProcessEnvironment(environment);
            worker->process.setChildProcessModifier(ScreenProcess::tied());
            worker->process.start(m_tesseract, ScreenText::arguments(m_languages, worker->prepared));
            worker->process.write(worker->prepared.image);
            worker->process.closeWriteChannel();
            worker->prepared.image.clear();
        });
        connect(&worker->process, &QProcess::finished, this, [this, worker](int code, QProcess::ExitStatus status) {
            if (worker->index < 0)
                return;
            worker->timeout.stop();
            if (status != QProcess::NormalExit || code != 0) {
                fail(false);
                return;
            }
            QList<RecognisedWord> words = ScreenText::parse(worker->process.readAllStandardOutput(), worker->prepared);
            for (RecognisedWord &word : words)
                word.box.translate(0, worker->top);
            m_words[worker->index] = words;
            worker->index = -1;
            next();
        });
        connect(&worker->process, &QProcess::errorOccurred, this, [this, worker](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart && worker->index >= 0)
                fail(false);
        });
    }
}

ScreenRecogniser::~ScreenRecogniser() { cancel(); }

void ScreenRecogniser::setTools(const QString &tesseract, const QString &languages) {
    m_tesseract = tesseract;
    m_languages = languages;
}

void ScreenRecogniser::add(const QImage &picture, int top, double pixelRatio) {
    m_queue.push_back({picture, top, pixelRatio, int(m_words.size())});
    m_words.append(QList<RecognisedWord>());
    next();
}

void ScreenRecogniser::add(const ScreenPage &page, bool complete, double pixelRatio) {
    // About as much as Tesseract gets through in the time a screen takes to
    // be scrolled.
    const int least = int(600 * pixelRatio), most = int(1200 * pixelRatio);
    while (page.height() - m_from > most) {
        const int end = page.gap(m_from + least, m_from + most);
        add(page.copy({0, m_from, page.width(), end - m_from}), m_from, pixelRatio);
        m_from = end;
    }
    if (complete && page.height() > m_from) {
        add(page.copy({0, m_from, page.width(), page.height() - m_from}), m_from, pixelRatio);
        m_from = page.height();
    }
}

void ScreenRecogniser::close() {
    m_closed = true;
    // Never from inside the call.
    QTimer::singleShot(0, this, [this, run = m_run] {
        if (run == m_run)
            next();
    });
}

void ScreenRecogniser::next() {
    bool busy = false;
    for (const auto &worker : m_workers) {
        if (worker->index < 0 && !m_queue.empty() && !worker->preparing.isRunning()) {
            Piece piece = std::move(m_queue.front());
            m_queue.pop_front();
            worker->index = piece.index;
            worker->top = piece.top;
            worker->timeout.start();
            worker->preparing.setFuture(QtConcurrent::run([picture = std::move(piece.picture), ratio = piece.pixelRatio] {
                return ScreenText::prepare(picture, ratio);
            }));
        }
        busy = busy || worker->index >= 0;
    }
    if (!busy && m_closed && m_queue.empty()) {
        m_closed = false;
        emit finished();
    }
}

void ScreenRecogniser::fail(bool tooLong) {
    cancel();
    emit failed(tooLong);
}

void ScreenRecogniser::cancel() {
    ++m_run;
    m_queue.clear();
    m_words.clear();
    m_from = 0;
    m_closed = false;
    for (const auto &worker : m_workers) {
        worker->index = -1;
        worker->timeout.stop();
        worker->preparing.waitForFinished();
        if (worker->process.state() != QProcess::NotRunning) {
            worker->process.kill();
            worker->process.waitForFinished(1000);
        }
        worker->prepared = {};
    }
}

QList<RecognisedWord> ScreenRecogniser::words() const { return ScreenText::joined(m_words); }

// Compiled as part of this file, not on its own; see omareader.pro.
#include "moc_screenrecogniser.cpp"
