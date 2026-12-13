// Opérations de la liste des cues (presse-papiers, groupes, renumérotation, couleurs, filtre,
// menu contextuel). Toutes les modifications passent par les fabriques de ListCommands et le
// dispatcher : une étape d'annulation chacune, refusées en Mode Spectacle.

#include "MainWindow.h"
#include "core/NaturalCompare.h"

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

#include <QFileDialog>
#include <QDir>
#include <QSet>
#include <mutex>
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
    onTriggered(m_copy, [this] { copySelection(); });
    m_paste = addAction(editMenu, QStringLiteral("actionPaste"), QStringLiteral("C&oller"), QStringLiteral("paste"),
                        &MainWindow::actPaste);
    m_duplicate = addAction(editMenu, QStringLiteral("actionDuplicate"), QStringLiteral("Du&pliquer"),
                            QStringLiteral("duplicate"), &MainWindow::actDuplicate);
    editMenu->addSeparator();
    m_find = editMenu->addAction(QStringLiteral("&Rechercher"));
    m_find->setObjectName(QStringLiteral("actionFind"));
    bindShortcut(QStringLiteral("find"), m_find);
    onTriggered(m_find, [this] {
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
        onTriggered(a, [this, color] {
            if (auto r = setSelectionColor(color); !r.ok())
                showError(r.error().message);
        });
        m_colorActions.push_back(a);
    }

    m_expandAll = new QAction(QStringLiteral("Développer tous les groupes"), this);
    m_expandAll->setObjectName(QStringLiteral("actionExpandAll"));
    onTriggered(m_expandAll, [this] {
        m_collapsed.clear();
        m_view->expandAll();
    });
    m_collapseAll = new QAction(QStringLiteral("Réduire tous les groupes"), this);
    m_collapseAll->setObjectName(QStringLiteral("actionCollapseAll"));
    onTriggered(m_collapseAll, [this] {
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

Result<void> MainWindow::dropCues(const QMimeData* mime, Qt::DropAction action, const ContainerRef& parent,
                                  CueId before)
{
    if (m_dispatcher->mode() != AppMode::Edit)
        return Error{ErrorCode::LockedInShowMode, QStringLiteral("Dépôt refusé : le Mode Spectacle verrouille la liste.")};
    if (!mime)
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Rien à déposer.")};
    const Project& p = m_dispatcher->project();
    const QString fragmentType = QString::fromLatin1(kFragmentMimeType);
    if (mime->hasFormat(fragmentType)) {
        if (action == Qt::MoveAction && m_model->isOwnDrag(mime)) {
            const std::vector<CueId> cues = m_model->draggedCues(mime);
            for (const CueId& id : cues)
                if (!p.findCue(id))
                    return Error{ErrorCode::NotFound, QStringLiteral("Les cues glissées ont changé entre-temps.")};
            return applyListEdit(edit::move(p, cues, parent, before));
        }
        // Copie : Ctrl, ou paquet venu d'une autre instance (qui garde ses cues).
        const QString dir = m_filePath.isEmpty() ? QString() : QFileInfo(m_filePath).absolutePath();
        auto fragment = deserializeCueFragment(mime->data(fragmentType), p.types(), dir);
        if (!fragment.ok())
            return fragment.error();
        int index = -1;
        if (!before.isNull())
            if (const auto loc = p.locationOf(before); loc && loc->parent == parent)
                index = loc->index;
        return applyListEdit(edit::paste(p, fragment.value(), parent, index));
    }
    if (mime->hasUrls())
        return dropFiles(mime->urls(), parent, before);
    return Error{ErrorCode::InvalidArgument, QStringLiteral("Ce contenu ne peut pas être déposé dans la liste des cues.")};
}

// ---- Dépôt de fichiers (étape 7) ----

void MainWindow::ProbeRelay::post(std::function<void(MainWindow&)> work)
{
    // Appelé dans le fil de sondage : renvoie le travail vers le thread de la fenêtre.
    std::lock_guard lock(mutex);
    if (target)
        QMetaObject::invokeMethod(target, [w = target, work = std::move(work)] { work(*w); }, Qt::QueuedConnection);
}

namespace {
// Raison du refus d'un fichier examiné ; vide : il devient une cue Audio.
QString refusalFor(const MediaFileInfo& info)
{
    const QString name = QFileInfo(info.path).fileName();
    if (info.status == MediaFileInfo::Status::Ready) {
        switch (info.kind) {
        case MediaFileInfo::Kind::Audio: return {};
        case MediaFileInfo::Kind::Video:
            return QStringLiteral("« %1 » contient de la vidéo : les cues Vidéo arrivent en phase 4.").arg(name);
        case MediaFileInfo::Kind::Image:
            return QStringLiteral("« %1 » est une image : les cues Image arrivent en phase 4.").arg(name);
        case MediaFileInfo::Kind::Unknown: break;
        }
    }
    return info.error.isEmpty() ? QStringLiteral("« %1 » n'est pas lisible.").arg(name) : info.error;
}
} // namespace

Result<void> MainWindow::dropFiles(const QList<QUrl>& urls, const ContainerRef& parent, CueId before)
{
    if (m_dispatcher->mode() != AppMode::Edit)
        return Error{ErrorCode::LockedInShowMode, QStringLiteral("Dépôt refusé : le Mode Spectacle verrouille la liste.")};
    PendingDrop drop{parent, before, {}, {}, {}};
    for (const QUrl& url : urls) {
        if (url.isLocalFile())
            drop.paths << QDir::cleanPath(url.toLocalFile());
        else
            drop.refused << QStringLiteral("« %1 » vient d'une page web : enregistrez-le d'abord sur le disque, puis "
                                           "déposez le fichier enregistré.")
                                .arg(url.fileName().isEmpty() ? url.toString() : url.fileName());
    }
    if (drop.paths.isEmpty())
        return Error{ErrorCode::InvalidArgument, drop.refused.join(QLatin1Char(' '))};
    if (!m_probe)
        return Error{ErrorCode::InvalidState, QStringLiteral("Examen des fichiers indisponible : dépôt impossible.")};
    const int id = ++m_nextDrop;
    const QStringList paths = drop.paths;
    m_pendingDrops.emplace(id, std::move(drop));
    showStatus(paths.size() == 1 ? QStringLiteral("Analyse du fichier…") : QStringLiteral("Analyse de %1 fichiers…").arg(paths.size()));
    for (const QString& path : paths)
        m_probe->inspect(path, [relay = m_probeRelay, id](const MediaFileInfo& info) {
            relay->post([id, info](MainWindow& w) { w.onDropInspected(id, info); });
        });
    return {};
}

void MainWindow::onDropInspected(int drop, const MediaFileInfo& info)
{
    const auto it = m_pendingDrops.find(drop);
    if (it == m_pendingDrops.end())
        return;
    it->second.results[info.path] = info;
    if (it->second.results.size() >= static_cast<size_t>(QSet<QString>(it->second.paths.begin(), it->second.paths.end()).size()))
        finishDrop(drop);
}

void MainWindow::finishDrop(int id)
{
    PendingDrop drop = std::move(m_pendingDrops.at(id));
    m_pendingDrops.erase(id);
    std::vector<edit::DroppedFile> accepted;
    QStringList refused = drop.refused, names;
    for (const auto& [path, info] : drop.results) {
        if (const QString why = refusalFor(info); !why.isEmpty())
            refused << why;
        else {
            accepted.push_back({path, MediaKind::Audio});
            names << QFileInfo(path).fileName();
        }
    }
    if (accepted.empty()) {
        showError(refused.join(QLatin1Char(' ')));
        return;
    }
    if (m_dispatcher->mode() != AppMode::Edit) { // Spectacle entre-temps
        showError(QStringLiteral("Dépôt refusé : le Mode Spectacle verrouille la liste."));
        return;
    }
    FileDropLayout layout = FileDropLayout::Independent;
    ContainerRef parent = drop.parent;
    CueId before = drop.before;
    if (accepted.size() > 1) {
        // Quatrième choix : seulement si un seul groupe est sélectionné.
        const Project& p = m_dispatcher->project();
        const std::vector<CueId> selection = selectedCues();
        const Cue* group = selection.size() == 1 ? p.findCue(selection.front()) : nullptr;
        if (group && !group->paramsAs<GroupParams>())
            group = nullptr;
        // Même ordre que les cues créées : tri naturel (« 2 » avant « 10 »).
        std::sort(names.begin(), names.end(), [](const QString& a, const QString& b) { return naturalCompare(a, b) < 0; });
        const FileDropRequest request{names, refused, group ? cueLabel(*group) : QString()};
        std::optional<FileDropChoice> choice;
        if (m_dropChooser) {
            choice = m_dropChooser(request);
        } else {
            FileDropDialog dialog(request, this);
            if (dialog.exec() == QDialog::Accepted)
                choice = dialog.choice();
        }
        if (!choice) {
            showStatus(QStringLiteral("Dépôt annulé : aucune cue créée."));
            return;
        }
        switch (*choice) {
        case FileDropChoice::Independent: break;
        case FileDropChoice::SequentialGroup: layout = FileDropLayout::SequentialGroup; break;
        case FileDropChoice::ParallelGroup: layout = FileDropLayout::ParallelGroup; break;
        case FileDropChoice::IntoSelectedGroup:
            if (!group) {
                showError(QStringLiteral("Aucun groupe sélectionné : rien n'a été créé."));
                return;
            }
            parent = ContainerRef::group(group->id());
            before = {};
            break;
        }
    }
    auto created = edit::createFromFiles(m_dispatcher->project(), accepted, layout, parent, before);
    if (!created.ok()) {
        showError(created.error().message);
        return;
    }
    const std::vector<CueId> select = created.value().select;
    if (auto r = applyListEdit(std::move(created)); !r.ok()) {
        showError(r.error().message);
        return;
    }
    // Groupe réduit où l'on a déposé, ou groupe créé : déplié, pour voir les nouvelles cues.
    std::vector<CueId> toExpand = select;
    if (!parent.isList())
        toExpand.push_back(parent.groupId());
    for (const CueId& g : toExpand)
        if (const Cue* c = m_dispatcher->project().findCue(g); c && c->paramsAs<GroupParams>()) {
            m_collapsed.erase(g);
            m_view->expand(viewIndex(g));
        }
    const QString done = accepted.size() == 1 ? QStringLiteral("1 cue Audio créée.")
                                              : QStringLiteral("%1 cues Audio créées.").arg(accepted.size());
    if (refused.isEmpty())
        showStatus(done);
    else
        showError(done + QStringLiteral(" Refusés : ") + refused.join(QLatin1Char(' ')));
}

// ---- Fichier d'une cue, fichiers manquants (étape 7.4) ----

QString MainWindow::projectFolder() const
{
    return m_filePath.isEmpty() ? QString() : QFileInfo(m_filePath).absolutePath();
}

void MainWindow::chooseMediaFile(CueId cueId)
{
    const Cue* cue = m_dispatcher->project().findCue(cueId);
    if (!cue || m_dispatcher->mode() != AppMode::Edit)
        return;
    // Dossier de départ : celui du fichier actuel s'il existe encore, sinon celui du projet.
    const QString current = mediaPath(*cue);
    // Sans fichier : le dernier dossier de médias utilisé (essai Mac), sinon celui du projet.
    QString start = current.isEmpty() ? m_prefs.lastMediaFolder : QFileInfo(current).absolutePath();
    if (start.isEmpty() || !QFileInfo(start).isDir())
        start = projectFolder();
    if (start.isEmpty() || !QFileInfo(start).isDir())
        start = QDir::homePath();
    // Formats lisibles d'abord (liste tirée de notre FFmpeg), puis « Tous les fichiers » pour une
    // extension inhabituelle : le contenu est de toute façon vérifié après le choix.
    QString filter = QStringLiteral("Tous les fichiers (*)");
    if (m_probe) {
        QStringList patterns;
        for (const QString& e : m_probe->readableExtensions())
            patterns << QStringLiteral("*.") + e;
        if (!patterns.isEmpty())
            filter = QStringLiteral("Fichiers lisibles (%1);;").arg(patterns.join(QLatin1Char(' '))) + filter;
    }
    const QString path = m_fileChooser ? m_fileChooser(start, filter)
                                       : QFileDialog::getOpenFileName(this, QStringLiteral("Fichier audio"), start, filter);
    if (path.isEmpty())
        return;
    if (m_prefs.lastMediaFolder != QFileInfo(path).absolutePath()) {
        m_prefs.lastMediaFolder = QFileInfo(path).absolutePath();
        if (m_prefsStore->canSave())
            savePreferences();
    }
    if (!m_probe) { // sans bibliothèque multimédia (tests) : le contenu n'est pas vérifié ici
        if (auto r = m_dispatcher->execute(edit::audioFile(m_dispatcher->project(), cueId, path).value()); !r.ok())
            showError(r.error().message);
        return;
    }
    ++m_pendingMediaWork;
    showStatus(QStringLiteral("Analyse du fichier…"));
    m_probe->inspect(path, [relay = m_probeRelay, cueId](const MediaFileInfo& info) {
        relay->post([cueId, info](MainWindow& w) {
            --w.m_pendingMediaWork;
            if (const QString why = refusalFor(info); !why.isEmpty()) {
                w.showError(why + QStringLiteral(" Le fichier de la cue n'a pas changé."));
                return;
            }
            if (!w.m_dispatcher->project().findCue(cueId) || w.m_dispatcher->mode() != AppMode::Edit) {
                w.showError(QStringLiteral("La cue n'est plus modifiable : le fichier n'a pas changé."));
                return;
            }
            if (auto r = w.m_dispatcher->execute(edit::audioFile(w.m_dispatcher->project(), cueId, info.path).value()); !r.ok())
                w.showError(r.error().message);
            else
                w.showStatus(QStringLiteral("Fichier de la cue : « %1 ».").arg(QFileInfo(info.path).fileName()));
        });
    });
}

int MainWindow::missingFileCount() const
{
    int count = 0;
    m_dispatcher->project().forEachCue([&](const Cue& c, int) {
        if (const auto info = m_model->mediaInfo(mediaPath(c)); c.paramsAs<AudioParams>() && info
                                                                 && info->status == MediaFileInfo::Status::Missing)
            ++count;
    });
    return count;
}

void MainWindow::actFindMissing()
{
    if (missingFileCount() == 0) {
        showStatus(QStringLiteral("Aucun fichier manquant."));
        return;
    }
    const QString start = projectFolder().isEmpty() ? QDir::homePath() : projectFolder();
    const QString folder = QFileDialog::getExistingDirectory(this, QStringLiteral("Rechercher les fichiers manquants dans…"), start);
    if (!folder.isEmpty())
        findMissingFiles(folder);
}

void MainWindow::findMissingFiles(const QString& folder)
{
    if (!m_probe || m_dispatcher->mode() != AppMode::Edit)
        return;
    // Cues dont le fichier est introuvable, et les noms à chercher.
    std::map<CueId, QString> missing;
    QStringList names;
    m_dispatcher->project().forEachCue([&](const Cue& c, int) {
        if (const auto info = m_model->mediaInfo(mediaPath(c)); c.paramsAs<AudioParams>() && info
                                                                 && info->status == MediaFileInfo::Status::Missing) {
            missing[c.id()] = mediaPath(c);
            names << QFileInfo(mediaPath(c)).fileName();
        }
    });
    if (missing.empty()) {
        showStatus(QStringLiteral("Aucun fichier manquant."));
        return;
    }
    ++m_pendingMediaWork;
    showStatus(QStringLiteral("Recherche de %1 fichier(s) dans « %2 »…").arg(missing.size()).arg(folder));
    m_probe->findFiles(folder, names, [relay = m_probeRelay, missing](std::map<QString, QStringList> found) {
        relay->post([missing, found = std::move(found)](MainWindow& w) {
            --w.m_pendingMediaWork;
            std::map<CueId, QString> relink;
            QStringList ok, notFound, ambiguous;
            for (const auto& [id, path] : missing) {
                const Cue* c = w.m_dispatcher->project().findCue(id);
                if (!c)
                    continue;
                const QString name = QFileInfo(path).fileName();
                const auto it = found.find(name);
                if (it == found.end() || it->second.isEmpty())
                    notFound << QStringLiteral("%1 : « %2 »").arg(cueLabel(*c), name);
                else if (it->second.size() > 1) // jamais de choix à la place de l'opérateur
                    ambiguous << QStringLiteral("%1 : « %2 » trouvé %3 fois (à relier à la main)").arg(cueLabel(*c), name).arg(it->second.size());
                else {
                    relink[id] = it->second.front();
                    ok << QStringLiteral("%1 : %2").arg(cueLabel(*c), it->second.front());
                }
            }
            bool confirmed = !relink.empty();
            if (confirmed) {
                if (w.m_relinkConfirm) {
                    confirmed = w.m_relinkConfirm(ok, notFound, ambiguous);
                } else {
                    QMessageBox box(QMessageBox::Question, QStringLiteral("Relier les fichiers manquants"),
                                    QStringLiteral("%1 fichier(s) trouvé(s), %2 introuvable(s), %3 en plusieurs exemplaires.")
                                        .arg(ok.size())
                                        .arg(notFound.size())
                                        .arg(ambiguous.size()),
                                    QMessageBox::Cancel, &w);
                    box.setDetailedText(QStringLiteral("Trouvés :\n%1\n\nIntrouvables :\n%2\n\nPlusieurs exemplaires :\n%3")
                                            .arg(ok.join(QLatin1Char('\n')), notFound.join(QLatin1Char('\n')),
                                                 ambiguous.join(QLatin1Char('\n'))));
                    QPushButton* go = box.addButton(QStringLiteral("Relier %1 fichier(s)").arg(ok.size()), QMessageBox::AcceptRole);
                    box.exec();
                    confirmed = box.clickedButton() == go;
                }
            }
            if (!confirmed) {
                w.showStatus(relink.empty() ? QStringLiteral("Aucun des fichiers manquants n'a été trouvé dans ce dossier.")
                                            : QStringLiteral("Reliaison annulée : rien n'a changé."));
                return;
            }
            if (auto r = w.applyListEdit(edit::relinkMedia(w.m_dispatcher->project(), relink)); !r.ok()) {
                w.showError(r.error().message);
                return;
            }
            w.showStatus(QStringLiteral("%1 fichier(s) relié(s) ; %2 restent introuvables.")
                             .arg(relink.size())
                             .arg(notFound.size() + ambiguous.size()));
        });
    });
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
