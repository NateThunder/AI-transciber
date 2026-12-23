#pragma once
#include "Score.h"

class QWidget;
namespace mt
{
class Transport;
bool editTuning(QWidget *parent, Track &track, Transport &transport, bool create);

struct Preset
{
    QString name;
    QVector<int> pitches;
    bool bass = false;
};

inline QVector<Preset> presets()
{
    QVector<Preset> list{
        {"Standard", standard},
        {"Drop D", {64,59,55,50,45,38}},
        {"DADGAD", {62,57,55,50,45,38}},
        {"D standard", {62,57,53,48,43,38}},
        {"Open G", {62,59,55,50,43,38}},
        {"Open D", {62,57,54,50,45,38}},
        {"Baritone B", {59,54,50,45,40,35}},
        {"George Van Eps (low A)", {64,59,55,50,45,40,33}},
        {"Hybrid D standard (low G)", {62,57,53,48,43,38,31}},
        {"Standard 7", {64,59,55,50,45,40,35}},
        {"Standard 8", {64,59,55,50,45,40,35,30}},
        {"Standard bass", {43,38,33,28}, true},
        {"Standard bass 5", {43,38,33,28,23}, true},
        {"Standard bass 6", {48,43,38,33,28,23}, true}
    };
    QSettings settings(QSettings::defaultFormat(), QSettings::UserScope, "MT", "Editor");
    for (const auto &entry : settings.value("tunings").toList())
    {
        auto map = entry.toMap();
        Preset preset{map["name"].toString(), {}, map["bass"].toBool()};
        for (const auto &pitch : map["pitches"].toList())
            preset.pitches.append(pitch.toInt());
        if (!preset.pitches.isEmpty() && preset.pitches.size() <= maxStrings &&
            std::all_of(preset.pitches.cbegin(), preset.pitches.cend(), [](int p) { return p >= 0 && p <= 127; }))
            list.append(preset);
    }
    return list;
}

inline QString pitchList(const QVector<int> &pitches, bool flats = false)
{
    QStringList names;
    for (int p : pitches)
        names << pitchName(p, flats);
    return names.join(" ");
}
} // namespace mt
