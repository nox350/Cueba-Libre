// Regrouper pour l'export (phase 3, étape 7b.2) : menu, examen des médias, résumé, copie dans un
// fil à part avec progression et annulation. La logique (plan, copie vérifiée) est dans
// project/ProjectBundle : la fenêtre ne copie rien elle-même.

#include "MainWindow.h"

#include "log/Log.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QStorageInfo>

namespace cueba::ui {

namespace {

std::optional<MediaKind> kindOf(const MediaFileInfo& info)
{
    if (info.status != MediaFileInfo::Status::Ready)
        return std::nullopt;
    switch (info.kind) {
    case MediaFileInfo::Kind::Audio: return MediaKind::Audio;
    case MediaFileInfo::Kind::Video: return MediaKind::Video;
    case MediaFileInfo::Kind::Image: return MediaKind::Image;
    case MediaFileInfo::Kind::Unknown: break;
    }
    return std::nullopt;
}

} // namespace

QString MainWindow::bundleSummary(const BundlePlan& plan, bool cuesPlaying)
{
    QStringList t;
    t << QStringLiteral("Regrouper « %1 » dans le dossier « %2 » :").arg(plan.projectName, plan.destination);
    t << QStringLiteral("• %1 fichier(s) à copier, %2 au total. Chaque copie est relue et comparée à l'original.")
             .arg(plan.files.size())
             .arg(formatDataSize(plan.totalBytes));
    if (plan.bytesAvailable)
        t << QStringLiteral("• Espace libre sur le disque de destination : %1.").arg(formatDataSize(*plan.bytesAvailable));
    if (!plan.rules.label.isEmpty())
        t << QStringLiteral("• Disque en %1 : les caractères qu'il refuse sont remplacés par « _ »%2.")
                 .arg(plan.rules.label,
                      plan.rules.maxFileSize ? QStringLiteral(", et aucun fichier ne peut dépasser 4 Go") : QString());
    if (plan.renamedCount() > 0)
        t << QStringLiteral("• %1 fichier(s) renommé(s) dans le paquet (voir le détail).").arg(plan.renamedCount());
    if (!plan.missing.empty())
        t << QStringLiteral("• %1 fichier(s) introuvable(s) : les cues resteront signalées « Fichier introuvable » dans le "
                            "paquet (voir le détail).")
                 .arg(plan.missing.size());
    if (cuesPlaying)
        t << QStringLiteral("Attention : des cues sont en cours. La copie se fera en priorité basse, mais elle peut "
                            "quand même gêner la lecture si les médias sont sur le même disque.");
    t << QStringLiteral("Le projet ouvert n'est pas modifié.");
    return t.join(QLatin1Char('\n'));
}

void MainWindow::actBundle()
{
    if (m_dispatcher->mode() != AppMode::Edit) {
        bundleRefused(QStringLiteral("Regroupement pour l'export refusé en Mode Spectacle : la copie chargerait le disque "
                                     "pendant la représentation. Revenez en Mode Édition."));
        return;
    }
    if (isBundling()) {
        showStatus(QStringLiteral("Un regroupement est déjà en cours."));
        return;
    }
    const QString folder = projectFolder();
    const QString start = folder.isEmpty() ? QDir::homePath() : QFileInfo(folder).absolutePath();
    const QString chosen = m_folderChooser
                               ? m_folderChooser(start)
                               : QFileDialog::getExistingDirectory(this, QStringLiteral("Regrouper pour l'export : où créer le paquet ?"), start);
    if (chosen.isEmpty())
        return;
    // Un dossier vide devient le paquet ; sinon, le paquet est créé dedans, au nom du projet.
    QString destination = QDir::cleanPath(chosen);
    if (!QDir(destination).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System)) {
        destination += QLatin1Char('/') + displayName();
    }
    if (auto r = bundleProject(destination); !r.ok())
        bundleRefused(r.error().message);
}

void MainWindow::bundleRefused(const QString& message)
{
    showError(message);
    if (m_bundleDone)
        m_bundleDone(message, {});
    else
        QMessageBox::warning(this, QStringLiteral("Regrouper pour l'export"), message);
}

Result<void> MainWindow::bundleProject(const QString& destination)
{
    if (m_dispatcher->mode() != AppMode::Edit)
        return Error{ErrorCode::LockedInShowMode,
                     QStringLiteral("Regroupement pour l'export refusé en Mode Spectacle : la copie chargerait le disque "
                                    "pendant la représentation. Revenez en Mode Édition.")};
    if (isBundling())
        return Error{ErrorCode::InvalidState, QStringLiteral("Un regroupement est déjà en cours.")};
    if (!m_probe)
        return Error{ErrorCode::InvalidState, QStringLiteral("Examen des fichiers indisponible : regroupement impossible.")};
    std::set<QString> paths;
    m_dispatcher->project().forEachCue([&](const Cue& c, int) {
        if (!mediaPath(c).isEmpty())
            paths.insert(QDir::cleanPath(mediaPath(c)));
    });
    m_pendingBundle = PendingBundle{++m_bundleRequests, QDir::cleanPath(destination), int(paths.size()), {}};
    updateActions();
    if (paths.empty()) {
        planAndConfirmBundle();
        return {};
    }
    showStatus(QStringLiteral("Regroupement : examen de %1 fichier(s)…").arg(paths.size()));
    const int request = m_pendingBundle->request;
    for (const QString& path : paths)
        m_probe->inspect(path, [relay = m_probeRelay, request](const MediaFileInfo& info) {
            relay->post([request, info](MainWindow& w) { w.onBundleInspected(request, info); });
        });
    return {};
}

void MainWindow::onBundleInspected(int request, const MediaFileInfo& info)
{
    if (!m_pendingBundle || m_pendingBundle->request != request)
        return;
    if (const auto kind = kindOf(info))
        m_pendingBundle->kinds[QDir::cleanPath(info.path)] = *kind;
    if (--m_pendingBundle->remaining == 0)
        planAndConfirmBundle();
}

void MainWindow::planAndConfirmBundle()
{
    PendingBundle pending = std::move(*m_pendingBundle);
    m_pendingBundle.reset();
    updateActions();
    if (m_dispatcher->mode() != AppMode::Edit) { // passé en Spectacle pendant l'examen
        bundleRefused(QStringLiteral("Regroupement abandonné : le Mode Spectacle a été activé pendant l'examen des fichiers."));
        return;
    }
    const QString parent = QFileInfo(pending.destination).absolutePath();
    const QStorageInfo storage(parent);
    BundleTarget target;
    target.destination = pending.destination;
    target.rules = m_bundleRules ? m_bundleRules(parent) : FileSystemRules::forType(QString::fromUtf8(storage.fileSystemType()));
    if (storage.isValid() && storage.isReady())
        target.bytesAvailable = storage.bytesAvailable();
    BundlePlan plan = planBundle(m_dispatcher->project(), pending.kinds, target);
    plan.projectName = displayName(); // résumé et rapport : le nom que montre la barre de titre
    if (!plan.blocking.isEmpty()) {
        bundleRefused(QStringLiteral("Regroupement impossible, rien n'a été copié :\n• %1").arg(plan.blocking.join(QStringLiteral("\n• "))));
        return;
    }
    const bool playing = m_engine->hasActiveCues();
    const QString summary = bundleSummary(plan, playing);
    bool confirmed = false;
    if (m_bundleConfirm) {
        confirmed = m_bundleConfirm(plan, summary);
    } else {
        QMessageBox box(QMessageBox::Question, QStringLiteral("Regrouper pour l'export"), summary, QMessageBox::Cancel, this);
        QStringList details;
        for (const BundleFile& f : plan.files)
            if (!f.renameReason.isEmpty())
                details << QStringLiteral("Renommé : « %1 » → %2 (%3)").arg(f.originalName, f.target, f.renameReason);
        for (const BundleMissing& m : plan.missing)
            details << QStringLiteral("Introuvable : « %1 » (cue %2)").arg(m.originalName, m.cues.join(QStringLiteral(", ")));
        if (!details.isEmpty())
            box.setDetailedText(details.join(QLatin1Char('\n')));
        QPushButton* go = box.addButton(QStringLiteral("Regrouper"), QMessageBox::AcceptRole);
        box.setDefaultButton(go);
        box.exec();
        confirmed = box.clickedButton() == go;
    }
    if (!confirmed) {
        showStatus(QStringLiteral("Regroupement annulé : rien n'a été copié."));
        return;
    }
    if (m_dispatcher->mode() != AppMode::Edit) {
        bundleRefused(QStringLiteral("Regroupement abandonné : le Mode Spectacle a été activé."));
        return;
    }
    startBundle(std::move(plan));
}

void MainWindow::startBundle(BundlePlan plan)
{
    auto job = std::make_unique<BundleJob>();
    job->projectJson = bundleProjectJson(m_dispatcher->project(), plan); // état en mémoire, à cet instant
    job->plan = std::move(plan);
    job->control.lowPriority = m_engine->hasActiveCues();
    auto* dialog = new QProgressDialog(QStringLiteral("Préparation…"), QStringLiteral("Annuler"), 0, 1000, this);
    dialog->setObjectName(QStringLiteral("bundleProgress"));
    dialog->setWindowTitle(QStringLiteral("Regrouper pour l'export"));
    dialog->setWindowModality(Qt::NonModal); // l'interface reste utilisable pendant la copie
    dialog->setAutoClose(false);
    dialog->setAutoReset(false);
    dialog->setMinimumDuration(0);
    dialog->setMinimumWidth(420);
    connect(dialog, &QProgressDialog::canceled, this, [this] { cancelBundle(); });
    dialog->show();
    job->dialog = dialog;
    BundleJob* raw = job.get();
    qCInfo(lcProject).noquote() << "Regroupement pour l'export :" << raw->plan.files.size() << "fichier(s),"
                                << raw->plan.totalBytes << "octets, priorité basse :" << raw->control.lowPriority.load();
    m_bundleJob = std::move(job);
    showStatus(QStringLiteral("Regroupement en cours…"));
    updateActions();
    raw->thread = std::thread([relay = m_probeRelay, raw] {
        auto result = runBundle(raw->plan, raw->projectJson, raw->control, [&relay](const BundleProgress& p) {
            relay->post([p](MainWindow& w) { w.onBundleProgress(p); });
        });
        relay->post([result = std::move(result)](MainWindow& w) { w.onBundleFinished(result); });
    });
}

void MainWindow::onBundleProgress(const BundleProgress& p)
{
    if (!m_bundleJob || !m_bundleJob->dialog)
        return;
    auto* dialog = static_cast<QProgressDialog*>(m_bundleJob->dialog.data());
    if (m_bundleJob->control.cancel)
        return;
    dialog->setValue(p.total > 0 ? int(p.done * 1000 / p.total) : 1000);
    dialog->setLabelText(QStringLiteral("Copie et vérification : « %1 »\n%2 sur %3%4")
                             .arg(p.file, formatDataSize(p.done / 2), formatDataSize(p.total / 2),
                                  m_bundleJob->control.lowPriority ? QStringLiteral(" (priorité basse : des cues jouent)") : QString()));
}

void MainWindow::cancelBundle()
{
    if (m_pendingBundle) {
        m_pendingBundle.reset();
        updateActions();
        showStatus(QStringLiteral("Regroupement annulé : rien n'a été copié."));
    }
    if (!m_bundleJob)
        return;
    m_bundleJob->control.cancel = true;
    if (auto* dialog = static_cast<QProgressDialog*>(m_bundleJob->dialog.data()))
        dialog->setLabelText(QStringLiteral("Annulation…"));
}

void MainWindow::stopBundle()
{
    m_pendingBundle.reset();
    if (!m_bundleJob)
        return;
    qCInfo(lcProject) << "Regroupement annulé (fermeture de la fenêtre)";
    m_bundleJob->control.cancel = true;
    if (m_bundleJob->thread.joinable())
        m_bundleJob->thread.join(); // le dossier de travail est supprimé par runBundle
    delete m_bundleJob->dialog.data();
    m_bundleJob.reset();
}

void MainWindow::onBundleFinished(Result<BundleOutcome> result)
{
    if (!m_bundleJob)
        return;
    if (m_bundleJob->thread.joinable())
        m_bundleJob->thread.join();
    const BundlePlan plan = std::move(m_bundleJob->plan);
    delete m_bundleJob->dialog.data();
    m_bundleJob.reset();
    updateActions();

    if (!result.ok()) {
        qCWarning(lcProject).noquote() << "Regroupement échoué :" << result.error().message;
        bundleRefused(QStringLiteral("Regroupement échoué, rien n'a été gardé : %1").arg(result.error().message));
        return;
    }
    if (result.value().cancelled) {
        qCInfo(lcProject) << "Regroupement annulé";
        showStatus(QStringLiteral("Regroupement annulé : rien n'a été gardé."));
        if (m_bundleDone)
            m_bundleDone(QStringLiteral("Regroupement annulé : rien n'a été gardé."), {});
        return;
    }
    const QString message = QStringLiteral("Paquet créé dans « %1 » : %2 fichier(s) copié(s) et vérifié(s), %3 renommé(s), %4 introuvable(s).")
                                .arg(plan.destination)
                                .arg(plan.files.size())
                                .arg(plan.renamedCount())
                                .arg(plan.missing.size());
    qCInfo(lcProject).noquote() << message;
    showStatus(message);
    const QString projectPath = result.value().projectPath;
    if (m_bundleDone) {
        m_bundleDone(message, projectPath);
        return;
    }
    QMessageBox box(QMessageBox::Information, QStringLiteral("Regrouper pour l'export"),
                    message + QStringLiteral("\nLe rapport complet est dans le paquet : « %1 ».").arg(QString::fromUtf16(kBundleReportName)),
                    QMessageBox::Close, this);
    box.setDetailedText(result.value().report);
    QPushButton* open = box.addButton(QStringLiteral("Ouvrir le projet regroupé"), QMessageBox::AcceptRole);
    box.exec();
    if (box.clickedButton() != open || refuseInShowMode(QStringLiteral("Ouverture d'un projet")))
        return;
    if (!confirmDiscardChanges() || !confirmStopRunningCues(QStringLiteral("Ouvrir le projet regroupé")))
        return;
    if (auto r = openFile(projectPath); !r.ok())
        QMessageBox::warning(this, QStringLiteral("Ouverture impossible"), r.error().message);
}

} // namespace cueba::ui
