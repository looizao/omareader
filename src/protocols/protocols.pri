# Wayland protocols the app speaks itself, turned into C by wayland-scanner.
PKGCONFIG += wayland-client

WAYLAND_PROTOCOLS = $$PWD/wlr-virtual-pointer-unstable-v1.xml

wayland_header.input = WAYLAND_PROTOCOLS
wayland_header.output = wlr-virtual-pointer.h
wayland_header.commands = wayland-scanner client-header ${QMAKE_FILE_IN} ${QMAKE_FILE_OUT}
wayland_header.variable_out = HEADERS
wayland_header.CONFIG += no_link target_predeps

wayland_code.input = WAYLAND_PROTOCOLS
wayland_code.output = wlr-virtual-pointer-protocol.c
wayland_code.commands = wayland-scanner private-code ${QMAKE_FILE_IN} ${QMAKE_FILE_OUT}
wayland_code.variable_out = SOURCES

QMAKE_EXTRA_COMPILERS += wayland_header wayland_code
