#include "AgentPanel.h"

namespace mt
{
namespace
{
const QString instructions = QStringLiteral(
    "You are the score editor for MT Application. Work on the supplied user's score. "
    "Use the conversation history to resolve confirmations such as yes and execute the agreed edit immediately. "
    "Return one JSON object with message (string), remove (array of existing note IDs), "
    "and add (array of objects with integer tick, length, pitch, voice, velocity). "
    "Ticks are absolute, 480 per quarter; bars are one-based and boundaries are zero-based. "
    "Use only the active track. Preserve notes that the request does not change, especially bass when requested. "
    "For questions return empty arrays. Never claim an edit has happened until the application confirms it. "
    "For edits, use only supplied musical material or original material. "
    "The application validates timing and assigns playable strings. Keep the result physically playable by one guitarist.");

QByteArray compact(const QJsonObject &object)
{
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

bool saveJson(const QString &path, const QJsonObject &object)
{
    QSaveFile file(path);
    auto bytes = compact(object);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.commit();
}

QJsonObject readJson(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}
}

QString applyAgentEdit(Document &doc, const QJsonObject &edit)
{
    if (!edit.value("remove").isArray() || !edit.value("add").isArray())
        return "Invalid edit response.";
    const auto removes = edit.value("remove").toArray();
    const auto adds = edit.value("add").toArray();
    if (removes.isEmpty() && adds.isEmpty())
        return "No changes applied.";
    auto track = doc.track();
    int next = doc.score.nextId;
    QSet<int> removed, inserted;
    for (const auto &value : removes)
    {
        int id = value.toInt(-1);
        if (!track.find(id))
            return "An edit refers to a missing note.";
        removed.insert(id);
    }
    track.notes.removeIf([&](const Note &note) { return removed.contains(note.id); });
    QSet<int> previouslyUnlocked;
    for (auto &note : track.notes)
        if (!note.locked && note.string >= 0)
        {
            previouslyUnlocked.insert(note.id);
            note.locked = true;
        }
    for (const auto &value : adds)
    {
        auto n = value.toObject();
        Note note;
        note.id = next++;
        note.tick = n.value("tick").toInt(-1);
        note.length = n.value("length").toInt(-1);
        note.pitch = n.value("pitch").toInt(-1);
        note.voice = n.value("voice").toInt(1);
        note.velocity = n.value("velocity").toInt(96);
        if (note.tick < 0 || note.length < 1 || qint64(note.tick) + note.length > doc.score.end() ||
            note.pitch < 0 || note.pitch > 127 || note.voice < 1 || note.voice > 4 ||
            note.velocity < 1 || note.velocity > 127)
            return "An edit contains invalid note data or exceeds the score.";
        inserted.insert(note.id);
        track.notes.append(note);
    }
    if (track.guitar)
    {
        track.optimise();
        for (auto &note : track.notes)
        {
            if (previouslyUnlocked.contains(note.id))
                note.locked = false;
            if (inserted.contains(note.id) && !track.fits(note.pitch, note.string))
                return "The proposed notes cannot all fit on the guitar strings.";
        }
        // Keep existing notes including any intentionally unassigned fingering unchanged.
        for (auto &note : track.notes)
            if (!inserted.contains(note.id))
                note = *doc.track().find(note.id);
        for (const auto &note : track.notes)
            if (inserted.contains(note.id))
                for (const auto &other : track.notes)
                    if (other.id != note.id && other.string == note.string &&
                        note.tick < other.tick + other.length && other.tick < note.tick + note.length)
                        return "The proposed fingering has overlapping notes on one string.";
    }
    auto revision = doc.editRevision();
    doc.change([&] {
        doc.track() = track;
        doc.score.nextId = next;
        doc.selection = inserted;
    });
    if (doc.editRevision() == revision)
        return "Edit rejected by score validation.";
    return QString("Applied %1 additions and %2 removals. Undo is available.").arg(adds.size()).arg(removed.size());
}

AgentPanel::AgentPanel(Document &document, QMainWindow *window)
    : QDockWidget("ChatGPT", window), doc(document)
{
    setObjectName("chatgptAgent");
    auto body = new QWidget(this);
    auto layout = new QVBoxLayout(body);
    body->setObjectName("agentBody");
    body->setAttribute(Qt::WA_StyledBackground);
    body->setStyleSheet(R"(
        #agentBody, #agentBody QLabel, #agentBody QTextEdit { background:#191a1b; color:#c9c9c9; }
        #agentBody QTextEdit { border:none; font:11pt "Segoe UI"; padding:5px; }
        #agentBody QPushButton { background:transparent; color:#bbb; }
        #agentBody QPushButton:hover, #agentBody QPushButton:checked { background:#333; color:white; }
        #agentBody QFrame#agentComposer { background:#222324; border:1px solid #373839; border-radius:20px; }
        #agentComposer QStackedWidget, #agentComposer QTextEdit, #agentComposer QComboBox, #agentComposer QLineEdit {
            background:transparent; border:none; padding:0; color:#ddd;
        }
        #agentComposer QPushButton { background:#257da2; color:white; border-radius:16px; padding:0; font:15pt "Segoe UI Symbol"; }
        #agentComposer QPushButton:hover { background:#3193bd; }
        #agentBody QLabel#agentThinking { color:#aaa; padding:4px; }
    )");
    setMinimumWidth(285);
    auto header = new QHBoxLayout;
    auto clear = new QPushButton("New chat");
    auto settings = new QPushButton("Settings");
    settings->setCheckable(true);
    header->addWidget(clear);
    header->addStretch();
    header->addWidget(settings);
    layout->addLayout(header);
    auto options = new QWidget;
    auto fields = new QVBoxLayout(options);
    fields->setContentsMargins(0, 0, 0, 0);
    key = new QLineEdit(qEnvironmentVariable("OPENAI_API_KEY"));
    key->setEchoMode(QLineEdit::Password);
    key->setPlaceholderText("OpenAI API key");
    fields->addWidget(key);
    auto refresh = new QPushButton("Refresh models");
    fields->addWidget(refresh);
    auto external = new QPushButton("Connect external ChatGPT / Codex");
    fields->addWidget(external);
    layout->addWidget(options);
    options->hide();
    connect(settings, &QPushButton::toggled, options, &QWidget::setVisible);
    chat = new QTextEdit;
    chat->setReadOnly(true);
    chat->setPlaceholderText("Ask about your score.");
    layout->addWidget(chat, 1);
    auto thinking = new QLabel;
    thinking->setObjectName("agentThinking");
    thinking->hide();
    layout->addWidget(thinking);
    auto composer = new QFrame;
    composer->setObjectName("agentComposer");
    auto box = new QVBoxLayout(composer);
    box->setContentsMargins(12, 10, 9, 8);
    input = new QTextEdit;
    input->setAcceptRichText(false);
    input->setPlaceholderText("Message ChatGPT...");
    input->setFixedHeight(64);
    box->addWidget(input);
    auto row = new QHBoxLayout;
    model = new QComboBox;
    model->setEditable(true);
    model->addItems({"gpt-6.3-astra", "gpt-6.2-sol", "gpt-5.4"});
    row->addWidget(model, 1);
    actions = new QStackedWidget;
    actions->setObjectName("agentActions");
    actions->setFixedSize(32, 32);
    send = new QPushButton(QStringLiteral("\u2191"));
    stop = new QPushButton(QStringLiteral("\u25A0"));
    for (auto button : {send, stop})
    {
        button->setFixedSize(32, 32);
        button->setAccessibleName(button == send ? "Send" : "Stop");
        button->setToolTip(button->accessibleName());
        actions->addWidget(button);
    }
    row->addWidget(actions);
    box->addLayout(row);
    layout->addWidget(composer);
    auto dots = new QTimer(thinking);
    connect(dots, &QTimer::timeout, thinking, [thinking] {
        auto text = thinking->text();
        thinking->setText(text.endsWith("...") ? "Thinking." : text + ".");
    });
    connect(actions, &QStackedWidget::currentChanged, this, [=, this](int index) {
        send->setEnabled(index == 0);
        clear->setEnabled(index == 0);
        thinking->setVisible(index == 1);
        thinking->setText("Thinking.");
        if (index == 1)
            dots->start(350);
        else
            dots->stop();
    });
    setWidget(body);
    connect(send, &QPushButton::clicked, this, [this] { submit(); });
    connect(refresh, &QPushButton::clicked, this, [this] { refreshModels(); });
    connect(clear, &QPushButton::clicked, this, [this] { if (send->isEnabled()) { history = {}; chat->clear(); } });
    connect(external, &QPushButton::clicked, this, [this, external] {
        if (bridgeTimer.isActive())
        {
            bridgeTimer.stop();
            external->setText("Connect external ChatGPT / Codex");
            return;
        }
        bridgePath = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/Agent";
        if (!QDir().mkpath(bridgePath))
            return log("MT", "Could not create agent folder.");
        snapshotToken.clear();
        bridgeTimer.start(500);
        external->setText("Disconnect external agent");
        log("MT", "Share this folder with a local ChatGPT/Codex agent: " + bridgePath +
            ". Read context.json and atomically write edit.json using its token and the supplied edit format.");
    });
    connect(&bridgeTimer, &QTimer::timeout, this, [this] { bridge(); });
    connect(&doc, &Document::replaced, this, [this] { snapshotToken.clear(); history = {}; });
    window->addDockWidget(Qt::RightDockWidgetArea, this);
    hide();
}

void AgentPanel::log(QString speaker, QString message)
{
    chat->moveCursor(QTextCursor::End);
    auto cursor = chat->textCursor();
    QTextCharFormat label;
    label.setFontWeight(QFont::DemiBold);
    label.setForeground(QColor(speaker == "You" ? "#75bee4" : "#ededed"));
    cursor.insertText(speaker + "\n", label);
    cursor.insertText(message + "\n\n", QTextCharFormat());
    chat->moveCursor(QTextCursor::End);
}

QJsonObject AgentPanel::context() const
{
    auto score = QJsonDocument::fromJson(doc.score.json()).object();
    score.remove("audio");
    auto tracks = score.value("tracks").toArray();
    for (int i = 0; i < tracks.size(); ++i)
    {
        auto track = tracks[i].toObject();
        track.remove("renderPath");
        tracks[i] = track;
    }
    score["tracks"] = tracks;
    QJsonArray selection, boundaries;
    for (int id : doc.selection) selection.append(id);
    for (int tick : doc.score.boundaries) boundaries.append(tick);
    return {{"score", score}, {"activeTrack", doc.part}, {"selectedIds", selection},
            {"boundaries", boundaries}, {"cursorTick", doc.tick}};
}

void AgentPanel::refreshModels()
{
    if (key->text().trimmed().isEmpty())
        return log("MT", "Enter an OpenAI API key.");
    QNetworkRequest request(QUrl("https://api.openai.com/v1/models"));
    request.setRawHeader("Authorization", "Bearer " + key->text().trimmed().toUtf8());
    auto reply = network.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        auto response = QJsonDocument::fromJson(reply->readAll()).object();
        if (reply->error() != QNetworkReply::NoError)
            log("MT", response.value("error").toObject().value("message").toString(reply->errorString()));
        else
        {
            QString current = model->currentText();
            QStringList ids;
            for (auto value : response.value("data").toArray())
            {
                auto id = value.toObject().value("id").toString();
                if (id.startsWith("gpt-") || id.startsWith("o1") || id.startsWith("o3") || id.startsWith("o4"))
                    ids.append(id);
            }
            ids.sort();
            model->clear();
            model->addItems(ids);
            model->setCurrentText(current);
        }
        reply->deleteLater();
    });
}

void AgentPanel::submit()
{
    const QString message = input->toPlainText().trimmed();
    if (message.isEmpty()) return;
    if (key->text().trimmed().isEmpty())
        return log("MT", "Enter an OpenAI API key in Settings to use the built-in chat.");
    auto snapshot = context();
    history.append(QJsonObject{{"role", "user"}, {"content", message}});
    auto messages = history;
    messages.append(QJsonObject{{"role", "user"}, {"content", "Current score context: " + QString::fromUtf8(compact(snapshot))}});
    QJsonObject body{{"model", model->currentText()}, {"instructions", instructions},
                     {"input", messages}, {"store", false},
                     {"text", QJsonObject{{"format", QJsonObject{{"type", "json_object"}}}}}};
    QNetworkRequest request(QUrl("https://api.openai.com/v1/responses"));
    request.setRawHeader("Authorization", "Bearer " + key->text().trimmed().toUtf8());
    request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    request.setTransferTimeout(300000);
    log("You", message);
    input->clear();
    actions->setCurrentWidget(stop);
    auto reply = network.post(request, compact(body));
    connect(stop, &QPushButton::clicked, reply, &QNetworkReply::abort);
    connect(reply, &QNetworkReply::finished, this, [this, reply, snapshot] {
        actions->setCurrentWidget(send);
        if (reply->error() == QNetworkReply::OperationCanceledError)
        {
            reply->deleteLater();
            return log("MT", "Stopped.");
        }
        auto response = QJsonDocument::fromJson(reply->readAll()).object();
        if (reply->error() != QNetworkReply::NoError)
            log("MT", response.value("error").toObject().value("message").toString(reply->errorString()));
        else
        {
            QString text;
            for (auto item : response.value("output").toArray())
                for (auto content : item.toObject().value("content").toArray())
                    if (content.toObject().value("type") == "output_text")
                        text += content.toObject().value("text").toString();
            auto edit = QJsonDocument::fromJson(text.toUtf8()).object();
            QString result = snapshot == context() ? applyAgentEdit(doc, edit) : "Score or selection changed during the request. Send again.";
            log("ChatGPT", edit.value("message").toString(text));
            log("MT", result);
            history.append(QJsonObject{{"role", "assistant"}, {"content", text}});
            history.append(QJsonObject{{"role", "user"}, {"content", "Application result: " + result}});
        }
        reply->deleteLater();
    });
}

void AgentPanel::bridge()
{
    const QString contextPath = bridgePath + "/context.json";
    const QString editPath = bridgePath + "/edit.json";
    auto state = context();
    auto published = readJson(contextPath);
    if (snapshotToken.isEmpty() || published.value("context").toObject() != state)
    {
        snapshotToken = QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (!saveJson(contextPath, {{"token", snapshotToken}, {"instructions", instructions}, {"context", state}}))
            return;
    }
    if (!QFileInfo::exists(editPath)) return;
    auto request = readJson(editPath);
    if (request.isEmpty()) return;
    if (!QFile::remove(editPath)) return;
    QString result = request.value("token").toString() == snapshotToken
        ? applyAgentEdit(doc, request) : "Stale score context. Read context.json again.";
    snapshotToken.clear();
    saveJson(bridgePath + "/result.json", {{"result", result}});
    log("External agent", result);
}
}
