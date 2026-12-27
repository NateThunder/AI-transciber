#include "Document.h"
#include "MergeTracks.h"
#include "ScoreEdit.h"
using namespace mt;
#define CHECK(expr)                                                                                               \
    do                                                                                                            \
    {                                                                                                             \
        if (!(expr))                                                                                              \
        {                                                                                                         \
            qCritical() << #expr << __LINE__;                                                                     \
            return 1;                                                                                             \
        }                                                                                                         \
    } while (false)
int main(int argc, char **argv)
{
    {
        Track t;
        t.notes = {{1, 0, quarter, 64}, {2, quarter, quarter, 69}};
        CHECK(t.midi2tab(5));
        // Using fret 5 twice costs less than moving from an open string to fret 5.
        CHECK(t.notes[0].string == 1 && t.notes[1].string == 0);
        t.notes = {{1, 0, quarter, 68}, {2, 120, 120, 74}};
        t.notes[1].locked = true;
        t.notes[1].string = 0;
        CHECK(t.midi2tab(5));
        CHECK(t.notes[0].string == 1 && t.notes[1].string == 0 && t.notes[1].locked);
        t.notes = {{1, 0, quarter, 40}, {2, 0, quarter, 45}, {3, 0, quarter, 52},
                   {4, 0, quarter, 57}, {5, 0, quarter, 61}, {6, 0, quarter, 64}, {7, 0, quarter, 99}};
        CHECK(t.midi2tab(0));
        CHECK(t.notes.size() == 7 && t.notes.last().pitch == 99 && t.notes.last().string == -1);
        for (int i = 0; i < 6; ++i)
            CHECK(t.notes[i].string == 5-i);
        Score score;
        score.tracks[0] = t;
        score.nextId = 8;
        CHECK(!Score::parse(score.json()).sourceTab);
        auto old = QJsonDocument::fromJson(score.json()).object();
        old.remove("sourceTab");
        auto protectedScore = Score::parse(QJsonDocument(old).toJson());
        CHECK(protectedScore.sourceTab && Score::parse(protectedScore.json()).sourceTab);
    }
    // Optionally check a converted local score without committing the user's music.
    if (argc == 2)
    {
        QFile input(QString::fromLocal8Bit(argv[1]));
        CHECK(input.open(QIODevice::ReadOnly));
        const auto score = Score::parse(input.readAll());
        CHECK(Score::parse(score.json()) == score);
        QMap<QString, int> combinations;
        for (const auto &track : score.tracks)
            for (const auto &note : track.notes)
                ++combinations[note.technique];
        qInfo() << combinations;
    }
    {
        Track track;
        Note n;
        n.string = 0;
        n.pitch = 76;
        n.setEffect("Artificial harmonic", true);
        n.setEffect("Vibrato", true);
        CHECK(track.playbackPitch(n) == 88 && n.hasEffect("Vibrato"));
        n.setEffect("Natural harmonic", true);
        CHECK(track.playbackPitch(n) == 76 && !n.hasEffect("Artificial harmonic"));
        n.setEffect("Vibrato", false);
        CHECK(n.technique == "Natural harmonic");
        n.setEffect("Clear", false);
        CHECK(n.technique.isEmpty());
    }
    {
        auto pair = [](int upper, int lower, int span, int later = 0) {
            Track t;
            t.tuning = {64, 40};
            t.notes = {{1, 0, quarter, lower}, {2, later, quarter, upper}};
            t.arrangeTab(span);
            return t.notes;
        };
        CHECK(pair(71, 42, 5).size() == 2);
        CHECK(pair(72, 42, 5).size() == 1);
        CHECK(pair(72, 42, 6).size() == 2);
        CHECK(pair(72, 42, 5, 120).size() == 1);
        CHECK(pair(78, 40, 5).last().pitch == 78);
        auto shifted = pair(78, 42, 5);
        CHECK(shifted.size() == 2 && shifted.last().pitch == 66);
        Track t;
        for (int pitch : {66, 64, 68, 66, 63, 42})
            t.notes.append(Note{int(t.notes.size()) + 1, 0, quarter, pitch});
        t.arrangeTab(5);
        int bottom = 36, top = 0;
        QSet<int> tones, strings;
        for (const auto &n : t.notes)
        {
            CHECK(t.fits(n.pitch, n.string) && !strings.contains(n.string));
            strings.insert(n.string);
            tones.insert(n.pitch % 12);
            if (int f = t.fret(n.pitch, n.string))
            {
                bottom = qMin(bottom, f);
                top = qMax(top, f);
            }
        }
        CHECK(top - bottom <= 5 && tones.size() == 4);
    }
    {
        Track t;
        t.notes = {{1, 0, quarter, 68}};
        t.arrangeTab(5);
        CHECK(t.notes.first().string == 0);
        FretCosts cost;
        cost[1] = {40, 0, 40, 40, 40, 40};
        t.arrangeTab(5, cost);
        CHECK(t.notes.first().string == 1 && t.notes.first().pitch == 68);
    }
    {
        // The first note must move to the B string to leave high E available.
        Track held;
        held.notes = {{1, 0, 480, 68}, {2, 120, 120, 74}};
        held.arrangeTab(5);
        CHECK(held.notes.size() == 2 && held.notes[0].pitch == 68 && held.notes[1].pitch == 74);
        CHECK(held.notes[0].string == 1 && held.notes[1].string == 0);
        Track open;
        for (int pitch : {45, 52, 56, 61, 64})
            open.notes.append(Note{int(open.notes.size()) + 1, 0, quarter, pitch});
        open.arrangeTab(5);
        CHECK(open.notes.size() == 5);
        for (int i = 0; i < 5; ++i)
            CHECK(open.notes[i].string == 4 - i);
        Track moving;
        moving.notes = {{1, 0, 120, 68}, {2, 120, 120, 79}, {3, 240, 120, 80}};
        moving.arrangeTab(5);
        CHECK(moving.notes.size() == 3 && moving.notes[0].string == 2);
        CHECK(moving.notes[1].string == 0 && moving.notes[2].string == 0);
        auto repeat = moving;
        repeat.arrangeTab(5);
        CHECK(repeat == moving);
    }
    {
        Score score;
        score.tracks.resize(3);
        score.nextId = 10;
        score.tracks[0].notes = {{1, 0, 240, 64}, {2, 240, 120, 64}};
        score.tracks[1].notes = {{3, 0, 240, 64}, {4, 0, 240, 59}};
        score.tracks[2].notes = {{5, 0, 240, 64}};
        score.tracks[1].notes[0].offset = 10;
        score.tracks[2].notes[0].offset = 20;
        score.tracks[2].notes[0].velocity = 120;
        const auto original = score;
        auto result = mergeParts(score, {0, 1, 2}, -1);
        CHECK(score == original && result.inputCount == 5 && result.guitar.notes.size() == 3);
        auto n = result.guitar.notes.first();
        CHECK(n.start() == 11 && n.duration() == 239 && n.velocity == 105);
        CHECK(result.sources[n.id].size() == 3 && n.id == 10 && result.nextId == 13);
        CHECK(result.guitar.notes[1].pitch == 59 && result.guitar.notes[2].tick == 240);
        CHECK(mergeParts(score, {0, 1}, -1).inputCount == 4);
        score.tracks[0].notes = {{1, 0, 10, 64}, {2, 15, 100, 64}};
        score.tracks[1].notes = {{3, 12, 2, 64}};
        CHECK(mergeParts(score, {0, 1}, -1).guitar.notes.size() == 3);
        score.tracks[0].notes = {{1, 0, 120, 64}, {2, 10, 100, 64}};
        score.tracks[1].notes = {{3, 12, 120, 64}};
        CHECK(mergeParts(score, {0, 1}, -1).guitar.notes.size() == 2);
        score.tracks[0].notes = {{1, 0, 120, 64}, {2, 1920, 120, 64}};
        score.tracks[1].notes = {{3, 25, 120, 64}, {4, 1945, 120, 64}};
        score.bpm = 40;
        score.rebuild();
        score.bars[1].tempo = 120;
        CHECK(mergeParts(score, {0, 1}, -1).guitar.notes.size() == 3);
    }
    CHECK(chordSymbol("G major 7") == "Gmaj7");
    CHECK(chordSymbol("Bbminor-seventh/F") == "Bbm7/F");
    CHECK(chordSymbol("D:dominant") == "D7");
    CHECK(chordSymbol("F#major") == "F#");
    CHECK(chordSymbol("C half-diminished") == "Cm7b5");
    CHECK(chordSymbol("GM7") == "Gmaj7");
    CHECK(chordSymbol("Gm7") == "Gm7");
    CHECK(chordSymbol("A minor passage") == "A minor passage");
    {
        Score score;
        score.chords.insert(0, "Gmajor-seventh");
        CHECK(Score::parse(score.json()).chords.value(0) == "Gmaj7");
    }
    {
        Document tab;
        auto &notes = tab.track().notes;
        notes = {Note{1, 240, 240, 69, 1}, Note{2, 0, 720, 65, 2}, Note{3, 480, 240, 69, 0}};
        notes[1].locked = true;
        notes[1].tie = true;
        tab.score.rebuild();
        tab.select(1);
        const Score original = tab.score;
        tab.moveString(1);
        CHECK(tab.string == 2 && tab.pitch == 69 && tab.track().fret(69, 2) == 14);
        CHECK(tab.track().notes.size() == 4 && tab.track().find(1)->locked);
        CHECK(tab.track().find(2)->length == 240 && !tab.track().find(2)->tie);
        CHECK(tab.track().find(4)->tick == 480 && tab.track().find(4)->length == 240 && tab.track().find(4)->tie);
        CHECK(*tab.track().find(3) == original.tracks.first().notes.last());
        const Score split = tab.score;
        tab.undo();
        CHECK(tab.score == original && tab.string == 1);
        tab.undo(true);
        CHECK(tab.score == split);
        tab.undo();
        tab.locate(0, 2, true);
        tab.moveString(-1);
        CHECK(tab.string == 1 && tab.track().notes.size() == 2 && !tab.track().find(1));
        tab.undo();
        CHECK(tab.score == original);
    }
    Score written;
    auto &parts = written.tracks[0].notes;
    parts = {Note{1, 1440, 240, 64, 0}, Note{2, 1680, 240, 64, 0}, Note{3, 1920, 480, 64, 0},
             Note{4, 2400, 240, 64, 0}, Note{5, 1680, 480, 64, 1}};
    parts[0].tie = parts[1].tie = true;
    parts[0].offset = 5;
    parts[2].gate = -10;
    written.rebuild();
    auto loaded = Score::parse(written.json());
    auto &sustainedTrack = loaded.tracks[0];
    CHECK(sustainedTrack.notes.size() == 3);
    CHECK(sustainedTrack.find(1)->length == 960 && sustainedTrack.find(1)->duration() == 945 && !sustainedTrack.find(1)->tie);
    CHECK(sustainedTrack.find(4)->tick == 2400 && sustainedTrack.find(5)->string == 1);
    CHECK(Score::parse(loaded.json()) == loaded);
    Track performance;
    performance.notes = {Note{1, 317, 157}, Note{2, 803, 160}};
    quantise(performance);
    CHECK(performance.notes.first().tick == 240);
    CHECK(performance.notes.first().start() == 317 && performance.notes.first().duration() == 157);
    performance.notes.last().edited = true;
    quantise(performance, 160);
    CHECK(performance.notes.first().tick == 320 && performance.notes.last().tick == 720);
    Score savedPerformance;
    savedPerformance.tracks = {performance};
    savedPerformance.rebuild();
    CHECK(Score::parse(savedPerformance.json()) == savedPerformance);
    Score seven;
    auto &guitar = seven.tracks.first();
    guitar.tuning = {62, 57, 53, 48, 43, 38, 31};
    guitar.tuningLabel = "Hybrid";
    guitar.notes.append(Note{1, 0, quarter, 31});
    guitar.optimise();
    CHECK(guitar.notes.first().string == 6);
    auto originalGuitar = guitar;
    guitar.partialMask = 1 << 6;
    guitar.partialCapo = 5;
    guitar.capo = 2;
    CHECK(guitar.openPitch(0) == 64 && guitar.openPitch(6) == 36);
    CHECK(guitar.retune(originalGuitar, true).isEmpty());
    CHECK(guitar.notes.first().pitch == 36 && guitar.notes.first().string == 6);
    seven.rebuild();
    CHECK(Score::parse(seven.json()) == seven);
    auto shortened = guitar;
    shortened.tuning.removeLast();
    shortened.partialMask = 0;
    CHECK(!shortened.retune(guitar, true).isEmpty());
    CHECK(shortened.retune(guitar, false).isEmpty());
    CHECK(shortened.notes.first().pitch == 36 && shortened.notes.first().string == -1);
    Document d;
    d.replace(Score::study());
    ScoreEdit edit;
    d.select(1);
    edit.capture(d);
    try
    {
        edit.prepare(R"({"edits":[{"op":"delete","id":2}]})");
        return 1;
    }
    catch (const std::exception &)
    {
    }
    edit.capture(d);
    edit.prepare(R"({"edits":[{"op":"update","id":1,"pitch":66}]})");
    CHECK(edit.apply(d));
    CHECK(d.track().find(1)->pitch == 66);
    d.undo();
    edit.capture(d);
    edit.prepare(R"({"edits":[{"op":"delete","id":1}]})");
    d.change([&] { ++d.score.bpm; });
    CHECK(!edit.apply(d));
    d.replace(Score{});
    edit.capture(d);
    edit.prepare(R"({"edits":[{"op":"add","tick":0,"pitch":64,"length":480}]})");
    CHECK(edit.apply(d) && d.track().notes.first().string >= 0);
    d.replace(Score{});
    d.locate(0, 1, true);
    d.enter(5, 1);
    d.editNotes([](Note &n) {
        n.length = quarter * 2;
        n.offset = 19;
        n.gate = -7;
        n.tie = true;
    });
    d.locate(quarter, 64, false);
    d.voice = 2;
    d.enter(0, -1);
    CHECK(d.track().notes.size() == 2);
    CHECK(d.track().notes.first().string == 1 && d.track().notes.last().string != 1);
    d.change([&] {
        d.score.appendBar();
        d.score.bars.last() = Bar{3, 8, 120, 0, false, true};
    });
    CHECK(d.score.end() == 2640);
    CHECK(timeline(d.score).size() == 4);
    {
        auto legacy = Score::parse(R"({"mt":1,"bpm":120,"bars":[[4,4,0,0,false,false]],"tracks":[{"notes":[]}]})");
        CHECK(legacy.tracks.first().tuning == standard);
        Score repeat;
        repeat.bars = {{4, 4, 90, 0, true, false}, {4, 4, 125, 1, false, true},
                       {4, 4, 0, 2}, {4, 4, 0, 2}};
        repeat.rebuild();
        auto route = timeline(repeat);
        CHECK(route.size() == 5 && route[2].first == 0 && route[3].bpm == 90);
        CHECK(route[4].first == 12 * quarter);
        for (int count : tupletCounts)
        {
            int tick = 0;
            for (int i = 0; i < count; ++i)
                tick += tupletLength(tick, 240, count);
            CHECK(tick == 240 * (count == 3 ? 2 : count <= 7 ? 4 : 8));
        }
        Document group;
        group.tuplet = 7;
        group.length = 240;
        group.enter(3, 0);
        CHECK(group.track().notes.first().length == 137);
        CHECK(Score::parse(group.score.json()) == group.score);
    }
    QTemporaryDir temp;
    CHECK(d.save(temp.filePath("test.mt")));
    QFile file(d.path);
    CHECK(file.open(QFile::ReadOnly));
    CHECK(Score::parse(file.readAll()) == d.score);
    d.erase();
    CHECK(d.dirty());
    d.undo();
    CHECK(!d.dirty() && d.track().notes.size() == 2);
    d.undo(true);
    CHECK(d.track().notes.size() == 1);
    CHECK(d.track().notes.first().duration() == 953);
    try
    {
        Score::parse("{}");
        return 1;
    }
    catch (const std::exception &)
    {
    }
}
