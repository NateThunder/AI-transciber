#pragma once
#include "Document.h"

namespace mt
{
struct ScoreEdit
{
    int part = -1, first = 0, limit = 0;
    QSet<int> ids, changed;
    Score original, proposed;
    QString capture(Document &doc);
    QString prepare(QString reply);
    bool apply(Document &doc);
};
} // namespace mt
