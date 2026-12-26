#include "Transport.h"
#include "Arrangement.h"
#include <windows.h>
#include <mmsystem.h>
namespace mt
{
Transport::Transport(Document &doc, Display &display) : d(doc), v(display)
{
    HMIDIOUT output{};
    if (midiOutOpen(&output, MIDI_MAPPER, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR)
        device = output;
    connect(&jazz, &JazzSampler::changed, this, [this] {
        if (waitingForBank && !jazz.isLoading())
        {
            waitingForBank = false;
            toggle();
        }
    });
    player.setAudioOutput(&audio);
    connect(&player, &QMediaPlayer::mediaStatusChanged, this, [this](QMediaPlayer::MediaStatus status) {
        if (!original || renderDuration <= 0)
            return;
        if (status == QMediaPlayer::LoadedMedia)
            player.setPosition(qRound64(player.duration() * renderOffset / renderDuration));
        if (status == QMediaPlayer::EndOfMedia && playing())
        {
            stop();
            if (loop)
                QTimer::singleShot(0, this, [this] { if (!playing() && loop && original) toggle(); });
        }
    });
    beatClick.setSource(QUrl("qrc:/click.wav"));
    accentClick.setSource(QUrl("qrc:/click-accent.wav"));
    beatClick.setVolume(0.45);
    accentClick.setVolume(0.65);
    timer.setTimerType(Qt::PreciseTimer);
    timer.setInterval(5);
    preview.setSingleShot(true);
    connect(&timer, &QTimer::timeout, this, &Transport::advance);
    connect(&preview, &QTimer::timeout, this, &Transport::silence);
    connect(&d, &Document::changed, this, &Transport::stop);
    connect(&d, &Document::moved, this, &Transport::stop);
    connect(&d, &Document::preview, this, [this](int pitch, int velocity) {
        audition(pitch, d.track().program, velocity, d.track().drums);
    });
    connect(&player, &QMediaPlayer::errorOccurred, this, [this] {
        stop();
        d.report(player.errorString());
    });
}
void Transport::audition(int pitch, int program, int velocity, bool drums)
{
    if (playing())
        stop();
    if (preview.isActive())
        silence();
    if (!drums && program == 26 && jazz.ready())
    {
        int string = -1;
        bool harmonic = false;
        for (const auto &note : std::as_const(d.track().notes))
            if (d.selection.contains(note.id) && note.pitch == pitch)
            {
                string = note.string;
                harmonic = note.technique.contains("harmonic", Qt::CaseInsensitive);
                pitch = d.track().playbackPitch(note);
                break;
            }
        int sample = jazz.select(pitch, string, harmonic);
        if (sample >= 0 && jazz.start())
        {
            jazz.message(0x90 | (pitch << 8) | (qBound(1, velocity, 127) << 16), 1, sample);
            preview.start(500);
            return;
        }
    }
    if (!device)
    {
        HMIDIOUT output{};
        if (midiOutOpen(&output, MIDI_MAPPER, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR)
        {
            d.report("Cannot preview note. MIDI output unavailable.");
            return;
        }
        device = output;
    }
    auto output = static_cast<HMIDIOUT>(device);
    const int channel = drums ? 9 : 0;
    if ((!drums && midiOutShortMsg(output, 0xc0 | (program << 8)) != MMSYSERR_NOERROR) ||
        midiOutShortMsg(output, 0x90 | channel | (pitch << 8) | (velocity << 16)) != MMSYSERR_NOERROR)
    {
        d.report("MIDI output failed to play the preview.");
        return;
    }
    preview.start(500);
}
Transport::~Transport()
{
    stop();
    if (device)
        midiOutClose(static_cast<HMIDIOUT>(device));
}
void Transport::send(int message)
{
    if (device)
        midiOutShortMsg(static_cast<HMIDIOUT>(device), message);
}
void Transport::silence()
{
    jazz.stop();
    sampling = false;
    if (device)
        midiOutReset(static_cast<HMIDIOUT>(device));
}
void Transport::stop()
{
    waitingForBank = false;
    beatClick.stop();
    accentClick.stop();
    timer.stop();
    preview.stop();
    player.stop();
    silence();
    v.sounding.clear();
    v.midiPlayback = false;
    paused = v.playhead = -1;
    emit position();
}
void Transport::rewind()
{
    stop();
    d.locate(0, v.showTab(d.track()) ? d.string : d.pitch, v.showTab(d.track()));
}
QString Transport::audioFile() const
{
    return d.track().arrangement ? d.track().renderPath : d.score.audio;
}

void Transport::switchAudio(bool enabled)
{
    bool resume = playing();
    int tick = v.playhead;
    stop();
    original = enabled;
    if (d.track().arrangement && tick >= 0)
    {
        paused = v.playhead = tick;
        if (resume)
            toggle();
        else
            emit position();
    }
}

void Transport::toggle()
{
    if (waitingForBank)
    {
        stop();
        return;
    }
    if (!original && !playing() && jazz.isLoading() && !d.track().arrangement &&
        std::any_of(d.score.tracks.cbegin(), d.score.tracks.cend(), [](const Track &t) {
            return !t.mute && JazzSampler::matches(t);
        }))
    {
        waitingForBank = true;
        emit position();
        return;
    }
    if (playing())
    {
        int tick = v.playhead;
        auto sounding = v.sounding;
        stop();
        v.sounding = sounding;
        v.midiPlayback = !original;
        paused = tick;
        v.playhead = tick;
        emit position();
        return;
    }
    if (original && !QFileInfo::exists(audioFile()))
    {
        d.report("Attach a WAV or MP3 first.");
        return;
    }
    preview.stop();
    silence();
    origin = paused >= 0 ? paused : d.tick;
    if (paused < 0)
        for (const auto &n : std::as_const(d.track().notes))
            if (d.selection.contains(n.id) && n.tick == d.tick)
                origin = qMin(origin, n.start());
    v.midiPlayback = !original;
    v.sounding.clear();
    spans = d.track().arrangement ? arrangementTimeline(d.score, d.track(), origin) : timeline(d.score, origin);
    if (spans.isEmpty())
        return;
    cursor = section = 0;
    clicks.clear();
    clickCursor = 0;
    for (const auto &span : spans)
    {
        const int bar = d.score.barAt(span.first);
        const int start = d.score.boundaries[bar];
        const int beat = quarter * 4 / d.score.bars[bar].unit;
        for (int tick = start; tick < span.last; tick += beat)
            if (tick >= span.first)
                clicks.append({span.ms + (tick - span.first) * 60000. / (quarter * span.bpm), tick == start});
    }
    renderDuration = 0;
    if (original && d.track().arrangement)
    {
        renderDuration = arrangementTimeline(d.score, d.track()).last().until;
        renderOffset = renderDuration - spans.last().until;
        player.setSource(QUrl::fromLocalFile(audioFile()));
        if (player.duration() > 0)
            player.setPosition(qRound64(player.duration() * renderOffset / renderDuration));
        player.play();
    }
    else if (original)
    {
        player.setSource(QUrl::fromLocalFile(d.score.audio));
        double offset = 0;
        for (auto span : timeline(d.score))
            if (origin >= span.first && origin < span.last)
            {
                offset = span.ms + (origin - span.first) * 60000. / (span.bpm * quarter);
                break;
            }
        player.setPosition(qRound64(offset));
        player.play();
    }
    else
    {
        schedule();
        if (!device && !sampling)
        {
            d.report("MIDI output unavailable.");
            return;
        }
    }
    elapsed.start();
    timer.start();
    if (original && renderDuration > 0)
    {
        v.playhead = spans.first().first;
        emit position();
    }
    advance();
}

void Transport::schedule()
{
    events.clear();
    int melodic = 0;
    const auto &active = d.score.tracks.at(d.part);
    for (const auto &track : std::as_const(d.score.tracks))
    {
        if (track.mute || track.arrangement != active.arrangement || (track.arrangement && &track != &active))
            continue;
        const bool sampled = jazz.accepts(track) && jazz.start();
        sampling |= sampled;
        const int control = sampled ? -2 : -1;
        int channel = track.drums ? 9 : melodic++ % 15;
        if (!track.drums && channel >= 9)
            ++channel;
        send(0xc0 | channel | (track.program << 8));
        send(0xb0 | channel | (121 << 8));
        auto notes = track.notes;
        for (auto &note : notes)
        {
            if (written)
                note.offset = note.gate = 0;
            else if (note.sourceTick >= 0)
            {
                note.tick = note.sourceTick;
                note.length = note.sourceLength;
                note.velocity = note.sourceVelocity;
                note.offset = note.gate = 0;
                note.technique.clear();
                note.tie = false;
            }
        }
        std::sort(notes.begin(), notes.end(), [](auto &a, auto &b) { return a.tick < b.tick; });
        QHash<int, int> tied;
        QHash<int, QVector<Note>> continuations;
        QHash<int, int> nextOnString;
        QHash<int, int> following;
        for (int i = int(notes.size()) - 1; i >= 0; --i)
        {
            auto &note = notes[i];
            if (note.string < 0)
                continue;
            int key = note.voice * maxStrings + note.string;
            if (nextOnString.contains(key))
                following[i] = nextOnString[key];
            nextOnString[key] = i;
        }
        for (int i = 0; i < notes.size(); ++i)
        {
            auto &n = notes[i];
            int key = (n.voice * 128 + n.pitch) * (maxStrings + 1) + n.string + 1;
            int prior = tied.value(key, -1);
            if (prior >= 0 && notes[prior].tick + notes[prior].length == n.tick)
            {
                auto &head = notes[prior];
                continuations[head.id].append(n);
                head.length += n.length;
                head.gate = n.gate;
                n.velocity = 0;
            }
            else
                prior = i;
            tied[key] = n.tie ? prior : -1;
        }
        for (int i = 0; i < spans.size(); ++i)
        {
            auto span = spans[i];
            auto time = [&](int tick) {
                int k = i;
                while (k + 1 < spans.size() && tick > spans[k].last && spans[k].last == spans[k + 1].first)
                    ++k;
                if (k + 1 < spans.size() && spans[k].last != spans[k + 1].first)
                    tick = qMin(tick, spans[k].last);
                return qMax(0., spans[k].ms + (tick - spans[k].first) * 60000. / (quarter * spans[k].bpm));
            };
            auto it = i == 0 ? notes.cbegin()
                             : std::lower_bound(notes.cbegin(), notes.cend(), span.first,
                                                [](auto &n, int tick) { return n.tick < tick; });
            for (; it != notes.cend() && it->tick < span.last; ++it)
            {
                const auto &n = *it;
                if (!n.velocity)
                    continue;
                int start = n.start(), end = start + n.duration();
                if (n.hasEffect("Staccato"))
                    end = start + qMax(1, n.duration() / 2);
                if (end <= span.first && i == 0)
                    continue;
                int velocity = n.velocity;
                if (n.hasEffect("Accent"))
                    velocity += 16;
                if (n.hasEffect("Heavy accent"))
                    velocity += 32;
                if (n.hasEffect("Ghost note"))
                    velocity /= 2;
                if (n.hasEffect("Dead note") || n.hasEffect("Palm mute"))
                    end = qMin(end, start + 60);
                int pitch = track.playbackPitch(n);
                if (n.hasEffect("Slap") || n.hasEffect("Pop"))
                    velocity += 18;
                if (n.hasEffect("Tapping"))
                    velocity += 8;
                auto next = following.value(int(it - notes.cbegin()), -1);
                if (next >= 0 && n.hasEffect("Let ring"))
                    end = qMax(end, notes[next].start());
                if (next >= 0 && notes[next].start() <= end + 30 &&
                    (n.hasEffect("Hammer-on") || n.hasEffect("Pull-off")))
                    end = qMax(start + 1, notes[next].start() + 8);
                auto playNote = [&](int from, int to, int value) {
                    const bool harmonic = n.technique.contains("harmonic", Qt::CaseInsensitive);
                    const int sample = sampled ? jazz.select(value, n.string, harmonic) : -1;
                    events.append({time(from), 0x90 | channel | (value << 8) | (qBound(1, velocity, 127) << 16), n.id, sample});
                    events.append({time(to), 0x80 | channel | (value << 8), n.id, sample});
                };
                if (n.hasEffect("Grace note") && end - start > 1)
                {
                    int graceEnd = start + qBound(1, (end - start) / 4, 60);
                    playNote(start, graceEnd, qMax(0, pitch - 1));
                    start = graceEnd;
                }
                if (n.hasEffect("Fade in"))
                {
                    for (int j = 0; j <= 8; ++j)
                    {
                        int volume = 15 + 14 * j;
                        events.append({time(start + (end - start) * j / 8), 0xb0 | channel | (11 << 8) | (volume << 16), 0, control});
                    }
                }
                if (n.hasEffect("Trill") || n.hasEffect("Tremolo picking"))
                {
                    for (int t = start; t < end; t += 60)
                    {
                        int interval = n.hasEffect("Trill") && (t - start) / 60 % 2 ? 2 : 0;
                        playNote(t, qMin(end, t + 60), qMin(127, pitch + interval));
                    }
                }
                else
                    playNote(start, end, pitch);
                // Change the highlighted note at a written tie without retriggering the MIDI pitch.
                if (continuations.contains(n.id))
                {
                    int priorId = n.id;
                    for (const auto &part : std::as_const(continuations[n.id]))
                    {
                        if (part.tick >= end)
                            break;
                        events.append({time(part.tick), 0, -priorId});
                        events.append({time(part.tick), 0, part.id});
                        priorId = part.id;
                    }
                    events.append({time(end), 0, -priorId});
                }
                if (n.hasEffect("Bend") || n.hasEffect("Slide") || n.hasEffect("Vibrato") ||
                    n.hasEffect("Tremolo bar"))
                {
                    for (int j = 1; j < 16; ++j)
                    {
                        int wheel =
                            8192 + (n.hasEffect("Bend") ? 500 * j : 0);
                        if (n.hasEffect("Tremolo bar"))
                            wheel = 8192 - 960 * qMin(j, 16 - j);
                        if (n.hasEffect("Slide") && next >= 0)
                            wheel = 8192 + qBound(-2, track.playbackPitch(notes[next]) - pitch, 2) * 256 * j;
                        if (n.hasEffect("Vibrato"))
                            wheel = qBound(0, wheel + qRound(1000 * std::sin(j * 1.6)), 16383);
                        events.append({time(start + (end - start) * j / 16),
                                       0xe0 | channel | ((wheel & 127) << 8) | ((wheel >> 7) << 16), 0, control});
                    }
                    events.append({time(end), 0xe0 | channel | (64 << 16), 0, control});
                }
            }
            for (auto c : track.controls)
                if (c.tick >= span.first && c.tick < span.last)
                {
                    int value = c.value + 8192;
                    int msg = c.number < 0 ? 0xe0 | ((value & 127) << 8) | ((value >> 7) << 16)
                                           : 0xb0 | (c.number << 8) | (c.value << 16);
                    events.append({time(c.tick), msg | channel, 0, control});
                }
        }
    }
    std::stable_sort(events.begin(), events.end(), [](auto a, auto b) { return a.ms < b.ms; });
}
void Transport::dispatch(double ms)
{
    while (cursor < events.size() && events[cursor].ms <= ms)
    {
        const auto &event = events[cursor++];
        if (!event.message)
        {
            if (event.noteId < 0)
                v.sounding.remove(-event.noteId);
            else
                v.sounding.insert(event.noteId);
            continue;
        }
        if (event.sample == -1)
            send(event.message);
        else
            jazz.message(event.message, event.noteId, event.sample);
        if (event.noteId)
        {
            if ((event.message & 0xf0) == 0x90)
                v.sounding.insert(event.noteId);
            else
                v.sounding.remove(event.noteId);
        }
    }
}

void Transport::advance()
{
    auto ms = elapsed.elapsed();
    if (original && renderDuration > 0)
    {
        if (player.duration() <= 0)
            return;
        ms = qMax<qint64>(0, qRound64(player.position() * renderDuration / player.duration() - renderOffset));
    }
    while (clickCursor < clicks.size() && clicks[clickCursor].first <= ms)
    {
        const auto click = clicks[clickCursor++];
        if (metronome && ms - click.first < 100)
            (click.second ? accentClick : beatClick).play();
    }
    while (section < spans.size() && ms >= spans[section].until)
        ++section;
    if (section >= spans.size())
    {
        if (!original && !events.isEmpty() && ms < events.last().ms)
        {
            dispatch(ms);
            emit position();
            return;
        }
        stop();
        if (loop)
            toggle();
        return;
    }
    const auto &span = spans[section];
    if (!original)
        dispatch(ms);
    v.playhead = span.first + int((ms - span.ms) * quarter * span.bpm / 60000.);
    emit position();
}
} // namespace mt
