#pragma once
#include "../gui/Tuning.h"
#include "MergeTracks.h"

// Browser dialogs supply values only. Each mutation goes through Document's
// validation and undo stack, just like the desktop editor.
static QJsonObject edit(Editor &e, const QJsonObject &p)
{
    auto &d = e.doc;
    auto &s = d.score;
    auto &t = d.track();
    auto &v = e.display;
    const auto op = p["op"].toString();
    const int value = p["value"].toInt();
    const int bar = s.barAt(d.tick);
    auto error = [](const QString &message) { return QJsonObject{{"error", message}}; };
    if (op == "presets") {
        QJsonArray list;
        for (const auto &preset : presets()) {
            QJsonArray pitches;
            for (int pitch : preset.pitches) pitches.append(pitch);
            list.append(QJsonObject{{"name",preset.name},{"pitches",pitches},{"bass",preset.bass}});
        }
        return {{"list",list}};
    }
    if (op == "goto" && value>=1 && value<=s.bars.size()) {
        d.locate(s.boundaries[value-1],d.tab ? d.string : d.pitch,d.tab);
        e.staff->focusNote();
        return {};
    }
    if (op == "timeline") {
        QJsonArray spans;
        for (const auto &span : timeline(s,value))
            spans.append(QJsonArray{span.first,span.last,span.bpm,span.ms,span.until,s.barAt(span.first)});
        return {{"spans",spans}};
    }
    if (op == "state")
    {
        QJsonArray ids;
        for (int id : d.selection) ids.append(id);
        return {{"ids",ids},{"tick",d.tick},{"part",d.part},{"bar",bar},{"voice",d.voice},
                {"tuplet",d.tuplet},{"grid",d.grid},{"length",d.length},{"undo",d.canUndo()},{"redo",d.canRedo()}};
    }
    if (op == "copy" || op == "cut") e.staff->copyNotes(op == "cut");
    else if (op == "paste") e.staff->pasteNotes();
    else if (op == "all") {
        for (const auto &n : t.notes) d.selection.insert(n.id);
        emit d.moved();
    }
    else if (op == "rest") d.erase(true);
    else if (op == "move") e.staff->moveString(value);
    else if (op == "key") {
        QKeyEvent event(QEvent::KeyPress, value, Qt::KeyboardModifiers(p["mods"].toInt()));
        QApplication::sendEvent(e.staff, &event);
    }
    else if (op == "view") {
        if (p.contains("floating")) e.floatRoll(p["floating"].toBool());
        if (p.contains("mode")) v.mode = StaffMode(value);
        if (p.contains("page")) v.page = p["page"].toBool();
        if (p.contains("light")) v.light = p["light"].toBool();
        if (p.contains("locks")) v.tabLocks = p["locks"].toBool();
        if (p.contains("ties")) v.tabTies = p["ties"].toBool();
        if (p.contains("free")) d.freeTime = p["free"].toBool();
        if (p.contains("size")) v.staffSize = p["size"].toInt();
        if (p.contains("spacing")) v.tabSpacing = p["spacing"].toInt();
        if (p.contains("measures")) v.measures = p["measures"].toInt();
        if (p.contains("zoom")) v.zoom = p["zoom"].toInt();
        if (p.contains("labels")) v.labels = p["labels"].toInt();
        if (p.contains("neck")) e.neckArea->setVisible(p["neck"].toBool());
        if (p.contains("lane")) {
            v.lane = p["lane"].toInt();
            e.laneArea->setVisible(v.lane >= -2);
        }
        for (auto c : {e.staff,e.roll,e.neck,e.lane}) { c->resizeContent(); c->update(); }
    }
    else if (op == "voice") {
        d.voice = value;
        d.editNotes([&](Note &n){ n.voice = value; });
    }
    else if (op == "tuplet") {
        d.tuplet = value;
        d.editNotes([&](Note &n){ n.tuplet = value; n.length = d.entryLength(n.tick); n.gate = qMax(1-n.length,n.gate); },true);
    }
    else if (op == "lock") d.editNotes([](Note &n){ if (n.string >= 0) n.locked = !n.locked; });
    else if (op == "timing" || op == "human" || op == "reset") {
        d.change([&] {
            for (auto &n : t.notes) if (d.selection.contains(n.id)) {
                n.offset = qMax(-n.tick, op == "human" ? QRandomGenerator::global()->bounded(2*value+1)-value : value);
                if (op != "human") n.gate = qMax(1-n.length,p["gate"].toInt());
                n.edited = true;
            }
        },false,true);
    }
    else if (op == "snap") d.editNotes([&](Note &n) {
        n.tick = snap(n.start(),d.grid);
        n.length = qMax(d.grid,snap(n.duration(),d.grid));
        n.tuplet = n.offset = n.gate = 0;
    },true);
    else if (op == "quantise") {
        Score next = s;
        int changes = 0;
        const bool selected = p["selected"].toBool();
        if (selected && d.selection.isEmpty()) return error("Select notes first.");
        for (int i=0;i<next.tracks.size();++i) {
            if (selected && i != d.part) continue;
            auto &track = next.tracks[i];
            quantise(track,value,p["phase"].toInt(),selected ? d.selection : QSet<int>{},p["overwrite"].toBool());
            for (int j=0;j<track.notes.size();++j)
                if (track.notes[j] != s.tracks[i].notes[j]) ++changes;
        }
        if (p["preview"].toBool()) return {{"changes",changes}};
        d.change([&]{ s = next; },false,true);
    }
    else if (op == "properties") d.change([&] {
        s.title = p["title"].toString();
        s.bpm = value;
        s.bars[0].tempo = value;
    });
    else if (op == "bar") d.change([&] {
        s.bars[bar] = Bar{value,p["unit"].toInt(),p["tempo"].toInt(),p["ending"].toInt(),
                          p["begin"].toBool(),p["repeat"].toBool()};
        if (p["following"].toBool())
            for (int i=bar+1;i<s.bars.size();++i) {
                s.bars[i].beats = value;
                s.bars[i].unit = s.bars[bar].unit;
            }
    });
    else if (op == "chord") d.change([&]{
        auto name = p["name"].toString().trimmed();
        if (name.isEmpty()) s.chords.remove(d.tick);
        else s.chords[d.tick] = name;
    });
    else if (op == "add" || op == "instrument") {
        Track next = op == "add" ? Track{} : t;
        next.name = p["name"].toString();
        next.program = value;
        next.guitar = p["kind"] == "guitar";
        next.drums = p["kind"] == "drums";
        next.bass = p["bass"].toBool();
        next.flats = p["flats"].toBool();
        next.showTuning = p["show"].toBool();
        next.capo = p["capo"].toInt();
        next.partialCapo = p["partial"].toInt();
        next.partialMask = p["mask"].toInt();
        next.low = p["low"].toInt();
        next.high = p["high"].toInt();
        next.tuning.clear();
        for (auto pitch : p["tuning"].toArray()) next.tuning.append(pitch.toInt(-1));
        if (next.strings()<1 || next.strings()>maxStrings) return error("Use 1 to 12 strings.");
        if (op == "instrument" && (next.tuning != t.tuning || next.capo != t.capo ||
            next.partialMask != t.partialMask || next.partialCapo != t.partialCapo ||
            next.low != t.low || next.high != t.high || next.guitar != t.guitar)) {
            next.tuningLabel.clear();
            auto message = next.retune(t,p["keep"].toBool());
            if (!message.isEmpty()) return error(message);
        }
        if (p.contains("label")) next.tuningLabel = p["label"].toString();
        d.change([&] {
            if (op == "add") {
                d.part = s.tracks.size();
                s.tracks.append(next);
                d.selection.clear();
                d.string = 0;
            } else d.track() = next;
        });
    }
    else if (op == "remove" && s.tracks.size()>1) d.change([&]{
        s.tracks.removeAt(d.part);
        d.part = qMin(d.part,int(s.tracks.size()-1));
        d.selection.clear();
    });
    else if (op == "merge") {
        QVector<int> parts;
        for (int i=0;i<s.tracks.size();++i)
            if (p["track"+QString::number(i)].toBool() && !s.tracks[i].drums && !s.tracks[i].notes.isEmpty())
                parts.append(i);
        if (parts.size()<2 || value < -1 || value >= s.tracks.size())
            return error("Choose at least two non-empty pitched tracks.");
        auto plan = mergeParts(s,parts,value);
        const auto before = plan.guitar.notes;
        plan.guitar.arrangeTab(p["span"].toInt(5));
        if (plan.guitar.notes.isEmpty()) return error("No playable notes in this merge.");
        if (p["preview"].toBool()) {
            QHash<int,int> pitches;
            for (const auto &n : before) pitches[n.id] = n.pitch;
            int shifted = 0;
            for (const auto &n : plan.guitar.notes) shifted += pitches.value(n.id)!=n.pitch;
            return {{"input",plan.inputCount},{"combined",int(plan.inputCount-before.size())},
                    {"shifted",shifted},{"removed",int(before.size()-plan.guitar.notes.size())},
                    {"output",int(plan.guitar.notes.size())}};
        }
        d.change([&]{
            if (p["mute"].toBool())
                for (int i : parts) s.tracks[i].mute = true;
            s.nextId = plan.nextId;
            d.part = s.tracks.size();
            s.tracks.append(std::move(plan.guitar));
            d.selection.clear();
        });
    }
    else if (op == "tab" || op == "choices") {
        QString message;
        if (!t.guitar || t.drums) return error("Choose a fretted instrument first.");
        if (s.sourceTab) return error("Original TAB preserved. Automatic fingering changes are disabled.");
        if (op == "tab") {
            auto next = t;
            if (!next.midi2tab(value,&s,&message)) return error(message);
            d.change([&]{ t = next; });
        } else {
            if (d.selection.isEmpty()) return error("Select a passage first.");
            auto choices = tabChoices(t,value,&s,d.selection,&message,5);
            choices.removeIf([&](const TabChoice &choice) {
                for (auto it=choice.strings.begin();it!=choice.strings.end();++it)
                    if (t.notes[it.key()].string != it.value()) return false;
                return true;
            });
            if (choices.isEmpty()) return error(message.isEmpty() ? "No playable alternatives." : message);
            int index = p["index"].toInt(-1);
            if (index < 0) {
                QJsonArray labels;
                for (const auto &choice : choices) {
                    QStringList frets;
                    for (auto it=choice.strings.begin();it!=choice.strings.end();++it) {
                        auto n = t.notes[it.key()];
                        n.string = it.value();
                        frets << (n.string < 0 ? "?" : QString("%1:%2").arg(n.string+1).arg(t.tabFret(n)));
                    }
                    labels.append(frets.join(" "));
                }
                return {{"labels",labels}};
            }
            if (index < choices.size()) d.change([&] {
                const auto &map = choices[index].strings;
                for (auto it=map.begin();it!=map.end();++it)
                    if (it.value()>=0 && !t.notes[it.key()].locked) t.notes[it.key()].string = it.value();
            });
        }
    }
    return {};
}