#include "Score.h"
#include <stdexcept>

namespace mt
{
QString pitchName(int midi, bool flats)
{
    static const QStringList names{"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    static const QStringList flatNames{"C", "Db", "D", "Eb", "E", "F", "Gb", "G", "Ab", "A", "Bb", "B"};
    return (flats ? flatNames : names)[midi % 12] + QString::number(midi / 12 - 1);
}

int snap(int tick, int step)
{
    return step > 1 ? qRound(double(tick) / step) * step : tick;
}

QString chordSymbol(const QString &name)
{
    static const QRegularExpression chord(R"(^\s*([A-G][#b♯♭]?)[\s:]*([^/]*?)(?:\s*/\s*([A-G][#b♯♭]?))?\s*$)");
    const auto match = chord.match(name);
    if (!match.hasMatch())
        return name;
    QString quality = match.captured(2).trimmed();
    static const QRegularExpression separators("[ -]+");
    const QString key = QString(quality).toLower().remove(separators);
    static const QHash<QString, QString> suffixes{
        {"major", ""}, {"maj", ""}, {"minor", "m"}, {"min", "m"},
        {"major7", "maj7"}, {"majorseventh", "maj7"}, {"maj7", "maj7"},
        {"minor7", "m7"}, {"minorseventh", "m7"}, {"min7", "m7"},
        {"dominant", "7"}, {"dominant7", "7"}, {"dominantseventh", "7"},
        {"diminished", "dim"}, {"diminished7", "dim7"}, {"diminishedseventh", "dim7"},
        {"augmented", "aug"}, {"augmented7", "aug7"}, {"augmentedseventh", "aug7"},
        {"halfdiminished", "m7b5"}, {"halfdiminished7", "m7b5"},
        {"majorminor", "mMaj7"}, {"minormajor7", "mMaj7"},
        {"major6", "6"}, {"majorsixth", "6"}, {"minor6", "m6"}, {"minorsixth", "m6"},
        {"major9", "maj9"}, {"majorninth", "maj9"}, {"minor9", "m9"}, {"minorninth", "m9"},
        {"dominant9", "9"}, {"dominantninth", "9"},
        {"major11", "maj11"}, {"major11th", "maj11"}, {"majoreleventh", "maj11"},
        {"minor11", "m11"}, {"minoreleventh", "m11"}, {"dominant11", "11"}, {"dominant11th", "11"},
        {"major13", "maj13"}, {"majorthirteenth", "maj13"},
        {"minor13", "m13"}, {"minorthirteenth", "m13"}, {"dominant13", "13"}, {"dominant13th", "13"},
        {"suspended2", "sus2"}, {"suspendedsecond", "sus2"},
        {"suspended4", "sus4"}, {"suspendedfourth", "sus4"}, {"power", "5"}
    };
    if (quality == "M7" || quality == "M9" || quality == "M11" || quality == "M13")
        quality = "maj" + quality.mid(1);
    else if (suffixes.contains(key))
        quality = suffixes.value(key);
    else if (!quality.isEmpty() && !QRegularExpression(R"(^(?:(?:maj|mMaj|m|dim|aug|sus|add|no|M|°|ø|Δ|\+)?\d*(?:[#b♯♭+-]\d+|add\d+|sus[24]|no\d+|\([#b♯♭+\-\d, ]+\))*)$)").match(quality).hasMatch())
        return name;
    return match.captured(1) + quality + (match.captured(3).isEmpty() ? QString() : "/" + match.captured(3));
}

void quantise(Track &track, int grid, int phase, const QSet<int> &ids, bool overwrite)
{
    QHash<int, int> patterns;
    for (const auto &note : std::as_const(track.notes))
    {
        int time = (note.sourceTick >= 0 ? note.sourceTick : note.start()) - phase;
        int position = time % quarter;
        int &pattern = patterns[time / quarter];
        if (qAbs(position - 160) <= 26)
            pattern |= 1;
        if (qAbs(position - 320) <= 32)
            pattern |= 2;
        if (qAbs(position - 240) <= 28)
            pattern |= 4;
    }
    for (auto &note : track.notes)
    {
        if ((!ids.isEmpty() && !ids.contains(note.id)) || (note.edited && !overwrite))
            continue;
        if (note.sourceTick < 0)
        {
            note.sourceTick = note.start();
            note.sourceLength = note.duration();
            note.sourceVelocity = note.velocity;
        }
        int time = note.sourceTick - phase;
        int beat = time / quarter;
        int pattern = patterns.value(beat);
        int step = grid;
        if (!step)
        {
            bool swing = pattern == 2 && (patterns.value(beat - 1) == 2 || patterns.value(beat + 1) == 2);
            step = swing ? -1 : (pattern & 3) && !(pattern & 4) ? 160 : 120;
        }
        auto align = [step, phase](int value) {
            if (step == -1)
            {
                int third = snap(value, 160);
                return phase + third - (third % quarter == 320 ? 80 : 0);
            }
            return phase + snap(value, step);
        };
        note.tick = qMax(0, align(time));
        note.tuplet = 0;
        note.length = qMax(step == -1 ? 240 : step, align(time + note.sourceLength) - note.tick);
        note.offset = note.sourceTick - note.tick;
        note.gate = note.sourceLength - note.length;
    }
}

Note *Track::find(int id)
{
    for (auto &n : notes)
        if (n.id == id)
            return &n;
    return nullptr;
}

QString Track::retune(const Track &before, bool keep)
{
    auto revised = notes;
    for (auto &n : revised)
    {
        if (!guitar)
        {
            n.string = -1;
            n.locked = false;
        }
        else if (keep && n.string >= 0)
        {
            if (n.string >= strings())
                return "A removed string is in use. Choose Adjust fingering.";
            int f = before.fret(n.pitch, n.string);
            if (f < low || f > high)
                return "An existing fret is outside the new range.";
            n.pitch = openPitch(n.string) + f;
        }
        else if (n.locked && !fits(n.pitch, n.string))
            n.locked = false;
    }
    notes = std::move(revised);
    if (!keep)
        optimise();
    return {};
}

// Solve each chord jointly. Reserve occupied strings, including manual fingerings
// that begin while the chord is still ringing.
void Track::optimise(int from, int to)
{
    if (!guitar)
        return;
    QVector<Note *> editable;
    std::array<QVector<QPair<int, int>>, maxStrings> fixed;
    for (auto &n : notes)
    {
        if (!n.locked && n.tick >= from && n.tick < to)
            editable.append(&n);
        else if (n.string >= 0 && n.string < strings())
            fixed[n.string].append({n.tick, n.tick + n.length});
    }
    for (auto &ranges : fixed)
    {
        std::sort(ranges.begin(), ranges.end());
        int end = 0;
        for (auto &range : ranges)
            range.second = end = qMax(end, range.second);
    }
    std::stable_sort(editable.begin(), editable.end(), [](auto a, auto b) { return a->tick < b->tick; });
    std::array<int, maxStrings> busy{};
    int position = low + 3;
    for (int i = 0; i < editable.size();)
    {
        int j = i;
        while (j < editable.size() && editable[j]->tick == editable[i]->tick)
            ++j;
        struct Assignment
        {
            int cost = 1000000000;
            std::array<Note *, maxStrings> strings{};
        };
        QMap<int, Assignment> states;
        states[0].cost = 0;
        for (int k = i; k < j; ++k)
        {
            auto n = editable[k];
            n->string = -1;
            auto next = states;
            for (int s = 0; s < strings(); ++s)
            {
                if (busy[s] > n->tick || !fits(n->pitch, s))
                    continue;
                auto &ranges = fixed[s];
                auto it = std::lower_bound(ranges.begin(), ranges.end(), QPair<int, int>{n->tick + n->length, -1});
                if (it != ranges.begin() && std::prev(it)->second > n->tick)
                    continue;
                int f = fret(n->pitch, s);
                int cost = (f ? 3 * qAbs(f - position) + f : 1) - 1000;
                for (auto state = states.cbegin(); state != states.cend(); ++state)
                {
                    int mask = state.key();
                    if (mask & (1 << s))
                        continue;
                    auto &candidate = next[mask | (1 << s)];
                    if (state->cost + cost < candidate.cost)
                    {
                        candidate = state.value();
                        candidate.cost += cost;
                        candidate.strings[s] = n;
                    }
                }
            }
            states = next;
        }
        const auto &best =
            *std::min_element(states.cbegin(), states.cend(), [](auto &a, auto &b) { return a.cost < b.cost; });
        int sum = 0, count = 0;
        for (int s = 0; s < strings(); ++s)
            if (auto n = best.strings[s])
            {
                n->string = s;
                busy[s] = n->tick + n->length;
                int f = fret(n->pitch, s);
                if (f)
                {
                    sum += f;
                    ++count;
                }
            }
        if (count)
            position = sum / count;
        i = j;
    }
}

int Score::barAt(int tick) const
{
    auto it = std::upper_bound(boundaries.begin(), boundaries.end(), tick);
    return qBound(0, int(it - boundaries.begin()) - 1, int(bars.size()) - 1);
}

void Score::appendBar()
{
    auto last = bars.last();
    bars.append(Bar{last.beats, last.unit});
    boundaries.append(end() + last.length());
}

void Score::rebuild()
{
    for (auto &symbol : chords)
        symbol = chordSymbol(symbol);
    boundaries = {0};
    for (auto &bar : bars)
        boundaries.append(end() + bar.length());
    int required = chords.isEmpty() ? 0 : chords.lastKey() + 1;
    for (const auto &t : std::as_const(tracks))
    {
        for (const auto &n : t.notes)
        {
            required = qMax(required, n.tick + n.length);
            if (n.sourceTick >= 0)
                required = qMax(required, n.sourceTick + n.sourceLength);
            nextId = qMax(nextId, n.id + 1);
        }
        for (const auto &c : t.controls)
            required = qMax(required, c.tick + 1);
    }
    while (end() < required && end() > 0 && end() < maxTick)
        appendBar();
}

QString Score::validate() const
{
    if (tracks.isEmpty() || bars.isEmpty() || bpm < 1 || bpm > 999 || end() > maxTick)
        return "Invalid project length, tracks or tempo.";
    for (auto b : bars)
        if (b.beats < 1 || b.beats > 32 || !QList<int>{1, 2, 4, 8, 16, 32}.contains(b.unit) || b.tempo < 0 ||
            b.tempo > 999 || b.ending < 0 || b.ending > 2)
            return "Invalid bar settings.";
    QSet<int> ids;
    for (const auto &t : tracks)
    {
        if (t.low < 0 || t.high < t.low || t.high > 36 || t.capo < 0 || t.capo > 24 || t.program < 0 ||
            t.program > 127)
            return "Invalid instrument settings.";
        if (t.strings() < 1 || t.strings() > maxStrings || t.partialCapo < 0 || t.partialCapo > 24 ||
            t.partialMask < 0 || t.partialMask >= (1 << t.strings()))
            return "Invalid string count or partial capo.";
        for (int s = 0; s < t.strings(); ++s)
            if (t.tuning[s] < 0 || t.tuning[s] > 127 || t.openPitch(s) + t.high > 127)
                return "Tuning exceeds MIDI range.";
        for (const auto &n : t.notes)
        {
            if (n.id <= 0 || n.id >= maxTick || ids.contains(n.id) || n.tick < 0 || n.tick > maxTick ||
                n.length < 1 || n.length > maxTick || n.velocity < 1 || n.velocity > 127 || n.voice < 1 ||
                n.voice > 4 || n.pitch < 0 || n.pitch > 127 || n.string < -1 || n.string >= t.strings() ||
                (n.tuplet && std::find(tupletCounts.begin(), tupletCounts.end(), n.tuplet) == tupletCounts.end()) ||
                n.sourceTick < -1 || n.sourceTick > maxTick || n.sourceLength > maxTick ||
                (n.sourceTick >= 0 && (n.sourceLength < 1 || n.sourceVelocity < 1 || n.sourceVelocity > 127)) ||
                n.offset < -n.tick || n.offset > maxTick || n.gate <= -n.length || n.gate > maxTick ||
                (n.locked && n.string < 0) || (n.string >= 0 && !t.fits(n.pitch, n.string)))
                return "Invalid note, timing or fingering in " + t.name;
            ids.insert(n.id);
        }
        for (const auto &c : t.controls)
            if (c.tick < 0 || c.tick > maxTick || c.number < -1 || c.number > 127 ||
                (c.number < 0 ? c.value < -8192 || c.value > 8191 : c.value < 0 || c.value > 127))
                return "Invalid MIDI controller.";
    }
    return {};
}

int tupletLength(int tick, int base, int count)
{
    if (!count)
        return base;
    // Round successive boundaries so a complete group always occupies its exact beat span.
    int span = base * (count == 3 ? 2 : count <= 7 ? 4 : 8);
    int index = qRound(double(tick % span) * count / span);
    return qRound(double(index + 1) * span / count) - qRound(double(index) * span / count);
}

Score Score::study()
{
    Score score;
    score.title = "Guitar study";
    auto &t = score.tracks[0];
    const int melody[]{0, 0, 3, 5, 7, 5, 3, -1, 0, 2, 3, 7, 5, 2, -1, 0};
    const int em[]{0, 0, 0, 2, 2, 0};
    for (int i = 0; i < 16; ++i)
    {
        if (melody[i] < 0)
            continue;
        for (int s = 0; s < 6; ++s)
        {
            if (s && i != 0 && i != 15)
                continue;
            t.notes.append(Note{score.nextId++, i * quarter, quarter, standard[s] + (s ? em[s] : melody[i]), s});
        }
    }
    score.chords = {{0, "Em"}, {15 * quarter, "Em"}};
    score.rebuild();
    return score;
}

QVector<Span> timeline(const Score &score, int from)
{
    QVector<Span> spans;
    int bpm = score.bpm, begin = 0, pass = 1, repeatTempo = bpm;
    bool secondEnding = false;
    double ms = 0;
    for (int i = 0; i < score.bars.size(); ++i)
    {
        const auto &b = score.bars[i];
        if (b.begin || i == begin)
        {
            begin = i;
            if (pass == 1)
                repeatTempo = bpm;
        }
        if (b.ending != 2)
            secondEnding = false;
        bool included = !b.ending || b.ending == pass || (b.ending == 2 && secondEnding);
        if (included && b.tempo)
            bpm = b.tempo;
        int start = pass == 2 ? score.boundaries[i] : qMax(from, score.boundaries[i]);
        int end = score.boundaries[i + 1];
        if (start < end && included)
        {
            double until = ms + (end - start) * 60000. / (quarter * bpm);
            spans.append({start, end, bpm, ms, until});
            ms = until;
        }
        if (b.repeat && pass == 1 && end > from)
        {
            pass = 2;
            bpm = repeatTempo;
            i = begin - 1;
        }
        else if (b.repeat)
        {
            secondEnding = pass == 2;
            pass = 1;
            begin = i + 1;
        }
    }
    return spans;
}

QByteArray Score::json() const
{
    QJsonArray parts, measures, symbols;
    for (const auto &t : tracks)
    {
        QJsonArray tuning, notes, controls;
        for (int p : t.tuning)
            tuning.append(p);
        for (const auto &n : t.notes)
            notes.append(QJsonObject{{"id", n.id},
                                     {"tick", n.tick},
                                     {"length", n.length},
                                     {"pitch", n.pitch},
                                     {"string", n.string},
                                     {"voice", n.voice},
                                     {"velocity", n.velocity},
                                     {"offset", n.offset},
                                     {"gate", n.gate},
                                     {"sourceTick", n.sourceTick},
                                     {"sourceLength", n.sourceLength},
                                     {"sourceVelocity", n.sourceVelocity},
                                     {"edited", n.edited},
                                     {"locked", n.locked},
                                     {"tie", n.tie},
                                     {"tuplet", n.tuplet},
                                     {"technique", n.technique}});
        for (const auto &c : t.controls)
            controls.append(QJsonArray{c.tick, c.number, c.value});
        parts.append(QJsonObject{{"name", t.name},
                                 {"program", t.program},
                                 {"guitar", t.guitar},
                                 {"drums", t.drums},
                                 {"mute", t.mute},
                                 {"arrangement", t.arrangement},
                                 {"renderPath", t.renderPath},
                                 {"capo", t.capo},
                                 {"partialCapo", t.partialCapo}, {"partialMask", t.partialMask},
                                 {"flats", t.flats}, {"bass", t.bass},
                                 {"tuningLabel", t.tuningLabel}, {"showTuning", t.showTuning},
                                 {"low", t.low},
                                 {"high", t.high},
                                 {"tuning", tuning},
                                 {"notes", notes},
                                 {"controls", controls}});
    }
    for (auto b : bars)
        measures.append(QJsonArray{b.beats, b.unit, b.tempo, b.ending, b.begin, b.repeat});
    for (auto it = chords.begin(); it != chords.end(); ++it)
        symbols.append(QJsonArray{it.key(), it.value()});
    return QJsonDocument(QJsonObject{{"mt", 1},
                                     {"title", title},
                                     {"bpm", bpm},
                                     {"audio", audio},
                                     {"tracks", parts},
                                     {"bars", measures},
                                     {"chords", symbols},
                                     {"nextId", nextId}})
        .toJson(QJsonDocument::Compact);
}

// A written tie continues one attack. Keep only its head in the editable track.
static void joinWrittenTies(Track &track)
{
    auto &notes = track.notes;
    if (std::none_of(notes.cbegin(), notes.cend(), [](const Note &n) { return n.tie; }))
        return;

    // Index by end time as well as fingering so rests and unisons stay independent.
    using Key = std::tuple<int, int, int, int>;
    QMap<Key, int> pending;
    QVector<int> order;
    for (int i = 0; i < notes.size(); ++i)
        order.append(i);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return notes[a].tick < notes[b].tick; });
    QSet<int> absorbed;
    for (int index : order)
    {
        const Note &part = notes[index];
        auto prior = pending.find({part.tick, part.voice, part.pitch, part.string});
        int headIndex = index;
        if (prior != pending.end())
        {
            headIndex = prior.value();
            pending.erase(prior);
            Note &head = notes[headIndex];
            head.length = part.tick + part.length - head.tick;
            head.gate = qMax(1, part.start() + part.duration() - head.start()) - head.length;
            if (head.sourceTick >= 0)
            {
                int end = part.sourceTick >= 0 ? part.sourceTick + part.sourceLength : part.start() + part.duration();
                head.sourceLength = qMax(1, end - head.sourceTick);
            }
            head.tie = part.tie;
            head.locked |= part.locked;
            head.edited |= part.edited;
            absorbed.insert(part.id);
        }
        if (part.tie)
            pending.insert({part.tick + part.length, part.voice, part.pitch, part.string}, headIndex);
    }
    notes.removeIf([&](const Note &n) { return absorbed.contains(n.id); });
}

Score Score::parse(const QByteArray &bytes)
{
    auto root = QJsonDocument::fromJson(bytes).object();
    auto require = [](bool ok) {
        if (!ok)
            throw std::runtime_error("Invalid or unsupported MT project.");
    };
    require(root["mt"].toInt() == 1);
    Score score;
    score.title = root["title"].toString();
    score.audio = root["audio"].toString();
    score.bpm = root["bpm"].toInt();
    score.nextId = root["nextId"].toInt(1);
    require(score.nextId > 0 && score.nextId <= maxTick);
    score.bars.clear();
    for (auto v : root["bars"].toArray())
    {
        auto b = v.toArray();
        require(b.size() == 6);
        score.bars.append(
            Bar{b[0].toInt(), b[1].toInt(), b[2].toInt(), b[3].toInt(), b[4].toBool(), b[5].toBool()});
    }
    for (auto v : root["chords"].toArray())
    {
        auto c = v.toArray();
        require(c.size() == 2 && c[0].toInt(-1) >= 0 && c[0].toInt() < maxTick);
        score.chords.insert(c[0].toInt(), c[1].toString());
    }
    score.tracks.clear();
    for (auto v : root["tracks"].toArray())
    {
        const auto obj = v.toObject();
        Track t;
        t.name = obj["name"].toString();
        t.program = obj["program"].toInt(24);
        t.guitar = obj["guitar"].toBool(true);
        t.drums = obj["drums"].toBool();
        t.mute = obj["mute"].toBool();
        t.arrangement = obj["arrangement"].toBool();
        t.renderPath = obj["renderPath"].toString();
        t.capo = obj["capo"].toInt();
        t.low = obj["low"].toInt();
        t.high = obj["high"].toInt(24);
        auto tuning = obj["tuning"].toArray();
        t.partialCapo = obj["partialCapo"].toInt();
        t.partialMask = obj["partialMask"].toInt();
        t.bass = obj["bass"].toBool(t.program >= 32 && t.program <= 39);
        t.flats = obj["flats"].toBool();
        t.tuningLabel = obj["tuningLabel"].toString();
        t.showTuning = obj["showTuning"].toBool(true);
        if (obj.contains("tuning"))
        {
            require(!tuning.isEmpty() && tuning.size() <= maxStrings);
            t.tuning.clear();
            for (auto pitch : tuning)
                t.tuning.append(pitch.toInt(-1));
        }
        require(obj["notes"].isArray());
        for (auto item : obj["notes"].toArray())
        {
            auto n = item.toObject();
            t.notes.append(Note{n["id"].toInt(), n["tick"].toInt(-1), n["length"].toInt(), n["pitch"].toInt(-1),
                                n["string"].toInt(-1), n["voice"].toInt(1), n["velocity"].toInt(96),
                                n["offset"].toInt(), n["gate"].toInt(), n["locked"].toBool(), n["tie"].toBool(),
                                n["technique"].toString(), n["sourceTick"].toInt(-1),
                                n["sourceLength"].toInt(), n["sourceVelocity"].toInt(), n["edited"].toBool(),
                                n["tuplet"].toInt()});
        }
        for (auto item : obj["controls"].toArray())
        {
            auto c = item.toArray();
            require(c.size() == 3);
            t.controls.append(Control{c[0].toInt(), c[1].toInt(), c[2].toInt()});
        }
        score.tracks.append(t);
    }
    auto error = score.validate();
    if (!error.isEmpty())
        throw std::runtime_error(error.toStdString());
    score.rebuild();
    require(score.end() <= maxTick);
    for (auto &track : score.tracks)
        joinWrittenTies(track);
    require(score.validate().isEmpty());
    return score;
}
} // namespace mt
