#include "gui/MainWindow.h"
#include "gui/Views.h"
#include "gui/MuseEngraving.h"
#include <QTest>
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
    QTemporaryDir dir;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, dir.path());
    QSettings(QSettings::defaultFormat(), QSettings::UserScope, "MT", "Editor").setValue("measures", 4);
    auto checkMuseScore = qEnvironmentVariableIsSet("MT_TEST_MUSESCORE");
    QSettings(QSettings::defaultFormat(), QSettings::UserScope, "MT", "Editor").setValue("museScore", checkMuseScore);
    MainWindow window;
    window.show();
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
    auto staff = window.findChild<QWidget *>("staff");
    auto roll = window.findChild<QWidget *>("roll");
    CHECK(doc && staff && roll && roll->isVisible());
    if (argc == 1)
    {
        CHECK(doc->track().notes.isEmpty() && doc->score.bars.size() == 1);
        if (qEnvironmentVariableIsSet("MT_EDITOR_PREVIEW"))
            CHECK(window.grab().save(qEnvironmentVariable("MT_EDITOR_PREVIEW") + ".blank.png"));
        doc->replace(Score::study());
    }
    if (checkMuseScore)
    {
        auto engine = staff->findChild<MuseEngraving *>();
        CHECK(engine);
        QSignalSpy failures(engine, &MuseEngraving::failed);
        CHECK(QTest::qWaitFor([&] { return engine->ready() || !failures.isEmpty(); }, 30000));
        CHECK(engine->ready());
        if (qEnvironmentVariableIsSet("MT_EDITOR_PREVIEW"))
            staff->grab().save(qEnvironmentVariable("MT_EDITOR_PREVIEW") + ".engraved.png");
        int x = qRound(engine->x(0, 0) * .67);
        QTest::mouseClick(staff, Qt::LeftButton, Qt::NoModifier, QPoint(x, 60));
        CHECK(doc->tick == 0 && doc->selection.size() == 1);
        CHECK(doc->track().find(*doc->selection.begin())->pitch == 64);
        QAction *pageAction = nullptr;
        for (auto a : window.findChildren<QAction *>())
            if (a->text() == "Page layout")
                pageAction = a;
        CHECK(pageAction);
        pageAction->trigger();
        CHECK(QTest::qWaitFor([&] { return engine->ready() || !failures.isEmpty(); }, 30000));
        CHECK(engine->ready() && engine->starts().size() == 1);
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
            CHECK(QTest::qWaitFor([&] { return engine->ready() || !failures.isEmpty(); }, 30000));
            CHECK(engine->ready());
            int zoomX = qRound(engine->x(0, 0) * 1.005);
            QTest::mouseClick(staff, Qt::LeftButton, Qt::NoModifier, QPoint(zoomX, 89));
            CHECK(doc->selection.size() == 1 && doc->pitch == 64);
            (*zoom)->setValue(normal);
            for (auto a : window.findChildren<QAction *>())
                if (a->text() == "MuseScore engraving")
                    a->trigger();
            CHECK(!engine->ready());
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
    transcribe->click();
    QTest::qWait(30);
    CHECK(window.findChild<QLineEdit *>("sheetSource")->isVisible() && studio->isVisible());
    if (qEnvironmentVariableIsSet("MT_EDITOR_PREVIEW"))
        window.grab().save(qEnvironmentVariable("MT_EDITOR_PREVIEW") + ".transcription.png");
    transcribe->click();
    QTest::qWait(30);
    CHECK(!navigation->isVisible());
    auto prompt = window.findChild<QPlainTextEdit *>("chatPrompt");
    CHECK(prompt && prompt->isVisible());
    prompt->setFocus();
    QTest::keyClicks(prompt, "r f l q");
    CHECK(prompt->toPlainText() == "r f l q" && !doc->dirty());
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
            if (button->text() == "Send")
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
            if (button->text() != "Send")
                continue;
            CHECK(button->isEnabled());
            button->click();
            CHECK(QTest::qWaitFor([&] { return button->isEnabled(); }, 90000));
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
    if (qEnvironmentVariableIsSet("MT_SHEET_SOURCE"))
    {
        transcribe->click();
        auto source = window.findChild<QLineEdit *>("sheetSource");
        auto output = window.findChild<QLineEdit *>("sheetDestination");
        auto start = window.findChild<QPushButton *>("createScore");
        auto results = window.findChild<QComboBox *>("sheetResults");
        CHECK(source && output && start && results);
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
        for (auto button : navigation->findChildren<QPushButton *>())
            if (button->text() == "Open in MT")
                button->click();
        CHECK(doc->dirty() && !doc->track().notes.isEmpty());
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
    CHECK(staff->height() == 2 * oneRow);
    QTest::mouseClick(staff, Qt::LeftButton, Qt::NoModifier, QPoint(106, oneRow + 135));
    CHECK(doc->tick == 16 * quarter && doc->tab && doc->string == 0);
    CHECK(trigger("Page layout") && staff->height() == oneRow);
    CHECK(trigger("Page layout") && staff->height() == 2 * oneRow);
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
            QTimer::singleShot(0, &window, [] {
                auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog)
                    return;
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
}
