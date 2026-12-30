QT += core gui gui-private qml quick quickcontrols2 dbus multimedia concurrent network

CONFIG += c++17 release

# makepkg's hardening flags (full RELRO, fortify, stack protection) when set.
QMAKE_CXXFLAGS += $$(CXXFLAGS)
QMAKE_LFLAGS += $$(LDFLAGS)
TARGET = omareader
TEMPLATE = app

# VERSION is the one place the version lives; bin/release bumps it. It goes
# into a generated header only main.cpp includes rather than onto every
# compile line, so a release rebuilds one file and the compiler cache in CI
# keeps the rest.
APP_VERSION = $$cat($$PWD/VERSION)
VERSION_HEADER = "$${LITERAL_HASH}pragma once"
VERSION_HEADER += "$${LITERAL_HASH}define OMAREADER_VERSION \"$$APP_VERSION\""
write_file($$OUT_PWD/version.h, VERSION_HEADER)
INCLUDEPATH += $$OUT_PWD

HEADERS += \
    src/annotations.h \
    src/article.h \
    src/audiocache.h \
    src/audioplayer.h \
    src/book.h \
    src/bookloader.h \
    src/catalogs.h \
    src/cli.h \
    src/dialogue.h \
    src/dictionary.h \
    src/exporter.h \
    src/filepicker.h \
    src/highlight.h \
    src/httpserver.h \
    src/kokoro.h \
    src/language.h \
    src/library.h \
    src/narrator.h \
    src/ocr.h \
    src/opds.h \
    src/portalfilepicker.h \
    src/preprocessserver.h \
    src/progresssync.h \
    src/pronunciation.h \
    src/qwen.h \
    src/reader.h \
    src/remoteserver.h \
    src/remotesynthesizer.h \
    src/rsvp.h \
    src/screenapp.h \
    src/screencapture.h \
    src/screenimage.h \
    src/screenpage.h \
    src/screenreader.h \
    src/screenrecogniser.h \
    src/screenscroll.h \
    src/screensession.h \
    src/screencontent.h \
    src/screentext.h \
    src/screenwheel.h \
    src/secrets.h \
    src/speech.h \
    src/stats.h \
    src/synthesizer.h \
    src/theme.h \
    src/titleagent.h \
    src/tokenstore.h \
    src/translator.h \
    src/voicesettings.h \
    src/webimport.h \
    src/webreader.h

SOURCES += \
    src/main.cpp \
    src/annotations.cpp \
    src/article.cpp \
    src/audiocache.cpp \
    src/audioplayer.cpp \
    src/book.cpp \
    src/bookloader.cpp \
    src/catalogs.cpp \
    src/cli.cpp \
    src/dialogue.cpp \
    src/dictionary.cpp \
    src/exporter.cpp \
    src/highlight.cpp \
    src/httpserver.cpp \
    src/kokoro.cpp \
    src/language.cpp \
    src/library.cpp \
    src/narrator.cpp \
    src/ocr.cpp \
    src/opds.cpp \
    src/portalfilepicker.cpp \
    src/preprocessserver.cpp \
    src/progresssync.cpp \
    src/pronunciation.cpp \
    src/qwen.cpp \
    src/reader.cpp \
    src/remoteserver.cpp \
    src/remotesynthesizer.cpp \
    src/rsvp.cpp \
    src/screenapp.cpp \
    src/screencapture.cpp \
    src/screenimage.cpp \
    src/screenpage.cpp \
    src/screenreader.cpp \
    src/screenrecogniser.cpp \
    src/screenscroll.cpp \
    src/screensession.cpp \
    src/screencontent.cpp \
    src/screentext.cpp \
    src/screenwheel.cpp \
    src/speech.cpp \
    src/stats.cpp \
    src/synthesizer.cpp \
    src/theme.cpp \
    src/titleagent.cpp \
    src/tokenstore.cpp \
    src/translator.cpp \
    src/voicesettings.cpp \
    src/webimport.cpp \
    src/webreader.cpp

# Each source file ends by including its header's moc output
# (#include "moc_reader.cpp"), which qmake then leaves out of the build as a
# file of its own. Compiled alone, every one of them would read the same Qt
# headers again for a few lines of code.

RESOURCES += src/resources.qrc

# zlib inflates compressed dictionaries (dictzip and gzip).
LIBS += -lz

# The keyring (Secret Service) keeps OPDS catalogues' addresses, which carry
# their keys.
CONFIG += link_pkgconfig
PKGCONFIG += libsecret-1

# Opus keeps the audio of sentences already heard small on disk.
PKGCONFIG += opus

include(src/protocols/protocols.pri)
