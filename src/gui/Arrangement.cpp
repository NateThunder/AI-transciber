#include "Arrangement.h"

namespace mt
{
namespace
{
struct Harmony
{
    int root, third;
};

Harmony harmonyAt(const Score &score, int tick, const QVector<int> &pitches)
{
    auto chord = score.chords.upperBound(tick);
    if (chord != score.chords.begin())
    {
        const QString name = std::prev(chord).value();
        static const QRegularExpression pattern("^([A-G])([#b♯♭]?)(m(?!aj)|min|-)?");
        auto match = pattern.match(name);
        if (match.hasMatch())
        {
            int root = QString("C D EF G A B").indexOf(match.captured(1));
            auto accidental = match.captured(2);
            if (!accidental.isEmpty())
                root += accidental == "#" || accidental == "♯" ? 1 : -1;
            return {(root + 12) % 12, match.captured(3).isEmpty() ? 4 : 3};
        }
    }
    Harmony best{pitches.first() % 12, 4};
    int highest = -1;
    for (int root = 0; root < 12; ++root)
        for (int third : {4, 3})
        {
            int weight = 0;
            for (int pitch : pitches)
            {
                int degree = (pitch + 12 - root) % 12;
                weight += degree == 0 ? 3 : degree == third || degree == 7 ? 2 : 0;
            }
            if (weight > highest)
            {
                highest = weight;
                best = {root, third};
            }
        }
    return best;
}

QString abcPitch(int pitch)
{
    static const QStringList names{"C","^C","D","^D","E","F","^F","G","^G","A","^A","B"};
    QString name = names[pitch % 12];
    if (pitch >= 72)
        return name.toLower() + QString((pitch - 72) / 12, '\'');
    return name + QString((71 - pitch) / 12, ',');
}
}

Track renderSource(Track source, const QSet<int> &selection)
{
    if (!selection.isEmpty())
        source.notes.removeIf([&](const Note &note) { return !selection.contains(note.id); });
    return source;
}

QVector<Span> arrangementTimeline(const Score &score, const Track &track, int from)
{
    int start = score.end(), end = 0;
    for (const auto &note : track.notes)
    {
        start = qMin(start, note.tick);
        end = qMax(end, note.tick + note.length);
    }
    QVector<Span> spans;
    double ms = 0;
    int bpm = score.bpm;
    for (int i = 0; i < score.bars.size() && score.boundaries[i] < end; ++i)
    {
        if (score.bars[i].tempo)
            bpm = score.bars[i].tempo;
        int first = qMax(from, qMax(start, score.boundaries[i]));
        int last = qMin(end, score.boundaries[i + 1]);
        if (first >= last)
            continue;
        double until = ms + (last - first) * 60000. / (quarter * bpm);
        spans.append({first, last, bpm, ms, until});
        ms = until;
    }
    return spans;
}

QJsonObject renderRequest(const Score &score, const Track &track, const QString &style, int creativity)
{
    auto spans = arrangementTimeline(score, track);
    if (spans.isEmpty())
        return {};
    auto meter = score.bars[score.barAt(spans.first().first)];
    QString abc = QString("X:1\nT:\nM:%1/%2\nL:1/16\nQ:1/4=%3\nV: Ins clef=treble name=\"Ins Melody\"\nK:C\n% intro\nV: Ins\n")
                      .arg(meter.beats).arg(meter.unit).arg(spans.first().bpm);
    QMap<int, Note> lead;
    QHash<int, QVector<int>> pitches;
    for (const auto &note : track.notes)
    {
        pitches[score.barAt(note.tick)].append(note.pitch);
        if (!lead.contains(note.tick) || note.pitch > lead.value(note.tick).pitch)
            lead.insert(note.tick, note);
    }
    int bpm = spans.first().bpm;
    for (const auto &span : spans)
    {
        if (span.bpm != bpm)
            abc += QString("[Q:1/4=%1]").arg(span.bpm);
        bpm = span.bpm;
        int cursor = span.first;
        auto barPitches = pitches.value(score.barAt(cursor));
        QString fallback;
        if (!barPitches.isEmpty())
        {
            auto harmony = harmonyAt(score, cursor, barPitches);
            fallback = pitchName(60 + harmony.root).chopped(1) + (harmony.third == 3 ? "m" : "");
        }
        auto it = lead.lowerBound(cursor);
        if (it != lead.begin() && std::prev(it)->tick + std::prev(it)->length > cursor)
            --it;
        auto append = [&](QString symbol, int until) {
            if (until > cursor)
                abc += symbol + QString::number(qMax(1, qRound((until - cursor) / 120.)));
            cursor = qMax(cursor, until);
        };
        for (; it != lead.end() && it.key() < span.last; ++it)
        {
            append("z", it.key());
            auto chord = score.chords.upperBound(it.key());
            if (chord != score.chords.begin())
                abc += "\"" + std::prev(chord).value().simplified().remove('"') + "\"";
            else if (!fallback.isEmpty())
                abc += "\"" + fallback + "\"";
            int end = qMin(span.last, it.key() + it->length);
            if (std::next(it) != lead.end())
                end = qMin(end, std::next(it).key());
            append(abcPitch(it->pitch), end);
        }
        append("z", span.last);
        abc += "|";
    }
    return {{"style", "instrumental, solo guitar, chord melody, " + style},
            {"lyrics", "[Instrumental]"}, {"abc", abc}, {"cot", "full"},
            {"duration", spans.last().until / 1000.}, {"output_format", "wav16"},
            {"semantic_sampling", QJsonObject{{"temperature", 0.55 + creativity * 0.006}}}};
}
}
