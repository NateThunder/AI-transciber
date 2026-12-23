#include "MuseEngraving.h"
#include <QPainter>

namespace mt
{
namespace
{
QByteArray engravingXml(const Score &score, const Track &track, const StaffRhythm &rhythm, int measures)
{
    QByteArray bytes;
    QXmlStreamWriter xml(&bytes);
    auto begin = [&](QString name) { xml.writeStartElement(name); };
    auto end = [&] { xml.writeEndElement(); };
    auto number = [&](QString name, int value) { xml.writeTextElement(name, QString::number(value)); };
    auto marker = [&](QString name, QString type) {
        xml.writeEmptyElement(name);
        xml.writeAttribute("type", type);
    };
    auto rest = [&](int length, int voice) {
        if (length <= 0)
            return;
        begin("note");
        xml.writeEmptyElement("rest");
        number("duration", length);
        number("voice", voice);
        end();
    };
    xml.writeStartDocument();
    begin("score-partwise");
    xml.writeAttribute("version", "4.0");
    begin("part-list");
    begin("score-part");
    xml.writeAttribute("id", "P1");
    xml.writeEmptyElement("part-name");
    end();
    end();
    begin("part");
    xml.writeAttribute("id", "P1");
    int index = 0;
    QSet<QPair<int,int>> tied;
    for (int i = 0; i < score.bars.size(); ++i)
    {
        const Bar &bar = score.bars[i];
        int from = score.boundaries[i], until = score.boundaries[i + 1];
        begin("measure");
        xml.writeAttribute("number", QString::number(i + 1));
        if (i && measures && i % measures == 0)
        {
            xml.writeEmptyElement("print");
            xml.writeAttribute("new-system", "yes");
        }
        if (!i || bar.unit != score.bars[i - 1].unit || bar.beats != score.bars[i - 1].beats)
        {
            begin("attributes");
            number("divisions", quarter);
            begin("time");
            number("beats", bar.beats);
            number("beat-type", bar.unit);
            end();
            if (!i)
            {
                begin("clef");
                xml.writeTextElement("sign", "G");
                number("line", 2);
                end();
            }
            end();
        }
        auto repeat = [&](QString location, QString direction) {
            begin("barline");
            xml.writeAttribute("location", location);
            xml.writeEmptyElement("repeat");
            xml.writeAttribute("direction", direction);
            end();
        };
        if (bar.begin)
            repeat("left", "forward");
        for (auto chord = score.chords.lowerBound(from); chord != score.chords.end() && chord.key() < until; ++chord)
        {
            begin("direction");
            xml.writeAttribute("placement", "above");
            begin("direction-type");
            xml.writeTextElement("words", chord.value());
            end();
            number("offset", chord.key() - from);
            end();
        }
        QMap<int, QVector<const Note *>> voices;
        while (index < rhythm.notes.size() && rhythm.notes[index].tick < until)
        {
            const auto &n = rhythm.notes[index++];
            voices[n.voice].append(&n);
        }
        if (voices.isEmpty())
            rest(bar.length(), 1);
        for (auto voice = voices.cbegin(); voice != voices.cend(); ++voice)
        {
            if (voice != voices.cbegin())
            {
                begin("backup");
                number("duration", bar.length());
                end();
            }
            int cursor = from, prior = -1;
            for (const Note *note : voice.value())
            {
                const Note &n = *note;
                bool chord = prior == n.tick;
                if (!chord && cursor > n.tick)
                {
                    begin("backup");
                    number("duration", cursor - n.tick);
                    end();
                }
                if (!chord)
                    rest(n.tick - cursor, n.voice);
                begin("note");
                if (chord)
                    xml.writeEmptyElement("chord");
                int midi = n.pitch + (track.guitar ? 12 : 0);
                int degree = midi % 12;
                begin("pitch");
                const char *names = track.flats ? "CDDEEFGGAABB" : "CCDDEFFGGAAB";
                xml.writeTextElement("step", QString(QChar(names[degree])));
                if (degree == 1 || degree == 3 || degree == 6 || degree == 8 || degree == 10)
                    number("alter", track.flats ? -1 : 1);
                number("octave", midi / 12 - 1);
                end();
                number("duration", n.length);
                QPair<int,int> key{n.voice,n.pitch};
                bool stop = tied.remove(key);
                if (stop)
                    marker("tie", "stop");
                if (n.tie)
                {
                    marker("tie", "start");
                    tied.insert(key);
                }
                number("voice", n.voice);
                const auto duration = writtenDuration(n.length, n.tuplet);
                static const QMap<int, QString> types{{1920,"whole"}, {960,"half"}, {480,"quarter"},
                    {240,"eighth"}, {120,"16th"}, {60,"32nd"}, {30,"64th"}};
                if (types.contains(duration.ticks))
                    xml.writeTextElement("type", types.value(duration.ticks));
                if (duration.dotted)
                    xml.writeEmptyElement("dot");
                if (duration.tuplet)
                {
                    begin("time-modification");
                    number("actual-notes", duration.tuplet);
                    number("normal-notes", duration.tuplet == 3 ? 2 : duration.tuplet <= 7 ? 4 : 8);
                    end();
                }
                if (n.technique == "Dead note")
                    xml.writeTextElement("notehead","x");
                if (n.technique.contains("harmonic", Qt::CaseInsensitive))
                    xml.writeTextElement("notehead","diamond");
                if (stop || n.tie)
                {
                    begin("notations");
                    if (stop)
                        marker("tied","stop");
                    if (n.tie)
                        marker("tied","start");
                    end();
                }
                end();
                if (!chord)
                    cursor = n.tick + n.length;
                prior = n.tick;
            }
            rest(until - cursor, voice.key());
        }
        if (bar.repeat)
            repeat("right","backward");
        end();
    }
    xml.writeEndDocument();
    return bytes;
}

struct Position
{
    QRectF box;
    int page;
    int time = -1;
};

QMap<int,Position> readPositions(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    QXmlStreamReader stream(&file);
    QMap<int,Position> result;
    while (!stream.atEnd())
    {
        if (stream.readNext() != QXmlStreamReader::StartElement)
            continue;
        auto a = stream.attributes();
        if (stream.name() == u"element")
        {
            QRectF box(a.value("x").toDouble(), a.value("y").toDouble(),
                       a.value("sx").toDouble(), a.value("sy").toDouble());
            result.insert(a.value("id").toInt(), {box, a.value("page").toInt()});
        }
        if (stream.name() == u"event")
        {
            auto it = result.find(a.value("elid").toInt());
            if (it != result.end() && it->time < 0)
                it->time = a.value("position").toInt();
        }
    }
    return stream.hasError() ? QMap<int,Position>() : result;
}
} // namespace

QString MuseEngraving::executable()
{
    auto path = QStandardPaths::findExecutable("MuseScore4");
    if (!path.isEmpty())
        return path;
    path = qEnvironmentVariable("ProgramFiles", "C:/Program Files") + "/MuseScore 4/bin/MuseScore4.exe";
    return QFileInfo::exists(path) ? path : QString();
}

MuseEngraving::MuseEngraving(QObject *parent) : QObject(parent)
{
    delay.setSingleShot(true);
    timeout.setSingleShot(true);
    connect(&delay, &QTimer::timeout, this, &MuseEngraving::run);
    connect(&timeout, &QTimer::timeout, &process, &QProcess::kill);
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
        {
            timeout.stop();
            emit failed("MuseScore Studio could not start. Using MT notation.");
        }
    });
    connect(&process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        timeout.stop();
        if (stale)
        {
            if (!input.isEmpty() && !delay.isActive())
                delay.start(1);
            return;
        }
        if (status != QProcess::NormalExit || code || !load())
        {
            systems.clear();
            pages.clear();
            emit failed("MuseScore could not align this score. Using MT notation.");
            return;
        }
        emit updated();
    });
}

MuseEngraving::~MuseEngraving()
{
    disconnect(&process, nullptr, this, nullptr);
    if (process.state() != QProcess::NotRunning)
    {
        process.kill();
        process.waitForFinished(3000);
    }
}

void MuseEngraving::reset()
{
    delay.stop();
    stale = true;
    input.clear();
    systems.clear();
    pages.clear();
}

void MuseEngraving::request(const Score &score, int part, const StaffRhythm &rhythm, int width, int measures)
{
    auto xml = engravingXml(score, score.tracks[part], rhythm, measures);
    if (input == xml && targetWidth == width && linear == (measures == 0))
        return;
    reset();
    input = xml;
    linear = measures == 0;
    targetWidth = width;
    boundaries = score.boundaries;
    onsets.clear();
    for (const auto &n : rhythm.notes)
        onsets.insert(n.tick);
    delay.start(550);
}

void MuseEngraving::run()
{
    if (process.state() != QProcess::NotRunning)
        return;
    stale = false;
    folder = QTemporaryDir();
    auto write = [&](QString name, const QByteArray &data) {
        QFile file(folder.filePath(name));
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    };
    // A 100 dpi position export uses the same coordinate system as the SVG viewBox.
    double width = targetWidth / (1200. * 48 / 330.709);
    QString style = QString(R"(<museScore version="4.00"><Style>
        <pageWidth>%1</pageWidth><pagePrintableWidth>%2</pagePrintableWidth>
        <pageOddLeftMargin>0.25</pageOddLeftMargin><pageEvenLeftMargin>0.25</pageEvenLeftMargin>
        <minSystemDistance>16</minSystemDistance><showMeasureNumber>0</showMeasureNumber>
        </Style></museScore>)").arg(width + .5).arg(width);
    if (!folder.isValid() || !write("score.musicxml", input) || !write("style.mss",style.toUtf8()) ||
        !write("job.json",R"([{"in":"score.musicxml","out":["page.svg","score.spos","score.mpos"]}])"))
    {
        emit failed("Could not prepare MuseScore files. Using MT notation.");
        return;
    }
    auto env = QProcessEnvironment::systemEnvironment();
    for (const auto &key : env.keys())
        if (key.startsWith("QT_"))
            env.remove(key);
    process.setProcessEnvironment(env);
    process.setWorkingDirectory(folder.path());
    process.setStandardOutputFile(QProcess::nullDevice());
    process.setStandardErrorFile(QProcess::nullDevice());
    process.start(executable(), {"-r","100","-S","style.mss","-j","job.json"});
    timeout.start(90000);
}

bool MuseEngraving::load()
{
    const auto bars = readPositions(folder.filePath("score.mpos"));
    const auto beats = readPositions(folder.filePath("score.spos"));
    if (bars.size() != boundaries.size() - 1 || beats.isEmpty())
        return false;
    QStringList files = QDir(folder.path()).entryList({"page-*.svg"}, QDir::Files);
    QSet<int> missing = onsets;
    auto beat = beats.cbegin();
    for (int i = 0; i < bars.size(); ++i)
    {
        const auto bar = bars.value(i);
        if (bar.time < 0 || bar.box.height() <= 0 || bar.box.width() <= 0 || bar.page < 0)
            return false;
        if (bar.page == pages.size())
        {
            QString suffix = QString("0*%1[.]svg$").arg(bar.page + 1);
            auto matches = files.filter(QRegularExpression("^page-" + suffix));
            if (matches.isEmpty())
                return false;
            auto page = QSharedPointer<QSvgRenderer>::create(folder.filePath(matches.first()));
            if (!page->isValid())
                return false;
            pages.append(page);
        }
        if (bar.page >= pages.size())
            return false;
        if (systems.isEmpty() || systems.last().page != bar.page ||
            qAbs(systems.last().bounds.y() - bar.box.y()) > 2)
        {
            double offset = linear && !systems.isEmpty() ? systems.last().bars.last() - 34 : 0;
            systems.append(System{bar.page, boundaries[i], offset, bar.box, {}, {}});
        }
        auto &line = systems.last();
        line.bounds.setRight(bar.box.right());
        const double scale = 48. / line.bounds.height();
        auto local = [&](double x) { return 34 + line.offset + (x - line.bounds.x()) * scale; };
        line.bars[i] = local(bar.box.left());
        line.bars[i + 1] = local(bar.box.right());
        while (beat != beats.end() && beat->page == bar.page && qAbs(beat->box.y() - bar.box.y()) < 2 &&
               beat->box.x() < bar.box.right() - 1)
        {
            if (beat->time < 0)
                return false;
            // The engraving copy uses a constant 120 bpm clock. Resolve millisecond rounding
            // against the original onsets, independently for each bar and repeat.
            int tick = boundaries[i] + qRound((beat->time - bar.time) * quarter / 500.);
            if (!onsets.contains(tick))
            {
                if (onsets.contains(tick - 1))
                    --tick;
                else if (onsets.contains(tick + 1))
                    ++tick;
            }
            if (tick < boundaries[i] || tick >= boundaries[i + 1])
                return false;
            line.positions[tick] = local(beat->box.x()) + 7.8;
            missing.remove(tick);
            ++beat;
        }
        if (!line.positions.contains(boundaries[i]))
            line.positions[boundaries[i]] = local(bar.box.left()) + 18;
        line.positions[boundaries[i + 1]] = local(bar.box.right()) + 18;
    }
    return missing.isEmpty() && beat == beats.end();
}

QVector<int> MuseEngraving::starts() const
{
    if (linear)
        return {0};
    QVector<int> ticks;
    for (const auto &line : systems)
        ticks.append(line.first);
    return ticks;
}

int MuseEngraving::lineAt(int tick, int row) const
{
    if (!linear)
        return row;
    auto it = std::upper_bound(systems.cbegin(), systems.cend(), tick,
                               [](int t, const System &line) { return t < line.first; });
    return qMax(0, int(it - systems.cbegin()) - 1);
}

int MuseEngraving::x(int tick, int row) const
{
    const auto &points = systems[lineAt(tick, row)].positions;
    auto right = points.lowerBound(tick);
    if (right == points.end())
        return qRound(points.last());
    if (right == points.begin() || tick == right.key())
        return qRound(right.value());
    auto left = std::prev(right);
    return qRound(left.value() + (right.value() - left.value()) * (tick - left.key()) / (right.key() - left.key()));
}

int MuseEngraving::barX(int bar, int row) const
{
    return qRound(systems[lineAt(boundaries[bar], row)].bars.value(bar));
}

void MuseEngraving::draw(QPainter &p, int row, int top, int bottom) const
{
    const auto clip = p.clipBoundingRect();
    int last = linear ? int(systems.size()) : row + 1;
    for (int i = row; i < last; ++i)
    {
        const auto &line = systems[i];
        if (linear && (line.bars.last() < clip.left() || line.bars.first() > clip.right()))
            continue;
        auto &page = *pages[line.page];
        double scale = 48. / line.bounds.height();
        p.save();
        p.setClipRect(QRectF(15 + line.offset, top - 78, line.bounds.width() * scale + 50, bottom - top + 78),
                      Qt::IntersectClip);
        p.setCompositionMode(QPainter::CompositionMode_Multiply);
        QRectF source = page.viewBoxF();
        page.render(&p, QRectF(34 + line.offset - line.bounds.x() * scale, top - line.bounds.y() * scale,
                                source.width() * scale, source.height() * scale));
        p.restore();
    }
}
} // namespace mt
