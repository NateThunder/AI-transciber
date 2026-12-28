#include "../gui/Views.h"
#include <emscripten.h>

using namespace mt;

class Editor : public QWidget
{
  public:
    Document doc;
    QDialog *floating = nullptr;
    Display display;
    QSplitter split{Qt::Vertical};
    Canvas *staff, *roll, *lane, *neck;
    QScrollArea *rollArea, *laneArea, *neckArea;

    Editor()
    {
        doc.replace(Score::study());
        display.staffSize = 90;
        display.lane = -3;
        auto layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        layout->addWidget(&split);
        split.setChildrenCollapsible(false);
        split.setHandleWidth(7);
        auto addView = [this](Canvas *canvas) {
            auto area = new QScrollArea;
            area->setFrameShape(QFrame::NoFrame);
            area->setWidget(canvas);
            split.addWidget(area);
            return area;
        };
        staff = new Canvas(doc, display, View::Staff);
        roll = new Canvas(doc, display, View::Roll);
        addView(staff);
        rollArea = addView(roll);
        laneArea = addView(lane = new Canvas(doc, display, View::Lane));
        neckArea = addView(neck = new Canvas(doc, display, View::Neck));
        laneArea->setFixedHeight(86);
        laneArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        laneArea->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        connect(rollArea->horizontalScrollBar(), &QScrollBar::valueChanged,
                laneArea->horizontalScrollBar(), &QScrollBar::setValue);
        laneArea->hide();
        neckArea->hide();
        split.setSizes({340, 260, 86, 150});
        setStyleSheet("QScrollArea { background:#1f1f1f }"
                      "QSplitter::handle { background:#484848 }"
                      "QSplitter::handle:hover { background:#58adff }");
        connect(&split, &QSplitter::splitterMoved, this, [this] { refresh(); });
        connect(&doc, &Document::changed, this, [this] {
            EM_ASM({ window.scoreChanged(); });
            refresh();
        });
        connect(&doc, &Document::moved, this, [this] { refresh(); });
        connect(&doc, &Document::changed, this, &Editor::syncTools);
        connect(&doc, &Document::moved, this, &Editor::syncTools);
        connect(&doc, &Document::warning, this, [](QString message) {
            EM_ASM({ window.reportMessage(UTF8ToString($0)); }, message.toUtf8().constData());
        });
        connect(&doc, &Document::preview, this, [](int pitch, int velocity) {
            EM_ASM({ window.audition($0, $1); }, pitch, velocity);
        });
        for (auto key : {QKeySequence::Undo, QKeySequence::Redo})
            new QShortcut(QKeySequence(key), this, [this, key] { doc.undo(key == QKeySequence::Redo); });
    }

    void syncTools()
    {
        const Note *note = doc.selection.isEmpty() ? nullptr : doc.track().find(*doc.selection.begin());
        QStringList effects;
        if (note)
            for (const auto &n : std::as_const(doc.track().notes))
                if (doc.selection.contains(n.id))
                    for (const auto &name : n.effects())
                        if (!effects.contains(name)) effects.append(name);
        const auto technique = effects.join('|').toUtf8();
        EM_ASM({
            window.syncTools($0, $1, $2, $3, $4, UTF8ToString($5));
        }, doc.part, int(doc.track().mute), int(doc.selection.size()), note ? note->length : doc.length,
           note ? note->velocity : doc.velocity, technique.constData());
    }

    void refresh()
    {
        if (staff->isVisible())
            staff->focusNote();
        roll->focusNote();
    }

    void floatRoll(bool enabled)
    {
        if (enabled && !floating) {
            split.widget(0)->show();
            floating = new QDialog(this);
            floating->setWindowTitle("Piano roll");
            floating->setSizeGripEnabled(true);
            auto layout = new QVBoxLayout(floating);
            layout->setContentsMargins(0,0,0,0);
            layout->addWidget(rollArea);
            layout->addWidget(laneArea);
            laneArea->setVisible(display.lane >= -2);
            floating->resize(qMax(380,width()-90),qMax(240,height()/2));
            connect(floating,&QDialog::finished,this,[this]{ floatRoll(false); });
            floating->show();
            rollArea->show();
            roll->setFocus();
        } else if (!enabled && floating) {
            auto old = floating;
            floating = nullptr;
            old->hide();
            split.insertWidget(1,rollArea);
            split.insertWidget(2,laneArea);
            rollArea->show();
            laneArea->setVisible(display.lane >= -2);
            split.setSizes({340,260,86,150});
            old->deleteLater();
        }
        refresh();
    }

    void showRollOnly(bool full)
    {
        floatRoll(false);
        split.widget(0)->setVisible(!full);
        (full ? roll : staff)->setFocus();
        QTimer::singleShot(0, this, [this] {
            rollArea->verticalScrollBar()->setValue(Canvas::row(doc.pitch) - rollArea->viewport()->height() / 2);
            refresh();
        });
    }

    void resizeEvent(QResizeEvent *) override
    {
        display.viewportWidth = qMax(380, width() - 18);
        staff->resizeContent();
        refresh();
    }
};

static Editor *editor;

#include "Editing.h"

extern "C" {
EMSCRIPTEN_KEEPALIVE const char *editCommand()
{
    static QByteArray result;
    char *input = (char *)EM_ASM_PTR({ return stringToNewUTF8(window.editRequest); });
    const auto request = QJsonDocument::fromJson(QByteArray(input)).object();
    free(input);
    result = QJsonDocument(edit(*editor, request)).toJson(QJsonDocument::Compact);
    return result.constData();
}

EMSCRIPTEN_KEEPALIVE const char *project()
{
    static QByteArray bytes;
    bytes = editor->doc.score.json();
    return bytes.constData();
}

EMSCRIPTEN_KEEPALIVE int loadProject(int midi)
{
    try
    {
        auto &doc = editor->doc;
        if (midi < 0)
            doc.replace(Score::study());
        else
        {
            char *input = (char *)EM_ASM_PTR({ return stringToNewUTF8(window.pendingProject); });
            QByteArray bytes(input);
            free(input);
            auto score = Score::parse(bytes);
            if (midi)
                for (auto &track : score.tracks)
                    track.midi2tab(5);
            doc.replace(std::move(score));
        }
        return 1;
    }
    catch (const std::exception &)
    {
        return 0;
    }
}

EMSCRIPTEN_KEEPALIVE void command(int action, int value)
{
    auto &doc = editor->doc;
    switch (action)
    {
    case 0: editor->showRollOnly(value); break;
    case 1: doc.undo(value); break;
    case 2: doc.erase(); break;
    case 3:
        if (value < 0 || value >= doc.score.tracks.size()) return;
        doc.part = value;
        doc.selection.clear();
        doc.string = 0;
        doc.pitch = doc.track().notes.isEmpty() ? 64 : doc.track().notes.first().pitch;
        emit doc.moved();
        break;
    case 4:
        doc.length = value;
        doc.editNotes([&](Note &note) {
            note.length = doc.entryLength(note.tick);
            note.tuplet = doc.tuplet;
            note.gate = qMax(1 - note.length, note.gate);
        }, true);
        break;
    case 5:
        editor->display.playhead = value;
        editor->staff->update();
        editor->roll->update();
        if (value >= 0)
            editor->refresh();
        return;
    case 6: doc.change([&] { doc.score.appendBar(); }); break;
    case 7:
    {
        char *name = (char *)EM_ASM_PTR({ return stringToNewUTF8(window.selectedTechnique); });
        const QString effect = QString::fromUtf8(name);
        free(name);
        doc.editNotes([&](Note &note) {
            QString name = effect;
            if (value == 2) {
                const Note *next = nullptr;
                for (const auto &candidate : std::as_const(doc.track().notes))
                    if (candidate.string == note.string && candidate.voice == note.voice &&
                        candidate.tick > note.tick && (!next || candidate.tick < next->tick))
                        next = &candidate;
                if (next && next->pitch < note.pitch) name = "Pull-off";
            }
            note.setEffect(name.isEmpty() ? "Clear" : name, value == 2 ? !note.hasEffect(name) : value == 1);
        });
        break;
    }
    case 8:
        doc.velocity = qBound(1, value, 127);
        doc.editNotes([&](Note &note) { note.velocity = doc.velocity; });
        break;
    case 9: doc.change([&] { doc.track().mute = !doc.track().mute; }); break;
    case 10: editor->roll->setDrawMode(value); break;
    case 12:
        if (value < 0 || value >= doc.score.tracks.size()) return;
        doc.change([&] { doc.score.tracks[value].mute = !doc.score.tracks[value].mute; });
        break;
    case 11:
        if (value > 0 && value <= quarter)
            doc.grid = value;
        editor->roll->update();
        break;
    }
    editor->syncTools();
    editor->refresh();
}
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    editor = new Editor;
    editor->showFullScreen();
    return app.exec();
}
