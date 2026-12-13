#include "MainWindow.h"

#include "ControlPanel.h"
#include "CueIcons.h"
#include "PlaybackText.h"
#include "TimeText.h"
#include "CueFilter.h"
#include "CueTreeModel.h"
#include "Inspector.h"
#include "commands/ListCommands.h"
#include "log/Log.h"
#include "model/BuiltinCueTypes.h"
#include "model/ModelMutator.h"
#include "model/Validation.h"
#include "project/ProjectFormat.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QKeyEvent>
#include <QKeySequenceEdit>
#include <QLineEdit>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStatusBar>
#include <QTextEdit>
#include <QTimer>
#include <QTreeView>
#include <QVBoxLayout>
#include <QWindowStateChangeEvent>

namespace cueba::ui {

namespace {

const QString kUntitled = QStringLiteral("Sans titre");
const QString kFileFilter = QStringLiteral("Projets Cueba - Libre (*.cueba);;Tous les fichiers (*)");

} // namespace

bool isTextInput(const QWidget* widget)
{
    for (const QWidget* w = widget; w; w = w->isWindow() ? nullptr : w->parentWidget()) {
        if (qobject_cast<const QLineEdit*>(w) || qobject_cast<const QTextEdit*>(w)
            || qobject_cast<const QPlainTextEdit*>(w) || qobject_cast<const QAbstractSpinBox*>(w)
            || qobject_cast<const QComboBox*>(w) || qobject_cast<const QKeySequenceEdit*>(w))
            return true;
    }
    return false;
}

MainWindow::MainWindow(QWidget* parent, const QString& preferencesPath) : MainWindow(parent, preferencesPath, Services{}) {}

MainWindow::MainWindow(QWidget* parent, const QString& preferencesPath, Services services)
    : QMainWindow(parent),
      m_types(createBuiltinCueTypeRegistry()),
      m_dispatcher(std::make_unique<CommandDispatcher>(ProjectBuilder::createEmpty(kUntitled, m_types))),
      m_prefsStore(std::make_unique<PreferencesStore>(preferencesPath.isEmpty() ? PreferencesStore::defaultPath()
                                                                                 : preferencesPath))
{
    m_audio = std::move(services.audio);
    m_sleep = std::move(services.sleep);
    m_playback = std::move(services.playback);
    m_probe = std::move(services.probe);
    m_meters = std::move(services.meters);
    resize(1280, 800);
    setAcceptDrops(true); // fichiers déposés n'importe où : fin de la liste courante
    m_prefs = m_prefsStore->load();
    if (const auto& problem = m_prefsStore->problem())
        qCWarning(lcUi).noquote() << problem->message;

    m_engine = new EngineHost(createBuiltinExecutorRegistry(m_audio), std::move(services.clock), this);
    m_engine->setProject(m_dispatcher->snapshot());

    m_model = new CueTreeModel(*m_dispatcher, this);
    m_proxy = new CueFilterProxy(this);
    m_proxy->setSourceModel(m_model);
    m_view = new QTreeView(this);
    m_view->setObjectName(QStringLiteral("cueList"));
    m_view->setModel(m_proxy);
    m_view->setContextMenuPolicy(Qt::CustomContextMenu);
    m_view->setItemDelegate(new CueItemDelegate(m_view));
    m_view->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_view->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_view->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    m_view->setUniformRowHeights(true);
    m_view->setAlternatingRowColors(true);
    m_view->header()->setStretchLastSection(false);
    m_view->header()->setSectionResizeMode(CueTreeModel::Name, QHeaderView::Stretch);
    m_view->setColumnWidth(CueTreeModel::Number, 160);
    // Durée et État (temps écoulé / restant, passage) : assez larges pour ne pas être coupés.
    m_view->setColumnWidth(CueTreeModel::Start, 110);
    m_view->setColumnWidth(CueTreeModel::Type, 90);
    m_view->setColumnWidth(CueTreeModel::PreWait, 85);
    m_view->setColumnWidth(CueTreeModel::Action, 130);
    m_view->setColumnWidth(CueTreeModel::Length, 160);
    m_view->setColumnWidth(CueTreeModel::Loops, 65);
    m_view->setColumnWidth(CueTreeModel::PostWait, 85);
    m_view->setColumnWidth(CueTreeModel::State, 320);
    m_view->setColumnWidth(CueTreeModel::Meter, 90);
    m_view->expandAll();
    // Glisser-déposer (désactivé en Mode Spectacle, voir onModeChanged) : déplacer par défaut,
    // Ctrl pour copier.
    m_view->setDragDropMode(QAbstractItemView::DragDrop);
    m_view->setDefaultDropAction(Qt::MoveAction);
    m_view->setDropIndicatorShown(true);

    // Bandeau et cadre du Mode Spectacle : impossibles à confondre avec le Mode Édition.
    m_central = new QWidget(this);
    m_central->setObjectName(QStringLiteral("centralFrame"));
    m_central->setAttribute(Qt::WA_StyledBackground); // nécessaire pour dessiner le cadre de la feuille de style
    auto* layout = new QVBoxLayout(m_central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_banner = new QLabel(QStringLiteral("MODE SPECTACLE — structure, propriétés et routage verrouillés"), m_central);
    m_banner->setObjectName(QStringLiteral("showModeBanner"));
    m_banner->setAlignment(Qt::AlignCenter);
    m_banner->setStyleSheet(QStringLiteral("QLabel#showModeBanner { background: #c2410c; color: white; "
                                           "font-weight: bold; padding: 6px; letter-spacing: 1px; }"));
    m_banner->hide();
    layout->addWidget(m_banner);

    // Recherche et filtre par type (affichage seulement).
    auto* filterBar = new QHBoxLayout;
    filterBar->setContentsMargins(6, 4, 6, 4);
    m_search = new QLineEdit(m_central);
    m_search->setObjectName(QStringLiteral("searchField"));
    m_search->setPlaceholderText(QStringLiteral("Rechercher (numéro, nom, notes)"));
    m_search->setClearButtonEnabled(true);
    m_typeFilter = new QComboBox(m_central);
    m_typeFilter->setObjectName(QStringLiteral("typeFilter"));
    m_typeFilter->addItem(QStringLiteral("Tous les types"), QString());
    for (const CueTypeId& type : {cuetype::Memo, cuetype::Wait, cuetype::Group, cuetype::Start, cuetype::Stop, cuetype::Audio})
        m_typeFilter->addItem(cueTypeIcon(type), m_types->find(type)->displayName(), type);
    filterBar->addWidget(m_search, 1);
    filterBar->addWidget(m_typeFilter);
    layout->addLayout(filterBar);
    layout->addWidget(m_view);
    connect(m_search, &QLineEdit::textChanged, this, &MainWindow::onFilterChanged);
    connect(m_typeFilter, &QComboBox::currentIndexChanged, this, &MainWindow::onFilterChanged);
    setCentralWidget(m_central);

    buildMenus();

    auto* unlockSeek = new QAction(this);
    unlockSeek->setObjectName(QStringLiteral("actionUnlockSeekBar"));
    onTriggered(unlockSeek, [] {}); // le panneau (dé)verrouille sa barre ; ici : la saisie en cours d'abord
    m_controlPanel = new ControlPanel(
        {m_go, m_stop, m_stopAll, m_panic, m_previous, m_next, m_resetPeaks, m_restartAtFailure, unlockSeek, m_pauseTarget,
         m_pauseAllToggle},
        this);
    auto* controlDock = new QDockWidget(QStringLiteral("Commandes générales"), this);
    controlDock->setObjectName(QStringLiteral("controlDock"));
    controlDock->setWidget(m_controlPanel);
    addDockWidget(Qt::TopDockWidgetArea, controlDock);
    auto sections = std::make_shared<InspectorSectionRegistry>();
    registerBuiltinSections(*sections);
    m_inspector = new Inspector(*m_dispatcher, sections, this);
    auto* inspectorDock = new QDockWidget(QStringLiteral("Inspecteur"), this);
    inspectorDock->setObjectName(QStringLiteral("inspectorDock"));
    inspectorDock->setWidget(m_inspector);
    addDockWidget(Qt::RightDockWidgetArea, inspectorDock);
    connect(m_inspector, &Inspector::editFailed, this, &MainWindow::showError);
    connect(m_inspector, &Inspector::mediaFileRequested, this, &MainWindow::chooseMediaFile);
    m_inspector->setMediaInfoProvider([this](const QString& path) { return m_model->mediaInfo(path); });

    QMenu* view = menuBar()->addMenu(QStringLiteral("&Affichage"));
    QAction* toggleControls = controlDock->toggleViewAction();
    toggleControls->setObjectName(QStringLiteral("actionToggleControlDock"));
    view->addAction(toggleControls);
    QAction* toggleInspector = inspectorDock->toggleViewAction();
    toggleInspector->setObjectName(QStringLiteral("actionToggleInspectorDock"));
    view->addAction(toggleInspector);
    view->addSeparator();
    view->addAction(m_expandAll);
    view->addAction(m_collapseAll);

    connect(m_dispatcher.get(), &CommandDispatcher::projectChanged, this, [this] {
        m_engine->setProject(m_dispatcher->snapshot());
        if (m_dispatcher->project().audioOutputs() != m_patchedOutputs) // sortie ajoutée, retirée, élargie…
            applyAudioPatch();
        else if (m_devicesWindow)
            m_devicesWindow->refresh(); // nombre de cues par sortie
        requestProbes();
        refreshPlayback(); // nom ou durée de la cible ou de la sélection
        updateTitle();
        updateActions();
        m_inspector->showCues(selectedCues(), currentCue());
    });
    connect(m_dispatcher.get(), &CommandDispatcher::modifiedChanged, this, &MainWindow::updateTitle);
    connect(m_dispatcher.get(), &CommandDispatcher::undoStackChanged, this, &MainWindow::updateActions);
    connect(m_dispatcher.get(), &CommandDispatcher::modeChanged, this, &MainWindow::onModeChanged);

    connect(m_proxy, &QAbstractItemModel::modelAboutToBeReset, this, &MainWindow::onModelAboutToReset);
    connect(m_proxy, &QAbstractItemModel::modelReset, this, &MainWindow::onModelReset);
    connect(m_model, &CueTreeModel::editFailed, this, &MainWindow::showError);
    connect(m_model, &CueTreeModel::dropRequested, this,
            [this](const QMimeData* mime, Qt::DropAction action, const ContainerRef& parent, CueId before, bool* accepted) {
                const Result<void> r = dropCues(mime, action, parent, before);
                *accepted = r.ok();
                if (!r.ok()) {
                    showError(r.error().message);
                    if (r.error().code != ErrorCode::LockedInShowMode && m_view->isVisible())
                        QTimer::singleShot(0, this, [this, message = r.error().message] {
                            QMessageBox::warning(this, QStringLiteral("Dépôt refusé"), message);
                        });
                }
            });
    // Groupes réduits : mémorisés seulement hors filtre (le filtre développe tout).
    connect(m_view, &QTreeView::collapsed, this, [this](const QModelIndex& i) {
        if (!m_proxy->isActive())
            m_collapsed.insert(cueAtView(i));
    });
    connect(m_view, &QTreeView::expanded, this, [this](const QModelIndex& i) {
        if (!m_proxy->isActive())
            m_collapsed.erase(cueAtView(i));
    });
    connect(m_view->selectionModel(), &QItemSelectionModel::currentChanged, this, [this] {
        // Geste de l'opérateur (pas la sélection qui suit la tête de lecture) : règles de la cible.
        if (!m_followingPlayhead)
            explicitlySelected(currentCue());
        else
            refreshPlayback();
        if (!m_followingPlayhead)
            m_engine->setPlayhead(currentCue());
        updateActions();
        updateControlPanel();
        m_inspector->showCues(selectedCues(), currentCue());
    });
    // Clic sur la ligne déjà sélectionnée (la sélection a suivi la tête de lecture) : c'est aussi
    // un geste explicite, sans changement de sélection.
    connect(m_view, &QAbstractItemView::pressed, this, [this](const QModelIndex& index) {
        if (const CueId cue = cueAtView(index); !cue.isNull() && cue == currentCue())
            explicitlySelected(cue);
    });
    connect(m_view, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QMenu* menu = createContextMenu();
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->popup(m_view->viewport()->mapToGlobal(pos));
    });
    connect(m_view->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
        updateActions();
        m_inspector->showCues(selectedCues(), currentCue());
    });

    connect(m_engine, &EngineHost::eventOccurred, this, &MainWindow::onEngineEvent);
    connect(m_engine, &EngineHost::statusChanged, this, [this] {
        m_model->setEngineStatus(m_engine->status());
        updateActions();
        updateControlPanel();
        // Relevé de la progression environ 30 fois par seconde tant que des cues jouent.
        if ((m_playback || m_meters) && !m_engine->status().active.empty()
            && (!m_playbackTimer->isActive() || m_playbackTimer->interval() != 33))
            m_playbackTimer->start(33);
    });
    m_probeRelay = std::make_shared<ProbeRelay>();
    m_probeRelay->target = this;
    m_playbackTimer = new QTimer(this);
    m_playbackTimer->setInterval(33);
    connect(m_playbackTimer, &QTimer::timeout, this, &MainWindow::refreshPlayback);
    connect(m_controlPanel, &ControlPanel::targetChosen, this,
            [this](const QString& id) { setTransportTarget(CueId::fromString(id)); });
    connect(m_controlPanel, &ControlPanel::seekRequested, this,
            [this](const QString& id, Duration position) { seekTarget(CueId::fromString(id), position); });
    connect(m_controlPanel, &ControlPanel::lockedSeekClick, this, [] {
        qCInfo(lcUi).noquote() << "Clic sur la barre de saut verrouillée (Mode Spectacle) : aucun saut";
    });
    connect(m_controlPanel, &ControlPanel::seekCancelled, this,
            [] { qCInfo(lcUi).noquote() << "Glissement sur la barre de saut annulé : aucun saut"; });
    connect(m_controlPanel, &ControlPanel::goToRequested, this,
            [this](const QString& id, const QString& text) { goToTarget(CueId::fromString(id), text); });
    m_model->setProbing(m_probe != nullptr);
    if (m_probe) {
        // Résultats livrés dans le fil de sondage : renvoyés vers l'interface (abandonnés si la
        // fenêtre a disparu entre-temps).
        m_probe->setListener([relay = m_probeRelay](const MediaFileInfo& info) {
            relay->post([info](MainWindow& w) { w.onMediaInfo(info); });
        });
    }
    connect(m_engine, &EngineHost::operationFailed, this, &MainWindow::showError);
    // Après un GO, la sélection suit la tête de lecture, sans la renvoyer au moteur. Si la cue
    // suivante est masquée par le filtre, la sélection est vidée : la tête de lecture reste
    // celle du moteur (affichée dans « Prochaine »).
    connect(m_engine, &EngineHost::playheadAdvanced, this, [this](CueId playhead) {
        flushPendingEdit(); // avant que l'inspecteur ne change de cue (voir selectCue)
        m_followingPlayhead = true;
        if (playhead.isNull() || !viewIndex(playhead).isValid())
            m_view->selectionModel()->clear();
        else
            selectCue(playhead);
        m_followingPlayhead = false;
        updateControlPanel();
    });

    // Indicateur permanent : un mot de passe protège la sortie du Mode Spectacle.
    m_passwordIndicator = new QLabel(QStringLiteral("Mot de passe Spectacle actif"), this);
    m_passwordIndicator->setObjectName(QStringLiteral("showPasswordIndicator"));
    m_passwordIndicator->setToolTip(QStringLiteral("Quitter le Mode Spectacle demande un mot de passe "
                                                   "(Édition › Préférences › Mode Spectacle)."));
    statusBar()->addPermanentWidget(m_passwordIndicator);
    updatePasswordIndicator();
    // Indicateur : le système a accordé le blocage de la mise en veille (Mode Spectacle).
    m_sleepIndicator = new QLabel(QStringLiteral("Veille bloquée"), this);
    m_sleepIndicator->setObjectName(QStringLiteral("sleepInhibitedIndicator"));
    m_sleepIndicator->setToolTip(QStringLiteral("Pendant le Mode Spectacle, la mise en veille du système est bloquée."));
    m_sleepIndicator->setVisible(false);
    statusBar()->addPermanentWidget(m_sleepIndicator);
    // Témoin permanent (6c.3) : des sorties audio ne sont pas utilisables ; un clic ouvre la fenêtre
    // Périphériques. Le message de la barre d'état ne dure que 10 secondes.
    m_patchIndicator = new QPushButton(this);
    m_patchIndicator->setObjectName(QStringLiteral("audioPatchIndicator"));
    m_patchIndicator->setFlat(true);
    m_patchIndicator->setCursor(Qt::PointingHandCursor);
    m_patchIndicator->setStyleSheet(QStringLiteral("color: #b91c1c; font-weight: bold;"));
    m_patchIndicator->setVisible(false);
    connect(m_patchIndicator, &QPushButton::clicked, this, [this] { (void)openDevicesWindow(); });
    statusBar()->addPermanentWidget(m_patchIndicator);
    // Branchements et débranchements : la liste réelle est relue chaque seconde (PipeWire ne
    // prévient pas l'interface) ; seul un changement recalcule le patch.
    if (m_audio) // corrections de retard de cette machine (synchronisation entre cartes)
        for (const auto& [device, us] : m_prefs.latencyCorrectionsUs)
            m_audio->setLatencyCorrection(device, Duration(us));
    m_deviceWatch = new QTimer(this);
    m_deviceWatch->setInterval(1000);
    connect(m_deviceWatch, &QTimer::timeout, this, &MainWindow::checkAudioDevices);
    if (m_audio)
        m_deviceWatch->start();

    qApp->installEventFilter(this);
    updateTitle();
    updateActions();
    if (!m_prefs.windowGeometry.isEmpty())
        restoreGeometry(m_prefs.windowGeometry);
    if (!m_prefs.windowState.isEmpty())
        restoreState(m_prefs.windowState);
    updateControlPanel();
    if (const auto& problem = m_prefsStore->problem())
        showStatus(problem->message);
    else if (!m_shortcutProblem.isEmpty())
        showStatus(m_shortcutProblem);
    applyAudioPatch();
    refreshPlayback();
}

void MainWindow::applyAudioPatch()
{
    const Project& project = m_dispatcher->project();
    m_patchedOutputs = project.audioOutputs();
    const bool first = !m_patchApplied;
    const AudioPatch previous = m_patch.engine;
    m_knownDevices = m_audio ? m_audio->devices() : std::vector<AudioDeviceInfo>{};
    // Nom lisible des périphériques présents, retenu pour le montrer pendant une absence (K31).
    if (Preferences named = withDeviceInfoRemembered(m_prefs, m_knownDevices); named != m_prefs) {
        if (auto r = m_prefsStore->save(named); r.ok())
            m_prefs = std::move(named);
        else
            qCWarning(lcUi).noquote() << "Noms des périphériques non retenus :" << r.error().message;
    }
    m_patch = resolveAudioPatch(project, m_prefs, legacyAudioPatchAllowed(), m_knownDevices);
    updatePatchIndicator();
    if (m_audio) { // sans moteur audio, les cues échouent déjà avec leur propre message (K22)
        std::map<AudioOutputDefId, CueTreeModel::OutputProblem> problems;
        for (const OutputPatchStatus& s : m_patch.outputs)
            if (s.state != OutputPatchState::Patched)
                problems[s.output] = {s.state == OutputPatchState::DeviceAbsent      ? QStringLiteral("Périphérique absent")
                                      : s.state == OutputPatchState::NotEnoughChannels ? QStringLiteral("Canaux insuffisants")
                                                                                       : QStringLiteral("Sortie non reliée"),
                                      QStringLiteral("Sortie %1. Fenêtre › Périphériques…").arg(s.describe())};
        m_model->setOutputProblems(std::move(problems));
    }
    if (m_devicesWindow)
        m_devicesWindow->refresh();
    if (!m_audio)
        return;
    for (const OutputPatchStatus& s : m_patch.outputs)
        qCInfo(lcUi).noquote() << QStringLiteral("Patch audio : %1%2").arg(s.describe(), s.fromLegacy ? QStringLiteral(" (ancien réglage)") : QString());
    // Même patch qu'avant (enregistrement d'un projet migré…) : rien à transmettre au moteur.
    if (first || m_patch.engine != previous) {
        m_patchApplied = true;
        if (auto r = m_audio->applyPatch(m_patch.engine); !r.ok()) // un périphérique absent : rouvert à son retour
            qCWarning(lcUi).noquote() << "Patch audio :" << r.error().message;
    }
    if (const QString warning = audioPatchWarning(); !warning.isEmpty())
        showStatus(warning);
}

namespace {
bool sameDevices(const std::vector<AudioDeviceInfo>& a, const std::vector<AudioDeviceInfo>& b)
{
    return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const AudioDeviceInfo& x, const AudioDeviceInfo& y) {
        return x.persistentId == y.persistentId && x.name == y.name && x.connected == y.connected &&
               x.maxOutputChannels == y.maxOutputChannels && x.channelNames == y.channelNames;
    });
}
} // namespace

void MainWindow::checkAudioDevices()
{
    if (!m_audio)
        return;
    if (!sameDevices(m_audio->devices(), m_knownDevices)) {
        qCInfo(lcUi) << "Liste des périphériques audio changée : patch recalculé";
        applyAudioPatch(); // le moteur ne reçoit un patch que s'il change ; absent : rouvert à son retour
    }
}

void MainWindow::updatePatchIndicator()
{
    const QStringList unusable = m_patch.unusableNames();
    QStringList absent, details;
    for (const OutputPatchStatus& s : m_patch.outputs) {
        if (s.state == OutputPatchState::DeviceAbsent)
            absent << s.outputName;
        if (s.state != OutputPatchState::Patched)
            details << s.describe();
    }
    QString text;
    if (!unusable.isEmpty())
        text = QStringLiteral("⚠ %1 sortie(s) audio non reliée(s) : %2").arg(unusable.size()).arg(unusable.join(QStringLiteral(", ")));
    else if (!absent.isEmpty())
        text = QStringLiteral("⚠ Périphérique audio absent : %1").arg(absent.join(QStringLiteral(", ")));
    m_patchIndicator->setText(text);
    m_patchIndicator->setToolTip(details.join(QLatin1Char('\n')) + QStringLiteral("\nCliquez pour ouvrir la fenêtre Périphériques."));
    m_patchIndicator->setVisible(m_audio && !text.isEmpty());
}

DevicesWindow* MainWindow::openDevicesWindow()
{
    if (!m_devicesWindow) {
        DevicesWindow::Context c;
        c.devices = [this] { return m_audio ? m_audio->devices() : std::vector<AudioDeviceInfo>{}; };
        c.diagnostics = [this] { return m_audio ? m_audio->diagnostics() : AudioDiagnostics{}; };
        c.project = [this]() -> const Project& { return m_dispatcher->project(); };
        c.patch = [this]() -> const PatchResolution& { return m_patch; };
        c.proposals = [this] { return audioPatchProposals(m_dispatcher->project(), m_prefs, m_knownDevices); };
        c.locked = [this] { return m_dispatcher->mode() == AppMode::Show; };
        c.setPoint = [this](AudioOutputDefId id, std::optional<AudioPatchPoint> point) { return setAudioPatchPoint(id, std::move(point)); };
        c.applyProposals = [this](const std::vector<PatchProposal>& p) { return applyPatchProposals(p); };
        c.submit = [this](edit::CommandResult r) -> Result<void> {
            if (!r.ok())
                return r.error();
            return m_dispatcher->execute(std::move(r).value());
        };
        c.latencyCorrection = [this](const QString& device) {
            const auto it = m_prefs.latencyCorrectionsUs.find(device);
            return Duration(it == m_prefs.latencyCorrectionsUs.end() ? 0 : it->second);
        };
        c.setLatencyCorrection = [this](const QString& device, Duration d) { return setLatencyCorrection(device, d); };
        m_devicesWindow = new DevicesWindow(std::move(c), this);
        m_devicesWindow->setAttribute(Qt::WA_DeleteOnClose);
        connect(m_devicesWindow, &DevicesWindow::failed, this, &MainWindow::showError);
    }
    m_devicesWindow->show();
    m_devicesWindow->raise();
    m_devicesWindow->activateWindow();
    return m_devicesWindow;
}

Result<void> MainWindow::applyPatchProposals(const std::vector<PatchProposal>& accepted)
{
    auto next = m_patchManager.withProposals(m_prefs, m_dispatcher->project(), accepted, displayName());
    if (!next)
        return next.error();
    if (auto r = m_prefsStore->save(next.value()); !r.ok())
        return Error{r.error().code, QStringLiteral("Patch audio non modifié : les préférences n'ont pas pu être enregistrées. %1")
                                         .arg(r.error().message)};
    m_prefs = std::move(next).value();
    applyAudioPatch();
    return {};
}

QString MainWindow::audioPatchWarning() const
{
    if (!m_audio)
        return {};
    const QStringList unusable = m_patch.unusableNames();
    if (!unusable.isEmpty())
        return QStringLiteral("%1 sortie(s) audio non reliée(s) sur cette machine : %2. Leurs cues échoueront, sans son "
                              "ailleurs. Réglage : Fenêtre › Périphériques…")
            .arg(unusable.size())
            .arg(unusable.join(QStringLiteral(", ")));
    QStringList absent;
    for (const OutputPatchStatus& s : m_patch.outputs)
        if (s.state == OutputPatchState::DeviceAbsent)
            absent << s.describe();
    return absent.join(QStringLiteral(" ; "));
}

Result<void> MainWindow::setAudioPatchPoint(AudioOutputDefId output, std::optional<AudioPatchPoint> point)
{
    auto next = m_patchManager.withPoint(m_prefs, m_dispatcher->project(), output, std::move(point), displayName());
    if (!next)
        return next.error();
    if (auto r = m_prefsStore->save(next.value()); !r.ok())
        return Error{r.error().code, QStringLiteral("Patch audio non modifié : les préférences n'ont pas pu être enregistrées. %1")
                                         .arg(r.error().message)};
    m_prefs = std::move(next).value();
    applyAudioPatch();
    return {};
}

Result<void> MainWindow::setLatencyCorrection(const QString& device, Duration correction)
{
    if (m_dispatcher->mode() == AppMode::Show)
        return Error{ErrorCode::InvalidState, QStringLiteral("Mode Spectacle : le matériel est verrouillé, correction du retard non modifiée.")};
    if (std::abs(correction.count()) > Preferences::kMaxLatencyCorrectionUs)
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Correction du retard hors limites (±1 s).")};
    Preferences next = m_prefs;
    if (correction.count() == 0)
        next.latencyCorrectionsUs.erase(device);
    else
        next.latencyCorrectionsUs[device] = correction.count();
    if (auto r = m_prefsStore->save(next); !r.ok())
        return Error{r.error().code, QStringLiteral("Correction du retard non modifiée : les préférences n'ont pas pu être "
                                                    "enregistrées. %1").arg(r.error().message)};
    m_prefs = std::move(next);
    if (m_audio)
        m_audio->setLatencyCorrection(device, correction);
    qCInfo(lcUi).noquote() << QStringLiteral("Correction du retard de « %1 » : %2 ms")
                                  .arg(device)
                                  .arg(double(correction.count()) / 1000.0, 0, 'f', 2);
    return {};
}

MainWindow::~MainWindow()
{
    if (m_probe)
        m_probe->setListener(nullptr); // attend un éventuel appel en cours ; plus aucun ensuite
    {
        std::lock_guard lock(m_probeRelay->mutex); // idem pour les examens (dépôts) en cours
        m_probeRelay->target = nullptr;
    }
    stopBundle(); // annule la copie en cours et attend son fil ; rien n'en reste
    m_playbackTimer->stop();
    qApp->removeEventFilter(this);
    m_view->setModel(nullptr);
    delete m_proxy;
    delete m_model;
    delete m_engine; // arrête les cues et le thread moteur
}

QAction* MainWindow::addAction(QMenu* menu, const QString& name, const QString& text, const QString& shortcutId,
                               void (MainWindow::*slot)())
{
    QAction* action = menu->addAction(text);
    action->setObjectName(name);
    onTriggered(action, [this, slot] { (this->*slot)(); });
    if (!shortcutId.isEmpty())
        bindShortcut(shortcutId, action);
    return action;
}

void MainWindow::onTriggered(QAction* action, std::function<void()> handler)
{
    action->setProperty(kFlushesProperty, true);
    connect(action, &QAction::triggered, this, [this, handler = std::move(handler)] {
        flushPendingEdit();
        handler();
    });
}

void MainWindow::flushPendingEdit()
{
    // Un champ en cours de saisie n'est validé qu'en le quittant, et les boutons du transport ne
    // prennent pas le focus (P3-1 : « ∞ » tapé dans Lectures, clic sur GO, une seule lecture).
    m_inspector->flush();
    // Éditeur ouvert dans la liste (nom, numéro, durées) : validé, puis fermé.
    const auto editors = m_view->viewport()->findChildren<QWidget*>(Qt::FindDirectChildrenOnly);
    for (QWidget* editor : editors)
        if (editor->isVisible()) {
            emit m_view->itemDelegate()->commitData(editor);
            emit m_view->itemDelegate()->closeEditor(editor, QAbstractItemDelegate::NoHint);
        }
}

void MainWindow::bindShortcut(const QString& id, QAction* action)
{
    Q_ASSERT(findShortcut(id));
    m_shortcutActions.emplace_back(id, action);
}

void MainWindow::buildMenus()
{
    QMenu* file = menuBar()->addMenu(QStringLiteral("&Fichier"));
    m_new = addAction(file, QStringLiteral("actionNew"), QStringLiteral("&Nouveau"), QStringLiteral("newProject"),
                      &MainWindow::actNew);
    m_open = addAction(file, QStringLiteral("actionOpen"), QStringLiteral("&Ouvrir…"), QStringLiteral("open"),
                       &MainWindow::actOpen);
    m_recentMenu = file->addMenu(QStringLiteral("Fichiers &récents"));
    m_recentMenu->setObjectName(QStringLiteral("menuRecent"));
    connect(m_recentMenu, &QMenu::aboutToShow, this, &MainWindow::rebuildRecentMenu);
    rebuildRecentMenu();
    m_save = file->addAction(QStringLiteral("&Enregistrer"));
    m_save->setObjectName(QStringLiteral("actionSave"));
    bindShortcut(QStringLiteral("save"), m_save);
    onTriggered(m_save, [this] { actSave(); });
    QAction* saveAs = file->addAction(QStringLiteral("Enregistrer &sous…"));
    saveAs->setObjectName(QStringLiteral("actionSaveAs"));
    bindShortcut(QStringLiteral("saveAs"), saveAs);
    onTriggered(saveAs, [this] { actSaveAs(); });
    file->addSeparator();
    m_bundleAction = addAction(file, QStringLiteral("actionBundle"), QStringLiteral("&Regrouper pour l'export…"), {},
                               &MainWindow::actBundle);
    file->addSeparator();
    QAction* quit = file->addAction(QStringLiteral("&Quitter"));
    quit->setObjectName(QStringLiteral("actionQuit"));
    bindShortcut(QStringLiteral("quit"), quit);
    onTriggered(quit, [this] { close(); });

    QMenu* editMenu = menuBar()->addMenu(QStringLiteral("É&dition"));
    m_undo = addAction(editMenu, QStringLiteral("actionUndo"), QStringLiteral("&Annuler"), QStringLiteral("undo"),
                       &MainWindow::actUndo);
    m_redo = addAction(editMenu, QStringLiteral("actionRedo"), QStringLiteral("&Rétablir"), QStringLiteral("redo"),
                       &MainWindow::actRedo);
    editMenu->addSeparator();
    m_delete = addAction(editMenu, QStringLiteral("actionDelete"), QStringLiteral("&Supprimer"), QStringLiteral("delete"),
                         &MainWindow::actDelete);

    QMenu* cueMenu = menuBar()->addMenu(QStringLiteral("&Cue"));
    const std::pair<CueTypeId, QString> creatable[] = {{cuetype::Memo, QStringLiteral("newMemo")},
                                                       {cuetype::Wait, QStringLiteral("newWait")},
                                                       {cuetype::Group, QStringLiteral("newGroup")},
                                                       {cuetype::Start, QStringLiteral("newStart")},
                                                       {cuetype::Stop, QStringLiteral("newStop")},
                                                       {cuetype::Audio, QStringLiteral("newAudio")}};
    for (const auto& [type, shortcutId] : creatable) {
        const ICueType* t = m_types->find(type);
        QAction* a = cueMenu->addAction(QStringLiteral("Nouvelle cue %1").arg(t->displayName()));
        a->setObjectName(QStringLiteral("actionNew_%1").arg(type));
        bindShortcut(shortcutId, a);
        onTriggered(a, [this, type] {
            if (auto r = createCue(type); !r.ok())
                showError(r.error().message);
        });
        m_createActions.push_back(a);
    }
    cueMenu->addSeparator();
    m_toggleEnabled = addAction(cueMenu, QStringLiteral("actionToggleEnabled"), QStringLiteral("Désactiver la cue"),
                                {}, &MainWindow::actToggleEnabled);
    m_findMissing = addAction(cueMenu, QStringLiteral("actionFindMissing"), QStringLiteral("Rechercher les fichiers manquants…"),
                              {}, &MainWindow::actFindMissing);
    m_indent = addAction(cueMenu, QStringLiteral("actionIndent"), QStringLiteral("Mettre dans le groupe précédent"),
                         QStringLiteral("enterGroup"), &MainWindow::actIndent);
    m_moveUp = addAction(cueMenu, QStringLiteral("actionMoveUp"), QStringLiteral("Monter"), QStringLiteral("moveUp"),
                         &MainWindow::actMoveUp);
    m_moveDown = addAction(cueMenu, QStringLiteral("actionMoveDown"), QStringLiteral("Descendre"),
                           QStringLiteral("moveDown"), &MainWindow::actMoveDown);
    m_outdent = addAction(cueMenu, QStringLiteral("actionOutdent"), QStringLiteral("Sortir du groupe"),
                          QStringLiteral("leaveGroup"), &MainWindow::actOutdent);
    buildListActions(editMenu, cueMenu);
    editMenu->addSeparator();
    m_preferences = addAction(editMenu, QStringLiteral("actionPreferences"), QStringLiteral("&Préférences…"),
                              QStringLiteral("preferences"), &MainWindow::actPreferences);
    m_preferences->setMenuRole(QAction::PreferencesRole);

    QMenu* run = menuBar()->addMenu(QStringLiteral("E&xécution"));
    m_go = addAction(run, QStringLiteral("actionGo"), QStringLiteral("GO"), QStringLiteral("go"), &MainWindow::actGo);
    m_stop = addAction(run, QStringLiteral("actionStop"), QStringLiteral("Arrêter la sélection"), QStringLiteral("stop"),
                       &MainWindow::actStop);
    m_stopAll = addAction(run, QStringLiteral("actionStopAll"), QStringLiteral("Tout arrêter"), QStringLiteral("stopAll"),
                          &MainWindow::actStopAll);
    bindShortcut(QStringLiteral("stopAllAnywhere"), m_stopAll);
    run->addSeparator();
    m_panic = addAction(run, QStringLiteral("actionPanic"), QStringLiteral("PANIC"), QStringLiteral("panic"),
                        &MainWindow::actPanic);
    bindShortcut(QStringLiteral("panicOutsideInput"), m_panic);
    run->addSeparator();
    m_previous = addAction(run, QStringLiteral("actionPrevious"), QStringLiteral("Cue précédente"),
                           QStringLiteral("previous"), &MainWindow::actPrevious);
    m_next = addAction(run, QStringLiteral("actionNext"), QStringLiteral("Cue suivante"), QStringLiteral("next"),
                       &MainWindow::actNext);
    run->addSeparator();
    m_pauseSelection = addAction(run, QStringLiteral("actionPause"), QStringLiteral("Mettre en pause la sélection"),
                                 QStringLiteral("pause"), &MainWindow::actPause);
    m_resumeSelection = addAction(run, QStringLiteral("actionResume"), QStringLiteral("Reprendre la sélection"),
                                  QStringLiteral("resume"), &MainWindow::actResume);
    m_pauseAll = addAction(run, QStringLiteral("actionPauseAll"), QStringLiteral("Tout mettre en pause"),
                           QStringLiteral("pauseAll"), &MainWindow::actPauseAll);
    m_resumeAll = addAction(run, QStringLiteral("actionResumeAll"), QStringLiteral("Tout reprendre"),
                            QStringLiteral("resumeAll"), &MainWindow::actResumeAll);
    m_pauseTarget = addAction(run, QStringLiteral("actionPauseTarget"), QStringLiteral("Pause cible"), {},
                              &MainWindow::actTogglePauseTarget);
    m_pauseAllToggle = addAction(run, QStringLiteral("actionPauseAllToggle"), QStringLiteral("Tout en pause"), {},
                                 &MainWindow::actTogglePauseAll);
    m_restart = addAction(run, QStringLiteral("actionRestart"), QStringLiteral("Redémarrer la sélection"),
                          QStringLiteral("restart"), &MainWindow::actRestart);
    run->addSeparator();
    // Étape 6b : déplacement et lancement à une position (exploitation : actifs en Mode Spectacle).
    m_goTo = addAction(run, QStringLiteral("actionGoTo"), QStringLiteral("Aller à… (dans la cible)"), QStringLiteral("goTo"),
                       &MainWindow::actGoTo);
    m_startAt = addAction(run, QStringLiteral("actionStartAt"), QStringLiteral("Lancer à…"), QStringLiteral("startAt"),
                          &MainWindow::actStartAt);
    m_restartAtFailure = addAction(run, QStringLiteral("actionRestartAtFailure"),
                                   QStringLiteral("Relancer à la position de l'échec…"), QStringLiteral("restartAtFailure"),
                                   &MainWindow::actRestartAtFailure);
    run->addSeparator();
    // Exploitation (jamais dans la pile d'annulation) : active aussi en Mode Spectacle.
    m_resetPeaks = addAction(run, QStringLiteral("actionResetPeaks"), QStringLiteral("Réinitialiser les crêtes"), {},
                             &MainWindow::actResetPeaks);

    QMenu* mode = menuBar()->addMenu(QStringLiteral("&Mode"));
    m_enterShow = addAction(mode, QStringLiteral("actionEnterShowMode"), QStringLiteral("Passer en Mode &Spectacle"), {},
                            &MainWindow::actEnterShowMode);
    m_leaveShow = addAction(mode, QStringLiteral("actionLeaveShowMode"), QStringLiteral("Revenir en Mode &Édition…"), {},
                            &MainWindow::actLeaveShowMode);
    mode->addSeparator();
    m_setPassword = addAction(mode, QStringLiteral("actionSetShowPassword"),
                              QStringLiteral("Mot de passe du Mode Spectacle…"), {}, &MainWindow::actSetShowPassword);

    QMenu* windowMenu = menuBar()->addMenu(QStringLiteral("Fe&nêtre"));
    QAction* devices = windowMenu->addAction(QStringLiteral("&Périphériques…"));
    devices->setObjectName(QStringLiteral("actionDevices"));
    onTriggered(devices, [this] { (void)openDevicesWindow(); });

    // Raccourcis enregistrés (valeurs par défaut si le réglage enregistré est invalide).
    ShortcutMap shortcuts = resolveShortcuts(m_prefs.shortcuts);
    if (const QStringList problems = validateShortcuts(shortcuts); !problems.isEmpty()) {
        qCWarning(lcUi).noquote() << "Raccourcis enregistrés invalides, valeurs par défaut utilisées :"
                                  << problems.join(QLatin1Char(' '));
        m_shortcutProblem = QStringLiteral("Raccourcis enregistrés invalides (%1) : valeurs par défaut utilisées.")
                                .arg(problems.front());
        shortcuts = defaultShortcuts();
    }
    applyShortcuts(shortcuts);
}

QList<QAction*> MainWindow::shortcutActions(const QString& id) const
{
    QList<QAction*> actions;
    for (const auto& [entry, action] : m_shortcutActions)
        if (entry == id)
            actions << action;
    return actions;
}

void MainWindow::applyShortcuts(const ShortcutMap& shortcuts)
{
    std::map<QAction*, QList<QKeySequence>> perAction;
    m_globalShortcuts.clear();
    for (const auto& [id, action] : m_shortcutActions) {
        const QList<QKeySequence>& sequences = shortcuts.at(id);
        perAction[action] += sequences;
        // Portée « partout » : traitée par le filtre d'événements, quel que soit le focus.
        if (findShortcut(id)->scope == ShortcutScope::Anywhere)
            for (const QKeySequence& s : sequences)
                m_globalShortcuts.emplace_back(s, action);
    }
    for (auto& [action, sequences] : perAction)
        action->setShortcuts(sequences);
    m_shortcuts = shortcuts;
}

// ---------------------------------------------------------------------------------------------
// État de la fenêtre

QString MainWindow::displayName() const
{
    const QString name = m_filePath.isEmpty() ? m_dispatcher->project().name() : QFileInfo(m_filePath).completeBaseName();
    return name.isEmpty() ? kUntitled : name;
}

void MainWindow::updateTitle()
{
    const QString prefix = m_dispatcher->mode() == AppMode::Show ? QStringLiteral("[SPECTACLE] ") : QString();
    setWindowTitle(QStringLiteral("%1%2[*] — Cueba - Libre").arg(prefix, displayName()));
    setWindowModified(m_dispatcher->isModified());
}

CueId MainWindow::cueAtView(const QModelIndex& index) const { return m_model->cueAt(m_proxy->mapToSource(index)); }
CueListId MainWindow::listAtView(const QModelIndex& index) const { return m_model->listAt(m_proxy->mapToSource(index)); }

QModelIndex MainWindow::viewIndex(CueId cue, int column) const
{
    return m_proxy->mapFromSource(m_model->indexOf(cue, column));
}

CueId MainWindow::currentCue() const { return cueAtView(m_view->selectionModel()->currentIndex()); }

std::vector<CueId> MainWindow::selectedCues() const
{
    std::vector<CueId> ids;
    for (const QModelIndex& index : m_view->selectionModel()->selectedRows())
        if (const CueId id = cueAtView(index); !id.isNull())
            ids.push_back(id);
    return ids;
}

void MainWindow::selectCue(CueId cue)
{
    // Changement de cue courante par programme : la saisie en cours va d'abord à la cue qu'elle
    // concerne (sinon l'inspecteur l'appliquerait à la nouvelle). Elle est validée avant, jamais
    // pendant le changement de sélection : la commande reconstruit la liste. Un clic dans la
    // liste n'en a pas besoin : le champ perd le focus avant que la sélection ne change.
    flushPendingEdit();
    const QModelIndex index = viewIndex(cue);
    if (!index.isValid())
        return;
    m_view->selectionModel()->setCurrentIndex(index, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    m_view->scrollTo(index);
}

void MainWindow::selectCues(const std::vector<CueId>& cues)
{
    flushPendingEdit(); // voir selectCue
    QItemSelection selection;
    for (const CueId& id : cues)
        if (const QModelIndex i = viewIndex(id); i.isValid())
            selection.select(i, viewIndex(id, CueTreeModel::ColumnCount - 1));
    m_view->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect);
    if (!cues.empty())
        if (const QModelIndex first = viewIndex(cues.front()); first.isValid()) {
            m_view->selectionModel()->setCurrentIndex(first, QItemSelectionModel::NoUpdate);
            m_view->scrollTo(first);
        }
}

void MainWindow::updateActions()
{
    const Project& p = m_dispatcher->project();
    const bool editing = m_dispatcher->mode() != AppMode::Show;
    if (m_inspector) // K44 : changement d'une cue qui joue = au prochain départ (dit dans l'inspecteur)
        m_inspector->setPlaying(editing && !currentCue().isNull() && m_engine->state(currentCue()) != CueRunState::Idle);
    m_new->setEnabled(editing);
    m_open->setEnabled(editing);
    for (QAction* a : m_createActions)
        a->setEnabled(editing);
    m_enterShow->setEnabled(editing);
    m_leaveShow->setEnabled(!editing);
    m_setPassword->setEnabled(editing);
    m_preferences->setEnabled(editing);
    m_undo->setEnabled(editing && m_dispatcher->canUndo());
    m_undo->setText(m_dispatcher->canUndo() ? QStringLiteral("&Annuler « %1 »").arg(m_dispatcher->undoText())
                                            : QStringLiteral("&Annuler"));
    m_redo->setEnabled(editing && m_dispatcher->canRedo());
    m_redo->setText(m_dispatcher->canRedo() ? QStringLiteral("&Rétablir « %1 »").arg(m_dispatcher->redoText())
                                            : QStringLiteral("&Rétablir"));

    const std::vector<CueId> selection = selectedCues();
    m_delete->setEnabled(editing && !selection.empty());
    bool anySelectedActive = false;
    for (const CueId& id : selection)
        anySelectedActive = anySelectedActive || m_engine->state(id) != CueRunState::Idle;
    m_stop->setEnabled(anySelectedActive);
    m_stopAll->setEnabled(m_engine->hasActiveCues());
    // Pause, reprise, redémarrage : actions d'exploitation, actives aussi en Mode Spectacle.
    bool selectedPausable = false, selectedPaused = false, anyPaused = false;
    for (const CueId& id : selection) {
        const CueRunState st = m_engine->state(id);
        selectedPaused = selectedPaused || st == CueRunState::Paused;
        selectedPausable = selectedPausable || (st != CueRunState::Idle && st != CueRunState::Paused);
    }
    for (const auto& [id, st] : m_engine->status().active)
        anyPaused = anyPaused || st == CueRunState::Paused;
    m_pauseSelection->setEnabled(selectedPausable);
    m_resumeSelection->setEnabled(selectedPaused);
    m_pauseAll->setEnabled(m_engine->hasActiveCues());
    m_resumeAll->setEnabled(anyPaused);
    // Boutons du panneau (0.3.1) : ils disent ce qu'ils feront.
    const CueRunState targetState = m_target.isNull() ? CueRunState::Idle : m_engine->state(m_target);
    m_pauseTarget->setEnabled(targetState != CueRunState::Idle);
    m_pauseTarget->setText(targetState == CueRunState::Paused ? QStringLiteral("Reprendre la cible") : QStringLiteral("Pause cible"));
    m_pauseAllToggle->setEnabled(m_engine->hasActiveCues());
    m_pauseAllToggle->setText(everythingPaused() ? QStringLiteral("Tout reprendre") : QStringLiteral("Tout en pause"));
    m_restart->setEnabled(!selection.empty());
    // Étape 6b : actions d'exploitation, actives aussi en Mode Spectacle.
    {
        const Cue* target = p.findCue(m_target);
        const bool targetPlays = target && m_engine->status().active.count(m_target);
        m_goTo->setEnabled(targetPlays && target->paramsAs<AudioParams>());
        const Cue* candidate = p.findCue(launchCandidate());
        m_startAt->setEnabled(candidate && candidate->paramsAs<AudioParams>());
        m_startAt->setText(candidate ? QStringLiteral("Lancer « %1 » à…").arg(cueLabel(*candidate)) : QStringLiteral("Lancer à…"));
        const auto failure = candidate ? m_engine->status().failures.find(candidate->id()) : m_engine->status().failures.end();
        const bool canRestart = failure != m_engine->status().failures.end();
        m_restartAtFailure->setEnabled(canRestart);
        m_restartAtFailure->setText(canRestart ? QStringLiteral("Relancer à %1…").arg(formatClock(failure->second.position))
                                               : QStringLiteral("Relancer à la position de l'échec…"));
        m_restartAtFailure->setToolTip(
            QStringLiteral("Position remise à la sortie au moment de l'échec : ce qui a été réellement entendu est un peu "
                           "avant (latence du périphérique et tampons)."));
        m_controlPanel->setSeekLock(!editing && m_prefs.lockSeekBarInShowMode);
    }
    // PANIC reste toujours disponible : en urgence, on ne vérifie pas l'état d'abord.

    const CueId current = currentCue();
    const Cue* cue = p.findCue(current);
    m_go->setEnabled(cue != nullptr || p.findCue(m_engine->status().playhead));
    m_previous->setEnabled(!neighbourCue(false).isNull());
    m_next->setEnabled(!neighbourCue(true).isNull());
    bool allEnabled = true;
    for (const CueId& id : selection)
        allEnabled = allEnabled && p.findCue(id)->enabled;
    m_toggleEnabled->setEnabled(editing && !selection.empty());
    m_findMissing->setEnabled(editing && m_probe != nullptr);
    m_bundleAction->setEnabled(m_dispatcher->mode() == AppMode::Edit && m_probe != nullptr && !isBundling());
    // Regroupement en cours : priorité basse dès qu'une cue joue ou que le spectacle commence.
    if (m_bundleJob && !m_bundleJob->control.lowPriority
        && (m_engine->hasActiveCues() || m_dispatcher->mode() != AppMode::Edit)) {
        m_bundleJob->control.lowPriority = true;
        showStatus(QStringLiteral("Des cues jouent : le regroupement continue en priorité basse."));
    }
    m_toggleEnabled->setText(allEnabled ? QStringLiteral("Désactiver la sélection") : QStringLiteral("Activer la sélection"));
    m_cut->setEnabled(editing && !selection.empty());
    m_copy->setEnabled(!selection.empty());
    m_paste->setEnabled(editing);
    m_duplicate->setEnabled(editing && !selection.empty());
    m_group->setEnabled(editing && !selection.empty());
    const ICueType* currentType = cue ? p.types().find(cue->type()) : nullptr;
    m_ungroup->setEnabled(editing && currentType && currentType->isContainer());
    m_renumber->setEnabled(editing && !selection.empty());
    m_colorMenu->setEnabled(editing && !selection.empty());
    for (QAction* a : m_colorActions)
        a->setEnabled(editing && !selection.empty());

    bool canIndent = false, canOutdent = false;
    if (cue) {
        const auto loc = p.locationOf(current);
        const auto* siblings = p.childrenOf(loc->parent);
        if (loc->index > 0) {
            const CueId previous = (*siblings)[static_cast<size_t>(loc->index - 1)];
            canIndent = p.canContainChildren(ContainerRef::group(previous));
        }
        canOutdent = !loc->parent.isList();
    }
    m_moveUp->setEnabled(editing && !selection.empty());
    m_moveDown->setEnabled(editing && !selection.empty());
    m_indent->setEnabled(editing && canIndent);
    m_outdent->setEnabled(editing && canOutdent);
}

void MainWindow::showStatus(const QString& message) { statusBar()->showMessage(message, 10000); }

void MainWindow::showError(const QString& message)
{
    qCWarning(lcUi).noquote() << message;
    showStatus(message);
}

bool MainWindow::refuseInShowMode(const QString& action)
{
    if (m_dispatcher->mode() != AppMode::Show)
        return false;
    showError(QStringLiteral("%1 impossible en Mode Spectacle : revenez en Mode Édition pour modifier le spectacle.")
                  .arg(action));
    return true;
}

void MainWindow::closeOpenEditors()
{
    // Les éditeurs du délégué sont des enfants directs de la zone d'affichage : fermés sans
    // validation (la saisie en cours est abandonnée).
    const auto editors = m_view->viewport()->findChildren<QWidget*>(Qt::FindDirectChildrenOnly);
    for (QWidget* editor : editors)
        if (editor->isVisible())
            emit m_view->itemDelegate()->closeEditor(editor, QAbstractItemDelegate::NoHint);
}

void MainWindow::onModeChanged()
{
    const bool show = m_dispatcher->mode() == AppMode::Show;
    if (m_devicesWindow)
        m_devicesWindow->refresh(); // verrouillée en Spectacle
    if (show)
        closeOpenEditors();
    m_view->setEditTriggers(show ? QAbstractItemView::NoEditTriggers
                                 : QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    m_view->setDragDropMode(show ? QAbstractItemView::NoDragDrop : QAbstractItemView::DragDrop);
    m_banner->setVisible(show);
    m_inspector->setReadOnly(show);
    // Cadre : la marge du conteneur laisse la bordure visible autour de la liste.
    m_central->setStyleSheet(show ? QStringLiteral("QWidget#centralFrame { border: 4px solid #c2410c; }") : QString());
    const int frame = show ? 4 : 0;
    m_central->layout()->setContentsMargins(frame, 0, frame, frame);
    qCInfo(lcUi) << (show ? "Mode Spectacle" : "Mode Édition");
    updateSleepInhibition(show);
    showStatus(show ? QStringLiteral("Mode Spectacle : le spectacle est verrouillé. GO, STOP et PANIC restent actifs.")
                    : QStringLiteral("Mode Édition."));
    updateTitle();
    updateActions();
}

void MainWindow::updateSleepInhibition(bool show)
{
    if (!m_sleep)
        return;
    if (!show) {
        const bool wasActive = m_sleep->isActive();
        m_sleep->release(); // relâche aussi une demande encore sans réponse
        m_sleepIndicator->setVisible(false);
        if (wasActive)
            qCInfo(lcUi) << "Mise en veille du système de nouveau permise";
        return;
    }
    m_sleep->acquire(QStringLiteral("Mode Spectacle"), [this](Result<void> r) {
        if (r.ok()) {
            m_sleepIndicator->setVisible(true);
            qCInfo(lcUi) << "Mise en veille du système bloquée pendant le Mode Spectacle";
            return;
        }
        // Refus du système : signalé, jamais bloquant (le Mode Spectacle reste actif).
        const QString message = QStringLiteral("La mise en veille du système n'a pas pu être bloquée (%1). "
                                               "Désactivez-la dans les réglages d'alimentation avant le spectacle.")
                                    .arg(r.error().message);
        showError(message);    // barre d'état et journal
        m_lastError = message; // reste affiché dans le panneau (Dernière erreur)
        updateControlPanel();
    });
}

void MainWindow::enterShowMode()
{
    flushPendingEdit(); // la saisie en cours est validée avant le verrou
    m_dispatcher->setMode(AppMode::Show);
}

Result<void> MainWindow::leaveShowMode(const QString& password)
{
    if (m_dispatcher->mode() != AppMode::Show)
        return {};
    if (m_prefs.showModePassword && !verifyPassword(password, *m_prefs.showModePassword)) {
        qCWarning(lcUi) << "Sortie du Mode Spectacle refusée : mot de passe incorrect";
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Mot de passe incorrect : le Mode Spectacle reste actif.")};
    }
    m_dispatcher->setMode(AppMode::Edit);
    return {};
}

Result<void> MainWindow::changeShowPassword(const QString& current, const QString& newPassword)
{
    return applyPreferences(m_prefs, PasswordChange{current, newPassword});
}

Result<void> MainWindow::applyPreferences(const Preferences& next, const std::optional<PasswordChange>& password)
{
    if (m_dispatcher->mode() == AppMode::Show)
        return Error{ErrorCode::LockedInShowMode, QStringLiteral("Les préférences ne se modifient pas en Mode Spectacle.")};
    const ShortcutMap shortcuts = resolveShortcuts(next.shortcuts);
    if (const QStringList problems = validateShortcuts(shortcuts); !problems.isEmpty())
        return Error{ErrorCode::InvalidArgument, problems.join(QLatin1Char('\n'))};
    if (next.numberIncrement < 1 || next.numberIncrement > 1000)
        return Error{ErrorCode::InvalidArgument, QStringLiteral("L'écart entre les numéros doit être compris entre 1 et 1000.")};
    if (next.panicFadeMs < 0 || next.panicFadeMs > 10000)
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Le fondu de PANIC doit être compris entre 0 et 10 s.")};
    // K14 : changer ou retirer un mot de passe existant demande le mot de passe actuel.
    if (password && m_prefs.showModePassword && !verifyPassword(password->current, *m_prefs.showModePassword)) {
        qCWarning(lcUi) << "Changement du mot de passe du Mode Spectacle refusé : mot de passe actuel incorrect";
        return Error{ErrorCode::InvalidArgument,
                     QStringLiteral("Mot de passe actuel incorrect : le mot de passe du Mode Spectacle n'a pas changé, "
                                    "et aucune autre préférence n'a été modifiée.")};
    }
    // Tout est vérifié. Le fichier est écrit d'abord : s'il ne peut pas l'être, rien ne change
    // en mémoire (la disposition des panneaux n'est pas concernée).
    Preferences updated = m_prefs;
    updated.shortcuts = next.shortcuts;
    updated.confirmDelete = next.confirmDelete;
    updated.numberIncrement = next.numberIncrement;
    updated.panicFadeMs = next.panicFadeMs;
    updated.lockSeekBarInShowMode = next.lockSeekBarInShowMode; // 6b (oublié d'abord : trouvé en P3-9)
    // Le patch audio ne passe pas par les Préférences : Fenêtre › Périphériques (MainWindow::setAudioPatchPoint).
    if (password) {
        if (password->newPassword.isEmpty())
            updated.showModePassword.reset();
        else
            updated.showModePassword = makePasswordHash(password->newPassword);
    }
    if (auto r = m_prefsStore->save(updated); !r.ok()) {
        qCWarning(lcUi).noquote() << "Préférences non enregistrées :" << r.error().message;
        return Error{r.error().code, QStringLiteral("Préférences non modifiées : elles n'ont pas pu être enregistrées. %1")
                                         .arg(r.error().message)};
    }
    m_prefs = std::move(updated);
    applyShortcuts(shortcuts);
    m_shortcutProblem.clear();
    updatePasswordIndicator();
    updateActions(); // verrou de la barre de saut, entre autres
    return {};
}

PreferencesDialog* MainWindow::createPreferencesDialog()
{
    auto* dialog = new PreferencesDialog(
        m_prefs, m_shortcuts,
        [this](const Preferences& next, const std::optional<PasswordChange>& password) {
            return applyPreferences(next, password);
        },
        this);
    connect(dialog, &PreferencesDialog::devicesWindowRequested, this, [this, dialog] {
        dialog->reject();
        (void)openDevicesWindow();
    });
    return dialog;
}

void MainWindow::openPreferences(int page)
{
    if (refuseInShowMode(QStringLiteral("Modification des préférences")))
        return;
    PreferencesDialog* dialog = createPreferencesDialog();
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setPage(static_cast<PreferencesDialog::Page>(page));
    if (dialog->exec() == QDialog::Accepted)
        showStatus(QStringLiteral("Préférences enregistrées."));
}

void MainWindow::actPreferences() { openPreferences(static_cast<int>(PreferencesDialog::Page::General)); }

void MainWindow::updatePasswordIndicator()
{
    const bool protectedExit = hasShowPassword();
    m_passwordIndicator->setVisible(protectedExit);
    m_banner->setText(protectedExit ? QStringLiteral("MODE SPECTACLE — structure, propriétés et routage verrouillés — "
                                                     "sortie protégée par mot de passe")
                                    : QStringLiteral("MODE SPECTACLE — structure, propriétés et routage verrouillés"));
    m_leaveShow->setText(protectedExit ? QStringLiteral("Revenir en Mode &Édition (mot de passe)…")
                                       : QStringLiteral("Revenir en Mode &Édition…"));
}

void MainWindow::savePreferences()
{
    if (auto r = m_prefsStore->save(m_prefs); !r.ok())
        showError(r.error().message);
}

void MainWindow::onEngineEvent(const EngineEvent& event)
{
    m_model->noteEvent(event);
    if (!m_target.isNull() && event.cue == m_target) {
        const QString at = m_lastTargetTimes ? formatClock(m_lastTargetTimes->elapsed) : QString();
        switch (event.type) {
        case EngineEvent::Type::Started: m_targetOutcome.clear(); break;
        case EngineEvent::Type::Finished: m_targetOutcome = QStringLiteral("terminée"); break;
        case EngineEvent::Type::Stopped:
            m_targetOutcome = at.isEmpty() ? QStringLiteral("arrêtée") : QStringLiteral("arrêtée à %1").arg(at);
            break;
        case EngineEvent::Type::Error: {
            // Position notée par le moteur (la même que « Relancer à… ») quand il en a une.
            const auto failure = m_engine->status().failures.find(event.cue);
            const QString where = failure != m_engine->status().failures.end() ? formatClock(failure->second.position) : at;
            m_targetOutcome = where.isEmpty() ? QStringLiteral("échec") : QStringLiteral("échec à %1").arg(where);
            break;
        }
        default: break;
        }
    }
    if (event.type == EngineEvent::Type::Started) {
        const Cue* cue = m_dispatcher->project().findCue(event.cue);
        if (cue && cue->paramsAs<AudioParams>()) {
            if (m_probe && !mediaPath(*cue).isEmpty())
                m_probe->request(mediaPath(*cue)); // fichier remplacé sur le disque : relu (sinon rien)
            // GO : la cue lancée devient la cible seulement si la cible actuelle ne joue plus.
            if (m_playback && (m_target.isNull() || !m_engine->status().active.count(m_target)))
                setTransportTarget(event.cue);
        }
    }
    if ((event.type == EngineEvent::Type::Error || event.type == EngineEvent::Type::Warning) && !event.message.isEmpty())
        showStatus(event.message);
    if (event.type == EngineEvent::Type::Error && !event.message.isEmpty()) {
        m_lastError = event.message;
        updateControlPanel();
    }
    refreshPlayback();
}

void MainWindow::onMediaInfo(const MediaFileInfo& info)
{
    m_model->setMediaInfo(info);
    m_inspector->showCues(selectedCues(), currentCue()); // « Fichier introuvable », « Relier… »
    refreshPlayback();
    // Fichiers introuvables (projet déplacé sans ses médias…) : signalés, avec le moyen de relier.
    const int missing = missingFileCount();
    if (missing > 0 && missing != m_lastMissingCount)
        showStatus(missing == 1 ? QStringLiteral("1 fichier introuvable : Cue › Rechercher les fichiers manquants…")
                                : QStringLiteral("%1 fichiers introuvables : Cue › Rechercher les fichiers manquants…").arg(missing));
    m_lastMissingCount = missing;
}

void MainWindow::requestProbes()
{
    if (!m_probe)
        return;
    m_dispatcher->project().forEachCue([this](const Cue& c, int) {
        if (c.paramsAs<AudioParams>() && !mediaPath(c).isEmpty() && m_requestedFiles.insert(mediaPath(c)).second)
            m_probe->request(mediaPath(c));
    });
}

void MainWindow::setTransportTarget(CueId cue)
{
    if (cue == m_target)
        return;
    m_target = cue;
    m_lastTargetTimes.reset();
    m_lastPassFraction = -1.0;
    m_targetOutcome.clear();
    m_model->setTarget(cue);
    if (const Cue* c = m_dispatcher->project().findCue(cue))
        qCInfo(lcUi).noquote() << "Cible du transport :" << cueLabel(*c);
    refreshPlayback();
}

void MainWindow::explicitlySelected(CueId cue)
{
    // Geste de l'opérateur sur une ligne : une ligne qui joue devient la cible ; une autre ligne
    // efface une cible qui ne joue plus (le panneau revient à la sélection). Une cible qui joue
    // n'est jamais remplacée par la sélection d'une ligne qui ne joue pas.
    if (m_playing.count(cue))
        setTransportTarget(cue);
    else if (!m_target.isNull() && cue != m_target && !m_playing.count(m_target))
        setTransportTarget({});
    refreshPlayback();
}

void MainWindow::refreshPlayback()
{
    // Instantané le plus pertinent de chaque cue : en lecture ou en pause, le plus récent.
    std::unordered_map<CueId, PlaybackSnapshot> playing;
    if (m_playback)
        for (PlaybackSnapshot& s : m_playback->active()) {
            if (s.state != PlaybackState::Running && s.state != PlaybackState::Paused)
                continue;
            const auto it = playing.find(s.cue);
            if (it == playing.end() || s.id > it->second.id)
                playing[s.cue] = std::move(s);
        }
    const Project& p = m_dispatcher->project();
    std::vector<std::pair<QString, QString>> choices;
    p.forEachCue([&](const Cue& c, int) {
        if (playing.count(c.id()))
            choices.emplace_back(c.id().toString(), cueLabel(c));
    });
    if (choices != m_targetChoices || (m_target.isNull() != m_targetChoices.empty())) {
        m_targetChoices = choices;
        m_controlPanel->setTargetChoices(choices, m_target.isNull() ? QString() : m_target.toString());
    }
    m_model->setPlayback(playing);
    m_playing = std::move(playing);

    const Cue* target = p.findCue(m_target);
    const bool targetActive = m_playing.count(m_target) || m_engine->status().active.count(m_target);
    if (target && targetActive) {
        // Cible en lecture (ou qui démarre : pas encore d'instantané, temps à zéro).
        ControlPanel::TargetView view;
        view.title = cueLabel(*target);
        view.cueId = m_target.toString();
        view.times = formatClock(Duration(0));
        if (const auto* a = target->paramsAs<AudioParams>(); a && m_playing.count(m_target)) {
            const std::optional<Duration> pass = passLength(*a, m_model->mediaInfo(mediaPath(*target)));
            const PlaybackSnapshot& snap = m_playing.at(m_target);
            const PlaybackTimes t = playbackTimes(*a, pass, snap);
            view.times = t.text();
            view.fraction = t.fraction;
            m_lastTargetTimes = t;
            // Déplacement (6b) : dans la passe en cours, de 0 (le Début) à sa longueur réelle.
            view.passLength = pass;
            if (pass && pass->count() > 0)
                view.passFraction = std::clamp(double(snap.position.count()) / double(pass->count()), 0.0, 1.0);
            m_lastPassFraction = view.passFraction;
        }
        const auto state = m_engine->status().active.find(m_target);
        view.paused = state != m_engine->status().active.end() && state->second == CueRunState::Paused;
        m_controlPanel->setTarget(view);
    } else if (target) {
        // La cible ne joue plus : elle reste affichée avec son issue, jusqu'au geste suivant.
        ControlPanel::TargetView view;
        view.title = cueLabel(*target);
        view.outcome = m_targetOutcome.isEmpty() ? QStringLiteral("ne joue plus") : m_targetOutcome;
        if (m_lastTargetTimes) {
            view.times = m_lastTargetTimes->text();
            view.fraction = m_targetOutcome == QStringLiteral("terminée") ? 1.0 : m_lastTargetTimes->fraction;
            view.passFraction = m_targetOutcome == QStringLiteral("terminée") ? 1.0 : m_lastPassFraction;
        }
        m_controlPanel->setTarget(view);
    } else if (m_engine->status().active.empty() && m_playing.empty()) {
        // Aucune cue ne joue : la sélection, atténuée, avec sa durée réelle.
        const Cue* selected = p.findCue(currentCue());
        if (!selected) {
            m_controlPanel->setTarget(std::nullopt);
        } else {
            ControlPanel::TargetView view;
            view.kind = ControlPanel::TargetView::Kind::Selection;
            view.title = cueLabel(*selected);
            const QString length = m_model->indexOf(selected->id(), CueTreeModel::Length).data().toString();
            view.times = QStringLiteral("00:00.0 · durée %1").arg(length.isEmpty() ? QStringLiteral("—") : length);
            view.fraction = 0.0;
            m_controlPanel->setTarget(view);
        }
    } else {
        m_controlPanel->setTarget(std::nullopt); // des cues jouent, aucune n'est choisie comme cible
    }
    const bool metersMoving = refreshMeters();
    // Rien ne joue et les vumètres sont au repos : relevé lent (sorties ouvertes ou perdues,
    // 2 fois par seconde) ; sans vumètres, arrêt.
    if (m_playing.empty() && m_engine->status().active.empty() && !metersMoving) {
        if (m_meters)
            m_playbackTimer->start(500);
        else
            m_playbackTimer->stop();
    } else if (m_playbackTimer->interval() != 33 || !m_playbackTimer->isActive()) {
        m_playbackTimer->start(33);
    }
}

bool MainWindow::refreshMeters()
{
    if (!m_meters)
        return false;
    const double dt = m_meterClock.isValid() ? std::min(m_meterClock.restart() / 1000.0, 0.5) : 0.0;
    if (!m_meterClock.isValid())
        m_meterClock.start();
    const AudioMeters m = m_meters->takeMeters();
    bool moving = false;

    // Sorties ouvertes : une barre par canal.
    std::vector<ControlPanel::OutputMeterView> views;
    std::map<QString, std::vector<PeakMeter>> outputs;
    for (const AudioOutputMeters& o : m.outputs) {
        std::vector<PeakMeter> peaks = std::move(m_outputPeaks[o.deviceId]);
        peaks.resize(o.channels.size());
        ControlPanel::OutputMeterView view{o.name, {}};
        for (size_t c = 0; c < o.channels.size(); ++c) {
            peaks[c].feed(o.channels[c].peak, o.channels[c].clips, dt);
            view.channels.push_back(peaks[c].reading());
            moving = moving || !peaks[c].atRest();
        }
        outputs[o.deviceId] = std::move(peaks);
        views.push_back(std::move(view));
    }
    m_outputPeaks = std::move(outputs);
    m_controlPanel->setOutputMeters(views);

    // Cues : crête la plus haute et écrêtages cumulés de leurs instances.
    std::unordered_map<CueId, std::pair<float, std::uint64_t>> perCue;
    for (const AudioCueMeter& c : m.cues) {
        auto& [peak, clips] = perCue[c.cue];
        peak = std::max(peak, c.meter.peak);
        clips += c.meter.clips;
    }
    std::unordered_map<CueId, MeterReading> readings;
    for (auto it = m_cuePeaks.begin(); it != m_cuePeaks.end();) {
        const auto cur = perCue.find(it->first);
        it->second.feed(cur == perCue.end() ? 0.0f : cur->second.first, cur == perCue.end() ? 0 : cur->second.second, dt);
        // Une cue qui ne joue plus garde son vumètre le temps de la retombée, et son témoin
        // d'écrêtage jusqu'à la réinitialisation.
        if (cur == perCue.end() && it->second.atRest() && !it->second.reading().clipped) {
            it = m_cuePeaks.erase(it);
            continue;
        }
        moving = moving || !it->second.atRest();
        readings[it->first] = it->second.reading();
        ++it;
    }
    for (const auto& [cue, value] : perCue)
        if (!m_cuePeaks.count(cue)) {
            PeakMeter& peak = m_cuePeaks[cue];
            peak.feed(value.first, value.second, dt);
            readings[cue] = peak.reading();
            moving = true;
        }
    m_model->setCueMeters(readings);
    const auto target = m_cuePeaks.find(m_target);
    m_controlPanel->setTargetMeter(target == m_cuePeaks.end() ? std::nullopt
                                                              : std::optional<MeterReading>(target->second.reading()));
    return moving;
}

void MainWindow::actResetPeaks()
{
    for (auto& [id, peaks] : m_outputPeaks)
        for (PeakMeter& p : peaks)
            p.resetClip();
    for (auto& [cue, p] : m_cuePeaks)
        p.resetClip();
    qCInfo(lcUi) << "Crêtes et témoins d'écrêtage réinitialisés";
    refreshPlayback();
}

void MainWindow::updateControlPanel()
{
    const CueId playhead = m_engine->status().playhead.isNull() ? currentCue() : m_engine->status().playhead;
    const Cue* next = m_dispatcher->project().findCue(playhead);
    m_controlPanel->setNextCue(next ? cueLabel(*next) : QString());
    m_controlPanel->setRunningCount(static_cast<int>(m_engine->status().active.size()));
    m_controlPanel->setLastError(m_lastError);
}

CueId MainWindow::neighbourCue(bool forward) const
{
    const Project& p = m_dispatcher->project();
    const CueId current = currentCue();
    if (current.isNull()) {
        if (!forward)
            return {};
        for (const CueId& id : p.cueLists().front().children)
            if (p.findCue(id)->enabled)
                return id;
        return {};
    }
    const auto loc = p.locationOf(current);
    const auto& siblings = *p.childrenOf(loc->parent);
    for (int i = loc->index + (forward ? 1 : -1); i >= 0 && i < static_cast<int>(siblings.size()); i += forward ? 1 : -1)
        if (p.findCue(siblings[static_cast<size_t>(i)])->enabled)
            return siblings[static_cast<size_t>(i)];
    return {};
}

void MainWindow::actPrevious()
{
    if (const CueId c = neighbourCue(false); !c.isNull())
        selectCue(c);
}

void MainWindow::actNext()
{
    if (const CueId c = neighbourCue(true); !c.isNull())
        selectCue(c);
}

void MainWindow::onModelAboutToReset()
{
    if (m_keepCurrent.isNull())
        m_keepCurrent = currentCue();
    m_keepSelection = selectedCues();
}

void MainWindow::restoreExpansion()
{
    m_view->expandAll();
    if (m_proxy->isActive())
        return; // filtre actif : tout est développé pour montrer les résultats
    for (const CueId& id : m_collapsed)
        if (const QModelIndex i = viewIndex(id); i.isValid())
            m_view->collapse(i);
}

void MainWindow::onModelReset()
{
    // collapse() ci-dessous émettrait « collapsed » : l'ensemble est déjà le bon.
    const std::unordered_set<CueId> collapsed = m_collapsed;
    restoreExpansion();
    m_collapsed = collapsed;
    QItemSelection selection;
    for (const CueId& id : m_keepSelection)
        if (const QModelIndex i = viewIndex(id); i.isValid())
            selection.select(i, viewIndex(id, CueTreeModel::ColumnCount - 1));
    m_view->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect);
    if (const QModelIndex i = viewIndex(m_keepCurrent); i.isValid())
        m_view->selectionModel()->setCurrentIndex(i, QItemSelectionModel::NoUpdate);
    m_keepCurrent = {};
    m_keepSelection.clear();
}

// ---------------------------------------------------------------------------------------------
// Opérations

void MainWindow::newProject()
{
    const int previousVersion = m_fileFormatVersion;
    m_fileFormatVersion = kProjectFormatVersion; // projet neuf : pas d'ancien réglage (avant le remplacement)
    if (auto r = m_dispatcher->replaceProject(ProjectBuilder::createEmpty(kUntitled, m_types)); !r.ok()) {
        m_fileFormatVersion = previousVersion;
        showError(r.error().message);
        return;
    }
    m_filePath.clear();
    m_model->setProjectDir({});
    m_collapsed.clear();
    m_lastError.clear();
    m_model->clearOutcomes();
    m_dispatcher->markSaved();
    updateTitle();
    updateControlPanel();
    applyAudioPatch();
}

Result<void> MainWindow::openFile(const QString& path)
{
    int version = 0;
    auto loaded = loadProjectFile(path, m_types, &version);
    if (!loaded.ok())
        return loaded.error();
    // La version du fichier est connue avant le remplacement : le patch calculé pendant celui-ci
    // (sorties changées) relie déjà un projet migré par l'ancien réglage (aucun état transitoire).
    const int previousVersion = m_fileFormatVersion;
    m_fileFormatVersion = version;
    if (auto r = m_dispatcher->replaceProject(std::move(loaded).value()); !r.ok()) {
        m_fileFormatVersion = previousVersion;
        return r;
    }
    m_filePath = path;
    rememberProject(path);
    m_model->setProjectDir(QFileInfo(path).absolutePath());
    m_collapsed.clear();
    m_lastError.clear();
    m_model->clearOutcomes();
    updateControlPanel();
    applyAudioPatch();
    m_dispatcher->markSaved();
    updateTitle();
    qCInfo(lcProject).noquote() << "Projet ouvert :" << path;
    const auto issues = validateProject(m_dispatcher->project());
    QString message;
    if (version < kProjectFormatVersion)
        message = QStringLiteral("Projet au format %1 ouvert : il sera enregistré au format %2, et une copie de "
                                 "l'original sera gardée à côté (« .v%1.bak »).")
                      .arg(version)
                      .arg(kProjectFormatVersion);
    else if (!issues.empty())
        message = QStringLiteral("Projet ouvert : %1 problème(s) détecté(s), voir la colonne État.").arg(issues.size());
    else
        message = QStringLiteral("Projet ouvert.");
    if (const QString warning = audioPatchWarning(); !warning.isEmpty())
        message += QLatin1Char(' ') + warning; // jamais masqué par le message d'ouverture
    showStatus(message);
    return {};
}

Result<void> MainWindow::saveToFile(const QString& path)
{
    // Premier enregistrement, au même endroit, d'un projet lu dans un ancien format : l'original
    // est d'abord copié (jamais écrasé sans copie).
    QString backup;
    if (QFileInfo(path) == QFileInfo(m_filePath)) {
        auto b = backupBeforeMigratedSave(path, m_fileFormatVersion);
        if (!b.ok())
            return b.error();
        backup = b.value();
    }
    if (auto r = saveProjectFile(m_dispatcher->project(), path); !r.ok())
        return r;
    // Projet migré enregistré au format 3 : l'ancien réglage par nom devient son patch propre
    // (rien ne change de sortie). L'ancien réglage reste, pour les autres projets migrés.
    if (legacyAudioPatchAllowed()) {
        const Preferences committed = withPatchLabel(withLegacyPatchCommitted(m_prefs, m_dispatcher->project()), m_dispatcher->project(), QFileInfo(path).completeBaseName());
        if (committed.audioPatch != m_prefs.audioPatch) {
            if (auto r = m_prefsStore->save(committed); r.ok())
                m_prefs = committed;
            else
                qCWarning(lcUi).noquote() << "Patch audio non retenu pour ce projet :" << r.error().message;
        }
    }
    const bool wasMigrated = legacyAudioPatchAllowed();
    m_fileFormatVersion = kProjectFormatVersion;
    if (wasMigrated)
        applyAudioPatch(); // l'ancien réglage est devenu le patch du projet : même sortie
    if (!backup.isEmpty())
        qCInfo(lcProject).noquote() << "Copie de l'original avant migration :" << backup;
    m_filePath = path;
    rememberProject(path);
    m_model->setProjectDir(QFileInfo(path).absolutePath());
    m_dispatcher->markSaved();
    updateTitle();
    // Nom du projet dans les propositions entre projets : celui du fichier, désormais connu.
    if (const Preferences labelled = withPatchLabel(m_prefs, m_dispatcher->project(), displayName());
        labelled.audioPatch != m_prefs.audioPatch && m_prefsStore->save(labelled).ok())
        m_prefs = labelled;
    qCInfo(lcProject).noquote() << "Projet enregistré :" << path;
    showStatus(backup.isEmpty() ? QStringLiteral("Projet enregistré.")
                                : QStringLiteral("Projet enregistré au format %1 ; l'original est gardé dans « %2 ».")
                                      .arg(kProjectFormatVersion)
                                      .arg(QFileInfo(backup).fileName()));
    return {};
}

Result<void> MainWindow::createCue(const CueTypeId& type)
{
    const Project& p = m_dispatcher->project();
    auto created = m_types->createCue(type, p); // sortie audio par défaut : la première du projet
    if (!created.ok())
        return created.error();
    Cue cue = std::move(created).value();

    // Numéro libre : le plus grand numéro entier du projet, plus un.
    cue.number = nextFreeNumber(p, m_prefs.numberIncrement);

    // Après la cue courante, au même niveau ; sinon à la fin de la liste choisie (ou de la première).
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
    const CueId id = cue.id();
    if (auto r = m_dispatcher->execute(std::make_unique<CreateCueCommand>(std::move(cue), parent, index)); !r.ok())
        return r;
    selectCue(id);
    return {};
}

Result<void> MainWindow::deleteCues(const std::vector<CueId>& ids, ReferencePolicy policy)
{
    const Project& p = m_dispatcher->project();
    // Une cue dont un ancêtre est aussi supprimé part avec lui.
    std::vector<CueId> roots;
    for (const CueId& id : ids) {
        bool covered = false;
        for (const CueId& other : ids)
            covered = covered || (other != id && p.isAncestorOrSelf(other, id));
        if (!covered)
            roots.push_back(id);
    }
    if (roots.empty())
        return {};
    // Toutes les cues supprimées (descendants compris), relevées avant la suppression.
    std::vector<CueId> removed;
    p.forEachCue([&](const Cue& c, int) {
        for (const CueId& root : roots)
            if (p.isAncestorOrSelf(root, c.id())) {
                removed.push_back(c.id());
                break;
            }
    });
    // Suppression d'abord : si elle est refusée (Mode Spectacle…), rien n'est arrêté. Les cues
    // supprimées encore en cours sont ensuite arrêtées (le moteur les retrouve par identifiant).
    if (auto r = m_dispatcher->execute(std::make_unique<DeleteCuesCommand>(std::move(roots), policy)); !r.ok())
        return r;
    for (const CueId& id : removed)
        m_engine->stop(id); // sans effet sur une cue inactive
    return {};
}

bool MainWindow::confirmDiscardChanges()
{
    if (!m_dispatcher->isModified())
        return true;
    QMessageBox box(QMessageBox::Warning, QStringLiteral("Modifications non enregistrées"),
                    QStringLiteral("Le projet a des modifications non enregistrées."), QMessageBox::NoButton, this);
    QPushButton* save = box.addButton(QStringLiteral("Enregistrer"), QMessageBox::AcceptRole);
    QPushButton* discard = box.addButton(QStringLiteral("Ne pas enregistrer"), QMessageBox::DestructiveRole);
    box.addButton(QStringLiteral("Annuler"), QMessageBox::RejectRole);
    box.setDefaultButton(save);
    box.exec();
    if (box.clickedButton() == save)
        return actSave();
    return box.clickedButton() == discard;
}

bool MainWindow::confirmStopRunningCues(const QString& action)
{
    m_engine->sync();
    if (!m_engine->hasActiveCues())
        return true;
    QMessageBox box(QMessageBox::Warning, QStringLiteral("Cues en cours"),
                    QStringLiteral("Des cues sont en cours. %1 les arrêtera.").arg(action), QMessageBox::NoButton, this);
    QPushButton* stop = box.addButton(QStringLiteral("Arrêter les cues et continuer"), QMessageBox::DestructiveRole);
    box.addButton(QStringLiteral("Annuler"), QMessageBox::RejectRole);
    box.exec();
    if (box.clickedButton() != stop)
        return false;
    m_engine->stopAll();
    m_engine->sync();
    return true;
}

// ---------------------------------------------------------------------------------------------
// Actions des menus

void MainWindow::actNew()
{
    if (refuseInShowMode(QStringLiteral("Nouveau projet")))
        return;
    if (confirmDiscardChanges() && confirmStopRunningCues(QStringLiteral("Créer un nouveau projet")))
        newProject();
}

void MainWindow::actOpen()
{
    if (refuseInShowMode(QStringLiteral("Ouverture d'un projet")))
        return;
    if (!confirmDiscardChanges() || !confirmStopRunningCues(QStringLiteral("Ouvrir un projet")))
        return;
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Ouvrir un projet"), projectDialogFolder(), kFileFilter);
    if (!path.isEmpty())
        openFileWithMessage(path);
}

// Dossier de départ des boîtes Ouvrir et Enregistrer sous : celui du projet ouvert, sinon le
// dernier dossier de projet utilisé, sinon le dossier personnel.
QString MainWindow::projectDialogFolder() const
{
    if (!m_filePath.isEmpty())
        return QFileInfo(m_filePath).absolutePath();
    if (!m_prefs.lastProjectFolder.isEmpty() && QFileInfo(m_prefs.lastProjectFolder).isDir())
        return m_prefs.lastProjectFolder;
    return QDir::homePath();
}

void MainWindow::rememberProject(const QString& path)
{
    noteRecentProject(m_prefs, QFileInfo(path).absoluteFilePath());
    if (m_prefsStore->canSave())
        savePreferences();
    rebuildRecentMenu();
}

// Fichier › Fichiers récents : reconstruit à chaque ouverture du menu (un fichier disparu entre-
// temps y est grisé). Mêmes refus et confirmations que Fichier › Ouvrir.
void MainWindow::rebuildRecentMenu()
{
    m_recentMenu->clear();
    for (const QString& path : m_prefs.recentProjects) {
        const bool present = QFileInfo::exists(path);
        QAction* a = m_recentMenu->addAction(present ? QFileInfo(path).fileName() + QStringLiteral("  —  ") + QFileInfo(path).absolutePath()
                                                     : QFileInfo(path).fileName() + QStringLiteral(" (introuvable)"));
        a->setEnabled(present);
        a->setToolTip(path);
        connect(a, &QAction::triggered, this, [this, path] { openRecent(path); });
    }
    if (!m_prefs.recentProjects.isEmpty()) {
        m_recentMenu->addSeparator();
        QAction* clear = m_recentMenu->addAction(QStringLiteral("Effacer la liste"));
        clear->setObjectName(QStringLiteral("actionClearRecent"));
        connect(clear, &QAction::triggered, this, [this] {
            m_prefs.recentProjects.clear();
            if (m_prefsStore->canSave())
                savePreferences();
            rebuildRecentMenu();
        });
    }
    m_recentMenu->menuAction()->setVisible(!m_prefs.recentProjects.isEmpty()); // jamais de menu vide
}

void MainWindow::openRecent(const QString& path)
{
    if (refuseInShowMode(QStringLiteral("Ouverture d'un projet")))
        return;
    if (!confirmDiscardChanges() || !confirmStopRunningCues(QStringLiteral("Ouvrir « %1 »").arg(QFileInfo(path).fileName())))
        return;
    openFileWithMessage(path);
}

void MainWindow::openFileWithMessage(const QString& path)
{
    if (auto r = openFile(path); !r.ok()) {
        qCWarning(lcProject).noquote() << r.error().message;
        QMessageBox::warning(this, QStringLiteral("Ouverture impossible"), r.error().message);
    }
}

void MainWindow::requestOpenFile(const QString& path)
{
    if (isMinimized())
        showNormal();
    raise();
    activateWindow();
    if (path.isEmpty())
        return;
    const QString name = QFileInfo(path).fileName();
    qCInfo(lcProject).noquote() << "Ouverture demandée de l'extérieur :" << path;
    if (refuseInShowMode(QStringLiteral("Ouverture de « %1 »").arg(name)))
        return;
    // Une fenêtre modale déjà ouverte (préférences, confirmation…) reste seule maîtresse.
    if (QApplication::activeModalWidget()) {
        showError(QStringLiteral("Ouverture de « %1 » refusée : fermez d'abord la fenêtre ouverte.").arg(name));
        return;
    }
    if (confirmDiscardChanges() && confirmStopRunningCues(QStringLiteral("Ouvrir « %1 »").arg(name)))
        openFileWithMessage(path);
}

bool MainWindow::actSave()
{
    if (m_filePath.isEmpty())
        return actSaveAs();
    if (auto r = saveToFile(m_filePath); !r.ok()) {
        qCWarning(lcProject).noquote() << r.error().message;
        QMessageBox::warning(this, QStringLiteral("Enregistrement impossible"), r.error().message);
        return false;
    }
    return true;
}

bool MainWindow::actSaveAs()
{
    const QString suggested = m_filePath.isEmpty()
                                  ? QDir(projectDialogFolder()).filePath(m_dispatcher->project().name() + QStringLiteral(".cueba"))
                                  : m_filePath;
    QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Enregistrer le projet sous"), suggested, kFileFilter);
    if (path.isEmpty())
        return false;
    if (QFileInfo(path).suffix().isEmpty())
        path += QStringLiteral(".cueba");
    if (auto r = saveToFile(path); !r.ok()) {
        qCWarning(lcProject).noquote() << r.error().message;
        QMessageBox::warning(this, QStringLiteral("Enregistrement impossible"), r.error().message);
        return false;
    }
    return true;
}

void MainWindow::actUndo()
{
    if (auto r = m_dispatcher->undo(); !r.ok())
        showError(r.error().message);
}

void MainWindow::actRedo()
{
    if (auto r = m_dispatcher->redo(); !r.ok())
        showError(r.error().message);
}

void MainWindow::actDelete()
{
    if (refuseInShowMode(QStringLiteral("Suppression")))
        return;
    const std::vector<CueId> ids = selectedCues();
    if (ids.empty())
        return;
    const Project& p = m_dispatcher->project();
    auto deleted = [&](CueId id) {
        for (const CueId& root : ids)
            if (p.isAncestorOrSelf(root, id))
                return true;
        return false;
    };

    QStringList running;
    QStringList referencing;
    p.forEachCue([&](const Cue& c, int) {
        if (deleted(c.id())) {
            if (m_engine->state(c.id()) != CueRunState::Idle)
                running << cueLabel(c);
            return;
        }
        for (const CueId& t : c.targets)
            if (deleted(t)) {
                referencing << cueLabel(c);
                break;
            }
    });

    if (!running.isEmpty()) {
        QMessageBox box(QMessageBox::Warning, QStringLiteral("Cues en cours"),
                        QStringLiteral("Les cues suivantes sont en cours : %1.\nElles seront arrêtées puis supprimées.")
                            .arg(running.join(QStringLiteral(", "))),
                        QMessageBox::NoButton, this);
        QPushButton* confirm = box.addButton(QStringLiteral("Arrêter et supprimer"), QMessageBox::DestructiveRole);
        box.addButton(QStringLiteral("Annuler"), QMessageBox::RejectRole);
        box.exec();
        if (box.clickedButton() != confirm)
            return;
    }

    if (running.isEmpty() && referencing.isEmpty() && m_prefs.confirmDelete
        && QMessageBox::question(this, QStringLiteral("Supprimer"),
                                 ids.size() == 1 ? QStringLiteral("Supprimer la cue sélectionnée ?")
                                                 : QStringLiteral("Supprimer les %1 cues sélectionnées ?").arg(ids.size()))
               != QMessageBox::Yes)
        return;

    const auto policy = askReferencePolicy(referencing);
    if (!policy)
        return;
    if (auto r = deleteCues(ids, *policy); !r.ok())
        showError(r.error().message);
}

void MainWindow::actToggleEnabled()
{
    const Project& p = m_dispatcher->project();
    const std::vector<CueId> selection = selectedCues();
    if (selection.empty())
        return;
    bool allEnabled = true;
    for (const CueId& id : selection)
        allEnabled = allEnabled && p.findCue(id)->enabled;
    if (auto r = setSelectionEnabled(!allEnabled); !r.ok())
        showError(r.error().message);
}

edit::CueVisibility MainWindow::visibleCues() const
{
    if (!m_proxy->isActive())
        return {};
    return [this](CueId c) { return viewIndex(c).isValid(); };
}

Result<void> MainWindow::moveSelection(bool up)
{
    const Project& p = m_dispatcher->project();
    m_keepCurrent = currentCue();
    return applyListEdit(up ? edit::moveUp(p, selectedCues(), visibleCues())
                            : edit::moveDown(p, selectedCues(), visibleCues()));
}

Result<void> MainWindow::indentSelection()
{
    m_keepCurrent = currentCue();
    if (auto r = applyListEdit(edit::intoPreviousGroup(m_dispatcher->project(), selectedCues(), visibleCues())); !r.ok())
        return r;
    // Le groupe d'arrivée est déplié pour que les cues déplacées restent visibles.
    if (const auto loc = m_dispatcher->project().locationOf(currentCue()); loc && !loc->parent.isList()) {
        m_collapsed.erase(loc->parent.groupId());
        if (const QModelIndex i = viewIndex(loc->parent.groupId()); i.isValid())
            m_view->expand(i);
    }
    return {};
}

Result<void> MainWindow::outdentSelection()
{
    m_keepCurrent = currentCue();
    return applyListEdit(edit::outOfGroup(m_dispatcher->project(), selectedCues()));
}

void MainWindow::actMoveUp()
{
    if (auto r = moveSelection(true); !r.ok())
        showError(r.error().message);
}

void MainWindow::actMoveDown()
{
    if (auto r = moveSelection(false); !r.ok())
        showError(r.error().message);
}

void MainWindow::actIndent()
{
    if (auto r = indentSelection(); !r.ok())
        showError(r.error().message);
}

void MainWindow::actOutdent()
{
    if (auto r = outdentSelection(); !r.ok())
        showError(r.error().message);
}

void MainWindow::actEnterShowMode()
{
    // 6c.4 : des sorties audio inutilisables sur cette machine sont signalées avant le spectacle.
    // Ce n'est pas bloquant (une sortie peut ne servir qu'en répétition), mais il faut confirmer.
    QStringList problems;
    for (const OutputPatchStatus& s : m_patch.outputs)
        if (m_audio && s.state != OutputPatchState::Patched)
            problems << s.describe();
    if (!problems.isEmpty()) {
        const QString text = QStringLiteral("%1 sortie(s) audio ne sont pas utilisables sur cette machine ; leurs cues échoueront, "
                                            "sans son ailleurs :\n• %2\n\nPasser quand même en Mode Spectacle ?")
                                 .arg(problems.size())
                                 .arg(problems.join(QStringLiteral("\n• ")));
        const bool go = m_showModeConfirm
                            ? m_showModeConfirm(text)
                            : QMessageBox::question(this, QStringLiteral("Mode Spectacle"), text, QMessageBox::Yes | QMessageBox::No,
                                                    QMessageBox::No) == QMessageBox::Yes;
        if (!go) {
            showStatus(QStringLiteral("Mode Spectacle non activé : réglez les sorties dans Fenêtre › Périphériques…"));
            return;
        }
        qCWarning(lcUi).noquote() << "Mode Spectacle activé avec des sorties inutilisables :" << problems.join(QStringLiteral(" ; "));
    }
    enterShowMode();
}

void MainWindow::actLeaveShowMode()
{
    QString password;
    if (m_prefs.showModePassword) {
        bool ok = false;
        password = QInputDialog::getText(this, QStringLiteral("Quitter le Mode Spectacle"),
                                         QStringLiteral("Mot de passe :"), QLineEdit::Password, {}, &ok);
        if (!ok)
            return;
    }
    if (auto r = leaveShowMode(password); !r.ok()) {
        showError(r.error().message);
        QMessageBox::warning(this, QStringLiteral("Mode Spectacle"), r.error().message);
    }
}

void MainWindow::actSetShowPassword()
{
    // Même chemin que Préférences › Mode Spectacle : le mot de passe actuel y est demandé.
    openPreferences(static_cast<int>(PreferencesDialog::Page::ShowMode));
}

void MainWindow::actGo()
{
    // La tête de lecture a été transmise au moteur à chaque changement de sélection (même file
    // d'opérations, donc avant ce GO) ; après un GO, c'est le moteur qui la fait avancer.
    m_engine->go();
}

void MainWindow::actPause()
{
    for (const CueId& id : selectedCues())
        if (m_engine->state(id) != CueRunState::Idle)
            m_engine->pause(id);
}

void MainWindow::actResume()
{
    for (const CueId& id : selectedCues())
        if (m_engine->state(id) == CueRunState::Paused)
            m_engine->resume(id);
}

void MainWindow::actPauseAll() { m_engine->pauseAll(); }

bool MainWindow::everythingPaused() const
{
    const auto& active = m_engine->status().active;
    return !active.empty()
           && std::all_of(active.begin(), active.end(), [](const auto& entry) { return entry.second == CueRunState::Paused; });
}

void MainWindow::actTogglePauseTarget()
{
    if (m_target.isNull())
        return;
    if (m_engine->state(m_target) == CueRunState::Paused)
        m_engine->resume(m_target);
    else
        m_engine->pause(m_target);
}

void MainWindow::actTogglePauseAll()
{
    if (everythingPaused())
        m_engine->resumeAll();
    else
        m_engine->pauseAll();
}
void MainWindow::actResumeAll() { m_engine->resumeAll(); }

void MainWindow::actRestart()
{
    for (const CueId& id : selectedCues())
        m_engine->restart(id);
}

CueId MainWindow::launchCandidate() const
{
    const auto& active = m_engine->status().active;
    if (!m_target.isNull() && m_dispatcher->project().findCue(m_target))
        return active.count(m_target) ? CueId() : m_target; // la cible joue : « Aller à »
    const CueId selected = currentCue();
    return active.count(selected) ? CueId() : selected;
}

void MainWindow::seekTarget(CueId gestureTarget, Duration position, const QString& origin)
{
    const Project& p = m_dispatcher->project();
    const Cue* target = p.findCue(m_target);
    if (gestureTarget.isNull() || gestureTarget != m_target || !target) {
        const Cue* before = p.findCue(gestureTarget);
        showError(QStringLiteral("La cible a changé pendant le geste (%1 → %2) : rien n'a été fait.")
                      .arg(before ? QStringLiteral("« %1 »").arg(cueLabel(*before)) : QStringLiteral("aucune"),
                           target ? QStringLiteral("« %1 »").arg(cueLabel(*target)) : QStringLiteral("aucune")));
        return;
    }
    qCInfo(lcUi).noquote() << QStringLiteral("Aller à %1 dans « %2 » (par %3)").arg(formatClock(position), cueLabel(*target), origin);
    m_engine->seek(m_target, position); // refus éventuel : operationFailed
}

void MainWindow::goToTarget(CueId gestureTarget, const QString& text)
{
    const auto position = parseDuration(text);
    if (!position.ok()) {
        showError(QStringLiteral("Aller à : %1").arg(position.error().message));
        return;
    }
    seekTarget(gestureTarget, position.value(), QStringLiteral("« Aller à »"));
}

void MainWindow::actGoTo()
{
    // Le champ « Aller à » du panneau reçoit le focus : la cible est notée à ce moment.
    m_controlPanel->goToField()->setFocus(Qt::ShortcutFocusReason);
    m_controlPanel->goToField()->selectAll();
}

void MainWindow::actStartAt()
{
    const CueId cue = launchCandidate();
    const Cue* c = m_dispatcher->project().findCue(cue);
    if (!c || !c->paramsAs<AudioParams>()) {
        showError(QStringLiteral("« Lancer à… » : aucune cue Audio arrêtée n'est visée (la cible joue : utilisez « Aller à »)."));
        return;
    }
    const QString question = QStringLiteral("Lancer « %1 » à (mm:ss.t, à partir du Début ; le Début enregistré ne change pas) :")
                                 .arg(cueLabel(*c));
    std::optional<QString> text;
    if (m_startAtPrompt) {
        text = m_startAtPrompt(question);
    } else {
        bool ok = false;
        const QString t = QInputDialog::getText(this, QStringLiteral("Lancer à…"), question, QLineEdit::Normal, QString(), &ok);
        if (ok)
            text = t;
    }
    if (!text)
        return;
    const auto position = parseDuration(*text);
    if (!position.ok()) {
        showError(QStringLiteral("Lancer à : %1").arg(position.error().message));
        return;
    }
    if (launchCandidate() != cue) { // la cible a changé pendant la saisie
        showError(QStringLiteral("La cible a changé pendant la saisie : « %1 » n'a pas été lancée.").arg(cueLabel(*c)));
        return;
    }
    qCInfo(lcUi).noquote() << QStringLiteral("Lancer « %1 » à %2").arg(cueLabel(*c), formatClock(position.value()));
    setTransportTarget(cue);
    m_engine->startAt(cue, {position.value(), 0});
}

void MainWindow::actRestartAtFailure()
{
    const CueId cue = launchCandidate();
    const Cue* c = m_dispatcher->project().findCue(cue);
    const auto failure = c ? m_engine->status().failures.find(cue) : m_engine->status().failures.end();
    if (!c || failure == m_engine->status().failures.end()) {
        showError(QStringLiteral("« Relancer à… » : aucune position d'échec connue pour la cible."));
        return;
    }
    const MediaPoint at = failure->second;
    const QString question =
        QStringLiteral("Relancer « %1 » à %2 (position remise à la sortie au moment de l'échec ; ce qui a été réellement "
                       "entendu est un peu avant). Reprendre combien de secondes avant ?")
            .arg(cueLabel(*c), formatClock(at.position));
    // Saisie comme les autres temps (P3-9 : « 2.0 » tapé dans une case qui n'acceptait que la
    // virgule donnait 20) : secondes ou m:ss, point ou virgule ; illisible : refus, jamais deviné.
    std::optional<QString> text;
    if (m_restartPrompt) {
        text = m_restartPrompt(question);
    } else {
        bool ok = false;
        const QString t = QInputDialog::getText(this, QStringLiteral("Relancer à…"), question, QLineEdit::Normal,
                                                QStringLiteral("0"), &ok);
        if (ok)
            text = t;
    }
    if (!text)
        return;
    const auto parsed = parseDuration(*text);
    if (!parsed.ok()) {
        showError(QStringLiteral("Relancer à : %1").arg(parsed.error().message));
        return;
    }
    const std::optional<double> before = double(parsed.value().count()) / 1e6;
    const auto now = m_engine->status().failures.find(cue);
    if (launchCandidate() != cue || now == m_engine->status().failures.end() || !(now->second == at)) {
        showError(QStringLiteral("La cible a changé pendant la saisie : « %1 » n'a pas été relancée.").arg(cueLabel(*c)));
        return;
    }
    const Duration back(static_cast<std::int64_t>(std::max(*before, 0.0) * 1e6));
    qCInfo(lcUi).noquote() << QStringLiteral("Relancer « %1 » à %2, %3 s avant").arg(cueLabel(*c), formatClock(at.position)).arg(*before);
    setTransportTarget(cue);
    m_engine->restartAtFailure(cue, back);
}

void MainWindow::actStop()
{
    for (const CueId& id : selectedCues())
        if (m_engine->state(id) != CueRunState::Idle)
            m_engine->stop(id);
}

void MainWindow::actStopAll()
{
    qCInfo(lcUi) << "Tout arrêter";
    m_engine->stopAll();
}

void MainWindow::actPanic()
{
    qCWarning(lcUi) << "PANIC demandé par l'opérateur";
    m_engine->panic(std::chrono::milliseconds(m_prefs.panicFadeMs)); // second appui pendant le fondu : coupure
}

bool MainWindow::isCapturingShortcut()
{
    for (QWidget* w = QApplication::focusWidget(); w; w = w->parentWidget())
        if (qobject_cast<QKeySequenceEdit*>(w))
            return true;
    return false;
}

bool MainWindow::isWindowShortcut(const QKeyEvent* key) const
{
    const QKeySequence pressed(QKeyCombination(key->modifiers() & ~Qt::KeypadModifier, Qt::Key(key->key())));
    for (const auto& [id, sequences] : m_shortcuts) {
        if (findShortcut(id)->scope != ShortcutScope::Window)
            continue;
        for (const QKeySequence& s : sequences)
            if (s.matches(pressed) != QKeySequence::NoMatch) // premier accord d'une séquence compris
                return true;
    }
    return false;
}

QAction* MainWindow::globalShortcutAction(const QKeyEvent* key) const
{
    const QKeySequence pressed(QKeyCombination(key->modifiers() & ~Qt::KeypadModifier, Qt::Key(key->key())));
    for (const auto& [sequence, action] : m_globalShortcuts)
        if (sequence.matches(pressed) == QKeySequence::ExactMatch)
            return action;
    return nullptr;
}

// Fenêtre réduite ou rétablie : noté au journal pour rapprocher les retards du moteur (K36 :
// Windows ralentit les applications réduites) de ce que faisait l'opérateur.
void MainWindow::changeEvent(QEvent* event)
{
    QMainWindow::changeEvent(event);
    if (event->type() != QEvent::WindowStateChange)
        return;
    const bool was = static_cast<QWindowStateChangeEvent*>(event)->oldState() & Qt::WindowMinimized;
    const bool is = windowState() & Qt::WindowMinimized;
    if (was != is)
        qCInfo(lcUi).noquote() << (is ? QStringLiteral("Fenêtre principale réduite") : QStringLiteral("Fenêtre principale rétablie"));
}

// Fichiers déposés ailleurs que sur la liste (inspecteur, panneau du haut, barre d'état…) :
// ajoutés à la fin de la liste courante (demande de l'essai Mac, 2026-12-13). La liste garde son
// propre dépôt, à l'endroit visé.
void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MainWindow::dragMoveEvent(QDragMoveEvent* event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event)
{
    if (!event->mimeData()->hasUrls())
        return;
    const Project& p = m_dispatcher->project();
    CueListId list = p.cueLists().front().id;
    const QModelIndex current = m_view->selectionModel()->currentIndex();
    if (const CueId c = cueAtView(current); !c.isNull())
        list = p.listOf(c);
    else if (const CueListId l = listAtView(current); !l.isNull())
        list = l;
    event->acceptProposedAction();
    if (const Result<void> r = dropFiles(event->mimeData()->urls(), ContainerRef::list(list), CueId{}); !r.ok())
        showError(r.error().message);
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    flushPendingEdit(); // avant la question « enregistrer les modifications ? »
    if (isBundling()
        && QMessageBox::question(this, QStringLiteral("Regroupement en cours"),
                                 QStringLiteral("Un regroupement pour l'export est en cours. L'annuler et quitter ? Rien "
                                                "n'en sera gardé."))
               != QMessageBox::Yes) {
        event->ignore();
        return;
    }
    if (confirmDiscardChanges() && confirmStopRunningCues(QStringLiteral("Quitter"))) {
        m_prefs.windowGeometry = saveGeometry();
        m_prefs.windowState = saveState();
        savePreferences();
        event->accept();
    } else {
        event->ignore();
    }
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    // Fichiers glissés sur un widget de la fenêtre hors de la liste (champ de l'inspecteur, qui
    // prendrait le chemin pour du texte ; panneau du haut…) : dépôt de la fenêtre, à la fin de la
    // liste courante (essai Windows, 2026-12-13). La liste garde son propre dépôt.
    if (event->type() == QEvent::DragEnter || event->type() == QEvent::DragMove || event->type() == QEvent::Drop) {
        auto* target = qobject_cast<QWidget*>(watched);
        auto* drop = static_cast<QDropEvent*>(event);
        const bool inList = target && (target == m_view || m_view->isAncestorOf(target));
        if (target && target != this && target->window() == this && !inList && drop->mimeData()->hasUrls()) {
            if (event->type() == QEvent::Drop)
                dropEvent(drop);
            else
                drop->acceptProposedAction();
            return true;
        }
    }
    // Raccourcis globaux : traités ici, avant tout widget, même dans un champ de saisie ou une
    // boîte de dialogue modale (où les raccourcis d'action Qt sont bloqués). ShortcutOverride est
    // accepté pour que le raccourci d'action ne se déclenche pas une seconde fois.
    // Exception : la saisie d'un raccourci (boîte Préférences, Mode Édition seulement) reçoit la
    // touche telle quelle, pour pouvoir affecter F12 ou Maj+Échap à une autre action.
    if ((event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) && !isCapturingShortcut()) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (QAction* global = globalShortcutAction(key)) {
            key->accept();
            if (event->type() == QEvent::KeyPress && !key->isAutoRepeat())
                global->trigger();
            return true;
        }
    }
    // Dans un champ de saisie (K18), la touche reste au champ : accepter ShortcutOverride empêche
    // le raccourci de la fenêtre de se déclencher. C'est le cas des touches sans Ctrl/Alt/Méta
    // (GO, Tout arrêter, Supprimer) et de tout raccourci de portée « fenêtre » du catalogue
    // (Dupliquer, Alt+flèches…) : seuls les raccourcis « partout » agissent, et Ctrl+Z/X/C/V
    // arrivent au champ, qui les applique au texte.
    if (event->type() == QEvent::ShortcutOverride) {
        auto* key = static_cast<QKeyEvent*>(event);
        const auto modifiers = key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
        if ((!modifiers || isWindowShortcut(key)) && isTextInput(QApplication::focusWidget())) {
            key->accept();
            return true;
        }
    }
    // Une touche de raccourci que le champ n'a pas utilisée (Alt+Haut dans le nom édité dans la
    // liste…) remonterait vers la liste, qui déplacerait la sélection : elle s'arrête là. Seule
    // la remontée vers un widget parent est concernée : la livraison au champ (passant d'abord
    // par la fenêtre système, qui n'est pas un QWidget) n'est jamais bloquée.
    QWidget* focus = QApplication::focusWidget();
    auto* ancestor = qobject_cast<QWidget*>(watched);
    if (event->type() == QEvent::KeyPress && focus && ancestor && ancestor != focus && ancestor->isAncestorOf(focus)) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (isTextInput(focus) && isWindowShortcut(key)) {
            key->accept();
            return true;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

} // namespace cueba::ui
