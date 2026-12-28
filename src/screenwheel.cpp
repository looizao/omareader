#include "screenwheel.h"

#include "wlr-virtual-pointer.h"

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QScreen>
#include <cstring>
#include <cstdlib>
#include <wayland-client.h>

namespace {
QNativeInterface::QWaylandApplication *wayland() {
    return qGuiApp ? qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>() : nullptr;
}

wl_display *display() { return wayland() ? wayland()->display() : nullptr; }

uint32_t now() {
    static QElapsedTimer clock = [] {
        QElapsedTimer timer;
        timer.start();
        return timer;
    }();
    return uint32_t(clock.elapsed());
}

// What a wheel sends for one notch: 15 units, by long custom.
constexpr int NotchUnits = 15;
}

std::unique_ptr<ScreenWheel> ScreenWheel::create(QScreen *screen) {
    wl_display *connection = display();
    auto *native = screen ? screen->nativeInterface<QNativeInterface::QWaylandScreen>() : nullptr;
    if (!connection || !native)
        return nullptr;
    std::unique_ptr<ScreenWheel> wheel(new ScreenWheel);
    wheel->m_screen = screen;
    // Asked for on a queue of its own, so waiting for the answer runs none of
    // Qt's handlers.
    wl_event_queue *queue = wl_display_create_queue(connection);
    auto *wrapper = static_cast<wl_display *>(wl_proxy_create_wrapper(connection));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(wrapper), queue);
    wheel->m_registry = wl_display_get_registry(wrapper);
    wl_proxy_wrapper_destroy(wrapper);
    static const wl_registry_listener listener{
        [](void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t version) {
            auto *self = static_cast<ScreenWheel *>(data);
            if (std::strcmp(interface, zwlr_virtual_pointer_manager_v1_interface.name) == 0 && version >= 2)
                self->m_manager = static_cast<zwlr_virtual_pointer_manager_v1 *>(
                    wl_registry_bind(registry, name, &zwlr_virtual_pointer_manager_v1_interface, 2));
        },
        [](void *, wl_registry *, uint32_t) {}};
    wl_registry_add_listener(wheel->m_registry, &listener, wheel.get());
    wl_display_roundtrip_queue(connection, queue);
    if (wheel->m_manager)
        wheel->m_pointer = zwlr_virtual_pointer_manager_v1_create_virtual_pointer_with_output(
            wheel->m_manager, wayland()->seat(), native->output());
    // Nothing made here is told anything further, but what is left has to be
    // on a queue that stays.
    for (void *proxy : {static_cast<void *>(wheel->m_registry), static_cast<void *>(wheel->m_manager),
                        static_cast<void *>(wheel->m_pointer)})
        if (proxy)
            wl_proxy_set_queue(static_cast<wl_proxy *>(proxy), nullptr);
    wl_event_queue_destroy(queue);
    return wheel->m_pointer ? std::move(wheel) : nullptr;
}

ScreenWheel::~ScreenWheel() {
    if (m_pointer)
        zwlr_virtual_pointer_v1_destroy(m_pointer);
    if (m_manager)
        zwlr_virtual_pointer_manager_v1_destroy(m_manager);
    if (m_registry)
        wl_registry_destroy(m_registry);
    if (wl_display *connection = display())
        wl_display_flush(connection);
}

void ScreenWheel::point(const QPointF &place) {
    // In sixteenths, as the protocol takes whole numbers out of an extent.
    const QSize size = m_screen->geometry().size() * 16;
    zwlr_virtual_pointer_v1_motion_absolute(m_pointer, now(), uint32_t(qBound(0.0, place.x() * 16, size.width() - 1.0)),
                                            uint32_t(qBound(0.0, place.y() * 16, size.height() - 1.0)),
                                            uint32_t(size.width()), uint32_t(size.height()));
    zwlr_virtual_pointer_v1_frame(m_pointer);
}

void ScreenWheel::turn(int notches) {
    const int way = notches < 0 ? -1 : 1;
    for (int i = 0; i < std::abs(notches); ++i) {
        zwlr_virtual_pointer_v1_axis_source(m_pointer, WL_POINTER_AXIS_SOURCE_WHEEL);
        zwlr_virtual_pointer_v1_axis_discrete(m_pointer, now(), WL_POINTER_AXIS_VERTICAL_SCROLL,
                                              wl_fixed_from_int(way * NotchUnits), way);
        zwlr_virtual_pointer_v1_frame(m_pointer);
    }
}

void ScreenWheel::settle() {
    wl_display *connection = display();
    if (!connection)
        return;
    wl_event_queue *queue = wl_display_create_queue(connection);
    wl_display_roundtrip_queue(connection, queue);
    wl_event_queue_destroy(queue);
}
