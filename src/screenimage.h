#pragma once

#include <QColor>
#include <QImage>
#include <QQuickItem>

// Draws an image from memory, pixel for pixel when the item is as large as
// the image is on the output, with no smoothing: the frozen screen, and the
// highlighted word over it.
class ScreenImage : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(QImage image READ image WRITE setImage NOTIFY imageChanged)

public:
    explicit ScreenImage(QQuickItem *parent = nullptr);
    QImage image() const { return m_image; }
    void setImage(const QImage &image);

    // A piece of the screen in the highlight's colours: its background in
    // accent and its letters in ink, with their smooth edges in between, so
    // a word stays as readable as it was whatever its colours were.
    // Corners are rounded by radius pixels.
    static QImage recoloured(const QImage &piece, const QColor &accent, const QColor &ink, double radius = 0);

    // The same piece in its own colours, with its background moved this much
    // of the way to accent and its letters left alone.
    static QImage tinted(const QImage &piece, const QColor &accent, double amount, double radius = 0);

signals:
    void imageChanged();

protected:
    QSGNode *updatePaintNode(QSGNode *node, UpdatePaintNodeData *data) override;

private:
    QImage m_image;
    bool m_changed = false;
};
