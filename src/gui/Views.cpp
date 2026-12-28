#include "Views.h"
#include "NotationPaths.h"
#include "MuseEngraving.h"
#include <cmath>
namespace mt
{
namespace
{
const QColor paper("#ffffff"), ink("#222727"), accent("#57adff"), noteBlue("#95c8ed");
constexpr int base = 131;
int noteY(int midi, bool flats = false)
{
    constexpr int steps[]{0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
    if (flats && midi && steps[midi % 12] == steps[(midi - 1) % 12])
        ++midi;
    return base - ((midi / 12 - 4) * 7 + steps[midi % 12] - 2) * 6;
}
int midiAt(int y)
{
    int pitch = 0;
    for (int i = 1; i < 128; ++i)
        if (qAbs(noteY(i) - y) < qAbs(noteY(pitch) - y))
            pitch = i;
    return pitch;
}
void text(QPainter &p, int x, int y, const QString &s, int width = 50)
{
    p.drawText(QRect(x - width / 2, y - 11, width, 22), Qt::AlignCenter, s);
}
void paintTechnique(QPainter &p, const Note &n, int x, int y, int end, int nextPitch)
{
    p.save();
    p.setPen(QPen(p.pen().color(), 1.5));
    int right = qBound(x + 16, end - 6, x + 64);
    if (n.technique == "Harmonic")
    {
        p.drawPolygon(QPolygon{QPoint(x, y - 6), QPoint(x + 5, y), QPoint(x, y + 6), QPoint(x - 5, y)});
    }
    else if (n.technique == "Staccato")
    {
        p.setBrush(p.pen().color());
        p.drawEllipse(QPoint(x, y), 2, 2);
    }
    else if (n.technique == "Fade in")
    {
        p.drawLine(x, y, right, y - 5);
        p.drawLine(x, y, right, y + 5);
    }
    else if (n.technique == "Tremolo bar")
    {
        p.drawPolyline(QPolygon{QPoint(x, y - 4), QPoint((x + right) / 2, y + 5), QPoint(right, y - 4)});
    }
    else if (n.technique == "Grace note")
    {
        p.setBrush(p.pen().color());
        p.drawEllipse(QPoint(x, y + 3), 4, 3);
        p.drawLine(x + 4, y + 3, x + 4, y - 10);
        p.drawLine(x - 1, y, x + 9, y - 6);
    }
    else if (n.technique == "Slide")
    {
        int rise = nextPitch >= n.pitch ? 5 : -5;
        p.drawLine(x, y + rise, right, y - rise);
    }
    else if (n.technique == "Bend")
    {
        QPainterPath bend;
        bend.moveTo(x, y + 6);
        bend.quadTo(right, y + 6, right, y - 8);
        p.drawPath(bend);
        p.drawLine(right - 4, y - 3, right, y - 8);
        p.drawLine(right + 4, y - 3, right, y - 8);
    }
    else if (n.technique == "Vibrato")
    {
        QPainterPath wave;
        wave.moveTo(x - 5, y);
        for (int i = x - 5; i < right; i += 10)
            wave.cubicTo(i + 3, y - 9, i + 7, y + 9, i + 10, y);
        p.drawPath(wave);
    }
    else if (n.technique == "Hammer-on" || n.technique == "Pull-off")
    {
        p.drawArc(QRect(x, y, right - x, 12), 0, 180 * 16);
        text(p, (x + right) / 2, y - 5, n.technique.left(1));
    }
    else
    {
        static const QMap<QString, QString> marks{
            {"Palm mute", "P.M."}, {"Let ring", "L.R."}, {"Tremolo picking", "///"}, {"Accent", ">"},
            {"Heavy accent", "^"}, {"Trill", "tr"}, {"Tapping", "T"}, {"Slap", "S"}, {"Pop", "P"},
            {"Natural harmonic", "N.H."}, {"Artificial harmonic", "AH"},
            {"Pinch harmonic", "P.H."}, {"Tapped harmonic", "T.H."}, {"Semi harmonic", "S.H."},
            {"Dead note", ""}, {"Ghost note", "( )"}};
        text(p, x, y, marks.value(n.technique, n.technique), 110);
    }
    p.restore();
}

int rowPitch(int y)
{
    return qBound(0, 127 - y / 18, 127);
}
QVector<Note> clipboard;
QVector<QVector<Note>> trackClipboard;
int clipboardStart = 0;
} // namespace

Canvas::Canvas(Document &doc, Display &display, View type) : d(doc), v(display), kind(type)
{
    if (kind == View::Staff)
    {
        engraving = new MuseEngraving(this);
        connect(engraving, &MuseEngraving::updated, this, [this] {
            resizeContent();
            update();
            focusNote();
        });
        connect(engraving, &MuseEngraving::failed, &d, &Document::warning);
    }
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setAttribute(Qt::WA_OpaquePaintEvent);
    connect(&d, &Document::changed, this, [this] {
        digits.invalidate();
        rangeAnchor = rangeEnd = -1;
        resizeContent();
        update();
    });
    connect(&d, &Document::moved, this, [this] {
        if (!extending)
            rangeAnchor = rangeEnd = -1;
        digits.invalidate();
        update();
    });
    resizeContent();
}
bool Canvas::engraved() const
{
    return engraving && v.showScore(d.track()) && engraving->ready();
}
double Canvas::staffScale() const
{
    return v.staffSize / 100. * (v.showScore(d.track()) && v.page ? v.zoom / 100. : 1.);
}
int Canvas::pitchY(int pitch) const
{
    return noteY(pitch, d.track().flats) + (engraved() && !d.track().guitar ? 42 : 0);
}
int Canvas::tabTop(int index) const
{
    return v.showScore(d.track()) ? qMax(base + 42, lowEdges[index] + 42) : 105;
}
int Canvas::staffBottom(int index) const
{
    if (!v.showTab(d.track()))
        return qMax(base + 12, lowEdges[index] + 10);
    return tabTop(index) + (d.track().strings() - 1) * v.tabSpacing;
}
int Canvas::rowHeight(int index) const
{
    return qCeil((topInset + staffBottom(index) + (v.showScore(d.track()) ? 24 : 54)) * staffScale());
}
int Canvas::rowAtY(int y) const
{
    auto next = std::upper_bound(rowOffsets.begin(), rowOffsets.end(), y);
    return qBound(0, int(next - rowOffsets.begin()) - 1, int(systemStarts.size()) - 1);
}
void Canvas::layoutStaff()
{
    rhythm.rebuild(d.score, d.track());
    if (v.viewportWidth > 0 && v.showScore(d.track()))
    {
        int width = qRound(v.viewportWidth * 10000. / (v.staffSize * v.zoom)) - 70;
        if (v.page)
            engraving->request(d.score, d.part, rhythm, qMax(300, width), v.measures);
        else
        {
            int quarters = qBound(4, d.score.end() / quarter, 48);
            engraving->request(d.score, d.part, rhythm, qBound(650, quarters * v.zoom, 5400), 0);
        }
    }
    else
        engraving->reset();
    topInset = d.score.chords.isEmpty() ? 0 : 26;
    if (v.showScore(d.track()))
        for (const auto &note : std::as_const(rhythm.notes))
        {
            int y = pitchY(note.pitch);
            topInset = qMax(topInset, 55 - y);
        }
    systemStarts = {0};
    columns.clear();
    headerAccidentals.clear();
    if (engraved())
    {
        systemStarts = engraving->starts();
        return;
    }
    if (v.showScore(d.track()))
        for (const auto &note : std::as_const(rhythm.notes))
            if (pitchName(note.pitch).contains('#'))
                headerAccidentals[note.tick] += 11;
    if (!v.page)
        return;

    // TuxGuitar's duration widths in screen pixels, scaled with staff size and zoom.
    const double factor = v.staffSize / 67. * v.zoom / 100.;
    QMap<int, int> padding;
    for (int tick : std::as_const(rhythm.beats))
        padding[tick];
    for (const auto &note : std::as_const(rhythm.notes))
    {
        int &space = padding[note.tick];
        if (v.showScore(d.track()) && pitchName(note.pitch).contains('#'))
            space += 11;
    }
    const QFontMetrics chords(QFont("Segoe UI", 10));
    for (auto it = d.score.chords.cbegin(); it != d.score.chords.cend(); ++it)
        padding[it.key()];
    double x = 0;
    for (int bar = 0; bar < d.score.bars.size(); ++bar)
    {
        int start = d.score.boundaries[bar], end = d.score.boundaries[bar + 1];
        auto first = padding.lowerBound(start);
        bool empty = rhythm.rests.contains(start) && (std::next(first) == padding.end() || std::next(first).key() >= end);
        padding[start];
        if (!empty)
            for (int t = start + quarter; t < end; t += quarter)
                padding[t];
        for (auto it = padding.lowerBound(start); it != padding.end() && it.key() < end; ++it)
        {
            int tick = it.key();
            auto next = std::next(it);
            int duration = (next == padding.end() ? end : qMin(end, next.key())) - tick;
            if (tick != start)
                x += it.value() * factor;
            else if (tick > 0)
                x += qMax(0, it.value() - 11) * factor;
            columns[tick] = x;
            double space = duration >= quarter ? 30 : duration >= 240 ? 25 : duration >= 120 ? 21 :
                           duration >= 60 ? 20 : duration >= 30 ? 19 : 18;
            if (d.score.chords.contains(tick))
                space = qMax(space, (chords.horizontalAdvance(d.score.chords.value(tick)) + 9) * .76);
            x += space * factor;
        }
        x += (empty ? 10 : 26) * factor;
        const double available = qMax(230, v.viewportWidth - staffOrigin(systemStarts.last()) - 24);
        if (start > systemStarts.last() && (x - columns.value(systemStarts.last()) > available ||
                                           bar - d.score.barAt(systemStarts.last()) >= v.measures))
            systemStarts.append(start);
    }
    columns[d.score.end()] = x;
}
double Canvas::column(int tick) const
{
    if (!v.page)
        return tick * v.scale();
    auto right = columns.lowerBound(tick);
    if (right == columns.end())
        return columns.last();
    if (right == columns.begin() || right.key() == tick)
        return right.value();
    auto left = std::prev(right);
    return left.value() + (right.value() - left.value()) * (tick - left.key()) / (right.key() - left.key());
}
int Canvas::rowIndex(int tick) const
{
    return int(std::upper_bound(systemStarts.begin(), systemStarts.end(), tick) - systemStarts.begin()) - 1;
}
int Canvas::rowStart(int index) const
{
    return systemStarts[index];
}
int Canvas::rowEnd(int index) const
{
    return systemStarts.value(index + 1, d.score.end());
}
double Canvas::rowScale(int index) const
{
    if (!v.page)
        return 1;
    double natural = column(rowEnd(index)) - column(rowStart(index));
    double stretch = qMax(1., (v.viewportWidth - staffOrigin(rowStart(index)) - 24.) / qMax(1., natural));
    return rowEnd(index) == d.score.end() ? qMin(stretch, 1.35) : stretch;
}
int Canvas::staffOrigin(int start) const
{
    const int minimum = v.page ? qRound(181 * v.staffSize / 100.) : v.origin();
    // Clef, stacked meter and accidental columns are painted in scaled staff coordinates.
    const int header = qCeil((181 + headerAccidentals.value(start)) * staffScale());
    return qMax(minimum, header);
}
int Canvas::staffX(int tick, int index) const
{
    if (engraved())
        return qRound(engraving->x(tick, index) * staffScale());
    int origin = staffOrigin(rowStart(index));
    return origin + qRound((column(tick) - column(rowStart(index))) * rowScale(index));
}
QPoint Canvas::scorePoint(QPoint pt) const
{
    int index = rowAtY(pt.y());
    int low = rowStart(index), high = rowEnd(index) - 1;
    while (low < high)
    {
        int mid = low + (high - low) / 2;
        if (staffX(mid, index) < pt.x())
            low = mid + 1;
        else
            high = mid;
    }
    return {low, qRound((pt.y() - rowOffsets[index]) / staffScale()) - topInset};
}
int Canvas::staffTick(QPoint point) const
{
    int index = rowAtY(point.y());
    int tick = scorePoint(point).x();
    auto next = std::lower_bound(rhythm.beats.cbegin(), rhythm.beats.cend(), tick);
    int nearest = *next;
    if (next != rhythm.beats.cbegin() && tick - *std::prev(next) < nearest - tick)
        nearest = *std::prev(next);
    if (nearest < rowEnd(index) && qAbs(staffX(nearest, index) - point.x()) <= 7)
        return nearest;
    int start = rowStart(index);
    return qBound(start, start + snap(tick - start, d.grid), rowEnd(index) - 1);
}
void Canvas::selectThrough(int tick)
{
    if (rangeAnchor < 0)
        rangeAnchor = d.tick;
    rangeEnd = tick;
    d.tick = tick;
    d.selection.clear();
    for (const auto &note : std::as_const(rhythm.notes))
        if (note.tick >= qMin(rangeAnchor, tick) && note.tick <= qMax(rangeAnchor, tick))
            d.selection.insert(note.id);
    QScopedValueRollback guard(extending, true);
    emit d.moved();
}
void Canvas::resizeContent()
{
    if (kind == View::Neck)
    {
        setMinimumSize(580, 24 + 17 * d.track().strings());
        return;
    }
    if (kind == View::Staff)
    {
        layoutStaff();
        int rows = systemStarts.size();
        int w = qMax(v.viewportWidth, 380);
        for (int i = 0; i < rows; ++i)
            w = qMax(w, 24 + staffX(rowEnd(i), i));
        lowEdges.fill(base, rows);
        if (v.showScore(d.track()))
            for (const auto &note : std::as_const(rhythm.notes))
            {
                int &edge = lowEdges[rowIndex(note.tick)];
                edge = qMax(edge, pitchY(note.pitch));
            }
        rowOffsets = {0};
        for (int i = 0; i < rows; ++i)
            rowOffsets.append(rowOffsets.last() + rowHeight(i));
        setFixedSize(w, rowOffsets.last());
        return;
    }
    if (kind == View::Roll)
    {
        dragNotes.clear();
        layoutUnisons(d.track().notes);
    }
    setFixedSize(qMax(380, v.x(d.score.end()) + 36), kind == View::Roll   ? 128 * 18
                                                     : kind == View::Lane ? 86
                                                                          : 342);
}
int Canvas::linkedScroll(int offset, bool fromStaff) const
{
    if (v.page || offset == 0)
        return offset;
    if (!engraved())
        return offset;
    const int anchor = v.origin();
    if (fromStaff)
        return v.x(scorePoint({offset + anchor, 0}).x()) - anchor;
    return staffX(v.time(offset + anchor), 0) - anchor;
}

void Canvas::focusNote()
{
    if (auto area = qobject_cast<QScrollArea *>(parentWidget() ? parentWidget()->parentWidget() : nullptr))
    {
        int tick = v.playhead >= 0 ? v.playhead : d.tick;
        int i = rowIndex(tick);
        if (kind == View::Staff)
        {
            int y = rowHeight(i) / 2;
            int margin = rowHeight(i) / 2;
            if (rowHeight(i) > area->viewport()->height())
            {
                int cursorY = d.tab ? tabTop(i) + v.tabSpacing * d.string : pitchY(d.pitch);
                y = qRound((topInset + cursorY) * staffScale());
                margin = 25;
            }
            area->ensureVisible(staffX(tick, i), rowOffsets[i] + y, 65, margin);
        }
        else
            area->ensureVisible(v.x(tick), row(d.pitch) + 9, 80, 50);
    }
}

void Canvas::layoutUnisons(const QVector<Note> &source)
{
    unisonRows.clear();
    if (!d.track().guitar)
        return;
    QHash<int, QVector<const Note *>> pitches;
    for (const auto &note : source)
        if (note.string >= 0)
            pitches[note.pitch].append(&note);
    for (auto &notes : pitches)
    {
        std::stable_sort(notes.begin(), notes.end(), [](auto a, auto b) { return a->start() < b->start(); });
        QVector<int> ends;
        int first = 0;
        auto finish = [&](int limit) {
            if (ends.size() > 1)
                for (int i = first; i < limit; ++i)
                    unisonRows[notes[i]->id].second = int(ends.size());
            else if (first < limit)
                unisonRows.remove(notes[first]->id);
            first = limit;
            ends.clear();
        };
        for (int i = 0; i < notes.size(); ++i)
        {
            const Note &n = *notes[i];
            if (std::all_of(ends.begin(), ends.end(), [&](int end) { return end <= n.start(); }))
                finish(i);
            int lane = 0;
            while (lane < ends.size() && ends[lane] > n.start())
                ++lane;
            if (lane == ends.size())
                ends.append(0);
            ends[lane] = n.start() + n.duration();
            unisonRows.insert(n.id, {lane, 1});
        }
        finish(int(notes.size()));
    }
}

QRect Canvas::box(const Note &n) const
{
    const auto [lane, count] = unisonRows.value(n.id, {0, 1});
    int top = lane * 17 / count;
    int height = qMax(1, (lane + 1) * 17 / count - top - 1);
    return {v.x(n.start()), row(n.pitch) + 1 + top, qMax(4, qRound(n.duration() * v.scale()) - 1), height};
}
QString Canvas::label(const Note &n) const
{
    if (!d.track().guitar)
        return pitchName(n.pitch);
    if (n.string < 0)
        return "?";
    QString number = QString::number(n.string + 1);
    QString letter = pitchName(d.track().tuning[n.string], d.track().flats).remove(QRegularExpression("-?[0-9]+$"));
    if (n.string == 0)
        letter = letter.toLower();
    QString fret = QString::number(d.track().tabFret(n));
    if (v.labels == 1)
        return letter + fret;
    if (v.labels == 2)
        number += letter;
    return number + ":" + fret;
}
void Canvas::paintEvent(QPaintEvent *e)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QRect area = e->rect();
    p.fillRect(area, kind == View::Staff ? paper
                                         : QColor(v.light ? "#edf1f4" : "#1f1f1f"));
    if (kind == View::Neck)
    {
        neck(p);
        return;
    }
    if (kind == View::Staff)
    {
        for (int i = rowAtY(area.top()); i <= rowAtY(area.bottom());
             ++i)
        {
            p.save();
            p.translate(0, rowOffsets[i]);
            p.scale(staffScale(), staffScale());
            p.setClipRect(0, 0, qCeil(width() / staffScale()), qCeil(rowHeight(i) / staffScale()));
            p.translate(0, topInset);
            staff(p, area, i);
            p.restore();
        }
        return;
    }
    else
    {
        if (kind == View::Roll)
            piano(p, area);
        else
            lane(p);
    }
    int x = v.x(v.playhead < 0 ? d.tick : v.playhead);
    p.setPen(QPen(v.playhead >= 0 ? accent : QColor(0, 120, 212, 150), v.playhead >= 0 ? 2 : 1));
    p.drawLine(x, kind == View::Staff ? 38 : 0, x, height());
}

void Canvas::staff(QPainter &p, QRect area, int index)
{
    int start = rowStart(index), end = rowEnd(index);
    const QRect pixels = area;
    area = QTransform::fromScale(1. / staffScale(), 1).mapRect(area);
    auto xpos = [&](int tick) {
        return qRound(staffX(tick, index) / staffScale());
    };
    const bool score = v.showScore(d.track()), tab = v.showTab(d.track());
    const int bottom = staffBottom(index);
    const int top = score ? base - 48 : tabTop(index);
    const int cursor = v.playhead;
    const int active = cursor >= 0 && cursor < d.score.end() ? rhythm.beatAt(cursor) : -1;
    // Selection edges and caret geometry follow TuxGuitar's TGMeasureImpl and Caret (2b52b5f8).
    if (rangeAnchor >= 0)
    {
        int first = qMin(rangeAnchor, rangeEnd), last = qMax(rangeAnchor, rangeEnd);
        if (first < end && last >= start)
        {
            int left = first < start ? 34 : xpos(first) - 14;
            int right = last >= end ? xpos(end) - 18 : xpos(last) + 14;
            p.setPen(QPen(QColor("#247bc0"), 0));
            p.setBrush(QColor(48, 148, 235, 40));
            p.drawRect(QRect(left, top - 13, right - left, bottom - top + 26));
            p.setBrush(Qt::NoBrush);
        }
    }
    if (cursor >= start && cursor < end)
    {
        int bar = d.score.barAt(cursor);
        int left = d.score.boundaries[bar] == start ? 34 : xpos(d.score.boundaries[bar]) - 18;
        int right = xpos(d.score.boundaries[bar + 1]) - 18;
        if (engraved())
        {
            left = engraving->barX(bar, index);
            right = engraving->barX(bar + 1, index);
        }
        p.fillRect(left, top - 12, right - left, bottom - top + 24, QColor(255, 210, 65, 42));
        if (v.highlightBeat)
            p.fillRect(xpos(active) - 12, top - 12, 24, bottom - top + 24, QColor(255, 183, 33, 92));
        p.setPen(QPen(accent, 2));
        p.drawLine(xpos(cursor), top - 12, xpos(cursor), bottom + 12);
    }
    static const int fontId = QFontDatabase::addApplicationFont(":/Leland.otf");
    QFont music(QFontDatabase::applicationFontFamilies(fontId).value(0, "Leland"));
    music.setPixelSize(48);
    QFont small("Segoe UI", 8), number("Segoe UI", 9);
    auto shape = [&](const QPainterPath &path, int x, int y, double height) {
        const auto bounds = path.boundingRect();
        QTransform transform;
        transform.translate(x, y);
        transform.scale(height / bounds.height(), height / bounds.height());
        transform.translate(-bounds.center().x(), -bounds.center().y());
        p.fillPath(transform.map(path), p.pen().color());
    };
    auto symbol = [&](int code, int x, int y) {
        p.setFont(music);
        QString glyph = QChar(code);
        p.drawText(QPointF(x - p.fontMetrics().horizontalAdvance(glyph) / 2., y), glyph);
    };
    p.setPen(ink);
    const int margin = 34;
    const int right = engraved() ? engraving->barX(d.score.barAt(end - 1) + 1, index)
                                 : qCeil(width() / staffScale()) - 10;
    if (engraved())
        engraving->draw(p, index, top, tab ? tabTop(index) - 18 : bottom + 14);
    p.setPen(QPen(QColor("#757575"), 0));
    p.setRenderHint(QPainter::Antialiasing, false);
    if (score && !engraved())
        for (int i = 0; i < 5; ++i)
            p.drawLine(margin, base - 12 * i, right, base - 12 * i);
    if (tab)
        for (int s = 0; s < d.track().strings(); ++s)
            p.drawLine(margin, tabTop(index) + v.tabSpacing * s, right, tabTop(index) + v.tabSpacing * s);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::black);
    if (score && !engraved())
        shape(notation::treble, 68, base - 24, 74);
    else if (!score)
    {
        p.setFont(QFont("Segoe UI", 11, QFont::Bold));
        text(p, 68, (tabTop(index) + bottom) / 2, "TAB");
    }
    if (!index)
    {
        shape(notation::note, 60, 62, 6);
        p.drawLine(64, 61, 64, 38);
        p.setFont(number);
        p.drawText(70, 62, QString("= %1").arg(d.score.bars.first().tempo ? d.score.bars.first().tempo : d.score.bpm));
        if (d.track().guitar && d.track().showTuning && !d.track().tuningLabel.isEmpty())
            p.drawText(125, 25, d.track().tuningLabel);
    }
    auto barLine = [&](int x, bool opening, bool closing) {
        p.save();
        p.setRenderHint(QPainter::Antialiasing, false);
        auto segment = [&](int top, int bottomY) {
            p.fillRect(QRectF(x, top, 1.7, bottomY - top + 1), Qt::black);
            if (opening || closing)
                p.fillRect(QRectF(x + (opening ? 4 : -6), top, 4.5, bottomY - top + 1), Qt::black);
        };
        if (score && !engraved())
            segment(base - 48, base);
        if (tab)
            segment(tabTop(index), bottom);
        p.restore();
    };
    struct Stem
    {
        int highest = 1000, lowest = -1000;
        bool drawn = false, beamed = false, up = true;
        int beamY = 0, tuplet = 0;
    };
    QMap<std::tuple<int, int, int>, Stem> stems;
    auto firstNote = std::lower_bound(rhythm.notes.cbegin(), rhythm.notes.cend(), start,
                                      [](const Note &note, int tick) { return note.tick < tick; });
    auto lastNote = std::lower_bound(firstNote, rhythm.notes.cend(), end,
                                     [](const Note &note, int tick) { return note.tick < tick; });
    QList<const Note *> notes;
    for (auto it = firstNote; it != lastNote; ++it)
    {
        const auto &n = *it;
        if (!v.page && (xpos(n.tick + n.length) < area.left() - 450 || xpos(n.tick) > area.right() + 450))
            continue;
        notes.append(&n);
        if (engraved())
            continue;
        auto &stem = stems[{n.tick, n.voice, n.length}];
        stem.tuplet = n.tuplet;
        stem.highest = qMin(stem.highest, pitchY(n.pitch));
        stem.lowest = qMax(stem.lowest, pitchY(n.pitch));
    }
    // Each voice has its own rhythmic groups. A rest or beat boundary breaks the beam.
    using StemKey = std::tuple<int, int, int>;
    QMap<std::pair<int, int>, QVector<StemKey>> groups;
    for (auto it = stems.cbegin(); it != stems.cend(); ++it)
    {
        auto [tick, voice, length] = it.key();
        if (tick < start || !writtenDuration(length, it.value().tuplet).flags())
            continue;
        int bar = d.score.barAt(tick);
        auto meter = d.score.bars[bar];
        int pulse = 4 * quarter / meter.unit;
        if (meter.unit == 8 && meter.beats >= 6 && meter.beats % 3 == 0)
            pulse *= 3;
        int beat = tick - (tick - d.score.boundaries[bar]) % pulse;
        groups[{voice, beat}].append(it.key());
    }
    // A group shares one number across adjacent stems of the same voice and value.
    struct TupletGroup
    {
        int start, until, count, value, highest, size;
    };
    QMap<int, TupletGroup> pending;
    auto paintTuplet = [&](const TupletGroup &group) {
        int left = xpos(group.start) - 6;
        int right = xpos(group.until) - 10;
        int centre = group.size == 1 ? left + 6 : (left + right) / 2;
        int y = score ? qMin(base - 66, group.highest - 44) : bottom + 42;
        p.setFont(small);
        p.setPen(ink);
        text(p, centre, y, QString::number(group.count));
        if (right - left > 32 && group.size > 1)
        {
            int hook = score ? 5 : -5;
            p.drawLine(left, y, centre - 10, y);
            p.drawLine(centre + 10, y, right, y);
            p.drawLine(left, y, left, y + hook);
            p.drawLine(right, y, right, y + hook);
        }
    };
    for (auto it = stems.cbegin(); it != stems.cend(); ++it)
    {
        auto [tick, voice, length] = it.key();
        auto duration = writtenDuration(length, it.value().tuplet);
        auto prior = pending.find(voice);
        if (prior != pending.end() &&
            (prior->until != tick || prior->count != duration.tuplet || prior->size == prior->count ||
             prior->value != duration.ticks || d.score.barAt(prior->start) != d.score.barAt(tick)))
        {
            paintTuplet(prior.value());
            pending.erase(prior);
        }
        if (!duration.tuplet)
            continue;
        if (!pending.contains(voice))
            pending[voice] = {tick, tick, duration.tuplet, duration.ticks, it.value().highest, 0};
        auto &group = pending[voice];
        group.highest = qMin(group.highest, it.value().highest);
        group.until = tick + length;
        ++group.size;
    }
    for (const auto &group : std::as_const(pending))
        paintTuplet(group);
    for (const auto &group : std::as_const(groups))
    {
        for (int begin = 0; begin < group.size();)
        {
            int stop = begin + 1;
            while (stop < group.size() && std::get<0>(group[stop - 1]) + std::get<2>(group[stop - 1]) ==
                                           std::get<0>(group[stop]))
                ++stop;
            if (stop - begin >= 2)
            {
                int high = 1000, low = -1000;
                for (int j = begin; j < stop; ++j)
                {
                    auto &stem = stems[group[j]];
                    high = qMin(high, stem.highest);
                    low = qMax(low, stem.lowest);
                }
                bool up = std::get<1>(group[begin]) == 1 ? high + low > 2 * (base - 24) :
                                                           std::get<1>(group[begin]) % 2;
                if (!score)
                    up = false;
                int beamY = !score ? bottom + 32 : up ? high - 32 : low + 32;
                auto beamX = [&](int j) { return xpos(std::get<0>(group[j])) + (up ? 7 : -7); };
                auto levels = [&](int j) {
                    int length = std::get<2>(group[j]);
                    return writtenDuration(length, stems.value(group[j]).tuplet).flags();
                };
                for (int j = begin; j < stop; ++j)
                {
                    auto &stem = stems[group[j]];
                    stem.beamed = true;
                    stem.up = up;
                    stem.beamY = beamY;
                    for (int level = 0; level < levels(j); ++level)
                    {
                        int right = beamX(j);
                        if (j + 1 < stop && levels(j + 1) > level)
                            right = beamX(j + 1);
                        else if (j == begin || levels(j - 1) <= level)
                            right += j == begin ? 9 : -9;
                        else
                            continue;
                        int y = beamY + (up ? 1 : -1) * level * 7;
                        p.fillRect(QRect(qMin(beamX(j), right), y - 2, qAbs(right - beamX(j)) + 1, 4), ink);
                    }
                }
            }
            begin = stop;
        }
    }
    QMap<std::pair<int, int>, int> accidental;
    QHash<int, int> paddingForAccidentals;
    for (auto note : std::as_const(notes))
        if (score && pitchName(note->pitch).contains('#'))
            paddingForAccidentals[note->tick] += 11;
    auto visibleBar = [&](int x) {
        return d.score.barAt(engraved() ? scorePoint({x, 0}).x() : v.time(x));
    };
    int first = v.page ? d.score.barAt(start) : visibleBar(pixels.left() - 40);
    int last = v.page ? d.score.barAt(end - 1) : visibleBar(pixels.right() + 40);
    for (int i = first; i <= last; ++i)
    {
        auto bar = d.score.bars[i];
        int tick = d.score.boundaries[i], left = xpos(tick) - 18;
        left -= qMax(0, paddingForAccidentals.value(tick) - 11);
        if (tick == start)
            left = margin;
        if (engraved())
            left = engraving->barX(i, index);
        p.setPen(ink);
        barLine(left, tick == 0 || bar.begin, false);
        p.setFont(small);
        QString name = QString::number(i + 1);
        auto repeatDots = [&](int x) {
            p.save();
            p.setBrush(ink);
            auto dots = [&](int y) {
                for (int dy : {-6, 6})
                    p.drawEllipse(QPoint(x, y + dy), 2, 2);
            };
            if (score && !engraved())
                dots(base - 24);
            if (tab)
                dots((tabTop(index) + bottom) / 2);
            p.restore();
        };
        if (bar.begin)
            repeatDots(left + 12);
        if (bar.ending)
        {
            int y = top - 32;
            int rightEdge = xpos(tick + bar.length()) - 18;
            p.setPen(ink);
            p.drawLine(left, y, rightEdge, y);
            if (!i || d.score.bars[i - 1].ending != bar.ending || tick == start)
            {
                p.drawLine(left, y, left, y + 12);
                p.drawText(left + 5, y + 13, QString::number(bar.ending) + ".");
            }
            if (bar.repeat)
                p.drawLine(rightEdge, y, rightEdge, y + 12);
        }
        if (bar.tempo && i > 0)
            name += "  " + QString::number(bar.tempo) + " bpm";
        p.setPen(QColor("#a32b2b"));
        p.drawText(left, tick == start ? top - 16 : top - 5, name);
        p.setPen(ink);
        int meterY = score ? base - 24 : (tabTop(index) + bottom) / 2;
        if (!engraved() && (tick == start || bar.beats != d.score.bars[i - 1].beats || bar.unit != d.score.bars[i - 1].unit))
        {
            p.setFont(QFont("Georgia", 15, QFont::Bold));
            if (tick != start)
                p.drawText(left + 6, top - 18, QString("%1/%2").arg(bar.beats).arg(bar.unit));
            else
            {
                if (bar.beats < 10 && bar.unit < 10)
                {
                    symbol(0xe080 + bar.beats, 132, meterY - 12);
                    symbol(0xe080 + bar.unit, 132, meterY + 12);
                }
                else
                {
                    text(p, 132, meterY - 12, QString::number(bar.beats));
                    text(p, 132, meterY + 12, QString::number(bar.unit));
                }
            }
        }
        if (bar.repeat)
        {
            int closing = engraved() ? engraving->barX(i + 1, index) : xpos(tick + bar.length()) - 18;
            barLine(closing, false, true);
            repeatDots(closing - 12);
        }
    }
    for (auto it = rhythm.rests.lowerBound(start); !engraved() && it != rhythm.rests.end() && it.key() < end; ++it)
    {
        int x = xpos(it.key());
        if (x < area.left() - 20 || x > area.right() + 20)
            continue;
        p.setPen(it.key() == active ? QColor("#c14016") : ink);
        int y = score ? base - 24 : bottom + 24;
        auto duration = writtenDuration(it.value());
        if (duration.ticks >= 2 * quarter)
            p.fillRect(x - 6, y - (duration.ticks >= 4 * quarter ? 12 : 5), 12, 5, p.pen().color());
        else if (duration.flags())
            symbol(0xe4e5 + duration.flags(), x, y);
        else
            shape(notation::quarter, x, y, 33);
        if (duration.dotted)
            p.drawEllipse(QPoint(x + 12, y - 4), 1, 1);
    }
    p.setPen(ink);
    for (auto it = d.score.chords.cbegin(); it != d.score.chords.cend(); ++it)
    {
        if (it.key() < start || it.key() >= end)
            continue;
        p.setFont(QFont("Segoe UI", 10));
        p.drawText(xpos(it.key()) - 6, 19 - topInset, it.value());
    }
    p.setPen(ink);
    barLine(xpos(end) - 18, false, end == d.score.end());
    QMap<int, QVector<int>> accidentalColumns;
    // Chord tones share the same column. Reserve the bottom row for let ring.
    QHash<int, QStringList> columnEffects;
    for (const auto *note : std::as_const(notes))
        for (const auto &effect : note->effects())
        {
            auto &column = columnEffects[note->tick];
            if (!column.contains(effect))
                column.append(effect);
        }
    QHash<int, QSet<QString>> drawnEffects;
    for (const auto *note : std::as_const(notes))
    {
        const Note &n = *note;
        int x = xpos(n.tick), y = pitchY(n.pitch);
        auto position = std::make_pair(d.score.barAt(n.tick), y);
        int alteration = pitchName(n.pitch).contains('#') ? (d.track().flats ? -1 : 1) : 0;
        bool changed = accidental.value(position) != alteration;
        accidental[position] = alteration;
        if (x < area.left() - qMax(60, xpos(n.tick + n.length) - x) || x > area.right() + 20)
            continue;
        bool selected = d.selection.contains(n.id);
        bool playing =
            v.midiPlayback ? v.sounding.contains(n.id) : cursor >= n.start() && cursor < n.start() + n.duration();
        if (rhythm.splitIds.contains(n.id))
            playing = playing && cursor >= n.tick && cursor < n.tick + n.length;
        QColor color = playing                            ? QColor("#c14016")
                       : selected                         ? QColor("#005ca8")
                       : n.string < 0 && d.track().guitar ? QColor("#b33843")
                                                          : ink;
        p.setPen(color);
        auto duration = writtenDuration(n.length, n.tuplet);
        int tieWidth = qMax(8, xpos(n.tick + n.length) - x - (n.tick + n.length == end ? 27 : 6));
        auto &stem = stems[{n.tick, n.voice, n.length}];
        if (engraved())
        {
            stem.highest = y;
            if (playing || selected)
            {
                p.save();
                p.setPen(QPen(color, 1.5));
                QColor tint = color;
                tint.setAlpha(65);
                p.setBrush(tint);
                p.drawEllipse(QPoint(x, y), 10, 8);
                p.restore();
            }
        }
        else if (score)
        {
            for (int line = base + 12; line <= y; line += 12)
                p.drawLine(x - 11, line, x + 11, line);
            for (int line = base - 60; line >= y; line -= 12)
                p.drawLine(x - 11, line, x + 11, line);
            if (changed)
            {
                auto &occupiedColumns = accidentalColumns[n.tick];
                int slot = 0;
                while (slot < occupiedColumns.size() && qAbs(occupiedColumns[slot] - y) < 28)
                    ++slot;
                if (slot == occupiedColumns.size())
                    occupiedColumns.append(y);
                else
                    occupiedColumns[slot] = y;
                shape(alteration == 0  ? notation::natural
                      : alteration < 0 ? notation::flat
                                       : notation::sharp,
                      x - 14 - 11 * slot, y - (alteration < 0 ? 5 : 0), 26);
            }
            int value = duration.ticks;
            if (n.hasEffect("Dead note"))
                symbol(0xe0a9, x, y);
            else if (n.technique.contains("harmonic", Qt::CaseInsensitive))
                symbol(0xe0db, x, y);
            else if (value >= 2 * quarter)
                symbol(value >= 4 * quarter ? 0xe0a2 : 0xe0a3, x, y);
            else
                shape(notation::note, x, y, 11);
            bool up = n.voice == 1 ? stem.highest + stem.lowest > 2 * (base - 24) : n.voice % 2;
            if (stem.beamed)
                up = stem.up;
            int sx = x + (up ? 7 : -7), ey = stem.beamed ? stem.beamY : up ? stem.highest - 34 : stem.lowest + 34;
            if (value < 4 * quarter && !stem.drawn)
            {
                p.setPen(QPen(color, 1.3));
                p.drawLine(sx, up ? stem.lowest : stem.highest, sx, ey);
                if (value < quarter && !stem.beamed)
                {
                    int flags = duration.flags();
                    for (int flag = 0; flag < flags; ++flag)
                        shape(up ? notation::footer_up : notation::footer_down, sx + 5,
                              ey + (up ? 1 : -1) * (11 + flag * 6), 23);
                }
            }
            p.setFont(small);
            if (duration.dotted)
                p.drawEllipse(QPoint(x + 12, y - 3), 1, 1);
            if (n.tie)
                p.drawArc(QRect(x, y - 2, tieWidth, 16), 180 * 16, 180 * 16);
        }
        else if (!stem.drawn)
        {
            int endY = bottom + 32;
            if (duration.ticks < 4 * quarter)
                p.drawLine(x - 7, bottom + (duration.ticks >= 2 * quarter ? 21 : 10), x - 7, endY);
            if (!stem.beamed)
                for (int flag = 0; flag < duration.flags(); ++flag)
                    p.drawLine(x - 7, endY - 6 * flag, x + 2, endY - 5 - 6 * flag);
            if (duration.dotted)
                p.drawEllipse(QPoint(x + 2, endY - 9), 1, 1);
        }
        stem.drawn = true;
        if (!n.technique.isEmpty())
        {
            p.setFont(small);
            const int baseline = tab ? tabTop(index) - 15 : qMin(base - 68, stem.highest - 44);
            auto &drawn = drawnEffects[n.tick];
            const auto &column = columnEffects[n.tick];
            Note mark = n;
            for (const auto &effect : n.effects())
            {
                if (drawn.contains(effect))
                    continue;
                drawn.insert(effect);
                int row = drawn.size() - 1;
                if (column.contains("Let ring"))
                    row = effect == "Let ring" ? 0 : drawn.size() - drawn.contains("Let ring");
                const int markY = baseline - row * p.fontMetrics().height();
                mark.technique = effect;
                paintTechnique(p, mark, x, markY, xpos(n.tick + n.length), rhythm.nextPitch.value(n.id, n.pitch));
            }
        }
        if (tab && n.string >= 0)
        {
            int ty = tabTop(index) + n.string * v.tabSpacing;
            p.setFont(number);
            const int stopped = d.track().tabFret(n);
            auto fret = QString::number(stopped);
            QString touch;
            if (n.hasEffect("Dead note"))
                fret = "x";
            if (n.hasEffect("Ghost note"))
                fret = "(" + fret + ")";
            // The octave artificial harmonic is touched twelve frets above the stopped note.
            if (n.hasEffect("Artificial harmonic"))
                touch = QString("<%1>").arg(n.harmonic ? n.harmonic->touchFret : stopped + 12);
            else if (n.technique.contains("harmonic", Qt::CaseInsensitive))
                fret = "<" + fret + ">";
            int half = p.fontMetrics().horizontalAdvance(fret) / 2 + 3;
            QFont touchFont = number;
            touchFont.setPixelSize(10);
            const int extra = touch.isEmpty() ? 0 : QFontMetrics(touchFont).horizontalAdvance(touch) + 2;
            p.fillRect(QRect(x - half, ty - 7, 2 * half + extra, 14), playing    ? QColor("#ffe1ae")
                                                              : selected ? QColor("#cae6ff")
                                                                         : paper);
            if (v.tabTies && n.tie)
                p.drawArc(QRect(x, ty, tieWidth, 12), 180 * 16, 180 * 16);
            text(p, x, ty, fret);
            if (!touch.isEmpty())
            {
                p.setFont(touchFont);
                p.drawText(QRect(x + half - 2, ty - 8, extra, 16), Qt::AlignCenter, touch);
            }
            if (v.tabLocks && n.locked)
            {
                p.setBrush(color);
                p.drawEllipse(QPoint(x + 10 + extra, ty - 6), 2, 2);
                p.setBrush(Qt::NoBrush);
            }
        }
    }
    if (cursor < 0 && rangeAnchor < 0 && d.tick >= start && d.tick < end)
    {
        int x = xpos(d.tick);
        p.setPen(QPen(Qt::black, 0));
        if (d.tab && tab)
        {
            int radius = qMax(9, v.tabSpacing - 3);
            int y = tabTop(index) + v.tabSpacing * d.string;
            p.setBrush(QColor(30, 80, 120, 20));
            p.drawRoundedRect(QRect(x - radius, y - radius, radius * 2, radius * 2), 3, 3);
        }
        else if (score)
        {
            p.drawEllipse(QPoint(x, pitchY(d.pitch)), 10, 7);
            for (int side : {-1, 1})
            {
                int y = side < 0 ? top - 12 : bottom + 12;
                p.drawPolyline(QPolygon{QPoint(x - 7, y), QPoint(x, y - side * 6), QPoint(x + 7, y)});
            }
        }
    }
}

void Canvas::piano(QPainter &p, QRect area)
{
    p.setFont(QFont("Segoe UI", 9));
    for (int pitch = rowPitch(area.bottom()); pitch <= rowPitch(area.top()); ++pitch)
    {
        int y = row(pitch);
        bool black = pitchName(pitch).contains('#');
        p.fillRect(0, y, width(), 17,
                   v.light ? QColor(black ? "#dce4e9" : "#f7f9fa") : QColor(black ? "#212121" : "#292929"));
        p.fillRect(0, y, 85, 17, black ? QColor("#161a1e") : QColor("#42494f"));
        p.setPen(QColor("#d5dbde"));
        text(p, 54, y + 8, pitchName(pitch, d.track().flats));
    }
    int step = d.grid;
    for (int t = v.time(area.left()) / step * step; t <= v.time(area.right()); t += step)
    {
        p.setPen(QColor(v.light ? (t % quarter ? "#cfd8de" : "#9eabb5") : (t % quarter ? "#373737" : "#505050")));
        p.drawLine(v.x(t), area.top(), v.x(t), area.bottom());
    }
    for (int i = d.score.barAt(v.time(area.left())); i < d.score.boundaries.size(); ++i)
    {
        int x = v.x(d.score.boundaries[i]);
        if (x > area.right())
            break;
        p.setPen(QColor("#84909b"));
        p.drawLine(x, area.top(), x, area.bottom());
    }
    const auto &visibleNotes = dragNotes.isEmpty() ? d.track().notes : dragNotes;
    for (const auto &n : visibleNotes)
    {
        if (erased.contains(n.id))
            continue;
        bool selected = d.selection.contains(n.id);
        auto rect = box(n);
        if (!rect.intersects(area))
            continue;
        p.setPen(Qt::NoPen);
        bool playing = v.midiPlayback ? v.sounding.contains(n.id)
                                      : v.playhead >= n.start() && v.playhead < n.start() + n.duration();
        p.setBrush(playing ? QColor("#ffc565") : selected ? accent :
                   unisonRows.value(n.id).first > 0 ? QColor("#70d995") : n.string < 0 && d.track().guitar ? QColor("#e7988d") : noteBlue);
        p.drawRoundedRect(rect, 3, 3);
        p.setPen(QColor("#182026"));
        QString s = label(n);
        if (rect.height() >= 14 && rect.width() >= p.fontMetrics().horizontalAdvance(s) + 6)
            p.drawText(rect.adjusted(4, 0, 0, 0), Qt::AlignVCenter, s);
        if (n.locked && rect.height() >= 14 && rect.width() > 40)
        {
            p.setBrush(QColor("#263333"));
            p.drawRect(rect.right() - 10, rect.top() + 7, 6, 5);
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(rect.right() - 9, rect.top() + 3, 4, 6, 2, 2);
        }
    }
    if (drawingNote)
        p.fillRect(box(drawnNote), accent);
    if (drag == Select)
    {
        p.setPen(noteBlue);
        p.setBrush(QColor(64, 188, 156, 45));
        p.drawRect(QRect(anchor, current).normalized());
    }
}
void Canvas::lane(QPainter &p)
{
    p.setPen(QColor(v.light ? "#344050" : "#b3bec6"));
    text(p, 48, 36, v.lane == -2 ? "Velocity" : v.lane == -1 ? "Bend" : "CC " + QString::number(v.lane), 90);
    if (v.lane == -2)
    {
        for (const auto &n : std::as_const(d.track().notes))
        {
            p.setPen(QPen(d.selection.contains(n.id) ? accent : noteBlue, 5));
            p.drawLine(v.x(n.start()), 84, v.x(n.start()), 84 - n.velocity * 80 / 127);
        }
    }
    else
    {
        p.setPen(noteBlue);
        for (auto c : d.track().controls)
            if (c.number == v.lane)
            {
                int y = 84 - (v.lane < 0 ? (c.value + 8192) * 80 / 16383 : c.value * 80 / 127);
                p.drawLine(v.x(c.tick), 84, v.x(c.tick), y);
                p.setBrush(noteBlue);
                p.drawEllipse(QPoint(v.x(c.tick), y), 4, 4);
            }
    }
}
void Canvas::neck(QPainter &p)
{
    auto &t = d.track();
    const auto *selected = d.selection.size() == 1 ? t.find(*d.selection.begin()) : nullptr;
    double spacing = width() / double(t.high + 2);
    p.setFont(QFont("Segoe UI", 9));
    for (int f = 0; f <= t.high; ++f)
    {
        int x = qRound((f + 1.3) * spacing);
        p.setPen(QColor(v.light ? "#445161" : "#afb7bd"));
        text(p, x, 10, QString::number(f));
        p.drawLine(x + spacing / 2, 22, x + spacing / 2, 20 + 17 * t.strings());
    }
    for (int s = 0; s < d.track().strings(); ++s)
    {
        int y = 30 + s * 17;
        p.setPen(QColor(v.light ? "#445161" : "#b7bab9"));
        text(p, 16, y, pitchName(t.openPitch(s), t.flats));
        p.drawLine(34, y, width() - 4, y);
        const bool action = selected && selected->harmonic && selected->string == s;
        int f = action ? t.tabFret(*selected) : t.fret(d.pitch, s);
        if (!action && !t.fits(d.pitch, s))
            continue;
        int x = qRound((f + 1.3) * spacing);
        p.setBrush(s == d.string ? accent : noteBlue);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPoint(x, y), 10, 8);
        p.setPen(ink);
        text(p, x, y, QString::number(f));
    }
}

int Canvas::cursorTime(int x) const
{
    return snap(v.time(x), kind == View::Roll && d.freeTime ? 1 : d.grid);
}
Note *Canvas::hit(QPoint pt)
{
    if (kind == View::Staff)
    {
        int index = rowAtY(pt.y());
        int y = scorePoint(pt).y();
        int best = 1000, id = 0;
        for (const auto &n : std::as_const(rhythm.notes))
        {
            if (rowIndex(n.tick) != index)
                continue;
            int dx = qAbs(staffX(n.tick, index) - pt.x());
            if (dx > qMax(7, qRound(staffScale() * 10)))
                continue;
            int dy = v.showScore(d.track()) ? qAbs(pitchY(n.pitch) - y) : 1000;
            if (v.showTab(d.track()) && n.string >= 0)
                dy = qMin(dy, qAbs(tabTop(index) + v.tabSpacing * n.string - y));
            int distance = dx * dx + dy * dy;
            if (dy <= 7 && distance < best)
            {
                id = n.id;
                best = distance;
            }
        }
        return id ? d.track().find(id) : nullptr;
    }
    for (auto it = d.track().notes.rbegin(); it != d.track().notes.rend(); ++it)
        if (kind == View::Roll && box(*it).contains(pt))
            return &*it;
    return nullptr;
}
void Canvas::laneEdit(QPoint pt, bool remove)
{
    int value = qBound(0, 84 - pt.y(), 80);
    if (v.lane == -2)
    {
        int closest = 12, id = 0;
        for (auto &n : d.track().notes)
        {
            int dx = qAbs(v.x(n.start()) - pt.x());
            if (dx < closest || (dx == closest && id && d.selection.contains(n.id)))
            {
                id = n.id;
                closest = dx;
            }
        }
        if (id && !d.selection.contains(id))
            d.select(id);
        if (id || !d.selection.isEmpty())
            d.editNotes([&](Note &n) { n.velocity = qMax(1, value * 127 / 80); });
    }
    else
    {
        d.change([&] {
            auto &controls = d.track().controls;
            int tick = cursorTime(pt.x());
            controls.removeIf([&](Control c) {
                return c.number == v.lane && (c.tick == tick || qAbs(v.x(c.tick) - pt.x()) < 6);
            });
            if (!remove)
                controls.append(Control{tick, v.lane, v.lane < 0 ? value * 16383 / 80 - 8192 : value * 127 / 80});
        });
    }
}
QIcon Canvas::pencilIcon()
{
    QPixmap pixmap(24, 24);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(Qt::black, 1));
    painter.setBrush(QColor("#ffce75"));
    painter.drawPolygon(QPolygon({{2,21},{5,13},{17,1},{23,7},{11,19}}));
    painter.setBrush(Qt::white);
    painter.drawPolygon(QPolygon({{2,21},{5,13},{11,19}}));
    return QIcon(pixmap);
}

void Canvas::setDrawMode(bool enabled)
{
    drawMode = enabled;
    setCursor(enabled ? QCursor(pencilIcon().pixmap(24, 24), 2, 21) : QCursor(Qt::ArrowCursor));
    setToolTip({});
}

void Canvas::strokeTo(QPoint point)
{
    if (drag == Draw)
    {
        const int first = qMin(d.score.end() - 1, v.time(anchor.x())) / d.grid * d.grid;
        const int last = qMin(d.score.end() - 1, v.time(point.x())) / d.grid * d.grid;
        drawnNote = Note{0, qMin(first, last), qAbs(last - first) + d.grid,
                         rowPitch(anchor.y()), -1, d.voice, d.velocity};
        if (!drawingNote)
            emit d.preview(drawnNote.pitch, d.velocity);
        drawingNote = true;
        current = point;
        update();
        return;
    }
    // Interpolate between pointer events so fast strokes do not skip grid cells.
    const QPoint delta = point - current;
    const int steps = qMax(1, qMax(qAbs(delta.x()), qAbs(delta.y())) / 3);
    for (int i = 1; i <= steps; ++i)
    {
        const QPoint pos = current + delta * (double(i) / steps);
        if (!rect().contains(pos) || pos.x() < v.origin())
            continue;
        if (drag == Erase)
        {
            if (auto note = hit(pos))
                erased.insert(note->id);
            continue;
        }
    }
    current = point;
    update();
}

void Canvas::finishStroke()
{
    drag = None;
    if (!erased.isEmpty())
    {
        d.change([&] {
            d.track().notes.removeIf([&](const Note &note) { return erased.contains(note.id); });
            d.selection.clear();
        });
    }
    else if (drawingNote)
        d.editRoll([&] { d.add(drawnNote); });
    drawingNote = false;
    erased.clear();
    update();
}

void Canvas::mousePressEvent(QMouseEvent *e)
{
    digits.invalidate();
    anchor = current = e->pos();
    bool extend = e->modifiers() & Qt::ControlModifier;
    drag = None;
    drawingNote = false;
    erased.clear();
    if (kind == View::Roll && drawMode && !extend &&
        (e->button() == Qt::LeftButton || e->button() == Qt::RightButton))
    {
        if (anchor.x() < v.origin())
            return;
        drag = e->button() == Qt::RightButton || hit(anchor) ? Erase : Draw;
        previewPitch = -1;
        strokeTo(anchor);
        return;
    }
    if (kind == View::Lane)
    {
        laneEdit(anchor, e->button() == Qt::RightButton);
        return;
    }
    if (kind == View::Neck)
    {
        int s = qBound(0, qRound((anchor.y() - 30) / 17.), d.track().strings() - 1);
        int f = qRound(anchor.x() * (d.track().high + 2.) / width() - 1.3);
        if (!d.track().fits(d.track().openPitch(s) + f, s))
            return;
        if (d.selection.size() == 1 && d.track().fret(d.pitch, s) == f)
        {
            int end = d.tick + d.track().find(*d.selection.begin())->length;
            for (auto &n : d.track().notes)
                if (n.string == s && !d.selection.contains(n.id) && n.tick < end && n.tick + n.length > d.tick)
                {
                    d.report("This string is already sounding.");
                    return;
                }
            d.editNotes(
                [&](Note &n) {
                    n.string = s;
                    n.locked = true;
                },
                true);
        }
        else
        {
            if (v.showTab(d.track()))
                d.locate(d.tick, s, true);
            else
                d.locate(d.tick, d.track().openPitch(s) + f, false);
            d.enter(f, s);
        }
        return;
    }
    if (kind == View::Staff)
    {
        d.tab = v.showTab(d.track()) && (!v.showScore(d.track()) || scorePoint(anchor).y() > tabTop(rowAtY(anchor.y())) - 12);
        if (e->button() == Qt::LeftButton && !extend)
        {
            drag = Select;
            if (e->modifiers().testFlag(Qt::ShiftModifier))
            {
                selectThrough(staffTick(anchor));
                return;
            }
        }
    }
    if (auto n = hit(anchor))
    {
        int id = n->id;
        auto rect = box(*n);
        if (extend || !d.selection.contains(id) || kind == View::Staff)
            d.select(id, extend);
        if (e->button() == Qt::RightButton && kind == View::Roll)
        {
            d.erase();
            return;
        }
        if (kind == View::Roll && d.selection.contains(id))
        {
            grabbed = id;
            previewPitch = n->pitch;
            if (e->button() == Qt::LeftButton)
                emit d.preview(previewPitch, n->velocity);
            int edge = qMin(4, rect.width() / 3);
            drag = anchor.x() - rect.left() < edge ? Left : rect.right() - anchor.x() < edge ? Right : Move;
        }
        return;
    }
    if (kind == View::Staff)
    {
        auto pt = scorePoint(anchor);
        int tick = staffTick(anchor);
        d.locate(tick, d.tab ? qRound(double(pt.y() - tabTop(rowAtY(anchor.y()))) / v.tabSpacing) : midiAt(pt.y() - (engraved() && !d.track().guitar ? 42 : 0)), d.tab);
    }
    else
    {
        if (!extend)
            d.select(0);
        d.tick = qMin(d.score.end() - 1, snap(v.time(anchor.x()), d.grid));
        d.pitch = rowPitch(anchor.y());
        drag = Select;
        emit d.moved();
    }
}
void Canvas::mouseDoubleClickEvent(QMouseEvent *e)
{
    if (kind == View::Roll && drawMode)
    {
        mousePressEvent(e);
        return;
    }
    if (kind != View::Roll && kind != View::Staff)
        return;
    drag = None;
    if (e->button() != Qt::LeftButton || (kind == View::Staff && hit(e->pos())))
        return;
    if (kind == View::Staff)
    {
        if (!d.tab)
            d.enter(0, -1);
        return;
    }
    int start = cursorTime(e->pos().x());
    int tick = snap(start, d.grid);
    auto target = hit(e->pos());
    int targetString = target ? target->string : -1;
    if (!target && d.track().guitar)
    {
        int earliest = start + d.entryLength(tick);
        for (const auto &note : std::as_const(d.track().notes))
            if (note.pitch == rowPitch(e->pos().y()) && note.start() < earliest &&
                note.start() + note.duration() > start && note.string >= 0)
            {
                targetString = note.string;
                earliest = note.start();
            }
    }
    d.editRoll([&] {
        Note n{0, tick, d.entryLength(tick), rowPitch(e->pos().y()), targetString, d.voice};
        n.tuplet = d.tuplet;
        n.offset = start - tick;
        d.add(n);
    });
    emit d.preview(d.pitch, d.velocity);
}
void Canvas::mouseMoveEvent(QMouseEvent *e)
{
    if (drag == Draw || drag == Erase)
    {
        strokeTo(e->pos());
        return;
    }
    if (drawMode && drag == None)
        return;
    current = e->pos();
    if (kind == View::Staff && drag == Select && (current - anchor).manhattanLength() > 4)
    {
        int tick = staffTick(current);
        if (tick != rangeEnd)
            selectThrough(tick);
        if (auto area = qobject_cast<QScrollArea *>(parentWidget() ? parentWidget()->parentWidget() : nullptr))
            area->ensureVisible(current.x(), current.y(), 16, 16);
        return;
    }
    if (drag != None)
    {
        if (kind == View::Roll && (drag == Move || drag == Left || drag == Right))
        {
            // Recompute from the original notes so reversing the drag restores covered material.
            Track preview = d.track();
            if (current != anchor)
            {
                shiftSelection(preview);
                int nextId = d.score.nextId;
                d.overwriteRoll(preview, nextId);
            }
            dragNotes = std::move(preview.notes);
            layoutUnisons(dragNotes);
        }
        if (kind == View::Roll && drag == Move)
        {
            if (auto note = d.track().find(grabbed))
            {
                Note moved = *note;
                shift(moved);
                if (moved.pitch != previewPitch)
                {
                    previewPitch = moved.pitch;
                    emit d.preview(moved.pitch, moved.velocity);
                }
            }
        }
        update();
        return;
    }
    if (kind != View::Roll && kind != View::Staff)
        return;
    auto n = hit(current);
    if (!n)
    {
        setToolTip({});
        unsetCursor();
        return;
    }
    QString details =
        n->string >= 0 ? QString("String %1   Fret %2").arg(n->string + 1).arg(d.track().tabFret(*n))
        : d.track().guitar ? "No available string"
                           : "MIDI";
    setToolTip(details + QString("\n%1   Velocity %2   Duration %3 ticks\nOffset %4 ticks   Voice %5")
                             .arg(pitchName(n->pitch, d.track().flats))
                             .arg(n->velocity)
                             .arg(n->duration())
                             .arg(n->offset)
                             .arg(n->voice));
    auto rect = box(*n);
    if (kind == View::Roll)
        setCursor(qMin(current.x() - rect.left(), rect.right() - current.x()) < 4 ? Qt::SizeHorCursor
                                                                                  : Qt::SizeAllCursor);
}
void Canvas::shiftSelection(Track &track) const
{
    for (auto &note : track.notes)
        if (d.selection.contains(note.id))
            shift(note);
}

void Canvas::shift(Note &n) const
{
    int delta = snap(qRound((current.x() - anchor.x()) / v.scale()), d.freeTime ? 1 : d.grid);
    if (drag == Move)
    {
        int start = qMax(0, n.start() + delta);
        n.tick = d.freeTime && delta ? snap(start, d.grid) : qMax(0, n.tick + delta);
        n.offset = start - n.tick;
        n.pitch = qBound(0, n.pitch + rowPitch(current.y()) - rowPitch(anchor.y()), 127);
    }
    else
    {
        int start = n.start(), end = start + n.duration();
        if (drag == Left)
            start = qBound(0, start + delta, end - 1);
        else
            end = qMax(start + 1, end + delta);
        int writtenEnd = n.tick + n.length;
        if (drag == Left)
            n.tick = d.freeTime ? snap(start, d.grid) : qBound(0, n.tick + delta, writtenEnd - 1);
        else
            writtenEnd = d.freeTime ? snap(end, d.grid) : writtenEnd + delta;
        n.tuplet = 0;
        n.length = qMax(d.freeTime ? d.grid : 1, writtenEnd - n.tick);
        n.offset = start - n.tick;
        n.gate = end - start - n.length;
    }
}
void Canvas::mouseReleaseEvent(QMouseEvent *e)
{
    if (drag == Draw || drag == Erase)
    {
        strokeTo(e->pos());
        finishStroke();
        return;
    }
    current = e->pos();
    if (kind == View::Staff && drag == Select)
    {
        if ((current - anchor).manhattanLength() > 4)
            selectThrough(staffTick(current));
    }
    else if (drag == Select && (current - anchor).manhattanLength() > 4)
    {
        QRect rect = QRect(anchor, current).normalized();
        for (auto &n : d.track().notes)
            if (rect.intersects(box(n)))
                d.selection.insert(n.id);
        emit d.moved();
    }
    else if (drag != None && drag != Select && current != anchor)
    {
        d.editRoll([&] { shiftSelection(d.track()); });
        if (auto n = d.track().find(grabbed))
            emit d.preview(n->pitch, n->velocity);
    }
    if (!dragNotes.isEmpty())
    {
        dragNotes.clear();
        layoutUnisons(d.track().notes);
    }
    drag = None;
    update();
}
void Canvas::copyNotes(bool cut)
{
    trackClipboard.clear();
    clipboard.clear();
    for (auto n : d.track().notes)
        if (d.selection.contains(n.id))
            clipboard.append(n);
    if (cut)
        d.erase();
}
void Canvas::pasteNotes()
{
    if (!trackClipboard.isEmpty())
    {
        if (trackClipboard.size() > d.score.tracks.size())
            return d.report("The destination has too few tracks.");
        d.change([&] {
            d.selection.clear();
            for (int i = 0; i < trackClipboard.size(); ++i)
                for (auto n : trackClipboard[i])
                {
                    n.id = d.score.nextId++;
                    n.tick += d.tick - clipboardStart;
                    n.offset = qMax(n.offset, -n.tick);
                    n.sourceTick = -1;
                    d.score.tracks[i].notes.append(n);
                    if (i == d.part)
                        d.selection.insert(n.id);
                }
        });
        return;
    }
    if (clipboard.isEmpty())
        return;
    int first = clipboard.first().tick;
    for (auto &n : clipboard)
        first = qMin(first, n.tick);
    d.change([&] {
        d.selection.clear();
        for (auto n : clipboard)
        {
            n.tick += d.tick - first;
            n.offset = qMax(-n.tick, n.offset);
            n.id = d.score.nextId++;
            d.track().notes.append(n);
            d.selection.insert(n.id);
        }
        d.optimiseSelection();
    });
}
void Canvas::moveString(int step)
{
    digits.invalidate();
    d.moveString(step);
    focusNote();
}

void Canvas::keyPressEvent(QKeyEvent *e)
{
    int key = e->key(), digit = key - Qt::Key_0;
    const auto mods = e->modifiers() & ~Qt::KeypadModifier;
    const bool vertical = key == Qt::Key_Up || key == Qt::Key_Down;
    const bool horizontal = key == Qt::Key_Left || key == Qt::Key_Right;
    const int step = key == Qt::Key_Up || key == Qt::Key_Left ? -1 : 1;
    auto auditionSelection = [&] {
        if (!d.selection.isEmpty())
            if (auto note = d.track().find(*d.selection.begin()))
                emit d.preview(note->pitch, note->velocity);
    };
    if (digit < 0 || digit > 9 || mods)
        digits.invalidate();
    if (vertical && (mods == Qt::AltModifier || mods == (Qt::AltModifier | Qt::ShiftModifier)
                     || mods == (Qt::AltModifier | Qt::ControlModifier)))
    {
        if (mods == Qt::AltModifier)
            return moveString(step);
        const auto &track = d.track();
        auto targetPitch = [&](const Note &n) {
            if (mods & Qt::ControlModifier)
                return midiAt(noteY(n.pitch, track.flats) + 6 * step);
            return n.pitch - step;
        };
        for (const auto &n : track.notes)
        {
            if (!d.selection.contains(n.id))
                continue;
            int pitch = targetPitch(n);
            if (pitch < 0 || pitch > 127 || (track.guitar && !track.fits(pitch, n.string)))
                return d.report("Outside the playable range.");
        }
        d.editNotes([&](Note &n) { n.pitch = targetPitch(n); });
        auditionSelection();
        focusNote();
        return;
    }
    if (kind == View::Staff)
    {
        if (mods == (Qt::ControlModifier | Qt::ShiftModifier) && (key == Qt::Key_C || key == Qt::Key_X))
        {
            int first = d.tick, last = d.tick;
            for (const auto &n : std::as_const(d.track().notes))
                if (d.selection.contains(n.id))
                {
                    first = qMin(first, n.tick);
                    last = qMax(last, n.tick);
                }
            int end = rhythm.adjacent(last, 1, d.entryLength(last), d.score.end());
            clipboard.clear();
            clipboardStart = first;
            trackClipboard = QVector<QVector<Note>>(d.score.tracks.size());
            auto selected = [&](const Note &n) { return n.tick >= first && n.tick < end; };
            for (int i = 0; i < d.score.tracks.size(); ++i)
                for (const auto &n : std::as_const(d.score.tracks[i].notes))
                    if (selected(n))
                        trackClipboard[i].append(n);
            if (key == Qt::Key_X)
                d.change([&] {
                    for (auto &track : d.score.tracks)
                        track.notes.removeIf(selected);
                    d.selection.clear();
                });
            return;
        }
        if ((mods == Qt::ControlModifier && key == Qt::Key_Insert) ||
            (mods == Qt::ShiftModifier && key == Qt::Key_Delete))
        {
            const bool insert = key == Qt::Key_Insert;
            int start = d.tick, last = d.tick;
            if (!insert)
                for (const auto &n : std::as_const(d.track().notes))
                    if (d.selection.contains(n.id))
                    {
                        start = qMin(start, n.tick);
                        last = qMax(last, n.tick);
                    }
            int end = rhythm.adjacent(last, 1, d.entryLength(last), d.score.end());
            int delta = insert ? d.entryLength(start) : start - end;
            d.change([&] {
                auto &notes = d.track().notes;
                if (!insert)
                    notes.removeIf([&](const Note &n) {
                        return n.voice == d.voice && n.tick >= start && n.tick < end;
                    });
                for (auto &n : notes)
                    if (n.voice == d.voice && n.tick >= start)
                    {
                        n.tick += delta;
                        n.offset = qMax(-n.tick, n.offset);
                        if (n.sourceTick >= 0)
                            n.sourceTick = qMax(0, n.sourceTick + delta);
                    }
                d.tick = start;
                d.selection.clear();
            });
            return;
        }
        if ((!mods && key == Qt::Key_Insert) || (mods == Qt::ControlModifier && key == Qt::Key_Delete))
        {
            const bool insert = key == Qt::Key_Insert;
            int index = d.score.barAt(d.tick);
            int start = d.score.boundaries[index];
            auto meter = d.score.bars[index];
            int length = meter.length();
            d.change([&] {
                auto inBar = [&](int tick) { return tick >= start && tick < start + length; };
                auto shift = [&](int tick) { return tick < start ? tick : tick + (insert ? length : -length); };
                for (auto &track : d.score.tracks)
                {
                    if (!insert)
                    {
                        track.notes.removeIf([&](const Note &n) { return inBar(n.tick); });
                        track.controls.removeIf([&](const Control &c) { return inBar(c.tick); });
                    }
                    for (auto &n : track.notes)
                    {
                        int delta = shift(n.tick) - n.tick;
                        n.tick += delta;
                        n.offset = qMax(n.offset, -n.tick);
                        if (n.sourceTick >= 0)
                            n.sourceTick = qMax(0, n.sourceTick + delta);
                    }
                    for (auto &c : track.controls)
                        c.tick = shift(c.tick);
                }
                QMap<int, QString> chords;
                for (auto it = d.score.chords.cbegin(); it != d.score.chords.cend(); ++it)
                    if (insert || !inBar(it.key()))
                        chords.insert(shift(it.key()), it.value());
                d.score.chords = chords;
                if (insert)
                    d.score.bars.insert(index, Bar{meter.beats, meter.unit});
                else if (d.score.bars.size() > 1)
                    d.score.bars.removeAt(index);
                d.selection.clear();
                d.tick = !insert && index == d.score.bars.size() ? d.score.boundaries[index - 1] : start;
            });
            return;
        }
        if (!mods && key == Qt::Key_C && d.tick > 0)
        {
            int previous = rhythm.adjacent(d.tick, -1, d.entryLength(d.tick), d.score.end());
            QVector<Note> copies;
            for (auto n : std::as_const(d.track().notes))
                if (n.tick == previous && n.voice == d.voice)
                {
                    n.tick = d.tick;
                    n.sourceTick = -1;
                    copies.append(n);
                }
            if (!copies.isEmpty())
                d.change([&] {
                    d.track().notes.removeIf([&](const Note &n) { return n.tick == d.tick && n.voice == d.voice; });
                    d.selection.clear();
                    for (auto n : copies)
                    {
                        n.id = d.score.nextId++;
                        d.track().notes.append(n);
                        d.selection.insert(n.id);
                    }
                });
            return;
        }
        if (vertical && mods == Qt::ShiftModifier)
            return selectThrough(d.tick);
        if ((mods == Qt::ControlModifier || mods == (Qt::ControlModifier | Qt::ShiftModifier))
            && (horizontal || key == Qt::Key_Home || key == Qt::Key_End))
        {
            int last = int(d.score.bars.size()) - 1;
            int bar = horizontal ? qBound(0, d.score.barAt(d.tick) + step, last)
                                 : (key == Qt::Key_Home ? 0 : last);
            int t = d.score.boundaries[bar];
            if (mods & Qt::ShiftModifier)
                selectThrough(key == Qt::Key_End ? rhythm.beatAt(d.score.end() - 1) : t);
            else
                d.locate(t, d.tab ? d.string : d.pitch, d.tab);
            return focusNote();
        }
        if (horizontal && mods == Qt::AltModifier)
        {
            int t = rhythm.adjacent(d.tick, step, d.entryLength(d.tick), d.score.end());
            if (t >= 0 && t < d.score.end())
                d.locate(t, d.tab ? d.string : d.pitch, d.tab);
            return focusNote();
        }
        if (digit >= 1 && digit <= 4 && (mods == Qt::ControlModifier || mods == Qt::AltModifier))
        {
            d.voice = digit;
            if (mods == Qt::AltModifier)
                d.editNotes([&](Note &n) { n.voice = digit; });
            else
                d.locate(d.tick, d.tab ? d.string : d.pitch, d.tab);
            emit d.moved();
            return;
        }
        if (!mods && (key == Qt::Key_Return || key == Qt::Key_Enter))
        {
            if (d.selection.isEmpty())
                d.enter(0, d.tab ? d.string : -1);
            return;
        }
        if (!mods && (key == Qt::Key_BracketLeft || key == Qt::Key_BracketRight))
        {
            d.change([&] {
                auto &bar = d.score.bars[d.score.barAt(d.tick)];
                bool &flag = key == Qt::Key_BracketLeft ? bar.begin : bar.repeat;
                flag = !flag;
            });
            return;
        }
        if (mods == Qt::ShiftModifier && (key == Qt::Key_L || key == Qt::Key_P))
        {
            d.change([&] {
                for (auto &n : d.track().notes)
                    if (n.tick == d.tick && n.voice == d.voice)
                    {
                        if (key == Qt::Key_L)
                            n.tie = !n.tie;
                        else
                            n.setEffect("Palm mute", !n.hasEffect("Palm mute"));
                    }
            });
            return;
        }
    }
    if (mods & Qt::AltModifier)
        return e->ignore();
    if (e->modifiers() & Qt::ControlModifier)
    {
        e->ignore();
        return;
    }
    if (key == Qt::Key_Delete || key == Qt::Key_Backspace || key == Qt::Key_R)
    {
        digits.invalidate();
        d.erase(key == Qt::Key_R);
    }
    else if (kind == View::Roll && !d.selection.isEmpty() && key >= Qt::Key_Left && key <= Qt::Key_Down)
    {
        d.editRoll([&] {
            for (auto &n : d.track().notes)
            {
                if (!d.selection.contains(n.id))
                    continue;
                if (key == Qt::Key_Left || key == Qt::Key_Right)
                {
                    n.tick = qMax(0, n.tick + (key == Qt::Key_Left ? -d.grid : d.grid));
                    n.offset = qMax(-n.tick, n.offset);
                }
                else
                    n.pitch = qBound(0, n.pitch + (key == Qt::Key_Up ? 1 : -1), 127);
            }
        });
        auditionSelection();
        focusNote();
    }
    else if (key == Qt::Key_Tab || key == Qt::Key_Backtab)
    {
        if (v.showTab(d.track()) && v.showScore(d.track()))
            d.locate(d.tick, d.tab ? d.pitch : d.string, !d.tab);
    }
    else if (key == Qt::Key_Left || key == Qt::Key_Right)
    {
        int direction = key == Qt::Key_Left ? -1 : 1;
        int t = kind == View::Staff ? rhythm.adjacent(d.tick, direction, d.entryLength(d.tick), d.score.end())
                                    : d.tick + direction * (e->modifiers() & Qt::ShiftModifier ? d.grid : d.entryLength(d.tick));
        if (kind == View::Staff && e->modifiers().testFlag(Qt::ShiftModifier))
        {
            if (t < d.score.end())
                selectThrough(t);
            focusNote();
            return;
        }
        if (t >= d.score.end())
            d.change([&] {
                while (t >= d.score.end())
                    d.score.appendBar();
            });
        d.locate(t, d.tab ? d.string : d.pitch, d.tab);
        auditionSelection();
        focusNote();
    }
    else if (kind == View::Staff && (key == Qt::Key_Home || key == Qt::Key_End))
    {
        int bar = d.score.barAt(d.tick);
        int tick = key == Qt::Key_Home ? d.score.boundaries[bar] : rhythm.beatAt(d.score.boundaries[bar + 1] - 1);
        if (e->modifiers().testFlag(Qt::ShiftModifier))
            selectThrough(tick);
        else
            d.locate(tick, d.tab ? d.string : d.pitch, d.tab);
        focusNote();
    }
    else if (key == Qt::Key_Up || key == Qt::Key_Down)
    {
        int delta = key == Qt::Key_Up ? 1 : -1;
        d.locate(d.tick, d.tab ? d.string - delta : d.pitch + delta, d.tab);
        auditionSelection();
    }
    else if (digit >= 0 && digit <= 9 && d.tab && d.track().guitar)
    {
        const int combined = firstDigit * 10 + digit;
        const bool merge = digits.isValid() && digits.elapsed() < 1500 && combined <= d.track().high;
        const int before = d.editRevision();
        digits.invalidate();
        d.enter(merge ? combined : digit, d.string, merge && digitChanged);
        if (!merge && digit > 0 && digit * 10 <= d.track().high)
        {
            firstDigit = digit;
            digitChanged = d.editRevision() != before;
            digits.start();
        }
    }
    else if (digit >= 0 && digit <= 9 && !d.tab)
    {
        int number = digit + (e->modifiers().testFlag(Qt::AltModifier) ? 10 : 0);
        if (number <= d.track().strings())
            d.enter(0, number - 1);
    }
    else
        e->ignore();
}
} // namespace mt
