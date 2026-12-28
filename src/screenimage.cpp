#include "screenimage.h"

#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>
#include <QSGImageNode>
#include <algorithm>
#include <cmath>

ScreenImage::ScreenImage(QQuickItem *parent) : QQuickItem(parent) { setFlag(ItemHasContents); }

void ScreenImage::setImage(const QImage &image) {
    if (image.cacheKey() == m_image.cacheKey())
        return;
    m_image = image;
    m_changed = true;
    update();
    emit imageChanged();
}

QSGNode *ScreenImage::updatePaintNode(QSGNode *old, UpdatePaintNodeData *) {
    auto *node = static_cast<QSGImageNode *>(old);
    if (m_image.isNull() || width() <= 0 || height() <= 0) {
        delete node;
        return nullptr;
    }
    if (!node) {
        node = window()->createImageNode();
        node->setOwnsTexture(true);
        m_changed = true;
    }
    if (m_changed) {
        node->setTexture(window()->createTextureFromImage(m_image));
        m_changed = false;
    }
    node->setFiltering(QSGTexture::Nearest);
    node->setRect(boundingRect());
    return node;
}

namespace {
// Tells letters from what is behind them, by how far each pixel's colour is
// from the background's: 0 for the background, 1 for the strongest letter.
class Ink {
public:
    explicit Ink(const QImage &piece) {
        // The background is what the edge is mostly made of: the middle
        // value of each colour around it, which a letter crossing the edge
        // can't move.
        QList<int> red, green, blue;
        auto look = [&](int x, int y) {
            const QRgb c = piece.pixel(x, y);
            red << qRed(c);
            green << qGreen(c);
            blue << qBlue(c);
        };
        for (int x = 0; x < piece.width(); ++x) {
            look(x, 0);
            look(x, piece.height() - 1);
        }
        for (int y = 0; y < piece.height(); ++y) {
            look(0, y);
            look(piece.width() - 1, y);
        }
        m_red = middle(red);
        m_green = middle(green);
        m_blue = middle(blue);
        for (int y = 0; y < piece.height(); ++y)
            for (int x = 0; x < piece.width(); ++x)
                m_most = qMax(m_most, distance(piece.pixel(x, y)));
    }
    double of(QRgb c) const { return distance(c) / m_most; }

private:
    static int middle(QList<int> &values) {
        std::nth_element(values.begin(), values.begin() + values.size() / 2, values.end());
        return values.at(values.size() / 2);
    }
    double distance(QRgb c) const {
        const double r = qRed(c) - m_red, g = qGreen(c) - m_green, b = qBlue(c) - m_blue;
        return std::sqrt(r * r + g * g + b * b);
    }
    int m_red = 0, m_green = 0, m_blue = 0;
    // Next to nothing on it makes a plain patch, not its noise made loud.
    double m_most = 24;
};

int between(int from, int to, double amount) { return int(std::lround(from + (to - from) * amount)); }

// Every pixel through change(pixel, how much of it is ink), with the
// corners rounded.
template <typename Change> QImage repainted(const QImage &source, double radius, const Change &change) {
    if (source.isNull())
        return {};
    const QImage piece = source.convertToFormat(QImage::Format_RGB32);
    const Ink ink(piece);
    QImage out(piece.size(), QImage::Format_ARGB32_Premultiplied);
    for (int y = 0; y < piece.height(); ++y) {
        const auto *from = reinterpret_cast<const QRgb *>(piece.constScanLine(y));
        auto *to = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < piece.width(); ++x)
            to[x] = change(from[x], ink.of(from[x]));
    }
    if (radius >= 1) {
        QImage mask(out.size(), QImage::Format_ARGB32_Premultiplied);
        mask.fill(Qt::transparent);
        QPainter painter(&mask);
        painter.setRenderHint(QPainter::Antialiasing);
        QPainterPath path;
        path.addRoundedRect(QRectF(mask.rect()), radius, radius);
        painter.fillPath(path, Qt::black);
        painter.end();
        QPainter cut(&out);
        cut.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        cut.drawImage(0, 0, mask);
    }
    return out;
}
}

QImage ScreenImage::recoloured(const QImage &piece, const QColor &accent, const QColor &ink, double radius) {
    return repainted(piece, radius, [&](QRgb, double t) {
        return qRgb(between(accent.red(), ink.red(), t), between(accent.green(), ink.green(), t),
                    between(accent.blue(), ink.blue(), t));
    });
}

QImage ScreenImage::tinted(const QImage &piece, const QColor &accent, double amount, double radius) {
    return repainted(piece, radius, [&](QRgb c, double t) {
        const double much = amount * (1 - t);
        return qRgb(between(qRed(c), accent.red(), much), between(qGreen(c), accent.green(), much),
                    between(qBlue(c), accent.blue(), much));
    });
}

// Compiled as part of this file, not on its own; see omareader.pro.
#include "moc_screenimage.cpp"
