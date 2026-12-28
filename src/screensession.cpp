#include "screensession.h"

#include <QDir>
#include <QFile>

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <fcntl.h>
#include <linux/magic.h>
#include <sys/file.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
const char *Prefix = "omareader-screen-";
}

bool ScreenSession::isPrivate(const QString &directory) {
    if (!directory.startsWith('/'))
        return false;
    const int fd = ::open(QFile::encodeName(directory).constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return false;
    struct stat info {};
    struct statfs system {};
    const bool ok = ::fstat(fd, &info) == 0 && ::fstatfs(fd, &system) == 0 && info.st_uid == ::geteuid()
                    && (info.st_mode & 077) == 0
                    && (system.f_type == TMPFS_MAGIC || system.f_type == RAMFS_MAGIC);
    ::close(fd);
    return ok;
}

std::unique_ptr<ScreenSession> ScreenSession::open(Problem *problem, const QString &runtimeDirectory) {
    *problem = NoPrivateDirectory;
    const QString runtime = runtimeDirectory.isEmpty() ? qEnvironmentVariable("XDG_RUNTIME_DIR") : runtimeDirectory;
    if (!isPrivate(runtime))
        return nullptr;

    std::unique_ptr<ScreenSession> session(new ScreenSession);
    // The lock is held by the open file, which programs started from here
    // don't inherit, so it is free as soon as this process and its guard are
    // gone, whatever happened to them.
    const QByteArray lock = QFile::encodeName(runtime + "/omareader-screen.lock");
    session->m_lock = ::open(lock.constData(), O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (session->m_lock < 0)
        return nullptr;
    if (::flock(session->m_lock, LOCK_EX | LOCK_NB) != 0) {
        *problem = AlreadyReading;
        return nullptr;
    }

    // Nobody else is reading, so these were left by a reading that was cut
    // short. Only real directories of the user's own by this name are taken.
    const QFileInfoList left = QDir(runtime).entryInfoList({QString(Prefix) + "*"},
                                                           QDir::Dirs | QDir::NoSymLinks | QDir::NoDotAndDotDot | QDir::Hidden);
    for (const QFileInfo &entry : left)
        if (entry.ownerId() == ::geteuid())
            QDir(entry.absoluteFilePath()).removeRecursively();

    QByteArray path = QFile::encodeName(runtime + "/" + Prefix + "XXXXXX");
    if (!::mkdtemp(path.data())) // made readable only by the user
        return nullptr;
    session->m_directory = QFile::decodeName(path);
    *problem = None;
    return session;
}

void ScreenSession::clear() {
    if (!m_directory.isEmpty())
        QDir(m_directory).removeRecursively();
}

ScreenSession::~ScreenSession() {
    clear();
    if (m_lock >= 0)
        ::close(m_lock);
}

namespace {
volatile pid_t guarded = 0;

void passOn(int) {
    if (guarded > 0)
        ::kill(guarded, SIGTERM);
}

// Ends everything this process has inherited, over and over, since ending
// one process hands over the ones it had started.
void endOrphans() {
    const QString list = QString("/proc/self/task/%1/children").arg(::getpid());
    for (int round = 0; round < 200; ++round) {
        QFile children(list);
        if (children.open(QIODevice::ReadOnly))
            for (const QByteArray &pid : children.readAll().split(' '))
                if (pid.trimmed().toInt() > 1)
                    ::kill(pid.trimmed().toInt(), SIGKILL);
        pid_t reaped;
        while ((reaped = ::waitpid(-1, nullptr, WNOHANG)) > 0) {}
        if (reaped < 0 && errno == ECHILD)
            return;
        ::usleep(5000);
    }
}
}

int ScreenSession::guard(const std::function<int()> &reading) {
    // A crash would otherwise leave a core dump on disk with the text in it.
    const struct rlimit none {0, 0};
    ::setrlimit(RLIMIT_CORE, &none);
    // Whatever the reading leaves behind becomes this process's to end.
    ::prctl(PR_SET_CHILD_SUBREAPER, 1);

    const pid_t parent = ::getpid();
    const pid_t child = ::fork();
    if (child < 0)
        return 1;
    if (child == 0) {
        // Killing the guard ends the reading too, tidily.
        ::prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (::getppid() != parent)
            ::_exit(1);
        const int status = reading();
        ::fflush(nullptr);
        ::_exit(status);
    }
    guarded = child;
    struct sigaction pass {};
    pass.sa_handler = passOn;
    for (const int signal : {SIGTERM, SIGINT, SIGHUP})
        ::sigaction(signal, &pass, nullptr);

    int status = 0;
    for (;;) {
        int ended = 0;
        const pid_t pid = ::waitpid(-1, &ended, 0);
        if (pid == child) {
            status = ended;
            break;
        }
        if (pid < 0 && errno != EINTR)
            break;
    }
    guarded = 0;
    endOrphans();
    return WIFEXITED(status) ? WEXITSTATUS(status) : Crashed;
}

std::function<void()> ScreenProcess::tied(bool ownGroup) {
    const pid_t parent = ::getpid();
    return [parent, ownGroup] {
        if (ownGroup)
            ::setpgid(0, 0);
        ::prctl(PR_SET_PDEATHSIG, SIGKILL);
        if (::getppid() != parent)
            ::_exit(1);
    };
}
