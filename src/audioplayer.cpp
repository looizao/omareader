#include "audioplayer.h"

#include <QAudioDevice>
#include <QAudioSink>
#include <QMediaDevices>
#include <cmath>

AudioPlayer::AudioPlayer(QObject *parent) : QObject(parent) {
    m_pump.setInterval(15);
    connect(&m_pump, &QTimer::timeout, this, &AudioPlayer::pump);
}

AudioPlayer::~AudioPlayer() { close(); }

void AudioPlayer::warmUp() { QMediaDevices::defaultAudioOutput(); }

bool AudioPlayer::open(int sampleRate) {
    if (m_sink && sampleRate == m_sampleRate)
        return true;
    close();
    m_error.clear();

    const QAudioDevice device = QMediaDevices::defaultAudioOutput();
    if (device.isNull()) {
        m_error = tr("There is no audio output device to read aloud through.");
        emit errorOccurred(m_error);
        return false;
    }
    m_format = narrationFormat(sampleRate, QAudioFormat::Float);
    if (!device.isFormatSupported(m_format))
        m_format = narrationFormat(sampleRate, QAudioFormat::Int16);
    if (!device.isFormatSupported(m_format)) {
        m_error = tr("The audio output %1 can't play %2 Hz mono audio.").arg(device.description()).arg(sampleRate);
        emit errorOccurred(m_error);
        return false;
    }
    m_sampleRate = sampleRate;
    m_sink = std::make_unique<QAudioSink>(device, m_format);
    // A modest buffer keeps the gap between "written" and "heard" small, so
    // the highlight stays with the voice.
    m_sink->setBufferSize(m_format.bytesForDuration(150000));
    m_device = m_sink->start();
    if (!m_device) {
        m_error = tr("The audio output could not be started.");
        m_sink.reset();
        emit errorOccurred(m_error);
        return false;
    }
    m_paused = false;
    m_pump.start();
    return true;
}

QAudioFormat AudioPlayer::narrationFormat(int sampleRate, QAudioFormat::SampleFormat sampleFormat) {
    QAudioFormat format;
    format.setSampleRate(sampleRate);
    // A bare channel count leaves the layout unknown, and PipeWire then
    // exposes the stream as an unpositioned AUX0 channel wired to one
    // speaker. Saying it's mono lets it play centred through both sides.
    format.setChannelConfig(QAudioFormat::ChannelConfigMono);
    format.setSampleFormat(sampleFormat);
    return format;
}

void AudioPlayer::close() {
    m_pump.stop();
    if (m_sink) {
        m_sink->stop();
        m_sink.reset();
    }
    m_device = nullptr;
    m_pending.clear();
    m_appendedFrames = 0;
    m_writtenBytes = 0;
    m_limit = -1;
    m_sampleRate = 0;
}

void AudioPlayer::append(const QByteArray &samples) {
    if (!m_sink)
        return;
    const qsizetype frames = samples.size() / qsizetype(sizeof(float));
    m_appendedFrames += frames;
    if (m_format.sampleFormat() == QAudioFormat::Float) {
        m_pending += samples;
    } else {
        const float *in = reinterpret_cast<const float *>(samples.constData());
        QByteArray converted(frames * qsizetype(sizeof(qint16)), Qt::Uninitialized);
        auto *out = reinterpret_cast<qint16 *>(converted.data());
        for (qsizetype i = 0; i < frames; ++i)
            out[i] = qint16(std::lround(qBound(-1.0f, in[i], 1.0f) * 32767.0f));
        m_pending += converted;
    }
    pump();
}

void AudioPlayer::pump() {
    if (!m_sink || !m_device || m_paused || m_pending.isEmpty())
        return;
    const int frameBytes = qMax(1, m_format.bytesPerFrame());
    const qsizetype chunk = writable(m_sink->bytesFree(), m_pending.size(), m_writtenBytes / frameBytes, m_limit, frameBytes);
    if (chunk <= 0)
        return;
    const qint64 written = m_device->write(m_pending.constData(), chunk);
    if (written > 0) {
        m_pending.remove(0, written);
        m_writtenBytes += written;
    }
}

qsizetype AudioPlayer::writable(qsizetype free, qsizetype pending, qint64 writtenFrames, qint64 limit, int frameBytes) {
    qsizetype bytes = qMin(free, pending);
    if (limit >= 0)
        bytes = qMin<qsizetype>(bytes, qMax<qint64>(0, limit - writtenFrames) * frameBytes);
    return qMax<qsizetype>(0, bytes / frameBytes * frameBytes);
}

void AudioPlayer::setLimit(qint64 frame) {
    m_limit = frame < 0 ? -1 : frame;
    pump();
}

qint64 AudioPlayer::framesIn(qint64 usecs, int sampleRate) {
    if (usecs <= 0 || sampleRate <= 0)
        return 0;
    return (usecs * sampleRate + 999999) / 1000000;
}

qint64 AudioPlayer::playedFrames() const {
    if (!m_sink)
        return 0;
    // What the sink has consumed, never ahead of what was written to it.
    const qint64 processed = framesIn(m_sink->processedUSecs(), m_format.sampleRate());
    const qint64 written = m_writtenBytes / qMax(1, m_format.bytesPerFrame());
    return qBound<qint64>(0, processed, written);
}

void AudioPlayer::pause() {
    if (!m_sink || m_paused)
        return;
    m_paused = true;
    m_sink->suspend();
}

void AudioPlayer::resume() {
    if (!m_sink || !m_paused)
        return;
    m_paused = false;
    m_sink->resume();
    pump();
}

// Compiled as part of this file, not on its own; see omareader.pro.
#include "moc_audioplayer.cpp"
