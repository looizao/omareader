#include "screentext.h"

#include <QRegularExpression>
#include <algorithm>
#include <cmath>

QRect ScreenGeometry::parse(const QString &geometry) {
    static const QRegularExpression expression(R"(^\s*(-?\d{1,6}),(-?\d{1,6})\s+(\d{1,6})x(\d{1,6})\s*$)");
    const auto match = expression.match(geometry);
    if (!match.hasMatch() || match.captured(3).toInt() < 1 || match.captured(4).toInt() < 1)
        return {};
    return {match.captured(1).toInt(), match.captured(2).toInt(), match.captured(3).toInt(), match.captured(4).toInt()};
}

int ScreenGeometry::outputFor(const QRect &region, const QList<QRect> &outputs) {
    int found = Nowhere;
    for (int i = 0; i < outputs.size(); ++i) {
        const QRect shared = region.intersected(outputs.at(i));
        const bool sliver = shared.width() <= 1 || shared.height() <= 1;
        if (shared.isEmpty() || (sliver && region.width() > 1 && region.height() > 1))
            continue;
        if (found != Nowhere)
            return Several;
        found = i;
    }
    return found;
}

QRect ScreenGeometry::toPixels(const QRect &region, const QRect &output, const QSize &image) {
    if (output.isEmpty())
        return {};
    const double sx = double(image.width()) / output.width(), sy = double(image.height()) / output.height();
    const QRect shared = region.intersected(output).translated(-output.topLeft());
    // A hair of tolerance, so 101 / 1.5 * 1.5 doesn't take in a pixel more.
    const int left = int(std::floor(shared.x() * sx + 1e-6)), top = int(std::floor(shared.y() * sy + 1e-6));
    const int right = int(std::ceil((shared.x() + shared.width()) * sx - 1e-6));
    const int bottom = int(std::ceil((shared.y() + shared.height()) * sy - 1e-6));
    return QRect(left, top, right - left, bottom - top).intersected(QRect(QPoint(0, 0), image));
}

QRectF ScreenGeometry::toLogical(const QRectF &pixels, const QRect &output, const QSize &image) {
    if (image.isEmpty())
        return {};
    const double sx = double(output.width()) / image.width(), sy = double(output.height()) / image.height();
    return {pixels.x() * sx, pixels.y() * sy, pixels.width() * sx, pixels.height() * sy};
}

namespace {
// Text on screens is drawn at about a third of the size Tesseract was
// trained on, so ordinary text is enlarged this many times.
constexpr double Enlarge = 2.0;
// Past this many pixels recognition takes longer than enlarging is worth.
constexpr double MostPixels = 7e6;
// Pixels of plain page put around the enlarged picture, as Tesseract misses
// text that touches the edge, which a region dragged close to it does.
constexpr int Margin = 16;
// The height of about ten lines, on a screen at its ordinary scale.
constexpr int FewLines = 240;

// Whether a band of empty columns runs down the middle of the picture with
// text on both sides, as between two columns or beside a sidebar.
bool hasGutter(const QImage &grey) {
    // Looked at small: a cell is ink when it differs from the page's shade.
    const int cell = 4;
    const int columns = grey.width() / cell, rows = grey.height() / cell;
    if (columns < 40 || rows < 10)
        return false;
    QList<int> ink(columns, 0);
    for (int row = 0; row < rows; ++row)
        for (int column = 0; column < columns; ++column) {
            int darkest = 255;
            for (int y = 0; y < cell; ++y) {
                const uchar *line = grey.constScanLine(row * cell + y) + column * cell;
                for (int x = 0; x < cell; ++x)
                    darkest = qMin(darkest, int(line[x]));
            }
            ink[column] += darkest < 150;
        }
    const int first = int(std::find_if(ink.cbegin(), ink.cend(), [](int n) { return n > 0; }) - ink.cbegin());
    int last = columns - 1;
    while (last > first && ink.at(last) == 0)
        --last;
    // Each side of the band has to be more than a list's bullets or numbers.
    const int side = qMax(12, (last - first) / 8);
    int run = 0;
    for (int column = first + side; column <= last - side; ++column) {
        // A heading across both columns is a row or two of ink in the band.
        run = ink.at(column) * 20 <= rows ? run + 1 : 0;
        if (run >= 5)
            return true;
    }
    return false;
}
}

ScreenText::Prepared ScreenText::prepare(const QImage &picture, double pixelRatio) {
    Prepared prepared;
    if (picture.isNull())
        return prepared;
    QImage grey = picture.convertToFormat(QImage::Format_Grayscale8);
    // The page's shade is the commonest one; text is dark on light to
    // Tesseract, so a dark theme is turned around.
    int counts[256] = {};
    for (int y = 0; y < grey.height(); ++y) {
        const uchar *line = grey.constScanLine(y);
        for (int x = 0; x < grey.width(); ++x)
            ++counts[line[x]];
    }
    qint64 seen = 0;
    int median = 0;
    while (median < 255 && (seen += counts[median]) * 2 < qint64(grey.width()) * grey.height())
        ++median;
    if (median < 128)
        grey.invertPixels();
    prepared.singleColumn = picture.height() < FewLines * pixelRatio && !hasGutter(grey);

    const double pixels = double(grey.width()) * grey.height();
    prepared.scale = qMax(1.0, Enlarge / qMax(1.0, pixelRatio));
    if (pixels * prepared.scale * prepared.scale > MostPixels)
        prepared.scale = qMax(1.0, std::sqrt(MostPixels / pixels));
    if (prepared.scale > 1.0)
        grey = grey.scaled(qRound(grey.width() * prepared.scale), qRound(grey.height() * prepared.scale),
                           Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                   .convertToFormat(QImage::Format_Grayscale8);
    const char shade = char(median < 128 ? 255 - median : median);
    const int width = grey.width() + 2 * Margin, height = grey.height() + 2 * Margin;
    prepared.margin = Margin;
    prepared.image = "P5\n" + QByteArray::number(width) + " " + QByteArray::number(height) + "\n255\n";
    prepared.image.reserve(prepared.image.size() + qsizetype(width) * height);
    prepared.image.append(qsizetype(width) * Margin, shade);
    for (int y = 0; y < grey.height(); ++y) {
        prepared.image.append(Margin, shade);
        prepared.image.append(reinterpret_cast<const char *>(grey.constScanLine(y)), grey.width());
        prepared.image.append(Margin, shade);
    }
    prepared.image.append(qsizetype(width) * Margin, shade);
    return prepared;
}

QStringList ScreenText::arguments(const QString &languages, const Prepared &prepared) {
    return {"stdin", "stdout", "-l", languages, "--psm", prepared.singleColumn ? "6" : "3", "tsv"};
}

QList<RecognisedWord> ScreenText::parse(const QByteArray &tsv, const Prepared &prepared) {
    QList<RecognisedWord> words;
    if (prepared.scale <= 0)
        return words;
    auto across = [&](const QByteArray &cell, int margin) { return (cell.toDouble() - margin) / prepared.scale; };
    // level page block paragraph line word left top width height confidence text
    for (const QByteArray &row : tsv.split('\n')) {
        const QList<QByteArray> cells = row.split('\t');
        if (cells.size() < 12 || cells.at(0) != "5")
            continue;
        RecognisedWord word;
        word.text = QString::fromUtf8(cells.at(11)).trimmed();
        if (word.text.isEmpty())
            continue;
        word.block = cells.at(2).toInt();
        word.paragraph = cells.at(3).toInt();
        word.line = cells.at(4).toInt();
        word.box = QRectF(across(cells.at(6), prepared.margin), across(cells.at(7), prepared.margin),
                          across(cells.at(8), 0), across(cells.at(9), 0));
        word.confidence = cells.at(10).toDouble();
        words.append(word);
    }
    return words;
}

namespace {
bool hasLetterOrNumber(const QString &text) {
    return std::any_of(text.cbegin(), text.cend(), [](QChar c) { return c.isLetterOrNumber(); });
}

// The same characters however the recogniser spelt them: accents joined to
// their letters and ligatures taken apart.
QString tidy(const QString &text) {
    QString out;
    for (const QChar c : text.normalized(QString::NormalizationForm_C))
        out += c.unicode() >= 0xFB00 && c.unicode() <= 0xFB06 ? QString(c).normalized(QString::NormalizationForm_KC)
                                                              : QString(c);
    return out;
}

// Icons, borders and specks come out as stray symbols or as a letter or two
// the recogniser is far from sure of.
bool isNoise(const RecognisedWord &word) {
    if (!hasLetterOrNumber(word.text)) {
        static const QRegularExpression punctuation(R"(^[-–—&+=/%$€£.,;:!?…“”‘’"'()]{1,3}$)");
        return word.confidence < 60 || !punctuation.match(word.text).hasMatch();
    }
    return word.confidence < (word.text.size() <= 2 ? 35 : 15);
}

bool endsSentence(const QString &text) {
    static const QRegularExpression end(R"([.!?…:]["”’')\]]*$)");
    return end.match(text).hasMatch();
}

struct Line {
    QList<RecognisedWord> words;
    QRectF box;
};

QList<Line> inLines(const QList<RecognisedWord> &words) {
    QList<Line> lines;
    for (const RecognisedWord &word : words) {
        const bool sameLine = !lines.isEmpty() && lines.last().words.last().block == word.block
                              && lines.last().words.last().paragraph == word.paragraph
                              && lines.last().words.last().line == word.line;
        if (!sameLine)
            lines.append(Line{});
        lines.last().words.append(word);
        lines.last().box |= word.box;
    }
    return lines;
}

// In the plain typefaces screens use, a capital I is a bare stroke, which
// often comes out as a bar. One on its own before an ordinary word, at the
// start of a sentence or in the middle of one, is the word I; a line with
// several of them is a table.
void readBarsAsI(QList<RecognisedWord> &words) {
    auto sameLine = [](const RecognisedWord &a, const RecognisedWord &b) {
        return a.block == b.block && a.paragraph == b.paragraph && a.line == b.line;
    };
    for (int i = 0; i + 1 < words.size(); ++i) {
        if (words.at(i).text != "|" || !sameLine(words.at(i), words.at(i + 1)))
            continue;
        static const QRegularExpression plain(R"(^\p{Ll}+['’]?\p{Ll}*[.,;:!?]?$)");
        const bool starts = i == 0 || !sameLine(words.at(i - 1), words.at(i));
        const bool alone = std::count_if(words.cbegin(), words.cend(), [&](const RecognisedWord &w) {
                               return w.text.contains('|') && sameLine(w, words.at(i));
                           }) == 1;
        if (alone && plain.match(words.at(i + 1).text).hasMatch()
            && (starts || endsSentence(words.at(i - 1).text) || plain.match(words.at(i - 1).text).hasMatch())) {
            words[i].text = "I";
            // As sure as the word after it: a bar's own mark is low.
            words[i].confidence = qMax(words.at(i).confidence, words.at(i + 1).confidence);
        }
    }
}
}

ScreenText ScreenText::fromWords(QList<RecognisedWord> words) {
    readBarsAsI(words);
    QList<RecognisedWord> clean;
    for (const RecognisedWord &word : std::as_const(words))
        if (!isNoise(word))
            clean.append(word);
    const QList<Line> lines = inLines(clean);

    ScreenText text;
    Chapter chapter;
    QString paragraph;
    QList<Piece> pieces;
    auto flush = [&] {
        if (!paragraph.isEmpty()) {
            Paragraph p;
            p.text = paragraph;
            chapter.paragraphs.append(p);
            text.m_pieces.append(pieces);
        }
        paragraph.clear();
        pieces.clear();
    };
    // How far right each block's text reaches, to tell a line cut short by
    // the end of a paragraph from one that filled its width.
    QHash<int, std::pair<double, double>> extents;
    for (const Line &line : std::as_const(lines)) {
        const int block = line.words.first().block;
        const auto it = extents.find(block);
        if (it == extents.end())
            extents.insert(block, {line.box.left(), line.box.right()});
        else
            *it = {qMin(it->first, line.box.left()), qMax(it->second, line.box.right())};
    }
    for (int i = 0; i < lines.size(); ++i) {
        const Line &line = lines.at(i);
        const RecognisedWord &first = line.words.first();
        if (i > 0) {
            const Line &before = lines.at(i - 1);
            const RecognisedWord &last = before.words.last();
            const double shorter = qMin(line.box.height(), before.box.height());
            const double taller = qMax(line.box.height(), before.box.height());
            const auto extent = extents.value(first.block);
            const bool cutShort = before.box.right() < extent.second - (extent.second - extent.first) * 0.22;
            const QChar initial = first.text.at(0);
            const bool newBlock = first.block != last.block;
            // Tesseract starts a new paragraph at any change of indentation,
            // which can fall in the middle of a sentence.
            const bool goesOn = first.continues
                                || (!newBlock && initial.isLower() && !endsSentence(last.text)
                                    && line.box.top() - before.box.bottom() < taller);
            if (!goesOn
                && (newBlock || first.paragraph != last.paragraph || line.box.top() - before.box.bottom() > taller * 1.1
                    || taller > shorter * 1.7 || (cutShort && !initial.isLower())))
                flush();
        }
        const int index = int(text.m_lines.size());
        text.m_lines.append(line.box);
        for (int w = 0; w < line.words.size(); ++w) {
            const QString word = tidy(line.words.at(w).text);
            // A word cut at the end of a line is one word lit in two places.
            const bool joins = w == 0 && paragraph.size() > 1 && paragraph.endsWith('-')
                               && paragraph.at(paragraph.size() - 2).isLetter() && word.at(0).isLower();
            if (joins) {
                paragraph.chop(1);
                --pieces.last().end;
            } else if (!paragraph.isEmpty()) {
                paragraph += ' ';
            }
            const int start = int(paragraph.size());
            paragraph += word;
            pieces.append({start, int(paragraph.size()), line.words.at(w).box, index});
        }
    }
    flush();

    auto book = std::make_shared<Book>();
    book->format = "screen";
    book->recognised = true;
    if (!chapter.paragraphs.isEmpty())
        book->chapters = {chapter};
    book->segment();
    text.m_book = book;
    return text;
}

QList<RecognisedWord> ScreenText::joined(const QList<QList<RecognisedWord>> &pieces) {
    QList<RecognisedWord> all;
    int blocks = 0, paragraphs = 0, line = 0;
    for (const QList<RecognisedWord> &piece : pieces) {
        const QList<Line> lines = inLines(piece);
        if (lines.isEmpty())
            continue;
        QHash<int, int> block;                       // the piece's to the page's
        QHash<std::pair<int, int>, int> paragraph;
        if (!all.isEmpty()) {
            const Line before = inLines(all).last();
            const RecognisedWord &last = before.words.last(), &first = lines.first().words.first();
            const QRectF a = before.box, b = lines.first().box;
            const double taller = qMax(a.height(), b.height());
            if (b.top() - a.bottom() <= taller * 1.1 && std::abs(a.left() - b.left()) <= taller * 1.5) {
                block.insert(first.block, last.block);
                paragraph.insert({first.block, first.paragraph}, last.paragraph);
            }
        }
        for (const Line &one : lines) {
            ++line;
            for (RecognisedWord word : one.words) {
                const std::pair key(word.block, word.paragraph);
                if (!block.contains(word.block))
                    block.insert(word.block, ++blocks);
                if (!paragraph.contains(key))
                    paragraph.insert(key, ++paragraphs);
                word.block = block.value(word.block);
                word.paragraph = paragraph.value(key);
                word.line = line;
                all.append(word);
            }
        }
    }
    return all;
}

QList<RecognisedWord> ScreenText::withoutSheets(QList<RecognisedWord> words, double pixelRatio) {
    words.removeIf(isNoise);
    QList<Line> lines = inLines(words);
    // The lines that say the same but for their numbers, and where they are.
    QHash<QString, QList<int>> alike;
    for (int i = 0; i < lines.size(); ++i) {
        QString key;
        for (const RecognisedWord &word : std::as_const(lines[i].words))
            for (const QChar c : word.text)
                if (c.isDigit() ? !key.endsWith('#') : c.isLetter())
                    key += c.isDigit() ? QChar('#') : c.toLower();
        if (!key.isEmpty() && key.size() <= 90)
            alike[key].append(i);
    }
    QSet<int> dropped;
    for (auto it = alike.cbegin(); it != alike.cend(); ++it) {
        const QList<int> &at = it.value();
        if (at.size() < 3)
            continue;
        // A sheet is taller than this however far it was zoomed out, and
        // each is as tall as the last.
        double pitch = 1e9;
        for (int i = 1; i < at.size(); ++i)
            pitch = qMin(pitch, lines.at(at.at(i)).box.top() - lines.at(at.at(i - 1)).box.top());
        if (pitch < 400 * pixelRatio)
            continue;
        const bool even = [&] {
            for (int i = 1; i < at.size(); ++i) {
                const QRectF a = lines.at(at.at(i - 1)).box, b = lines.at(at.at(i)).box;
                const double sheets = std::round((b.top() - a.top()) / pitch);
                if (std::abs(b.top() - a.top() - sheets * pitch) > 6 * pixelRatio * sheets || sheets > 3
                    || std::abs(a.center().x() - b.center().x()) > 12 * pixelRatio)
                    return false;
            }
            return true;
        }();
        if (!even)
            continue;
        for (int i = it.key() == "#" ? 0 : 1; i < at.size(); ++i)
            dropped.insert(at.at(i));
    }

    QList<Line> kept;
    for (int i = 0; i < lines.size(); ++i)
        if (!dropped.contains(i))
            kept.append(lines.at(i));
    // Where the text's right edge is, by its left one.
    auto reach = [&](const Line &line) {
        double right = 0;
        for (const Line &other : std::as_const(kept))
            if (std::abs(other.box.top() - line.box.top()) < 1200 * pixelRatio
                && std::abs(other.box.left() - line.box.left()) < line.box.height())
                right = qMax(right, other.box.right());
        return right;
    };
    QList<RecognisedWord> out;
    for (int i = 0; i < kept.size(); ++i) {
        Line &line = kept[i];
        if (i > 0) {
            const Line &before = kept.at(i - 1);
            const double shorter = qMin(line.box.height(), before.box.height());
            const double taller = qMax(line.box.height(), before.box.height());
            const double gap = line.box.top() - before.box.bottom();
            const double right = reach(before);
            line.words.first().continues |=
                gap > taller && gap < 600 * pixelRatio && line.words.first().text.at(0).isLower()
                && !endsSentence(before.words.last().text) && taller < shorter * 1.5
                && std::abs(line.box.left() - before.box.left()) < taller * 1.5
                && before.box.right() > right - (right - before.box.left()) * 0.22;
        }
        out += line.words;
    }
    return out;
}

QList<QRectF> ScreenText::wordBoxes(int paragraph, int start, int end) const {
    QList<QRectF> boxes;
    for (const Piece &piece : m_pieces.value(paragraph)) {
        // A title that is only said has no place.
        if (piece.start >= end || piece.end <= start || piece.box.isEmpty())
            continue;
        // As tall as its line, so the highlight doesn't jump up and down
        // between words with and without tall letters.
        const QRectF line = m_lines.at(piece.line);
        boxes.append(QRectF(piece.box.left(), line.top(), piece.box.width(), line.height()));
    }
    return boxes;
}

QList<QRectF> ScreenText::lineBoxes(int paragraph, int start, int end) const {
    QList<QRectF> boxes;
    int line = -1;
    for (const Piece &piece : m_pieces.value(paragraph)) {
        // A title that is only said has no place.
        if (piece.start >= end || piece.end <= start || piece.box.isEmpty())
            continue;
        const QRectF whole = m_lines.at(piece.line);
        const QRectF box(piece.box.left(), whole.top(), piece.box.width(), whole.height());
        if (piece.line == line)
            boxes.last() |= box;
        else
            boxes.append(box);
        line = piece.line;
    }
    return boxes;
}
