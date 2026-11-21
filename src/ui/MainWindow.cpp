#include "MainWindow.h"

namespace cueba::ui {

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("Cueba - Libre"));
    resize(1280, 800);
}

} // namespace cueba::ui
