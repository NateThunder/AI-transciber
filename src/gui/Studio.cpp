#include "Studio.h"
#include "Tuning.h"

namespace mt
{
namespace
{
bool running(const QProcess &process)
{
    return process.state() != QProcess::NotRunning;
}

void terminateTree(QProcess &process)
{
    if (!running(process))
        return;
    if (process.processId() > 0)
        QProcess::execute("taskkill.exe", {"/PID", QString::number(process.processId()), "/T", "/F"});
    if (running(process))
        process.kill();
    process.waitForFinished(2500);
}

QString findCodex()
{
    auto executable = QStandardPaths::findExecutable("codex.exe");
    if (!executable.isEmpty())
        return executable;
    QDir extensions(QDir::homePath() + "/.vscode/extensions");
    for (const auto &name : extensions.entryList({"openai.chatgpt-*"}, QDir::Dirs, QDir::Time))
    {
        QString path = extensions.filePath(name + "/bin/windows-x86_64/codex.exe");
        if (QFileInfo::exists(path))
            return path;
    }
    return {};
}

QWidget *line(QWidget *a, QWidget *b)
{
    auto row = new QWidget;
    auto layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(a, 1);
    layout->addWidget(b);
    return row;
}
} // namespace

static QString bandPython(const QString &folder)
{
    const auto base = folder + "/.runtime/full-band/";
    const auto embedded = base + "python.exe";
    return QFileInfo::exists(embedded) ? embedded : base + "Scripts/python.exe";
}
Studio::Studio(Document &document, QMainWindow *parent) : QDockWidget("Assistant", parent), doc(document)
{
    setObjectName("studio");
    setAllowedAreas(Qt::RightDockWidgetArea | Qt::LeftDockWidgetArea);
    setMinimumWidth(285);
    setMaximumWidth(560);
    root = settings.value("sheetRoot", "E:/Codex/SheetSage2/outputs/SheetSage2").toString();
    chatProgram = findCodex();
    setWidget(chat());
    transcriptionPage = transcriber();
    for (auto page : {widget(), transcriptionPage})
    {
        for (auto field : page->findChildren<QLineEdit *>())
            field->installEventFilter(this);
        for (auto field : page->findChildren<QPlainTextEdit *>())
            field->installEventFilter(this);
    }
    parent->addDockWidget(Qt::RightDockWidgetArea, this);
    parent->setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);
    parent->resizeDocks({this}, {315}, Qt::Horizontal);
}

bool Studio::eventFilter(QObject *object, QEvent *event)
{
    // Keep score shortcuts (Space, R, Delete, etc.) out of text entry.
    if (event->type() == QEvent::ShortcutOverride)
    {
        event->accept();
        return true;
    }
    if (object == source && (event->type() == QEvent::DragEnter || event->type() == QEvent::Drop))
    {
        auto e = static_cast<QDropEvent *>(event);
        auto urls = e->mimeData()->urls();
        if (urls.size() == 1 && urls.first().isLocalFile())
        {
            e->acceptProposedAction();
            if (event->type() == QEvent::Drop)
                source->setText(urls.first().toLocalFile());
            return true;
        }
    }
    return QDockWidget::eventFilter(object, event);
}

Studio::~Studio()
{
    worker.disconnect(this);
    assistant.disconnect(this);
    terminateTree(worker);
    terminateTree(assistant);
}
bool Studio::confirmClose()
{
    if (!running(worker) && !running(assistant))
        return true;
    return QMessageBox::question(this, "Studio", "Cancel running Studio tasks and close MT?",
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes;
}

void Studio::chooseAudio()
{
    auto path = QFileDialog::getOpenFileName(this, "Choose audio", {},
                                             "Audio (*.wav *.mp3 *.flac *.m4a *.aac *.ogg *.opus)");
    if (!path.isEmpty())
        source->setText(path);
}

QWidget *Studio::transcriber()
{
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    layout->setContentsMargins(8, 8, 8, 8);
    auto scroll = new QScrollArea;
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setWidget(form);
    layout->addWidget(scroll, 1);
    auto controls = new QVBoxLayout(form);
    controls->setContentsMargins(2, 0, 5, 4);
    auto heading = [&](QString text) {
        auto label = new QLabel(text);
        label->setObjectName("section");
        controls->addWidget(label);
    };
    heading("SheetSage2 Music Transcriber");
    source->setObjectName("sheetSource");
    source->setAcceptDrops(true);
    source->setPlaceholderText("Drop audio or paste a YouTube URL");
    controls->addWidget(source);
    auto audio = new QPushButton("Audio file...");
    auto notation = new QPushButton("Notation folder...");
    controls->addWidget(line(audio, notation));
    connect(audio, &QPushButton::clicked, this, &Studio::chooseAudio);
    connect(notation, &QPushButton::clicked, this, [this] {
        auto path = QFileDialog::getExistingDirectory(this, "Choose notation containing song_melody.mid",
                                                      root + "/LocalScore/results");
        if (!path.isEmpty())
            source->setText(path);
    });
    heading("Create");
    lead->setChecked(true);
    combined->setObjectName("combinedGuitar");
    combined->setToolTip("Create editable TAB. Choose the recording type after selecting this option.");
    for (auto box : {lead, band, combined})
        controls->addWidget(box);
    recording->setObjectName("guitarRecording");
    recording->addItem("Solo guitar", "combined");
    recording->addItem("Voice to guitar", "voice");
    recording->setItemData(recording->findData("voice"),
                           "Map pitched speech or singing to guitar TAB. Accompanying instruments can also appear.",
                           Qt::ToolTipRole);
    recording->addItem("Guitar in a mix", "guitar");
    recording->addItem("Bass", "bass");
    recording->addItem("Custom TAB", "tab");
    recording->setAccessibleName("Recording type");
    controls->addWidget(recording);
    recording->hide();
    connect(combined, &QCheckBox::toggled, recording, &QWidget::setVisible);
    auto more = new QCheckBox("More settings");
    more->setObjectName("guitarMore");
    controls->addWidget(more);
    more->hide();
    auto options = [&](QString title, QCheckBox *enabled = nullptr) {
        auto group = new QGroupBox(title);
        controls->addWidget(group);
        if (enabled)
        {
            group->hide();
            connect(enabled, &QCheckBox::toggled, group, &QWidget::setVisible);
        }
        auto fields = new QFormLayout(group);
        fields->setContentsMargins(6, 12, 6, 6);
        fields->setRowWrapPolicy(QFormLayout::WrapLongRows);
        fields->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        return fields;
    };
    auto choose = [this](QFormLayout *fields, QString title, QString key, QStringList names,
                         QStringList values = {}) {
        auto box = new QComboBox;
        for (int i = 0; i < names.size(); ++i)
            box->addItem(names[i], values.value(i, names[i]));
        fields->addRow(title, box);
        choices[key] = box;
        return box;
    };
    auto g = options("Guitar export");
    choose(g, "Recording", "recording-type", {"Full song", "Isolated guitar"}, {"full", "isolated"});
    choose(g, "Format", "guitar-format", {"Both", "Guitar Pro 5", "MuseScore"}, {"both", "gp5", "mscz"});
    g->addRow(rhythm);
    auto t = options("TAB settings");
    auto input = choose(t, "Input", "tab-input", {"Solo guitar", "Solo bass", "Full mix"},
                        {"solo-guitar", "solo-bass", "mixed"});
    auto target = choose(t, "Instrument", "tab-instrument", {"guitar", "bass"});
    tuning->setEditable(true);
    tuning->setInsertPolicy(QComboBox::NoInsert);
    refreshTunings();
    t->addRow("Tuning", tuning);
    connect(input, &QComboBox::activated, this, [target](int i) {
        if (i < 2)
            target->setCurrentIndex(i);
    });
    connect(target, &QComboBox::currentIndexChanged, this, [this] {
        tuning->clear();
        refreshTunings();
    });
    capo->setRange(0, 24);
    frets->setRange(12, 36);
    frets->setValue(24);
    auto useTrack = new QPushButton("Use track tuning");
    t->addRow(useTrack);
    connect(useTrack, &QPushButton::clicked, this, [this, target] {
        const auto &track = doc.track();
        target->setCurrentIndex(track.bass ? 1 : 0);
        QVector<int> pitches;
        for (int s = 0; s < track.strings(); ++s)
            pitches << track.openPitch(s) - track.capo;
        tuning->setEditText(pitchList(pitches));
        capo->setValue(track.capo);
        frets->setValue(track.high);
    });
    t->addRow("Capo", capo);
    t->addRow("Frets", frets);
    span->setRange(0, 36);
    span->setValue(settings.value("tabMaxSpan", 5).toInt());
    span->setToolTip("Highest minus lowest held fret, excluding open strings. Generated TAB may shift "
                     "notes by an octave or omit notes to fit, even in exact mode.");
    connect(span, &QSpinBox::valueChanged, this, [this](int value) { settings.setValue("tabMaxSpan", value); });
    t->addRow("Max fret span", span);
    fretMode->addItems({"Open Fret (Vulkan)", "Open Fret (CPU)", "Built-in", "MIDI2Tab"});
    fretMode->setCurrentIndex(qBound(0, settings.value("fretModeV2", 3).toInt(), 3));
    connect(fretMode, &QComboBox::currentIndexChanged, this, [this](int i) { settings.setValue("fretModeV2", i); });
    t->addRow("Fingering", fretMode);
    choose(t, "Difficulty", "tab-difficulty", {"intermediate", "beginner", "advanced", "custom"});
    choose(t, "Position", "tab-position", {"auto", "low", "middle", "high"});
    choose(t, "Arrangement", "tab-arrangement", {"exact", "playable"});
    choose(t, "Quality", "tab-quality", {"balanced", "quick", "high"});
    t->addRow(techniques);
    t->addRow(clean);
    auto refreshGuitar = [this, more, g, t] {
        const auto mode = recording->currentData().toString();
        const bool enabled = combined->isChecked();
        more->setVisible(enabled && mode != "combined" && mode != "voice");
        const bool details = enabled && more->isChecked();
        g->parentWidget()->setVisible(details && mode == "guitar");
        t->parentWidget()->setVisible(details && (mode == "bass" || mode == "tab"));
    };
    connect(recording, &QComboBox::currentIndexChanged, this, [=, this] {
        const auto mode = recording->currentData().toString();
        more->setChecked(mode == "tab");
        if (mode == "tab" || mode == "bass")
        {
            const int instrument = mode == "bass" ? 1 : 0;
            input->setCurrentIndex(instrument);
            target->setCurrentIndex(instrument);
        }
        refreshGuitar();
    });
    connect(combined, &QCheckBox::toggled, this, refreshGuitar);
    connect(more, &QCheckBox::toggled, this, refreshGuitar);
    refreshGuitar();
    controls->addWidget(preview);
    auto advanced = new QCheckBox("Score settings");
    controls->addWidget(advanced);
    auto a = options("Notation", advanced);
    tempo->setRange(0, 400);
    tempo->setSpecialValueText("Auto");
    a->addRow("Tempo", tempo);
    choose(a, "Register", "shift", {"Tenor sax", "Tenor, lower octave", "Concert pitch"}, {"14", "2", "0"});
    choose(a, "Chords", "labels", {"Names", "Numbers", "Both together"}, {"names", "numbers", "alongside"});
    choose(a, "Key", "key-scopes", {"changes", "first"});
    choose(a, "Minor", "minor-bases", {"relative", "tonic"});
    choose(a, "Chromatic", "chromatics", {"flat", "decimal"});
    choose(a, "Slash order", "slash-orders", {"standard", "southpaw"});
    heading("Save results to");
    destination->setObjectName("sheetDestination");
    destination->setText(settings.value("sheetDestination", root + "/LocalScore/results").toString());
    auto browse = new QPushButton("Browse");
    controls->addWidget(line(destination, browse));
    connect(browse, &QPushButton::clicked, this, [this] {
        auto path = QFileDialog::getExistingDirectory(this, "Results folder", destination->text());
        if (!path.isEmpty())
            destination->setText(path);
    });
    auto setup = new QPushButton("Locate SheetSage2...");
    controls->addWidget(setup);
    connect(setup, &QPushButton::clicked, this, &Studio::locate);
    controls->addStretch();
    start->setObjectName("createScore");
    layout->addWidget(line(start, cancel));
    progress->setFixedHeight(6);
    progress->setTextVisible(false);
    layout->addWidget(progress);
    status->setObjectName("sheetStatus");
    status->setWordWrap(true);
    status->setTextFormat(Qt::PlainText);
    status->setText(QFileInfo::exists(root + "/LocalScore/backend.py") ? "Ready"
                                                                       : "Locate your SheetSage2 installation.");
    layout->addWidget(status);
    results->setObjectName("sheetResults");
    results->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    layout->addWidget(results);
    layout->addWidget(line(open, folder));
    log->setReadOnly(true);
    log->setMaximumBlockCount(300);
    log->setFixedHeight(95);
    log->hide();
    auto details = new QCheckBox("Processing log");
    layout->addWidget(details);
    layout->addWidget(log);
    connect(details, &QCheckBox::toggled, log, &QWidget::setVisible);
    setBusy(false);
    connect(open, &QPushButton::clicked, this, [this] { emit openScore(results->currentData().toString(), selectedSpan()); });
    connect(folder, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(job)); });
    connect(start, &QPushButton::clicked, this, &Studio::run);
    connect(cancel, &QPushButton::clicked, this, [this] {
        cancelling = true;
        terminateTree(worker);
    });
    connect(&worker, &QProcess::readyReadStandardOutput, this, [this] { readOutput(); });
    connect(&worker, &QProcess::readyReadStandardError, this,
            [this] { log->appendPlainText(QString::fromUtf8(worker.readAllStandardError()).trimmed()); });
    connect(&worker, &QProcess::finished, this, [this](int code, QProcess::ExitStatus exitStatus) {
        finish(exitStatus == QProcess::NormalExit ? code : 1);
    });
    connect(&worker, &QProcess::errorOccurred, this, [this](auto error) {
        if (error == QProcess::FailedToStart)
        {
            status->setText(worker.errorString());
            setBusy(false);
        }
    });
    return page;
}

void Studio::locate()
{
    auto dir =
        QFileDialog::getExistingDirectory(this, "Select the folder containing LocalScore and .runtime", root);
    if (dir.isEmpty())
        return;
    if (!QFileInfo::exists(dir + "/LocalScore/backend.py") ||
        !QFileInfo::exists(bandPython(dir)))
    {
        status->setText("Select a SheetSage2 folder with LocalScore/backend.py and its Python runtime.");
        return;
    }
    if (destination->text() == root + "/LocalScore/results")
        destination->setText(dir + "/LocalScore/results");
    settings.setValue("sheetRoot", root = dir);
    status->setText("Ready");
}
void Studio::refreshTunings()
{
    bool bass = choices.value("tab-instrument")->currentIndex() == 1;
    for (const auto &preset : presets())
    {
        QString pitches = pitchList(preset.pitches);
        QString title = preset.name + "  /  " + pitches;
        if (preset.bass == bass && tuning->findText(title) < 0)
            tuning->addItem(title, pitches);
    }
}

void Studio::setBusy(bool value)
{
    start->setEnabled(!value);
    form->setEnabled(!value);
    cancel->setEnabled(value);
    open->setEnabled(!value && results->count() > 0);
    folder->setEnabled(!value && QDir(job).exists() && !job.isEmpty());
    results->setVisible(results->count() > 0);
}
void Studio::run()
{
    if (running(worker))
        return;
    auto path = source->text().trimmed();
    QUrl url(path);
    bool youtube = url.scheme() == "https" || url.scheme() == "http";
    if (youtube)
    {
        QString host = url.host().toLower();
        QString id;
        if (host == "youtu.be")
            id = url.path().mid(1);
        else if (QStringList{"youtube.com", "www.youtube.com", "music.youtube.com", "m.youtube.com"}.contains(
                     host))
        {
            if (url.path() == "/watch")
                id = QUrlQuery(url).queryItemValue("v");
            else if (QRegularExpression("^/(shorts|live|embed)/").match(url.path()).hasMatch())
                id = url.path().section('/', 2, 2);
        }
        if (!QRegularExpression("^[a-zA-Z0-9_-]{11}$").match(id).hasMatch())
            return status->setText("Enter a YouTube video link.");
        path = "https://www.youtube.com/watch?v=" + id;
    }
    else if (path.isEmpty() || !QFileInfo::exists(path))
        return status->setText("Select audio, a notation folder or a YouTube video.");
    if (!QFileInfo::exists(bandPython(root)) ||
        !QFileInfo::exists(root + "/LocalScore/backend.py"))
        return status->setText("Locate the SheetSage2 installation first.");
    const auto mode = combined->isChecked() ? recording->currentData().toString() : QString();
    const bool customTab = mode == "tab" || mode == "bass";
    const bool combinedTab = mode == "combined" || mode == "voice";
    if (!youtube && QFileInfo(path).isDir() && (band->isChecked() || mode == "guitar" || combinedTab))
        return status->setText("Choose an audio recording, or use Custom TAB for a notation folder.");
    if (tempo->value() && tempo->value() < 20)
        return status->setText("Use 20–400 BPM or Auto.");
    QStringList outputs;
    if (lead->isChecked())
        outputs << "lead";
    if (band->isChecked())
        outputs << "band";
    if (!mode.isEmpty())
        outputs << (customTab ? QStringLiteral("tab") : mode);
    if (outputs.isEmpty())
        return status->setText("Select at least one output.");
    QString dest = destination->text().trimmed();
    if (dest.isEmpty() || !QDir().mkpath(dest))
        return status->setText("Choose a writable results folder.");
    settings.setValue("sheetDestination", dest);
    arguments = {"-u", root + "/LocalScore/backend.py", "--source", path, "--destination", dest, "--outputs"};
    if (combinedTab || lead->isChecked() || band->isChecked() ||
        QFileInfo::exists(QCoreApplication::applicationDirPath() + "/mt-transcribe.exe"))
    {
        arguments.insert(1, QCoreApplication::applicationDirPath() + "/exchange.py");
        arguments.insert(2, "transcribe");
    }
    arguments += outputs;
    resultSpan = customTab ? span->value() : -1;
    preferTab = outputs.contains("tab") && !outputs.contains("band") && !outputs.contains("guitar");
    for (auto i = choices.cbegin(); i != choices.cend(); ++i)
        arguments << "--" + i.key() << i.value()->currentData().toString();
    if (customTab)
    {
        QString pitches = tuning->currentText();
        int preset = tuning->findText(pitches);
        if (preset >= 0)
            pitches = tuning->itemData(preset).toString();
        arguments << "--tab-tuning" << pitches << "--tab-capo" << QString::number(capo->value())
                  << "--tab-frets" << QString::number(frets->value());
        if (techniques->isChecked())
            arguments << "--tab-techniques";
        if (clean->isChecked())
            arguments << "--tab-clean";
    }
    if (mode == "guitar" && rhythm->isChecked())
        arguments << "--rhythm-only";
    if (tempo->value())
        arguments << "--tempo" << QString::number(tempo->value());
    if (preview->isChecked() && !QFileInfo(path).isDir())
        arguments << "--seconds" << "30";
    cancelling = false;
    downloading = youtube;
    job.clear();
    results->clear();
    log->clear();
    progress->setRange(0, 0);
    setBusy(true);
    if (youtube)
    {
        auto dir = dest + "/downloads/" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        status->setText("Downloading YouTube audio...");
        launch({"-m",
                "yt_dlp",
                "--ignore-config",
                "--no-playlist",
                "--no-progress",
                "--js-runtimes",
                "node",
                "--windows-filenames",
                "--match-filter",
                "!is_live",
                "-f",
                "bestaudio[ext=m4a]/bestaudio/best",
                "-P",
                dir,
                "-o",
                "%(title).100B [%(id)s].%(ext)s",
                "--print",
                "after_move:filepath",
                "--",
                path});
    }
    else
    {
        status->setText("Starting SheetSage2...");
        launch(arguments);
    }
}
void Studio::launch(QStringList args)
{
    output.clear();
    auto env = QProcessEnvironment::systemEnvironment();
    for (auto key : env.keys())
        if (key.startsWith("QT_"))
            env.remove(key);
    env.insert("PYTHONUTF8", "1");
    if (!env.contains("MT_YUE2_DIR"))
        env.insert("MT_YUE2_DIR", QDir::cleanPath(QCoreApplication::applicationDirPath() +
                                                  "/../../../Music AI/runtimes/yue2.cpp"));
    env.insert("PYTHONIOENCODING", "utf-8");
    worker.setProcessEnvironment(env);
    worker.setWorkingDirectory(root);
    worker.start(bandPython(root), args);
}
void Studio::readOutput(bool flush)
{
    output += worker.readAllStandardOutput();
    if (downloading)
        return;
    if (flush)
        output += '\n';
    while (output.contains('\n'))
    {
        int end = output.indexOf('\n');
        auto line = output.left(end).trimmed();
        output.remove(0, end + 1);
        if (line.isEmpty())
            continue;
        if (!line.startsWith("@event "))
        {
            log->appendPlainText(QString::fromUtf8(line));
            continue;
        }
        auto event = QJsonDocument::fromJson(line.mid(7)).object();
        QString message = event["message"].toString(), summary = event["summary"].toString();
        if (summary.startsWith("Results: "))
            job = summary.mid(9);
        if (event.contains("progress"))
        {
            progress->setRange(0, 100);
            progress->setValue(event["progress"].toInt());
        }
        status->setText(message);
        log->appendPlainText(message + "\n" + summary);
    }
}
void Studio::finish(int code)
{
    readOutput(true);
    if (downloading && !code && !cancelling)
    {
        QString path = QString::fromUtf8(output).trimmed();
        downloading = false;
        if (QFileInfo(path).isFile())
        {
            arguments[arguments.indexOf("--source") + 1] = path;
            status->setText("Starting SheetSage2...");
            launch(arguments);
            return;
        }
        code = 1;
    }
    progress->setRange(0, 100);
    if (cancelling)
        status->setText("Cancelled");
    else if (code)
        status->setText("Processing failed. See the processing log.");
    else
        showResults();
    setBusy(false);
    if (!cancelling && !code && results->count() > 0)
        emit openScore(results->currentData().toString(), selectedSpan());
}
int Studio::selectedSpan() const
{
    // Combined detections must not go through the octave-shifting TAB repair pass.
    const auto path = results->currentData().toString();
    return (path.endsWith("guitar-evidence.v1.json") || path.endsWith("guitar-calibrated.v1.json")) ? -1 : resultSpan;
}
void Studio::showResults()
{
    if (job.isEmpty())
        return status->setText("No results folder reported.");
    const auto evidence = job + "/guitar-evidence.v1.json";
    if (QFileInfo::exists(evidence))
    {
        results->addItem(arguments.contains("voice") ? "Voice to guitar" : "Combined solo guitar", evidence);
        const auto pilot = job + "/guitar-calibrated.v1.json";
        if (QFileInfo::exists(pilot))
            results->addItem("Calibrated solo guitar (pilot)", pilot);
    }
    // Open the job so exchange can preserve performance timing and solo instrument settings.
    if (preferTab)
    {
        if (QFileInfo::exists(job + "/request.json"))
            results->addItem("TAB performance", job + "/request.json");
    }
    for (auto relative : {"band-notes.json", "tabsampler.json", "transcription/notation/song_melody.mid"})
    {
        QString path = job + "/" + relative;
        if (QFileInfo::exists(path))
            results->addItem(QFileInfo(path).fileName(), path);
    }
    QFile file(job + "/report.json");
    if (file.open(QFile::ReadOnly))
    {
        auto scores = QJsonDocument::fromJson(file.readAll()).object()["scores"].toArray();
        for (auto value : scores)
        {
            auto path = value.toString();
            if (QFileInfo::exists(path))
                results->addItem(QFileInfo(path).fileName(), path);
        }
    }
    for (auto fileName : {"Guitar_score.gp5", "Guitar_Bass_Tab.gp5", "transcription/playback.json",
                          "band-notes.json", "tabsampler.json", "transcription/notation/Lead.musicxml"})
    {
        auto path = job + "/" + fileName;
        auto name = QFileInfo(path).fileName();
        if (QFileInfo::exists(path) && results->findText(name) < 0)
            results->addItem(name, path);
    }
    if (results->count() == 0)
        status->setText("Check the results folder for generated files.");
    else
        status->setText("Score ready");
}

QWidget *Studio::chat()
{
    auto page = new QWidget;
    auto layout = new QVBoxLayout(page);
    page->setObjectName("codexPanel");
    page->setAttribute(Qt::WA_StyledBackground);
    page->setStyleSheet(R"(
        QWidget#codexPanel, #codexPanel QLabel, #codexPanel QCheckBox, #codexPanel QPlainTextEdit#conversation {
            background:#191a1b; color:#c7c7c7;
        }
        #codexPanel QPlainTextEdit { font:11pt "Segoe UI"; padding:5px; }
        #codexPanel QLabel#section { color:#ededed; font:600 11pt "Segoe UI"; }
        #codexPanel QPushButton#clearChat { background:transparent; color:#aaa; }
        #codexPanel QPushButton#clearChat:hover { background:#303132; color:white; }
        QFrame#composer { background:#222324; border:1px solid #333435; border-radius:20px; }
        #composer QPlainTextEdit#chatPrompt { background:transparent; border:none; padding:0; color:#ddd; }
        #composer QPushButton { padding:0; border-radius:16px; font:15pt "Segoe UI Symbol"; }
        #composer QPushButton#send:enabled { background:#257da2; color:white; }
        #composer QPushButton#send:hover { background:#3193bd; }
        #composer QLabel { background:transparent; color:#aaa; }
    )");
    layout->setContentsMargins(10, 6, 10, 10);
    auto heading = new QLabel("Codex");
    heading->setObjectName("section");
    auto clear = new QPushButton("Clear chat");
    clear->setObjectName("clearChat");
    layout->addWidget(line(heading, clear));
    auto conversation = new QPlainTextEdit;
    conversation->setObjectName("conversation");
    conversation->setReadOnly(true);
    conversation->setPlaceholderText("Ask about a chord, fingering or passage.");
    layout->addWidget(conversation, 1);
    auto selected = new QCheckBox("Include selected notes");

    auto editMode = new QCheckBox("Edit selection or current bar");
    editMode->setObjectName("editScore");
    editMode->setToolTip(
        "Send selected notes, or the current bar if nothing is selected, to Codex for an edit proposal.");

    connect(editMode, &QCheckBox::toggled, selected, &QWidget::setDisabled);
    auto review = new QWidget;
    auto reviewLayout = new QVBoxLayout(review);
    reviewLayout->setContentsMargins(0, 0, 0, 0);
    auto diff = new QPlainTextEdit;
    diff->setReadOnly(true);
    diff->setMaximumHeight(165);
    reviewLayout->addWidget(new QLabel("Review score changes"));
    reviewLayout->addWidget(diff);
    auto apply = new QPushButton("Apply changes");
    apply->setObjectName("applyScore");
    auto discard = new QPushButton("Discard");
    reviewLayout->addWidget(line(apply, discard));
    layout->addWidget(review);
    review->hide();
    connect(discard, &QPushButton::clicked, review, &QWidget::hide);
    connect(clear, &QPushButton::clicked, review, &QWidget::hide);
    connect(apply, &QPushButton::clicked, this, [this, review, conversation] {
        review->hide();
        bool applied = edit.apply(doc);
        conversation->appendPlainText(applied ? "Applied. Ctrl+Z undoes this edit."
                                              : "Score or track changed. Request a fresh edit.");
        if (applied)
            history << "Assistant: Applied the reviewed score changes.";
    });
    auto prompt = new QPlainTextEdit;
    prompt->setObjectName("chatPrompt");
    prompt->setPlaceholderText("Message Codex...");
    prompt->setFixedHeight(60);
    auto statusLabel = new QLabel("Work locally");
    statusLabel->setObjectName("chatStatus");
    auto timer = new QTimer(statusLabel);
    timer->setInterval(350);
    connect(timer, &QTimer::timeout, statusLabel, [statusLabel] {
        auto text = statusLabel->text();
        statusLabel->setText(text.endsWith("...") ? "Thinking." : text + ".");
    });
    layout->addWidget(selected);
    layout->addWidget(editMode);
    auto composer = new QFrame;
    composer->setObjectName("composer");
    auto box = new QVBoxLayout(composer);
    box->setContentsMargins(12, 10, 9, 8);
    box->addWidget(prompt);
    auto actions = new QHBoxLayout;
    actions->addWidget(statusLabel, 1);
    auto send = new QPushButton(QStringLiteral("\u2191"));
    send->setObjectName("send");
    auto stop = new QPushButton(QStringLiteral("\u25A0"));
    stop->hide();
    for (auto button : {send, stop})
    {
        button->setFixedSize(32, 32);
        button->setAccessibleName(button == send ? "Send" : "Stop");
        button->setToolTip(button->accessibleName());
        actions->addWidget(button);
    }
    box->addLayout(actions);
    layout->addWidget(composer);
    if (chatProgram.isEmpty() || !chatDir.isValid())
    {
        conversation->setPlainText("Codex CLI unavailable. Install and sign in to Codex, then reopen MT.");
        send->setEnabled(false);
    }
    connect(clear, &QPushButton::clicked, this, [this, conversation] {
        history.clear();
        conversation->clear();
    });
    connect(stop, &QPushButton::clicked, this, [this] { terminateTree(assistant); });
    auto done = [=](QString message) {
        editMode->setEnabled(true);
        if (message.startsWith("Codex\n"))
            conversation->appendHtml("<b>Codex</b><br>" + message.mid(6).toHtmlEscaped().replace("\n", "<br>") + "<br>");
        else
            conversation->appendPlainText(message + "\n");
        send->setEnabled(true);
        timer->stop();
        statusLabel->setText("Work locally");
        stop->hide();
        send->show();
        clear->setEnabled(true);
    };
    connect(&assistant, &QProcess::errorOccurred, this, [this, done](auto error) {
        if (error == QProcess::FailedToStart)
            done(assistant.errorString());
    });
    connect(&assistant, &QProcess::finished, this,
            [this, done, review, diff](int code, QProcess::ExitStatus state) {
                QString reply = QString::fromUtf8(assistant.readAllStandardOutput()).trimmed();
                QString errors = QString::fromUtf8(assistant.readAllStandardError()).trimmed();
                if (state == QProcess::CrashExit)
                    return done("Stopped.");
                if (code || reply.isEmpty())
                    return done("Codex could not reply. " + errors.right(450));
                if (editing)
                {
                    try
                    {
                        if (doc.score != edit.original || doc.part != edit.part)
                            return done("Score changed. Request a fresh edit.");
                        diff->setPlainText(edit.prepare(reply));
                        review->show();
                        return done("Codex\nReview the proposed changes below.");
                    }
                    catch (const std::exception &error)
                    {
                        return done("No changes applied. " + QString::fromUtf8(error.what()));
                    }
                }
                history << "Assistant: " + reply;
                done("Codex\n" + reply);
            });
    connect(send, &QPushButton::clicked, this, [=, this] {
        auto question = prompt->toPlainText().trimmed();
        if (question.isEmpty() || running(assistant))
            return;
        QString context;
        editing = editMode->isChecked();
        review->hide();
        if (editing)
        {
            if (doc.selection.size() > 256)
                return conversation->appendPlainText("Select up to 256 notes per edit.");
            context = edit.capture(doc);
        }
        else if (selected->isChecked())
        {
            if (doc.selection.isEmpty())
            {
                conversation->appendPlainText("Select notes or turn off Include selected notes.");
                return;
            }
            context = "\nSelected notes (480 ticks per quarter):\n";
            for (const auto &note : std::as_const(doc.track().notes))
            {
                if (!doc.selection.contains(note.id))
                    continue;
                context += QString("Bar %1, %2, tick %3, duration %4")
                               .arg(doc.score.barAt(note.tick) + 1)
                               .arg(pitchName(note.pitch))
                               .arg(note.tick)
                               .arg(note.length);
                if (note.string >= 0)
                    context += QString(", string %1 fret %2")
                                   .arg(note.string + 1)
                                   .arg(doc.track().tabFret(note));
                context += "\n";
            }
        }
        conversation->appendHtml("<b style='color:#75bee4'>You</b><br>" +
                                 question.toHtmlEscaped().replace("\n", "<br>") + "<br>");
        history << "User: " + question + (editing ? QString() : context);
        editMode->setEnabled(false);
        while (history.size() > 15)
            history.removeFirst();
        prompt->clear();
        send->setEnabled(false);
        send->hide();
        stop->show();
        statusLabel->setText("Thinking.");
        timer->start();
        clear->setEnabled(false);
        assistant.setWorkingDirectory(chatDir.path());
        assistant.start(chatProgram, {"exec", "--ignore-user-config", "--ephemeral", "--skip-git-repo-check",
                                      "--sandbox", "read-only", "--color", "never", "-"});
        if (editing)
        {
            QString instruction = R"(You propose edits for MT. Do not use tools or access files. Return only JSON
{"edits":[{"op":"update","id":1,"pitch":65}]}.
Use IDs from the supplied notes only. Operations are update (id and changed fields only), delete (id only), add (pitch,tick,length required).
Allowed fields: pitch (sounding MIDI 0-127), tick (absolute onset), length (480 per quarter), velocity 1-127, voice 1-4, tie (boolean), string (1-based, only if explicitly requested). Respect locked strings. One operation per note. Onsets must stay in [firstTick,endExclusive). No fret field: pitch=openMidi[string-1]+fret. If unclear or impossible return {"edits":[],"message":"explanation"}. 
)";
            assistant.write((instruction + "Score data: " + context + "\nRequest: " + question).toUtf8());
        }
        else
            assistant.write(
                ("You are a music assistant in MT. Answer in plain text. Use only this conversation. Do "
                 "not run commands, access files or use tools.\n" +
                 history.join("\n"))
                    .toUtf8());
        assistant.closeWriteChannel();
    });
    return page;
}
} // namespace mt
