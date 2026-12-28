#pragma once
#include "Metronome.h"
#include <QAudioSink>
#include <QAudioDecoder>

namespace mt
{
class JazzSampler : public QObject
{
    Q_OBJECT
  public:
    ~JazzSampler() override
    {
        stop();
    }
    bool isLoading() const
    {
        return loading;
    }
    static bool matches(const Track &t)
    {
        return !t.drums && !t.arrangement && t.program == 26;
    }
    void load(const QString &file);
    bool ready() const
    {
        return !samples.isEmpty() && !loading;
    }
    bool accepts(const Track &t) const
    {
        return ready() && matches(t);
    }
    QString status() const
    {
        return description;
    }
    bool start();
    void stop();
    int select(int pitch, int string, bool harmonic) const;
    void message(int midi, int id, int sample);
    void click(bool accented);
    void mix(QSpan<float> stereo);
    static QString discover();
  signals:
    void changed();

  private:
    struct Sample
    {
        int pitch, string;
        bool harmonic;
        QByteArray ogg;
        QVector<float> pcm;
        float gain = 1;
    };
    struct Voice
    {
        int id = 0, channel = 0;
        const Sample *sample = nullptr;
        double position = 0, step = 1;
        float level = 0;
        int release = -1;
    };
    struct Channel
    {
        double bend = 1;
        float expression = 1, volume = 1;
    };
    QVector<Sample> samples;
    QMutex mutex;
    ClickVoice clickVoice;
    std::array<Voice, 64> voices{};
    std::array<Channel, 16> channels{};
    QString description = "Windows MIDI";
    bool loading = false;
    int current = 0, rate = 48000;
    QPointer<QAudioDecoder> decoder;
    std::unique_ptr<QAudioSink> sink;
    bool readBank(const QString &file);
    void decodeNext();
    void fail(const QString &reason);
};
} // namespace mt
