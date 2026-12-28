#include "screencapture.h"

#include "screensession.h"
#include "screentext.h"

#include <QStandardPaths>
#include <csignal>

ScreenCapture::Tools ScreenCapture::Tools::find() {
    Tools tools;
    tools.grim = QStandardPaths::findExecutable("grim");
    const QString slurp = QStandardPaths::findExecutable("slurp");
    const QString omarchy = QStandardPaths::findExecutable("omarchy-capture-region");
    // Omarchy's picker is a script around these two.
    tools.freezes = !omarchy.isEmpty() && !slurp.isEmpty() && !QStandardPaths::findExecutable("hyprpicker").isEmpty();
    tools.picker = tools.freezes ? omarchy : slurp;
    if (tools.grim.isEmpty())
        tools.missing << "grim";
    if (slurp.isEmpty())
        tools.missing << "slurp";
    return tools;
}

ScreenCapture::ScreenCapture(QObject *parent) : QObject(parent) {
    for (QProcess *process : {&m_picker, &m_grim})
        process->setStandardErrorFile(QProcess::nullDevice());
    // slurp takes windows to offer from its input, and waits for the end of it.
    m_picker.setStandardInputFile(QProcess::nullDevice());
    connect(&m_picker, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (m_releasing)
            return;
        // The picked geometry is on the last line; before it Omarchy's
        // picker prints the freeze's process, which its group covers.
        const QString output = QString::fromUtf8(m_picker.readAllStandardOutput()).trimmed();
        const QRect region = ScreenGeometry::parse(output.section('\n', -1));
        if (status == QProcess::NormalExit && code == 0 && region.isValid()) {
            emit picked(region);
            return;
        }
        release();
        // The picker exits 1 when it is dismissed; anything else is a fault.
        if (status == QProcess::NormalExit && code == 1)
            emit cancelled();
        else
            emit failed();
    });
    connect(&m_grim, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        if (m_releasing)
            return;
        m_timeout.stop();
        const QImage picture = status == QProcess::NormalExit && code == 0
                                   ? QImage::fromData(m_grim.readAllStandardOutput(), "PPM")
                                   : QImage();
        release();
        if (picture.isNull())
            emit failed();
        else
            emit captured(picture);
    });
    for (QProcess *process : {&m_picker, &m_grim})
        connect(process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error != QProcess::FailedToStart || m_releasing)
                return;
            release();
            emit failed();
        });
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(5000);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        release();
        emit failed();
    });
}

ScreenCapture::~ScreenCapture() { release(); }

void ScreenCapture::pick(const Tools &tools) {
    release();
    m_picker.setChildProcessModifier(ScreenProcess::tied(true));
    m_picker.start(tools.picker, tools.freezes ? QStringList{"smart", "--keep-freeze"} : QStringList{});
    m_group = m_picker.processId();
}

void ScreenCapture::capture(const Tools &tools, const QString &output) {
    m_grim.setChildProcessModifier(ScreenProcess::tied());
    m_timeout.start();
    m_grim.start(tools.grim, {"-o", output, "-t", "ppm", "-"});
}

void ScreenCapture::release() {
    if (m_releasing)
        return;
    m_releasing = true;
    m_timeout.stop();
    if (m_group > 0)
        ::kill(-pid_t(m_group), SIGKILL);
    m_group = 0;
    for (QProcess *process : {&m_picker, &m_grim}) {
        if (process->state() == QProcess::NotRunning)
            continue;
        process->kill();
        process->waitForFinished(1000);
    }
    m_releasing = false;
}

// Compiled as part of this file, not on its own; see omareader.pro.
#include "moc_screencapture.cpp"
