#pragma once

#include "synthesizer.h"

#include <QFile>
#include <QHash>
#include <QList>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <memory>

// The audio of the sentences already heard, kept on disk so playing them
// again, or jumping back to them, starts at once instead of waiting for the
// voice. Each book has a folder, audio/<book>/, and in it one pack file per
// voice: a run of records, each a sentence's audio as Opus (about 14 MB per
// hour of speech) with its words and their times. A record is found by a
// hash of exactly what the voice was given for the sentence, so a sentence
// whose text or pronunciation changed is never played with the old audio.
// Audio is kept at full volume and at the speed it was spoken; the volume
// and speed chosen now are applied as it is played.
//
// Packs only grow, a record at a time, each with a checksum, so a record
// half-written when the app stopped is found and cut off the next time.
class AudioCache {
public:
    struct Entry {
        SpokenSentence sentence;
        // The speed the voice spoke it at.
        double speed = 1.0;
    };

    explicit AudioCache(const QString &directory = {});

    // What decides how a sentence sounds, besides its text, the speed and
    // the volume: the engine, the voices, the language and the tuning.
    static QString voiceKey(const VoiceSettings &voice, const QString &kokoroLanguage = {});
    // A line as the voice is given it, pieces and voices included.
    static QByteArray lineKey(const Synthesizer::Line &line);

    bool contains(const QString &book, const QString &voice, const QByteArray &line);
    bool find(const QString &book, const QString &voice, const QByteArray &line, Entry *entry);
    // Keeps a sentence's audio, given at this gain and speed.
    bool store(const QString &book, const QString &voice, const QByteArray &line, const SpokenSentence &sentence,
               double speed, double gain);
    // How many sentences of the book are kept for the voice.
    int count(const QString &book, const QString &voice);
    // The bytes kept for a book, every voice together.
    qint64 size(const QString &book) const;
    // Forgets everything kept for a book.
    bool clear(const QString &book);
    // Notes which file a book is, so its audio can go when the book leaves
    // the library.
    void remember(const QString &book, const QString &path);
    // Forgets everything kept for the book at this path.
    void forgetPath(const QString &path);
    // Where a book's pack for a voice is, and the copy of a server's pack
    // kept beside it, which is read the same way but only ever grows by
    // what the server sends.
    QString packPath(const QString &book, const QString &voice) const;
    QString serverPackPath(const QString &book, const QString &voice) const;
    // Reads again what the server's pack holds, after more of it arrived.
    void reload(const QString &book, const QString &voice);
    QString directory() const { return m_directory; }

    // Turns a sentence into a record and back; for tests and the server.
    static QByteArray encode(const QByteArray &line, const SpokenSentence &sentence, double speed);
    static bool decode(const QByteArray &record, QByteArray *line, Entry *entry);

    // Reads the records of a pack held in memory, such as one sent by a
    // server, calling found for each whole one; returns how many bytes were
    // whole records.
    static qint64 scan(const QByteArray &data, const std::function<void(const QByteArray &line, qint64 at, qint64 size)> &found);

private:
    struct Place {
        int file = 0; // 0 for this computer's pack, 1 for the server's
        qint64 offset = 0;
        qint64 size = 0;
    };
    struct Pack {
        QString path;
        QString serverPath;
        QHash<QByteArray, Place> index;
        bool loaded = false;
    };
    Pack &pack(const QString &book, const QString &voice);
    void load(Pack &pack);
    static void loadFile(const QString &path, int file, QHash<QByteArray, Place> &index, bool truncate);

    QString m_directory;
    QHash<QString, Pack> m_packs;
};

// Wraps a synthesizer with the cache: sentences already kept are delivered
// from it, a few at a time and only while the listener needs more, and the
// rest go to the voice, whose audio is kept as it arrives.
class CachedSynthesizer : public Synthesizer {
    Q_OBJECT
public:
    CachedSynthesizer(std::unique_ptr<Synthesizer> inner, AudioCache *cache, QObject *parent = nullptr);

    // The book the sentences come from, by its fingerprint.
    void setBook(const QString &book) { m_book = book; }
    // Whether what the voice makes is kept; exports only read the cache.
    void setStoring(bool storing) { m_storing = storing; }

    QString engine() const override { return m_inner->engine(); }
    bool readsDialogue() const override { return m_inner->readsDialogue(); }
    bool start(const SynthesisOptions &options, const QList<Line> &lines) override;
    void stop() override;
    void setHeld(bool held) override;
    bool isRunning() const override { return m_running; }
    bool isHeld() const override { return m_running && m_held; }
    // How many of the last run's sentences came from the cache.
    int hits() const { return m_hits; }

private:
    void pump();
    void finishIfDone();

    std::unique_ptr<Synthesizer> m_inner;
    AudioCache *m_cache;
    QString m_book;
    QString m_voice;
    double m_speed = 1.0;
    double m_gain = 1.0;
    bool m_running = false;
    bool m_storing = true;
    bool m_held = false;
    bool m_innerRunning = false;
    bool m_innerOk = true;
    QString m_innerError;
    QList<std::pair<int, QByteArray>> m_pending; // cached lines still to deliver
    QHash<int, QByteArray> m_keys; // the voice's lines, by id
    QTimer m_pump;
    int m_hits = 0;
    quint64 m_run = 0;
};
