#pragma once

#include <QString>
#include <functional>
#include <memory>

// The one place a reading of the screen may write: a directory of its own in
// memory ($XDG_RUNTIME_DIR), readable only by the user, which goes with the
// reading. The voice is a program that takes and leaves files, so what the
// screen said has to pass through some; these never reach a disk.
//
// Holding a session also holds the lock that keeps two readings from running
// at once, so any directory found when one starts was abandoned by a crash
// and is cleared.
class ScreenSession {
public:
    enum Problem {
        None,
        // $XDG_RUNTIME_DIR isn't there, isn't the user's alone or isn't in
        // memory. There is no second choice: nothing else is as private.
        NoPrivateDirectory,
        AlreadyReading,
    };

    // runtimeDirectory is for tests; empty means $XDG_RUNTIME_DIR.
    static std::unique_ptr<ScreenSession> open(Problem *problem, const QString &runtimeDirectory = {});
    ~ScreenSession();
    ScreenSession(const ScreenSession &) = delete;
    ScreenSession &operator=(const ScreenSession &) = delete;

    QString directory() const { return m_directory; }
    // Removes the directory and all in it; done again when this goes.
    void clear();

    // Whether a directory is fit to hold one: the user's, closed to everyone
    // else, a real directory rather than a link, and kept in memory.
    static bool isPrivate(const QString &directory);

    // Runs the reading in a process of its own and returns its exit status,
    // or Crashed when a signal ended it. However it ends, crashes and kills included, every process it left
    // behind (a frozen screen, a picker, the voice) is ended before this
    // returns. It has to be called before the process has other threads.
    static constexpr int Crashed = -1;
    static int guard(const std::function<int()> &reading);

private:
    ScreenSession() = default;
    QString m_directory;
    int m_lock = -1;
};

namespace ScreenProcess {
// For QProcess::setChildProcessModifier: the program is ended when this
// process dies, however it dies. With ownGroup it leads a process group, so
// it can be ended together with what it started.
std::function<void()> tied(bool ownGroup = false);
}
