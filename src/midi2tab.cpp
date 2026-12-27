#include "Score.h"
#include <algorithm>
#include <utility>

namespace mt
{
// Adapted from stephenmthomas/midi2tab (index.html, shapeCandidates and
// arrangePlayableSequence). MT keeps separate note identities and durations.
bool Track::midi2tab(int span)
{
    if (!guitar || drums)
        return false;
    QVector<Note *> order;
    for (auto &n : notes)
        order.append(&n);
    std::stable_sort(order.begin(), order.end(), [](auto a, auto b) {
        if (a->tick != b->tick)
            return a->tick < b->tick;
        if (a->locked != b->locked)
            return a->locked;
        return a->pitch < b->pitch;
    });
    struct State
    {
        std::array<int, maxStrings> active{}; // one-based index into order
        double cost = 0, center = -1;
        int parent = -1, choice = -1;
    };
    struct Step { int parent, string; };
    QVector<Step> history;
    QVector<State> paths(1);
    for (int i = 0; i < order.size(); ++i)
    {
        const auto &n = *order[i];
        const bool end = i + 1 == order.size() || order[i+1]->tick != n.tick;
        QVector<State> next;
        for (auto p : std::as_const(paths))
        {
            int lo = high, hi = 0, sum = 0, count = 0;
            for (int s = 0; s < strings(); ++s)
            {
                if (!p.active[s])
                    continue;
                auto held = order[p.active[s]-1];
                if (held->tick + held->length <= n.tick)
                {
                    p.active[s] = 0;
                    continue;
                }
                int f = fret(held->pitch, s);
                if (f > 0)
                {
                    lo = qMin(lo, f);
                    hi = qMax(hi, f);
                    sum += f;
                    ++count;
                }
            }
            for (int s = strings()-1; s >= -1; --s)
            {
                if (n.locked && (s < 0 || n.string != s))
                    continue;
                if (s >= 0 && (p.active[s] || !fits(n.pitch, s)))
                    continue;
                int f = s < 0 ? 0 : fret(n.pitch, s);
                int top = qMax(hi, f), bottom = f ? qMin(lo, f) : lo;
                if (top - bottom > span)
                    continue;
                State q = p;
                q.choice = s;
                if (s >= 0)
                    q.active[s] = i + 1;
                q.cost += s < 0 ? 100000 : .2 * f;
                if (end)
                {
                    q.center = double(sum + f) / qMax(1, count + int(f > 0));
                    q.cost += 8 * qMax(0, top - bottom) + 2 * top;
                    if (p.center >= 0)
                        q.cost += 4 * qAbs(q.center - p.center);
                }
                next.append(q);
            }
        }
        if (next.isEmpty())
            return false;
        std::stable_sort(next.begin(), next.end(), [](const State &a, const State &b) { return a.cost < b.cost; });
        paths.clear();
        for (auto &p : std::as_const(next))
        {
            if (std::any_of(paths.cbegin(), paths.cend(), [&](const State &q) {
                return p.active == q.active && p.center == q.center;
            }))
                continue;
            history.append(Step{p.parent, p.choice});
            paths.append(p);
            paths.last().parent = history.size()-1;
            if (paths.size() == 96)
                break;
        }
    }
    int i = order.size();
    for (int at = paths.front().parent; at >= 0; at = history[at].parent)
        order[--i]->string = history[at].string;
    return true;
}
} // namespace mt
