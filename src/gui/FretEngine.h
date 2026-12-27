#pragma once
#include "Score.h"
#include <QtWidgets>

namespace mt
{
// Keep GPU pipelines and model weights resident between editing commands.
class FretEngine
{
    QProcess worker;
    QString program = QCoreApplication::applicationDirPath() + "/mt-fret.exe";
    bool cpu = false;

    void stop()
    {
        if (worker.state() != QProcess::NotRunning)
        {
            worker.kill();
            worker.waitForFinished(2000);
        }
        worker.readAllStandardOutput();
        worker.readAllStandardError();
    }
    void start(bool useCpu)
    {
        if (worker.state() != QProcess::NotRunning && cpu == useCpu)
            return;
        stop();
        cpu = useCpu;
        worker.start(program, cpu ? QStringList{"--cpu"} : QStringList{"--warm"});
    }
    QJsonObject request(const QByteArray &line, bool useCpu, QWidget *parent)
    {
        start(useCpu);
        if (worker.state() == QProcess::Starting && !worker.waitForStarted(5000))
            return {};
        if (worker.state() != QProcess::Running || worker.write(line) != line.size())
            return {};
        QElapsedTimer elapsed;
        elapsed.start();
        QProgressDialog progress("Scoring TAB with Open Fret…", QString(), 0, 0, parent);
        progress.setWindowModality(Qt::ApplicationModal);
        progress.setMinimumDuration(500);
        while (!worker.canReadLine())
        {
            worker.waitForReadyRead(40);
            if (worker.state() == QProcess::NotRunning || elapsed.elapsed() > 60000)
            {
                stop();
                return {};
            }
            if (elapsed.elapsed() > 500)
            {
                progress.show();
                QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 5);
            }
        }
        return QJsonDocument::fromJson(worker.readLine()).object();
    }

  public:
    ~FretEngine() { stop(); }
    bool available() const { return QFileInfo::exists(program); }
    void prepare(int mode)
    {
        if (mode >= 2 || !available())
            stop();
        else
            start(mode == 1);
    }
    QString arrange(Track &track, int span, int mode, QWidget *parent)
    {
        if (mode == 3)
        {
            if (!track.midi2tab(span))
                return "MIDI2Tab ? incompatible locks, fingering unchanged";
            const auto missing = std::count_if(track.notes.cbegin(), track.notes.cend(),
                                               [](const Note &n) { return n.string < 0; });
            return QString("MIDI2Tab ? %1 unassigned notes").arg(missing);
        }
        auto fallback = [&](QString reason) {
            track.arrangeTab(span);
            return "Built-in TAB · " + reason;
        };
        if (mode == 2 || track.notes.isEmpty())
            return fallback("Open Fret off");
        if (!available())
            return fallback("Open Fret unavailable");
        if (track.partialMask || track.strings() > 6)
            return fallback("unsupported tuning");
        Track draft = track;
        draft.optimise();
        QJsonArray tuning, notes;
        for (int pitch : track.tuning)
            tuning.append(pitch);
        for (const auto &n : std::as_const(draft.notes))
            notes.append(QJsonArray{n.tick, n.length, n.pitch, n.string});
        QJsonObject input{{"capo", track.capo}, {"tuning", tuning}, {"notes", notes}};
        auto line = QJsonDocument(input).toJson(QJsonDocument::Compact) + '\n';
        auto reply = request(line, mode == 1, parent);
        if (reply.isEmpty() && mode == 0)
            reply = request(line, true, parent);
        auto scores = reply["scores"].toArray();
        if (scores.size() != notes.size())
            return fallback(reply["error"].toString("inference failed"));
        FretCosts costs;
        for (int i = 0; i < scores.size(); ++i)
        {
            auto row = scores[i].toArray();
            if (row.size() != track.strings())
                return fallback("invalid model response");
            double best = -1e9;
            for (int s = 0; s < row.size(); ++s)
                if (row[s].isDouble() && track.fits(track.notes[i].pitch, s))
                    best = qMax(best, row[s].toDouble());
            // Bound the influence of a model outlier. Pitch and occupancy are hard constraints.
            auto &penalty = costs[track.notes[i].id];
            penalty.fill(0);
            for (int s = 0; s < row.size(); ++s)
                if (row[s].isDouble())
                    penalty[s] = qBound(0, qRound(5 * (best - row[s].toDouble())), 45);
        }
        track.arrangeTab(span, costs);
        return "Open Fret · " + reply["device"].toString();
    }
};
}
