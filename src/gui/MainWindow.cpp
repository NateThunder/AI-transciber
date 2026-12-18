#include "MainWindow.h"

#include <QLabel>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle("MT Application");
    resize(1100, 720);

    auto *title = new QLabel("MT Application", this);
    title->setAlignment(Qt::AlignCenter);
    title->setStyleSheet("background: #191b1d; color: #ffbf55; font: 24pt 'Segoe UI';");
    setCentralWidget(title);
}
