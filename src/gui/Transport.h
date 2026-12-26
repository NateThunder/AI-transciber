#pragma once
#include "Views.h"
#include "JazzSampler.h"
#include <QAudioOutput>
#include <QMediaPlayer>
#include <QSoundEffect>

namespace mt
{
class Transport : public QObject
{
    Q_OBJECT
  public:
    Transport(Document &doc, Display &display);
    ~Transport();
    void audition(int pitch, int program, int velocity = 90, bool drums = false);
    void toggle();
    void switchAudio(bool enabled);
    QString audioFile() const;
    void stop();
    void rewind();
    bool written = false, original = false, loop = false;
    bool metronome = false;
    bool playing() const
    {
        return timer.isActive();
    }
    QAudioOutput audio;
    JazzSampler jazz;
    bool sampling = false;
    bool waitingForBank = false;
  signals:
    void position();

  private:
    Document &d;
    Display &v;
    void *device = nullptr;
    QMediaPlayer player;
    double renderDuration = 0, renderOffset = 0;
    QSoundEffect beatClick, accentClick;
    QVector<QPair<double, bool>> clicks;
    int clickCursor = 0;
    QElapsedTimer elapsed;
    QTimer timer, preview;
    QVector<Span> spans;
    struct Event
    {
        double ms;
        int message;
        int noteId = 0;
        int sample = -1; // -1 MIDI, -2 sampler control, otherwise a bank index
    };
    QVector<Event> events;
    int cursor = 0, section = 0, paused = -1, origin = 0;
    void send(int message);
    void silence();
    void schedule();
    void dispatch(double ms);
    void advance();
};
} // namespace mt
