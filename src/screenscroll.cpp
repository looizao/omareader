#include "screenscroll.h"

#include <cmath>
#include <cstring>

namespace {
// Between two looks at a page that is coming to rest.
constexpr int LookMs = 45;
// An app that hasn't moved by now isn't going to.
constexpr int StartMs = 260;
// A long turn isn't over before this.
constexpr int LongMs = 700;
// Something on it keeps moving, such as a video: it is taken as it is.
constexpr int RestMs = 1200;
// For an app that adds to its end when it gets there.
constexpr int AgainMs = 400;
// The most turns to look for the top, or for where it was found, and the
// longest of them in notches.
constexpr int MostTurns = 40;
constexpr int LongTurn = 160;
// The page isn't kept from being read for longer than this to put it back.
constexpr int ReturnMs = 12000;
constexpr int Unknown = -1;

bool identical(const QImage &a, const QImage &b, int hiddenRows) {
    if (a.isNull() || a.size() != b.size() || a.format() != b.format())
        return false;
    for (int y = 0; y < a.height() - hiddenRows; ++y)
        if (std::memcmp(a.constScanLine(y), b.constScanLine(y), size_t(a.width()) * size_t(a.depth() / 8)) != 0)
            return false;
    return true;
}
}

ScreenScroll::ScreenScroll(ScreenPlace *place, QObject *parent) : QObject(parent), m_place(place) {
    m_wait.setSingleShot(true);
}

double ScreenScroll::screens() const {
    const int height = area().height();
    return height > 0 ? double(m_stitcher.position() + height) / height : 0;
}

void ScreenScroll::start(int hiddenRows, int showing, const Limits &limits) {
    clear();
    m_limits = limits;
    m_hidden = hiddenRows;
    m_showing = showing;
    m_stitcher = ScreenStitcher(hiddenRows);
    m_direction = m_step = 1;
    m_notch = m_ahead = m_tries = m_lost = m_restMs = 0;
    m_home = -1;
    m_fromTop = m_restored = m_asked = m_ending = m_plainEnd = false;
    m_clock.start();
    rest([this](const QImage &picture) {
        m_initial = picture;
        probe();
    });
}

void ScreenScroll::cancel() {
    ++m_run;
    m_wait.stop();
    m_wait.disconnect(this);
}

void ScreenScroll::clear() {
    cancel();
    m_stitcher = ScreenStitcher();
    m_initial = m_latest = m_before = m_moving = {};
}

void ScreenScroll::readNow() { m_asked = true; }

void ScreenScroll::turn(int notches, const Then &then) {
    m_before = m_latest;
    // An app glides over a long way, and can stand still for a moment in it.
    m_restMs = std::abs(notches) > 12 ? LongMs : 0;
    m_place->turn(notches * m_direction, [this, run = m_run, then](bool turned) {
        if (run != m_run)
            return;
        if (turned)
            rest(then);
        else if (m_ending)
            done();
        else
            end(Stopped);
    });
}

void ScreenScroll::rest(const Then &then) {
    m_moving = {};
    m_resting.start();
    look(then);
}

void ScreenScroll::look(const Then &then) {
    m_wait.disconnect(this);
    connect(&m_wait, &QTimer::timeout, this, [this, then] {
        m_place->grab([this, run = m_run, then](const QImage &picture) {
            if (run != m_run)
                return;
            if (picture.isNull()) {
                cancel();
                emit failed();
                return;
            }
            const bool started = m_resting.elapsed() >= StartMs / m_hurry;
            // At rest too when only a part of it goes on moving, such as a
            // caret or a video.
            const bool still = identical(picture, m_moving, m_hidden)
                               || (started && !m_moving.isNull()
                                   && ScreenStitcher::between(m_moving, picture, m_hidden).kind == ScreenStitcher::Move::None);
            // It may not have begun to move yet.
            const bool waiting = !started && !m_before.isNull() && identical(picture, m_before, m_hidden);
            m_moving = picture;
            if ((!still || waiting || m_resting.elapsed() < m_restMs / m_hurry) && m_resting.elapsed() < RestMs / m_hurry) {
                look(then);
                return;
            }
            m_latest = picture;
            then(picture);
        });
    });
    m_wait.start(LookMs / m_hurry);
}

// One notch, to learn which way is down and how far a notch goes.
void ScreenScroll::probe() {
    turn(1, [this](const QImage &picture) {
        const auto move = ScreenStitcher::between(m_initial, picture, m_hidden);
        if (move.kind == ScreenStitcher::Move::By) {
            // Turned the other way round, as some are used to.
            m_direction = move.rows > 0 ? 1 : -1;
            m_notch = std::abs(move.rows);
            climb();
            return;
        }
        if (move.kind == ScreenStitcher::Move::Unknown && !identical(m_initial, picture, m_hidden)) {
            end(Lost);
            return;
        }
        // At its end already, or it doesn't scroll at all.
        turn(-1, [this](const QImage &back) {
            const auto other = ScreenStitcher::between(m_initial, back, m_hidden);
            if (other.kind == ScreenStitcher::Move::By) {
                m_direction = other.rows < 0 ? 1 : -1;
                m_notch = std::abs(other.rows);
                climb();
            } else {
                end(other.kind == ScreenStitcher::Move::None || identical(m_initial, back, m_hidden) ? Unmoved : Lost);
            }
        });
    });
}

void ScreenScroll::climb() {
    if (m_asked || m_tries >= MostTurns || m_clock.elapsed() > m_limits.ms / 2) {
        m_tries = 0;
        descend();
        return;
    }
    const int notches = qMin(20 << qMin(m_tries, 3), LongTurn);
    ++m_tries;
    turn(-notches, [this](const QImage &picture) {
        if (!identical(picture, m_before, m_hidden)
            && ScreenStitcher::between(m_before, picture, m_hidden).kind != ScreenStitcher::Move::None) {
            climb();
            return;
        }
        m_fromTop = true;
        m_tries = 0;
        descend();
    });
}

void ScreenScroll::descend() {
    if (m_stitcher.joined() == 0 && m_stitcher.position() == 0 && m_ahead == 0)
        onPicture(m_latest);
    if (m_asked) {
        end(Asked);
        return;
    }
    if (screens() >= m_limits.screens || m_clock.elapsed() > m_limits.ms || page().bytes() > m_limits.bytes) {
        end(Limit);
        return;
    }
    // Enough stays in sight to find it by, and what was at the edge is seen
    // again further in.
    int height = qMin(m_stitcher.area().bottom() + 1, m_latest.height() - m_hidden) - m_stitcher.area().top();
    if (m_stitcher.joined() == 0 && m_showing > 0)
        height = qMin(height, m_showing);
    m_step = qMax(1, int(height * (m_stitcher.joined() ? 0.6 : 0.4) / m_notch));
    m_ahead = m_step;
    turn(m_step, [this](const QImage &picture) { onPicture(picture); });
}

void ScreenScroll::onPicture(const QImage &picture) {
    switch (m_stitcher.add(picture)) {
    case ScreenStitcher::First:
    case ScreenStitcher::Joined: {
        if (m_home < 0) {
            const auto move = fromStart(picture);
            if (move.kind != ScreenStitcher::Move::Unknown)
                m_home = m_stitcher.position() - move.rows;
        }
        if (m_stitcher.joined() == 0)
            return;
        m_tries = m_lost = 0;
        emit grown();
        descend();
        return;
    }
    case ScreenStitcher::Still:
        // Back at the last picture, from too far below it.
        if (m_lost > 0) {
            recover(true);
            return;
        }
        // Its end, or it is fetching more: looked at again after a while.
        if (m_tries++ < 1) {
            m_ahead = 1;
            m_wait.disconnect(this);
            connect(&m_wait, &QTimer::timeout, this, [this] {
                turn(1, [this](const QImage &again) { onPicture(again); });
            });
            m_wait.start(AgainMs / m_hurry);
            return;
        }
        end(Bottom);
        return;
    case ScreenStitcher::Uncertain:
        if (m_lost == 0 && m_stitcher.shift() == 0 && m_stitcher.joined() > 0)
            tryEnd(picture);
        else
            recover(false);
        return;
    }
}

// The last sheet of a document can have next to nothing on it, and so
// nothing to tell by how far it went. When all that came into sight is blank
// and it goes no further, there is no more of it to read all the same.
void ScreenScroll::tryEnd(const QImage &picture) {
    if (!m_stitcher.plainBelow(picture, m_ahead * m_notch + m_hidden, m_hidden)) {
        recover(false);
        return;
    }
    turn(1, [this](const QImage &further) {
        if (ScreenStitcher::between(m_before, further, m_hidden).kind == ScreenStitcher::Move::None) {
            m_plainEnd = true;
            end(Bottom);
            return;
        }
        ++m_ahead;
        recover(false);
    });
}

// Back up, closer to the last picture that joined, where more of what it
// showed is still there to go by.
void ScreenScroll::recover(bool still) {
    if (++m_lost > 8 || m_asked) {
        end(m_asked ? Asked : Lost);
        return;
    }
    // Not below it any more: the turn that got lost was cut short by the
    // page's end.
    const bool above = m_stitcher.shift() < 0 || still;
    const int back = above ? -1 : m_ahead - m_ahead / 2;
    if (!above && m_ahead <= 1) {
        end(Lost);
        return;
    }
    m_ahead -= back;
    turn(-back, [this](const QImage &picture) { onPicture(picture); });
}

void ScreenScroll::end(End why) {
    m_why = why;
    m_ending = true;
    m_tries = 0;
    m_at = Unknown;
    m_returning.start();
    if (m_stitcher.position() == 0 && m_stitcher.joined() == 0 && m_stitcher.page().isEmpty())
        m_stitcher.add(why == Unmoved || m_latest.isNull() ? m_initial : m_latest);
    // The last picture may not be where the page got to, or the place is no
    // longer what it was.
    const bool trusted = why != Lost && why != Stopped;
    if (!trusted || m_hidden == 0) { // and a blank end adds nothing
        m_stitcher.finish();
        restore();
        return;
    }
    m_place->uncover([this, run = m_run] {
        if (run != m_run)
            return;
        m_place->grab([this, run](const QImage &clear) {
            if (run != m_run)
                return;
            if (m_plainEnd) {
                // Under the reader's bar too.
                if (!m_stitcher.plainBelow(clear, m_ahead * m_notch + m_hidden, 0))
                    m_why = Lost;
                m_stitcher.finish();
                restore();
                return;
            }
            const bool same = !clear.isNull()
                              && ScreenStitcher::between(m_latest, clear, m_hidden).kind == ScreenStitcher::Move::None;
            m_stitcher.finish(same ? clear : QImage());
            restore();
        });
    });
}

// How far the page is from where it was found, by the page alone once it is
// known where that is: a side panel can scroll a little of its own accord.
ScreenStitcher::Move ScreenScroll::fromStart(const QImage &picture) const {
    return ScreenStitcher::between(m_initial, picture, m_hidden, m_stitcher.joined() > 0 ? area() : QRect());
}

void ScreenScroll::restore() {
    if (m_why == Stopped || m_notch == 0) {
        m_restored = m_why == Unmoved;
        done();
        return;
    }
    const auto away = fromStart(m_latest);
    // A hair of tolerance, or halfway between two notches it would go to and
    // fro.
    const int off = std::abs(away.rows) * 20 <= m_notch * 11 ? 0 : int(std::lround(double(away.rows) / m_notch));
    if (away.kind == ScreenStitcher::Move::None || (away.kind == ScreenStitcher::Move::By && off == 0)) {
        // Less than a notch away is as near as a wheel gets.
        m_restored = true;
        done();
        return;
    }
    const auto again = [this](const QImage &) { restore(); };
    if (++m_tries > 2 * MostTurns || m_returning.elapsed() > ReturnMs) {
        done();
        return;
    }
    if (away.kind == ScreenStitcher::Move::By) {
        turn(-off, again);
        return;
    }
    const int step = qMax(1, int(qMin(m_stitcher.area().height(), m_latest.height() - m_hidden) * 0.6 / m_notch));
    if (m_home < 0) {
        // It was further down than the page was taken to.
        turn(step, again);
        return;
    }
    // In one go, which not every app follows all the way. Then it is lost on
    // the way, and found again from the top, from where it is known how far
    // down it was.
    if (m_at == Unknown && m_tries == 1 && m_stitcher.position() > m_home) {
        turn(-int(std::lround(double(m_stitcher.position() - m_home) / m_notch)), again);
    } else if (m_at == Unknown) {
        turn(-LongTurn, [this](const QImage &picture) {
            if (ScreenStitcher::between(m_before, picture, m_hidden).kind == ScreenStitcher::Move::None)
                m_at = 0;
            restore();
        });
    } else if (m_at < m_home) {
        turn(step, [this](const QImage &picture) {
            const auto move = ScreenStitcher::between(m_before, picture, m_hidden);
            if (move.kind == ScreenStitcher::Move::By && move.rows > 0) {
                m_at += move.rows;
                restore();
            } else {
                done();
            }
        });
    } else {
        done();
    }
}

void ScreenScroll::done() {
    cancel();
    m_initial = m_latest = m_before = m_moving = {};
    emit finished(m_why);
}

// Compiled as part of this file, not on its own; see omareader.pro.
#include "moc_screenscroll.cpp"
