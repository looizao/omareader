#pragma once

#include <QImage>
#include <QList>
#include <QRect>
#include <QString>
#include <functional>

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

// A made-up page that scrolls in a made-up app, with toolbars, side panels,
// pictures that arrive late and the rest of what gets in the way.
struct ScrollFixture {
    QString name;
    QImage page;
    // The app's window, scrolled this many rows down.
    std::function<QImage(int)> view;
    QRect column;   // where its text shows in the window
    int header = 0; // rows at the top that stay
    int step = 0;   // how far to scroll at a time
    int end() const { return page.height() - ViewHeight; }
    static constexpr int ViewWidth = 720;
    static constexpr int ViewHeight = 600;
};
QList<ScrollFixture> scrollFixtures();
// How many of the reference's words were recognised in the right order, from
// 0 to 1, counting words that were made up against it.
double wordAccuracy(const QString &reference, const QString &recognised);
