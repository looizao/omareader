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
