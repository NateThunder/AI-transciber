#pragma once
#include "Document.h"
#include <QtWidgets>
#include <QtNetwork>

namespace mt
{
QString applyAgentEdit(Document &document, const QJsonObject &edit);
class AgentPanel : public QDockWidget
{
public:
    AgentPanel(Document &document, QMainWindow *window);
private:
    Document &doc;
    QNetworkAccessManager network;
    QComboBox *model;
    QLineEdit *key;
    QTextEdit *chat, *input;
    QPushButton *send, *stop;
    QStackedWidget *actions;
    QJsonArray history;
    QTimer bridgeTimer;
    QString bridgePath, snapshotToken;
    QJsonObject context() const;
    void submit();
    void refreshModels();
    void bridge();
    void log(QString speaker, QString message);
};
}
