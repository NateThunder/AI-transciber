#pragma once
#include "Score.h"

namespace mt
{
// Written lengths in MT ticks. A zero tuplet denotes ordinary time.
struct WrittenDuration
{
    int ticks;
    bool dotted = false;
    int tuplet = 0;
    int flags() const;
};
WrittenDuration writtenDuration(int length, int tuplet = 0);

struct StaffRhythm
{
    QVector<Note> notes;
    QMap<int, int> rests;
    QVector<int> beats;
    QHash<int, int> nextPitch;
    QSet<int> splitIds;
    void rebuild(const Score &score, const Track &track);
    int adjacent(int tick, int direction, int step, int end) const;
    int beatAt(int tick) const;
};
} // namespace mt
