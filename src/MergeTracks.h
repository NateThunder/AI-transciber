#pragma once
#include "Score.h"

namespace mt
{
struct MergePlan
{
    Track guitar;
    QHash<int, QVector<int>> sources;
    int inputCount = 0;
    int nextId = 0;
};

// One sixteenth of a quarter, bounded to 15?60 ms at extreme tempos.
// Performance starts retain the timing lost when two notes snap to the same grid.
inline int mergeWindowTicks(int bpm)
{
    return qRound(qBound(15., 60000. / (16 * bpm), 60.) * bpm * quarter / 60000.);
}

inline MergePlan mergeParts(const Score &score, const QVector<int> &parts, int instrument)
{
    MergePlan plan;
    auto &out = plan.guitar;
    if (instrument >= 0)
    {
        out = score.tracks.at(instrument);
        out.notes.clear();
        out.controls.clear();
        out.arrangement = out.mute = false;
        out.renderPath.clear();
    }
    out.name = "Merged guitar";
    plan.nextId = score.nextId;
    struct Attack
    {
        int part;
        const Note *note;
    };
    QVector<Attack> attacks;
    for (int part : parts)
        for (const auto &n : score.tracks.at(part).notes)
            attacks.append(Attack{part, &n});
    plan.inputCount = attacks.size();
    std::stable_sort(attacks.begin(), attacks.end(), [](auto a, auto b) { return a.note->start() < b.note->start(); });
    struct Group
    {
        QVector<Attack> members;
        int window;
    };
    QVector<Group> groups;
    std::array<QVector<int>, 128> recent;
    int bar = 0, bpm = score.bpm;
    for (auto a : std::as_const(attacks))
    {
        const Note &n = *a.note;
        while (bar < score.bars.size() && score.boundaries[bar] <= n.start())
        {
            if (score.bars[bar].tempo)
                bpm = score.bars[bar].tempo;
            ++bar;
        }
        auto &candidates = recent[n.pitch];
        candidates.removeIf([&](int i) {
            const auto &g = groups.at(i);
            return n.start() - g.members.first().note->start() > g.window;
        });
        int match = -1;
        // Compare with every member. Never chain distant onsets through a middle
        // detection, combine two attacks from one instrument, or bridge a rest.
        for (auto it = candidates.crbegin(); it != candidates.crend(); ++it)
        {
            const auto &g = groups.at(*it);
            if (std::all_of(g.members.cbegin(), g.members.cend(), [&](Attack other) {
                    const auto &m = *other.note;
                    int overlap = qMin(n.duration(), m.start() + m.duration() - n.start());
                    return a.part != other.part && 2 * overlap >= qMin(m.duration(), n.duration());
                }))
            {
                match = *it;
                break;
            }
        }
        if (match < 0)
        {
            match = groups.size();
            groups.append(Group{{}, mergeWindowTicks(bpm)});
            candidates.append(match);
        }
        groups[match].members.append(a);
    }
    for (const auto &g : std::as_const(groups))
    {
        const Note *anchor = g.members.first().note;
        qint64 startSum = 0, weights = 0, velocitySum = 0;
        QVector<int> ends, partsUsed;
        for (auto a : g.members)
        {
            const auto &n = *a.note;
            if (n.velocity > anchor->velocity)
                anchor = &n;
            partsUsed.append(a.part);
            startSum += qint64(n.start()) * n.velocity;
            weights += n.velocity;
            velocitySum += n.velocity * n.velocity;
            ends.append(n.start() + n.duration());
        }
        Note n = *anchor;
        n.id = plan.nextId++;
        n.locked = n.tie = false;
        n.string = -1;
        if (ends.size() > 1)
        {
            std::sort(ends.begin(), ends.end());
            const int mid = ends.size() / 2;
            const int finish = (ends[mid] + ends[(ends.size() - 1) / 2]) / 2;
            int start = int((startSum + weights / 2) / weights);
            n.velocity = int((velocitySum + weights / 2) / weights);
            n.offset = start - n.tick;
            n.gate = qMax(1, finish - start) - n.length;
            for (auto a : g.members)
                if (n.technique.isEmpty())
                    n.technique = a.note->technique;
        }
        n.sourceTick = n.start();
        n.sourceLength = n.duration();
        n.sourceVelocity = n.velocity;
        plan.sources.insert(n.id, partsUsed);
        out.notes.append(n);
    }
    return plan;
}
} // namespace mt
