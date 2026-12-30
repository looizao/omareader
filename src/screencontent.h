#pragma once

#include "screentext.h"

#include <QList>
#include <QString>

// What a page is about, picked out of everything recognised in its window:
// its title and its text, without the browser's tabs and address, an
// editor's menus and rulers, the site's menus, the panels beside the text,
// the captions and boxes the text runs around, and what follows its end.
//
// It goes by how the page is laid out: where most of its sentences are is
// the text, and the rest is judged by where it is next to them. It would
// rather read something too many than leave out some of the text: a page it
// can't make sense of comes back as it was.
class ScreenContent {
public:
    // The title of the page or document in a window's title, without the
    // names of the site and the program. Empty when it is only a file's
    // name or an address.
    struct Title {
        QString text;     // "The harbour gets a new crane"
        bool document = false; // an editor's: all of the text is the user's
        bool browser = false;
    };
    static Title title(const QString &window);

    // The words of the page's content, in reading order. When its title
    // isn't written in it, that comes first, with nowhere to be shown.
    // framed is whether the browser's own bars can be among them, as in all
    // of a window, and not when only what scrolls in it was taken.
    static QList<RecognisedWord> pick(const QList<RecognisedWord> &words, const Title &title, bool framed = true);
};
