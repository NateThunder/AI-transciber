#include "Document.h"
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
int main()
{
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
