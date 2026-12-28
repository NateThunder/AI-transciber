#include "ScoreEdit.h"
#include <stdexcept>

namespace mt
{
namespace
{
void require(bool ok, QString message)
{
    if (!ok)
        throw std::runtime_error(message.toStdString());
}
QString describe(const Note &n, const Score &score, int part)
{
    auto &track = score.tracks[part];
    int i = score.barAt(n.tick);
    QString result = QString("Bar %1 +%2  %3  %4 ticks  vel %5  voice %6")
                         .arg(i + 1)
                         .arg(n.tick - score.boundaries[i])
                         .arg(pitchName(n.pitch))
                         .arg(n.length)
                         .arg(n.velocity)
                         .arg(n.voice);
    if (n.string >= 0)
        result += QString("  %1:%2").arg(n.string + 1).arg(track.tabFret(n));
    if (n.tie)
        result += "  tied";
    return result;
}
} // namespace

QString ScoreEdit::capture(Document &doc)
{
    *this = ScoreEdit{};
    original = doc.score;
    part = doc.part;
    auto &track = doc.track();
    int bar = original.barAt(doc.tick);
    first = original.boundaries[bar];
    limit = original.boundaries[bar + 1];
    QJsonArray notes;
    for (auto &n : std::as_const(track.notes))
    {
        if (doc.selection.isEmpty() ? (n.tick < first || n.tick >= limit) : !doc.selection.contains(n.id))
            continue;
        ids.insert(n.id);
        int i = original.barAt(n.tick);
        first = qMin(first, original.boundaries[i]);
        limit = qMax(limit, original.boundaries[i + 1]);
        notes.append(QJsonObject{{"id", n.id},
                                 {"pitch", n.pitch},
                                 {"tick", n.tick},
                                 {"length", n.length},
                                 {"velocity", n.velocity},
                                 {"voice", n.voice},
                                 {"tie", n.tie},
                                 {"bar", i + 1},
                                 {"string", n.string + 1},
                                 {"fret", n.string >= 0 ? track.tabFret(n) : -1},
                                 {"technique", n.technique},
                                 {"locked", n.locked}});
    }
    QJsonArray tuning;
    if (track.guitar)
        for (int s = 0; s < track.strings(); ++s)
            tuning.append(track.openPitch(s));
    QJsonObject data{{"notes", notes},           {"cursor", doc.tick}, {"firstTick", first},
                     {"endExclusive", limit},    {"openMidi", tuning}, {"lowestFret", track.low},
                     {"highestFret", track.high}};
    return QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact));
}

QString ScoreEdit::prepare(QString reply)
{
    changed.clear();
    reply = reply.trimmed();
    if (reply.startsWith("\x60\x60\x60") && reply.endsWith("\x60\x60\x60"))
        reply = reply.mid(reply.indexOf('\n') + 1).chopped(3);
    auto root = QJsonDocument::fromJson(reply.toUtf8()).object();
    auto edits = root["edits"].toArray();
    require(part >= 0 && !edits.isEmpty() && edits.size() <= 256,
            root["message"].toString("No valid edits returned. Try a smaller selection."));
    proposed = original;
    auto &track = proposed.tracks[part];
    QStringList preview;
    QSet<int> touched;
    bool refinger = false;
    for (auto item : edits)
    {
        auto obj = item.toObject();
        auto op = obj["op"].toString();
        bool add = op == "add";
        require(add || op == "update" || op == "delete", "Unsupported edit.");
        int id = add ? proposed.nextId++ : obj["id"].toInt(-1);
        require((add || ids.contains(id)) && !touched.contains(id), "Unknown or repeated note ID.");
        touched.insert(id);
        auto target = add ? nullptr : track.find(id);
        require(add || target, "Missing note.");
        if (op == "delete")
        {
            preview << "Remove  " + describe(*target, original, part);
            track.notes.removeIf([id](auto &n) { return n.id == id; });
            continue;
        }
        Note n = add ? Note{} : *target;
        n.id = id;
        if (add)
            require(obj.contains("pitch") && obj.contains("tick") && obj.contains("length"),
                    "Incomplete new note.");
        for (auto it = obj.begin(); it != obj.end(); ++it)
        {
            const auto key = it.key();
            if (key == "op" || key == "id")
                continue;
            if (key == "tie")
            {
                require(it.value().isBool(), "Invalid tie.");
                n.tie = it.value().toBool();
                continue;
            }
            int value = it.value().toInt(-1);
            require(value >= 0 && value <= maxTick, "Invalid edit value.");
            if (key == "pitch")
                n.pitch = value;
            else if (key == "tick")
                n.tick = value;
            else if (key == "length")
            {
                n.length = value;
                n.tuplet = 0;
            }
            else if (key == "voice")
                n.voice = value;
            else if (key == "velocity")
                n.velocity = value;
            else if (key == "string")
            {
                require(track.guitar && value >= 1 && value <= track.strings() && (!n.locked || value == n.string + 1),
                        "Invalid or locked string.");
                n.string = value - 1;
                n.locked = true;
            }
            else
                require(false, "Unsupported field: " + key);
        }
        if (target && *target == n)
            continue;
        require(n.tick >= first && n.tick < limit && n.length > 0 &&
                    n.length <= qMax(limit - first, target ? target->length : 0),
                "The edit extends beyond the permitted passage.");
        if (add || n.tick != target->tick || n.pitch != target->pitch || n.length != target->length ||
            n.string != target->string)
            refinger = true;
        changed.insert(id);
        if (add)
            track.notes.append(n);
        else
            *target = n;
    }
    if (refinger && track.guitar)
    {
        // Reserve every unedited string while solving the proposed notes as a group.
        auto copy = track;
        for (auto &n : copy.notes)
            if (!changed.contains(n.id))
                n.locked = true;
        copy.optimise(first, limit);
        for (auto &n : track.notes)
            if (changed.contains(n.id))
            {
                n.string = copy.find(n.id)->string;
                require(n.string >= 0 && track.fits(n, n.string),
                        "No playable fingering. Try a different pitch or unlock the string.");
                for (auto &other : std::as_const(track.notes))
                    if (other.id != n.id && !changed.contains(other.id) && other.string == n.string)
                        require(other.tick >= n.tick + n.length || n.tick >= other.tick + other.length,
                                "String already in use.");
            }
        for (auto &n : std::as_const(track.notes))
            if (changed.contains(n.id))
                for (auto &other : std::as_const(track.notes))
                    if (other.id != n.id && changed.contains(other.id) && other.string == n.string)
                        require(other.tick >= n.tick + n.length || n.tick >= other.tick + other.length,
                                "Two notes overlap on one string.");
    }
    auto error = proposed.validate();
    require(error.isEmpty(), error);
    proposed.rebuild();
    for (auto &n : std::as_const(track.notes))
        if (changed.contains(n.id))
        {
            auto before = original.tracks[part].find(n.id);
            if (before)
                preview << describe(*before, original, part) + "\n  → " + describe(n, proposed, part);
            else
                preview << "Add  " + describe(n, proposed, part);
        }
    require(proposed != original, "The score already matches that request.");
    return preview.join("\n\n");
}

bool ScoreEdit::apply(Document &doc)
{
    if (part != doc.part || original != doc.score || proposed == original)
        return false;
    doc.change([&] {
        doc.score = proposed;
        doc.selection = changed;
        if (!changed.isEmpty())
        {
            auto n = doc.track().find(*changed.begin());
            doc.tick = n->tick;
            doc.pitch = n->pitch;
            doc.voice = n->voice;
            if (n->string >= 0)
                doc.string = n->string;
        }
    });
    return doc.score != original;
}
} // namespace mt
