#pragma once

#include <QtCore>
#include <array>

namespace mt
{
constexpr int quarter = 480;
constexpr int maxTick = 100000000;
constexpr int maxStrings = 12;
inline constexpr std::array tupletCounts{3, 5, 6, 7, 9, 10, 11, 12, 13};
int tupletLength(int tick, int base, int count);
inline const QVector<int> standard{64, 59, 55, 50, 45, 40};

struct Note
{
    int id = 0, tick = 0, length = quarter, pitch = 64;
    int string = -1, voice = 1, velocity = 96;
    int offset = 0, gate = 0; // Difference between performance and written timing in ticks.
    bool locked = false, tie = false;
    QString technique;
    int sourceTick = -1, sourceLength = 0, sourceVelocity = 0;
    bool edited = false;
    int tuplet = 0;
    QStringList effects() const { return technique.split('|', Qt::SkipEmptyParts); }
    bool hasEffect(const QString &name) const { return technique == name || (technique.contains('|') && effects().contains(name)); }
    void setEffect(const QString &name, bool enabled)
    {
        auto list = effects();
        if (name == "Clear")
            list.clear();
        else if (!enabled)
            list.removeAll(name);
        else if (!list.contains(name))
        {
            if (name.contains("harmonic", Qt::CaseInsensitive))
                list.removeIf([](const QString &e) { return e.contains("harmonic", Qt::CaseInsensitive); });
            if (name == "Hammer-on" || name == "Pull-off")
                list.removeAll(name == "Hammer-on" ? "Pull-off" : "Hammer-on");
            list.append(name);
        }
        technique = list.join('|');
    }
    int start() const
    {
        return qMax(0, tick + offset);
    }
    int duration() const
    {
        return qMax(1, length + gate);
    }
    bool operator==(const Note &) const = default;
};

struct Control
{
    int tick = 0, number = 1, value = 0; // -1 is a signed pitch wheel.
    bool operator==(const Control &) const = default;
};

using FretCosts = QHash<int, std::array<int, maxStrings>>;

struct Track
{
    QString name = "Guitar";
    int program = 24, capo = 0, low = 0, high = 24;
    bool guitar = true, drums = false, mute = false;
    QVector<int> tuning = standard;
    QString tuningLabel;
    bool showTuning = true, flats = false, bass = false;
    int partialCapo = 0, partialMask = 0;
    int strings() const { return int(tuning.size()); }
    int openPitch(int s) const
    {
        return tuning.at(s) + ((partialMask & (1 << s)) ? qMax(capo, partialCapo) : capo);
    }
    int playbackPitch(const Note &n) const
    {
        if (!n.technique.contains("harmonic", Qt::CaseInsensitive))
            return n.pitch;
        if (n.hasEffect("Natural harmonic") && n.string >= 0 && n.string < strings())
        {
            const int open = openPitch(n.string);
            switch (n.pitch - open)
            {
            case 12: return qMin(127, open + 12);
            case 7: case 19: return qMin(127, open + 19);
            case 5: case 24: return qMin(127, open + 24);
            case 4: case 9: case 16: return qMin(127, open + 28);
            case 3: return qMin(127, open + 31);
            }
        }
        return qMin(127, n.pitch + 12);
    }
    QString retune(const Track &before, bool keep);
    QVector<Note> notes;
    QVector<Control> controls;
    bool arrangement = false;
    QString renderPath;
    int fret(int pitch, int string) const
    {
        return pitch - openPitch(string);
    }
    bool fits(int pitch, int string) const
    {
        return string >= 0 && string < strings() && fret(pitch, string) >= low && fret(pitch, string) <= high;
    }
    Note *find(int id);
    void optimise(int from = 0, int to = maxTick, const FretCosts &costs = {});
    bool midi2tab(int span);
    void arrangeTab(int span, const FretCosts &costs = {});
    bool operator==(const Track &) const = default;
};

struct Bar
{
    int beats = 4, unit = 4, tempo = 0, ending = 0;
    bool begin = false, repeat = false;
    int length() const
    {
        return quarter * 4 * beats / unit;
    }
    bool operator==(const Bar &) const = default;
};

struct Score
{
    bool sourceTab = false;
    QString title = "Untitled", audio;
    int bpm = 120, nextId = 1;
    QVector<Track> tracks{Track{}};
    QVector<Bar> bars{Bar{}};
    QMap<int, QString> chords;
    QVector<int> boundaries{0, 4 * quarter};
    int end() const
    {
        return boundaries.last();
    }
    int barAt(int tick) const;
    void rebuild();
    void appendBar();
    QString validate() const;
    QByteArray json() const;
    static Score parse(const QByteArray &bytes);
    static Score study();
    bool operator==(const Score &) const = default;
};

struct Span
{
    int first, last, bpm;
    double ms, until;
};
QVector<Span> timeline(const Score &score, int from = 0);
QString pitchName(int midi, bool flats = false);
QString chordSymbol(const QString &name);
int snap(int tick, int step);
// Grid 0 infers subdivisions, -1 writes swung pairs as straight eighths.
void quantise(Track &track, int grid = 0, int phase = 0, const QSet<int> &ids = {}, bool overwrite = false);
} // namespace mt
