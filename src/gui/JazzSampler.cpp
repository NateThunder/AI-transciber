#include "JazzSampler.h"
#include <QMediaDevices>
#include <QtEndian>
#include <cmath>

namespace mt
{
QString JazzSampler::discover()
{
    QDir base(QCoreApplication::applicationDirPath());
    base.cdUp();
    base.cdUp();
    base.cdUp();
    const QString suffix =
        "/Guitar Pro 8/Soundbanks/com.arobas-music.soundbank.standard/banks/Jazz-Guitar.gp7bank";
    return base.absolutePath() + suffix;
}

bool JazzSampler::readBank(const QString &file)
{
    QFile input(file);
    if (!input.open(QIODevice::ReadOnly) || input.size() > 32 * 1024 * 1024)
        return false;
    const auto bytes = input.readAll();
    if (bytes.size() < 25 || !bytes.startsWith("AMARCHIVE"))
        return false;
    const char *data = bytes.constData();
    auto word = [data](qsizetype i) { return qFromLittleEndian<quint32>(data + i); };
    const auto count = word(13);
    const qsizetype end = 25LL + word(17);
    if (word(9) != 1 || word(21) != 25 || count > 1024 || end > bytes.size())
        return false;
    QHash<QString, QByteArray> files;
    qsizetype offset = 25;
    quint64 total = 0;
    for (quint32 i = 0; i < count; ++i)
    {
        if (offset + 13 > end)
            return false;
        const auto start = qFromLittleEndian<quint64>(data + offset);
        const auto size = word(offset + 8);
        offset += 12;
        const auto next = bytes.indexOf(char(0), offset);
        if (next < offset || next >= end || start < quint64(end) || start > quint64(bytes.size()) ||
            size > bytes.size() - qsizetype(start))
            return false;
        const auto name = QString::fromUtf8(data + offset, next - offset);
        if (files.contains(name) || (total += size) > quint64(bytes.size()))
            return false;
        files.insert(name, bytes.sliced(start, size));
        offset = next + 1;
    }
    if (offset != end)
        return false;
    QXmlStreamReader xml(files.value("Samples.xml"));
    if (!xml.readNextStartElement() || xml.name() != u"SoundBank" ||
        xml.attributes().value("id") != u"Jazz-Guitar")
        return false;
    QStringList path;
    int pitch = -1, string = -1;
    QSet<QString> used;
    while (!xml.atEnd())
    {
        xml.readNext();
        if (xml.isEndElement() && xml.name() == u"Node" && !path.isEmpty())
            path.removeLast();
        if (!xml.isStartElement())
            continue;
        const auto attr = xml.attributes();
        if (xml.name() == u"Node")
            path.append(attr.value("class").toString());
        else if (xml.name() == u"Sample")
        {
            pitch = attr.value("midi").toInt();
            // Bank numbers run from low E to high E. MT indexes from high E.
            string = 6 - attr.value("string").toInt();
        }
        else if (xml.name() == u"Wave" && attr.value("pickup") == u"neck" &&
                 (path.contains("natural") || path.contains("pick")))
        {
            const auto name = attr.value("file").toString();
            const auto ogg = files.value(name);
            if (pitch < 1 || pitch > 127 || string < 0 || string >= 6 || !ogg.startsWith("OggS") ||
                used.contains(name) || samples.size() >= 64)
                return false;
            used.insert(name);
            samples.append(Sample{pitch, string, path.contains("natural"), ogg});
        }
    }
    for (int s = 0; s < 6; ++s)
        for (bool harmonic : {false, true})
            if (select(64, s, harmonic) < 0)
                return false;
    return !xml.hasError();
}

void JazzSampler::load(const QString &file)
{
    stop();
    delete decoder.data();
    samples.clear();
    current = 0;
    loading = false;
    if (file.isEmpty())
    {
        description = "Windows MIDI";
        emit changed();
        return;
    }
    if (!readBank(file))
        return fail("Cannot read Jazz-Guitar.gp7bank");
    loading = true;
    description = "Loading Jazz Guitar";
    emit changed();
    decodeNext();
}

void JazzSampler::fail(const QString &reason)
{
    stop();
    loading = false;
    if (decoder)
    {
        decoder->disconnect(this);
        decoder->deleteLater();
        decoder = nullptr;
    }
    samples.clear();
    description = reason + " - using MIDI";
    emit changed();
}

void JazzSampler::decodeNext()
{
    if (current == samples.size())
    {
        loading = false;
        description = QString("Jazz Guitar ready (%1 samples)").arg(current);
        emit changed();
        return;
    }
    auto *reader = new QAudioDecoder(this);
    decoder = reader;
    auto *source = new QBuffer(reader);
    source->setData(samples[current].ogg);
    source->open(QIODevice::ReadOnly);
    QAudioFormat mono;
    mono.setSampleRate(44100);
    mono.setChannelCount(1);
    mono.setSampleFormat(QAudioFormat::Float);
    reader->setAudioFormat(mono);
    reader->setSourceDevice(source);
    connect(reader, &QAudioDecoder::bufferReady, this, [this, reader, mono] {
        const auto buffer = reader->read();
        auto &pcm = samples[current].pcm;
        if (!buffer.isValid() || buffer.format() != mono || pcm.size() + buffer.frameCount() > 44100 * 20)
            return fail("Invalid Jazz Guitar audio");
        const auto *p = buffer.constData<float>();
        const auto start = pcm.size();
        pcm.resize(start + buffer.frameCount());
        std::copy_n(p, buffer.frameCount(), pcm.data() + start);
    });
    connect(reader, qOverload<QAudioDecoder::Error>(&QAudioDecoder::error), this,
            [this, reader](auto) { fail(reader->errorString()); });
    connect(reader, &QAudioDecoder::finished, this, [this, reader] {
        auto &s = samples[current];
        float peak = 0;
        for (float f : std::as_const(s.pcm))
            peak = std::max(peak, std::abs(f));
        if (peak < 0.0001f || !std::isfinite(peak))
            return fail("Silent Jazz Guitar sample");
        s.gain = 0.48f / peak;
        s.ogg.clear();
        ++current;
        reader->disconnect(this);
        reader->deleteLater();
        decoder = nullptr;
        QTimer::singleShot(0, this, [this] {
            if (loading && !decoder)
                decodeNext();
        });
    });
    QTimer::singleShot(10000, reader, [this, reader] {
        if (decoder == reader)
            fail("Jazz Guitar decoder timed out");
    });
    reader->start();
}

int JazzSampler::select(int pitch, int string, bool harmonic) const
{
    int best = -1, distance = INT_MAX;
    for (int i = 0; i < samples.size(); ++i)
    {
        const auto &s = samples[i];
        if (s.harmonic != harmonic || (string >= 0 && s.string != string))
            continue;
        int delta = std::abs(s.pitch - pitch);
        if (delta < distance)
        {
            best = i;
            distance = delta;
        }
    }
    return best;
}

bool JazzSampler::start()
{
    if (!ready())
        return false;
    if (sink)
        return true;
    const auto device = QMediaDevices::defaultAudioOutput();
    QAudioFormat format;
    format.setSampleRate(device.preferredFormat().sampleRate());
    format.setChannelCount(2);
    format.setSampleFormat(QAudioFormat::Float);
    if (device.isNull() || !device.isFormatSupported(format))
        return false;
    rate = format.sampleRate();
    sink = std::make_unique<QAudioSink>(device, format);
    sink->setBufferFrameCount(rate / 25);
    sink->start([this](QSpan<float> frames) { mix(frames); });
    if (sink->error() != QtAudio::NoError)
    {
        stop();
        return false;
    }
    return true;
}

void JazzSampler::stop()
{
    if (sink)
        sink->reset();
    sink.reset();
    clickVoice = {};
    voices = {};
    channels = {};
}

void JazzSampler::message(int midi, int id, int sample)
{
    QMutexLocker lock(&mutex);
    const int ch = midi & 15, a = (midi >> 8) & 127, b = (midi >> 16) & 127;
    auto &channel = channels[ch];
    switch (midi & 0xf0)
    {
    case 0x90: {
        if (sample < 0 || sample >= samples.size())
            return;
        const auto &s = samples.at(sample);
        auto it = std::find_if(voices.begin(), voices.end(), [](auto &v) { return !v.sample; });
        if (it == voices.end())
            it = std::max_element(voices.begin(), voices.end(),
                                  [](auto &x, auto &y) { return x.position < y.position; });
        *it = {id, ch, &s, 0, 44100. / rate * std::exp2((a - s.pitch) / 12.), s.gain * b / 127.f, -1};
        break;
    }
    case 0x80:
        for (auto &voice : voices)
            if (voice.sample && voice.channel == ch && voice.id == id && voice.release < 0)
                voice.release = rate / 20;
        break;
    case 0xe0:
        channel.bend = std::exp2(((a + b * 128) - 8192) / (8192. * 6));
        break;
    case 0xb0:
        if (a == 11)
            channel.expression = b / 127.f;
        if (a == 7)
            channel.volume = b / 127.f;
        break;
    }
}

void JazzSampler::click(bool accented)
{
    QMutexLocker lock(&mutex);
    clickVoice = {0, accented};
}

void JazzSampler::mix(QSpan<float> stereo)
{
    std::fill(stereo.begin(), stereo.end(), 0.f);
    if (!mutex.tryLock())
        return;
    for (auto &voice : voices)
    {
        if (!voice.sample)
            continue;
        const auto &pcm = voice.sample->pcm;
        const auto &channel = channels[voice.channel];
        const float gain = voice.level * channel.expression * channel.volume;
        for (qsizetype i = 0; i + 1 < stereo.size(); i += 2)
        {
            const auto pos = qsizetype(voice.position);
            if (pos + 1 >= pcm.size() || voice.release == 0)
            {
                voice.sample = nullptr;
                break;
            }
            const float envelope = voice.release < 0 ? 1.f : float(voice.release--) / (rate / 20);
            const float value = std::lerp(pcm[pos], pcm[pos + 1], float(voice.position - pos)) * gain * envelope;
            stereo[i] += value;
            stereo[i + 1] += value;
            voice.position += voice.step * channel.bend;
        }
    }
    clickVoice.mix(stereo, rate);
    mutex.unlock();
    for (auto &f : stereo)
        f = std::clamp(f, -1.f, 1.f);
}
} // namespace mt
