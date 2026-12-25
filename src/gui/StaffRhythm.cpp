#include <set>
#include "StaffRhythm.h"

namespace mt
{
int WrittenDuration::flags() const
{
    return ticks >= quarter ? 0 : ticks <= 30 ? 4 : ticks <= 60 ? 3 : ticks <= 120 ? 2 : 1;
}

WrittenDuration writtenDuration(int length, int tuplet)
{
    if (tuplet)
        for (int value = 4 * quarter; value >= 30; value /= 2)
            if (qAbs(tupletLength(0, value, tuplet) - length) <= 1)
                return {value, false, tuplet};
    for (int value = quarter * 4; value >= 30; value /= 2)
    {
        if (length == value)
            return {value};
        if (length == value * 3 / 2)
            return {value, true};
        if (length == value * 2 / 3)
            return {value, false, 3};
        if (length == value * 4 / 5)
            return {value, false, 5};
    }
    return {length};
}

void StaffRhythm::rebuild(const Score &score, const Track &track)
{
    notes.clear();
    rests.clear();
    beats.clear();
    nextPitch.clear();
    splitIds.clear();
    std::set<std::tuple<int, int, int, int>> attacks;
    for (const auto &n : track.notes)
        attacks.insert({n.tick, n.voice, n.pitch, n.string});
    // Split sustained notes for engraving only. Every fragment selects the same MT note.
    for (const auto &source : track.notes)
    {
        const int end = source.tick + source.length;
        for (int tick = source.tick; tick < end;)
        {
            Note fragment = source;
            fragment.tie = source.tie && attacks.contains({end, source.voice, source.pitch, source.string});
            fragment.tick = tick;
            fragment.length = qMin(end, score.boundaries[score.barAt(tick) + 1]) - tick;
            if (tick + fragment.length < end)
            {
                fragment.tie = true;
                splitIds.insert(source.id);
            }
            if (tick != source.tick)
                fragment.technique.clear();
            notes.append(fragment);
            tick += fragment.length;
        }
    }
    std::stable_sort(notes.begin(), notes.end(), [](const Note &a, const Note &b) {
        return a.tick == b.tick ? a.pitch > b.pitch : a.tick < b.tick;
    });
    QMap<std::pair<int, int>, int> last;
    int index = 0;
    for (int bar = 0; bar < score.bars.size(); ++bar)
    {
        int start = score.boundaries[bar], end = score.boundaries[bar + 1];
        int cursor = start;
        auto gap = [&](int until) {
            while (cursor < until)
            {
                int remaining = until - cursor;
                int length = 4 * quarter;
                while (length > 30 && length > remaining)
                    length /= 2;
                if (writtenDuration(remaining).tuplet || writtenDuration(remaining).dotted)
                    length = remaining;
                length = qMin(length, remaining);
                rests.insert(cursor, length);
                beats.append(cursor);
                cursor += length;
            }
        };
        if (index == notes.size() || notes[index].tick >= end)
        {
            rests.insert(start, 4 * quarter);
            beats.append(start);
            continue;
        }
        while (index < notes.size() && notes[index].tick < end)
        {
            const auto &n = notes[index++];
            gap(n.tick);
            if (beats.isEmpty() || beats.last() != n.tick)
                beats.append(n.tick);
            cursor = qMax(cursor, n.tick + n.length);
            if (n.string >= 0)
            {
                auto key = std::make_pair(n.voice, n.string);
                if (last.contains(key))
                    nextPitch[last.value(key)] = n.pitch;
                last[key] = n.id;
            }
        }
        gap(end);
    }
    beats.append(score.end());
}

int StaffRhythm::beatAt(int tick) const
{
    return *std::prev(std::upper_bound(beats.cbegin(), beats.cend(), tick));
}

int StaffRhythm::adjacent(int tick, int direction, int step, int end) const
{
    if (direction < 0)
    {
        auto it = std::lower_bound(beats.cbegin(), beats.cend(), tick);
        if (it == beats.cbegin())
            return 0;
        int previous = *std::prev(it);
        return rests.contains(previous) ? qMax(previous, tick - step) : previous;
    }
    auto next = std::upper_bound(beats.cbegin(), beats.cend(), tick);
    if (next == beats.cend())
        return end;
    return rests.contains(beatAt(tick)) ? qMin(*next, tick + step) : *next;
}
} // namespace mt
