#pragma once

#include <QMainWindow>

namespace cueba::ui {

// Fenêtre principale. Phase 0 : volontairement vide (aucune fonctionnalité).
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
};

} // namespace cueba::ui
