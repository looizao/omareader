#include "audiocache.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>

#include <cmath>
#include <cstring>
#include <opus.h>
#include <zlib.h>

namespace {

const QByteArray Magic = "OMAS";
constexpr int Version = 1;
constexpr int FrameSamples = Synthesizer::SampleRate / 50; // 20 ms
constexpr int Bitrate = 32000;
// How many kept sentences are decoded per turn of the event loop, so a long
// run of them never stalls the window.
constexpr int PumpBatch = 2;

// A book's folder name: its fingerprint when it is one, a hash otherwise.
QString folderName(const QString &book) {
    static const QRegularExpression plain("^[0-9A-Za-z_-]{8,128}$");
    if (plain.match(book).hasMatch())
        return book;
    return QString::fromLatin1(QCryptographicHash::hash(book.toUtf8(), QCryptographicHash::Sha1).toHex());
}

quint32 crcOf(const QByteArray &data) {
    return quint32(crc32(0L, reinterpret_cast<const Bytef *>(data.constData()), uInt(data.size())));
}

}

AudioCache::AudioCache(const QString &directory)
    : m_directory(directory.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/audio"
                                      : directory) {}

QString AudioCache::voiceKey(const VoiceSettings &voice, const QString &kokoroLanguage) {
    QVariantMap tuning = voice.tuning;
    // Applied as the audio plays, so the same audio serves any volume.
    tuning.remove("volume");
    const QJsonObject o{{"engine", voice.engine},
                        {"voice", voice.voice},
                        {"language", voice.language},
                        {"dialogue", voice.dialogue()},
                        {"kokoroLanguage", kokoroLanguage},
                        {"tuning", QJsonObject::fromVariantMap(tuning)}};
    const QByteArray json = QJsonDocument(o).toJson(QJsonDocument::Compact);
    return voice.engine + "-" + QString::fromLatin1(QCryptographicHash::hash(json, QCryptographicHash::Sha1).toHex().left(16));
}

QByteArray AudioCache::lineKey(const Synthesizer::Line &line) {
    QCryptographicHash hash(QCryptographicHash::Sha1);
    hash.addData(line.text.toUtf8());
    for (const Synthesizer::Piece &piece : line.pieces) {
        hash.addData(piece.dialogue ? "\x1f" "D" : "\x1f" "N");
        hash.addData(piece.text.toUtf8());
    }
    return hash.result();
}

QString AudioCache::packPath(const QString &book, const QString &voice) const {
    return m_directory + "/" + folderName(book) + "/" + voice + ".pack";
}

QString AudioCache::serverPackPath(const QString &book, const QString &voice) const {
    return m_directory + "/" + folderName(book) + "/" + voice + ".server.pack";
}

AudioCache::Pack &AudioCache::pack(const QString &book, const QString &voice) {
    const QString path = packPath(book, voice);
    Pack &p = m_packs[path];
    if (!p.loaded) {
        p.path = path;
        p.serverPath = serverPackPath(book, voice);
        load(p);
    }
    return p;
}

void AudioCache::reload(const QString &book, const QString &voice) {
    Pack &p = pack(book, voice);
    load(p);
}

qint64 AudioCache::scan(const QByteArray &data,
                        const std::function<void(const QByteArray &line, qint64 at, qint64 size)> &found) {
    qint64 at = 0;
    while (at + 10 <= data.size()) {
        if (data.mid(at, 4) != Magic)
            break;
        QDataStream head(data.mid(at + 4, 6));
        head.setByteOrder(QDataStream::LittleEndian);
        quint32 total = 0;
        quint16 keyLength = 0;
        head >> total >> keyLength;
        const qint64 size = 8 + qint64(total);
        if (total < 6 || at + size > data.size() || keyLength > total)
            break;
        found(data.mid(at + 10, keyLength), at, size);
        at += size;
    }
    return at;
}

void AudioCache::load(Pack &p) {
    p.loaded = true;
    p.index.clear();
    // The server's first, so this computer's own audio wins where both
    // have a sentence.
    loadFile(p.serverPath, 1, p.index, false);
    loadFile(p.path, 0, p.index, true);
}

void AudioCache::loadFile(const QString &path, int which, QHash<QByteArray, Place> &index, bool truncate) {
    QFile file(path);
    if (!file.open(truncate ? QIODevice::ReadWrite : QIODevice::ReadOnly))
        return;
    // Only the records' heads are read: where each is and which line it holds.
    qint64 at = 0;
    const qint64 end = file.size();
    while (at + 10 <= end) {
        file.seek(at);
        const QByteArray head = file.read(10);
        if (head.size() < 10 || head.left(4) != Magic)
            break;
        QDataStream in(head.mid(4));
        in.setByteOrder(QDataStream::LittleEndian);
        quint32 total = 0;
        quint16 keyLength = 0;
        in >> total >> keyLength;
        const qint64 size = 8 + qint64(total);
        if (total < 6 || at + size > end || keyLength > total)
            break;
        index.insert(file.read(keyLength), {which, at, size});
        at += size;
    }
    // A record cut short when the app stopped goes, so new ones follow
    // whole ones. The server's pack is only ever cut by its download.
    if (truncate && at < end)
        file.resize(at);
}

bool AudioCache::contains(const QString &book, const QString &voice, const QByteArray &line) {
    return pack(book, voice).index.contains(line);
}

int AudioCache::count(const QString &book, const QString &voice) { return int(pack(book, voice).index.size()); }

bool AudioCache::find(const QString &book, const QString &voice, const QByteArray &line, Entry *entry) {
    Pack &p = pack(book, voice);
    const auto it = p.index.constFind(line);
    if (it == p.index.constEnd())
        return false;
    QFile file(it->file == 0 ? p.path : p.serverPath);
    if (!file.open(QIODevice::ReadOnly) || !file.seek(it->offset))
        return false;
    QByteArray key;
    if (decode(file.read(it->size), &key, entry) && key == line)
        return true;
    // A damaged record is forgotten; the voice makes the sentence again.
    p.index.remove(line);
    return false;
}

bool AudioCache::store(const QString &book, const QString &voice, const QByteArray &line, const SpokenSentence &sentence,
                       double speed, double gain) {
    if (gain <= 1e-3 || sentence.audio.frames() == 0)
        return false;
    SpokenSentence plain = sentence;
    if (plain.audio.sampleRate != Synthesizer::SampleRate)
        plain.audio = Speech::resample(plain.audio, Synthesizer::SampleRate);
    if (std::abs(gain - 1.0) > 1e-3)
        Speech::applyGain(&plain.audio, 1.0 / gain);
    Pack &p = pack(book, voice);
    if (p.index.contains(line) && p.index.value(line).file == 0)
        return true;
    const QByteArray record = encode(line, plain, speed);
    if (record.isEmpty())
        return false;
    QDir().mkpath(QFileInfo(p.path).absolutePath());
    QFile file(p.path);
    if (!file.open(QIODevice::ReadWrite))
        return false;
    const qint64 at = file.size();
    file.seek(at);
    if (file.write(record) != record.size()) {
        file.resize(at);
        return false;
    }
    p.index.insert(line, {0, at, record.size()});
    return true;
}

qint64 AudioCache::size(const QString &book) const {
    qint64 total = 0;
    QDirIterator it(m_directory + "/" + folderName(book), {"*.pack"}, QDir::Files);
    while (it.hasNext())
        total += it.nextFileInfo().size();
    return total;
}

bool AudioCache::clear(const QString &book) {
    const QString folder = m_directory + "/" + folderName(book);
    for (auto it = m_packs.begin(); it != m_packs.end();)
        it = it.key().startsWith(folder + "/") ? m_packs.erase(it) : std::next(it);
    return !QFileInfo::exists(folder) || QDir(folder).removeRecursively();
}

void AudioCache::remember(const QString &book, const QString &path) {
    const QString folder = m_directory + "/" + folderName(book);
    const QString note = folder + "/book.json";
    if (QFileInfo::exists(note) || path.isEmpty())
        return;
    QDir().mkpath(folder);
    QSaveFile file(note);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(QJsonObject{{"path", path}}).toJson(QJsonDocument::Compact));
        file.commit();
    }
}

void AudioCache::forgetPath(const QString &path) {
    QDirIterator it(m_directory, {"book.json"}, QDir::Files, QDirIterator::Subdirectories);
    QStringList books;
    while (it.hasNext()) {
        const QString note = it.next();
        QFile file(note);
        if (file.open(QIODevice::ReadOnly)
            && QJsonDocument::fromJson(file.readAll()).object().value("path").toString() == path)
            books.append(QFileInfo(note).absolutePath());
    }
    for (const QString &folder : std::as_const(books)) {
        for (auto p = m_packs.begin(); p != m_packs.end();)
            p = p.key().startsWith(folder + "/") ? m_packs.erase(p) : std::next(p);
        QDir(folder).removeRecursively();
    }
}

QByteArray AudioCache::encode(const QByteArray &line, const SpokenSentence &sentence, double speed) {
    Audio audio = sentence.audio;
    if (audio.sampleRate != Synthesizer::SampleRate)
        audio = Speech::resample(audio, Synthesizer::SampleRate);
    int error = OPUS_OK;
    std::unique_ptr<OpusEncoder, void (*)(OpusEncoder *)> encoder(
        opus_encoder_create(Synthesizer::SampleRate, 1, OPUS_APPLICATION_AUDIO, &error), opus_encoder_destroy);
    if (error != OPUS_OK || !encoder)
        return {};
    opus_encoder_ctl(encoder.get(), OPUS_SET_BITRATE(Bitrate));
    opus_encoder_ctl(encoder.get(), OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE));
    opus_encoder_ctl(encoder.get(), OPUS_SET_COMPLEXITY(6));
    opus_int32 lookahead = 0;
    opus_encoder_ctl(encoder.get(), OPUS_GET_LOOKAHEAD(&lookahead));

    // The decoder gives the audio back lookahead samples late, so the input
    // runs on past the end by that much, in silence, to be cut off again.
    const qint64 frames = audio.frames();
    const qint64 padded = ((frames + lookahead + FrameSamples - 1) / FrameSamples) * FrameSamples;
    QList<float> pcm(padded, 0.0f);
    std::memcpy(pcm.data(), audio.samples.constData(), size_t(frames) * sizeof(float));

    QByteArray body;
    QDataStream out(&body, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    out.setFloatingPointPrecision(QDataStream::SinglePrecision);
    out << quint8(Version) << float(speed) << quint32(frames) << quint32(lookahead);
    out << quint32(sentence.words.size());
    for (const SpokenWord &word : sentence.words)
        out << word.word.toUtf8() << float(word.start) << float(word.end);
    out << quint32(padded / FrameSamples);
    unsigned char packet[1500];
    for (qint64 at = 0; at < padded; at += FrameSamples) {
        const opus_int32 bytes = opus_encode_float(encoder.get(), pcm.constData() + at, FrameSamples, packet, sizeof packet);
        if (bytes < 0)
            return {};
        out << quint16(bytes);
        out.writeRawData(reinterpret_cast<const char *>(packet), bytes);
    }

    QByteArray checked = line + body;
    QByteArray record = Magic;
    QDataStream head(&record, QIODevice::Append);
    head.setByteOrder(QDataStream::LittleEndian);
    head << quint32(2 + checked.size() + 4) << quint16(line.size());
    record += checked;
    QDataStream tail(&record, QIODevice::Append);
    tail.setByteOrder(QDataStream::LittleEndian);
    tail << crcOf(checked);
    return record;
}

bool AudioCache::decode(const QByteArray &record, QByteArray *line, Entry *entry) {
    if (record.size() < 14 || !record.startsWith(Magic))
        return false;
    QDataStream head(record.mid(4, 6));
    head.setByteOrder(QDataStream::LittleEndian);
    quint32 total = 0;
    quint16 keyLength = 0;
    head >> total >> keyLength;
    if (qint64(total) + 8 != record.size() || keyLength + 6 > qint64(total))
        return false;
    const QByteArray checked = record.mid(10, total - 6);
    QDataStream crcIn(record.right(4));
    crcIn.setByteOrder(QDataStream::LittleEndian);
    quint32 crc = 0;
    crcIn >> crc;
    if (crc != crcOf(checked))
        return false;
    *line = checked.left(keyLength);

    QDataStream in(checked.mid(keyLength));
    in.setByteOrder(QDataStream::LittleEndian);
    in.setFloatingPointPrecision(QDataStream::SinglePrecision);
    quint8 version = 0;
    float speed = 1;
    quint32 frames = 0, lookahead = 0, words = 0, packets = 0;
    in >> version >> speed >> frames >> lookahead >> words;
    if (version != Version || words > 100000)
        return false;
    entry->speed = speed;
    entry->sentence.words.clear();
    for (quint32 i = 0; i < words; ++i) {
        QByteArray text;
        float start = 0, end = 0;
        in >> text >> start >> end;
        entry->sentence.words.append({QString::fromUtf8(text), start, end});
    }
    in >> packets;
    if (in.status() != QDataStream::Ok || packets > 1000000)
        return false;
    int error = OPUS_OK;
    std::unique_ptr<OpusDecoder, void (*)(OpusDecoder *)> decoder(
        opus_decoder_create(Synthesizer::SampleRate, 1, &error), opus_decoder_destroy);
    if (error != OPUS_OK || !decoder)
        return false;
    QList<float> pcm;
    pcm.reserve(qsizetype(packets) * FrameSamples);
    float buffer[5760];
    QByteArray packet;
    for (quint32 i = 0; i < packets; ++i) {
        quint16 bytes = 0;
        in >> bytes;
        packet.resize(bytes);
        if (in.readRawData(packet.data(), bytes) != bytes)
            return false;
        const int samples = opus_decode_float(decoder.get(), reinterpret_cast<const unsigned char *>(packet.constData()),
                                              bytes, buffer, 5760, 0);
        if (samples < 0)
            return false;
        const qsizetype at = pcm.size();
        pcm.resize(at + samples);
        std::memcpy(pcm.data() + at, buffer, size_t(samples) * sizeof(float));
    }
    if (pcm.size() < qsizetype(lookahead) + qsizetype(frames))
        return false;
    entry->sentence.audio.sampleRate = Synthesizer::SampleRate;
    entry->sentence.audio.samples =
        QByteArray(reinterpret_cast<const char *>(pcm.constData() + lookahead), qsizetype(frames) * qsizetype(sizeof(float)));
    return true;
}

CachedSynthesizer::CachedSynthesizer(std::unique_ptr<Synthesizer> inner, AudioCache *cache, QObject *parent)
    : Synthesizer(parent), m_inner(std::move(inner)), m_cache(cache) {
    m_pump.setInterval(0);
    connect(&m_pump, &QTimer::timeout, this, &CachedSynthesizer::pump);
    connect(m_inner.get(), &Synthesizer::sentenceReady, this, [this](int id, const SpokenSentence &sentence) {
        const QByteArray key = m_keys.take(id);
        if (m_storing && !key.isEmpty() && !m_book.isEmpty())
            m_cache->store(m_book, m_voice, key, sentence, m_speed, m_gain);
        emit sentenceReady(id, sentence);
    });
    connect(m_inner.get(), &Synthesizer::sentenceFailed, this, [this](int id, const QString &message) {
        m_keys.remove(id);
        emit sentenceFailed(id, message);
    });
    connect(m_inner.get(), &Synthesizer::finished, this, [this](bool ok, const QString &error) {
        m_innerRunning = false;
        m_innerOk = ok;
        m_innerError = error;
        finishIfDone();
    });
}

bool CachedSynthesizer::start(const SynthesisOptions &options, const QList<Line> &lines) {
    stop();
    ++m_run;
    m_hits = 0;
    m_voice = AudioCache::voiceKey(options.voice, options.kokoroLanguage);
    m_speed = options.voice.speed;
    m_gain = options.voice.number("volume") / 100.0;
    QList<Line> misses;
    for (const Line &line : lines) {
        const QByteArray key = AudioCache::lineKey(line);
        if (!m_book.isEmpty() && m_cache->contains(m_book, m_voice, key)) {
            m_pending.append({line.id, key});
        } else {
            m_keys.insert(line.id, key);
            misses.append(line);
        }
    }
    m_running = true;
    m_held = false;
    m_innerOk = true;
    m_innerError.clear();
    m_innerRunning = !misses.isEmpty() && m_inner->start(options, misses);
    if (!misses.isEmpty() && !m_innerRunning) {
        m_running = false;
        return false;
    }
    if (!m_pending.isEmpty())
        m_pump.start();
    else
        finishIfDone();
    return true;
}

void CachedSynthesizer::stop() {
    ++m_run;
    m_pump.stop();
    m_pending.clear();
    m_keys.clear();
    if (m_innerRunning)
        m_inner->stop();
    m_innerRunning = false;
    m_running = false;
}

void CachedSynthesizer::setHeld(bool held) {
    m_held = held;
    m_inner->setHeld(held);
    if (!held && !m_pending.isEmpty() && m_running)
        m_pump.start();
}

void CachedSynthesizer::pump() {
    if (!m_running || m_held || m_pending.isEmpty()) {
        m_pump.stop();
        return;
    }
    const quint64 run = m_run;
    for (int i = 0; i < PumpBatch && !m_pending.isEmpty() && !m_held; ++i) {
        const auto [id, key] = m_pending.takeFirst();
        AudioCache::Entry entry;
        if (!m_cache->find(m_book, m_voice, key, &entry)) {
            emit sentenceFailed(id, tr("The kept audio for this sentence was damaged."));
            if (run != m_run)
                return;
            continue;
        }
        SpokenSentence sentence = entry.sentence;
        const double stretch = entry.speed > 0 ? m_speed / entry.speed : 1.0;
        if (std::abs(stretch - 1.0) > 1e-3) {
            sentence.audio = Speech::timeStretch(sentence.audio, stretch);
            for (SpokenWord &word : sentence.words) {
                word.start /= stretch;
                word.end /= stretch;
            }
        }
        Speech::applyGain(&sentence.audio, m_gain);
        ++m_hits;
        emit sentenceReady(id, sentence);
        // The listener may have stopped or restarted the run meanwhile.
        if (run != m_run)
            return;
    }
    if (m_pending.isEmpty()) {
        m_pump.stop();
        finishIfDone();
    }
}

void CachedSynthesizer::finishIfDone() {
    if (!m_running || !m_pending.isEmpty() || m_innerRunning)
        return;
    m_running = false;
    emit finished(m_innerOk, m_innerError);
}

// Compiled as part of this file, not on its own; see omareader.pro.
#include "moc_audiocache.cpp"
