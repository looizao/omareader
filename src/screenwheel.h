#pragma once

#include <QPointF>
#include <memory>

class QScreen;
struct wl_registry;
struct zwlr_virtual_pointer_manager_v1;
struct zwlr_virtual_pointer_v1;

// A mouse wheel of the reader's own, to scroll the app it reads with. It can
// move the pointer and turn the wheel, and that is all it can do: there is
// deliberately no button and no key here, so whatever is under the pointer
// is never clicked or typed into.
//
// It speaks on Qt's own connection to the compositor, so what it sends and
// what Qt's windows send (such as which of their areas take the mouse)
// arrive in the order they were sent.
class ScreenWheel {
public:
    // Null when the compositor has no virtual pointers, or isn't Wayland.
    static std::unique_ptr<ScreenWheel> create(QScreen *screen);
    ~ScreenWheel();
    ScreenWheel(const ScreenWheel &) = delete;
    ScreenWheel &operator=(const ScreenWheel &) = delete;

    // Puts the pointer at a place on the output, in its logical coordinates.
    void point(const QPointF &place);
    // Turns the wheel this many notches, down when positive.
    void turn(int notches);
    // Waits until the compositor has taken in everything sent so far.
    static void settle();

private:
    ScreenWheel() = default;
    QScreen *m_screen = nullptr;
    wl_registry *m_registry = nullptr;
    zwlr_virtual_pointer_manager_v1 *m_manager = nullptr;
    zwlr_virtual_pointer_v1 *m_pointer = nullptr;
};
