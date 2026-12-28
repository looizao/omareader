#pragma once

#include "screenpage.h"
#include "screentext.h"

#include <QObject>
#include <QProcess>
#include <QTimer>
#include <deque>
#include <memory>

// Recognises the text in pictures of the screen, two at a time, with
// Tesseract: one picture, or a page piece by piece while it is still being
// taken. The pictures go to it down a pipe, and its answers stay in memory.
class ScreenRecogniser : public QObject {
    Q_OBJECT

public:
    explicit ScreenRecogniser(const QString &directory, QObject *parent = nullptr);
    ~ScreenRecogniser() override;
    void setTools(const QString &tesseract, const QString &languages);

    // Queues a picture whose first row is this one of the whole.
    void add(const QImage &picture, int top, double pixelRatio);
    // Queues the pieces of the page that are ready: up to its last row when
    // it is complete, or up to a gap between two lines with more to come.
    void add(const ScreenPage &page, bool complete, double pixelRatio);
    // There will be no more: finished() comes once all is recognised.
    void close();
    void cancel();

    // Everything recognised, in order, in the pixels of the whole.
    QList<RecognisedWord> words() const;

    static constexpr int Workers = 2;
    static constexpr int PieceMs = 30000;

signals:
    void finished();
    void failed(bool tooLong);

private:
    struct Piece {
        QImage picture;
        int top = 0;
        double pixelRatio = 1;
        int index = 0;
    };
    struct Worker;
    void next();
    void fail(bool tooLong);

    QString m_directory, m_tesseract, m_languages;
    std::vector<std::unique_ptr<Worker>> m_workers;
    std::deque<Piece> m_queue;
    QList<QList<RecognisedWord>> m_words; // by piece
    int m_from = 0; // the row of the page pieces were queued up to
    bool m_closed = false;
    quint64 m_run = 0;
};
