#pragma once
#include "Score.h"
#include <QSoundEffect>

namespace mt
{
class JazzSampler;
class Metronome
{
  public:
    Metronome();
    bool enabled = false;
    void prepare(const Score &score, const QVector<Span> &spans);
    void stop();
    // Return a packed Windows MIDI message, or zero for local audio.
    int advance(double ms, bool original, JazzSampler *sampler);

  private:
    QSoundEffect beat, accent;
    QVector<QPair<double, bool>> beats;
    qsizetype cursor = 0;
    int pendingOff = 0;
    double offTime = 0;
};

struct ClickVoice
{
    int frame = -1;
    bool accented = false;
    void mix(QSpan<float> stereo, int rate);
};
}
