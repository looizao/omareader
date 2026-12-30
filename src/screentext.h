#pragma once

#include "book.h"

#include <QByteArray>
#include <QImage>
#include <QList>
#include <QRect>
#include <QRectF>
#include <QString>
#include <memory>

// Where things on a frozen screen are: between the compositor's logical
// coordinates, which the picker and the window use, and the pixels of the
// captured image, which the recogniser uses. The image is of a whole output,
// upright and at its own resolution, so its size against the output's says
// everything about scale and rotation.
namespace ScreenGeometry {
enum { Nowhere = -1, Several = -2 };
// The picker's "X,Y WxH"; an invalid rectangle when it isn't one.
QRect parse(const QString &geometry);
// Which of the outputs (in logical coordinates) the region is on: its index,
// Several when it spans more than one, or Nowhere. A pixel of overlap is a
// rounding of a fractional scale, not a second output.
int outputFor(const QRect &region, const QList<QRect> &outputs);
// The pixels of an output's image that a region of it covers, whole pixels
// that hold all of it.
QRect toPixels(const QRect &region, const QRect &output, const QSize &image);
// Pixels of the image as logical coordinates from the output's top left.
QRectF toLogical(const QRectF &pixels, const QRect &output, const QSize &image);
}

// A word as Tesseract found it, in the pixels of the image it was given.
struct RecognisedWord {
    QString text;
    QRectF box;
    double confidence = 0;
    // Tesseract's block, paragraph and line numbers, together naming a line.
    int block = 0;
    int paragraph = 0;
    int line = 0;
    // Its line carries on the sentence of the one before, over a gap such as
    // the end of a page.
    bool continues = false;
};

// The text recognised in a picture of the screen: a Book in memory, which
// the narrator reads like any other, and where each of its characters is in
// the picture. Nothing here is ever written down.
class ScreenText {
public:
    // The picture made easy to recognise: grey, dark on light, and enlarged
    // to about the size Tesseract reads best, as an uncompressed image it
    // can take on its standard input.
    struct Prepared {
        QByteArray image;
        double scale = 1;
        // Page added on every side, in the enlarged picture's pixels.
        int margin = 0;
        // Whether it is a few lines in one column, of which Tesseract can miss
        // some unless it is told so (--psm 6). With more there it works the
        // layout out itself: told it is one column, it leaves out a heading
        // much larger than the text.
        bool singleColumn = true;
    };
    // pixelRatio is the output's scale: how large its text is drawn.
    static Prepared prepare(const QImage &picture, double pixelRatio);
    static QStringList arguments(const QString &languages, const Prepared &prepared);

    // Tesseract's TSV, with the boxes brought back to the picture's pixels.
    static QList<RecognisedWord> parse(const QByteArray &tsv, const Prepared &prepared);
    static ScreenText fromWords(QList<RecognisedWord> words);
    // The pieces a page was recognised in as one, numbered anew. A paragraph
    // cut between two of its lines is one again.
    static QList<RecognisedWord> joined(const QList<QList<RecognisedWord>> &pieces);
    // A scrolled page without what its sheets repeat: a header or footer
    // that comes back at even distances is kept once, a page number not at
    // all, and a sentence that runs over the end of a sheet goes on after it.
    static QList<RecognisedWord> withoutSheets(QList<RecognisedWord> words, double pixelRatio);

    std::shared_ptr<const Book> book() const { return m_book; }
    bool isEmpty() const { return !m_book || m_book->wordCount() == 0; }
    // The boxes of what [start, end) of a paragraph is read from: more than
    // one when a word is split across lines.
    QList<QRectF> wordBoxes(int paragraph, int start, int end) const;
    // The same as one box for each line, as tall as the line.
    QList<QRectF> lineBoxes(int paragraph, int start, int end) const;

private:
    // A piece of a paragraph's text and where it is in the picture.
    struct Piece {
        int start = 0;
        int end = 0;
        QRectF box;
        int line = 0; // index into m_lines
    };
    std::shared_ptr<const Book> m_book;
    QList<QList<Piece>> m_pieces; // by paragraph, in order
    QList<QRectF> m_lines;
};
