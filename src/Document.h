#pragma once
#include "Score.h"

namespace mt
{
class Document : public QObject
{
    Q_OBJECT
  public:
    Score score;
    QString path;
    int part = 0, tick = 0, string = 0, pitch = 64, voice = 1, length = quarter, grid = 120;
    int velocity = 96, tuplet = 0;
    int entryLength(int at) const { return tupletLength(at, length, tuplet); }
    bool tab = true, freeTime = false;
    QSet<int> selection;
    Track &track()
    {
        return score.tracks[part];
    }
    int editRevision() const { return revision; }
    bool dirty() const
    {
        return revision != saved;
    }
    bool canUndo() const
    {
        return !past.isEmpty();
    }
    bool canRedo() const
    {
        return !future.isEmpty();
    }
    void replace(Score data, QString filename = {}, bool imported = false);
    bool save(const QString &filename);
    void undo(bool redo = false);
    void select(int id, bool extend = false);
    void locate(int time, int row, bool inTab);
    void erase(bool rest = false);
    void enter(int fret, int requested, bool merge = false);
    void editNotes(const std::function<void(Note &)> &action, bool optimise = false);
    void change(const std::function<void()> &action, bool merge = false, bool automatic = false);
    void overwriteRoll(Track &partTrack, int &nextId) const;
    void moveString(int step);
    void editRoll(const std::function<void()> &action);
    void optimiseSelection();
    void add(Note note);
    void report(QString message)
    {
        emit warning(message);
    }
  signals:
    void replaced();
    void changed();
    void moved();
    void warning(QString);
    void preview(int pitch, int velocity = 90);

  private:
    void overwriteNotes(Track &partTrack, int &nextId, bool byString) const;
    struct State
    {
        Score score;
        int part, tick, revision;
        QSet<int> selection;
    };
    QVector<State> past, future;
    int revision = 0, saved = 0, counter = 0;
    State state() const
    {
        return {score, part, tick, revision, selection};
    }
    void restore(const State &s);
};
} // namespace mt
