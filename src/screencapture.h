#pragma once

#include <QImage>
#include <QObject>
#include <QProcess>
#include <QRect>
#include <QString>
#include <QTimer>

// Lets the user pick a part of the screen and takes one picture of it, with
// the tools Omarchy's own screenshots use: omarchy-capture-region freezes
// the screen and picks, and grim takes the picture while it is frozen. The
// picture comes back through a pipe; nothing is saved or copied.
//
// The freeze is a program that would outlive the picker, so it belongs to
// this object, which ends it as soon as the picture is taken, and on every
// other way out.
class ScreenCapture : public QObject {
    Q_OBJECT

public:
    struct Tools {
        // Omarchy's picker, or, without it, plain slurp, which picks a
        // region over the live screen.
        QString picker;
        bool freezes = false;
        QString grim;
        // The packages to install when something is missing; empty when it
        // can pick and capture.
        QStringList missing;
        static Tools find();
    };

    explicit ScreenCapture(QObject *parent = nullptr);
    ~ScreenCapture() override;

    // Ends in picked(), cancelled() or failed().
    void pick(const Tools &tools);
    // Takes the picture of one output, whole and at its own resolution, and
    // lets the screen go. Ends in captured() or failed().
    void capture(const Tools &tools, const QString &output);
    // Ends the picker, the freeze and the capture, whichever are running.
    void release();

signals:
    void picked(const QRect &region);
    void cancelled();
    void captured(const QImage &picture);
    void failed();

private:
    QProcess m_picker;
    QProcess m_grim;
    QTimer m_timeout;
    // The picker's process group, which the freeze stays in.
    qint64 m_group = 0;
    bool m_releasing = false;
};
