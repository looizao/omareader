#include "screencontent.h"

#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <algorithm>
#include <cmath>

namespace {
// Words side by side with nothing wider than a space between them: a line of
// the text, a cell of a table, an item of a menu.
struct Run {
    QList<RecognisedWord> words;
    QRectF box;
    double size = 0;     // how tall its letters are
    double spacing = 0;  // between its words, usually
    int row = 0;
    int letters = 0;
    double sure = 0; // how sure the surest of its words is
    bool prose = false;
    bool out = false;
};

// The one in the middle, or this far along.
double middle(QList<double> values, double part = 0.5) {
    if (values.isEmpty())
        return 0;
    std::sort(values.begin(), values.end());
    return values.at(qMin(int(values.size()) - 1, int(values.size() * part)));
}

QString written(const Run &run) {
    QStringList words;
    for (const RecognisedWord &word : run.words)
        words << word.text;
    return words.join(' ');
}

// Without accents, which are often misread.
QString bare(const QString &text) {
    QString out;
    for (const QChar c : text.normalized(QString::NormalizationForm_D))
        if (c.category() != QChar::Mark_NonSpacing)
            out += c.toLower();
    return out;
}

QStringList plain(const QString &text) {
    static const QRegularExpression word(R"([\p{L}\p{N}]+)");
    QStringList words;
    for (auto it = word.globalMatch(bare(text)); it.hasNext();)
        words << it.next().captured();
    return words;
}

bool endsSentence(const QString &text) {
    static const QRegularExpression end(R"([.!?…:;]["”’')\]]*$)");
    return end.match(text).hasMatch();
}

bool isAddress(const QString &text) {
    static const QRegularExpression address(
        R"(^(?:\S{1,2} )?(?:(?:https?|file|chrome|about):\S+|(?:[\w-]+\.)+[a-z]{2,}(?:[/?#]\S*)?|File /\S+)(?: \S{1,3}){0,4}$)");
    return address.match(text).hasMatch();
}

QList<Run> inRuns(const QList<RecognisedWord> &words) {
    QList<Run> runs;
    for (int from = 0; from < words.size();) {
        int to = from + 1;
        auto sameLine = [&](const RecognisedWord &a, const RecognisedWord &b) {
            return a.block == b.block && a.paragraph == b.paragraph && a.line == b.line;
        };
        while (to < words.size() && sameLine(words.at(from), words.at(to)))
            ++to;
        QList<double> heights;
        for (int i = from; i < to; ++i)
            heights << words.at(i).box.height();
        const double size = middle(heights, 0.6);
        QList<double> gaps;
        for (int i = from + 1; i < to; ++i)
            gaps << words.at(i).box.left() - words.at(i - 1).box.right();
        // More than a space of this line's: a menu's are all wide.
        const double most = qMax(size * 1.05, qMin(size * 1.6, middle(gaps) * 2.6));
        for (int i = from; i < to; ++i) {
            const bool apart = i == from || words.at(i).box.left() - words.at(i - 1).box.right() > most
                               || words.at(i).box.left() < words.at(i - 1).box.left();
            if (apart)
                runs.append(Run{});
            runs.last().words.append(words.at(i));
            runs.last().box |= words.at(i).box;
        }
        from = to;
    }
    for (Run &run : runs) {
        QList<double> heights, gaps;
        int lower = 0;
        for (int i = 0; i < run.words.size(); ++i) {
            const RecognisedWord &word = run.words.at(i);
            heights << word.box.height();
            if (i > 0)
                gaps << word.box.left() - run.words.at(i - 1).box.right();
            for (const QChar c : word.text)
                run.letters += c.isLetterOrNumber();
            lower += word.text.size() > 0 && word.text.at(0).isLower();
        }
        for (const RecognisedWord &word : std::as_const(run.words))
            if (std::any_of(word.text.cbegin(), word.text.cend(), [](QChar c) { return c.isLetterOrNumber(); }))
                run.sure = qMax(run.sure, word.confidence);
        run.size = middle(heights, 0.75);
        run.spacing = middle(gaps);
        // A sentence or a part of one, and not a row of names.
        run.prose = run.words.size() >= 5 && run.letters >= 16 && run.spacing < run.size * 0.75
                    && lower * 3 >= run.words.size();
    }
    return runs;
}

// The link to edit a section that wikis put after its heading.
void withoutEdit(Run &run) {
    static const QRegularExpression edit(
        R"(^(?:[\[({|]{1,2}e[a-z]{1,3}[\])}|]{0,2}|e[a-z]{1,3}[\])}|]{1,2}|[\[({|]{0,2}editar[\])}|]{0,2})$)");
    if (run.words.size() < 2 || run.words.size() > 14)
        return;
    int from = int(run.words.size());
    for (int i = 1; i < run.words.size() && from == run.words.size(); ++i)
        if (edit.match(run.words.at(i).text).hasMatch()
            && (i + 1 == run.words.size() || run.words.at(i).text.contains("editar")))
            from = i;
    // Only at the end of a heading, whose letters are larger.
    if (from == run.words.size() || run.words.at(from).box.height() > run.size)
        return;
    run.words.resize(from);
    run.box = {};
    for (const RecognisedWord &word : std::as_const(run.words))
        run.box |= word.box;
}

double shared(double a, double b, double c, double d) { return qMax(0.0, qMin(b, d) - qMax(a, c)); }

bool beside(const QRectF &a, const QRectF &b) {
    return shared(a.top(), a.bottom(), b.top(), b.bottom()) > qMin(a.height(), b.height()) * 0.5;
}

// Whether most of a stands over or under b.
bool within(const QRectF &a, double left, double right) {
    return shared(a.left(), a.right(), left, right) > a.width() * 0.5;
}

// Runs one under another, starting or ending at about the same place: a
// caption, a panel, a paragraph.
QList<QList<int>> inStacks(const QList<Run> &runs) {
    QList<int> order;
    for (int i = 0; i < runs.size(); ++i)
        order << i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return runs.at(a).box.top() < runs.at(b).box.top(); });
    QList<QList<int>> stacks;
    for (const int i : std::as_const(order)) {
        const Run &run = runs.at(i);
        QList<int> *found = nullptr;
        // From the last, as those far above are out of reach.
        for (int s = int(stacks.size()) - 1; s >= 0 && s > stacks.size() - 12 && !found; --s) {
            const Run &last = runs.at(stacks.at(s).last());
            const double size = qMin(last.size, run.size), gap = run.box.top() - last.box.bottom();
            const bool lined = std::abs(last.box.left() - run.box.left()) < size * 1.2
                               || (std::abs(last.box.center().x() - run.box.center().x()) < size * 0.8
                                   && qMin(last.box.width(), run.box.width()) * 2 > qMax(last.box.width(), run.box.width()));
            if (gap > -size * 0.5 && gap < size * 1.6 && lined && qMax(last.size, run.size) < size * 1.5)
                found = &stacks[s];
        }
        if (found)
            found->append(i);
        else
            stacks.append(QList<int>{i});
    }
    return stacks;
}

// The runs as rows across the window, from the top.
QList<QList<int>> inRows(QList<Run> &runs) {
    QList<int> order;
    for (int i = 0; i < runs.size(); ++i)
        order << i;
    std::stable_sort(order.begin(), order.end(),
                     [&](int a, int b) { return runs.at(a).box.center().y() < runs.at(b).box.center().y(); });
    QList<QList<int>> rows;
    for (const int i : std::as_const(order)) {
        const bool same = !rows.isEmpty() && beside(runs.at(rows.last().first()).box, runs.at(i).box)
                          && beside(runs.at(rows.last().last()).box, runs.at(i).box);
        if (!same)
            rows.append(QList<int>{});
        rows.last().append(i);
        runs[i].row = int(rows.size()) - 1;
    }
    for (QList<int> &row : rows)
        std::sort(row.begin(), row.end(), [&](int a, int b) { return runs.at(a).box.left() < runs.at(b).box.left(); });
    return rows;
}

// A bar of names and not a line to read: a menu, tabs, a toolbar, a ruler,
// an address.
bool isBar(const QList<int> &row, const QList<Run> &runs) {
    int items = 0, names = 0, words = 0;
    bool spread = false;
    for (const int i : row) {
        const Run &run = runs.at(i);
        const QString text = written(run);
        if (isAddress(text))
            return true;
        if (run.prose || (run.words.size() > 3 && endsSentence(text)))
            return false;
        ++items;
        words += int(run.words.size());
        spread |= run.words.size() >= 4 && run.spacing > run.size * 0.75;
        names += run.words.size() <= 4;
    }
    return spread || (items >= 3 && names * 4 >= items * 3 && words >= 3);
}

// Whether two rows have their cells in the same places, as a table's do.
bool sameCells(const QList<int> &a, const QList<int> &b, const QList<Run> &runs, double size) {
    int same = 0;
    for (const int i : a)
        same += std::any_of(b.cbegin(), b.cend(), [&](int j) {
            return std::abs(runs.at(i).box.left() - runs.at(j).box.left()) < size * 0.4;
        });
    return same >= 2 && same * 3 >= qMax(a.size(), b.size()) * 2;
}

// How much of a title these lines say, from its start, however a letter or
// two of it was misread.
double matches(const QStringList &title, const QStringList &line) {
    if (title.isEmpty() || line.isEmpty())
        return 0;
    // The longest run of words they share in order.
    QList<int> best(line.size() + 1, 0);
    for (const QString &word : title) {
        int diagonal = 0;
        for (int i = 1; i <= line.size(); ++i) {
            const int above = best.at(i);
            best[i] = word == line.at(i - 1) ? diagonal + 1 : qMax(above, best.at(i - 1));
            diagonal = above;
        }
    }
    return double(best.last()) / qMax(title.size(), line.size());
}
}

namespace {
// The title, to be said without being shown anywhere.
QList<RecognisedWord> spoken(const ScreenContent::Title &title) {
    QList<RecognisedWord> words;
    QString text = title.text;
    static const QRegularExpression part(R"( [-–—|·•»] )");
    const QString first = text.section(part, 0, 0);
    if (!title.document && first.contains(' '))
        text = first; // without the site's sections
    for (const QString &word : text.split(' ', Qt::SkipEmptyParts)) {
        RecognisedWord one;
        one.text = word;
        one.confidence = 100;
        words.append(one);
    }
    return words;
}
}

ScreenContent::Title ScreenContent::title(const QString &window) {
    Title title;
    QString text = window.simplified();
    static const QRegularExpression browser(
        R"( [-–—|] (?:Google Chrome|Chromium|Mozilla Firefox|Firefox|Brave|Microsoft.? ?Edge|Vivaldi|Opera|LibreWolf|Zen Browser|Zen)(?: (?:Private Browsing|\(.*\)|Beta|Dev))?$)");
    static const QRegularExpression editor(
        R"( [-–—|] (?:Google Docs|Documentos Google|Google Documentos|Microsoft Word|Word|OnlyOffice|LibreOffice Writer|Dropbox Paper|Zoho Writer)(?: .{0,12})?$)");
    const auto browsed = browser.match(text);
    if (browsed.hasMatch()) {
        title.browser = true;
        text.truncate(browsed.capturedStart());
    }
    const auto edited = editor.match(text);
    if (edited.hasMatch()) {
        title.document = true;
        text.truncate(edited.capturedStart());
    } else {
        // An installed web app has its own name first.
        static const QRegularExpression installed(R"(^(?:Google Docs|Documentos Google) - )");
        const auto app = installed.match(text);
        if (app.hasMatch()) {
            title.document = true;
            text.remove(0, app.capturedLength());
        }
    }
    if (!title.document) {
        // A count of what is new, and the site's name at the end.
        static const QRegularExpression unread(R"(^\(\d+\+?\) )");
        text.remove(unread);
        static const QRegularExpression site(R"(^(.{4,}?)(?: [-–—|·•»:] [^|·•»]{2,40})$)");
        const auto named = site.match(text);
        if (named.hasMatch())
            text = named.captured(1);
    }
    static const QRegularExpression file(R"(^\S+\.\w{1,5}$|^\w+:/|^[\w-]+(?:\.[\w-]+)+(?:/\S*)?$)");
    static const QRegularExpression extension(R"(\.(?:pdf|docx?|odt|rtf|txt|md)$)", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression untitled(R"(^(?:Untitled(?: document)?|Documento sem título|New Tab|Nova guia)$)",
                                             QRegularExpression::CaseInsensitiveOption);
    if (file.match(text).hasMatch() || untitled.match(text).hasMatch())
        text.clear();
    title.text = text.remove(extension).trimmed();
    return title;
}

QList<RecognisedWord> ScreenContent::pick(const QList<RecognisedWord> &words, const Title &title, bool framed) {
    // Specks and icons, which would stand beside the lines as if they were
    // columns of their own.
    QList<double> heights;
    for (const RecognisedWord &word : words)
        heights << word.box.height();
    const double speck = middle(heights) * 0.4;
    QList<RecognisedWord> clean;
    for (const RecognisedWord &word : words)
        if (word.box.height() > speck || word.text == "-" || word.text == "—" || word.text == "–")
            clean << word;
    QList<Run> runs = inRuns(clean);
    if (!title.document)
        for (Run &run : runs)
            withoutEdit(run);
    // The usual size of its sentences, and where they are.
    QList<double> sizes;
    qint64 all = 0;
    for (const Run &run : std::as_const(runs))
        if (run.prose) {
            all += run.words.size();
            for (int i = 0; i < run.words.size(); ++i)
                sizes << run.size;
        }
    const QList<QList<int>> rows = inRows(runs);
    double width = 0, height = 0;
    for (const Run &run : std::as_const(runs)) {
        width = qMax(width, run.box.right());
        height = qMax(height, run.box.bottom());
    }
    if (all < 12) {
        // A list or a few words. All there is to go by is that the page is
        // in the middle, under the browser's and the editor's bars.
        if (!title.browser)
            return words;
        int from = 0;
        for (int r = 0; r < rows.size() && runs.at(rows.at(r).first()).box.top() < qMax(height * 0.5, width * 0.25); ++r)
            if (isBar(rows.at(r), runs))
                from = r + 1;
        QList<RecognisedWord> out = spoken(title);
        const auto alone = out.size();
        for (int r = from; r < rows.size(); ++r)
            for (const int i : rows.at(r))
                if (runs.at(i).box.right() > width * 0.3 && runs.at(i).box.left() < width * 0.7)
                    for (RecognisedWord word : runs.at(i).words) {
                        ++word.block; // the title's is 0
                        out.append(word);
                    }
        return out.size() > alone ? out : words;
    }
    const double size = middle(sizes);

    // The browser's and the editor's bars are all at the top, and whatever is
    // over the last of them isn't the page, such as a document's long name.
    // Not past a heading, as a page can have a row of buttons under its own,
    // nor past two lines of text, which no bar has over it.
    if (framed && title.browser) {
        auto table = [&](int r) {
            return (r > 0 && sameCells(rows.at(r - 1), rows.at(r), runs, size))
                   || (r + 1 < rows.size() && sameCells(rows.at(r), rows.at(r + 1), runs, size));
        };
        int under = 0, lines = 0;
        for (int r = 0; r < rows.size() && runs.at(rows.at(r).first()).box.top() < size * 20; ++r) {
            if (std::any_of(rows.at(r).cbegin(), rows.at(r).cend(), [&](int i) {
                    return runs.at(i).words.size() > 1 && runs.at(i).size > size * 1.6 && runs.at(i).sure > 60;
                }))
                break;
            lines += std::any_of(rows.at(r).cbegin(), rows.at(r).cend(), [&](int i) { return runs.at(i).prose; });
            if (lines > 1)
                break;
            if (isBar(rows.at(r), runs) && !table(r))
                under = r + 1;
        }
        if (under > 0) {
            const double top = runs.at(rows.at(under - 1).first()).box.bottom();
            QList<RecognisedWord> below = clean;
            below.removeIf([&](const RecognisedWord &word) { return word.box.center().y() < top; });
            if (!below.isEmpty())
                return pick(below, title, false);
        }
    }

    // The column with the most of them over any one place.
    const double cell = qMax(1.0, size / 2);
    auto columnOf = [&](const QList<char> &taken, double *left, double *right) {
        QList<qint64> cover(int(width / cell) + 2, 0);
        for (int i = 0; i < runs.size(); ++i)
            if (runs.at(i).prose && !taken.at(i))
                for (int x = qMax(0, int(runs.at(i).box.left() / cell)); x <= int(runs.at(i).box.right() / cell); ++x)
                    cover[x] += runs.at(i).words.size();
        const auto most = std::max_element(cover.cbegin(), cover.cend());
        const double peak = (most - cover.cbegin()) * cell;
        QList<double> lefts, rights;
        qint64 count = 0;
        for (int i = 0; i < runs.size(); ++i) {
            const Run &run = runs.at(i);
            if (!run.prose || taken.at(i) || run.box.left() > peak + cell || run.box.right() < peak - cell)
                continue;
            count += run.words.size();
            for (int w = 0; w < run.words.size(); ++w) {
                lefts << run.box.left();
                rights << run.box.right();
            }
        }
        *left = middle(lefts, 0.02);
        *right = middle(rights, 0.98);
        return count;
    };
    QList<char> taken(runs.size(), 0);
    double left = 0, right = 0;
    qint64 most = columnOf(taken, &left, &right);
    QList<std::pair<double, double>> columns{{left, right}};
    // Another column with nearly as many is the text's too, as in a paper.
    for (int i = 0; i < runs.size(); ++i)
        taken[i] = shared(runs.at(i).box.left(), runs.at(i).box.right(), left, right) > runs.at(i).box.width() * 0.3;
    double otherLeft = 0, otherRight = 0;
    const qint64 second = columnOf(taken, &otherLeft, &otherRight);
    if (second >= 40 && second * 2 >= most && (otherRight - otherLeft) * 2 > right - left) {
        columns.append({otherLeft, otherRight});
        most += second;
    }
    // Spread all over the window, there is no telling what it is about.
    if (most * 2 < all)
        return words;
    for (Run &run : runs)
        run.out = std::none_of(columns.cbegin(), columns.cend(), [&](const std::pair<double, double> &column) {
            return within(run.box, column.first - size * 2, column.second + size * 2);
        });

    // Not in the text's column, and what it runs around in it.
    QList<char> panel(runs.size(), 0), aside(runs.size(), 0);
    for (const QList<int> &stack : inStacks(runs))
        if (stack.size() >= 3 && std::all_of(stack.cbegin(), stack.cend(), [&](int i) { return runs.at(i).out; }))
            for (const int i : stack)
                panel[i] = 1;
    if (columns.size() == 1) {
        // What the text runs around: beside its lines, and not in line with
        // them as the cells of a table are.
        const QList<QList<int>> stacks = inStacks(runs);
        QList<int> stackOf(runs.size(), -1);
        QList<int> amount;
        for (int s = 0; s < stacks.size(); ++s) {
            int count = 0;
            for (const int i : stacks.at(s)) {
                stackOf[i] = s;
                count += int(runs.at(i).words.size());
            }
            amount << count;
        }
        auto heads = [&](const Run &run) { return run.size > size * 1.1 && std::abs(run.box.left() - left) < size * 2; };
        // Whether a single line stands by itself, further from the text than
        // two words of it would.
        auto panelled = [&](int s) {
            const Run &run = runs.at(stacks.at(s).first());
            for (const int j : rows.at(run.row))
                if (&runs.at(j) != &run && !runs.at(j).out && runs.at(j).box.right() <= run.box.left()
                    && run.box.left() - runs.at(j).box.right() < size * 3)
                    return false;
            return run.box.left() > (left + right) / 2;
        };
        for (int s = 0; s < stacks.size(); ++s) {
            int next = 0, level = 0;
            QList<double> own, theirs;
            QRectF box, text; // of the stack, and of what it is beside
            bool smaller = true, sentences = false;
            for (const int i : stacks.at(s)) {
                const Run &run = runs.at(i);
                if (run.out)
                    continue;
                own << run.size;
                box |= run.box;
                sentences |= run.prose;
                bool counted = false;
                for (int r = qMax(0, run.row - 1); r <= qMin(int(rows.size()) - 1, run.row + 1); ++r)
                    for (const int j : rows.at(r)) {
                        const Run &other = runs.at(j);
                        if (j == i || other.out || (!other.prose && !heads(other)) || stackOf.at(j) == s || !beside(run.box, other.box) || counted
                            || shared(run.box.left(), run.box.right(), other.box.left(), other.box.right()) > 0)
                            continue;
                        counted = true;
                        ++next;
                        theirs << other.size;
                        text |= other.box;
                        smaller &= amount.at(s) <= amount.at(stackOf.at(j)) || run.box.width() < other.box.width();
                        level += std::abs(run.box.bottom() - other.box.bottom()) < size * 0.3;
                    }
            }
            // One line may be in line with the text's by chance, and one may
            // be out of it because of its letters.
            const bool apart = level * 5 < next * 4 && (own.size() > 1 || panelled(s));
            const bool caption = sentences && middle(own) < middle(theirs) * 0.8;
            if (next > 0 && smaller && next * 2 >= own.size() && (apart || caption)
                && shared(box.left(), box.right(), text.left(), text.right()) <= size)
                for (const int i : stacks.at(s))
                    aside[i] = runs[i].out = true;
        }
    }

    // What was read into a picture.
    for (Run &run : runs)
        run.out |= run.sure < 60 && run.words.size() <= 4 && !run.prose;

    // Rows of names, but for tables, whose rows have their cells in the same
    // places. What is beside the text has no part in its rows.
    QList<char> bar(rows.size(), 0);
    for (int r = 0; r < rows.size(); ++r) {
        QList<int> row, inside;
        for (const int i : rows.at(r)) {
            if (!panel.at(i) && !aside.at(i))
                row << i;
            if (!runs.at(i).out)
                inside << i;
        }
        bar[r] = isBar(row, runs) ? 2 : isBar(inside, runs) ? 1 : 0;
    }
    QList<char> table(rows.size(), 0);
    for (int r = 0; r + 1 < rows.size(); ++r)
        if (bar.at(r) && bar.at(r + 1) && sameCells(rows.at(r), rows.at(r + 1), runs, size))
            table[r] = table[r + 1] = 1;

    // The rows of the text's own column, from the top.
    QList<int> kept;
    int first = -1, last = -1; // of those with a sentence in them
    for (int r = 0; r < rows.size(); ++r) {
        bool any = false, prose = false;
        for (const int i : rows.at(r)) {
            any |= !runs.at(i).out;
            prose |= !runs.at(i).out && runs.at(i).prose;
        }
        if (!any)
            continue;
        if (prose) {
            if (first < 0)
                first = int(kept.size());
            last = int(kept.size());
        }
        kept << r;
    }
    if (first < 0)
        return words;

    auto say = [&](int k) {
        QString text;
        for (const int i : rows.at(kept.at(k)))
            if (!runs.at(i).out)
                text += (text.isEmpty() ? "" : " ") + written(runs.at(i));
        return text;
    };

    // Where it begins. The title, when it is there: the tallest of the lines
    // that say it, as a tab or a trail of links can say it too.
    const QStringList wanted = plain(title.text);
    static const QRegularExpression part(R"( [-–—|·•»] |: )");
    const QStringList shorter = plain(title.text.section(part, 0, 0));
    auto says = [&](const QStringList &line) {
        return matches(wanted, line) >= 0.7 || (shorter.size() >= 2 && matches(shorter, line) >= 0.9);
    };
    int begin = -1, named = -1;
    double tallest = 0;
    for (int k = 0; k < qMin(int(kept.size()), first + 12) && !wanted.isEmpty(); ++k)
        for (const int i : rows.at(kept.at(k))) {
            const Run &run = runs.at(i);
            if (run.out || run.size < size * 1.15 || run.size <= tallest * 1.1)
                continue;
            QStringList line = plain(written(run));
            for (int more = k + 1; !says(line) && more < qMin(int(kept.size()), k + 5); ++more)
                for (const int j : rows.at(kept.at(more)))
                    if (std::abs(runs.at(j).size - run.size) < run.size * 0.3
                        && std::abs(runs.at(j).box.left() - run.box.left()) < run.size * 1.5)
                        line += plain(written(runs.at(j)));
            if (says(line)) {
                begin = k;
                named = i;
                tallest = run.size;
            }
        }
    const bool titled = begin >= 0;
    if (titled) {
        // What is beside it, such as a button, isn't a part of it.
        for (const int i : rows.at(kept.at(begin)))
            runs[i].out |= i != named;
    } else {
        // Otherwise under the last bar over the text.
        begin = first;
        while (begin > 0 && (!bar.at(kept.at(begin - 1)) || table.at(kept.at(begin - 1))))
            --begin;
    }
    // Buttons to share it by and the like, between its lines: a few words
    // far apart. A line of code or of a list has its words closer or its own
    // signs, and in a document of the user's it is one they wrote.
    auto buttons = [&](int k) {
        static const QRegularExpression sign(R"([=;:{}()\[\]<>"/\\_#$%*+])");
        int items = 0;
        for (const int i : rows.at(kept.at(k))) {
            const Run &run = runs.at(i);
            if (run.out)
                continue;
            ++items;
            if (run.words.size() > 3 || sign.match(written(run)).hasMatch())
                return false;
        }
        return items >= 3;
    };
    QSet<int> dropped;
    for (int k = 0; k < kept.size(); ++k) {
        const bool names = bar.at(kept.at(k)) && !table.at(kept.at(k)) && k != begin;
        if (k < begin || (names && (k < first || (!title.document && buttons(k)))))
            dropped.insert(k);
    }

    // And where it ends.
    int end = int(kept.size());
    if (!title.document) {
        auto prose = [&](int k) {
            int words = 0;
            for (const int i : rows.at(kept.at(k)))
                words += !runs.at(i).out && runs.at(i).prose ? int(runs.at(i).words.size()) : 0;
            return words;
        };
        // At a notice of rights with hardly a sentence after it, and the
        // links over it.
        static const QRegularExpression rights(
            R"(©|\(c\) ?\d{4}|^copyright|creative commons|all rights reserved|todos os direitos reservados)",
            QRegularExpression::CaseInsensitiveOption);
        int after = 0;
        for (int k = end - 1; k > first; --k) {
            if (rights.match(say(k)).hasMatch())
                end = k;
            after += prose(k);
            if (after > qMax(60, int(most / 30)))
                break;
        }
        if (end < kept.size())
            while (end > first + 1 && prose(end - 1) == 0 && !endsSentence(say(end - 1)))
                --end;
        // Or at a bar after its last sentence.
        while (last > first && last >= end)
            --last;
        for (int k = last + 1; k < end; ++k)
            if (bar.at(kept.at(k)) && !table.at(kept.at(k)))
                end = k;
        // The sources of an article, in smaller letters, and all after them.
        static const QRegularExpression sources(
            R"(^(?:references|notes|footnotes|citations|notes and references|sources|bibliography|see also|referencias|notas|fontes|ver tambem|bibliografia)(?: ?[\[({|]\S*(?: \S{1,4})?)?$)",
            QRegularExpression::CaseInsensitiveOption);
        for (int k = first + 1; k < end; ++k) {
            if (!sources.match(bare(say(k)).trimmed()).hasMatch())
                continue;
            qint64 before = 0, small = 0, after = 0;
            for (int other = first; other < end; ++other)
                for (const int i : rows.at(kept.at(other))) {
                    const Run &run = runs.at(i);
                    if (run.out || !run.prose)
                        continue;
                    if (other < k)
                        before += run.words.size();
                    else
                        after += run.words.size();
                    small += other > k && run.size < size * 0.95 ? run.words.size() : 0;
                }
            if (before > 200 && small * 2 > after)
                end = k;
        }
    }

    QList<RecognisedWord> out;
    int line = 0, paragraph = 1;
    if (!titled && !wanted.isEmpty() && (title.document || title.browser)) {
        // Unless the text begins with it.
        QStringList start;
        for (int k = begin; k < qMin(end, begin + 14); ++k)
            start += plain(say(k));
        if (!(' ' + start.join(' ') + ' ').contains(' ' + wanted.mid(0, 6).join(' ') + ' '))
            out = spoken(title);
    }
    if (columns.size() > 1) {
        // In the order it was recognised, which follows the columns.
        QSet<int> rowsOut;
        for (int k = 0; k < kept.size(); ++k)
            if (dropped.contains(k) || k >= end)
                rowsOut.insert(kept.at(k));
        for (const Run &run : std::as_const(runs))
            if (!run.out && !rowsOut.contains(run.row))
                for (RecognisedWord word : run.words) {
                    ++word.block; // the title's is 0
                    out.append(word);
                }
        return out;
    }
    // One column, from top to bottom.
    auto limit = [&](const Run &run) {
        // How far right its line could have gone: to the column's edge, or
        // to what the text runs around there.
        double edge = right;
        for (int r = qMax(0, run.row - 3); r <= qMin(int(rows.size()) - 1, run.row + 3); ++r)
            for (const int i : rows.at(r))
                if (aside.at(i) && runs.at(i).box.left() > run.box.right())
                    edge = qMin(edge, runs.at(i).box.left() - size * 1.2);
        return edge;
    };
    const Run *before = nullptr;
    int was = -1, wasParagraph = -1;
    for (int k = begin; k < end; ++k) {
        if (dropped.contains(k))
            continue;
        ++line;
        bool start = true;
        for (const int i : rows.at(kept.at(k))) {
            const Run &run = runs.at(i);
            if (run.out)
                continue;
            for (RecognisedWord word : run.words) {
                if (start) {
                    // The line before ended for want of room for this word.
                    word.continues |= before && before->prose && !endsSentence(before->words.last().text)
                                      && run.box.top() - before->box.bottom() < size * 1.2
                                      && std::abs(run.size - before->size) < size * 0.25
                                      && before->box.right() + size * 0.4 + word.box.width() > limit(*before);
                    if (word.block != was || word.paragraph != wasParagraph) {
                        ++paragraph;
                        was = word.block;
                        wasParagraph = word.paragraph;
                    }
                }
                start = false;
                word.block = 1;
                word.paragraph = paragraph;
                word.line = line;
                out.append(word);
            }
            before = &run;
        }
    }
    return out;
}
