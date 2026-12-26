#include "gui/Transport.h"
#include <QTest>
#include <cmath>

using namespace mt;
#define VERIFY(x)                                                                                                 \
    do                                                                                                            \
    {                                                                                                             \
        if (!(x))                                                                                                 \
        {                                                                                                         \
            fprintf(stderr, "%s line %d %s\n", #x, __LINE__, qPrintable(bank.status()));                          \
            return 1;                                                                                             \
        }                                                                                                         \
    } while (false)

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    Document doc;
    Display view;
    Transport transport(doc, view);
    auto &bank = transport.jazz;
    QTemporaryFile invalid;
    VERIFY(invalid.open());
    invalid.write("AMARCHIVE");
    invalid.close();
    bank.load(invalid.fileName());
    VERIFY(!bank.ready());
    const auto path = argc > 1 ? app.arguments()[1] : JazzSampler::discover();
    if (argc == 1 && !QFileInfo::exists(path))
    {
        qInfo() << "No local bank. Only fallback tested.";
        return 0;
    }
    const bool device = app.arguments().contains("--device");
    if (argc > 3)
    {
        QFile score(app.arguments()[3]);
        VERIFY(score.open(QIODevice::ReadOnly));
        doc.replace(Score::parse(score.readAll()));
    }
    else
    {
        doc.track().program = 26;
        doc.track().notes = {Note{1, 0, quarter, 67, 0}};
        doc.track().notes.first().technique = "Artificial harmonic|Let ring";
    }
    bank.load(path);
    if (device)
    {
        transport.toggle();
        VERIFY(transport.waitingForBank);
    }
    QEventLoop loop;
    QObject::connect(&bank, &JazzSampler::changed, &loop, &QEventLoop::quit);
    QTimer::singleShot(15000, &loop, &QEventLoop::quit);
    if (!bank.ready() && !bank.status().contains("using MIDI"))
        loop.exec();
    VERIFY(bank.ready());
    printf("%s\n", qPrintable(bank.status()));
    if (device)
    {
        VERIFY(transport.sampling && transport.playing());
        QTest::qWait(125);
        transport.stop();
        VERIFY(!transport.sampling && !transport.playing());
        puts("Playback routed to stereo sampler and stopped");
    }
    int harmonics = 0;
    for (const auto &n : std::as_const(doc.track().notes))
    {
        const bool harmonic = n.technique.contains("harmonic", Qt::CaseInsensitive);
        VERIFY(bank.select(doc.track().playbackPitch(n), n.string, harmonic) >= 0);
        harmonics += harmonic;
    }
    VERIFY(harmonics > 0);
    printf("Mapped %lld attacks including %d harmonics\n", (long long)doc.track().notes.size(), harmonics);
    Track t;
    VERIFY(!bank.accepts(t));
    t.program = 26;
    VERIFY(bank.accepts(t));
    for (int string = 0; string < 6; ++string)
    {
        int note = t.openPitch(string) + 12;
        int harmonic = bank.select(note, string, true);
        int regular = bank.select(note, string, false);
        VERIFY(harmonic >= 0 && regular >= 0 && harmonic != regular);
        for (int sample : {regular, harmonic})
        {
            bank.message(0x90 | ((note + 2) << 8) | (96 << 16), 1, sample);
            std::array<float, 24000> audio{};
            bank.mix(audio);
            VERIFY(std::all_of(audio.begin(), audio.end(),
                               [](float f) { return std::isfinite(f) && std::abs(f) <= 1; }));
            VERIFY(*std::max_element(audio.begin(), audio.end()) > 0.01f);
            bank.message(0x80, 1, sample);
            bank.mix(audio);
            VERIFY(std::all_of(audio.begin() + 5000, audio.end(), [](float f) { return f == 0; }));
        }
    }
    if (device)
    {
        VERIFY(bank.start());
        QTest::qWait(125);
        bank.stop();
        puts("Stereo output opened and stopped");
    }
    bank.load({});
    VERIFY(!bank.ready());
    return 0;
}
