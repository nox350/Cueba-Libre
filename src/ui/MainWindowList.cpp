// Opérations de la liste des cues (presse-papiers, groupes, renumérotation, couleurs, filtre,
// menu contextuel). Toutes les modifications passent par les fabriques de ListCommands et le
// dispatcher : une étape d'annulation chacune, refusées en Mode Spectacle.

#include "MainWindow.h"

#include "CueFilter.h"
#include "CueIcons.h"
#include "CueTreeModel.h"
#include "project/ProjectFormat.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QSpinBox>
#include <QTreeView>
#include <QUrl>

#include <unordered_set>

namespace cueba::ui {

void MainWindow::buildListActions(QMenu* editMenu, QMenu* cueMenu)
{
    editMenu->addSeparator();
    m_cut = addAction(editMenu, QStringLiteral("actionCut"), QStringLiteral("Co&uper"), QStringLiteral("cut"),
                      &MainWindow::actCut);
    m_copy = editMenu->addAction(QStringLiteral("&Copier"));
    m_copy->setObjectName(QStringLiteral("actionCopy"));
    bindShortcut(QStringLiteral("copy"), m_copy);
    connect(m_copy, &QAction::triggered, this, &MainWindow::copySelection);
    m_paste = addAction(editMenu, QStringLiteral("actionPaste"), QStringLiteral("C&oller"), QStringLiteral("paste"),
                        &MainWindow::actPaste);
    m_duplicate = addAction(editMenu, QStringLiteral("actionDuplicate"), QStringLiteral("Du&pliquer"),
                            QStringLiteral("duplicate"), &MainWindow::actDuplicate);
    editMenu->addSeparator();
    m_find = editMenu->addAction(QStringLiteral("&Rechercher"));
    m_find->setObjectName(QStringLiteral("actionFind"));
    bindShortcut(QStringLiteral("find"), m_find);
    connect(m_find, &QAction::triggered, this, [this] {
        m_search->setFocus();
        m_search->selectAll();
    });

    cueMenu->addSeparator();
    m_group = addAction(cueMenu, QStringLiteral("actionGroup"), QStringLiteral("&Regrouper la sélection"),
                        QStringLiteral("group"), &MainWindow::actGroup);
    m_ungroup = addAction(cueMenu, QStringLiteral("actionUngroup"), QStringLiteral("&Dissocier le groupe"),
                          QStringLiteral("ungroup"), &MainWindow::actUngroup);
    m_renumber = addAction(cueMenu, QStringLiteral("actionRenumber"), QStringLiteral("Re&numéroter la sélection…"),
                           QStringLiteral("renumber"), &MainWindow::actRenumber);
    m_colorMenu = cueMenu->addMenu(QStringLiteral("&Couleur"));
    m_colorMenu->setObjectName(QStringLiteral("colorMenu"));
    for (CueColor color : kAllCueColors) {
        QAction* a = m_colorMenu->addAction(colorChip(color), cueColorName(color));
        a->setObjectName(QStringLiteral("actionColor_%1").arg(toString(color)));
        connect(a, &QAction::triggered, this, [this, color] {
            if (auto r = setSelectionColor(color); !r.ok())
                showError(r.error().message);
        });
        m_colorActions.push_back(a);
    }

    m_expandAll = new QAction(QStringLiteral("Développer tous les groupes"), this);
    m_expandAll->setObjectName(QStringLiteral("actionExpandAll"));
    connect(m_expandAll, &QAction::triggered, this, [this] {
        m_collapsed.clear();
        m_view->expandAll();
    });
    m_collapseAll = new QAction(QStringLiteral("Réduire tous les groupes"), this);
    m_collapseAll->setObjectName(QStringLiteral("actionCollapseAll"));
    connect(m_collapseAll, &QAction::triggered, this, [this] {
        m_dispatcher->project().forEachCue([this](const Cue& c, int) {
            if (!c.children().empty())
                m_collapsed.insert(c.id());
        });
        m_view->collapseAll();
        m_view->expand(m_view->model()->index(0, 0)); // les listes restent ouvertes
        for (int row = 1; row < m_view->model()->rowCount(); ++row)
            m_view->expand(m_view->model()->index(row, 0));
    });
}

QMenu* MainWindow::createContextMenu()
{
    auto* menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("cueContextMenu"));
    for (QAction* a : {m_cut, m_copy, m_paste, m_duplicate, m_delete})
        menu->addAction(a);
    menu->addSeparator();
    for (QAction* a : {m_group, m_ungroup, m_renumber})
        menu->addAction(a);
    menu->addMenu(m_colorMenu);
    menu->addAction(m_toggleEnabled);
    menu->addSeparator();
    menu->addAction(m_moveUp);
    menu->addAction(m_moveDown);
    menu->addAction(m_indent);
    menu->addAction(m_outdent);
    menu->addSeparator();
    menu->addAction(m_expandAll);
    menu->addAction(m_collapseAll);
    return menu;
}

// ---- Filtre ----

void MainWindow::setFilter(const QString& text, const CueTypeId& type)
{
    m_search->setText(text);
    const int index = m_typeFilter->findData(type);
    m_typeFilter->setCurrentIndex(index < 0 ? 0 : index);
}

void MainWindow::onFilterChanged()
{
    const CueId current = currentCue();
    const std::vector<CueId> selection = selectedCues();
    m_proxy->setText(m_search->text());
    m_proxy->setType(m_typeFilter->currentData().toString());
    const std::unordered_set<CueId> collapsed = m_collapsed;
    restoreExpansion();
    m_collapsed = collapsed;
    // La sélection visible est conservée ; la tête de lecture du moteur n'est pas modifiée.
    m_followingPlayhead = true;
    selectCues(selection);
    if (const QModelIndex i = viewIndex(current); i.isValid())
        m_view->selectionModel()->setCurrentIndex(i, QItemSelectionModel::NoUpdate);
    m_followingPlayhead = false;
    updateActions();
}

// ---- Références et application ----

std::optional<ReferencePolicy> MainWindow::askReferencePolicy(const QStringList& referencing)
{
    if (referencing.isEmpty())
        return ReferencePolicy::Keep;
    QMessageBox box(QMessageBox::Question, QStringLiteral("Cues ciblées"),
                    QStringLiteral("Ces cues ciblent des cues supprimées : %1.").arg(referencing.join(QStringLiteral(", "))),
                    QMessageBox::NoButton, this);
    QPushButton* clear = box.addButton(QStringLiteral("Retirer ces cibles"), QMessageBox::AcceptRole);
    QPushButton* keep = box.addButton(QStringLiteral("Conserver les cibles cassées"), QMessageBox::DestructiveRole);
    box.addButton(QStringLiteral("Annuler"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() == clear)
        return ReferencePolicy::Clear;
    if (box.clickedButton() == keep)
        return ReferencePolicy::Keep;
    return std::nullopt;
}

QStringList MainWindow::cuesTargeting(const std::vector<CueId>& removed) const
{
    const std::unordered_set<CueId> gone(removed.begin(), removed.end());
    QStringList out;
    m_dispatcher->project().forEachCue([&](const Cue& c, int) {
        if (gone.count(c.id()))
            return;
        for (const CueId& t : c.targets)
            if (gone.count(t)) {
                out << cueLabel(c);
                break;
            }
    });
    return out;
}

Result<void> MainWindow::applyListEdit(ListEditResult edit)
{
    if (!edit.ok())
        return edit.error();
    ListEdit e = std::move(edit).value();
    if (auto r = m_dispatcher->execute(std::move(e.command)); !r.ok())
        return r;
    selectCues(e.select);
    if (!e.notes.isEmpty())
        showStatus(e.notes.join(QLatin1Char(' ')));
    return {};
}

// ---- Opérations ----

void MainWindow::copySelection()
{
    QMimeData* mime = m_model->createCueMimeData(selectedCues());
    if (!mime)
        return;
    const auto count = extractFragment(m_dispatcher->project(), selectedCues()).roots.size();
    QApplication::clipboard()->setMimeData(mime);
    showStatus(count == 1 ? QStringLiteral("1 cue copiée.") : QStringLiteral("%1 cues copiées.").arg(count));
}

Result<void> MainWindow::pasteClipboard()
{
    const QMimeData* mime = QApplication::clipboard()->mimeData();
    const QString type = QString::fromLatin1(kFragmentMimeType);
    if (!mime || !mime->hasFormat(type))
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Le presse-papiers ne contient pas de cues.")};
    const Project& p = m_dispatcher->project();
    const QString dir = m_filePath.isEmpty() ? QString() : QFileInfo(m_filePath).absolutePath();
    auto fragment = deserializeCueFragment(mime->data(type), p.types(), dir);
    if (!fragment.ok())
        return fragment.error();
    // Après la cue courante, au même niveau ; sinon à la fin de la liste courante (ou de la première).
    ContainerRef parent = ContainerRef::list(p.cueLists().front().id);
    int index = -1;
    const QModelIndex current = m_view->selectionModel()->currentIndex();
    if (const CueId c = cueAtView(current); !c.isNull()) {
        const auto loc = p.locationOf(c);
        parent = loc->parent;
        index = loc->index + 1;
    } else if (const CueListId list = listAtView(current); !list.isNull()) {
        parent = ContainerRef::list(list);
    }
    return applyListEdit(edit::paste(p, fragment.value(), parent, index));
}

Result<void> MainWindow::dropCues(const QMimeData* data, Qt::DropAction action, const ContainerRef& parent,
                                  CueId before)
{
    if (m_dispatcher->mode() != AppMode::Edit)
        return Error{ErrorCode::LockedInShowMode, QStringLiteral("Dépôt refusé : le Mode Spectacle verrouille la liste.")};
    if (!data)
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Rien à déposer.")};
    const Project& p = m_dispatcher->project();
    const QString fragmentType = QString::fromLatin1(kFragmentMimeType);
    if (data->hasFormat(fragmentType)) {
        if (action == Qt::MoveAction && m_model->isOwnDrag(data)) {
            const std::vector<CueId> cues = m_model->draggedCues(data);
            for (const CueId& id : cues)
                if (!p.findCue(id))
                    return Error{ErrorCode::NotFound, QStringLiteral("Les cues glissées ont changé entre-temps.")};
            return applyListEdit(edit::move(p, cues, parent, before));
        }
        // Copie : Ctrl, ou paquet venu d'une autre instance (qui garde ses cues).
        const QString dir = m_filePath.isEmpty() ? QString() : QFileInfo(m_filePath).absolutePath();
        auto fragment = deserializeCueFragment(data->data(fragmentType), p.types(), dir);
        if (!fragment.ok())
            return fragment.error();
        int index = -1;
        if (!before.isNull())
            if (const auto loc = p.locationOf(before); loc && loc->parent == parent)
                index = loc->index;
        return applyListEdit(edit::paste(p, fragment.value(), parent, index));
    }
    if (data->hasUrls()) {
        QStringList files;
        for (const QUrl& url : data->urls()) {
            if (!url.isLocalFile())
                return Error{ErrorCode::InvalidArgument,
                             QStringLiteral("Seuls les fichiers locaux peuvent être déposés : « %1 ».").arg(url.toString())};
            files << url.toLocalFile();
        }
        // Le choix de disposition (cues indépendantes, groupe séquentiel ou parallèle) sera
        // proposé quand des types de cues liront des fichiers (phase 3).
        return applyListEdit(edit::createFromFiles(p, files, FileDropLayout::Independent, parent, before));
    }
    return Error{ErrorCode::InvalidArgument, QStringLiteral("Ce contenu ne peut pas être déposé dans la liste des cues.")};
}

Result<void> MainWindow::duplicateSelection() { return applyListEdit(edit::duplicate(m_dispatcher->project(), selectedCues())); }

Result<void> MainWindow::groupSelection() { return applyListEdit(edit::group(m_dispatcher->project(), selectedCues())); }

Result<void> MainWindow::ungroupCurrent(ReferencePolicy policy)
{
    return applyListEdit(edit::ungroup(m_dispatcher->project(), currentCue(), policy));
}

Result<void> MainWindow::renumberSelection(qint64 start, qint64 increment)
{
    return applyListEdit(edit::renumber(m_dispatcher->project(), selectedCues(), start, increment));
}

Result<void> MainWindow::setSelectionColor(CueColor color)
{
    return applyListEdit(edit::colorMany(m_dispatcher->project(), selectedCues(), color));
}

Result<void> MainWindow::setSelectionEnabled(bool enabled)
{
    return applyListEdit(edit::enabledMany(m_dispatcher->project(), selectedCues(), enabled));
}

// ---- Actions ----

void MainWindow::actCut()
{
    if (refuseInShowMode(QStringLiteral("Couper")))
        return;
    copySelection();
    actDelete();
}

void MainWindow::actPaste()
{
    if (auto r = pasteClipboard(); !r.ok())
        showError(r.error().message);
}

void MainWindow::actDuplicate()
{
    if (auto r = duplicateSelection(); !r.ok())
        showError(r.error().message);
}

void MainWindow::actGroup()
{
    if (auto r = groupSelection(); !r.ok())
        showError(r.error().message);
}

void MainWindow::actUngroup()
{
    if (refuseInShowMode(QStringLiteral("Dissocier un groupe")))
        return;
    const auto policy = askReferencePolicy(cuesTargeting({currentCue()}));
    if (!policy)
        return;
    if (auto r = ungroupCurrent(*policy); !r.ok())
        showError(r.error().message);
}

void MainWindow::actRenumber()
{
    if (refuseInShowMode(QStringLiteral("Renumérotation")))
        return;
    const std::vector<CueId> selection = selectedCues();
    if (selection.empty())
        return;
    QDialog dialog(this);
    dialog.setWindowTitle(QStringLiteral("Renuméroter la sélection"));
    auto* form = new QFormLayout(&dialog);
    auto* start = new QSpinBox(&dialog);
    start->setRange(0, 999999999);
    bool ok = false;
    const qint64 first = m_dispatcher->project().findCue(selection.front())->number.text().toLongLong(&ok);
    start->setValue(ok && first <= 999999999 ? static_cast<int>(first) : 1);
    auto* step = new QSpinBox(&dialog);
    step->setRange(1, 1000);
    step->setValue(m_prefs.numberIncrement);
    form->addRow(QStringLiteral("Premier numéro :"), start);
    form->addRow(QStringLiteral("Pas :"), step);
    form->addRow(new QLabel(QStringLiteral("%1 cue(s), dans l'ordre de la liste.").arg(selection.size()), &dialog));
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    buttons->button(QDialogButtonBox::Ok)->setText(QStringLiteral("Renuméroter"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QStringLiteral("Annuler"));
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return;
    if (auto r = renumberSelection(start->value(), step->value()); !r.ok()) {
        showError(r.error().message);
        QMessageBox::warning(this, QStringLiteral("Renumérotation"), r.error().message);
    }
}

} // namespace cueba::ui
