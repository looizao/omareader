#pragma once

#include <QImage>
#include <QList>
#include <QString>

// Pictures of made-up screens with the text they show, for measuring how
// well the screen reader recognises them.
struct ScreenFixture {
    QString name;
    QImage picture;
    // What it says, in reading order.
    QString text;
    // Plain prose in one column, held to the strictest measure.
    bool cleanProse = false;
    // The scale of the output it stands for.
    double pixelRatio = 1.0;
};

QList<ScreenFixture> screenFixtures();
// How many of the reference's words were recognised in the right order, from
// 0 to 1, counting words that were made up against it.
double wordAccuracy(const QString &reference, const QString &recognised);
