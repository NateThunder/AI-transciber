#include "MainWindow.h"
#include "MergeTracks.h"
#include "FretEngine.h"
#include "Transport.h"
#include "Studio.h"
#include "Arrangement.h"
#include "AgentPanel.h"
#include "Tuning.h"
using namespace mt;

namespace
{
class Workspace : public QObject
{
  public:
    MainWindow *window;
    Document d;
    Studio *studio = nullptr;
    FretEngine fretEngine;
    QComboBox *fretMode = new QComboBox;
    QSpinBox *editSpan = new QSpinBox;
    Display view;
    Transport transport{d, view};
    Canvas *staff = new Canvas(d, view, View::Staff);
    Canvas *roll = new Canvas(d, view, View::Roll);
    Canvas *neck = new Canvas(d, view, View::Neck);
    Canvas *lane = new Canvas(d, view, View::Lane);
    QTabWidget *tabs = new QTabWidget;
    QDockWidget *dock = new QDockWidget("Piano roll", window);
    QWidget *midi = new QWidget;
    QScrollArea *scoreArea = nullptr, *rollArea = nullptr, *laneArea = nullptr;
    QComboBox *voices = new QComboBox, *snapBox = new QComboBox;
    QTabBar *trackTabs = new QTabBar;
    QMenu *viewMenu = nullptr, *recentMenu = nullptr;
    QWidget *home = nullptr;
    QVBoxLayout *recentLayout = nullptr;
    QAction *fretAction = nullptr, *mute = nullptr;
    QSpinBox *tempo = new QSpinBox;
    QLabel *status = new QLabel;
    QAction *play = nullptr, *back = nullptr, *forward = nullptr, *original = nullptr;
    QSettings settings{QSettings::defaultFormat(), QSettings::UserScope, "MT", "Editor"};
    QAction *mergeAction = nullptr;
    QAction *arrange = nullptr, *cancelRender = nullptr;
    QPushButton *sound = new QPushButton("Sound: MIDI");
    QAction *soundAction = nullptr;
    QToolButton *transcribeButton = nullptr;
    QProcess renderer;
    Track pendingSource;
    QVector<int> renderBoundaries;
    QTimer renderTimer;
    QElapsedTimer renderElapsed;
    QLabel *renderStatus = new QLabel;
    QProgressBar *renderProgress = new QProgressBar;
    QString renderStage;
    qint64 renderLogOffset = 0;
    QByteArray renderLogPending;
    int mode = -1;
    bool syncingScroll = false;
    explicit Workspace(MainWindow *parent) : QObject(parent), window(parent)
    {
        d.setParent(this);
        d.locate(0, d.track().strings() - 1, true);
        staff->setObjectName("staff");
        roll->setObjectName("roll");
        lane->setObjectName("lane");
        neck->setObjectName("neck");
        view.mode = StaffMode(qBound(0, settings.value("staffMode", 0).toInt(), 2));
        view.tabTies = settings.value("tabTies", false).toBool();
        view.tabLocks = settings.value("tabLocks", false).toBool();
        view.highlightBeat = settings.value("highlightBeat", true).toBool();
        view.page = settings.value("page", true).toBool();
        view.measures = qBound(1, settings.value("measures", 12).toInt(), 12);
        view.staffSize = qBound(60, settings.value("staffSize", 67).toInt(), 135);
        view.tabSpacing = qBound(12, settings.value("tabSpacing", 15).toInt(), 26);
        view.light = settings.value("light", false).toBool();
        view.zoom = qBound(45, settings.value("zoom", 100).toInt(), 320);
        view.labels = settings.value("labels", 0).toInt();
        qApp->installEventFilter(this);
        dock->setObjectName("pianoRoll");
        window->setCentralWidget(tabs);
        window->setMinimumSize(820, 610);
        window->resize(1280, 900);
        auto score = new QWidget;
        auto column = new QVBoxLayout(score);
        column->setSpacing(0);
        column->setContentsMargins(0, 0, 0, 0);
        scoreArea = area(staff);
        scoreArea->setAlignment(Qt::AlignLeft | Qt::AlignTop);
        for (auto canvas : {staff, roll, lane})
            canvas->resizeContent();

        column->addWidget(scoreArea, 1);
        column->addWidget(neck);
        neck->hide();
        tabs->addTab(score, "Score + TAB");
        tabs->tabBar()->setAutoHide(true);
        dock->setAllowedAreas(Qt::BottomDockWidgetArea);
        dock->setFeatures(QDockWidget::DockWidgetClosable | QDockWidget::DockWidgetFloatable | QDockWidget::DockWidgetMovable);
        window->addDockWidget(Qt::BottomDockWidgetArea, dock);
        auto layout = new QVBoxLayout(midi);
        layout->setSpacing(0);
        layout->setContentsMargins(0, 0, 0, 0);
        auto toolbar = new QToolBar("MIDI");
        layout->addWidget(toolbar);
        rollArea = area(roll);
        laneArea = area(lane);
        laneArea->setFixedHeight(86);
        laneArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        laneArea->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        layout->addWidget(rollArea, 1);
        layout->addWidget(laneArea);
        midi->setMinimumHeight(165);
        for (auto a : {scoreArea, rollArea})
            connect(a->horizontalScrollBar(), &QScrollBar::valueChanged, this, [this, a](int x) {
                if (a == rollArea)
                    laneArea->horizontalScrollBar()->setValue(x);
                if (view.page || syncingScroll || transport.playing())
                    return;
                QScopedValueRollback guard(syncingScroll, true);
                auto other = a == scoreArea ? rollArea : scoreArea;
                other->horizontalScrollBar()->setValue(staff->linkedScroll(x, a == scoreArea));
            });
        setupMenus();
        connect(&d, &Document::replaced, this, [this] { renderBoundaries.clear(); });
        renderTimer.setInterval(500);
        connect(&renderTimer, &QTimer::timeout, this, [this] { updateRenderProgress(); });
        connect(&renderer, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart)
            {
                arrange->setEnabled(true);
                cancelRender->setVisible(false);
                finishRenderIndicator("YuE2 failed to start");
                d.report("YuE2 could not start. Check MT_YUE2_DIR. MIDI is available.");
            }
        });
        connect(&renderer, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exit) {
            arrange->setEnabled(true);
            cancelRender->setVisible(false);
            QDir folder(renderer.workingDirectory());
            bool ready = exit == QProcess::NormalExit && !code && folder.rename("render.wav", "performance.wav");
            finishRenderIndicator(ready ? "AI Audio ready" : "YuE2 stopped");
            if (ready)
            {
                if (renderBoundaries != d.score.boundaries)
                    return d.report("Score changed. YuE2 audio saved to " + folder.filePath("performance.wav"));
                original->setChecked(false);
                d.change([&] {
                    pendingSource.name = "YuE2 Audio";
                    pendingSource.arrangement = true;
                    pendingSource.mute = false;
                    pendingSource.renderPath = folder.filePath("performance.wav");
                    for (auto &note : pendingSource.notes)
                        note.id = d.score.nextId++;
                    d.score.tracks.append(pendingSource);
                    d.part = d.score.tracks.size() - 1;
                    d.selection.clear();
                });
                if (d.track().renderPath != pendingSource.renderPath)
                    return;
                tabs->setCurrentIndex(0);
                chooseTrack(d.part);
            }
            refresh();
            if (ready)
                original->setChecked(true);
            d.report(ready ? "YuE2 ready. MIDI plays the source notes."
                           : "YuE2 stopped. MIDI is available. See " + folder.filePath("render.log"));
        });
        setupHome();
        setupToolbars(toolbar);
        auto agent = new AgentPanel(d, window);
        viewMenu->addAction(agent->toggleViewAction());
        window->findChild<QToolBar *>("transport")->addAction(agent->toggleViewAction());
        studio = new Studio(d, window);
        for (int i = 0; i < studio->fretMode->count(); ++i)
            fretMode->addItem(studio->fretMode->itemText(i));
        fretMode->setCurrentIndex(studio->fretMode->currentIndex());
        connect(fretMode, &QComboBox::currentIndexChanged, studio->fretMode, &QComboBox::setCurrentIndex);
        connect(studio->fretMode, &QComboBox::currentIndexChanged, fretMode, &QComboBox::setCurrentIndex);
        connect(fretMode, &QComboBox::currentIndexChanged, this, [this](int mode) { fretEngine.prepare(mode); });
        QTimer::singleShot(300, this, [this] { fretEngine.prepare(fretMode->currentIndex()); });
        auto tabSpan = studio->spanControl();
        editSpan->setRange(tabSpan->minimum(), tabSpan->maximum());
        editSpan->setValue(tabSpan->value());
        connect(editSpan, &QSpinBox::valueChanged, tabSpan, &QSpinBox::setValue);
        connect(tabSpan, &QSpinBox::valueChanged, editSpan, &QSpinBox::setValue);
        viewMenu->addAction(studio->toggleViewAction());
        window->findChild<QToolBar *>("transport")->addAction(studio->toggleViewAction());
        connect(studio, &Studio::openScore, this, &Workspace::open);
        setupNavigation();
        setupAppearance();
        window->statusBar()->addWidget(status, 1);
        renderProgress->setRange(0, 0);
        renderProgress->setTextVisible(false);
        renderProgress->setFixedWidth(90);
        window->statusBar()->addPermanentWidget(renderProgress);
        window->statusBar()->addPermanentWidget(renderStatus);
        renderProgress->hide();
        renderStatus->hide();
        connect(&d, &Document::warning, this,
                [this](QString message) { window->statusBar()->showMessage(message, 5500); });
        connect(&d, &Document::changed, this, [this] { refresh(); });
        connect(&d, &Document::moved, this, [this] { refresh(); });
        connect(tabs, &QTabWidget::currentChanged, this, [this](int index) {
            if (tabs->widget(index) == home)
            {
                refreshRecent();
                return;
            }
            auto visible = tabs->widget(index) == midi ? rollArea : scoreArea;
            auto other = visible == rollArea ? scoreArea : rollArea;
            if (!view.page)
                visible->horizontalScrollBar()->setValue(staff->linkedScroll(other->horizontalScrollBar()->value(), other == scoreArea));
            visible->widget()->setFocus();
        });
        connect(&transport, &Transport::position, this, [this] {
            const QString label = transport.waitingForBank ? "Cancel loading" : transport.playing() ? "Pause" : "Play";
            if (play->text() != label)
            {
                play->setText(label);
                updateTransportIcons();
                if (!transport.original)
                    sound->setText(instrumentLabel());
            }
            if (view.playhead >= 0)
            {
                staff->focusNote();
                auto a = rollArea;
                auto scroll = a->horizontalScrollBar();
                int x = view.x(view.playhead);
                if (x < scroll->value() || x > scroll->value() + a->viewport()->width() - 25)
                    scroll->setValue(x - 100);
            }
            repaintViews();
        });
        connect(dock, &QDockWidget::topLevelChanged, this, [this](bool floating) {
            if (mode != 1)
                settings.setValue("layout", mode = floating ? 2 : 0);
        });
        setMode(settings.value("layout", 0).toInt());
        bool restored = window->restoreState(settings.value("workbench").toByteArray(), 1);
        if (mode == 1)
            tabs->setTabVisible(tabs->indexOf(midi), settings.value("rollTabVisible", true).toBool());
        refresh();
        QTimer::singleShot(0, this, [this, restored] {
            if (!restored)
                window->resizeDocks({dock}, {280}, Qt::Vertical);
            rollArea->verticalScrollBar()->setValue(Canvas::row(64) - 55);
            staff->setFocus();
            if (QCoreApplication::arguments().size() > 1)
                open(QCoreApplication::arguments()[1]);
            else if (!settings.value("recentProjects").toStringList().isEmpty())
                tabs->setCurrentWidget(home);
        });
    }
    QScrollArea *area(Canvas *canvas)
    {
        auto a = new QScrollArea;
        a->setFrameShape(QFrame::NoFrame);
        a->setWidget(canvas);
        a->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        return a;
    }
    void setMode(int value)
    {
        mode = value;
        if (value == 1)
        {
            dock->hide();
            dock->setWidget(nullptr);
            tabs->addTab(midi, "Piano roll");
            tabs->setCurrentWidget(midi);
        }
        else
        {
            tabs->removeTab(tabs->indexOf(midi));
            dock->setWidget(midi);
            dock->setFloating(value == 2);
            dock->show();
            if (value == 2)
                dock->resize(1000, 430);
        }
        midi->show();
        settings.setValue("layout", value);
    }
    void repaintViews()
    {
        for (auto a : {scoreArea, rollArea, laneArea})
            a->widget()->update(a->viewport()->rect().translated(-a->widget()->pos()));
    }
    QString instrumentLabel() const
    {
        if (transport.waitingForBank || (transport.jazz.isLoading() && JazzSampler::matches(d.score.tracks.at(d.part))))
            return "Loading Jazz Guitar";
        const bool jazz = transport.playing() ? transport.sampling : transport.jazz.accepts(d.score.tracks.at(d.part));
        return jazz ? "Sound: Jazz Guitar" : "Sound: MIDI";
    }
    void refresh()
    {
        if (!view.showTab(d.track()))
            d.tab = false;
        else if (!view.showScore(d.track()))
            d.tab = true;
        tabs->setTabText(0, !view.showTab(d.track()) ? "Score" : !view.showScore(d.track()) ? "TAB" : "Score + TAB");
        QSignalBlocker blocked(trackTabs), blockTempo(tempo), blockVoice(voices);
        while (trackTabs->count() > d.score.tracks.size())
            trackTabs->removeTab(trackTabs->count() - 1);
        for (int i = 0; i < d.score.tracks.size(); ++i)
        {
            const auto &track = d.score.tracks.at(i);
            QString label = QString("%1   %2%3").arg(i + 1).arg(track.mute ? "[M] " : "").arg(track.name);
            if (trackTabs->count() == i)
                trackTabs->addTab(label);
            else
                trackTabs->setTabText(i, label);
            trackTabs->setTabToolTip(
                i, QString("MIDI program %1 · Double-click to edit instrument").arg(track.program));
        }
        trackTabs->setTabsClosable(d.score.tracks.size() > 1);
        trackTabs->setCurrentIndex(d.part);
        mute->setChecked(d.track().mute);
        tempo->setValue(d.score.bpm);
        voices->setCurrentIndex(d.voice - 1);
        window->setWindowTitle(d.score.title + (d.dirty() ? " *" : "") + " - MT Application");
        back->setEnabled(d.canUndo());
        forward->setEnabled(d.canRedo());
        bool available = QFileInfo::exists(transport.audioFile());
        original->setText(d.track().arrangement ? "AI Audio" : "Original audio");
        original->setEnabled(available);
        soundAction->setVisible(true);
        sound->setText(original->isChecked() && available ? (d.track().arrangement ? "Sound: AI Audio" : "Sound: Original audio") : instrumentLabel());
        sound->setEnabled(available);
        sound->setToolTip(available ? "Switch between instrument playback and recorded audio" : "Choose instrument sounds in Playback > Sound library");
        if (!available)
            original->setChecked(false);
        int bar = d.score.barAt(d.tick);
        auto b = d.score.bars[bar];
        QString detail;
        if (d.selection.size() == 1)
        {
            if (auto n = d.track().find(*d.selection.begin()))
            {
                detail = QString("%1    %2 ticks    Velocity %3    Offset %4")
                             .arg(pitchName(n->pitch, d.track().flats))
                             .arg(n->length)
                             .arg(n->velocity)
                             .arg(n->offset);
                if (n->string >= 0)
                    detail += QString("    %1:%2%3")
                                  .arg(n->string + 1)
                                  .arg(d.track().tabFret(*n))
                                  .arg(n->locked ? "  Locked" : "");
                else if (d.track().guitar)
                    detail += "    No playable string";
            }
        }
        else if (d.selection.size() > 1)
            detail = QString("%1 notes selected").arg(d.selection.size());
        else
            detail = d.tab ? (view.showScore(d.track()) ? "Digits enter frets     Tab switches staff     R inserts rest"
                                                       : "Digits enter frets     R inserts rest")
                           : "Arrows move pitch     0 auto-assigns     Digits choose string";
        status->setText(QString("  %1     |     Bar %2    %3/%4     |     %5")
                            .arg(d.dirty()          ? "Unsaved"
                                 : d.path.isEmpty() ? "New"
                                                    : "Saved")
                            .arg(bar + 1)
                            .arg(b.beats)
                            .arg(b.unit)
                            .arg(detail));
    }
    template <class F> QAction *action(QMenu *menu, QString name, QKeySequence keys, F fn)
    {
        auto a = menu->addAction(name);
        if (!keys.isEmpty())
            a->setShortcut(keys);
        a->setShortcutContext(Qt::ApplicationShortcut);
        connect(a, &QAction::triggered, this, fn);
        return a;
    }
    bool confirm()
    {
        if (!d.dirty())
            return true;
        auto choice = QMessageBox::question(window, "MT", "Save changes to " + d.score.title + "?",
                                            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
        return choice == QMessageBox::Discard || (choice == QMessageBox::Save && save());
    }
    bool eventFilter(QObject *watched, QEvent *e) override
    {
        // Let the surrounding panel scroll even when a setting has focus.
        if (e->type() == QEvent::Wheel &&
            (qobject_cast<QComboBox *>(watched) || qobject_cast<QAbstractSpinBox *>(watched) ||
             qobject_cast<QSlider *>(watched) || qobject_cast<QDial *>(watched)))
        {
            e->ignore();
            return true;
        }
        if (play && (e->type() == QEvent::ShortcutOverride || e->type() == QEvent::KeyPress))
        {
            auto widget = qobject_cast<QWidget *>(watched);
            auto key = static_cast<QKeyEvent *>(e);
            if (widget && (widget == window || window->isAncestorOf(widget)) &&
                !qApp->activeModalWidget() && !qApp->activePopupWidget() &&
                !qobject_cast<QLineEdit *>(widget) && !qobject_cast<QTextEdit *>(widget) &&
                !qobject_cast<QPlainTextEdit *>(widget) &&
                key->key() == Qt::Key_Space && key->modifiers() == Qt::NoModifier)
            {
                e->accept();
                if (e->type() == QEvent::KeyPress && !key->isAutoRepeat())
                    transport.toggle();
                return true;
            }
        }
        if (e->type() == QEvent::Resize && scoreArea && watched == scoreArea->viewport())
        {
            // Keep wrapping stable when the new layout adds or removes a vertical scrollbar.
            int width = scoreArea->maximumViewportSize().width() - scoreArea->verticalScrollBar()->sizeHint().width();
            if (width > 0 && view.viewportWidth != width)
            {
                view.viewportWidth = width;
                staff->resizeContent();
            }
        }
        if (watched == window && e->type() == QEvent::Close && (!confirm() || (studio && !studio->confirmClose())))
        {
            e->ignore();
            return true;
        }
        if (watched == window && e->type() == QEvent::Close)
        {
            if (renderer.state() != QProcess::NotRunning &&
                QMessageBox::question(window, "AI Arrangement", "Cancel the running YuE2 render and close?",
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            {
                e->ignore();
                return true;
            }
            if (renderer.state() != QProcess::NotRunning)
                renderer.kill();
            settings.setValue("workbench", window->saveState(1));
            settings.setValue("activity", pages->currentIndex());
            if (mode == 1)
                settings.setValue("rollTabVisible", tabs->isTabVisible(tabs->indexOf(midi)));
        }
        return false;
    }
    bool save(bool as = false)
    {
        QString path = as ? QString() : d.path;
        if (path.isEmpty())
            path =
                QFileDialog::getSaveFileName(window, "Save project", d.score.title + ".mt", "MT project (*.mt)");
        if (path.isEmpty())
            return false;
        if (!path.endsWith(".mt", Qt::CaseInsensitive))
            path += ".mt";
        if (d.save(path))
        {
            rememberRecent(path);
            return true;
        }
        QMessageBox::warning(window, "Save failed", "Could not write " + path);
        return false;
    }
    QByteArray convert(QString operation, QString input, QString output = {})
    {
        QProcess worker;
        const auto python = qEnvironmentVariable("MT_PYTHON");
        worker.setProgram(QFileInfo::exists(python) ? python :
                          QStandardPaths::findExecutable("python").isEmpty() ? "py" : "python");
        worker.setArguments(
            {"-X", "utf8", QCoreApplication::applicationDirPath() + "/exchange.py", operation, input, output});
        QProgressDialog progress("Converting " + QFileInfo(input).fileName(), "Cancel", 0, 0, window);
        progress.setWindowModality(Qt::ApplicationModal);
        worker.start();
        if (!worker.waitForStarted())
            throw std::runtime_error("Python could not start. Check your PATH.");
        while (!worker.waitForFinished(70) && worker.state() != QProcess::NotRunning)
        {
            QApplication::processEvents();
            if (progress.wasCanceled())
            {
                worker.kill();
                worker.waitForFinished();
                throw std::runtime_error("Conversion cancelled.");
            }
        }
        if (worker.exitCode() || worker.exitStatus() != QProcess::NormalExit)
            throw std::runtime_error(worker.readAllStandardError().right(1500).constData());
        const auto warning = QString::fromUtf8(worker.readAllStandardError()).trimmed();
        if (warning.startsWith("GP warning:"))
            QMessageBox::warning(window, "Check harmonic pitches", warning);
        return worker.readAllStandardOutput();
    }
    void open(QString path, int span = -1)
    {
        if (path.isEmpty() || !confirm())
            return;
        transport.stop();
        try
        {
            bool native = path.endsWith(".mt", Qt::CaseInsensitive);
            QFile file(path);
            if (native && !file.open(QFile::ReadOnly))
                throw std::runtime_error(file.errorString().toStdString());
            Score incoming = Score::parse(native ? file.readAll() : convert("read", path));
            const auto suffix = QFileInfo(path).suffix().toLower();
            const bool midi = suffix == "mid" || suffix == "midi";
            QStringList tabWarnings;
            if (!native && !midi)
                for (const auto &t : std::as_const(incoming.tracks))
                    if (t.guitar && std::any_of(t.notes.cbegin(), t.notes.cend(), [](auto &n) { return n.string >= 0; }))
                        incoming.sourceTab = true;
            if (!native && !incoming.sourceTab && QStringList{"mid", "midi", "json", ""}.contains(suffix))
            {
                for (auto &track : incoming.tracks)
                    quantise(track);
                incoming.rebuild();
            }
            if (!native && !incoming.sourceTab)
                for (auto &t : incoming.tracks)
                {
                    if (span >= 0 && t.guitar && suffix == "json" &&
                        std::none_of(t.notes.begin(), t.notes.end(), [](auto &n) { return n.locked; }))
                    {
                        QString issue;
                        if (fretMode->currentIndex() == 3)
                            t.midi2tab(span, &incoming, &issue);
                        else
                            issue = fretEngine.arrange(t, span, fretMode->currentIndex(), window, &incoming);
                        if (!issue.isEmpty())
                            tabWarnings << t.name + " · " + issue;
                    }
                    else if (t.guitar &&
                        std::any_of(t.notes.begin(), t.notes.end(), [](auto &n) { return n.string < 0; }))
                    {
                        auto &current = d.track();
                        if (path.endsWith(".mid", Qt::CaseInsensitive) ||
                            path.endsWith(".midi", Qt::CaseInsensitive))
                        {
                            t.tuning = current.tuning;
                            t.low = current.low;
                            t.high = current.high;
                            t.capo = current.capo;
                            t.partialCapo = current.partialCapo;
                            t.partialMask = current.partialMask;
                            t.bass = current.bass;
                            t.tuningLabel = current.tuningLabel;
                            t.showTuning = current.showTuning;
                            t.flats = current.flats;
                        }
                        if ((midi || suffix == "json") && fretMode->currentIndex() == 3 && !t.drums)
                        {
                            QString issue;
                            t.midi2tab(editSpan->value(), &incoming, &issue);
                            if (!issue.isEmpty())
                                tabWarnings << t.name + " · " + issue;
                        }
                        else
                            t.optimise();
                    }
                }
            d.replace(std::move(incoming), native ? path : QString{}, !native);
            chooseTrack(0);
            rememberRecent(path);
            tabs->setCurrentIndex(0);
            if (!tabWarnings.isEmpty())
                d.report(tabWarnings.join(" · "));
        }
        catch (const std::exception &ex)
        {
            QMessageBox::warning(window, "Open failed", QString::fromUtf8(ex.what()));
        }
    }
    void exportFile()
    {
        auto path = QFileDialog::getSaveFileName(
            window, "Export score", d.score.title,
            "MIDI (*.mid *.midi);;MusicXML (*.musicxml *.mxl);;Guitar Pro 5 (*.gp5);;Guitar Pro 4 (*.gp4);;Guitar "
            "Pro 3 (*.gp3);;PDF (*.pdf);;WAV (*.wav);;MP3 (*.mp3)");
        if (path.isEmpty())
            return;
        QTemporaryDir temp;
        QFile project(temp.filePath("score.mt"));
        if (!temp.isValid() || !project.open(QFile::WriteOnly))
            return d.report("Unable to create temporary project.");
        auto data = d.score.json();
        if (project.write(data) != data.size())
            return d.report("Unable to write temporary project.");
        project.close();
        try
        {
            auto result = convert("write", project.fileName(), path);
            d.report(result.isEmpty() ? "Exported " + path : QString::fromUtf8(result));
        }
        catch (const std::exception &ex)
        {
            QMessageBox::warning(window, "Export failed", QString::fromUtf8(ex.what()));
        }
    }
    void removeTrack(int index)
    {
        if (index < 0 || index >= d.score.tracks.size() || d.score.tracks.size() <= 1)
            return;
        const auto name = d.score.tracks.at(index).name;
        if (QMessageBox::question(window, "Delete track",
                                  QString("Are you sure you want to delete the track \"%1\"?").arg(name),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        transport.stop();
        d.change([&] {
            d.score.tracks.removeAt(index);
            if (d.part > index)
                --d.part;
            else if (d.part == index)
            {
                d.part = qMin(index, int(d.score.tracks.size()) - 1);
                d.selection.clear();
                d.tab = view.showTab(d.track());
            }
        });
    }
    void chooseTrack(int index)
    {
        if (index < 0)
            return;
        if (d.part != index && (d.track().arrangement || d.score.tracks.at(index).arrangement))
            original->setChecked(false);
        d.part = index;
        d.string = 0;
        staff->resizeContent();
        neck->resizeContent();
        auto &notes = d.track().notes;
        d.tab = view.showTab(d.track());
        d.selection.clear();
        if (!notes.isEmpty())
        {
            auto first =
                std::min_element(notes.begin(), notes.end(), [](auto &a, auto &b) { return a.tick < b.tick; });
            d.select(first->id);
        }
        else
            d.locate(0, d.tab ? 0 : 60, d.tab);
        staff->focusNote();
        roll->focusNote();
        // Leave room ahead of the first note when a recording has a long lead-in.
        int start = qMax(0, view.x(d.tick) - 160);
        if (!view.page)
            scoreArea->horizontalScrollBar()->setValue(start);
        rollArea->horizontalScrollBar()->setValue(start);
        rollArea->verticalScrollBar()->setValue(Canvas::row(d.pitch) - rollArea->viewport()->height() / 2);
    }

    void mergeTracks()
    {
        QDialog dialog(window);
        dialog.setWindowTitle("Merge tracks");
        dialog.setObjectName("mergeTracks");
        auto layout = new QVBoxLayout(&dialog);
        auto heading = new QLabel("Choose two or more tracks for a new guitar part.");
        layout->addWidget(heading);
        auto list = new QListWidget;
        list->setObjectName("mergeSources");
        auto tuning = new QComboBox;
        tuning->addItem("Standard guitar", -1);
        int selected = 0;
        for (int i = 0; i < d.score.tracks.size(); ++i)
        {
            const auto &t = d.score.tracks.at(i);
            QString label = QString("%1   %2   (%3 notes)").arg(i + 1).arg(t.name).arg(t.notes.size());
            auto item = new QListWidgetItem(label, list);
            if (t.drums || t.notes.isEmpty())
            {
                item->setFlags(Qt::NoItemFlags);
                continue;
            }
            item->setCheckState(Qt::Checked);
            ++selected;
            if (t.guitar && !t.bass)
            {
                tuning->addItem(QString("Use tuning from %1 · %2").arg(i + 1).arg(t.name), i);
                if (tuning->count() == 2 || i == d.part)
                    tuning->setCurrentIndex(tuning->count() - 1);
            }
        }
        if (selected < 2)
        {
            delete list;
            delete tuning;
            return d.report("Merge needs at least two non-empty pitched tracks.");
        }
        layout->addWidget(list);
        layout->addWidget(tuning);
        // Merge requires octave/omission repair to produce a fully assigned track.
        const int mergeMode = fretMode->currentIndex() == 3 ? 2 : fretMode->currentIndex();
        auto info = new QLabel(QString("Overlapping notes of the same pitch can combine within 1/16 of a quarter note "
                                       "(15–60 ms). Each track contributes at most one attack per group.\n"
                                       "Fingering uses %1 with a maximum span of %2 frets.")
                                   .arg(fretMode->itemText(mergeMode))
                                   .arg(editSpan->value()));
        info->setWordWrap(true);
        layout->addWidget(info);
        auto muteSources = new QCheckBox("Mute selected originals after merging");
        muteSources->setChecked(true);
        layout->addWidget(muteSources);
        auto summary = new QLabel;
        summary->setObjectName("mergeSummary");
        summary->setWordWrap(true);
        layout->addWidget(summary);
        auto table = new QTableWidget(0, 5);
        table->setObjectName("mergePreview");
        table->setHorizontalHeaderLabels({"Bar", "Tracks", "Pitch", "Result", "String / fret"});
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->verticalHeader()->hide();
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->hide();
        auto changesOnly = new QCheckBox("Show only octave shifts and removals");
        changesOnly->hide();
        layout->addWidget(changesOnly);
        connect(changesOnly, &QCheckBox::toggled, &dialog, [table](bool checked) {
            for (int i = 0; i < table->rowCount(); ++i)
                table->setRowHidden(i, checked && !table->item(i, 3)->data(Qt::UserRole).toBool());
        });
        layout->addWidget(table, 2);
        auto buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
        auto preview = buttons->addButton("Preview", QDialogButtonBox::ActionRole);
        auto create = buttons->addButton("Create guitar track", QDialogButtonBox::AcceptRole);
        create->setObjectName("mergeCreate");
        preview->setObjectName("mergePreviewButton");
        create->setEnabled(false);
        layout->addWidget(buttons);
        auto reset = [=] {
            create->setEnabled(false);
            table->hide();
            changesOnly->hide();
            summary->clear();
            int count = 0;
            for (int i = 0; i < list->count(); ++i)
                count += list->item(i)->checkState() == Qt::Checked;
            preview->setEnabled(count >= 2);
        };
        connect(list, &QListWidget::itemChanged, &dialog, reset);
        connect(tuning, &QComboBox::currentIndexChanged, &dialog, reset);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(create, &QPushButton::clicked, &dialog, &QDialog::accept);
        MergePlan plan;
        QVector<int> parts;
        const int revision = d.editRevision();
        connect(preview, &QPushButton::clicked, &dialog, [&] {
            parts.clear();
            for (int i = 0; i < list->count(); ++i)
                if (list->item(i)->checkState() == Qt::Checked)
                    parts.append(i);
            if (parts.size() < 2 || d.editRevision() != revision)
                return;
            preview->setEnabled(false);
            create->setEnabled(false);
            plan = mergeParts(d.score, parts, tuning->currentData().toInt());
            const auto before = plan.guitar.notes;
            auto &target = plan.guitar;
            const auto engine = fretEngine.arrange(target, editSpan->value(), mergeMode, &dialog);
            QHash<int, const Note *> after;
            for (const auto &n : std::as_const(target.notes))
                after.insert(n.id, &n);
            int shifted = 0, row = 0;
            changesOnly->setChecked(false);
            table->setRowCount(0);
            table->setRowCount(before.size());
            for (const auto &n : before)
            {
                auto out = after.value(n.id);
                const bool changed = out && n.pitch != out->pitch;
                shifted += changed;
                QStringList inputs;
                for (int part : plan.sources.value(n.id))
                    inputs.append(QString::number(part + 1));
                QString result = !out                ? "Removed"
                                 : changed           ? pitchName(out->pitch)
                                 : inputs.size() > 1 ? "Combined"
                                                     : "Kept";
                QString tab =
                    out ? QString("%1 / %2").arg(out->string + 1).arg(target.tabFret(*out)) : "—";
                QStringList cells{QString::number(d.score.barAt(n.tick) + 1), inputs.join(", "), pitchName(n.pitch),
                                  result, tab};
                for (int col = 0; col < cells.size(); ++col)
                {
                    auto cell = new QTableWidgetItem(cells[col]);
                    if (col == 3)
                        cell->setData(Qt::UserRole, !out || changed);
                    if (!out || changed)
                    {
                        auto font = cell->font();
                        font.setBold(true);
                        cell->setFont(font);
                    }
                    table->setItem(row, col, cell);
                }
                ++row;
            }
            summary->setText(QString("%1 input notes · %2 duplicates combined · %3 octave shifts · %4 removed · "
                                     "%5 output notes\n%6")
                                 .arg(plan.inputCount)
                                 .arg(plan.inputCount - before.size())
                                 .arg(shifted)
                                 .arg(before.size() - target.notes.size())
                                 .arg(target.notes.size())
                                 .arg(engine));
            changesOnly->setVisible(shifted || before.size() != target.notes.size());
            table->show();
            dialog.resize(dialog.width(), qMax(dialog.height(), 610));
            preview->setEnabled(true);
            create->setEnabled(!target.notes.isEmpty());
        });
        dialog.resize(610, 390);
        if (dialog.exec() != QDialog::Accepted || plan.guitar.notes.isEmpty() || d.editRevision() != revision)
            return;
        transport.stop();
        original->setChecked(false);
        d.change([&] {
            if (muteSources->isChecked())
                for (int i : parts)
                    d.score.tracks[i].mute = true;
            d.score.nextId = plan.nextId;
            d.score.tracks.append(std::move(plan.guitar));
            d.part = d.score.tracks.size() - 1;
            d.selection.clear();
        });
        chooseTrack(d.part);
        studio->refreshTunings();
    }

    void instrument(bool create)
    {
        Track t = create ? Track{} : d.track();
        bool accepted = editTuning(window, t, transport, create);
        studio->refreshTunings();
        if (!accepted)
            return;
        d.change([&] {
            if (create)
            {
                d.score.tracks.append(t);
                d.part = d.score.tracks.size() - 1;
                d.selection.clear();
            }
            else
                d.track() = t;
        });
        chooseTrack(d.part);
    }
    void barSettings()
    {
        int index = d.score.barAt(d.tick);
        auto b = d.score.bars[index];
        QDialog dialog(window);
        dialog.setWindowTitle("Bar " + QString::number(index + 1));
        QFormLayout form(&dialog);
        QSpinBox beats, bpm, ending;
        beats.setRange(1, 32);
        beats.setValue(b.beats);
        bpm.setRange(0, 999);
        bpm.setSpecialValueText("Inherit");
        bpm.setValue(b.tempo);
        ending.setRange(0, 2);
        ending.setSpecialValueText("All passes");
        ending.setValue(b.ending);
        QComboBox unit;
        unit.addItems({"1", "2", "4", "8", "16", "32"});
        unit.setCurrentText(QString::number(b.unit));
        QCheckBox begin("Repeat start"), repeat("Repeat end"), following("Apply meter to following bars");
        begin.setChecked(b.begin);
        repeat.setChecked(b.repeat);
        form.addRow("Beats", &beats);
        form.addRow("Beat unit", &unit);
        form.addRow(&following);
        form.addRow("Tempo", &bpm);
        form.addRow(&begin);
        form.addRow(&repeat);
        form.addRow("Ending", &ending);
        QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        form.addRow(&buttons);
        connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        if (dialog.exec())
            d.change([&] {
                d.score.bars[index] = Bar{beats.value(),  unit.currentText().toInt(), bpm.value(),
                                          ending.value(), begin.isChecked(),          repeat.isChecked()};
                if (following.isChecked())
                    for (int i = index + 1; i < d.score.bars.size(); ++i)
                    {
                        d.score.bars[i].beats = beats.value();
                        d.score.bars[i].unit = unit.currentText().toInt();
                    }
            });
    }
    void rememberRecent(const QString &path)
    {
        const QString absolute = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
        auto paths = settings.value("recentProjects").toStringList();
        paths.removeIf([&](const QString &entry) { return entry.compare(absolute, Qt::CaseInsensitive) == 0; });
        paths.prepend(absolute);
        while (paths.size() > 10)
            paths.removeLast();
        settings.setValue("recentProjects", paths);
        settings.sync();
        refreshRecent();
    }
    void clearRecent()
    {
        settings.remove("recentProjects");
        settings.sync();
        refreshRecent();
    }
    void refreshRecent()
    {
        const auto paths = settings.value("recentProjects").toStringList();
        recentMenu->clear();
        while (auto item = recentLayout->takeAt(0))
        {
            if (auto widget = item->widget())
                widget->deleteLater();
            delete item;
        }
        for (const auto &path : paths)
        {
            QFileInfo info(path);
            const QString name = info.fileName();
            const QString label = name + "\n" + QDir::toNativeSeparators(info.absolutePath());
            const bool available = info.exists();
            auto entry = new QWidgetAction(recentMenu);
            entry->setText(label);
            auto menuButton = new QPushButton(label);
            menuButton->setStyleSheet("text-align:left; padding:5px 18px;");
            menuButton->setToolTip(QDir::toNativeSeparators(path));
            entry->setDefaultWidget(menuButton);
            entry->setEnabled(available);
            recentMenu->addAction(entry);
            connect(menuButton, &QPushButton::clicked, entry, &QAction::trigger);
            connect(entry, &QAction::triggered, this, [this, path] {
                recentMenu->hide();
                open(path);
            });
            auto button = new QPushButton(label);
            button->setStyleSheet("text-align:left; padding:9px 12px;");
            button->setToolTip(QDir::toNativeSeparators(path));
            button->setEnabled(available);
            recentLayout->addWidget(button);
            connect(button, &QPushButton::clicked, this, [this, path] { open(path); });
        }
        if (paths.isEmpty())
        {
            recentMenu->addAction("No recent projects")->setEnabled(false);
            recentLayout->addWidget(new QLabel("No recent projects"));
        }
        recentMenu->addSeparator();
        auto clear = recentMenu->addAction("Clear Recent History");
        clear->setEnabled(!paths.isEmpty());
        connect(clear, &QAction::triggered, this, &Workspace::clearRecent);
        auto clearButton = new QPushButton("Clear Recent History");
        clearButton->setEnabled(!paths.isEmpty());
        connect(clearButton, &QPushButton::clicked, this, &Workspace::clearRecent);
        recentLayout->addWidget(clearButton, 0, Qt::AlignLeft);
        recentLayout->addStretch();
    }
    void setupHome()
    {
        home = new QWidget;
        auto layout = new QVBoxLayout(home);
        layout->setContentsMargins(24, 20, 24, 20);
        auto heading = new QLabel("Recently opened");
        heading->setStyleSheet("font-size:18pt; font-weight:600;");
        layout->addWidget(heading);
        auto scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        auto content = new QWidget;
        recentLayout = new QVBoxLayout(content);
        recentLayout->setContentsMargins(0, 0, 0, 0);
        scroll->setWidget(content);
        layout->addWidget(scroll);
        tabs->addTab(home, "Home");
        refreshRecent();
    }
    void updateRenderProgress()
    {
        QFile log(QDir(renderer.workingDirectory()).filePath("render.log"));
        if (log.open(QIODevice::ReadOnly) && log.seek(renderLogOffset))
        {
            renderLogPending += log.readAll();
            renderLogOffset = log.pos();
            int end;
            while ((end = renderLogPending.indexOf('\n')) >= 0)
            {
                QString line = QString::fromUtf8(renderLogPending.left(end)).trimmed();
                renderLogPending.remove(0, end + 1);
                static const QRegularExpression step(R"(^\[NAR\] Step (\d+/\d+))");
                static const QRegularExpression token(R"(^\[AR\] Semantic (\d+/\d+))");
                auto acoustic = step.match(line);
                auto semantic = token.match(line);
                if (acoustic.hasMatch())
                    renderStage = "Synthesizing " + acoustic.captured(1);
                else if (semantic.hasMatch())
                    renderStage = "Music tokens " + semantic.captured(1);
                else if (line.startsWith("[NAR] Song") && line.contains("frames"))
                    renderStage = "Loading synthesis model";
                else if (line.startsWith("[AR]"))
                    renderStage = "Generating music tokens";
                else if (line.startsWith("[VAE]") || line.startsWith("[Load] VAE"))
                    renderStage = "Decoding audio";
                else if (line.startsWith("[WAV]"))
                    renderStage = "Saving audio";
            }
        }
        auto seconds = renderElapsed.elapsed() / 1000;
        renderStatus->setText(QString("YuE2: %1  %2:%3").arg(renderStage).arg(seconds / 60)
                                  .arg(seconds % 60, 2, 10, QChar('0')));
    }

    void finishRenderIndicator(const QString &message)
    {
        renderTimer.stop();
        renderProgress->hide();
        renderStatus->setText(message);
    }

    void arrangeMusic()
    {
        QDialog dialog(window);
        dialog.setWindowTitle("AI Arrangement");
        QFormLayout form(&dialog);
        QDir runtime(qEnvironmentVariable("MT_YUE2_DIR", QCoreApplication::applicationDirPath() +
                                            "/../../../Music AI/runtimes/yue2.cpp"));
        QComboBox scope, style, backend;
        const bool hasVulkan = QFileInfo::exists(runtime.filePath("build-vulkan/Release/yue-synth.exe"));
        if (hasVulkan)
            backend.addItem("GPU (Vulkan)", "Vulkan0");
        backend.addItem("CPU", "CPU");
        int savedBackend = backend.findData(settings.value("yueBackend", "Vulkan0"));
        if (savedBackend >= 0)
            backend.setCurrentIndex(savedBackend);
        scope.addItems({"Whole song", "Selected notes", "Import audio..."});
        scope.setCurrentIndex(d.selection.size() > 1 ? 1 : 0);
        style.addItems({"Fingerstyle", "Jazz", "Classical", "Blues", "Flamenco"});
        QLineEdit prompt;
        prompt.setPlaceholderText("e.g. warm nylon strings, sparse bass");
        QSlider creativity(Qt::Horizontal);
        creativity.setRange(0, 100);
        creativity.setValue(45);
        QLabel amount;
        auto updateAmount = [&] { amount.setText(QString("Creativity  %1%").arg(creativity.value())); };
        connect(&creativity, &QSlider::valueChanged, &dialog, updateAmount);
        updateAmount();
        form.addRow("Source", &scope);
        form.addRow("Guitar style", &style);
        form.addRow("Render device", &backend);
        form.addRow("Prompt", &prompt);
        form.addRow(&amount, &creativity);
        QLabel hint("YuE2 uses the current track and score chords. The audio track appears when rendering finishes.");
        hint.setWordWrap(true);
        form.addRow(&hint);
        QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        auto ok = buttons.button(QDialogButtonBox::Ok);
        ok->setText("Arrange");
        connect(&scope, &QComboBox::currentIndexChanged, &dialog, [&](int index) {
            ok->setText(index == 2 ? "Open transcription" : "Arrange");
            hint.setText(index == 2 ? "Create a lead sheet, open it in MT, then choose AI Arrangement."
                                    : "YuE2 uses the current track and score chords. The audio track appears when rendering finishes.");
        });
        form.addRow(&buttons);
        connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        dialog.resize(420, dialog.sizeHint().height());
        if (!dialog.exec())
            return;
        if (scope.currentIndex() == 2)
        {
            if (!transcribeButton->isChecked())
                transcribeButton->click();
            studio->chooseAudio();
            return;
        }
        if (d.track().drums || d.track().notes.isEmpty() || (scope.currentIndex() && d.selection.isEmpty()))
            return d.report("Choose a pitched track with notes or select a passage first.");
        auto description = style.currentText() + ", " + prompt.text().trimmed();
        pendingSource = renderSource(d.track(), scope.currentIndex() ? d.selection : QSet<int>{});
        renderBoundaries = d.score.boundaries;
        auto request = renderRequest(d.score, pendingSource, description, creativity.value());
        if (request.isEmpty())
            return d.report("No playable notes in this passage.");
        QDir folder(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
                    "/Arrangements/" + QUuid::createUuid().toString(QUuid::WithoutBraces));
        if (!folder.mkpath("."))
            return d.report("Cannot create the arrangement folder.");
        QFile file(folder.filePath("request.json"));
        auto bytes = QJsonDocument(request).toJson();
        if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.flush())
            return d.report(file.errorString());
        file.close();
        renderer.setWorkingDirectory(folder.absolutePath());
        renderer.setStandardErrorFile(folder.filePath("render.log"));
        arrange->setEnabled(false);
        cancelRender->setVisible(true);
        renderLogOffset = 0;
        renderLogPending.clear();
        QString device = backend.currentData().toString();
        settings.setValue("yueBackend", device);
        renderStage = "Loading model (" + backend.currentText() + ")";
        renderElapsed.start();
        renderStatus->show();
        renderProgress->show();
        updateRenderProgress();
        renderTimer.start();
        renderer.start(runtime.absoluteFilePath(device == "Vulkan0" ? "build-vulkan/Release/yue-synth.exe" : "build/Release/yue-synth.exe"),
                       {"--device", device, "--model", runtime.absoluteFilePath("YuE2-3B-Q5_K_M.gguf"),
                        "--vae", runtime.absoluteFilePath("YuE2-Vae-F32.gguf"),
                        "--request", "request.json", "--out", "render.wav", "--max-seq",
                        request["duration"].toDouble() < 60 ? "4096" : "16384"});
    }

    void previewFingerings()
    {
        if (d.score.sourceTab)
            return d.report("Original TAB preserved. Fingering changes are disabled for this score.");
        if (d.selection.isEmpty())
            return d.report("Select guitar notes to preview fingerings.");
        const auto snapshot = d.score;
        const int part = d.part, span = editSpan->value();
        const auto ids = d.selection;
        const auto &track = snapshot.tracks[part];
        QString issue;
        auto options = tabChoices(track, span, &snapshot, ids, &issue, 5);
        if (options.isEmpty())
            return d.report(issue);
        options.removeIf([&](const TabChoice &choice) {
            for (auto it = choice.strings.cbegin(); it != choice.strings.cend(); ++it)
                if (track.notes[it.key()].string != it.value())
                    return false;
            return true;
        });
        if (options.isEmpty())
            return d.report("No other playable fingering found. Check the span, locks and held strings.");

        QDialog dialog(window);
        dialog.setWindowTitle("Alternative fingerings");
        dialog.setObjectName("fingeringPreview");
        auto layout = new QVBoxLayout(&dialog);
        auto choices = new QComboBox;
        choices->setObjectName("fingeringChoices");
        choices->setAccessibleName("Fingering to preview");
        for (int i = 0; i < options.size(); ++i)
        {
            const auto &option = options[i];
            choices->addItem(QString("Option %1    ·    Span %2    ·    Up to %3 fingers    ·    Travel %4 frets")
                             .arg(i+1).arg(option.span).arg(option.fingers).arg(option.travel, 0, 'f', 1));
        }
        layout->addWidget(choices);
        auto info = new QLabel;
        layout->addWidget(info);
        auto table = new QTableWidget(int(options.first().strings.size()), 4);
        table->setObjectName("fingeringChanges");
        table->setHorizontalHeaderLabels({"Bar / beat", "Note", "Current", "Proposed"});
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        table->verticalHeader()->hide();
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        layout->addWidget(table);
        auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Ok)->setText("Apply fingering");
        layout->addWidget(buttons);
        auto update = [&](int index) {
            const auto &option = options[index];
            int changed = 0, row = 0;
            for (auto it = option.strings.cbegin(); it != option.strings.cend(); ++it)
            {
                const Note &n = track.notes[it.key()];
                int bar = snapshot.barAt(n.tick);
                double beat = 1. + (n.tick - snapshot.boundaries[bar]) * snapshot.bars[bar].unit / (4. * quarter);
                auto position = [&](int string) {
                    if (string < 0)
                        return QString("Unassigned");
                    Note temp = n;
                    temp.string = string;
                    return QString("%1 : %2").arg(string+1).arg(track.tabFret(temp));
                };
                auto cell = [&](int column, const QString &value) {
                    auto item = new QTableWidgetItem(value);
                    item->setTextAlignment(Qt::AlignCenter);
                    table->setItem(row, column, item);
                };
                cell(0, QString("%1 / %2").arg(bar+1).arg(beat, 0, 'f', 2));
                cell(1, pitchName(n.pitch, track.flats));
                cell(2, position(n.string));
                cell(3, position(it.value()));
                if (n.string != it.value())
                {
                    ++changed;
                    auto font = table->font();
                    font.setBold(true);
                    table->item(row, 3)->setFont(font);
                }
                ++row;
            }
            info->setText(QString("%1 of %2 positions change. Columns show string : fret.").arg(changed).arg(row));
        };
        connect(choices, &QComboBox::currentIndexChanged, &dialog, update);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        update(0);
        dialog.resize(540, 370);
        if (dialog.exec() != QDialog::Accepted)
            return;
        if (d.part != part || d.selection != ids || d.score != snapshot || editSpan->value() != span)
            return d.report("The score or selection changed. Preview the fingerings again.");
        const auto &pick = options[choices->currentIndex()];
        d.change([&] {
            for (auto it = pick.strings.cbegin(); it != pick.strings.cend(); ++it)
                d.track().notes[it.key()].string = it.value();
        }, false, true);
    }

    void regenerateTab()
    {
        const auto &track = d.track();
        if (!track.guitar || track.drums)
            return d.report("Choose a fretted track to generate TAB.");
        if (d.score.sourceTab)
            return d.report("Original TAB preserved. Regeneration is disabled for this score.");
        if (fretMode->currentIndex() != 3 &&
            std::any_of(track.notes.begin(), track.notes.end(), [](auto &n) { return n.locked; }))
        {
            d.change([this] { d.track().optimise(); });
            return d.report("Locked fingerings preserved. Unlock them to apply the fret span.");
        }
        auto arranged = track;
        const auto engine = fretEngine.arrange(arranged, editSpan->value(), fretMode->currentIndex(), window, &d.score);
        QHash<int, int> pitches;
        for (const auto &n : track.notes)
            pitches.insert(n.id, n.pitch);
        int shifted = 0;
        for (const auto &n : arranged.notes)
            shifted += pitches.value(n.id) != n.pitch;
        int removed = track.notes.size() - arranged.notes.size();
        if ((shifted || removed) &&
            QMessageBox::question(window, "Regenerate TAB",
                                  QString("Apply a maximum span of %1 frets to this track?\n\n"
                                          "Notes shifted by an octave: %2\nNotes removed: %3")
                                      .arg(editSpan->value()).arg(shifted).arg(removed),
                                  QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
            return;
        d.change([&] {
            d.track() = std::move(arranged);
            QSet<int> remaining;
            for (const auto &n : d.track().notes)
                remaining.insert(n.id);
            d.selection.intersect(remaining);
        }, false, fretMode->currentIndex() == 3);
        d.report(engine);
    }
    void setupMenus()
    {
        auto file = window->menuBar()->addMenu("&File");
        action(file, "New", QKeySequence::New, [this] {
            if (confirm())
            {
                tabs->setCurrentIndex(0);
                d.replace(Score{});
                chooseTrack(0);
                d.locate(0, d.track().strings() - 1, true);
            }
        });
        action(file, "Open V1 result folder...", {}, [this] {
            auto dir =
                settings.value("results", "E:/Codex/SheetSage2/outputs/SheetSage2/LocalScore/results").toString();
            auto path = QFileDialog::getExistingDirectory(window, "Open a V1 result folder", dir);
            if (!path.isEmpty())
            {
                settings.setValue("results", QFileInfo(path).absolutePath());
                open(path);
            }
        });
        action(file, "Open or import...", QKeySequence::Open, [this] {
            open(QFileDialog::getOpenFileName(window, "Open score", {},
                                              "Scores (*.mt *.mid *.midi *.gp3 *.gp4 *.gp5 *.gp *.gpx *.musicxml "
                                              "*.xml *.mxl *.json);;All files (*)"));
        });
        action(file, "Import MIDI...", QKeySequence("Ctrl+I"), [this] {
            open(QFileDialog::getOpenFileName(window, "Import MIDI", {}, "MIDI (*.mid *.midi)"));
        });
        recentMenu = file->addMenu("Open Recent");
        connect(recentMenu, &QMenu::aboutToShow, this, &Workspace::refreshRecent);
        action(file, "Home", {}, [this] { tabs->setCurrentWidget(home); });
        action(file, "Save", QKeySequence::Save, [this] { save(); });
        action(file, "Save as...", QKeySequence::SaveAs, [this] { save(true); });
        action(file, "Export...", QKeySequence("Ctrl+E"), [this] { exportFile(); });
        action(file, "Attach original audio...", {}, [this] {
            auto path = QFileDialog::getOpenFileName(window, "Original audio", {}, "Audio (*.wav *.mp3 *.m4a)");
            if (!path.isEmpty())
                d.change([&] { d.score.audio = path; });
        });
        action(file, "Rename score...", {}, [this] {
            auto title = QInputDialog::getText(window, "Score", "Title", QLineEdit::Normal, d.score.title);
            if (!title.isEmpty())
                d.change([&] { d.score.title = title; });
        });
        auto edit = window->menuBar()->addMenu("&Edit");
        action(edit, "Quantise...", {}, [this] {
            transport.stop();
            QDialog dialog(window);
            dialog.setWindowTitle("Quantise MIDI");
            QFormLayout form(&dialog);
            QComboBox scope, grid;
            if (!d.selection.isEmpty())
                scope.addItem("Selected notes", true);
            scope.addItem("Whole score", false);
            grid.addItems({"Automatic", "Quarter", "Eighth", "16th", "32nd", "64th",
                           "Eighth triplets", "16th triplets", "Quintuplets", "Swing to straight eighths"});
            QSpinBox phase;
            phase.setRange(-240, 240);
            QCheckBox overwrite("Include manually edited notes");
            QPlainTextEdit preview;
            preview.setReadOnly(true);
            preview.setMinimumSize(490, 220);
            QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
            buttons.button(QDialogButtonBox::Ok)->setText("Apply");
            form.addRow("Scope", &scope);
            form.addRow("Rhythm", &grid);
            form.addRow("Beat offset (ticks)", &phase);
            form.addRow(&overwrite);
            form.addRow(&preview);
            form.addRow(&buttons);
            Score candidate;
            auto refresh = [&] {
                constexpr int steps[] = {0, 480, 240, 120, 60, 30, 160, 80, 96, -1};
                candidate = d.score;
                bool selected = scope.currentData().toBool();
                QStringList lines;
                int count = 0;
                for (int i = 0; i < candidate.tracks.size(); ++i)
                {
                    if (selected && i != d.part)
                        continue;
                    auto &track = candidate.tracks[i];
                    quantise(track, steps[grid.currentIndex()], phase.value(),
                             selected ? d.selection : QSet<int>{}, overwrite.isChecked());
                    for (int j = 0; j < track.notes.size(); ++j)
                    {
                        const auto &before = d.score.tracks[i].notes[j];
                        const auto &after = track.notes[j];
                        if (before.tick == after.tick && before.length == after.length)
                            continue;
                        if (++count <= 200)
                            lines << QString("%1  %2    %3 + %4  ?  %5 + %6").arg(track.name)
                                .arg(pitchName(after.pitch)).arg(before.tick).arg(before.length)
                                .arg(after.tick).arg(after.length);
                    }
                }
                lines.prepend(QString("%1 changes ? onset + duration in ticks ? showing up to 200").arg(count));
                preview.setPlainText(lines.join('\n'));
                buttons.button(QDialogButtonBox::Ok)->setEnabled(count > 0);
            };
            connect(&scope, &QComboBox::currentIndexChanged, &dialog, refresh);
            connect(&grid, &QComboBox::currentIndexChanged, &dialog, refresh);
            connect(&phase, &QSpinBox::valueChanged, &dialog, refresh);
            connect(&overwrite, &QCheckBox::toggled, &dialog, refresh);
            connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
            connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            refresh();
            if (dialog.exec())
                d.change([&] { d.score = candidate; }, false, true);
        });
        back = action(edit, "Undo", QKeySequence::Undo, [this] { d.undo(); });
        forward = action(edit, "Redo", QKeySequence::Redo, [this] { d.undo(true); });
        forward->setShortcuts({QKeySequence("Ctrl+Y"), QKeySequence("Ctrl+Shift+Z")});
        action(edit, "Cut", QKeySequence::Cut, [this] { staff->copyNotes(true); });
        action(edit, "Copy", QKeySequence::Copy, [this] { staff->copyNotes(false); });
        action(edit, "Paste", QKeySequence::Paste, [this] { staff->pasteNotes(); });
        action(edit, "Select all notes", QKeySequence::SelectAll, [this] {
            for (auto &n : d.track().notes)
                d.selection.insert(n.id);
            emit d.moved();
        });
        action(edit, "Delete notes", QKeySequence("Backspace"), [this] { d.erase(); })
            ->setShortcuts({QKeySequence("Backspace"), QKeySequence("Ctrl+Shift+Del")});
        for (int step : {-1, 1})
        {
            auto move = action(edit, step < 0 ? "Move note up one string" : "Move note down one string",
                               QKeySequence(step < 0 ? "Alt+Up" : "Alt+Down"), [this, step] {
                auto canvas = roll->hasFocus() || !staff->isVisible() ? roll : staff;
                canvas->setFocus(Qt::ShortcutFocusReason);
                canvas->moveString(step);
            });
            move->setShortcutContext(Qt::WindowShortcut);
        }
        action(edit, "Lock / unlock fingering", QKeySequence("Ctrl+Shift+L"), [this] {
            d.editNotes([](Note &n) {
                if (n.string >= 0)
                    n.locked = !n.locked;
            });
        });
        action(edit, "Regenerate TAB", {}, [this] { regenerateTab(); });
        action(edit, "Alternative fingerings", {}, [this] { previewFingerings(); });
        action(edit, "Quantise to grid", QKeySequence("Q"), [this] {
            d.editNotes(
                [&](Note &n) {
                    n.tick = snap(n.start(), d.grid);
                    n.tuplet = 0;
                    n.length = qMax(d.grid, snap(n.duration(), d.grid));
                    n.offset = n.gate = 0;
                },
                true);
        });
        action(edit, "Reset performance timing", {},
               [this] { d.editNotes([](Note &n) { n.offset = n.gate = 0; }); });
        action(edit, "Performance timing...", {}, [this] {
            bool ok = false;
            int offset = QInputDialog::getInt(window, "Performance", "Offset in ticks (480 per quarter)", 0, -1920,
                                              1920, 1, &ok);
            if (ok)
                d.editNotes([&](Note &n) { n.offset = qMax(-n.tick, offset); });
        });
        action(edit, "Humanise...", {}, [this] {
            bool ok = false;
            int amount =
                QInputDialog::getInt(window, "Humanise", "Maximum timing variation in ticks", 15, 0, 240, 1, &ok);
            if (ok)
                d.editNotes([&](Note &n) {
                    n.offset = qMax(-n.tick, QRandomGenerator::global()->bounded(2 * amount + 1) - amount);
                });
        });
        action(edit, "Velocity...", {}, [this] {
            bool ok = false;
            int value = QInputDialog::getInt(window, "Velocity", "MIDI velocity", 96, 1, 127, 1, &ok);
            if (ok)
                d.editNotes([&](Note &n) { n.velocity = value; });
        });
        auto track = window->menuBar()->addMenu("&Track");
        arrange = action(track, "AI Arrangement...", {}, [this] { arrangeMusic(); });
        cancelRender = track->addAction("Cancel YuE2 render", this, [this] { renderer.kill(); });
        cancelRender->setVisible(false);
        action(track, "Add track...", QKeySequence("Ctrl+Shift+Ins"), [this] { instrument(true); });
        mergeAction = action(track, "Merge tracks...", {}, [this] { mergeTracks(); });
        mergeAction->setObjectName("mergeTracksAction");
        action(track, "Instrument and tuning...", {}, [this] { instrument(false); });
        action(track, "Mute / unmute", {}, [this] { d.change([&] { d.track().mute = !d.track().mute; }); });
        action(track, "Remove track", QKeySequence("Del"), [this] { removeTrack(d.part); });
        auto layout = viewMenu = window->menuBar()->addMenu("&View");
        action(layout, "Piano roll below score", {}, [this] { setMode(0); });
        action(layout, "Piano roll tab", {}, [this] { setMode(1); });
        action(layout, "Detached piano roll", {}, [this] { setMode(2); });
        auto fret = fretAction =
            action(layout, "Fretboard", QKeySequence("Ctrl+F6"), [this] { neck->setVisible(neck->isHidden()); });
        fret->setCheckable(true);
        auto playback = window->menuBar()->addMenu("&Playback");
        auto library = playback->addMenu("Sound library");
        auto jazzAction = library->addAction("Use local Jazz Guitar for MIDI program 26");
        jazzAction->setCheckable(true);
        const auto detected = JazzSampler::discover();
        const QString bank = settings.value("jazzBank", detected).toString();
        jazzAction->setChecked(settings.value("jazzEnabled", QFileInfo::exists(bank)).toBool());
        auto browse = library->addAction("Choose Jazz-Guitar.gp7bank...");
        auto state = library->addAction("Windows MIDI");
        state->setEnabled(false);
        connect(&transport.jazz, &JazzSampler::changed, this, [this, state] {
            state->setText(transport.jazz.status());
            if (!transport.original)
                sound->setText(instrumentLabel());
        });
        auto load = [this, detected](bool enabled) {
            transport.stop();
            settings.setValue("jazzEnabled", enabled);
            transport.jazz.load(enabled ? settings.value("jazzBank", detected).toString() : QString());
        };
        connect(jazzAction, &QAction::toggled, this, load);
        connect(browse, &QAction::triggered, this, [this, detected, jazzAction, load] {
            const auto file = QFileDialog::getOpenFileName(window, "Choose a local Jazz Guitar bank",
                settings.value("jazzBank", detected).toString(), "Jazz Guitar (Jazz-Guitar.gp7bank)");
            if (file.isEmpty())
                return;
            settings.setValue("jazzBank", file);
            QSignalBlocker block(jazzAction);
            jazzAction->setChecked(true);
            load(true);
        });
        if (jazzAction->isChecked())
            transport.jazz.load(bank);
        auto written = playback->addAction("Use written MIDI timing");
        written->setCheckable(true);
        connect(written, &QAction::toggled, this, [this](bool checked) {
            transport.stop();
            transport.written = checked;
        });
        action(layout, "Full screen", QKeySequence("F11"), [this] {
            window->isFullScreen() ? window->showNormal() : window->showFullScreen();
        });
        action(playback, "Play from beginning", QKeySequence("Ctrl+Space"), [this] {
            transport.stop();
            d.locate(0, d.tab ? d.string : d.pitch, d.tab);
            transport.toggle();
        });
        play = action(playback, "Play", QKeySequence(Qt::Key_Space), [this] { transport.toggle(); });
        action(playback, "Stop", QKeySequence(Qt::Key_Escape), [this] { if (window->isFullScreen()) window->showNormal(); else transport.stop(); });
        original = action(playback, "Original audio", {}, [] {});
        original->setCheckable(true);
        connect(original, &QAction::toggled, this, [this](bool value) {
            transport.switchAudio(value);
            sound->setText(value ? (d.track().arrangement ? "Sound: AI Audio" : "Sound: Original audio") : instrumentLabel());
        });
    }
    QAction *rewindAction = nullptr, *stopAction = nullptr;
    void updateTransportIcons()
    {
        auto icon = [this](QStyle::StandardPixmap id) {
            auto pixmap = window->style()->standardIcon(id).pixmap(32, 32);
            QPainter painter(&pixmap);
            painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
            painter.fillRect(pixmap.rect(), QColor(view.light ? "#212932" : "#e5e6e5"));
            painter.end();
            return QIcon(pixmap);
        };
        rewindAction->setIcon(icon(QStyle::SP_MediaSkipBackward));
        play->setIcon(icon(transport.playing() ? QStyle::SP_MediaPause : QStyle::SP_MediaPlay));
        stopAction->setIcon(icon(QStyle::SP_MediaStop));
    }
    QString darkStyle;
    QList<QWidget *> groups;
    QVBoxLayout *paletteLayout = nullptr;
    void applyTheme()
    {
        QString style = darkStyle;
        if (view.light)
        {
            style.replace("#181818", "#f3f3f3")
                .replace("#1f1f1f", "#ffffff")
                .replace("#cccccc", "#222222")
                .replace("#9d9d9d", "#525252")
                .replace("#2b2b2b", "#dedede")
                .replace("#383838", "#c4c4c4")
                .replace("#252525", "#ffffff")
                .replace("#303030", "#e4e4e4")
                .replace("#353535", "#d7e6f5")
                .replace("#58adff", "#005ca8")
                .replace("#505050", "#bdbdbd");
        }
        window->setStyleSheet(style);
        updateTransportIcons();
        scoreArea->viewport()->setStyleSheet("background:white");
        for (auto b : window->findChildren<QPushButton *>())
        {
            if (b->property("darkIcon").isValid())
                b->setIcon(b->property(view.light ? "lightIcon" : "darkIcon").value<QIcon>());
        }
        repaintViews();
    }
    void setupAppearance()
    {
        darkStyle = window->styleSheet();
        auto light = action(viewMenu, "Light theme", {}, [this] {
            view.light = !view.light;
            settings.setValue("light", view.light);
            applyTheme();
        });
        light->setCheckable(true);
        light->setChecked(view.light);
        applyTheme();
        auto notation = viewMenu->addMenu("Notation");
        auto modes = new QActionGroup(notation);
        const QStringList names{"Score + TAB", "Standard notation only", "Tablature only"};
        for (int i = 0; i < names.size(); ++i)
        {
            auto modeAction = action(notation, names[i], {}, [this, i] {
                view.mode = StaffMode(i);
                settings.setValue("staffMode", i);
                refresh();
                staff->resizeContent();
                staff->update();
                staff->focusNote();
                staff->setFocus();
            });
            modes->addAction(modeAction);
            modeAction->setCheckable(true);
            modeAction->setChecked(view.mode == StaffMode(i));
        }
        notation->addSeparator();
        auto ties = action(notation, "Show TAB ties", {}, [this](bool enabled) {
            view.tabTies = enabled;
            settings.setValue("tabTies", enabled);
            staff->update();
        });
        ties->setCheckable(true);
        ties->setChecked(view.tabTies);
        auto locks = action(notation, "Show TAB string locks", {}, [this](bool enabled) {
            view.tabLocks = enabled;
            settings.setValue("tabLocks", enabled);
            staff->update();
        });
        locks->setCheckable(true);
        locks->setChecked(view.tabLocks);
        auto highlight = action(viewMenu, "Highlight played beat", {}, [this](bool enabled) {
            view.highlightBeat = enabled;
            settings.setValue("highlightBeat", enabled);
            staff->update();
        });
        highlight->setCheckable(true);
        highlight->setChecked(view.highlightBeat);
        auto page = action(viewMenu, "Page layout", QKeySequence("Ctrl+Shift+P"), [this] {
            view.page = !view.page;
            settings.setValue("page", view.page);
            for (auto canvas : {staff, roll, lane})
            {
                canvas->resizeContent();
                canvas->update();
            }
            staff->focusNote();
            if (!view.page)
                rollArea->horizontalScrollBar()->setValue(staff->linkedScroll(scoreArea->horizontalScrollBar()->value(), true));
        });
        page->setCheckable(true);
        page->setChecked(view.page);
        for (auto tool : window->findChild<QToolBar *>("transport")->actions())
            if (tool->text() == "Page")
            {
                connect(tool, &QAction::triggered, page, &QAction::trigger);
                connect(page, &QAction::toggled, tool, &QAction::setChecked);
            }
        auto sizes = viewMenu->addMenu("Score spacing");
        auto option = [this, sizes](QString name, QString key, int *value, int low, int high) {
            action(sizes, name + "...", {}, [this, name, key, value, low, high] {
                bool ok = false;
                int number = QInputDialog::getInt(window, "Score spacing", name, *value, low, high, 1, &ok);
                if (ok)
                {
                    *value = number;
                    settings.setValue(key, number);
                    for (auto canvas : {staff, roll, lane})
                    {
                        canvas->resizeContent();
                        canvas->update();
                    }
                    staff->focusNote();
                }
            });
        };
        option("Maximum measures per row", "measures", &view.measures, 1, 12);
        option("Staff size (%)", "staffSize", &view.staffSize, 60, 135);
        option("TAB string spacing", "tabSpacing", &view.tabSpacing, 12, 26);
        auto custom = viewMenu->addMenu("Customise tools");
        auto order = settings.value("groupOrder").toStringList();
        for (auto name : order)
            for (auto group : groups)
                if (group->objectName() == name)
                    paletteLayout->insertWidget(paletteLayout->count() - 1, group);
        auto saveOrder = [this] {
            QStringList order;
            for (int i = 0; i < paletteLayout->count(); ++i)
                if (auto widget = paletteLayout->itemAt(i)->widget())
                    order << widget->objectName();
            settings.setValue("groupOrder", order);
        };
        for (auto group : groups)
        {
            auto menu = custom->addMenu(group->objectName());
            for (int direction : {-1, 1})
                action(menu, direction < 0 ? "Move up" : "Move down", {}, [this, group, direction, saveOrder] {
                    int target = qBound(0, paletteLayout->indexOf(group) + direction, int(groups.size()) - 1);
                    paletteLayout->removeWidget(group);
                    paletteLayout->insertWidget(target, group);
                    saveOrder();
                });
            menu->addSeparator();
            for (auto b : group->findChildren<QPushButton *>())
            {
                if (b->objectName() == "section")
                    continue;
                QString name = b->accessibleName().isEmpty() ? b->text() : b->accessibleName();
                auto key = "tools/" + group->objectName() + "/" + name;
                auto item = menu->addAction(name);
                item->setCheckable(true);
                item->setChecked(settings.value(key, true).toBool());
                b->setVisible(item->isChecked());
                connect(item, &QAction::toggled, b, [this, b, key](bool on) {
                    settings.setValue(key, on);
                    b->setVisible(on);
                });
            }
        }
        for (auto toolbar : window->findChildren<QToolBar *>())
        {
            if (toolbar->windowTitle().isEmpty())
                continue;
            auto menu = custom->addMenu(toolbar->windowTitle() + " toolbar");
            for (auto tool : toolbar->actions())
            {
                if (tool->isSeparator() || tool->text().isEmpty() || tool == play || tool == back ||
                    tool == forward || tool == cancelRender || tool == arrange)
                    continue;
                auto item = menu->addAction(tool->text());
                auto key = "toolbar/" + toolbar->windowTitle() + "/" + tool->text();
                item->setCheckable(true);
                item->setChecked(settings.value(key, true).toBool());
                tool->setVisible(item->isChecked());
                connect(item, &QAction::toggled, this, [this, tool, key](bool on) {
                    settings.setValue(key, on);
                    tool->setVisible(on);
                });
            }
        }
    }
    QDockWidget *navigation = nullptr;
    QStackedWidget *pages = nullptr;
    void setupNavigation()
    {
        auto rail = new QToolBar(window);
        rail->setObjectName("activities");
        rail->setMovable(false);
        rail->setContextMenuPolicy(Qt::PreventContextMenu);
        window->addToolBar(Qt::LeftToolBarArea, rail);
        navigation = new QDockWidget(window);
        navigation->setObjectName("navigation");
        navigation->setAllowedAreas(Qt::LeftDockWidgetArea);
        navigation->setFeatures(QDockWidget::DockWidgetClosable);
        navigation->setMinimumWidth(230);
        navigation->setMaximumWidth(480);
        pages = new QStackedWidget;
        navigation->setWidget(pages);
        auto explorer = new QWidget;
        auto layout = new QVBoxLayout(explorer);
        layout->setContentsMargins(6, 4, 6, 4);
        auto browse = new QPushButton("Open folder...");
        auto tree = new QTreeView;
        tree->setHeaderHidden(true);
        tree->setIndentation(14);
        tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
        auto files = new QFileSystemModel(tree);
        files->setFilter(QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot);
        files->setNameFilters({"*.mt", "*.mid", "*.midi", "*.gp3", "*.gp4", "*.gp5", "*.gp",
                               "*.gpx", "*.musicxml", "*.xml", "*.mxl", "*.json"});
        files->setNameFilterDisables(false);
        tree->setModel(files);
        for (int i = 1; i < files->columnCount(); ++i)
            tree->hideColumn(i);
        auto folder = [this, files, tree](QString path) {
            if (!QDir(path).exists() || path.isEmpty())
                return;
            settings.setValue("explorerRoot", path);
            tree->setRootIndex(files->setRootPath(path));
            tree->setToolTip(path);
        };
        auto path = settings.value("explorerRoot").toString();
        folder(path.isEmpty() || !QDir(path).exists() ? QDir::homePath() : path);
        connect(browse, &QPushButton::clicked, this, [this, files, folder] {
            folder(QFileDialog::getExistingDirectory(window, "Project folder", files->rootPath()));
        });
        connect(tree, &QTreeView::activated, this, [this, files](const QModelIndex &index) {
            if (!files->isDir(index))
                open(files->filePath(index));
        });
        layout->addWidget(browse);
        layout->addWidget(tree);
        pages->addWidget(explorer);
        pages->addWidget(studio->transcriptionPage);
        auto tools = window->findChild<QDockWidget *>("tools");
        window->removeDockWidget(tools);
        window->addDockWidget(Qt::LeftDockWidgetArea, navigation);
        window->splitDockWidget(navigation, tools, Qt::Horizontal);
        tools->show();
        navigation->hide();
        auto activity = [rail](QString title, ushort symbol) {
            auto button = new QToolButton;
            button->setObjectName(title);
            button->setToolTip(title);
            button->setAccessibleName(title);
            button->setText(QString(QChar(symbol)));
            button->setFixedSize(44, 44);
            rail->addWidget(button);
            return button;
        };
        auto explorerButton = activity("Explorer", 0xe8b7);
        transcribeButton = activity("Transcription", 0xe8d6);
        auto editButton = activity("Editing tools", 0xe70f);
        editButton->setToolTip("Editing tools (F2)");
        editButton->setCheckable(true);
        auto toggleTools = tools->toggleViewAction();
        editButton->setChecked(toggleTools->isChecked());
        connect(toggleTools, &QAction::toggled, editButton, &QToolButton::setChecked);
        connect(editButton, &QToolButton::clicked, this, [this, tools, editButton] {
            if (tools->isFloating() || window->dockWidgetArea(tools) != Qt::LeftDockWidgetArea)
            {
                tools->setFloating(false);
                window->splitDockWidget(navigation, tools, Qt::Horizontal);
                tools->show();
                tools->raise();
                editButton->setChecked(true);
                return;
            }
            tools->toggleViewAction()->trigger();
        });
        for (auto button : {explorerButton, transcribeButton})
        {
            int index = button == explorerButton ? 0 : 1;
            button->setCheckable(true);
            connect(button, &QToolButton::clicked, this, [this, index, button, explorerButton] {
                if (navigation->isVisible() && pages->currentIndex() == index)
                {
                    navigation->hide();
                    return;
                }
                pages->setCurrentIndex(index);
                navigation->setWindowTitle(button->accessibleName());
                explorerButton->setChecked(index == 0);
                transcribeButton->setChecked(index == 1);
                navigation->show();
                navigation->raise();
            });
            connect(navigation, &QDockWidget::visibilityChanged, button, [this, index, button](bool visible) {
                button->setChecked(visible && pages->currentIndex() == index);
            });
        }
        auto spacer = new QWidget;
        spacer->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
        rail->addWidget(spacer);
        auto preferences = activity("Settings", 0xe713);
        connect(preferences, &QToolButton::clicked, this, [this, preferences] {
            viewMenu->popup(preferences->mapToGlobal(preferences->rect().topRight()));
        });
        pages->setCurrentIndex(settings.value("activity", 0).toInt());
        navigation->setWindowTitle(pages->currentIndex() == 0 ? "Explorer" : "Transcription");
    }
    void setupToolbars(QToolBar *midiBar)
    {
        auto bar = window->addToolBar("Transport");
        bar->setObjectName("transport");
        bar->setMovable(true);
        bar->addWidget(new QLabel("  <b>MT</b>   "));
        bar->addSeparator();
        bar->setIconSize(QSize(17, 17));
        rewindAction = bar->addAction("Start", &transport, &Transport::rewind);

        bar->addAction(play);
        soundAction = bar->addWidget(sound);
        stopAction = bar->addAction("Stop", &transport, &Transport::stop);
        auto loop = bar->addAction("Loop");
        loop->setShortcut(QKeySequence("F9"));
        loop->setCheckable(true);
        connect(loop, &QAction::toggled, this, [this](bool b) { transport.loop = b; });
        auto click = bar->addAction("Metronome");
        click->setCheckable(true);
        click->setToolTip("Toggle metronome click");
        connect(click, &QAction::toggled, this, [this](bool enabled) { transport.metronome.enabled = enabled; });
        tempo->setObjectName("transportTempo");
        tempo->setRange(1, 999);
        tempo->setSuffix(" bpm");
        tempo->setKeyboardTracking(false);
        bar->addWidget(tempo);
        connect(tempo, &QSpinBox::valueChanged, this,
                [this](int value) { d.change([&] { d.score.bpm = value; }); });
        bar->addSeparator();
        bar->addAction(back);
        bar->addAction(forward);
        bar->addAction("Save", this, [this] { save(); });

        bar->addSeparator();
        auto palette = new QDockWidget("Editing tools", window);
        palette->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
        palette->setObjectName("tools");
        palette->setMinimumWidth(166);
        palette->setMaximumWidth(230);
        window->addDockWidget(Qt::LeftDockWidgetArea, palette);
        window->setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
        palette->toggleViewAction()->setShortcut(QKeySequence("F2"));
        viewMenu->addAction(palette->toggleViewAction());
        bar->addAction(palette->toggleViewAction());
        bar->addAction(fretAction);
        auto layoutSwitch = bar->addAction("Page");
        layoutSwitch->setCheckable(true);
        layoutSwitch->setChecked(view.page);
        layoutSwitch->setToolTip("Page layout / linear layout (Ctrl+Shift+P)");
        auto showMidi = bar->addAction("MIDI");
        showMidi->setCheckable(true);
        showMidi->setChecked(true);
        connect(showMidi, &QAction::triggered, this, [this](bool show) {
            if (mode == 1)
                tabs->setTabVisible(tabs->indexOf(midi), show);
            else
                dock->setVisible(show);
        });
        connect(dock, &QDockWidget::visibilityChanged, this, [this, showMidi](bool visible) {
            if (mode != 1)
                showMidi->setChecked(visible);
        });
        connect(tabs, &QTabWidget::currentChanged, this, [this, showMidi](int index) {
            if (mode == 1)
                showMidi->setChecked(tabs->widget(index) == midi || tabs->isTabVisible(tabs->indexOf(midi)));
        });
        auto scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        auto panel = new QWidget;
        panel->setObjectName("palette");
        scroll->setWidget(panel);
        palette->setWidget(scroll);
        auto column = paletteLayout = new QVBoxLayout(panel);
        column->setContentsMargins(5, 2, 5, 6);
        column->setSpacing(3);
        auto section = [this, column](QString title) {
            auto group = new QWidget;
            group->setObjectName(title);
            groups.append(group);
            column->addWidget(group);
            auto box = new QVBoxLayout(group);
            box->setContentsMargins(1, 0, 1, 3);
            box->setSpacing(1);
            auto heading = new QPushButton;
            heading->setObjectName("section");
            heading->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            heading->setAccessibleName(title);
            heading->setCheckable(true);
            box->addWidget(heading);
            auto body = new QWidget;
            box->addWidget(body);
            auto grid = new QGridLayout(body);
            grid->setContentsMargins(0, 0, 0, 0);
            grid->setSpacing(1);
            auto key = "collapsed/" + title;
            auto update = [heading, body, title](bool collapsed) {
                heading->setText((collapsed ? "›  " : "⌄  ") + title.toUpper());
                body->setVisible(!collapsed);
            };
            heading->setChecked(settings.value(key, false).toBool());
            update(heading->isChecked());
            connect(heading, &QPushButton::toggled, body, [this, key, update](bool collapsed) {
                settings.setValue(key, collapsed);
                update(collapsed);
            });
            return grid;
        };
        auto button = [](QGridLayout *grid, int row, int col, QString name, int span = 1) {
            auto b = new QPushButton(name);
            b->setFocusPolicy(Qt::NoFocus);
            b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
            b->setFixedHeight(24);
            b->setToolTip(name);
            grid->addWidget(b, row, col, 1, span);
            return b;
        };
        auto edit = section("Edit");
        voices->addItems({"Voice 1", "Voice 2", "Voice 3", "Voice 4"});
        edit->addWidget(voices, 0, 0);
        connect(voices, &QComboBox::activated, this, [this](int i) {
            d.voice = i + 1;
            d.editNotes([this](Note &n) { n.voice = d.voice; });
            staff->setFocus();
        });
        connect(button(edit, 0, 1, "Delete"), &QPushButton::clicked, this, [this] { d.erase(); });
        connect(button(edit, 1, 0, "Lock fret"), &QPushButton::clicked, this, [this] {
            d.editNotes([](Note &n) {
                if (n.string >= 0)
                    n.locked = !n.locked;
            });
        });
        connect(button(edit, 1, 1, "Auto TAB"), &QPushButton::clicked, this,
                [this] { regenerateTab(); });
        editSpan->setObjectName("editMaxFretSpan");
        editSpan->setToolTip("Highest minus lowest held fret, excluding open strings. Click Auto TAB to apply.");
        auto spanLabel = new QLabel("Max fret span");
        spanLabel->setBuddy(editSpan);
        edit->addWidget(spanLabel, 2, 0);
        edit->addWidget(editSpan, 2, 1);
        fretMode->setObjectName("fretEngine");
        fretMode->setToolTip("MIDI2Tab preserves pitches and leaves unplayable notes unassigned. Original TAB is protected.");
        edit->addWidget(fretMode, 3, 0, 1, 2);
        auto alternative = button(edit, 4, 0, "Alternative fingerings", 2);
        alternative->setToolTip("Preview MIDI2Tab alternatives for the selected notes.");
        connect(alternative, &QPushButton::clicked, this, [this] { previewFingerings(); });
        auto composition = section("Composition");
        connect(button(composition, 0, 0, "Meter / repeats"), &QPushButton::clicked, this,
                [this] { barSettings(); });
        connect(button(composition, 0, 1, "+ Bar"), &QPushButton::clicked, this,
                [this] { d.change([this] { d.score.appendBar(); }); });

        auto rhythm = section("Duration");
        auto durations = new QButtonGroup(this);
        QStringList names{"Whole", "Half", "Quarter", "Eighth", "16th", "32nd", "64th"};
        const int fontId = QFontDatabase::addApplicationFont(":/Leland.otf");
        QFont music(QFontDatabase::applicationFontFamilies(fontId).value(0, "Leland"));
        music.setPixelSize(26);
        for (int i = 0; i < names.size(); ++i)
        {
            auto b = button(rhythm, i / 4, i % 4, QString());
            b->setCheckable(true);
            b->setToolTip(names[i] + " note");
            b->setAccessibleName(names[i] + " note");
            durations->addButton(b, i);
            QIcon icon;
            for (auto state : {QIcon::Off, QIcon::On})
            {
                QPixmap image(60, 54);
                image.fill(Qt::transparent);
                QPainter painter(&image);
                painter.scale(2, 2);
                painter.setFont(music);
                painter.setPen(state == QIcon::On ? QColor("#191d21") : QColor("#f1eee6"));
                QString glyph = QChar(i == 0 ? 0xe1d2 : 0xe1d3 + (i - 1) * 2);
                painter.drawText(QPointF((30 - painter.fontMetrics().horizontalAdvance(glyph)) / 2., i ? 23 : 14),
                                 glyph);
                painter.end();
                icon.addPixmap(image, QIcon::Normal, state);
            }
            QIcon darkIcon(icon.pixmap(60, 54, QIcon::Normal, QIcon::Off));
            b->setProperty("darkIcon", darkIcon);
            QIcon lightIcon;
            for (auto state : {QIcon::Off, QIcon::On})
                lightIcon.addPixmap(icon.pixmap(60, 54, QIcon::Normal, QIcon::On), QIcon::Normal, state);
            b->setProperty("lightIcon", lightIcon);
            b->setIcon(darkIcon);
            b->setToolTip(b->accessibleName());
        }
        durations->button(2)->setChecked(true);
        connect(button(rhythm, 1, 3, "Rest"), &QPushButton::clicked, this, [this] { d.erase(true); });
        auto dot = button(rhythm, 2, 0, "Dotted", 2);
        auto triplet = button(rhythm, 2, 2, "Triplet", 2);
        auto tuplets = new QComboBox;
        tuplets->setAccessibleName("Tuplet ratio");
        tuplets->addItem("Other tuplets", 0);
        for (int count : tupletCounts)
            if (count != 3)
                tuplets->addItem(QString("%1 in %2").arg(count).arg(count <= 7 ? 4 : 8), count);
        rhythm->addWidget(tuplets, 3, 0, 1, 4);
        dot->setCheckable(true);
        triplet->setCheckable(true);
        auto duration = [this, durations, dot, triplet, tuplets] {
            int ticks = 1920 >> durations->checkedId();
            d.tuplet = triplet->isChecked() ? 3 : tuplets->currentData().toInt();
            d.length = dot->isChecked() ? ticks * 3 / 2 : ticks;
            d.editNotes(
                [this](Note &n) {
                    n.length = d.entryLength(n.tick);
                    n.tuplet = d.tuplet;
                    n.gate = qMax(1 - n.length, n.gate);
                },
                true);
            staff->setFocus();
        };
        connect(durations, &QButtonGroup::idClicked, this, duration);
        for (auto modifier : {dot, triplet})
            connect(modifier, &QPushButton::clicked, this, [=] {
                (modifier == dot ? triplet : dot)->setChecked(false);
                tuplets->setCurrentIndex(0);
                duration();
            });
        connect(tuplets, &QComboBox::activated, this, [=] {
            dot->setChecked(false);
            triplet->setChecked(false);
            duration();
        });
        auto bind = [this](QString keys, auto fn) {
            auto shortcut = new QShortcut(QKeySequence(keys), staff);
            shortcut->setContext(Qt::WidgetShortcut);
            connect(shortcut, &QShortcut::activated, staff, fn);
        };
        for (QString key : QStringList{"+", "=", "Shift++", "-", "_", "Shift+_"})
        {
            int direction = key.endsWith('-') || key.endsWith('_') ? -1 : 1;
            bind(key, [durations, direction] {
                int id = durations->checkedId() + direction;
                if (durations->button(id))
                    durations->button(id)->click();
            });
        }
        bind(".", [dot] { dot->click(); });
        bind("Ctrl+.", [=, this] {
            int ticks = 1920 >> durations->checkedId();
            triplet->setChecked(false);
            tuplets->setCurrentIndex(0);
            dot->setChecked(false);
            d.tuplet = 0;
            d.length = d.length == ticks * 7 / 4 ? ticks : ticks * 7 / 4;
            d.editNotes([this](Note &n) {
                n.length = d.length;
                n.tuplet = 0;
                n.gate = qMax(1 - n.length, n.gate);
            }, true);
        });
        for (QString key : QStringList{"Shift+/", "?", "Shift+?"})
            bind(key, [triplet] { triplet->click(); });
        bind("Ctrl+Tab", [this] { tabs->setCurrentIndex((tabs->currentIndex() + 1) % tabs->count()); });
        bind("Ctrl+Shift+Tab", [this] {
            tabs->setCurrentIndex((tabs->currentIndex() + tabs->count() - 1) % tabs->count());
        });
        bind("Ctrl+T", [this] { barSettings(); });
        bind("Ctrl+G", [this] {
            bool ok = false;
            int bar = QInputDialog::getInt(window, "Go to", "Bar", d.score.barAt(d.tick) + 1,
                                           1, d.score.bars.size(), 1, &ok);
            if (ok)
            {
                d.locate(d.score.boundaries[bar - 1], d.tab ? d.string : d.pitch, d.tab);
                staff->focusNote();
            }
        });
        for (int step : {-1, 1})
            bind(step < 0 ? "Ctrl+Up" : "Ctrl+Down", [this, step] {
                int index = d.part + step;
                if (index >= 0 && index < d.score.tracks.size())
                {
                    int tick = d.tick;
                    trackTabs->setCurrentIndex(index);
                    d.locate(tick, d.tab ? d.string : d.pitch, d.tab);
                    staff->focusNote();
                }
            });

        auto dynamics = section("Dynamics");
        QStringList levels{"ppp", "pp", "p", "mp", "mf", "f", "ff", "fff"};
        for (int i = 0; i < levels.size(); ++i)
        {
            auto b = button(dynamics, i / 4, i % 4, levels[i]);
            int velocity = qMin(127, (i + 1) * 16);
            b->setToolTip(QString("Velocity %1").arg(velocity));
            connect(b, &QPushButton::clicked, this, [this, velocity] {
                d.velocity = velocity;
                d.editNotes([velocity](Note &n) { n.velocity = velocity; });
            });
            b->setCheckable(true);
            auto update = [this, b, velocity] {
                int current = d.velocity;
                if (d.selection.size() == 1)
                    if (auto note = d.track().find(*d.selection.begin()))
                        current = note->velocity;
                b->setChecked(current == velocity);
            };
            connect(&d, &Document::changed, b, update);
            connect(&d, &Document::moved, b, update);
            connect(b, &QPushButton::clicked, this, [this] { emit d.moved(); });
            update();
        }
        auto effects = section("Effects");
        QStringList namesFx{
            "Hammer-on",        "Pull-off",           "Slide",    "Bend",    "Vibrato",   "Staccato",
            "Palm mute",        "Harmonic",           "Let ring", "Clear",   "Dead note", "Ghost note",
            "Accent",           "Heavy accent",       "Trill",    "Tapping", "Slap",      "Pop",
            "Natural harmonic", "Artificial harmonic", "Tremolo bar", "Tremolo picking", "Grace note", "Fade in"};
        auto effectGroup = new QButtonGroup(this);
        effectGroup->setExclusive(false);
        for (int i = 0; i < namesFx.size(); ++i)
        {
            QString name = namesFx[i];
            const QStringList marks{"H",      "P",    "\u2197", "\u21b1",  "\u223f", "\u2022", "P.M.",
                                    "\u25c7", "L.R.", "\u00d7", "\u00d7N", "( )",    ">",      "^",
                                    "tr",     "T",    "S",      "Pop",     "NH",     "AH", "Bar", "///", "Gr", "<"};
            auto b = button(effects, i / 5, i % 5, marks[i]);
            b->setAccessibleName(name);
            const QStringList keys{"H", "", "S", "Shift+B", "V", "!", "P", "", "I", "", "X", "O",
                                   ";", ":", "N", ")", "$", "", "Y", "Ctrl+Alt+Y", "Ctrl+Alt+V", "", "G", "<"};
            const auto key = keys.at(i);
            if (!key.isEmpty())
            {
                auto apply = [this, name] {
                    d.editNotes([&](Note &n) {
                        QString effect = name;
                        if (name == "Hammer-on")
                        {
                            const Note *next = nullptr;
                            for (const auto &candidate : std::as_const(d.track().notes))
                                if (candidate.string == n.string && candidate.voice == n.voice &&
                                    candidate.tick > n.tick && (!next || candidate.tick < next->tick))
                                    next = &candidate;
                            if (next && next->pitch < n.pitch)
                                effect = "Pull-off";
                        }
                        n.setEffect(effect, !n.hasEffect(effect));
                    });
                };
                bind(key, apply);
                if (key.size() == 1 && QString("!:)$<").contains(key))
                    bind("Shift+" + key, apply);
            }
            b->setToolTip(key.isEmpty() ? name : name + "  " + key);
            connect(b, &QPushButton::clicked, this, [this, name](bool checked) {
                d.editNotes([&](Note &n) { n.setEffect(name, checked); });
            });
            b->setCheckable(name != "Clear");
            effectGroup->addButton(b);
        }
        auto updateEffects = [this, effectGroup] {
            QSet<QString> active;
            if (!d.selection.isEmpty())
                for (const auto &note : std::as_const(d.track().notes))
                    if (d.selection.contains(note.id))
                        for (const auto &effect : note.effects())
                            active.insert(effect);
            for (auto button : effectGroup->buttons())
            {
                button->setEnabled(!d.selection.isEmpty());
                button->setChecked(active.contains(button->accessibleName()));
            }
        };
        connect(&d, &Document::changed, this, updateEffects);
        connect(&d, &Document::moved, this, updateEffects);
        updateEffects();
        auto beat = section("Beat");
        connect(button(beat, 0, 0, "Tie"), &QPushButton::clicked, this,
                [this] { d.editNotes([](Note &n) { n.tie = !n.tie; }); });
        bind("L", [this] { d.editNotes([](Note &n) { n.tie = !n.tie; }); });
        auto chord = button(beat, 0, 1, "Chord");
        bind("A", [chord] { chord->click(); });
        connect(chord, &QPushButton::clicked, this, [this] {
            bool ok = false;
            auto symbol = QInputDialog::getText(window, "Chord", "Chord symbol", QLineEdit::Normal,
                                                d.score.chords.value(d.tick), &ok);
            if (ok)
                d.change([&] {
                    if (symbol.isEmpty())
                        d.score.chords.remove(d.tick);
                    else
                        d.score.chords[d.tick] = symbol;
                });
        });
        column->addStretch();
        auto strip = new QToolBar("Tracks");
        strip->setObjectName("trackStrip");
        strip->setMovable(true);
        window->addToolBar(Qt::BottomToolBarArea, strip);
        strip->addAction(arrange);
        strip->addAction(cancelRender);
        sound->setMinimumWidth(110);
        sound->setAccessibleName("Arrangement playback");
        connect(sound, &QPushButton::clicked, this, [this] { original->setChecked(!original->isChecked()); });

        strip->addAction("+ Track", this, [this] { instrument(true); });
        strip->addAction(mergeAction);
        strip->addAction("Instrument", this, [this] { instrument(false); });
        mute = strip->addAction("Mute", this, [this] { d.change([this] { d.track().mute = !d.track().mute; }); });
        mute->setCheckable(true);
        strip->addSeparator();
        trackTabs->setObjectName("tracks");
        trackTabs->setExpanding(false);
        trackTabs->setUsesScrollButtons(true);
        trackTabs->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        strip->addWidget(trackTabs);
        connect(trackTabs, &QTabBar::currentChanged, this, &Workspace::chooseTrack);
        connect(trackTabs, &QTabBar::tabCloseRequested, this, &Workspace::removeTrack);
        connect(trackTabs, &QTabBar::tabBarDoubleClicked, this, [this](int index) {
            if (index >= 0)
                instrument(false);
        });
        viewMenu->addAction(strip->toggleViewAction());
        bar->addWidget(new QLabel("   Zoom  "));
        auto zoom = new QSlider(Qt::Horizontal);
        zoom->setRange(45, 320);
        zoom->setValue(view.zoom);
        bind("Ctrl++", [zoom] { zoom->setValue(zoom->value() + 10); });
        bind("Ctrl+Shift++", [zoom] { zoom->setValue(zoom->value() + 10); });
        bind("Ctrl+-", [zoom] { zoom->setValue(zoom->value() - 10); });
        zoom->setFixedWidth(115);
        bar->addWidget(zoom);
        connect(zoom, &QSlider::valueChanged, this, [this](int value) {
            view.zoom = value;
            settings.setValue("zoom", value);
            for (auto c : {staff, roll, lane})
            {
                c->resizeContent();
                c->update();
            }
            staff->focusNote();
        });
        auto draw = midiBar->addAction(Canvas::pencilIcon(), "Draw (B)");
        draw->setCheckable(true);
        draw->setToolTip("Drag from an empty cell to draw one note. Start on a note to erase. Ctrl bypasses Draw.");
        draw->setShortcut(QKeySequence("B"));
        draw->setShortcutContext(Qt::WidgetShortcut);
        draw->setAutoRepeat(false);
        staff->addAction(draw);
        roll->addAction(draw);
        connect(draw, &QAction::toggled, roll, &Canvas::setDrawMode);
        midiBar->addWidget(new QLabel("  Snap  "));
        snapBox->addItems({"1/4", "1/8", "1/16", "1/32", "1/64", "1/8 triplet", "1/16 triplet"});
        snapBox->setCurrentIndex(2);
        midiBar->addWidget(snapBox);
        connect(snapBox, &QComboBox::activated, this, [this](int i) {
            constexpr int steps[]{480, 240, 120, 60, 30, 160, 80};
            d.grid = steps[i];
            roll->update();
        });
        auto free = midiBar->addAction("Free timing");
        free->setCheckable(true);
        connect(free, &QAction::toggled, this, [this](bool value) { d.freeTime = value; });
        auto labels = new QComboBox;
        labels->addItems({"String : fret", "Letter + fret", "Both"});
        labels->setCurrentIndex(view.labels);
        midiBar->addWidget(labels);
        connect(labels, &QComboBox::activated, this, [this](int i) {
            settings.setValue("labels", view.labels = i);
            roll->update();
        });
        auto lanes = new QComboBox;
        lanes->addItems({"Hide lane", "Velocity", "Pitch bend"});
        for (int i = 0; i < 128; ++i)
            lanes->addItem("CC " + QString::number(i));
        lanes->setCurrentIndex(1);
        midiBar->addWidget(lanes);
        connect(lanes, &QComboBox::activated, this, [this](int i) {
            view.lane = i - 3;
            laneArea->setVisible(i);
            lane->update();
        });
        midiBar->addWidget(
            new QLabel("    Double-click to draw    /    Drag edges to resize    /    Ctrl-click to select"));
    }
};
} // namespace

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setStyleSheet(R"(
        QWidget { background:#181818; color:#cccccc; font:9pt 'Segoe UI'; selection-background-color:#264f78; selection-color:white; }
        QLabel, QCheckBox, QToolButton, QStatusBar::item { background:transparent; border:none; }
        QCheckBox::indicator { width:12px; height:12px; }
        QCheckBox::indicator:unchecked { border:1px solid #797979; border-radius:2px; background:#252525; }
        QCheckBox::indicator:unchecked:hover { border-color:#0078d4; }
        QToolBar, QMenuBar, QStatusBar { padding:3px; spacing:3px; border:none; border-bottom:1px solid #2b2b2b; }
        QToolBar#activities { padding:0; border-right:1px solid #2b2b2b; }
        QToolBar#activities QToolButton { font:20px 'Segoe MDL2 Assets'; color:#9d9d9d; border-left:2px solid transparent; padding:0; }
        QToolBar#activities QToolButton:checked { border-left-color:#0078d4; color:#58adff; background:#1f1f1f; }
        QToolBar::separator { background:#383838; width:1px; margin:4px; }
        QMainWindow::separator { width:1px; height:1px; border:2px solid #181818; background:#2b2b2b; }
        QMainWindow::separator:hover { background:#0078d4; border-color:#0078d4; }
        QDockWidget::title { padding:7px 9px; color:#cccccc; font-weight:600; border-bottom:1px solid #2b2b2b; }
        QTabWidget::pane, QTreeView, QGroupBox, QPlainTextEdit#conversation { border:none; }
        QTabBar::tab { padding:5px 12px; color:#9d9d9d; border-top:2px solid transparent; }
        QTabBar::tab:selected { background:#1f1f1f; color:#cccccc; border-top-color:#0078d4; }
        QGroupBox { margin-top:16px; }
        QGroupBox::title { subcontrol-origin:margin; left:3px; }
        QComboBox, QSpinBox, QLineEdit, QPlainTextEdit, QTextEdit, QListView, QMenu {
            background:#252525; border:1px solid #383838; padding:3px 5px;
        }
        QComboBox, QAbstractSpinBox {
            background:#1b1b1b; border:1px solid #333333; border-radius:5px;
            padding:4px 23px 4px 7px; color:#cccccc;
        }
        QComboBox QLineEdit, QAbstractSpinBox QLineEdit { background:transparent; border:none; padding:0; }
        QAbstractSpinBox::up-button, QAbstractSpinBox::down-button, QComboBox::drop-down {
            subcontrol-origin:padding; width:21px; border:none; background:transparent;
        }
        QAbstractSpinBox::up-button { subcontrol-position:top right; }
        QAbstractSpinBox::down-button { subcontrol-position:bottom right; }
        QComboBox::drop-down { subcontrol-position:center right; }
        QAbstractSpinBox::up-arrow { image:url(:/chevron-up.svg); width:11px; height:9px; }
        QAbstractSpinBox::down-arrow, QComboBox::down-arrow {
            image:url(:/chevron-down.svg); width:11px; height:9px;
        }
        QAbstractSpinBox::up-button:hover, QAbstractSpinBox::down-button:hover, QComboBox::drop-down:hover {
            background:#303030; border-radius:4px;
        }
        QAbstractSpinBox:disabled, QComboBox:disabled { color:#777777; }
        QLineEdit:focus, QAbstractSpinBox:focus, QComboBox:focus, QPlainTextEdit:focus { border-color:#0078d4; }
        QPlainTextEdit#conversation { background:#181818; }
        QPushButton, QToolButton { padding:4px 6px; border:none; border-radius:2px; }
        QPushButton { background:#303030; }
        QWidget#palette QPushButton { background:transparent; padding:1px 3px; }
        QWidget#palette QPushButton#section { text-align:left; font:600 8pt 'Segoe UI'; padding:5px 2px; border-top:1px solid #2b2b2b; background:transparent; color:#cccccc; }
        QWidget#palette QPushButton#section:hover { background:#353535; }
        QToolBar#transport QToolButton:checked { color:#58adff; background:transparent; border-bottom:1px solid #0078d4; }
        QLabel#section { font-weight:600; padding:3px 0; }
        QMenu::item { padding:5px 18px; }
        QPushButton:hover, QWidget#palette QPushButton:hover, QToolButton:hover, QMenuBar::item:selected,
        QTabBar::tab:hover, QTreeView::item:hover { background:#353535; }
        QPushButton:checked, QWidget#palette QPushButton:checked, QToolButton:checked { background:#264f78; color:white; }
        QPushButton#send:enabled, QPushButton#createScore:enabled, QPushButton#applyScore:enabled, QMenu::item:selected { background:#0078d4; color:white; }
        QPushButton:disabled, QToolButton:disabled, QMenu::item:disabled { color:#797979; }
        QScrollBar { background:#1f1f1f; border:none; }
        QScrollBar:vertical { width:11px; }
        QScrollBar:horizontal { height:11px; }
        QScrollBar::handle { background:#505050; min-width:20px; min-height:24px; }
        QScrollBar::add-line, QScrollBar::sub-line { width:0; height:0; }
        QScrollBar::add-page, QScrollBar::sub-page { background:transparent; }
    )");
    new Workspace(this);
}
