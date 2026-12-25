#pragma once
#include "Document.h"
#include "StaffRhythm.h"
#include <QtWidgets>

namespace mt
{
class MuseEngraving;

enum class StaffMode { Combined, Score, Tablature };

struct Display
{
    int zoom = 100, labels = 0, playhead = -1, lane = -2;
    StaffMode mode = StaffMode::Combined;
    bool tabTies = false, tabLocks = false;
    bool highlightBeat = true, midiPlayback = false;
    QSet<int> sounding;
    bool showScore(const Track &track) const { return !track.guitar || mode != StaffMode::Tablature; }
    bool showTab(const Track &track) const { return track.guitar && mode != StaffMode::Score; }
    bool page = true, light = false;
    int measures = 12, staffSize = 67, tabSpacing = 15, viewportWidth = 950;
    double scale() const
    {
        return zoom / double(quarter);
    }
    int x(int tick) const
    {
        return origin() + qRound(tick * scale());
    }
    int origin() const { return page ? 106 : qMax(106, qRound(181 * staffSize / 100.)); }
    int time(int pixel) const
    {
        return qMax(0, qRound((pixel - origin()) / scale()));
    }
};
enum class View
{
    Staff,
    Roll,
    Lane,
    Neck
};

class Canvas : public QWidget
{
  public:
    Canvas(Document &doc, Display &display, View kind);
    void setDrawMode(bool enabled);
    static QIcon pencilIcon();
    void resizeContent();
    void focusNote();
    void moveString(int step);
    int linkedScroll(int offset, bool fromStaff) const;
    static int row(int pitch)
    {
        return (127 - pitch) * 18;
    }
    void copyNotes(bool cut);
    void pasteNotes();

  protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseDoubleClickEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    bool focusNextPrevChild(bool) override
    {
        return false;
    }

  private:
    Document &d;
    Display &v;
    View kind;
    enum Drag
    {
        None,
        Draw,
        Erase,
        Move,
        Left,
        Right,
        Select,
        Velocity
    };
    Drag drag = None;
    bool drawMode = false;
    Note drawnNote;
    bool drawingNote = false;
    QSet<int> erased;
    void strokeTo(QPoint point);
    void finishStroke();
    QPoint anchor, current;
    int previewPitch = -1;
    int grabbed = 0, firstDigit = 0;
    QElapsedTimer digits;
    bool digitChanged = false;
    StaffRhythm rhythm;
    MuseEngraving *engraving = nullptr;
    bool engraved() const;
    int pitchY(int pitch) const;
    double staffScale() const;
    int topInset = 0;
    QVector<int> lowEdges, rowOffsets;
    int rowAtY(int y) const;
    int rangeAnchor = -1, rangeEnd = -1;
    bool extending = false;
    void selectThrough(int tick);
    int staffTick(QPoint point) const;
    int staffBottom(int index) const;
    int tabTop(int index) const;
    int rowHeight(int index) const;
    int rowIndex(int tick) const;
    int rowStart(int row) const;
    int rowEnd(int row) const;
    QVector<int> systemStarts;
    QMap<int, double> columns;
    QHash<int, int> headerAccidentals;
    void layoutStaff();
    int staffOrigin(int start) const;
    double column(int tick) const;
    double rowScale(int row) const;
    int staffX(int tick, int row) const;
    QPoint scorePoint(QPoint point) const;
    void staff(QPainter &p, QRect area, int row);
    void piano(QPainter &p, QRect area);
    void lane(QPainter &p);
    void neck(QPainter &p);
    Note *hit(QPoint pt);
    QHash<int, QPair<int, int>> unisonRows;
    QVector<Note> dragNotes;
    void layoutUnisons(const QVector<Note> &source);
    void shiftSelection(Track &track) const;
    QRect box(const Note &n) const;
    QString label(const Note &n) const;
    int cursorTime(int x) const;
    void shift(Note &n) const;
    void laneEdit(QPoint pt, bool remove);
};
} // namespace mt
