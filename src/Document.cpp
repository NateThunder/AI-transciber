#include "Document.h"

namespace mt
{
void Document::replace(Score data, QString filename, bool imported)
{
    score = std::move(data);
    path = filename;
    part = tick = string = 0;
    pitch = track().openPitch(0);
    selection.clear();
    past.clear();
    future.clear();
    saved = imported ? -1 : 0;
    counter = revision = 0;
    string = qBound(0, string, track().strings() - 1);
    emit changed();
}

bool Document::save(const QString &filename)
{
    QSaveFile file(filename);
    auto bytes = score.json();
    if (!file.open(QFile::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit())
    {
        emit warning(file.errorString());
        return false;
    }
    path = filename;
    saved = revision;
    emit moved();
    return true;
}

void Document::restore(const State &s)
{
    score = s.score;
    part = s.part;
    tick = s.tick;
    revision = s.revision;
    selection = s.selection;
    if (!selection.isEmpty())
        if (auto n = track().find(*selection.begin()))
        {
            pitch = n->pitch;
            if (n->string >= 0)
                string = n->string;
        }
    string = qBound(0, string, track().strings() - 1);
    emit changed();
}

void Document::undo(bool redo)
{
    auto &from = redo ? future : past;
    if (from.isEmpty())
        return;
    (redo ? past : future).append(state());
    restore(from.takeLast());
}

void Document::change(const std::function<void()> &action, bool merge, bool automatic)
{
    auto before = state();
    action();
    if (!automatic)
    {
        QHash<int, const Note *> previous;
        for (const auto &partBefore : std::as_const(before.score.tracks))
            for (const auto &note : partBefore.notes)
                previous.insert(note.id, &note);
        for (auto &current : score.tracks)
            for (auto &note : current.notes)
            {
                auto old = previous.value(note.id);
                if (old && *old == note)
                    continue;
                note.edited = true;
                if (old && old->sourceTick >= 0)
                {
                    note.sourceTick = old->sourceTick;
                    note.sourceLength = old->sourceLength;
                    note.sourceVelocity = old->sourceVelocity;
                    note.offset = note.sourceTick - note.tick;
                    note.gate = note.sourceLength - note.length;
                }
            }
    }
    auto error = score.validate();
    if (error.isEmpty() && track().guitar)
    {
        for (const auto &n : std::as_const(track().notes))
        {
            if (!n.locked || !selection.contains(n.id))
                continue;
            for (const auto &other : std::as_const(track().notes))
            {
                if (other.id == n.id || !other.locked || other.string != n.string)
                    continue;
                if (n.tick < other.tick + other.length && n.tick + n.length > other.tick)
                {
                    error = "Locked notes overlap on string " + QString::number(n.string + 1) +
                            ". Unlock one fingering first.";
                    break;
                }
            }
            if (!error.isEmpty())
                break;
        }
    }
    if (error.isEmpty())
    {
        score.rebuild();
        if (score.end() > maxTick)
            error = "Score too long.";
    }
    if (!error.isEmpty())
    {
        restore(before);
        emit warning(error);
        return;
    }
    if (score == before.score)
    {
        emit moved();
        return;
    }
    if (!merge || past.isEmpty() || saved == revision)
        past.append(before);
    if (past.size() > 100)
        past.removeFirst();
    future.clear();
    revision = ++counter;
    tick = qBound(0, tick, score.end() - 1);
    string = qBound(0, string, track().strings() - 1);
    emit changed();
}

void Document::select(int id, bool extend)
{
    if (!extend)
        selection.clear();
    if (auto n = track().find(id))
    {
        if (extend && selection.contains(id))
            selection.remove(id);
        else
            selection.insert(id);
        pitch = n->pitch;
        tick = n->tick;
        voice = n->voice;
        if (n->string >= 0)
            string = n->string;
    }
    emit moved();
}

void Document::locate(int time, int row, bool inTab)
{
    tick = qBound(0, time, score.end() - 1);
    tab = inTab;
    if (tab)
        string = qBound(0, row, track().strings() - 1);
    else
        pitch = qBound(0, row, 127);
    selection.clear();
    for (const auto &n : std::as_const(track().notes))
    {
        if (n.tick == tick && (tab ? n.string == string : n.pitch == pitch) && n.voice == voice)
        {
            select(n.id);
            return;
        }
    }
    if (tab)
        pitch = track().openPitch(string);
    emit moved();
}

void Document::erase(bool rest)
{
    change([&] {
        track().notes.removeIf(
            [&](const Note &n) { return rest ? n.tick == tick && n.voice == voice : selection.contains(n.id); });
        selection.clear();
    });
}

void Document::optimiseSelection()
{
    int first = tick, last = tick;
    for (auto &n : std::as_const(track().notes))
        if (selection.contains(n.id))
        {
            first = qMin(first, n.tick);
            last = qMax(last, n.tick + n.length);
        }
    track().optimise(qMax(0, first - 4 * quarter), last + 4 * quarter);
}

void Document::add(Note n)
{
    n.velocity = velocity;
    n.id = score.nextId++;
    track().notes.append(n);
    selection = {n.id};
    tick = n.tick;
    pitch = n.pitch;
}

void Document::enter(int fret, int requested, bool merge)
{
    auto &t = track();
    if (!t.guitar)
        requested = -1;
    int value = tab ? t.openPitch(string) + fret : pitch;
    if (requested >= 0 && !t.fits(value, requested))
    {
        emit warning("Outside this string's fret range.");
        return;
    }
    change(
        [&] {
            auto &current = track();
            Note *target = nullptr;
            for (auto &n : current.notes)
                if (n.tick == tick && n.voice == voice &&
                    (requested >= 0 ? n.string == requested : n.pitch == value))
                {
                    target = &n;
                    break;
                }
            if (!target)
            {
                add(Note{0, tick, entryLength(tick), value, requested, voice});
                target = &current.notes.last();
                target->tuplet = tuplet;
            }
            target->pitch = value;
            target->string = requested;
            target->locked = requested >= 0;
            selection = {target->id};
            pitch = value;
            if (requested >= 0)
                string = requested;
            optimiseSelection();
        },
        merge);
    if (value >= 0 && value <= 127)
        emit preview(value);
}

void Document::editNotes(const std::function<void(Note &)> &action, bool optimise)
{
    if (selection.isEmpty())
        return;
    change([&] {
        for (auto &n : track().notes)
            if (selection.contains(n.id))
                action(n);
        if (optimise)
            optimiseSelection();
        if (auto n = track().find(*selection.begin()))
        {
            tick = n->tick;
            pitch = n->pitch;
            if (n->string >= 0)
                string = n->string;
        }
    });
}
} // namespace mt
