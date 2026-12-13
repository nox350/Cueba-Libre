#pragma once

#include "ControlPanel.h"
#include "FileDropDialog.h"
#include "PlaybackText.h"
#include "commands/CommandDispatcher.h"
#include "commands/CueCommands.h"
#include "commands/ListCommands.h"
#include "engine/EngineHost.h"
#include "hardware/AudioPatch.h"
#include "media_api/IAudioEngine.h"
#include "media_api/IMediaProbe.h"
#include "platform/SleepInhibitor.h"
#include "project/ProjectBundle.h"
#include "project/ProjectFormat.h"
#include "settings/Preferences.h"
#include "DevicesWindow.h"
#include "PreferencesDialog.h"
#include "ShortcutCatalog.h"

#include <QElapsedTimer>
#include <QMainWindow>
#include <QPointer>

#include <map>
#include <mutex>
#include <memory>
#include <optional>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

class QAction;
class QComboBox;
class QLineEdit;
class QMenu;
class QLabel;
class QKeyEvent;
class QPushButton;
class QTimer;
class QTreeView;

class QMimeData;
class QUrl;

namespace cueba::ui {

class ControlPanel;
class CueFilterProxy;
class Inspector;
class CueTreeModel;

// Fenêtre principale minimale de la phase 1 : liste des cues, création, modification directe,
// suppression, GO, STOP, fichiers. L'inspecteur, le glisser-déposer et l'interface des modes
// viennent en phase 2. Toute modification passe par le dispatcher ; l'exécution par l'hôte du
// moteur (thread dédié).
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    // preferencesPath vide : fichier de préférences par défaut (PreferencesStore::defaultPath).
    // Services fournis par la racine de composition (application) : moteur audio et horloge
    // partagée avec le moteur de cues. Vides (tests) : pas d'audio, horloge propre au moteur.
    struct Services {
        std::shared_ptr<IAudioEngine> audio;
        std::shared_ptr<const IClock> clock;
        std::shared_ptr<ISleepInhibitor> sleep; // nul : la mise en veille n'est pas bloquée (tests)
        // Instantanés de lecture, lus environ 30 fois par seconde (lecture seule : aucune commande
        // ne passe par là). Nul : pas de progression affichée.
        std::shared_ptr<IPlaybackRegistry> playback;
        std::shared_ptr<IMediaProbe> probe; // sondage des fichiers (durée réelle) ; nul : durées inconnues
        std::shared_ptr<IAudioMeters> meters; // vumètres (lecture seule) ; nul : pas de vumètres
    };
    explicit MainWindow(QWidget* parent = nullptr, const QString& preferencesPath = {});
    MainWindow(QWidget* parent, const QString& preferencesPath, Services services);
    ~MainWindow() override;

    // Opérations sans boîte de dialogue (utilisées par les menus après confirmation, et par les tests).
    void newProject();
    Result<void> openFile(const QString& path);
    // Fichier à ouvrir venu de l'extérieur (lancement avec un fichier, double-clic sur un .cueba
    // quand l'application tourne déjà, macOS) ; vide : mise au premier plan seule. Fenêtre mise
    // au premier plan ; en Mode Spectacle, refus sans boîte de dialogue (rien ne bloque GO) et
    // sans rien arrêter ; sinon, mêmes confirmations que le menu Ouvrir.
    void requestOpenFile(const QString& path);
    Result<void> saveToFile(const QString& path);
    Result<void> createCue(const CueTypeId& type);
    Result<void> deleteCues(const std::vector<CueId>& ids, ReferencePolicy policy);

    // Modes. Changer de mode n'arrête jamais une cue. Le verrou est celui du dispatcher.
    void enterShowMode();
    Result<void> leaveShowMode(const QString& password = {});
    // Mot de passe facultatif pour quitter le Mode Spectacle (nouveau vide : retiré). Refusé en
    // Spectacle, et sans le mot de passe actuel quand il y en a un (vérifié ici, pas seulement
    // dans la boîte de dialogue).
    Result<void> changeShowPassword(const QString& current, const QString& newPassword);
    // Préférences de la machine (jamais le projet), vérifiées puis appliquées tout ou rien :
    // raccourcis sans problème, mot de passe actuel juste si le mot de passe change. Refusé en
    // Mode Spectacle. La disposition des panneaux n'est pas concernée.
    Result<void> applyPreferences(const Preferences& next, const std::optional<PasswordChange>& password);
    // Boîte Préférences branchée sur applyPreferences (utilisée par le menu et par les tests).
    PreferencesDialog* createPreferencesDialog();
    bool hasShowPassword() const { return m_prefs.showModePassword.has_value(); }
    const Preferences& preferences() const { return m_prefs; }
    const ShortcutMap& shortcuts() const { return m_shortcuts; }
    // Actions qui portent l'entrée « id » du catalogue des raccourcis.
    QList<QAction*> shortcutActions(const QString& id) const;

    // Opérations de la liste (sur la sélection), utilisées par les menus et par les tests.
    void copySelection();
    Result<void> pasteClipboard();
    Result<void> duplicateSelection();
    // Dépôt dans la liste (glisser-déposer) : déplacement interne (UUID conservés), copie
    // (Ctrl, ou paquet d'une autre instance), ou fichiers. Une étape d'annulation ; refusé en
    // Mode Spectacle. before : cue devant laquelle déposer (nulle : fin du conteneur).
    Result<void> dropCues(const QMimeData* mime, Qt::DropAction action, const ContainerRef& parent, CueId before);
    // Dépôt de fichiers (étape 7) : examen du contenu en arrière-plan, puis création (boîte des 4
    // choix pour plusieurs fichiers). Rend la main aussitôt ; refus immédiat s'il n'y a rien à examiner.
    Result<void> dropFiles(const QList<QUrl>& urls, const ContainerRef& parent, CueId before);
    bool hasPendingDrop() const { return !m_pendingDrops.empty(); }
    // Tests : remplace la boîte de choix (vide : dépôt annulé).
    using DropChooser = std::function<std::optional<FileDropChoice>(const FileDropRequest&)>;
    void setDropChooser(DropChooser chooser) { m_dropChooser = std::move(chooser); }

    // Fichier d'une cue : boîte de choix (formats lisibles), contenu vérifié, puis commande.
    // Aussi « Relier… » pour un fichier introuvable.
    void chooseMediaFile(CueId cue);
    // Rechercher les fichiers manquants dans un dossier (par nom), puis tout relier en une fois.
    void findMissingFiles(const QString& folder);
    int missingFileCount() const;
    // Tests : remplacent les boîtes (chemin vide : annulé).
    using FileChooser = std::function<QString(const QString& startDir, const QString& filter)>;
    using RelinkConfirm = std::function<bool(const QStringList& found, const QStringList& notFound, const QStringList& ambiguous)>;
    void setFileChooser(FileChooser chooser) { m_fileChooser = std::move(chooser); }
    void setRelinkConfirm(RelinkConfirm confirm) { m_relinkConfirm = std::move(confirm); }
    bool hasPendingMediaWork() const { return m_pendingMediaWork > 0; }

    // Regrouper pour l'export (étape 7b) : genre des médias examiné en arrière-plan, résumé (avec
    // les contrôles du disque de destination), puis copie vérifiée dans un fil à part, avec
    // progression et annulation. destination : dossier du paquet, nouveau ou vide. Refusé hors du
    // Mode Édition. Rend la main aussitôt ; le projet ouvert n'est jamais modifié.
    Result<void> bundleProject(const QString& destination);
    bool isBundling() const { return m_pendingBundle.has_value() || m_bundleJob != nullptr; }
    void cancelBundle();
    // Texte du résumé montré avant la copie.
    static QString bundleSummary(const BundlePlan& plan, bool cuesPlaying);
    // Tests : remplacent les boîtes et le type du disque de destination.
    using FolderChooser = std::function<QString(const QString& startDir)>;
    using BundleConfirm = std::function<bool(const BundlePlan& plan, const QString& summary)>;
    using BundleDone = std::function<void(const QString& message, const QString& projectPath)>;
    using DestinationRules = std::function<FileSystemRules(const QString& parentFolder)>;
    void setFolderChooser(FolderChooser chooser) { m_folderChooser = std::move(chooser); }
    // Patch audio de cette machine pour le projet ouvert (étape 6c) : relie (point) ou délie
    // (nullopt) une sortie logique. Seule porte de modification (AudioPatchManager) : refusé en
    // Mode Spectacle. Les préférences sont écrites, puis le patch est appliqué au moteur.
    Result<void> setLatencyCorrection(const QString& device, Duration correction);
    Result<void> setAudioPatchPoint(AudioOutputDefId output, std::optional<AudioPatchPoint> point);
    // Confirmation avant le Mode Spectacle quand des sorties sont inutilisables (tests : réponse
    // donnée sans boîte de dialogue).
    void setShowModeConfirm(std::function<bool(const QString&)> confirm) { m_showModeConfirm = std::move(confirm); }
    // Étape 6b, réponses données sans boîte de dialogue (tests). « Lancer à… » : texte saisi
    // (vide : annulé) ; « Relancer à… » : texte des secondes à reprendre avant (vide : annulé).
    void setStartAtPrompt(std::function<std::optional<QString>(const QString& question)> prompt) { m_startAtPrompt = std::move(prompt); }
    void setRestartPrompt(std::function<std::optional<QString>(const QString& question)> prompt) { m_restartPrompt = std::move(prompt); }
    // Étape 6b : déplacement dans la cible (cueId : la cible au début du geste ; refusé si elle a
    // changé). Action d'exploitation : permise en Mode Spectacle.
    // origin : « la barre » ou « Aller à », noté au journal (P3-9 : savoir après coup d'où vient un saut).
    void seekTarget(CueId gestureTarget, Duration position, const QString& origin = QStringLiteral("la barre"));
    void goToTarget(CueId gestureTarget, const QString& text);
    // Cue visée par « Lancer à… » et « Relancer à… » : la cible si elle ne joue plus, sinon la
    // sélection quand rien ne joue ; nulle si la cible joue (« Aller à »).
    CueId launchCandidate() const;
    void setTransportTargetForTest(CueId cue) { setTransportTarget(cue); }
    void updateActionsForTest() { updateActions(); }
    // Propositions validées par l'opérateur (fenêtre Périphériques) : même porte, même verrou.
    Result<void> applyPatchProposals(const std::vector<PatchProposal>& accepted);
    // Fenêtre Périphériques (non modale, une seule), créée au besoin.
    DevicesWindow* openDevicesWindow();
    // Relit la liste réelle des périphériques ; recalcule le patch si elle a changé (chaque seconde).
    void checkAudioDevices();
    // État du patch tel qu'appliqué au moteur (une entrée par sortie du projet).
    const PatchResolution& audioPatch() const { return m_patch; }
    // Vrai tant qu'un projet lu au format 1 ou 2 n'a pas été enregistré au format 3 : l'ancien
    // réglage par nom (« Principale » → périphérique) le relie encore.
    bool legacyAudioPatchAllowed() const { return m_fileFormatVersion < 3; }

    void setBundleHooks(BundleConfirm confirm, BundleDone done, DestinationRules rules = {})
    {
        m_bundleConfirm = std::move(confirm);
        m_bundleDone = std::move(done);
        m_bundleRules = std::move(rules);
    }
    // Monter / descendre d'un cran, entrer dans le groupe précédent, sortir du groupe : la
    // sélection, dans son conteneur ; avec un filtre, la voisine prise en compte est visible.
    Result<void> moveSelection(bool up);
    Result<void> indentSelection();
    Result<void> outdentSelection();
    Result<void> groupSelection();
    Result<void> ungroupCurrent(ReferencePolicy policy);
    Result<void> renumberSelection(qint64 start, qint64 increment);
    Result<void> setSelectionColor(CueColor color);
    Result<void> setSelectionEnabled(bool enabled);
    void setFilter(const QString& text, const CueTypeId& type = {});
    // Menu contextuel de la liste (mêmes actions que les menus de la fenêtre).
    QMenu* createContextMenu();

    CommandDispatcher& dispatcher() { return *m_dispatcher; }
    EngineHost& engine() { return *m_engine; }
    CueTreeModel* cueModel() const { return m_model; }
    QTreeView* cueView() const { return m_view; }
    Inspector* inspector() const { return m_inspector; }
    QString currentFile() const { return m_filePath; }
    CueId currentCue() const;
    std::vector<CueId> selectedCues() const;
    void selectCue(CueId cue);
    void selectCues(const std::vector<CueId>& cues);
    // Index de la vue (à travers le filtre) d'une cue ; invalide si elle est masquée.
    QModelIndex viewIndex(CueId cue, int column = 0) const;

protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    // shortcutId : entrée du catalogue des raccourcis (vide : aucun raccourci configurable).
    QAction* addAction(QMenu* menu, const QString& name, const QString& text, const QString& shortcutId,
                       void (MainWindow::*slot)());
    // Seul branchement des actions de la fenêtre (menus, boutons, raccourcis, raccourcis
    // « partout ») : la saisie en cours est validée avant l'action (flushPendingEdit).
    void onTriggered(QAction* action, std::function<void()> handler);
    void bindShortcut(const QString& id, QAction* action);
    void applyShortcuts(const ShortcutMap& shortcuts);
    void buildMenus();
    void updateTitle();
    // Nom montré à l'utilisateur : celui du fichier une fois enregistré, sinon le nom du projet
    // (« Sans titre » s'il est vide). Barre de titre, résumé et rapport du regroupement.
    QString displayName() const;
    void updateActions();
    void showStatus(const QString& message);
    void showError(const QString& message);
    // Vrai (avec message) si l'action d'édition est impossible parce que le Mode Spectacle est
    // actif. Évite d'ouvrir une boîte de dialogue pour rien ; le refus réel reste celui du dispatcher.
    bool refuseInShowMode(const QString& action);
    void onModeChanged();
    void updatePasswordIndicator();
    void closeOpenEditors();
    void savePreferences();
    // Patch audio de cette machine (préférences, par projet) vers le moteur audio ; message clair
    // si des sorties ne sont pas reliées (leurs cues échoueront, sans son ailleurs).
    void applyAudioPatch();
    QString audioPatchWarning() const; // sorties non reliées ou absentes ; vide si tout est relié
    void updatePatchIndicator();
    void onEngineEvent(const EngineEvent& event);
    void onModelAboutToReset();
    void onModelReset();

    // Confirmations (boîtes de dialogue). Faux : l'opération est abandonnée.
    bool confirmDiscardChanges();
    // Cues qui ciblent des cues supprimées : demande s'il faut retirer ou garder ces cibles.
    std::optional<ReferencePolicy> askReferencePolicy(const QStringList& referencing);
    QStringList cuesTargeting(const std::vector<CueId>& removedRoots) const;
    Result<void> applyListEdit(ListEditResult edit);
    void buildListActions(QMenu* editMenu, QMenu* cueMenu);
    void onFilterChanged();
    void restoreExpansion();
    CueId cueAtView(const QModelIndex& index) const;
    CueListId listAtView(const QModelIndex& index) const;
    bool confirmStopRunningCues(const QString& action);

public:
    // Valide toute saisie en cours (champ de l'inspecteur, notes, éditeur de la liste) pour la
    // cue qu'elle concerne. Appelée avant chaque action, au changement de cue courante, à
    // l'entrée en Mode Spectacle et à la fermeture.
    void flushPendingEdit();
    static constexpr const char* kFlushesProperty = "cuebaFlushesPendingEdit";

private:
    void actNew();
    void actOpen();
    void openRecent(const QString& path);
    void rebuildRecentMenu();
    void rememberProject(const QString& path); // dossier et projets récents (préférences)
    QString projectDialogFolder() const;
    void openFileWithMessage(const QString& path); // openFile, erreur montrée dans une boîte
    bool actSave();
    bool actSaveAs();
    void actUndo();
    void actRedo();
    void actDelete();
    void actToggleEnabled();
    void actCut();
    void actPaste();
    void actDuplicate();
    void actGroup();
    void actUngroup();
    void actRenumber();
    void actMoveUp();
    void actMoveDown();
    edit::CueVisibility visibleCues() const;
    void actIndent();
    void actOutdent();
    void actEnterShowMode();
    void actLeaveShowMode();
    void actSetShowPassword();
    void actPreferences();
    void openPreferences(int page);
    void actPrevious();
    void actNext();
    // Sœur éligible (activée) avant ou après la cue courante ; sans cue courante, la première
    // de la première liste (pour « suivante »).
    CueId neighbourCue(bool forward) const;
    void updateControlPanel();
    void actGo();
    void actStop();
    void actPause();
    void actResume();
    void actPauseAll();
    void actTogglePauseTarget();
    void actTogglePauseAll();
    bool everythingPaused() const; // des cues jouent et toutes sont en pause
    void actResumeAll();
    void actRestart();
    void actGoTo();
    void actStartAt();
    void actRestartAtFailure();
    void actResetPeaks();
    void actStopAll();
    void actPanic();
    // Raccourcis globaux (Tout arrêter, PANIC) : actifs quel que soit le focus, y compris dans
    // un champ de saisie ou une boîte de dialogue modale.
    QAction* globalShortcutAction(const QKeyEvent* key) const;
    // Vrai si la touche est (le début d') un raccourci de portée « fenêtre » du catalogue.
    bool isWindowShortcut(const QKeyEvent* key) const;
    static bool isCapturingShortcut();

    std::shared_ptr<CueTypeRegistry> m_types;
    std::unique_ptr<CommandDispatcher> m_dispatcher;
    EngineHost* m_engine = nullptr;
    CueTreeModel* m_model = nullptr;
    CueFilterProxy* m_proxy = nullptr;
    QLineEdit* m_search = nullptr;
    QComboBox* m_typeFilter = nullptr;
    bool m_followingPlayhead = false; // sélection déplacée par le moteur : ne pas renvoyer la tête de lecture
    QTreeView* m_view = nullptr;
    QString m_filePath;
    int m_fileFormatVersion = kProjectFormatVersion; // format du fichier ouvert (ancien : copie avant d'enregistrer)
    std::shared_ptr<IAudioEngine> m_audio;
    AudioPatchManager m_patchManager{[this] { return m_dispatcher && m_dispatcher->mode() == AppMode::Show; }};
    PatchResolution m_patch;
    bool m_patchApplied = false;
    std::vector<AudioOutputDef> m_patchedOutputs; // sorties du projet lors du dernier patch appliqué
    std::unique_ptr<PreferencesStore> m_prefsStore;
    Preferences m_prefs;
    QWidget* m_central = nullptr;
    QLabel* m_banner = nullptr;
    QLabel* m_passwordIndicator = nullptr;
    QLabel* m_sleepIndicator = nullptr;
    QPushButton* m_patchIndicator = nullptr;
    std::function<bool(const QString&)> m_showModeConfirm;
    std::function<std::optional<QString>(const QString&)> m_startAtPrompt;
    std::function<std::optional<QString>(const QString&)> m_restartPrompt;
    QTimer* m_deviceWatch = nullptr;
    QPointer<DevicesWindow> m_devicesWindow;
    std::vector<AudioDeviceInfo> m_knownDevices; // liste lors du dernier calcul du patch
    std::shared_ptr<ISleepInhibitor> m_sleep;
    void updateSleepInhibition(bool show);

    // Progression, durées réelles et cible du transport (étape 6a).
public:
    CueId transportTarget() const { return m_target; }
    void setTransportTarget(CueId cue); // choix explicite de l'opérateur
    void refreshPlayback();             // relevé des instantanés (appelé par le minuteur, et par les tests)

private:
    void requestProbes();
    std::shared_ptr<IPlaybackRegistry> m_playback;
    std::shared_ptr<IMediaProbe> m_probe;
    QTimer* m_playbackTimer = nullptr;
    CueId m_target;
    std::unordered_map<CueId, PlaybackSnapshot> m_playing;
    std::vector<std::pair<QString, QString>> m_targetChoices;
    std::optional<PlaybackTimes> m_lastTargetTimes; // derniers temps de la cible en lecture
    QString m_targetOutcome;                        // issue de la cible (arrêt, fin, échec) ; vide : aucune
    double m_lastPassFraction = -1.0;               // dernière avancée dans la passe (barre du panneau, 6b)
    void explicitlySelected(CueId cue);             // geste de l'opérateur sur une ligne
    std::unordered_set<QString> m_requestedFiles;
    // Dépôts de fichiers en cours d'examen (contenu lu en arrière-plan).
    struct PendingDrop {
        ContainerRef parent;
        CueId before;
        QStringList paths;
        QStringList refused; // refus déjà connus (adresses web)
        std::map<QString, MediaFileInfo> results;
    };
    void onDropInspected(int drop, const MediaFileInfo& info);
    void finishDrop(int drop);
    std::map<int, PendingDrop> m_pendingDrops;
    int m_nextDrop = 0;
    DropChooser m_dropChooser;
    FileChooser m_fileChooser;
    RelinkConfirm m_relinkConfirm;
    int m_pendingMediaWork = 0; // examens de « Choisir… » et recherches en cours
    int m_lastMissingCount = 0;
    QAction* m_findMissing = nullptr;
    // Regrouper pour l'export (étape 7b).
    void actBundle();
    void onBundleInspected(int request, const MediaFileInfo& info);
    void planAndConfirmBundle();
    void startBundle(BundlePlan plan);
    void onBundleProgress(const BundleProgress& progress);
    void onBundleFinished(Result<BundleOutcome> result);
    void stopBundle(); // annule et attend le fil (fermeture)
    void bundleRefused(const QString& message);
    struct PendingBundle {
        int request = 0;
        QString destination;
        int remaining = 0;
        std::map<QString, MediaKind> kinds;
    };
    struct BundleJob {
        BundlePlan plan;
        QByteArray projectJson;
        BundleControl control;
        std::thread thread;
        QPointer<QWidget> dialog;
    };
    std::optional<PendingBundle> m_pendingBundle;
    std::unique_ptr<BundleJob> m_bundleJob;
    int m_bundleRequests = 0;
    QAction* m_bundleAction = nullptr;
    FolderChooser m_folderChooser;
    BundleConfirm m_bundleConfirm;
    BundleDone m_bundleDone;
    DestinationRules m_bundleRules;
    void actFindMissing();
    void onMediaInfo(const MediaFileInfo& info);
    QString projectFolder() const;
    // Relais des réponses de la bibliothèque multimédia (fil de sondage) vers la fenêtre ; détaché
    // à la destruction : aucune réponse tardive ne vise une fenêtre détruite.
    struct ProbeRelay {
        std::mutex mutex;
        MainWindow* target = nullptr;
        void post(std::function<void(MainWindow&)> work); // fil de sondage → thread de la fenêtre
    };
    std::shared_ptr<ProbeRelay> m_probeRelay;
    // Vumètres (étape 6a) : logique d'affichage par canal de sortie et par cue.
    bool refreshMeters(); // vrai si un vumètre bouge encore (retombée, crête maintenue)
    std::shared_ptr<IAudioMeters> m_meters;
    std::map<QString, std::vector<PeakMeter>> m_outputPeaks; // par identifiant de périphérique
    std::unordered_map<CueId, PeakMeter> m_cuePeaks;
    QElapsedTimer m_meterClock;
    QAction* m_resetPeaks = nullptr;

    // Conservés pendant la reconstruction de la liste.
    CueId m_keepCurrent;
    std::vector<CueId> m_keepSelection;
    std::unordered_set<CueId> m_collapsed;

    QAction* m_new = nullptr;
    QAction* m_open = nullptr;
    QMenu* m_recentMenu = nullptr;
    QAction* m_save = nullptr;
    std::vector<QAction*> m_createActions;
    QAction* m_enterShow = nullptr;
    QAction* m_leaveShow = nullptr;
    QAction* m_setPassword = nullptr;
    QAction* m_preferences = nullptr;
    QAction* m_undo = nullptr;
    QAction* m_redo = nullptr;
    QAction* m_delete = nullptr;
    QAction* m_toggleEnabled = nullptr;
    QAction* m_cut = nullptr;
    QAction* m_copy = nullptr;
    QAction* m_paste = nullptr;
    QAction* m_duplicate = nullptr;
    QAction* m_group = nullptr;
    QAction* m_ungroup = nullptr;
    QAction* m_renumber = nullptr;
    QAction* m_find = nullptr;
    QAction* m_expandAll = nullptr;
    QAction* m_collapseAll = nullptr;
    QMenu* m_colorMenu = nullptr;
    std::vector<QAction*> m_colorActions;
    QAction* m_moveUp = nullptr;
    QAction* m_moveDown = nullptr;
    QAction* m_indent = nullptr;
    QAction* m_outdent = nullptr;
    QAction* m_go = nullptr;
    QAction* m_stop = nullptr;
    QAction* m_stopAll = nullptr;
    QAction* m_panic = nullptr;
    QAction* m_previous = nullptr;
    QAction* m_next = nullptr;
    QAction* m_pauseSelection = nullptr;
    QAction* m_resumeSelection = nullptr;
    QAction* m_pauseAll = nullptr;
    QAction* m_pauseTarget = nullptr;     // bouton « Pause cible » / « Reprendre la cible »
    QAction* m_pauseAllToggle = nullptr;  // bouton « Tout en pause » / « Tout reprendre »
    QAction* m_resumeAll = nullptr;
    QAction* m_restart = nullptr;
    QAction* m_goTo = nullptr;
    QAction* m_startAt = nullptr;
    QAction* m_restartAtFailure = nullptr;
    ControlPanel* m_controlPanel = nullptr;
    Inspector* m_inspector = nullptr;
    QString m_lastError;
    std::vector<std::pair<QKeySequence, QAction*>> m_globalShortcuts; // portée « partout »
    std::vector<std::pair<QString, QAction*>> m_shortcutActions;     // entrée du catalogue → action
    ShortcutMap m_shortcuts;                                          // raccourcis appliqués
    QString m_shortcutProblem; // réglage enregistré invalide (signalé au démarrage)
};

// Vrai si le widget est un champ de saisie : la barre d'espace, Échap, Suppr… y gardent leur
// rôle d'édition et ne déclenchent pas les raccourcis d'exploitation (GO, Tout arrêter…).
bool isTextInput(const QWidget* widget);

} // namespace cueba::ui
