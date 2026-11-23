#pragma once

// Choix de disposition pour un dépôt de plusieurs fichiers (GD3, phase 3 étape 7) : cues
// indépendantes, groupe séquentiel, groupe parallèle, ou à la fin du groupe sélectionné. Les
// fichiers refusés sont listés avec leur raison. La boîte ne crée rien : MainWindow exécute la
// commande (une seule annulation).

#include <QDialog>
#include <QStringList>

#include <optional>

class QButtonGroup;

namespace cueba::ui {

enum class FileDropChoice { Independent, SequentialGroup, ParallelGroup, IntoSelectedGroup };

struct FileDropRequest {
    QStringList accepted;  // noms des fichiers qui deviendront des cues
    QStringList refused;   // un message par fichier refusé (avec son nom)
    QString selectedGroup; // libellé du groupe sélectionné ; vide : quatrième choix indisponible
};

class FileDropDialog : public QDialog {
    Q_OBJECT
public:
    explicit FileDropDialog(const FileDropRequest& request, QWidget* parent = nullptr);
    FileDropChoice choice() const;
    void setChoice(FileDropChoice choice); // tests

private:
    QButtonGroup* m_group = nullptr;
};

} // namespace cueba::ui
