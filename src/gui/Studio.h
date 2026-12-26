#pragma once
#include "Document.h"
#include "ScoreEdit.h"
#include <QtWidgets>

namespace mt
{
class Studio : public QDockWidget
{
    Q_OBJECT
  public:
    Studio(Document &document, QMainWindow *parent);
    ~Studio() override;
    bool confirmClose();
    void refreshTunings();
    void chooseAudio();
    QSpinBox *spanControl() const { return span; }
    QComboBox *fretMode = new QComboBox;
    QWidget *transcriptionPage;
  signals:
    void openScore(QString path, int span);

  protected:
    bool eventFilter(QObject *object, QEvent *event) override;

  private:
    Document &doc;
    ScoreEdit edit;
    bool editing = false;
    QSettings settings{QSettings::defaultFormat(), QSettings::UserScope, "MT", "Editor"};
    QString root, job, chatProgram;
    QProcess worker, assistant;
    QTemporaryDir chatDir;
    QByteArray output;
    QStringList arguments, history;
    bool preferTab = false;
    int resultSpan = -1;
    QSpinBox *span = new QSpinBox;
    bool downloading = false, cancelling = false;
    QWidget *form = new QWidget;
    QLineEdit *source = new QLineEdit, *destination = new QLineEdit;
    QCheckBox *lead = new QCheckBox("Lead sheet"), *band = new QCheckBox("Full band"),
              *tab = new QCheckBox("Guitar / bass TAB"), *guitar = new QCheckBox("Guitar score · TabSampler"),
              *preview = new QCheckBox("First 30 seconds"), *rhythm = new QCheckBox("Rhythm guitar only"),
              *techniques = new QCheckBox("Infer techniques"), *clean = new QCheckBox("Hide review markers");
    QComboBox *tuning = new QComboBox, *results = new QComboBox;
    QMap<QString, QComboBox *> choices;
    QSpinBox *tempo = new QSpinBox, *capo = new QSpinBox, *frets = new QSpinBox;
    QPushButton *start = new QPushButton("Create score"), *cancel = new QPushButton("Cancel"),
                *open = new QPushButton("Open in MT"), *folder = new QPushButton("Results folder");
    QProgressBar *progress = new QProgressBar;
    QLabel *status = new QLabel;
    QPlainTextEdit *log = new QPlainTextEdit;
    QWidget *transcriber();
    QWidget *chat();
    void run();
    void launch(QStringList args);
    void readOutput(bool flush = false);
    void finish(int code);
    void setBusy(bool value);
    void showResults();
    void locate();
};
} // namespace mt
