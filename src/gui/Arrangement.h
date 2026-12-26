#pragma once
#include "Score.h"

namespace mt
{
Track renderSource(Track source, const QSet<int> &selection);
QVector<Span> arrangementTimeline(const Score &score, const Track &track, int from = 0);
QJsonObject renderRequest(const Score &score, const Track &track, const QString &style, int creativity);
}
