#include "gui/MainWindow.h"
#include "gui/Studio.h"
#include "gui/FretEngine.h"
#include "gui/Arrangement.h"
#include "gui/AgentPanel.h"
#include "gui/Views.h"
#include "gui/MuseEngraving.h"
#include <QTest>
#include <QtTest/qtestwheel.h>
#include <QSignalSpy>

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
    QApplication app(argc, argv);
    {
        Document doc;
        doc.replace(Score::study());
        const auto before = doc.score;
        auto note = doc.track().notes.first();
        QJsonObject edit{{"remove", QJsonArray{note.id}},
                         {"add", QJsonArray{QJsonObject{{"tick", note.tick}, {"length", note.length},
                              {"pitch", note.pitch}, {"voice", note.voice}, {"velocity", note.velocity}}}}};
        CHECK(applyAgentEdit(doc, edit).startsWith("Applied"));
        CHECK(doc.canUndo());
        CHECK(doc.track().notes.size() == before.tracks.first().notes.size());
        doc.undo();
        CHECK(doc.score == before);
        QJsonObject invalid{{"remove", QJsonArray{}}, {"add", QJsonArray{QJsonObject{{"tick", -1}}}}};
        CHECK(!applyAgentEdit(doc, invalid).startsWith("Applied"));
        CHECK(doc.score == before);
    }
    {
        auto score = Score::study();
        auto source = score.tracks.first();
        auto guitar = renderSource(source, {8, 9});
        CHECK(guitar.notes.size() == 2 && guitar.notes.first() == *source.find(8));
        CHECK(renderSource(source, {}) == source);
        guitar.arrangement = true;
        for (auto &note : guitar.notes)
            note.id = score.nextId++;
        auto request = renderRequest(score, guitar, "Fingerstyle", 65);
        CHECK(request["duration"].toDouble() == 1 && request["abc"].toString().contains("\"Em\""));
        CHECK(arrangementTimeline(score, guitar, 3 * quarter).last().until == 500);
        guitar.renderPath = "sample.wav";
        score.tracks.append(guitar);
        CHECK(score.tracks.first() == source && score.validate().isEmpty());
        CHECK(Score::parse(score.json()).tracks.last() == guitar);
    }
    QTemporaryDir dir;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    QSettings(QSettings::defaultFormat(), QSettings::UserScope, "MT", "Editor").setValue("measures", 4);
    if (qEnvironmentVariableIsSet("MT_SHEET_TEST_ROOT"))
        QSettings(QSettings::defaultFormat(), QSettings::UserScope, "MT", "Editor")
            .setValue("sheetRoot", qEnvironmentVariable("MT_SHEET_TEST_ROOT"));
    auto checkMuseScore = qEnvironmentVariableIsSet("MT_TEST_MUSESCORE");
    // A saved preference from earlier releases must not disable MuseScore.
    QSettings(QSettings::defaultFormat(), QSettings::UserScope, "MT", "Editor").setValue("museScore", false);
    if (checkMuseScore)
    {
        // Overlapping imported guitar notes must produce valid engraving chords.
        Score overlap;
        overlap.tracks[0].notes = {Note{1, 0, 480, 64, 0}, Note{2, 240, 480, 59, 1},
                                   Note{3, 480, 120, 55, 2}, Note{4, 480, 240, 50, 3}};
        overlap.nextId = 5;
        overlap.rebuild();
        StaffRhythm overlapRhythm;
        overlapRhythm.rebuild(overlap, overlap.tracks[0]);
        MuseEngraving overlapEngine(nullptr);
        QSignalSpy overlapFailures(&overlapEngine, &MuseEngraving::failed);
        overlapEngine.request(overlap, 0, overlapRhythm, 950, 4);
        CHECK(QTest::qWaitFor([&] { return overlapEngine.current() || !overlapFailures.isEmpty(); }, 30000));
        CHECK(overlapEngine.current());
        CHECK(overlapEngine.x(0, 0) < overlapEngine.x(240, 0));
        CHECK(overlapEngine.x(240, 0) < overlapEngine.x(480, 0));

        // A low guitar E must survive the SVG crop without appearing above the next staff.
        Score low;
        low.bars = {Bar{4, 4}, Bar{4, 4}};
        low.tracks[0].guitar = true;
        low.tracks[0].notes = {Note{1, 480, 480, 28, 5}, Note{2, 1920, 480, 64, 0}};
        low.rebuild();
        StaffRhythm lowRhythm;
        lowRhythm.rebuild(low, low.tracks[0]);
        MuseEngraving rows(nullptr);
        rows.request(low, 0, lowRhythm, 950, 1);
        CHECK(QTest::qWaitFor([&] { return rows.current(); }, 30000));
        CHECK(rows.starts().size() == 2);
        auto hasInk = [&](int row, QRect region) {
            QImage image(1100, 260, QImage::Format_RGB32);
            image.fill(Qt::white);
            QPainter painter(&image);
            rows.draw(painter, row, 83, 239);
            painter.end();
            for (int y = region.top(); y <= region.bottom(); ++y)
                for (int x = region.left(); x <= region.right(); ++x)
                    if (qGray(image.pixel(x, y)) < 128)
                        return true;
            return false;
        };
        CHECK(hasInk(0, QRect(rows.x(480, 0) - 12, 210, 24, 11)));
        CHECK(!hasInk(1, QRect(150, 6, 780, 42)));
    }
    {
        Display display;
        display.zoom = 200;
        display.measures = 1;
        Document doc;
        Score score;
        score.bars = {Bar{4, 4}, Bar{6, 8}};
        score.rebuild();
        doc.replace(score);
        Canvas staff(doc, display, View::Staff);
        const auto empty = staff.grab().toImage();
        const int rowHeight = staff.height() / 2;
        const double scale = display.staffSize / 100. * display.zoom / 100.;
        const QRect signature(qRound(114 * scale), qRound(80 * scale), qRound(36 * scale), qRound(55 * scale));
        score.tracks[0].notes = {Note{1, 0, 240, 66, 0}, Note{2, 0, 240, 61, 1},
                                 Note{3, 1920, 240, 66, 0}, Note{4, 1920, 240, 61, 1}};
        score.rebuild();
        doc.replace(score);
        const auto filled = staff.grab().toImage();
        CHECK(empty.copy(signature) == filled.copy(signature));
        CHECK(empty.copy(signature.translated(0, rowHeight)) == filled.copy(signature.translated(0, rowHeight)));
    }
    {
        Display display;
        CHECK(!display.tabTies && !display.tabLocks);
        Document pair;
        Score score;
        score.tracks[0].notes = {Note{1, 0, 480, 64, 0}, Note{2, 0, 480, 64, 1},
                                 Note{3, 480, 480, 64, 0}};
        score.nextId = 4;
        score.rebuild();
        pair.replace(score);
        Canvas piano(pair, display, View::Roll);
        Canvas velocity(pair, display, View::Lane);
        QSignalSpy previews(&pair, &Document::preview);
        int y = Canvas::row(64);
        int x = display.x(120);
        CHECK(piano.grab().toImage().pixelColor(x, y + 12) == QColor("#70d995"));
        QTest::mouseClick(&piano, Qt::LeftButton, Qt::NoModifier, QPoint(x, y + 4));
        CHECK(pair.selection.contains(1));
        QTest::mouseClick(&piano, Qt::LeftButton, Qt::NoModifier, QPoint(x, y + 12));
        CHECK(pair.selection.contains(2) && !pair.selection.contains(1));
        QTest::mouseClick(&velocity, Qt::LeftButton, Qt::NoModifier, QPoint(display.x(0), 44));
        CHECK(pair.track().find(1)->velocity == 96 && pair.track().find(2)->velocity == 63);
        previews.clear();
        for (int i = 0; i < 2; ++i)
            QTest::mouseClick(&piano, Qt::LeftButton, Qt::NoModifier, QPoint(x, y + 12));
        CHECK(previews.size() == 2);
        CHECK(previews.last().at(0).toInt() == 64 && previews.last().at(1).toInt() == 63);
        previews.clear();
        QTest::keyClick(&piano, Qt::Key_Up);
        CHECK(previews.size() == 1 && previews.last().at(0).toInt() == 65);
        QTest::keyClick(&piano, Qt::Key_Right);
        CHECK(previews.size() == 2 && previews.last().at(0).toInt() == 65);
        QPoint moved(display.x(240), Canvas::row(65) + 8);
        QTest::mousePress(&piano, Qt::LeftButton, Qt::NoModifier, moved);
        previews.clear();
        QTest::mouseMove(&piano, moved - QPoint(0, 18));
        CHECK(previews.size() == 1 && previews.last().at(0).toInt() == 66);
        QTest::mouseRelease(&piano, Qt::LeftButton, Qt::NoModifier, moved - QPoint(0, 18));
        StaffRhythm rhythm;
        score.tracks[0].find(2)->tie = true;
        rhythm.rebuild(score, score.tracks[0]);
        for (const auto &note : rhythm.notes)
            CHECK(!note.tie);
    }
    {
        Display display;
        Document rollDoc;
        Score score;
        score.tracks[0].notes = {Note{1, 0, 960, 64, 0}, Note{2, 0, 960, 64, 1}};
        score.nextId = 3;
        score.rebuild();
        rollDoc.replace(score);
        rollDoc.length = 240;
        Canvas piano(rollDoc, display, View::Roll);
        int y = Canvas::row(64) + 4;
        QTest::mouseDClick(&piano, Qt::LeftButton, Qt::NoModifier, QPoint(display.x(240), y));
        CHECK(rollDoc.track().notes.size() == 4 && rollDoc.track().find(1)->length == 240);
        CHECK(rollDoc.track().find(2)->length == 960 && rollDoc.track().find(3)->tick == 240);
        CHECK(rollDoc.track().find(4)->tick == 480 && rollDoc.track().find(4)->length == 480);
        QPoint edge(display.x(480) - 2, y);
        QTest::mousePress(&piano, Qt::LeftButton, Qt::NoModifier, edge);
        const QPoint covered(display.x(600), y);
        auto pixel = [&] { return piano.grab().toImage().pixelColor(covered); };
        const QColor original = pixel();
        QTest::mouseMove(&piano, edge + QPoint(100, 0));
        CHECK(pixel() == QColor("#57adff"));
        CHECK(rollDoc.track().find(4)->tick == 480);
        QTest::mouseMove(&piano, edge);
        CHECK(pixel() == original);
        QTest::mouseMove(&piano, edge + QPoint(50, 0));
        CHECK(pixel() == QColor("#57adff"));
        QTest::mouseRelease(&piano, Qt::LeftButton, Qt::NoModifier, edge + QPoint(50, 0));
        CHECK(rollDoc.track().find(3)->length == 480 && rollDoc.track().find(4)->tick == 720);
        QTest::keyClick(&piano, Qt::Key_Right);
        CHECK(rollDoc.track().find(3)->tick == 360 && rollDoc.track().find(4)->tick == 840);
        QTest::keyClick(&piano, Qt::Key_Right);
        CHECK(!rollDoc.track().find(4) && rollDoc.track().find(2)->length == 960);
        for (int i = 0; i < 4; ++i)
            rollDoc.undo();
        CHECK(rollDoc.score == score);
    }
    if (FretEngine engine; engine.available())
    {
        Track example;
        example.notes = {{1, 0, 120, 68, 0}, {2, 0, 120, 64, 1}, {3, 0, 120, 57, 2},
                         {4, 120, 120, 68, 3}, {5, 240, 120, 63, 4}};
        for (int mode : {0, 1})
        {
            Track t = example;
            auto backend = engine.arrange(t, 5, mode, nullptr);
            qInfo() << backend;
            CHECK(backend.startsWith("Open Fret"));
            CHECK(mode == 0 || backend.endsWith("CPU"));
            CHECK(t.notes.size() == 5 && t.notes[3].string == 0 && t.notes[4].string == 1);
            for (int i = 0; i < 5; ++i)
                CHECK(t.notes[i].pitch == example.notes[i].pitch && t.notes[i].tick == example.notes[i].tick);
        }
        example.tuning[0] = 99;
        CHECK(engine.arrange(example, 5, 1, nullptr).startsWith("Built-in TAB"));
    }
    MainWindow window;
    auto editSpan = window.findChild<QSpinBox *>("editMaxFretSpan");
    auto spanStudio = window.findChild<Studio *>();
    CHECK(editSpan && spanStudio);
    int originalSpan = spanStudio->spanControl()->value();
    editSpan->setValue(originalSpan == 6 ? 5 : 6);
    CHECK(spanStudio->spanControl()->value() == editSpan->value());
    spanStudio->spanControl()->setValue(originalSpan);
    CHECK(editSpan->value() == originalSpan);
    window.show();
    auto tempoBox = window.findChild<QSpinBox *>("transportTempo");
    CHECK(tempoBox && tempoBox->suffix() == " bpm");
    if (qEnvironmentVariableIsSet("MT_TEMPO_PREVIEW"))
        CHECK(tempoBox->grab().save(qEnvironmentVariable("MT_TEMPO_PREVIEW")));
    if (qEnvironmentVariableIsSet("MT_AGENT_PREVIEW"))
    {
        auto panel = window.findChild<QDockWidget *>("chatgptAgent");
        CHECK(panel);
        panel->show();
        auto actions = panel->findChild<QStackedWidget *>("agentActions");
        auto thinking = panel->findChild<QLabel *>("agentThinking");
        CHECK(actions && thinking && thinking->isHidden());
        actions->setCurrentIndex(1);
        CHECK(QTest::qWaitFor([&] { return thinking->isVisible() && thinking->text() == "Thinking..."; }, 2000));
        CHECK(panel->grab().save(qEnvironmentVariable("MT_AGENT_PREVIEW")));
        actions->setCurrentIndex(0);
        CHECK(thinking->isHidden() && actions->currentWidget()->isEnabled());
        return 0;
    }
    if (argc > 1)
        QTimer::singleShot(160, &window, [] {
            if (auto message = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            {
                qCritical() << message->windowTitle() << message->text();
                message->reject();
            }
        });
    QTest::qWait(180);
    auto doc = window.findChild<Document *>();
    if (qEnvironmentVariableIsSet("MT_TEST_YUE2"))
    {
        doc->replace(Score::study());
        doc->selection = {1, 7, 8, 9};
        QAction *arrange = nullptr;
        for (auto action : window.findChildren<QAction *>())
            if (action->text() == "AI Arrangement..." && !action->isCheckable())
                arrange = action;
        CHECK(arrange);
        QTimer::singleShot(0, [] {
            if (auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
                dialog->accept();
        });
        QSignalSpy warnings(doc, &Document::warning);
        auto existing = qEnvironmentVariable("MT_TEST_RENDER");
        if (existing.isEmpty())
        {
            arrange->trigger();
            CHECK(doc->part == 0 && doc->score.tracks.size() == 1 && !arrange->isEnabled());
            CHECK(QTest::qWaitFor([&] { return arrange->isEnabled(); }, 300000));
        }
        else
        {
            doc->change([&] {
                auto track = renderSource(doc->track(), doc->selection);
                track.arrangement = true;
                for (auto &note : track.notes)
                    note.id = doc->score.nextId++;
                track.renderPath = existing;
                doc->score.tracks.append(track);
                doc->part = 1;
                doc->selection.clear();
            });
        }
        qInfo() << doc->track().renderPath;
        CHECK(QFileInfo(doc->track().renderPath).size() > 44);
        QPushButton *sound = nullptr;
        for (auto box : window.findChildren<QPushButton *>())
            if (box->accessibleName() == "Arrangement playback")
                sound = box;
        CHECK(sound && sound->isEnabled());
        QAction *play = nullptr;
        for (auto action : window.findChildren<QAction *>())
            if (action->text() == "Play")
                play = action;
        CHECK(play);
        CHECK(doc->save(dir.filePath("arrangement.mt")));
        CHECK(Score::parse(doc->score.json()).tracks.last().renderPath == doc->track().renderPath);
        if (!existing.isEmpty())
            sound->click();
        CHECK(sound->text() == "Sound: AI Audio");
        play->trigger();
        QTest::qWait(450);
        qInfo() << warnings;
        CHECK(play->text() == "Pause");
        sound->click();
        CHECK(sound->text() == "Sound: MIDI");
        QTest::qWait(150);
        CHECK(play->text() == "Pause");
        sound->click();
        CHECK(QTest::qWaitFor([&] { return play->text() == "Play"; }, 5000));
        doc->undo();
        CHECK(doc->score.tracks.size() == 1);
        return 0;
    }
    auto staff = window.findChild<QWidget *>("staff");
    auto roll = window.findChild<QWidget *>("roll");
    CHECK(doc && staff && roll && roll->isVisible());
    if (argc == 1)
    {
        CHECK(doc->track().notes.isEmpty() && doc->score.bars.size() == 1);
        roll->setFocus();
        QTest::keyClick(roll, Qt::Key_B);
        CHECK(roll->cursor().shape() == Qt::BitmapCursor);
        const QPoint firstCell(110, Canvas::row(64) + 8);
        const QPoint thirdCell = firstCell + QPoint(50, 0);
        QTest::mousePress(roll, Qt::LeftButton, Qt::NoModifier, firstCell);
        QTest::mouseRelease(roll, Qt::LeftButton, Qt::NoModifier, thirdCell);
        CHECK(doc->track().notes.size() == 1 && doc->track().notes.first().length == 360);
        QTest::mousePress(roll, Qt::LeftButton, Qt::NoModifier, thirdCell);
        QTest::mouseRelease(roll, Qt::LeftButton, Qt::NoModifier, firstCell);
        CHECK(doc->track().notes.isEmpty());
        doc->undo();
        CHECK(doc->track().notes.size() == 1 && doc->track().notes.first().length == 360);
        doc->undo();
        CHECK(doc->track().notes.isEmpty());
        QTest::keyClick(roll, Qt::Key_B);
        CHECK(roll->cursor().shape() != Qt::BitmapCursor);
        if (qEnvironmentVariableIsSet("MT_EDITOR_PREVIEW"))
            CHECK(window.grab().save(qEnvironmentVariable("MT_EDITOR_PREVIEW") + ".blank.png"));
        doc->replace(Score::study());
    }
    if (checkMuseScore)
    {
        auto engine = staff->findChild<MuseEngraving *>();
        CHECK(engine);
        QSignalSpy failures(engine, &MuseEngraving::failed);
        CHECK(QTest::qWaitFor([&] { return engine->current() || !failures.isEmpty(); }, 30000));
        CHECK(engine->current());
        if (argc == 1)
        {
            doc->locate(0, 0, true);
            QTest::keyClick(staff, Qt::Key_3);
            CHECK(engine->ready() && !engine->current());
            doc->undo();
            CHECK(engine->ready());
            CHECK(QTest::qWaitFor([&] { return engine->current() || !failures.isEmpty(); }, 30000));
            CHECK(engine->current());
        }
        if (qEnvironmentVariableIsSet("MT_EDITOR_PREVIEW"))
            staff->grab().save(qEnvironmentVariable("MT_EDITOR_PREVIEW") + ".engraved.png");
        if (argc == 1) // The opening E4 is specific to the built-in study.
        {
            int x = qRound(engine->x(0, 0) * .67);
            QTest::mouseClick(staff, Qt::LeftButton, Qt::NoModifier, QPoint(x, qRound((89 + 26) * .67)));
            CHECK(doc->tick == 0 && doc->selection.size() == 1);
            CHECK(doc->track().find(*doc->selection.begin())->pitch == 64);
        }
        QAction *pageAction = nullptr;
        for (auto a : window.findChildren<QAction *>())
            if (a->text() == "Page layout")
                pageAction = a;
        CHECK(pageAction);
        pageAction->trigger();
        CHECK(QTest::qWaitFor([&] { return engine->current() || !failures.isEmpty(); }, 30000));
        CHECK(engine->current() && engine->starts().size() == 1);
        if (qEnvironmentVariableIsSet("MT_EDITOR_PREVIEW"))
            staff->grab(QRect(0, 0, qMin(2200, staff->width()), staff->height()))
                .save(qEnvironmentVariable("MT_EDITOR_PREVIEW") + ".linear.png");
        auto last = doc->track().notes.last();
        int lastX = qRound(engine->x(last.tick, 0) * .67);
        QTest::mouseClick(staff, Qt::LeftButton, Qt::NoModifier, QPoint(lastX, 25));
        CHECK(doc->tick == last.tick);
        pageAction->trigger();
        if (argc == 1)
        {
            auto sliders = window.findChildren<QSlider *>();
            auto zoom = std::find_if(sliders.begin(), sliders.end(), [](QSlider *slider) {
                return slider->minimum() == 45 && slider->maximum() == 320;
            });
            CHECK(zoom != sliders.end());
            int normal = (*zoom)->value();
            (*zoom)->setValue(150);
            doc->locate(0, 0, true);
            QTest::keyClick(staff, Qt::Key_3);
            CHECK(doc->track().notes.first().pitch == 67);
            QTest::qWait(700);
            doc->undo();
            CHECK(doc->track().notes.first().pitch == 64);
            CHECK(QTest::qWaitFor([&] { return engine->current() || !failures.isEmpty(); }, 30000));
            CHECK(engine->current());
            int zoomX = qRound(engine->x(0, 0) * 1.005);
            QTest::mouseClick(staff, Qt::LeftButton, Qt::NoModifier, QPoint(zoomX, qRound((89 + 26) * 1.005)));
            CHECK(doc->selection.size() == 1 && doc->pitch == 64);
            (*zoom)->setValue(normal);
            for (auto a : window.findChildren<QAction *>())
                CHECK(a->text() != "MuseScore engraving");
            CHECK(QTest::qWaitFor([&] { return engine->current() || !failures.isEmpty(); }, 30000));
            CHECK(engine->current());
        }
    }
    auto studio = window.findChild<QDockWidget *>("studio");
    auto transcribe = window.findChild<QToolButton *>("Transcription");
    auto explorer = window.findChild<QToolButton *>("Explorer");
    auto navigation = window.findChild<QDockWidget *>("navigation");
    CHECK(studio && studio->isVisible() && transcribe && explorer && navigation);
    CHECK(!navigation->isVisible());
    explorer->click();
    QTest::qWait(30);
    CHECK(navigation->isVisible() && explorer->isChecked());
    auto tools = window.findChild<QDockWidget *>("tools");
    auto editButton = window.findChild<QToolButton *>("Editing tools");
    CHECK(tools && editButton);
    tools->hide();
    CHECK(!editButton->isChecked());
    editButton->click();
    CHECK(tools->isVisible() && editButton->isChecked() && navigation->isVisible());
    CHECK(window.dockWidgetArea(tools) == Qt::LeftDockWidgetArea);
    editButton->click();
    CHECK(!tools->isVisible() && !editButton->isChecked());
    tools->toggleViewAction()->trigger();
    CHECK(tools->isVisible() && editButton->isChecked());
    transcribe->click();
    QTest::qWait(30);
    CHECK(window.findChild<QLineEdit *>("sheetSource")->isVisible() && studio->isVisible());
    {
        QScrollArea panel;
        auto tuning = new QComboBox;
        tuning->setEditable(true);
        tuning->addItems({"Standard", "Standard 7", "Standard 8"});
        tuning->setFixedSize(160, 300);
        panel.setWidget(tuning);
        panel.resize(200, 120);
        panel.show();
        tuning->setFocus();
        QTest::qWait(30);
        QTest::wheelEvent(panel.windowHandle(), tuning->mapTo(&panel, QPoint(10, 10)), {0, -120});
        CHECK(tuning->currentIndex() == 0);
        CHECK(panel.verticalScrollBar()->value() > 0);
    }
    window.activateWindow();
    CHECK(QTest::qWaitForWindowActive(&window));
    if (qEnvironmentVariableIsSet("MT_EDITOR_PREVIEW"))
        window.grab().save(qEnvironmentVariable("MT_EDITOR_PREVIEW") + ".transcription.png");
    transcribe->click();
    QTest::qWait(30);
    CHECK(!navigation->isVisible());
    auto prompt = window.findChild<QPlainTextEdit *>("chatPrompt");
    CHECK(prompt && prompt->isVisible());
    const auto scoreBeforePrompt = doc->score;
    const bool dirtyBeforePrompt = doc->dirty();
    prompt->setFocus();
    QTest::keyClicks(prompt, "r f l q");
    CHECK(prompt->toPlainText() == "r f l q" && doc->dirty() == dirtyBeforePrompt && doc->score == scoreBeforePrompt);
    prompt->clear();
    if (qEnvironmentVariableIsSet("MT_TEST_EDIT"))
    {
        auto mode = studio->findChild<QCheckBox *>("editScore");
        auto apply = studio->findChild<QPushButton *>("applyScore");
        CHECK(mode && apply);
        doc->select(doc->track().notes.last().id);
        auto original = doc->score;
        mode->setChecked(true);
        prompt->setPlainText("Set the selected note velocity to 73 and make it an eighth note.");
        for (auto button : studio->findChildren<QPushButton *>())
            if (button->objectName() == "send")
            {
                button->click();
                CHECK(QTest::qWaitFor([&] { return button->isEnabled(); }, 90000));
                for (auto field : studio->findChildren<QPlainTextEdit *>())
                    qInfo() << field->toPlainText().right(230);
                CHECK(apply->isVisible() && doc->score == original);
                if (qEnvironmentVariableIsSet("MT_EDITOR_PREVIEW"))
                    window.grab().save(qEnvironmentVariable("MT_EDITOR_PREVIEW"));
                apply->click();
                CHECK(doc->track().notes.last().velocity == 73 && doc->track().notes.last().length == 240);
                doc->undo();
                CHECK(doc->score == original);
                doc->undo(true);
                CHECK(doc->track().notes.last().velocity == 73);
                CHECK(doc->save(dir.filePath("ai.mt")));
                return 0;
            }
        return 1;
    }
    if (qEnvironmentVariableIsSet("MT_TEST_CHAT"))
    {
        prompt->setPlainText(
            "What is the fifth string of a standard six-string guitar tuned to? Reply with just the pitch.");
        for (auto button : studio->findChildren<QPushButton *>())
        {
            if (button->objectName() != "send")
                continue;
            CHECK(button->isEnabled());
            button->click();
            auto status = studio->findChild<QLabel *>("chatStatus");
            CHECK(status && status->text() == "Thinking.");
            if (qEnvironmentVariableIsSet("MT_EDITOR_PREVIEW"))
            {
                CHECK(QTest::qWaitFor([&] { return status->text() == "Thinking..."; }, 2000));
                CHECK(studio->grab().save(qEnvironmentVariable("MT_EDITOR_PREVIEW")));
            }
            CHECK(QTest::qWaitFor([&] { return button->isEnabled(); }, 90000));
            CHECK(status->text() == "Work locally");
            for (auto field : studio->findChildren<QPlainTextEdit *>())
            {
                if (!field->toPlainText().startsWith("You"))
                    continue;
                qInfo() << field->toPlainText().right(230);
                CHECK(field->toPlainText().contains("Codex\n"));
                return 0;
            }
        }
        return 1;
    }
    auto combined = window.findChild<QCheckBox *>("combinedGuitar");
    CHECK(combined && !combined->isChecked());
    auto recording = window.findChild<QComboBox *>("guitarRecording");
    auto more = window.findChild<QCheckBox *>("guitarMore");
    CHECK(recording && more && recording->isHidden() && more->isHidden());
    combined->setChecked(true);
    CHECK(!recording->isHidden() && recording->currentData() == "combined" && more->isHidden());
    for (const auto mode : {"guitar", "bass", "tab"})
    {
        const int index = recording->findData(mode);
        CHECK(index >= 0);
        recording->setCurrentIndex(index);
        CHECK(!more->isHidden() && more->isChecked() == (recording->currentData() == "tab"));
    }
    const int voiceIndex = recording->findData("voice");
    CHECK(voiceIndex >= 0);
    recording->setCurrentIndex(voiceIndex);
    CHECK(recording->currentText() == "Voice to guitar" && more->isHidden() && !more->isChecked());
    recording->setCurrentIndex(0);
    combined->setChecked(false);
    CHECK(recording->isHidden() && more->isHidden());
    if (qEnvironmentVariableIsSet("MT_SHEET_SOURCE"))
    {
        transcribe->click();
        auto source = window.findChild<QLineEdit *>("sheetSource");
        auto output = window.findChild<QLineEdit *>("sheetDestination");
        auto start = window.findChild<QPushButton *>("createScore");
        auto results = window.findChild<QComboBox *>("sheetResults");
        CHECK(source && output && start && results);
        if (qEnvironmentVariableIsSet("MT_SHEET_TEST_ROOT"))
        {
            for (auto box : navigation->findChildren<QCheckBox *>())
            {
                if (box->text() == "Lead sheet")
                    box->setChecked(false);

            }
        }
        const bool voice = qEnvironmentVariableIsSet("MT_SHEET_VOICE");
        const bool solo = voice || qEnvironmentVariableIsSet("MT_SHEET_COMBINED");
        if (voice)
            recording->setCurrentIndex(voiceIndex);
        combined->setChecked(solo || qEnvironmentVariableIsSet("MT_SHEET_TEST_ROOT"));
        if (!solo && combined->isChecked())
            recording->setCurrentIndex(recording->findData("tab"));
        if (solo)
            for (auto box : navigation->findChildren<QCheckBox *>())
                if (box->text() == "First 30 seconds")
                    box->setChecked(true);
        source->setText(qEnvironmentVariable("MT_SHEET_SOURCE"));
        output->setText(dir.path());
        start->click();
        CHECK(!start->isEnabled());
        transcribe->click();
        CHECK(QTest::qWaitFor([&] { return start->isEnabled(); }, 1200000));
        transcribe->click();
        qInfo() << window.findChild<QLabel *>("sheetStatus")->text() << results->count();
        if (!results->count())
            for (auto field : navigation->findChildren<QPlainTextEdit *>())
                qInfo() << field->toPlainText().right(800);
        CHECK(results->count() > 0 && QFileInfo::exists(results->currentData().toString()));
        CHECK(doc->dirty() && !doc->track().notes.isEmpty());
        if (solo)
        {
            CHECK(results->currentData().toString().endsWith("guitar-evidence.v1.json"));
            if (voice)
                CHECK(results->currentText() == "Voice to guitar" && doc->track().name == "Voice to guitar");
            if (qEnvironmentVariableIsSet("MT_SHEET_EXPECT_PILOT"))
            {
                CHECK(results->itemText(1) == "Calibrated solo guitar (pilot)");
                const auto pilot = results->itemData(1).toString();
                CHECK(pilot.endsWith("guitar-calibrated.v1.json") && QFileInfo::exists(pilot));
            }
            CHECK(doc->score.tracks.size() == 1 && !doc->score.sourceTab && doc->track().guitar);
            CHECK(doc->track().notes.first().sourceTick >= 0);
        }
        CHECK(doc->save(dir.filePath("transcribed.mt")));
        window.close();
        return 0;
    }
    if (qEnvironmentVariableIsSet("MT_EDITOR_PREVIEW"))
    {
        CHECK(window.grab().save(qEnvironmentVariable("MT_EDITOR_PREVIEW")));
        CHECK(staff->grab(QRect(0, 0, staff->width(), qMin(1500, staff->height())))
                  .save(qEnvironmentVariable("MT_EDITOR_PREVIEW") + ".staff.png"));
    }
    if (argc > 1)
    {
        bool native = QString::fromLocal8Bit(argv[1]).endsWith(".mt", Qt::CaseInsensitive);
        CHECK(doc->dirty() != native && !doc->track().notes.isEmpty());
        qInfo() << doc->score.title << doc->score.tracks.size() << doc->track().notes.size()
                << doc->score.bars.size();
        auto first = doc->track().notes.first();
        doc->select(first.id);
        doc->editNotes([](Note &n) { n.velocity = n.velocity == 80 ? 81 : 80; });
        CHECK(doc->track().find(first.id)->velocity != first.velocity);
        doc->undo();
        CHECK(*doc->track().find(first.id) == first);
        CHECK(doc->save(dir.filePath("v1.mt")));
        QFile saved(doc->path);
        CHECK(saved.open(QFile::ReadOnly));
        CHECK(Score::parse(saved.readAll()) == doc->score);
        window.close();
        return 0;
    }
    {
        Document tabDoc;
        Display tabDisplay;
        Canvas tabCanvas(tabDoc, tabDisplay, View::Staff);
        tabDoc.locate(0, 1, true);
        QTest::keyClick(&tabCanvas, Qt::Key_5);
        tabDoc.locate(quarter, 1, true);
        QTest::keyClick(&tabCanvas, Qt::Key_7);
        tabDoc.locate(quarter / 2, 1, true);
        QTest::keyClick(&tabCanvas, Qt::Key_1, Qt::KeypadModifier);
        QTest::qWait(700);
        QTest::keyClick(&tabCanvas, Qt::Key_2, Qt::KeypadModifier);
        CHECK(tabDoc.track().notes.size() == 3);
        CHECK(tabDoc.track().notes.first().length == quarter / 2);
        CHECK(tabDoc.track().notes[1].tick == quarter && tabDoc.track().notes[1].pitch == 66);
        CHECK(tabDoc.track().notes.last().length == quarter / 2 && tabDoc.pitch == 71);
        tabDoc.undo();
        CHECK(tabDoc.track().notes.size() == 2 && tabDoc.track().notes.first().length == quarter);
        tabDoc.locate(0, 1, true);
        QTest::keyClick(&tabCanvas, Qt::Key_2);
        QTest::keyClick(&tabCanvas, Qt::Key_4);
        CHECK(tabDoc.track().notes.size() == 2 && tabDoc.track().notes.first().pitch == 83);
        tabDoc.undo();
        CHECK(tabDoc.track().notes.first().pitch == 64);
        QTest::keyClick(&tabCanvas, Qt::Key_1);
        tabDoc.locate(quarter, 1, true);
        QTest::keyClick(&tabCanvas, Qt::Key_2);
        CHECK(tabDoc.pitch == 61);
    }
    auto trigger = [&](QString name) {
        for (auto a : window.findChildren<QAction *>())
            if (a->text() == name)
            {
                a->trigger();
                return true;
            }
        return false;
    };
    window.resize(1800, 900);
    QTest::qWait(50);
    int oneRow = staff->height();
    CHECK(trigger("Standard notation only") && !doc->tab && staff->height() < oneRow);
    QTest::keyClick(staff, Qt::Key_Tab);
    CHECK(!doc->tab);
    CHECK(trigger("Tablature only") && doc->tab && staff->height() < oneRow);
    QTest::keyClick(staff, Qt::Key_Tab);
    CHECK(doc->tab);
    CHECK(trigger("Page layout"));
    QTest::mouseClick(staff, Qt::LeftButton, Qt::NoModifier, QPoint(121, 70));
    CHECK(doc->selection.size() == 1 && doc->string == 0);
    QTest::keyClick(staff, Qt::Key_Right, Qt::ShiftModifier);
    CHECK(doc->tick == quarter && doc->selection.size() == 7);
    QTest::keyClick(staff, Qt::Key_Right, Qt::ShiftModifier);
    CHECK(doc->tick == 2 * quarter && doc->selection.size() == 8);
    QTest::keyClick(staff, Qt::Key_Left, Qt::ShiftModifier);
    CHECK(doc->tick == quarter && doc->selection.size() == 7);
    CHECK(trigger("Standard notation only") && !doc->tab);
    CHECK(trigger("Tablature only") && doc->tab);
    CHECK(trigger("Page layout") && trigger("Score + TAB") && staff->height() == oneRow);
    QTest::keyClick(staff, Qt::Key_Home);
    CHECK(doc->tick == 0 && doc->selection.size() == 1);
    CHECK(trigger("Highlight played beat") && trigger("Highlight played beat"));
    CHECK(writtenDuration(160).tuplet == 3 && writtenDuration(96).tuplet == 5 && writtenDuration(360).dotted);
    {
        Document sample;
        Display display;
        display.measures = 1;
        QStringList effects{"Bend", "Slide", "Vibrato", "Hammer-on", "Pull-off", "Harmonic", "Palm mute", "Ghost note"};
        sample.change([&] {
            for (int i = 0; i < effects.size(); ++i)
            {
                Note note{sample.score.nextId++, i * 240, i == 7 ? 480 : 240, 64 + i, 0};
                note.technique = effects[i];
                sample.track().notes.append(note);
            }
            sample.score.bars.first().begin = true;
            sample.score.bars.first().repeat = true;
        });
        StaffRhythm rhythm;
        rhythm.rebuild(sample.score, sample.track());
        CHECK(rhythm.notes.size() == 9 && rhythm.notes[7].tie && rhythm.notes[8].tick == 1920);
        CHECK(rhythm.notes[7].id == rhythm.notes[8].id && rhythm.rests.contains(2160));
        Canvas surface(sample, display, View::Staff);
        // At narrow widths a low note should expand just its own system.
        Display narrow = display;
        narrow.viewportWidth = 420;
        Canvas wrapped(sample, narrow, View::Staff);
        int normal = wrapped.height();
        auto &notes = sample.track().notes;
        notes.first().pitch = 28;
        wrapped.resizeContent();
        int extra = wrapped.height() - normal;
        CHECK(extra > 0);
        notes.last().pitch = 28; // tied into the next system
        wrapped.resizeContent();
        CHECK(wrapped.height() == normal + 2 * extra);
        notes.first().pitch = 64;
        notes.last().pitch = 71;
        int rowHeight = surface.height() / 2;
        QTest::mousePress(&surface, Qt::LeftButton, Qt::NoModifier, QPoint(121, 116));
        QTest::mouseRelease(&surface, Qt::LeftButton, Qt::NoModifier, QPoint(121, rowHeight + 116));
        CHECK(sample.selection.size() == 8);
        if (qEnvironmentVariableIsSet("MT_EDITOR_PREVIEW"))
            surface.grab().save(qEnvironmentVariable("MT_EDITOR_PREVIEW") + ".selection.png");
        sample.locate(0, 0, true);
        display.playhead = 245;
        display.midiPlayback = true;
        display.sounding.insert(2);
        auto playing = surface.grab().toImage();
        display.highlightBeat = false;
        CHECK(playing != surface.grab().toImage());
        display.sounding.clear();
        display.highlightBeat = true;
        CHECK(playing != surface.grab().toImage());
        if (qEnvironmentVariableIsSet("MT_EDITOR_PREVIEW"))
        {
            playing.save(qEnvironmentVariable("MT_EDITOR_PREVIEW") + ".playing.png");
            display.mode = StaffMode::Tablature;
            surface.resizeContent();
            surface.grab().save(qEnvironmentVariable("MT_EDITOR_PREVIEW") + ".tab.png");
            display.mode = StaffMode::Score;
            surface.resizeContent();
            surface.grab().save(qEnvironmentVariable("MT_EDITOR_PREVIEW") + ".score.png");
        }
    }

    doc->change([&] { doc->score.appendBar(); });
    const int twoRows = staff->height();
    CHECK(twoRows > oneRow && twoRows < 2 * oneRow);
    QTest::mouseClick(staff, Qt::LeftButton, Qt::NoModifier, QPoint(106, twoRows - qCeil((5 * 15 + 24) * .67)));
    CHECK(doc->tick == 16 * quarter && doc->tab && doc->string == 0);
    CHECK(trigger("Page layout") && staff->height() == oneRow);
    CHECK(trigger("Page layout") && staff->height() == twoRows);
    CHECK(trigger("Light theme"));
    if (qEnvironmentVariableIsSet("MT_EDITOR_PREVIEW"))
        window.grab().save(qEnvironmentVariable("MT_EDITOR_PREVIEW") + ".light.png");
    CHECK(trigger("Light theme"));
    doc->undo();
    doc->locate(0, 0, true);
    QTest::keyClick(staff, Qt::Key_1);
    QTest::keyClick(staff, Qt::Key_2);
    CHECK(doc->track().notes.first().pitch == 76);
    doc->undo();
    CHECK(doc->track().notes.first().pitch == 64);
    doc->locate(0, 0, true);
    staff->setFocus();
    const Score opening = doc->score;
    QTest::keyClick(staff, Qt::Key_Down, Qt::AltModifier);
    CHECK(doc->string == 1 && doc->pitch == 64);
    CHECK(doc->track().notes.size() == opening.tracks.first().notes.size() - 1);
    doc->undo();
    CHECK(doc->score == opening && doc->string == 0);
    doc->locate(quarter, 0, true);
    CHECK(doc->selection.size() == 1);
    int melodyId = *doc->selection.begin();
    // Route through the focused window, as Windows does after a track-tab click.
    auto tabBar = window.findChild<QTabBar *>();
    CHECK(tabBar);
    tabBar->setFocus();
    CHECK(!staff->hasFocus());
    QTest::keyClick(window.windowHandle(), Qt::Key_Down, Qt::AltModifier);
    CHECK(doc->string == 1 && doc->track().find(melodyId)->string == 1);
    CHECK(doc->pitch == 64 && doc->track().fret(doc->pitch, doc->string) == 5);
    QTest::keyClick(staff, Qt::Key_Up, Qt::AltModifier);
    CHECK(doc->string == 0 && doc->pitch == 64);
    QTest::keyClick(staff, Qt::Key_Up, Qt::AltModifier);
    CHECK(doc->string == 0 && doc->pitch == 64);
    QTest::keyClick(staff, Qt::Key_Up, Qt::AltModifier | Qt::ShiftModifier);
    CHECK(doc->pitch == 65);
    doc->undo();
    CHECK(doc->pitch == 64);
    QTest::keyClick(staff, Qt::Key_P);
    CHECK(doc->track().find(melodyId)->technique == "Palm mute");
    doc->undo();
    QTest::keyClick(staff, Qt::Key_L);
    CHECK(doc->track().find(melodyId)->tie);
    doc->undo();
    QTest::keyClick(staff, Qt::Key_2, Qt::ControlModifier);
    CHECK(doc->voice == 2 && doc->selection.isEmpty());
    QTest::keyClick(staff, Qt::Key_1, Qt::ControlModifier);
    CHECK(doc->voice == 1 && !doc->selection.isEmpty());
    QTest::keyClick(staff, Qt::Key_Insert);
    CHECK(doc->score.bars.size() == 5 && doc->track().find(melodyId)->tick == 5 * quarter);
    QTest::keyClick(staff, Qt::Key_Delete, Qt::ControlModifier);
    CHECK(doc->score.bars.size() == 4 && doc->track().find(melodyId)->tick == quarter);
    doc->undo();
    doc->undo();
    doc->locate(quarter, 0, true);
    QTest::keyClick(staff, Qt::Key_Insert, Qt::ControlModifier);
    CHECK(doc->track().find(melodyId)->tick == 2 * quarter);
    QTest::keyClick(staff, Qt::Key_Delete, Qt::ShiftModifier);
    CHECK(doc->track().find(melodyId)->tick == quarter);
    doc->undo();
    doc->undo();
    QTest::keyClick(staff, Qt::Key_Up, Qt::ControlModifier | Qt::AltModifier);
    CHECK(doc->pitch == 65);
    QTest::keyClick(staff, Qt::Key_Up, Qt::ControlModifier | Qt::AltModifier);
    CHECK(doc->pitch == 67);
    doc->undo();
    doc->undo();
    QPoint pos(806, Canvas::row(65) + 9);
    QTest::mouseDClick(roll, Qt::LeftButton, Qt::NoModifier, pos);
    CHECK(doc->selection.size() == 1);
    int id = *doc->selection.begin();
    CHECK(doc->track().find(id)->tick == 3360);
    QTest::mousePress(roll, Qt::LeftButton, Qt::NoModifier, pos + QPoint(24, 0));
    QTest::mouseRelease(roll, Qt::LeftButton, Qt::NoModifier, pos + QPoint(49, -18));
    auto n = doc->track().find(id);
    CHECK(n && n->pitch == 66 && n->tick == 3480 && n->string >= 0);
    CHECK(doc->track().fret(n->pitch, n->string) + doc->track().tuning[n->string] == 66);
    QTest::mousePress(roll, Qt::LeftButton, Qt::NoModifier, pos + QPoint(122, -18));
    QTest::mouseRelease(roll, Qt::LeftButton, Qt::NoModifier, pos + QPoint(147, -18));
    CHECK(doc->track().find(id)->length == 600);
    auto lane = window.findChild<QWidget *>("lane");
    CHECK(lane);
    QTest::mouseClick(lane, Qt::LeftButton, Qt::NoModifier, QPoint(831, 44));
    CHECK(doc->track().find(id)->velocity == 63);
    doc->undo();
    CHECK(doc->track().find(id)->velocity == 96);
    auto palette = window.findChild<QWidget *>("palette");
    CHECK(palette && palette->isVisible());
    for (auto button : palette->findChildren<QPushButton *>())
    {
        if (button->text() == "mf" || button->accessibleName() == "Slide" ||
            button->accessibleName() == "Eighth note")
            button->click();
    }
    CHECK(doc->track().find(id)->velocity == 80);
    CHECK(doc->track().find(id)->technique == "Slide");
    for (auto button : palette->findChildren<QPushButton *>())
        if (button->accessibleName() == "Slide")
        {
            CHECK(button->isChecked());
            button->click();
            CHECK(doc->track().find(id)->technique.isEmpty());
            doc->undo();
            CHECK(button->isChecked());
        }
    CHECK(doc->track().find(id)->length == quarter / 2);
    doc->change([&] { doc->score.tracks.append(Track{}); });
    auto tracks = window.findChild<QTabBar *>("tracks");
    CHECK(tracks && tracks->count() == 2);
    tracks->setCurrentIndex(1);
    CHECK(doc->part == 1);
    tracks->setCurrentIndex(0);
    CHECK(doc->part == 0);
    CHECK(tracks->tabsClosable());
    QTimer::singleShot(200, [] {
        if (auto dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            dialog->button(QMessageBox::No)->click();
    });
    emit tracks->tabCloseRequested(1);
    CHECK(tracks->count() == 2);
    QTimer::singleShot(200, [] {
        if (auto dialog = qobject_cast<QMessageBox *>(QApplication::activeModalWidget()))
            dialog->button(QMessageBox::Yes)->click();
    });
    emit tracks->tabCloseRequested(1);
    CHECK(tracks->count() == 1 && !tracks->tabsClosable() && doc->part == 0);
    doc->undo();
    CHECK(tracks->count() == 2 && tracks->tabsClosable());
    if (qEnvironmentVariableIsSet("MT_TEST_MIDI"))
    {
        QAction *play = nullptr;
        for (auto action : window.findChildren<QAction *>())
            if (action->text() == "Play")
                play = action;
        CHECK(play);
        play->trigger();
        QTest::qWait(120);
        CHECK(play->text() == "Pause");
        play->trigger();
        CHECK(play->text() == "Play");
    }
    auto beforeTuning = doc->score;
    for (auto action : window.findChildren<QAction *>())
        if (action->text() == "Instrument and tuning...")
        {
            bool soundChecked = false;
            QTimer::singleShot(0, &window, [&] {
                auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog)
                    return;
                auto sound = dialog->findChild<QComboBox *>("midiProgram");
                if (sound && sound->count() == 128 && sound->currentIndex() == doc->track().program
                    && sound->itemText(26) == "Jazz electric guitar (26)" && sound->itemText(127) == "Gunshot (127)")
                {
                    sound->setCurrentIndex(25);
                    soundChecked = true;
                    for (auto button : dialog->findChildren<QPushButton *>())
                        if (button->text() == "Keep fingering")
                        {
                            button->click();
                            return;
                        }
                }
                dialog->reject();
            });
            action->trigger();
            CHECK(soundChecked && doc->track().program == 25);
            doc->undo();
            CHECK(doc->score == beforeTuning);
            QTimer::singleShot(0, &window, [] {
                auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog)
                    return;
                if (qEnvironmentVariableIsSet("MT_TUNING_PREVIEW"))
                    dialog->grab().save(qEnvironmentVariable("MT_TUNING_PREVIEW"));
                for (auto box : dialog->findChildren<QComboBox *>())
                {
                    int index = box->findText("Hybrid D standard", Qt::MatchContains);
                    if (index < 0)
                        continue;
                    box->setCurrentIndex(index);
                    box->activated(index);
                    break;
                }
                for (auto button : dialog->findChildren<QPushButton *>())
                    if (button->text() == "Adjust fingering")
                    {
                        button->click();
                        return;
                    }
                dialog->reject();
            });
            action->trigger();
            break;
        }
    CHECK(doc->track().strings() == 7 && doc->track().openPitch(6) == 31);
    doc->locate(0, 6, true);
    CHECK(doc->string == 6);
    doc->undo();
    CHECK(doc->score == beforeTuning && doc->string < 6);
    CHECK(doc->save(dir.filePath("editor.mt")));
    for (QString name : {"Piano roll tab", "Detached piano roll", "Piano roll below score"})
    {
        for (auto a : window.findChildren<QAction *>())
            if (a->text() == name)
                a->trigger();
        QTest::qWait(20);
        CHECK(roll->isVisible());
    }
    auto section = window.findChild<QPushButton *>("section");
    CHECK(section && !section->isChecked());
    section->click();
    studio->hide();
    window.close();
    MainWindow restored;
    restored.show();
    QTest::qWait(60);
    CHECK(!restored.findChild<QDockWidget *>("studio")->isVisible());
    CHECK(restored.findChild<QPushButton *>("section")->isChecked());
    restored.close();
    QSettings recentSettings(QSettings::defaultFormat(), QSettings::UserScope, "MT", "Editor");
    const QString project = dir.filePath("editor.mt");
    const QString missing = dir.filePath("missing.mt");
    QStringList history{project, missing};
    for (int i = 0; i < 8; ++i)
        history.append(dir.filePath(QString("old%1.mt").arg(i)));
    recentSettings.setValue("recentProjects", history);
    recentSettings.sync();
    MainWindow recentWindow;
    recentWindow.show();
    QTest::qWait(60);
    QMenu *recentMenu = nullptr;
    for (auto menu : recentWindow.findChildren<QMenu *>())
        if (menu->title() == "Open Recent")
            recentMenu = menu;
    CHECK(recentMenu && recentMenu->actions().size() == 12);
    CHECK(recentMenu->actions()[0]->isEnabled() && !recentMenu->actions()[1]->isEnabled());
    auto recentDoc = recentWindow.findChild<Document *>();
    recentMenu->actions()[0]->trigger();
    CHECK(recentDoc->path == project);
    CHECK(recentMenu->actions().size() == 12);
    recentMenu->actions().last()->trigger();
    recentSettings.sync();
    CHECK(recentSettings.value("recentProjects").toStringList().isEmpty());
    CHECK(!recentMenu->actions().last()->isEnabled());
    if (argc == 1)
    {
        auto &window = recentWindow;
        auto doc = recentDoc;
        const auto prior = doc->score;
        Score parts;
        parts.tracks.resize(3);
        parts.nextId = 5;
        parts.tracks[0].guitar = parts.tracks[1].guitar = false;
        parts.tracks[0].notes = {{1, 0, 240, 64}};
        parts.tracks[1].notes = {{2, 5, 240, 64}, {3, 480, 240, 1}};
        parts.tracks[2].notes = {{4, 0, 240, 59}};
        parts.tracks[1].mute = true;
        doc->replace(parts);
        auto merge = window.findChild<QAction *>("mergeTracksAction");
        CHECK(merge);
        for (bool apply : {false, true})
        {
            bool valid = false;
            QTimer::singleShot(0, &window, [&] {
                auto dialog = window.findChild<QDialog *>("mergeTracks");
                if (!dialog)
                    return;
                auto preview = dialog->findChild<QPushButton *>("mergePreviewButton");
                auto create = dialog->findChild<QPushButton *>("mergeCreate");
                auto table = dialog->findChild<QTableWidget *>("mergePreview");
                auto list = dialog->findChild<QListWidget *>("mergeSources");
                if (preview && create && table && list && !create->isEnabled())
                {
                    preview->click();
                    valid = table->rowCount() == 3 && create->isEnabled() &&
                            table->item(2, 3)->text() == "Removed";
                    list->item(0)->setCheckState(Qt::Unchecked);
                    valid &= !create->isEnabled();
                    list->item(0)->setCheckState(Qt::Checked);
                    preview->click();
                }
                if (apply && valid && create->isEnabled())
                    create->click();
                else
                    dialog->reject();
            });
            merge->trigger();
            CHECK(valid);
            if (!apply)
                CHECK(doc->score == parts);
        }
        CHECK(doc->part == 3 && doc->track().notes.size() == 2 && doc->score.validate().isEmpty());
        CHECK(doc->score.tracks[0].mute && doc->score.tracks[2].mute && !doc->track().mute);
        CHECK(doc->score.tracks[0].notes == parts.tracks[0].notes);
        doc->undo();
        CHECK(doc->score == parts);
        doc->undo(true);
        CHECK(doc->score.tracks.size() == 4);
        doc->replace(prior);
    }
    {
        auto engine = window.findChild<QComboBox *>("fretEngine");
        CHECK(engine && engine->currentText() == "MIDI2Tab");
        const auto prior = doc->score;
        Score imported;
        imported.nextId = 3;
        imported.tracks[0].notes = {{1, 0, quarter, 64, 0}, {2, quarter, quarter, 69, 0}};
        imported.sourceTab = true;
        doc->replace(imported);
        CHECK(trigger("Regenerate TAB") && doc->score == imported);
        imported.sourceTab = false;
        doc->replace(imported);
        CHECK(trigger("Regenerate TAB") && doc->track().notes[0].string == 1);
        QSignalSpy warning(doc, &Document::warning);
        imported.sourceTab = true;
        doc->replace(imported);
        doc->selection = {1};
        CHECK(trigger("Alternative fingerings") && doc->score == imported && !doc->canUndo());
        CHECK(!warning.isEmpty() && warning.last().first().toString().contains("preserved"));
        imported.sourceTab = false;
        imported.tracks[0].notes[0].offset = 12;
        imported.tracks[0].notes[0].gate = -20;
        imported.tracks[0].notes[1].locked = true;
        doc->replace(imported);
        for (int mode : {0, 1, 2})
        {
            doc->selection = {1};
            bool inspected = false;
            int proposed = -1;
            QTimer::singleShot(0, &window, [&] {
                auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog)
                    return;
                auto combo = dialog->findChild<QComboBox *>("fingeringChoices");
                auto table = dialog->findChild<QTableWidget *>("fingeringChanges");
                if (combo && combo->count() > 1 && table && table->rowCount() == 1)
                {
                    QString first = table->item(0, 3)->text();
                    combo->setCurrentIndex(1);
                    auto cell = table->item(0, 3)->text();
                    proposed = cell.section(':', 0, 0).toInt() - 1;
                    inspected = first != cell && proposed > 0 && doc->score == imported;
                }
                if (mode == 1)
                    doc->selection = {2};
                if (mode)
                    dialog->accept();
                else
                    dialog->reject();
            });
            CHECK(trigger("Alternative fingerings") && inspected);
            if (mode != 2)
                CHECK(doc->score == imported && !doc->canUndo());
            else
            {
                auto expected = imported;
                expected.tracks[0].notes[0].string = proposed;
                CHECK(doc->score == expected && doc->canUndo());
                doc->undo();
                CHECK(doc->score == imported && !doc->canUndo());
                doc->undo(true);
                CHECK(doc->score == expected);
            }
        }
        imported.tracks[0].notes[0].pitch = 99;
        imported.tracks[0].notes[0].string = -1;
        doc->replace(imported);
        doc->selection = {1};
        warning.clear();
        CHECK(trigger("Alternative fingerings") && doc->score == imported && !doc->canUndo());
        CHECK(!warning.isEmpty() && warning.last().first().toString().contains("No playable"));
        doc->replace(prior);
    }
    recentWindow.close();
}
