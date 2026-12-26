#include "notation.h"
#include <sstream>

// Keep the decoder's original timestamps before ABC quantisation.
static bool timedEvents(const std::vector<NotEvent> &events, double duration, const NotTables &,
                        bool, std::string *output, std::string *)
{
    std::ostringstream rows;
    rows.precision(12);
    int beats = 0, unit = 0;
    for (const auto &event : events)
    {
        if (event.has_meter)
        {
            beats = event.meter_num;
            unit = event.meter_den;
        }
        if (event.eighth >= 0 && beats && unit && event.eighth * unit % 8 == 0)
            rows << "beat " << event.time << ' ' << 1 + event.eighth * unit / 8 << ' ' << beats << ' ' << unit << '\n';
        for (const auto &note : event.melody)
            rows << "note " << event.time << ' ' << std::min(note.end_time, duration) << ' '
                 << note.pitch << ' ' << note.track << '\n';
    }
    const char *names[] = {"chords", "keys", "structures"};
    for (int field = 0; field < 3; ++field)
        for (const auto &interval : not_intervals(events, field, duration))
            rows << names[field] << ' ' << interval.start << ' ' << interval.end << ' ' << interval.label << '\n';
    *output = rows.str();
    return !output->empty();
}

// Reuse the upstream CLI, model loading and window stitching unchanged.
#define notation_abc timedEvents
#include "tools/yue-transcribe.cpp"
#undef notation_abc
