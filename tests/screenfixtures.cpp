#include "screenfixtures.h"

#include <QFont>
#include <QPainter>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTextDocument>

namespace {
const QString Dawn = QStringLiteral(
    "The rain stopped just before dawn. The first train crossed the river, and the whole valley seemed to wake up "
    "at once. Nobody spoke for a while.");
const QString Keeper = QStringLiteral(
    "Later that morning the station keeper opened the old wooden doors, swept the platform and put the kettle on. "
    "He had done the same thing every day for thirty years, and he saw no reason to stop now. Every day the same "
    "bell rang at seven, and every day he set his watch by it.");

QImage page(int width, int height, const QColor &background, double ratio = 1.0) {
    QImage image(qRound(width * ratio), qRound(height * ratio), QImage::Format_RGB32);
    image.fill(background);
    image.setDevicePixelRatio(ratio);
    return image;
}

void write(QPainter &painter, const QRectF &area, const QString &text, const QString &family, int size,
           const QColor &color, bool bold = false) {
    QFont font(family);
    font.setPixelSize(size);
    font.setBold(bold);
    painter.setFont(font);
    painter.setPen(color);
    painter.drawText(area, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, text);
}
}

QList<ScreenFixture> screenFixtures() {
    QList<ScreenFixture> fixtures;
    {
        QImage image = page(680, 330, Qt::white);
        QPainter painter(&image);
        write(painter, {40, 30, 600, 130}, Dawn, "DejaVu Sans", 16, "#222222");
        write(painter, {40, 140, 600, 180}, Keeper, "DejaVu Sans", 16, "#222222");
        painter.end();
        fixtures.append({"light prose", image, Dawn + " " + Keeper, true});
    }
    {
        QImage image = page(680, 330, "#16161a");
        QPainter painter(&image);
        write(painter, {40, 30, 600, 130}, Dawn, "DejaVu Serif", 17, "#d6d6da");
        write(painter, {40, 140, 600, 180}, Keeper, "DejaVu Serif", 17, "#d6d6da");
        painter.end();
        fixtures.append({"dark prose", image, Dawn + " " + Keeper, true});
    }
    {
        QImage image = page(560, 280, "#fdf6e3");
        QPainter painter(&image);
        write(painter, {24, 20, 510, 240}, Keeper, "DejaVu Sans", 13, "#586e75");
        painter.end();
        fixtures.append({"small muted prose", image, Keeper, true});
    }
    {
        QImage image = page(680, 330, Qt::white, 1.5);
        QPainter painter(&image);
        write(painter, {40, 30, 600, 130}, Dawn, "DejaVu Sans", 15, "#222222");
        write(painter, {40, 140, 600, 180}, Keeper, "DejaVu Sans", 15, "#222222");
        painter.end();
        fixtures.append({"prose at 1.5x", image, Dawn + " " + Keeper, true, 1.5});
    }
    {
        const QStringList lines{"$ git status", "On branch main", "Your branch is up to date with 'origin/main'.",
                                "Changes not staged for commit:", "modified: src/reader.cpp",
                                "modified: tests/reader_tests.cpp", "no changes added to commit"};
        QImage image = page(620, 230, "#1a1b26");
        QPainter painter(&image);
        for (int i = 0; i < lines.size(); ++i)
            write(painter, {16, 14.0 + i * 28, 600, 28}, lines.at(i), "DejaVu Sans Mono", 15, i == 0 ? "#9ece6a" : "#c0caf5");
        painter.end();
        fixtures.append({"terminal", image, lines.join(' ')});
    }
    {
        const QStringList said{"Are we still meeting at noon?", "Yes, by the north gate. Bring the map.",
                               "Great. I will bring lunch too."};
        QImage image = page(560, 300, "#ffffff");
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        for (int i = 0; i < said.size(); ++i) {
            const bool mine = i == 1;
            const QRectF bubble(mine ? 190 : 20, 20 + i * 88, 350, 60);
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(mine ? "#d7ecff" : "#eeeeee"));
            painter.drawRoundedRect(bubble, 14, 14);
            write(painter, bubble.adjusted(16, 19, -8, 0), said.at(i), "DejaVu Sans", 16, "#1c1c1c");
        }
        painter.end();
        fixtures.append({"chat", image, said.join(' ')});
    }
    {
        QImage image = page(900, 330, Qt::white);
        QPainter painter(&image);
        write(painter, {30, 24, 390, 290}, Dawn + " The old bridge held.", "DejaVu Serif", 16, "#222222");
        write(painter, {480, 24, 390, 290}, Keeper, "DejaVu Serif", 16, "#222222");
        painter.end();
        fixtures.append({"two columns", image, Dawn + " The old bridge held. " + Keeper});
    }
    {
        QImage image = page(680, 180, "#e8e4da");
        QPainter painter(&image);
        write(painter, {40, 30, 600, 130}, Dawn, "DejaVu Sans", 17, "#333333");
        painter.end();
        QRandomGenerator random(7); // the same specks every time
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const int shift = random.bounded(41) - 20;
                const QColor c = image.pixelColor(x, y);
                image.setPixelColor(x, y, QColor(qBound(0, c.red() + shift, 255), qBound(0, c.green() + shift, 255),
                                                 qBound(0, c.blue() + shift, 255)));
            }
        fixtures.append({"noisy", image, Dawn});
    }
    {
        const QString heading = "A quiet station";
        QImage image = page(680, 260, "#0e0e10");
        QPainter painter(&image);
        write(painter, {40, 24, 600, 50}, heading, "DejaVu Sans", 30, "#ffffff", true);
        write(painter, {40, 90, 600, 130}, Dawn, "DejaVu Sans", 16, "#b8b8c0");
        painter.end();
        fixtures.append({"heading", image, heading + " " + Dawn});
    }
    fixtures.append({"empty", page(400, 200, "#202024"), QString()});
    return fixtures;
}

double wordAccuracy(const QString &reference, const QString &recognised) {
    static const QRegularExpression word(R"([\p{L}\p{N}]+(?:['’\-/_.][\p{L}\p{N}]+)*)");
    auto words = [](const QString &text) {
        QStringList out;
        for (auto it = word.globalMatch(text); it.hasNext();)
            out << it.next().captured().toLower().replace(QChar(0x2019), '\'');
        return out;
    };
    const QStringList a = words(reference), b = words(recognised);
    if (a.isEmpty())
        return b.isEmpty() ? 1 : 0;
    // Word error rate: the fewest words to add, drop or change.
    QList<int> row(b.size() + 1);
    for (int j = 0; j <= b.size(); ++j)
        row[j] = j;
    for (int i = 1; i <= a.size(); ++i) {
        int diagonal = row.at(0);
        row[0] = i;
        for (int j = 1; j <= b.size(); ++j) {
            const int change = diagonal + (a.at(i - 1) == b.at(j - 1) ? 0 : 1);
            diagonal = row.at(j);
            row[j] = qMin(change, qMin(row.at(j), row.at(j - 1)) + 1);
        }
    }
    return qMax(0.0, 1.0 - double(row.last()) / a.size());
}

QList<ScrollFixture> scrollFixtures() {
    static QList<ScrollFixture> made;
    if (!made.isEmpty())
        return made;
    static const QStringList words = QString("morning stone paper orchard silver market winter river candle copper window engine "
                                             "gentle ladder kettle garden bridge valley travel story lamp harbour quiet basket "
                                             "station letter winding evening narrow meadow").split(' ');
    QList<ScrollFixture> list;
    for (int i = 0; i < 36; ++i) {
        // Each fixture has another mix of these, so all pairs come up.
        const int theme = i % 3, size = QList<int>{13, 16, 20}.at((i / 3) % 3), header = (i / 2) % 4, side = (i / 5) % 3;
        const bool footer = i % 4 == 1, bar = i % 2 == 0, table = i % 6 == 2, pictures = i % 5 == 3, blanks = i % 7 == 4;
        const QColor back = QList<QColor>{"#ffffff", "#1e1e2e", "#fdf6e3"}.at(theme);
        const QColor ink = QList<QColor>{"#202124", "#cdd6f4", "#586e75"}.at(theme);
        const QColor raised = QList<QColor>{"#eef2f8", "#313244", "#eee8d5"}.at(theme);
        const int headerRows = header ? 48 : 0, left = side ? 190 : 40, width = 440;

        ScrollFixture fixture;
        fixture.name = QString("%1 %2 px header %3 side %4%5%6%7%8%9").arg(QStringList{"light", "dark", "sepia"}.at(theme))
                           .arg(size).arg(header).arg(side).arg(footer ? " footer" : "", bar ? " scrollbar" : "",
                                table ? " table" : "", pictures ? " pictures" : "", blanks ? " blanks" : "");
        fixture.header = headerRows;
        // A long step past a blank would leave nothing in sight to go by, and
        // one past a picture would leave some of it only ever seen half drawn.
        fixture.step = blanks || pictures ? 180 : QList<int>{120, 210, 333, 360}.at(i % 4);
        fixture.column = QRect(left, 0, width, ScrollFixture::ViewHeight);

        QImage page(ScrollFixture::ViewWidth, 3600 + i * 37, QImage::Format_RGB32);
        page.fill(back);
        QPainter painter(&page);
        QFont font("DejaVu Sans");
        font.setPixelSize(size);
        painter.setFont(font);
        painter.setPen(ink);
        QList<QRect> late;
        quint32 seed = quint32(i) * 7919 + 1;
        auto next = [&](int below) {
            seed = seed * 1103515245u + 12345u;
            return int((seed >> 16) % quint32(below));
        };
        const int lineHeight = size * 3 / 2;
        int number = 0;
        for (int y = headerRows + 24; y < page.height() - lineHeight - 10;) {
            if (pictures && number % 23 == 11) {
                const QRect box(left, y + 6, 260, 150);
                painter.fillRect(box, QColor("#7aa2f7"));
                for (int k = 0; k < 30; ++k)
                    painter.fillRect(box.left() + next(240), box.top() + next(140), 14, 8, QColor::fromHsv(next(360), 200, 200));
                late << box;
                y += 170;
            } else if (blanks && number % 29 == 17) {
                y += 230;
            } else if (table && (number / 14) % 2) {
                // Rows alike but for their numbers.
                painter.drawText(left, y + size, QString("Copper kettle"));
                painter.drawText(left + 180, y + size, QString("in stock"));
                painter.drawText(left + 330, y + size, QString::number(1000 + next(9000)));
                y += lineHeight;
            } else {
                QString line = QString::number(number + 1);
                while (true) {
                    const QString more = line + ' ' + words.at(next(int(words.size())));
                    if (QFontMetrics(font).horizontalAdvance(more) > width - 10)
                        break;
                    line = more;
                }
                painter.drawText(left, y + size, line);
                y += lineHeight + (number % 5 == 4 ? lineHeight : 0);
            }
            ++number;
        }
        painter.end();
        fixture.page = page;

        fixture.view = [=](int y) {
            QImage view = page.copy(0, y, ScrollFixture::ViewWidth, ScrollFixture::ViewHeight);
            QPainter p(&view);
            p.setFont(font);
            // A picture only arrives once it is well inside.
            for (const QRect &box : late)
                if (y < page.height() - ScrollFixture::ViewHeight && box.translated(0, -y).bottom() > ScrollFixture::ViewHeight - 90)
                    p.fillRect(box.translated(0, -y), QColor("#dddddd"));
            if (side) {
                p.fillRect(0, 0, 170, ScrollFixture::ViewHeight, side == 1 ? raised : back);
                for (int k = 0; k < 9; ++k) {
                    // Where the reading is, lit in the outline.
                    const bool here = side == 2 && k == qMin(8, y / 400);
                    p.setPen(here ? QColor("#1a73e8") : ink);
                    p.drawText(12, 90 + k * 30, words.at(k * 3));
                }
            }
            if (header) {
                // 1: another colour; 2: the page's own; 3: tinted once scrolled.
                p.fillRect(0, 0, ScrollFixture::ViewWidth, headerRows, header == 1 ? QColor("#234567") : header == 3 && y > 0 ? raised : back);
                p.setPen(header == 1 ? QColor(Qt::white) : ink);
                p.drawText(left, 30, "The Daily Fixture  File  Edit  View  Tools");
            }
            if (footer) {
                p.fillRect(0, ScrollFixture::ViewHeight - 36, ScrollFixture::ViewWidth, 36, raised);
                p.setPen(ink);
                p.drawText(left, ScrollFixture::ViewHeight - 12, "We use cookies  Accept  Decline");
            }
            if (bar)
                p.fillRect(ScrollFixture::ViewWidth - 9, 4 + (ScrollFixture::ViewHeight - 80) * y / page.height(), 6, 70, QColor("#888888"));
            return view;
        };
        list << fixture;
    }
    return made = list;
}
