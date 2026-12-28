#include "Metronome.h"
#include "JazzSampler.h"
#include <cmath>

namespace mt
{
Metronome::Metronome()
{
    beat.setSource(QUrl("qrc:/click.wav"));
    accent.setSource(QUrl("qrc:/click-accent.wav"));
    beat.setVolume(0.45);
    accent.setVolume(0.65);
}

void Metronome::prepare(const Score &score, const QVector<Span> &spans)
{
    stop();
    beats.clear();
    cursor = 0;
    for (const auto &span : spans)
    {
        const int bar = score.barAt(span.first);
        const int start = score.boundaries[bar];
        const int step = quarter * 4 / score.bars[bar].unit;
        for (int tick = start; tick < span.last; tick += step)
            if (tick >= span.first)
                beats.append({span.ms + (tick - span.first) * 60000. / (quarter * span.bpm), tick == start});
    }
}

void Metronome::stop()
{
    beat.stop();
    accent.stop();
    pendingOff = 0; // Transport resets the MIDI device on stop.
}

int Metronome::advance(double ms, bool original, JazzSampler *sampler)
{
    if (pendingOff && ms >= offTime)
        return std::exchange(pendingOff, 0);
    while (cursor < beats.size() && beats[cursor].first <= ms)
    {
        const auto [time, strong] = beats[cursor++];
        if (!enabled || ms - time >= 100)
            continue;
        if (original)
            (strong ? accent : beat).play();
        else if (sampler)
            sampler->click(strong);
        else
        {
            // General MIDI high/low wood blocks share the score's output latency.
            const int key = strong ? 76 : 77;
            pendingOff = 0x89 | (key << 8);
            offTime = ms + 35;
            return 0x99 | (key << 8) | ((strong ? 100 : 76) << 16);
        }
    }
    return 0;
}

void ClickVoice::mix(QSpan<float> stereo, int rate)
{
    if (frame < 0)
        return;
    for (qsizetype i = 0; i + 1 < stereo.size(); i += 2)
    {
        const double seconds = double(frame++) / rate;
        if (seconds >= 0.04)
        {
            frame = -1;
            break;
        }
        const float value = float((accented ? 0.32 : 0.22) * std::exp(-145 * seconds) *
                                  std::cos((accented ? 12000 : 8500) * seconds));
        stereo[i] += value;
        stereo[i + 1] += value;
    }
}
}
