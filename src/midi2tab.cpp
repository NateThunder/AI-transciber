#include "Score.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace mt
{
namespace
{
using Strings = std::array<int, maxStrings>;
struct State
{
    Strings active{}; // one-based indices into Track::notes
    std::array<int, 4> last{}, lane{};
    double cost = 0, center = -1, lastMs = 0;
    int parent = -1, choice = -1, missing = 0, peakFingers = 0, peakSpan = 0;
    double travel = 0;
};

struct Step { int parent, string; };

// Use written bar order once, regardless of playback repeats.
struct Clock
{
    QVector<int> ticks{0};
    QVector<double> ms{0}, rates;
    explicit Clock(const Score *score)
    {
        if (score)
        {
            int bpm = score->bpm;
            for (const auto &bar : score->bars)
            {
                if (bar.tempo)
                    bpm = bar.tempo;
                rates.append(60000. / (quarter * qMax(1, bpm)));
                ms.append(ms.last() + bar.length() * rates.last());
                ticks.append(ticks.last() + bar.length());
            }
        }
        if (rates.isEmpty())
            rates.append(500. / quarter);
    }
    double at(int tick) const
    {
        int i = int(std::upper_bound(ticks.begin(), ticks.end(), tick) - ticks.begin()) - 1;
        i = qBound(0, i, int(rates.size()) - 1);
        return ms[i] + (tick - ticks[i]) * rates[i];
    }
};

// Physical frets matter on a partial capo. An open string must ring clear
// unless its capo already stops it at or above the proposed barre.
struct Grip
{
    Strings frets{}, open{};
    int low = 1000, high = 0, sum = 0, count = 0, fingers = 0;
    double spacing = 0;
    int span() const { return qMax(0, high - low); }

    bool measure(const Track &track, const Strings &active, int maxSpan)
    {
        int prev = -1;
        for (int s = 0; s < track.strings(); ++s)
        {
            if (!active[s])
                continue;
            const Note &n = track.notes[active[s] - 1];
            int f = n.harmonic ? n.harmonic->baseFret : track.fret(n.pitch, s);
            const int capo = track.openPitch(s) - track.tuning[s];
            open[s] = capo + 1;
            if (prev >= 0)
            {
                spacing += .55 * (s - prev - 1);
                if (track.notes[active[prev]-1].pitch < n.pitch)
                    spacing += 1.6;
            }
            prev = s;
            if (!f)
                continue;
            f += capo;
            frets[s] = f;
            low = qMin(low, f);
            high = qMax(high, f);
            sum += f;
            ++count;
            if (span() > maxSpan)
                return false;
            // Count one finger for a contiguous barre. Higher frets may
            // overlay it, but any lower sounding string splits the barre.
            bool covered = false;
            for (int j = s - 1; j >= 0; --j)
            {
                if (!active[j])
                    continue;
                if (frets[j] == f)
                {
                    covered = true;
                    break;
                }
                if ((frets[j] ? frets[j] : open[j] - 1) < f)
                    break;
            }
            if (!covered && ++fingers > 4)
                return false;
        }
        return true;
    }
};

bool fixed(const Note &n)
{
    return n.locked || n.harmonic || n.technique.contains("harmonic", Qt::CaseInsensitive);
}

QString conflict(const Note &n, int span)
{
    return QString("No playable TAB found for %1 at tick %2. Check held strings, locks, four-finger reach and span %3.")
        .arg(pitchName(n.pitch, false)).arg(n.tick).arg(span);
}
} // namespace

// Adapted from stephenmthomas/midi2tab. Keep full histories for alternative
// selection previews. The automatic route favours coverage before comfort.
QVector<TabChoice> tabChoices(const Track &t, int span, const Score *score,
                              const QSet<int> &selection, QString *error, int limit)
{
    const bool preview = !selection.isEmpty();
    auto fail = [&](QString message) {
        if (error)
            *error = message;
        return QVector<TabChoice>{};
    };
    if (error)
        error->clear();
    if (!t.guitar || t.drums || t.strings() < 1 || t.strings() > maxStrings || span < 0)
        return fail("Choose a fretted track and a valid span.");
    if (score && score->sourceTab)
        return fail("Original TAB preserved. Fingering changes are disabled for this score.");
    // The editor can create fresh ties after import. Treat each chain as
    // one hold during search, then project changes back onto the original IDs.
    if (std::any_of(t.notes.cbegin(), t.notes.cend(), [](const Note &n) { return n.tie; }))
    {
        Track joined = t;
        const auto heads = joined.joinWrittenTies();
        if (!heads.isEmpty())
        {
            QHash<int, int> index;
            QSet<int> chosen;
            for (int i = 0; i < joined.notes.size(); ++i)
                index.insert(joined.notes[i].id, i);
            for (const Note &n : t.notes)
            {
                const int head = heads.value(n.id, n.id);
                if (selection.contains(n.id))
                    chosen.insert(head);
                if (fixed(n) || (preview && !selection.contains(n.id)))
                    joined.notes[index.value(head)].locked = true;
            }
            if (preview && chosen.isEmpty())
                return fail("Select notes on the current track.");
            auto options = tabChoices(joined, span, score, chosen, error, limit);
            for (auto &pick : options)
            {
                const auto strings = std::exchange(pick.strings, QMap<int, int>{});
                pick.missing = 0;
                for (int i = 0; i < t.notes.size(); ++i)
                {
                    const int id = t.notes[i].id;
                    if (preview && !selection.contains(id))
                        continue;
                    int s = strings.value(index.value(heads.value(id, id)), -1);
                    pick.strings.insert(i, s);
                    pick.missing += s < 0;
                }
            }
            return options;
        }
    }
    Clock clock(score);
    int begin = maxTick, finish = 0;
    QSet<int> voices;
    if (preview)
    {
        bool movable = false;
        for (const Note &n : t.notes)
            if (selection.contains(n.id))
            {
                voices.insert(n.voice);
                begin = qMin(begin, n.tick);
                finish = qMax(finish, n.tick + n.length);
                movable |= !fixed(n);
            }
        if (!movable)
            return fail("Select at least one unlocked, ordinary guitar note.");
    }

    // Keep the neighbouring chord and each selected voice's neighbours.
    // A bass attack between melody notes must not hide the previous melody.
    int left = -1, right = maxTick;
    if (preview)
    {
        QHash<int, int> previous, following;
        for (const Note &n : t.notes)
        {
            if (n.string < 0)
                continue;
            if (n.tick < begin)
            {
                left = qMax(left, n.tick);
                if (voices.contains(n.voice) && clock.at(begin) - clock.at(n.start()) < 1400.)
                    previous[n.voice] = qMax(previous.value(n.voice, -1), n.tick);
            }
            if (n.tick >= finish)
            {
                right = qMin(right, n.tick);
                if (voices.contains(n.voice) && clock.at(n.start()) - clock.at(finish) < 1400.)
                    following[n.voice] = qMin(following.value(n.voice, maxTick), n.tick);
            }
        }
        for (int tick : std::as_const(previous))
            left = qMin(left, tick);
        for (int tick : std::as_const(following))
            right = qMax(right, tick);
    }
    struct Event { int index; bool reserved; int options; unsigned blocked = 0; };
    QVector<Event> order;
    for (int i = 0; i < t.notes.size(); ++i)
    {
        const Note &n = t.notes[i];
        bool outside = preview && !selection.contains(n.id);
        if (outside && ((n.tick + n.length <= begin && n.tick < left) || n.tick > right || n.string < 0))
            continue;
        int options = 0;
        for (int s = 0; s < t.strings(); ++s)
            options += t.fits(n,s);
        order.append({i, outside || fixed(n), options});
    }
    std::stable_sort(order.begin(), order.end(), [&](const Event &a, const Event &b) {
        const Note &x = t.notes[a.index], &y = t.notes[b.index];
        if (x.tick != y.tick)
            return x.tick < y.tick;
        if (a.reserved != b.reserved)
            return a.reserved;
        if (a.options != b.options)
            return a.options < b.options;
        return x.pitch < y.pitch;
    });
    // Reserve a string before pruning the beam if a later fixed attack
    // needs it while this note would still be sounding.
    Strings nextFixed;
    nextFixed.fill(maxTick);
    for (auto it = order.rbegin(); it != order.rend(); ++it)
    {
        const Note &n = t.notes[it->index];
        for (int s = 0; s < t.strings(); ++s)
            if (nextFixed[s] < n.tick + n.length)
                it->blocked |= 1u << s;
        if (it->reserved && n.string >= 0 && n.string < t.strings())
            nextFixed[n.string] = n.tick;
    }
    QVector<State> paths(1);
    QVector<Step> history;
    for (int i = 0; i < order.size(); ++i)
    {
        auto event = order[i];
        const Note &n = t.notes[event.index];
        bool end = i + 1 == order.size() || t.notes[order[i+1].index].tick != n.tick;
        double now = clock.at(n.start());
        int voice = qBound(1, n.voice, 4) - 1;
        QVector<State> next;
        for (State p : std::as_const(paths))
        {
            for (int &index : p.active)
                if (index && t.notes[index-1].tick + t.notes[index-1].length <= n.tick)
                    index = 0;
            for (int s = t.strings()-1; s >= (preview || event.reserved ? 0 : -1); --s)
            {
                if (event.reserved && n.string != s)
                    continue;
                if (s >= 0 && (p.active[s] || (event.blocked & (1u << s)) || !t.fits(n, s)))
                    continue;
                State q = p;
                q.choice = s;
                if (s >= 0)
                {
                    q.active[s] = event.index + 1;
                    q.cost += .2 * (n.harmonic ? n.harmonic->baseFret : t.fret(n.pitch, s));
                    if (p.last[voice])
                    {
                        const auto &prior = t.notes[p.last[voice]-1];
                        if (prior.tick != n.tick && prior.tick + prior.length <= n.tick)
                        {
                            int jump = qAbs(s - p.lane[voice]);
                            double continuity = qBound(0., 1. - (now - clock.at(prior.start())) / 1400., 1.);
                            q.cost += continuity * (jump * 1.5 + (jump && prior.pitch == n.pitch ? 4. : 0.));
                        }
                    }
                    q.last[voice] = event.index + 1;
                    q.lane[voice] = s;
                }
                else
                    ++q.missing;
                Grip grip;
                if (!grip.measure(t, q.active, span))
                    continue;
                if (end)
                {
                    q.peakFingers = qMax(q.peakFingers, grip.fingers);
                    q.peakSpan = qMax(q.peakSpan, grip.span());
                    // The same span is wider near the nut. Use a 648 mm scale
                    // for a relative comfort penalty, not a hard hand-size rule.
                    double reach = grip.count ? 648 * (std::exp2(-grip.low / 12.) -
                                                       std::exp2(-grip.high / 12.)) : 0;
                    q.cost += 6. * grip.span() + 1.65 * grip.high + grip.spacing +
                              .2 * qMax(0., reach - 95.) + .65 * (grip.count - grip.fingers);
                    q.center = grip.count ? double(grip.sum) / grip.count : qMax(0., p.center);
                    if (p.center >= 0 && grip.count)
                    {
                        double distance = qAbs(q.center - p.center);
                        double elapsed = qMax(0., now - p.lastMs);
                        double weight = qBound(.65, 2400. / (elapsed + 100.), 12.);
                        q.cost += weight * distance;
                        q.travel += distance;
                    }
                    if (grip.count || p.center < 0)
                        q.lastMs = now;
                }
                next.append(q);
            }
        }
        if (next.isEmpty())
            return fail(conflict(n, span));
        std::stable_sort(next.begin(), next.end(), [](const State &a, const State &b) {
            return a.missing != b.missing ? a.missing < b.missing : a.cost < b.cost;
        });
        paths.clear();
        for (const State &p : std::as_const(next))
        {
            int equivalent = 0;
            for (const auto &q : std::as_const(paths))
                if (p.active == q.active && p.center == q.center && p.lastMs == q.lastMs &&
                    p.last == q.last && p.lane == q.lane)
                    ++equivalent;
            if (equivalent >= (preview ? limit : 1))
                continue;
            history.append({p.parent, p.choice});
            paths.append(p);
            paths.last().parent = int(history.size()) - 1;
            if (paths.size() == 96)
                break;
        }
    }
    QVector<TabChoice> results;
    for (const auto &path : std::as_const(paths))
    {
        TabChoice pick;
        pick.cost = path.cost;
        pick.travel = path.travel;
        pick.fingers = path.peakFingers;
        pick.span = path.peakSpan;
        pick.missing = path.missing;
        int i = int(order.size());
        for (int at = path.parent; at >= 0; at = history[at].parent)
        {
            const int index = order[--i].index;
            if (!preview || selection.contains(t.notes[index].id))
                pick.strings.insert(index, history[at].string);
        }
        if (std::none_of(results.cbegin(), results.cend(), [&](const auto &r) { return r.strings == pick.strings; }))
            results.append(pick);
        if (results.size() >= limit)
            break;
    }
    return results;
}

bool Track::midi2tab(int span, const Score *score, QString *error)
{
    const auto options = tabChoices(*this, span, score, {}, error, 1);
    if (options.isEmpty())
        return false;
    for (auto it = options.first().strings.cbegin(); it != options.first().strings.cend(); ++it)
        notes[it.key()].string = it.value();
    if (error && options.first().missing)
    {
        const auto &n = *std::find_if(notes.cbegin(), notes.cend(), [](const Note &n) { return n.string < 0; });
        *error = QString("MIDI2Tab kept %1 unassigned note(s). First is %2 at tick %3. Check tuning, held strings and reach.")
                     .arg(options.first().missing).arg(pitchName(n.pitch, false)).arg(n.tick);
    }
    return true;
}
} // namespace mt
