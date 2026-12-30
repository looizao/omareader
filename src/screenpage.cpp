#include "screenpage.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <limits>
#include <vector>

void ScreenPage::append(const QImage &source, int fromRow, int rows) {
    fromRow = qMax(0, fromRow);
    rows = qMin(rows, source.height() - fromRow);
    if (rows <= 0)
        return;
    const QImage image = source.format() == QImage::Format_RGB32 ? source : source.convertToFormat(QImage::Format_RGB32);
    if (m_width == 0)
        m_width = image.width();
    if (image.width() != m_width)
        return;
    for (int row = 0; row < rows; ++row) {
        if (m_open.isNull()) {
            m_open = QImage(m_width, StripRows, QImage::Format_RGB32);
            m_openRows = 0;
        }
        std::memcpy(m_open.scanLine(m_openRows), image.constScanLine(fromRow + row), size_t(m_width) * 4);
        ++m_height;
        if (++m_openRows == StripRows) {
            m_strips.append(qCompress(m_open.constBits(), m_open.sizeInBytes(), 1));
            m_bytes += m_strips.last().size();
            m_open = {};
        }
    }
}

QImage ScreenPage::strip(int index) const {
    if (index < 0 || index > m_strips.size())
        return {};
    if (index == m_strips.size())
        return m_open.isNull() ? QImage() : m_open.copy(0, 0, m_width, m_openRows);
    if (const QImage *image = m_decoded->object(index))
        return *image;
    const QByteArray data = qUncompress(m_strips.at(index));
    QImage image(m_width, StripRows, QImage::Format_RGB32);
    if (data.size() != image.sizeInBytes())
        return {};
    std::memcpy(image.bits(), data.constData(), size_t(data.size()));
    m_decoded->insert(index, new QImage(image));
    return image;
}

QImage ScreenPage::copy(const QRect &wanted) const {
    const QRect area = wanted.intersected(QRect(0, 0, m_width, m_height));
    if (area.isEmpty())
        return {};
    QImage out(area.size(), QImage::Format_RGB32);
    for (int row = area.top(); row <= area.bottom();) {
        const int index = row / StripRows;
        const QImage from = strip(index);
        if (from.isNull())
            return {};
        const int last = qMin(area.bottom(), index * StripRows + from.height() - 1);
        for (; row <= last; ++row)
            std::memcpy(out.scanLine(row - area.top()),
                        reinterpret_cast<const QRgb *>(from.constScanLine(row - index * StripRows)) + area.left(),
                        size_t(area.width()) * 4);
    }
    return out;
}

int ScreenPage::gap(int fromRow, int toRow) const {
    const QImage image = copy(QRect(0, fromRow, m_width, toRow - fromRow));
    int best = 0, longest = 0, run = 0, plainest = 0;
    qint64 least = std::numeric_limits<qint64>::max();
    for (int y = 1; y < image.height(); ++y) {
        // Rows like the one above have nothing written in them, whatever
        // borders run down them.
        const auto *row = reinterpret_cast<const QRgb *>(image.constScanLine(y));
        const auto *above = reinterpret_cast<const QRgb *>(image.constScanLine(y - 1));
        qint64 change = 0;
        for (int x = 0; x < image.width(); ++x)
            change += std::abs(qGreen(row[x]) - qGreen(above[x]));
        if (change < least) {
            least = change;
            plainest = y;
        }
        run = change == 0 ? run + 1 : 0;
        if (run > longest) {
            longest = run;
            best = y - run / 2;
        }
    }
    return fromRow + (longest >= 2 ? best : qMax(1, plainest));
}

namespace {
// Each row of a picture as the average shade of a number of blocks across
// it: enough to tell rows of text apart, and quick to compare at every
// distance.
class Rows {
public:
    static constexpr int Blocks = 24;

    Rows(const QImage &image, const QRect &area) : height(area.height()), m_shades(size_t(area.height()) * Blocks) {
        for (int y = 0; y < height; ++y) {
            const auto *line = reinterpret_cast<const QRgb *>(image.constScanLine(area.top() + y)) + area.left();
            for (int b = 0; b < Blocks; ++b) {
                const int from = area.width() * b / Blocks, to = qMax(from + 1, area.width() * (b + 1) / Blocks);
                // Some of the pixels do, on a large output: the same ones in
                // both pictures.
                const int stride = qMax(1, (to - from) / 60);
                int sum = 0, count = 0;
                for (int x = from; x < to; x += stride, ++count)
                    sum += qRed(line[x]) * 5 + qGreen(line[x]) * 9 + qBlue(line[x]) * 2;
                m_shades[size_t(y) * Blocks + b] = float(sum) / float(count * 16);
            }
        }
    }
    float at(int y, int b) const { return m_shades[size_t(y) * Blocks + b]; }
    // Whether something is written there: only where a row differs from the
    // one above does it say how far a page went. A plain page, a coloured
    // panel and a border down the side look the same at any distance.
    bool ink(int y, int b) const { return y > 0 && std::abs(at(y, b) - at(y - 1, b)) > 1.5f; }

    const int height;

private:
    std::vector<float> m_shades;
};

bool same(float a, float b) { return std::abs(a - b) < 1.0f; }

// Two pictures of the same place, and how well the second is the first moved
// up by some rows. What stands still in both isn't held against a distance:
// a toolbar says nothing about how far the page under it went.
struct Fit {
    int agree = 0;
    int ink = 0;
    double part() const { return ink > 0 ? double(agree) / ink : 0; }
    bool supports() const { return ink >= 6 && part() > 0.6; }
    bool contradicts() const { return ink >= 6 && part() < 0.5; }
};
class Pair {
public:
    Pair(const QImage &first, const QImage &second, const QRect &area)
        : a(first, area), b(second, area), m_fixed(size_t(area.height()) * Rows::Blocks) {
        for (int y = 0; y < a.height; ++y)
            for (int block = 0; block < Rows::Blocks; ++block)
                m_fixed[size_t(y) * Rows::Blocks + block] =
                    a.ink(y, block) && b.ink(y, block) && same(a.at(y, block), b.at(y, block));
        for (int block = 0; block < Rows::Blocks; ++block) {
            std::vector<int> written;
            for (int y = 0; y < b.height; ++y)
                if (b.ink(y, block) && !fixed(y, block))
                    written.push_back(y);
            const size_t apart = qMax<size_t>(1, written.size() / 24);
            for (size_t i = 0; i < written.size(); i += apart)
                m_samples[block].push_back(written[i]);
        }
    }
    // Whether it is worth looking at a distance closely, by a few of the
    // rows. Most distances are out of the question at once.
    bool possible(int shift, int block) const {
        int seen = 0, agree = 0;
        for (const int y : m_samples[block])
            if (y + shift >= 0 && y + shift < a.height) {
                ++seen;
                agree += agrees(y, shift, block);
            }
        return seen < 6 || agree * 4 >= seen;
    }
    bool fixed(int y, int block) const { return m_fixed[size_t(y) * Rows::Blocks + block]; }
    // Whether a place of the second picture has ink here or where it would
    // have come from, and agrees with it.
    bool ink(int y, int shift, int block) const { return a.ink(y + shift, block) || b.ink(y, block); }
    bool agrees(int y, int shift, int block) const { return same(a.at(y + shift, block), b.at(y, block)); }
    Fit still(int block) const {
        Fit result;
        for (int y = 0; y < a.height; ++y)
            if (ink(y, 0, block)) {
                ++result.ink;
                result.agree += agrees(y, 0, block);
            }
        return result;
    }
    Fit moved(int shift, int block) const {
        Fit result;
        const int from = qMax(0, -shift), to = qMin(b.height, a.height - shift);
        for (int y = from; y < to; ++y) {
            if (!ink(y, shift, block))
                continue;
            const bool agree = agrees(y, shift, block);
            if (!agree && (fixed(y, block) || fixed(y + shift, block)))
                continue;
            ++result.ink;
            result.agree += agree;
        }
        return result;
    }

    const Rows a, b;

private:
    std::vector<char> m_fixed;
    std::vector<int> m_samples[Rows::Blocks];
};

QImage rgb(const QImage &image) {
    return image.format() == QImage::Format_RGB32 ? image : image.convertToFormat(QImage::Format_RGB32);
}
}

ScreenStitcher::Move ScreenStitcher::between(const QImage &first, const QImage &second, int hiddenRows,
                                             const QRect &within) {
    if (within.isValid() || first.width() < 600)
        return moveOf(first, second, hiddenRows, within);
    // Side panels can go their own way, such as a site's menu that only
    // sticks once the banner over it has gone. The wheel is turned over the
    // middle, so what moves there is the page.
    const int side = first.width() * 3 / 10;
    const Move move = moveOf(first, second, hiddenRows, QRect(side, 0, first.width() - 2 * side, first.height()));
    return move.kind == Move::By ? move : moveOf(first, second, hiddenRows, {});
}

ScreenStitcher::Move ScreenStitcher::moveOf(const QImage &first, const QImage &second, int hiddenRows,
                                            const QRect &within) {
    if (first.isNull() || first.size() != second.size())
        return {};
    const QImage left = rgb(first), right = rgb(second);
    QRect area = within.isValid() ? within : left.rect();
    area.setBottom(qMin(area.bottom(), left.height() - hiddenRows - 1));
    if (area.height() < 40 || area.width() < Rows::Blocks)
        return {};
    // What is the same all across at the top and the bottom is a toolbar or
    // nothing, and the page may be passing under it.
    {
        const Pair whole(left, right, area);
        auto same = [&](int y) {
            // But for a scroll bar.
            int others = 0;
            for (int block = 0; block < Rows::Blocks; ++block)
                others += !whole.agrees(y, 0, block);
            return others <= 2;
        };
        int top = 0, bottom = area.height();
        while (top < bottom && same(top))
            ++top;
        while (bottom > top && same(bottom - 1))
            --bottom;
        if (bottom - top >= 40)
            area = QRect(area.left(), area.top() + top, area.width(), bottom - top);
    }
    const Pair pair(left, right, area);

    // The blocks that changed at all. With none it hasn't moved, unless
    // there is nothing there to tell by.
    QList<int> moving;
    int written = 0;
    for (int block = 0; block < Rows::Blocks; ++block) {
        const Fit still = pair.still(block);
        if (still.ink < 6)
            continue;
        ++written;
        if (still.part() < 0.9)
            moving.append(block);
    }
    if (moving.isEmpty())
        return written > 0 ? Move{Move::None, 0} : Move{};

    // Every distance that leaves a fifth of the height in common, by how
    // much of what is written agrees with it in the blocks that do.
    const int reach = area.height() * 4 / 5;
    std::vector<int> support(size_t(2 * reach + 1), 0);
    const int enough = qMax(1, int(moving.size()) / 4);
    int best = 0, most = 0;
    for (int shift = -reach; shift <= reach; ++shift) {
        if (shift == 0)
            continue;
        int agree = 0, blocks = 0;
        for (const int block : std::as_const(moving)) {
            if (!pair.possible(shift, block))
                continue;
            const Fit fit = pair.moved(shift, block);
            if (fit.supports()) {
                agree += fit.agree;
                ++blocks;
            }
        }
        if (blocks < enough || agree < 24)
            continue;
        support[size_t(shift + reach)] = agree;
        if (agree > most) {
            most = agree;
            best = shift;
        }
    }
    if (best == 0)
        // Little changed and nothing moved together: it stood still while a
        // part of it played, a caret blinked or a counter went on.
        return moving.size() * 4 <= written ? Move{Move::None, 0} : Move{};
    // Another distance that explains nearly as much has to be contradicted
    // somewhere this one isn't: a table's rows look alike but for their
    // numbers. Otherwise it could have been either.
    for (int shift = -reach; shift <= reach; ++shift) {
        if (std::abs(shift - best) <= 2 || support[size_t(shift + reach)] * 2 < most)
            continue;
        bool against = false, instead = false;
        for (const int block : std::as_const(moving)) {
            const Fit here = pair.moved(best, block), there = pair.moved(shift, block);
            against |= here.part() > 0.9 && there.contradicts();
            instead |= there.part() > 0.9 && here.contradicts();
        }
        if (!against || instead)
            return {};
    }
    return {Move::By, best};
}

// Where the page shows, from two pictures and how far it went between them:
// the columns that went with it, and between the rows of any bar stuck to
// the top or the bottom.
void ScreenStitcher::findArea(const QImage &first, const QImage &second, int shift) {
    const QImage left = rgb(first), right = rgb(second);
    const int width = left.width(), height = left.height() - m_hidden;
    auto was = [&](int y) { return reinterpret_cast<const QRgb *>(left.constScanLine(y)); };
    auto is = [&](int y) { return reinterpret_cast<const QRgb *>(right.constScanLine(y)); };
    auto differs = [](QRgb a, QRgb b) { return std::abs(qGreen(a) - qGreen(b)) + std::abs(qRed(a) - qRed(b)) > 24; };

    // Told from the middle of the pictures, away from such bars, and from
    // rows without anything wide in them that isn't the page, such as a
    // picture that has just arrived: letters are never this wide.
    std::vector<int> rows;
    std::vector<int> changed(size_t(width), 0); // in any row, for a scroll bar
    for (int y = 1; y + shift < height; ++y) {
        int run = 0, widest = 0;
        for (int x = 0; x < width; ++x) {
            run = differs(was(y + shift)[x], is(y)[x]) ? run + 1 : 0;
            widest = qMax(widest, run);
        }
        if (widest >= 32)
            continue;
        for (int x = 0; x < width; ++x)
            changed[size_t(x)] += differs(was(y + shift)[x], is(y)[x]);
        if (y >= height * 15 / 100 && y + shift < height * 93 / 100)
            rows.push_back(y);
    }
    // For each column, what is written in it: how much went with the page,
    // and how much stood still or went its own way.
    std::vector<int> with(size_t(width), 0), against(size_t(width), 0);
    for (const int y : rows)
        for (int x = 0; x < width; ++x)
            if (differs(is(y - 1)[x], is(y)[x]))
                ++(differs(was(y + shift)[x], is(y)[x]) ? against : with)[size_t(x)];
    // From the middle of what is written, outwards up to a side panel or a
    // scroll bar. Bare columns are taken in, so no letter is cut.
    qint64 all = 0, seen = 0;
    for (const int n : with)
        all += n;
    if (all == 0) {
        m_area = left.rect();
        return;
    }
    int middle = 0;
    while (middle < width - 1 && (seen += with[size_t(middle)]) * 2 < all)
        ++middle;
    auto strange = [&](int x) {
        return (against[size_t(x)] > 3 && against[size_t(x)] > with[size_t(x)])
               || (with[size_t(x)] == 0 && changed[size_t(x)] > 24);
    };
    int start = middle, end = middle + 1;
    while (start > 0 && !strange(start - 1))
        --start;
    while (end < width && !strange(end))
        ++end;
    // And a little back from what stopped it, whose edge may be fainter.
    auto bare = [&](int x) { return with[size_t(x)] == 0; };
    for (int step = 0; step < 6 && start > 0 && start + 8 < middle && bare(start) && bare(start + 8); ++step)
        ++start;
    for (int step = 0; step < 6 && end < width && end - 9 > middle && bare(end - 1) && bare(end - 9); ++step)
        --end;

    // What a row says there, whatever the shade behind it: a toolbar can
    // change its own once the page is scrolled.
    auto letters = [&](const QRgb *row) {
        int counts[256] = {};
        for (int x = start; x < end; ++x)
            ++counts[qGreen(row[x])];
        const int bare = int(std::max_element(counts, counts + 256) - counts);
        std::vector<char> ink(size_t(end - start));
        for (int x = start; x < end; ++x)
            ink[size_t(x - start)] = std::abs(qGreen(row[x]) - bare) > 60;
        return ink;
    };
    auto alike = [](const std::vector<char> &a, const std::vector<char> &b) {
        int both = 0, either = 0;
        for (size_t x = 0; x < a.size(); ++x) {
            both += a[x] && b[x];
            either += a[x] || b[x];
        }
        // More than a scroll bar is wide.
        return either >= 20 && both * 5 > either * 4;
    };
    auto covered = [&](const QRgb *a, const QRgb *b) {
        int other = 0;
        for (int x = start; x < end; ++x)
            other += differs(a[x], b[x]);
        return other * 4 > (end - start) * 3;
    };
    // Whether a row is a bar's, going by what it says, what the same row
    // says in the other picture, and what the page has for that place.
    auto weigh = [&](const QRgb *row, const QRgb *same, const QRgb *page) {
        const auto here = letters(row), there = letters(same), due = letters(page);
        auto much = [](const std::vector<char> &ink) { return std::count(ink.cbegin(), ink.cend(), 1); };
        if (alike(here, due))
            return alike(here, there) ? 0 : -1;
        // It stands still, or it is plain in both where the page has
        // something. The empty box of a picture still to come isn't plain
        // from side to side.
        auto plain = [&](const QRgb *line) {
            int other = 0;
            for (int x = start; x < end; ++x)
                other += std::abs(qGreen(line[x]) - qGreen(line[start])) > 6;
            return other < 20;
        };
        const bool hidden = plain(row) && plain(same) && (much(due) >= 20 || covered(page, row)) && !covered(same, row);
        return alike(here, there) || hidden ? 1 : 0;
    };
    // A bar's rows say the same in both pictures; the page's say what was
    // further down. The bar goes as far as the first outnumber the second,
    // by as many rows as a line of small text for each line of it: fewer are
    // a coincidence.
    constexpr int Enough = 4, Close = 3;
    auto bar = [&](int rows, const std::function<int(int)> &weigh) {
        int size = 0, sum = 0, most = 0;
        for (int row = 0; row < rows; ++row) {
            sum += weigh(row);
            if (sum >= most + Enough || (size > 0 && sum > most && row - size < Close)) {
                most = sum;
                size = row + 1;
            }
        }
        return size;
    };
    int top = bar(height - shift, [&](int y) { return weigh(is(y), was(y), was(y + shift)); });
    int bottom = height - bar(height - shift, [&](int row) {
        const int y = height - 1 - row;
        return weigh(was(y), is(y), is(y - shift));
    });
    // Bare rows past its letters that changed colour with it.
    for (int most = top * 2; top < most && top + shift < height && covered(was(top + shift), is(top));)
        ++top;
    for (int most = height - (height - bottom) * 2; bottom > most && bottom - 1 >= shift
                                                     && covered(was(bottom - 1), is(bottom - 1 - shift));)
        --bottom;
    // Nothing stuck to the bottom: the page goes on under the reader's bar.
    m_area = QRect(start, top, end - start, (bottom == height ? left.height() : bottom) - top);
}

ScreenStitcher::Outcome ScreenStitcher::add(const QImage &source) {
    const QImage picture = rgb(source);
    m_shift = 0;
    if (m_last.isNull()) {
        m_last = picture;
        m_area = picture.rect();
        return First;
    }
    const Move move = between(m_last, picture, m_hidden, m_joined > 0 ? m_area : QRect());
    if (move.kind == Move::None)
        return Still;
    if (move.kind == Move::By)
        m_shift = move.rows;
    if (m_shift <= 0)
        return Uncertain;
    if (m_joined == 0)
        findArea(m_last, picture, m_shift);
    // The rows both pictures have are taken from the first down to the
    // middle of them, and from the second after that: what is at the edge
    // of a picture may not have been drawn yet when it was taken. What had
    // only arrived by the second is taken from it whole.
    const int usable = qMin(m_area.bottom() + 1, picture.height() - m_hidden) - m_area.top();
    int seam = qBound(m_taken, (m_shift + usable) / 2, usable);
    const int least = qMax(m_taken, m_shift);
    auto arrived = [&](int row) {
        const auto *was = reinterpret_cast<const QRgb *>(m_last.constScanLine(m_area.top() + row));
        const auto *is = reinterpret_cast<const QRgb *>(picture.constScanLine(m_area.top() + row - m_shift));
        int run = 0;
        for (int x = m_area.left(); x <= m_area.right(); ++x)
            if ((run = was[x] != is[x] ? run + 1 : 0) >= 32)
                return true;
        return false;
    };
    int up = seam;
    while (up > least && arrived(up - 1))
        --up;
    if (up > least)
        seam = up;
    m_page.append(m_last.copy(m_area), m_taken, seam - m_taken);
    m_taken = seam - m_shift;
    m_position += m_shift;
    m_last = picture;
    ++m_joined;
    return Joined;
}

bool ScreenStitcher::plainBelow(const QImage &source, int rows, int hiddenRows) const {
    if (m_last.isNull() || source.size() != m_last.size())
        return false;
    const QRect area = m_area.intersected(QRect(0, 0, source.width(), source.height() - hiddenRows));
    if (area.height() < 40 || area.width() < Rows::Blocks || rows >= area.height())
        return false;
    const Pair pair(m_last, rgb(source), area);
    for (int block = 0; block < Rows::Blocks; ++block) {
        int run = 0;
        for (int y = area.height() - rows; y < area.height(); ++y) {
            // Not a line, such as the edge of a sheet, nor what is always
            // there. Letters are taller, with a bare row here and there.
            run = pair.b.ink(y, block) && !pair.fixed(y, block) ? run + 1 : qMax(0, run - 1);
            if (run > 3)
                return false;
        }
    }
    return true;
}

void ScreenStitcher::finish(const QImage &clear) {
    if (m_last.isNull())
        return;
    const bool whole = !clear.isNull() && clear.size() == m_last.size();
    const QImage from = whole ? rgb(clear) : m_last;
    const int rows = (whole ? m_area.bottom() + 1 : qMin(m_area.bottom() + 1, m_last.height() - m_hidden)) - m_area.top();
    m_page.append(from.copy(m_area), m_taken, rows - m_taken);
    m_taken = rows;
}
