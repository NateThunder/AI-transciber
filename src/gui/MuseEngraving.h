#pragma once
#include "StaffRhythm.h"
#include <QSvgRenderer>

namespace mt
{
#ifdef Q_OS_WASM
// The shared canvas paints notation itself when no external engraver is ready.
class MuseEngraving : public QObject
{
    Q_OBJECT
  public:
    using QObject::QObject;
    void request(const Score &, int, const StaffRhythm &, int, int) {}
    void reset() {}
    bool ready() const { return false; }
    QVector<int> starts() const { return {}; }
    int x(int, int) const { return 0; }
    int barX(int, int) const { return 0; }
    void draw(QPainter &, int, int, int) const {}
  signals:
    void updated();
    void failed(QString);
};
#else
// MuseScore Studio runs as a separate converter. MT owns the document and all editing.
class MuseEngraving : public QObject
{
    Q_OBJECT
  public:
    explicit MuseEngraving(QObject *parent);
    ~MuseEngraving() override;
    void request(const Score &score, int part, const StaffRhythm &rhythm, int width, int measures);
    void reset();
    bool ready() const { return !systems.isEmpty(); }
    bool current() const { return ready() && message.isEmpty(); }
    QString status() const { return message; }
    QVector<int> starts() const;
    int x(int tick, int row) const;
    int barX(int bar, int row) const;
    void draw(QPainter &painter, int row, int top, int bottom) const;
    static QString executable();

  signals:
    void updated();
    void failed(QString reason);

  private:
    struct System
    {
        int page, first;
        double offset;
        QRectF bounds;
        QMap<int, double> positions;
        QMap<int, double> bars;
    };
    QVector<System> systems;
    QVector<QSharedPointer<QSvgRenderer>> pages;
    QTimer delay, timeout;
    QProcess process;
    QTemporaryDir folder;
    QByteArray input;
    QVector<int> boundaries;
    QSet<int> onsets;
    int targetWidth = 0, targetPart = -1, targetMeasures = -1;
    QString message;
    bool stale = false, linear = false;
    int lineAt(int tick, int row) const;
    void fail(QString reason);
    void run();
    bool load();
};
#endif
} // namespace mt
