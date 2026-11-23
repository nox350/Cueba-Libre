#include "FileDropDialog.h"

#include "Theme.h"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QDialogButtonBox>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QVBoxLayout>

namespace cueba::ui {

FileDropDialog::FileDropDialog(const FileDropRequest& request, QWidget* parent) : QDialog(parent)
{
    setObjectName(QStringLiteral("fileDropDialog"));
    setWindowTitle(QStringLiteral("Déposer %1 fichiers").arg(request.accepted.size()));
    setMinimumWidth(480);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(QStringLiteral("%1 fichiers deviendront des cues Audio :").arg(request.accepted.size()), this));
    auto* files = new QListWidget(this);
    files->setObjectName(QStringLiteral("fileDropAccepted"));
    files->addItems(request.accepted);
    files->setMaximumHeight(140);
    layout->addWidget(files);

    m_group = new QButtonGroup(this);
    const auto add = [&](FileDropChoice choice, const QString& text, const QString& name) {
        auto* b = new QRadioButton(text, this);
        b->setObjectName(name);
        m_group->addButton(b, static_cast<int>(choice));
        layout->addWidget(b);
        return b;
    };
    add(FileDropChoice::Independent, QStringLiteral("Des cues indépendantes, à l'endroit du dépôt"), QStringLiteral("dropIndependent"))
        ->setChecked(true);
    add(FileDropChoice::SequentialGroup, QStringLiteral("Un nouveau groupe séquentiel qui les contient (elles s'enchaînent)"),
        QStringLiteral("dropSequential"));
    add(FileDropChoice::ParallelGroup, QStringLiteral("Un nouveau groupe parallèle qui les contient (elles partent ensemble)"),
        QStringLiteral("dropParallel"));
    auto* into = add(FileDropChoice::IntoSelectedGroup,
                     request.selectedGroup.isEmpty()
                         ? QStringLiteral("À la fin du groupe sélectionné (sélectionnez d'abord un seul groupe)")
                         : QStringLiteral("À la fin du groupe sélectionné « %1 »").arg(request.selectedGroup),
                     QStringLiteral("dropIntoGroup"));
    into->setEnabled(!request.selectedGroup.isEmpty());

    if (!request.refused.isEmpty()) {
        auto* title = new QLabel(QStringLiteral("Refusés (rien ne sera créé pour eux) :"), this);
        title->setStyleSheet(QStringLiteral("color: #%1;").arg(theme::kFailure, 6, 16, QLatin1Char('0')));
        layout->addWidget(title);
        auto* refused = new QListWidget(this);
        refused->setObjectName(QStringLiteral("fileDropRefused"));
        refused->addItems(request.refused);
        refused->setWordWrap(true); // messages longs : sur plusieurs lignes, jamais coupés
        refused->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        refused->setMaximumHeight(120);
        layout->addWidget(refused);
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Créer les cues"));
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(buttons);
}

FileDropChoice FileDropDialog::choice() const { return static_cast<FileDropChoice>(m_group->checkedId()); }

void FileDropDialog::setChoice(FileDropChoice choice)
{
    if (QAbstractButton* b = m_group->button(static_cast<int>(choice)); b && b->isEnabled())
        b->setChecked(true);
}

} // namespace cueba::ui
