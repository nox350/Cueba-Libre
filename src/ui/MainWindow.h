#pragma once

#include "commands/CommandDispatcher.h"
#include "commands/CueCommands.h"
#include "engine/EngineHost.h"
#include "settings/Preferences.h"

#include <QMainWindow>

#include <memory>
#include <unordered_set>

class QAction;
class QLabel;
class QKeyEvent;
class QTreeView;

namespace cueba::ui {

class ControlPanel;
class CueTreeModel;

// Fenêtre principale minimale de la phase 1 : liste des cues, création, modification directe,
// suppression, GO, STOP, fichiers. L'inspecteur, le glisser-déposer et l'interface des modes
// viennent en phase 2. Toute modification passe par le dispatcher ; l'exécution par l'hôte du
// moteur (thread dédié).
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    // preferencesPath vide : fichier de préférences par défaut (PreferencesStore::defaultPath).
    explicit MainWindow(QWidget* parent = nullptr, const QString& preferencesPath = {});
    ~MainWindow() override;

    // Opérations sans boîte de dialogue (utilisées par les menus après confirmation, et par les tests).
    void newProject();
    Result<void> openFile(const QString& path);
    Result<void> saveToFile(const QString& path);
    Result<void> createCue(const CueTypeId& type);
    Result<void> deleteCues(const std::vector<CueId>& ids, ReferencePolicy policy);

    // Modes. Changer de mode n'arrête jamais une cue. Le verrou est celui du dispatcher.
    void enterShowMode();
    Result<void> leaveShowMode(const QString& password = {});
    // Mot de passe facultatif pour quitter le Mode Spectacle (vide : aucun). Refusé en Spectacle.
    Result<void> setShowPassword(const QString& password);
    bool hasShowPassword() const { return m_prefs.showModePassword.has_value(); }
    const Preferences& preferences() const { return m_prefs; }

    CommandDispatcher& dispatcher() { return *m_dispatcher; }
    EngineHost& engine() { return *m_engine; }
    CueTreeModel* cueModel() const { return m_model; }
    QTreeView* cueView() const { return m_view; }
    QString currentFile() const { return m_filePath; }
    CueId currentCue() const;
    std::vector<CueId> selectedCues() const;
    void selectCue(CueId cue);

protected:
    void closeEvent(QCloseEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    QAction* addAction(QMenu* menu, const QString& name, const QString& text, const QKeySequence& shortcut,
                       void (MainWindow::*slot)());
    void buildMenus();
    void updateTitle();
    void updateActions();
    void showStatus(const QString& message);
    void showError(const QString& message);
    // Vrai (avec message) si l'action d'édition est impossible parce que le Mode Spectacle est
    // actif. Évite d'ouvrir une boîte de dialogue pour rien ; le refus réel reste celui du dispatcher.
    bool refuseInShowMode(const QString& action);
    void onModeChanged();
    void closeOpenEditors();
    void savePreferences();
    void onEngineEvent(const EngineEvent& event);
    void onModelAboutToReset();
    void onModelReset();

    // Confirmations (boîtes de dialogue). Faux : l'opération est abandonnée.
    bool confirmDiscardChanges();
    bool confirmStopRunningCues(const QString& action);

    void actNew();
    void actOpen();
    bool actSave();
    bool actSaveAs();
    void actUndo();
    void actRedo();
    void actDelete();
    void actToggleEnabled();
    void actIndent();
    void actOutdent();
    void actEnterShowMode();
    void actLeaveShowMode();
    void actSetShowPassword();
    void actPrevious();
    void actNext();
    // Sœur éligible (activée) avant ou après la cue courante ; sans cue courante, la première
    // de la première liste (pour « suivante »).
    CueId neighbourCue(bool forward) const;
    void updateControlPanel();
    void actGo();
    void actStop();
    void actStopAll();
    void actPanic();
    // Raccourcis globaux (Tout arrêter, PANIC) : actifs quel que soit le focus, y compris dans
    // un champ de saisie ou une boîte de dialogue modale.
    QAction* globalShortcutAction(const QKeyEvent* key) const;

    std::shared_ptr<CueTypeRegistry> m_types;
    std::unique_ptr<CommandDispatcher> m_dispatcher;
    EngineHost* m_engine = nullptr;
    CueTreeModel* m_model = nullptr;
    QTreeView* m_view = nullptr;
    QString m_filePath;
    std::unique_ptr<PreferencesStore> m_prefsStore;
    Preferences m_prefs;
    QWidget* m_central = nullptr;
    QLabel* m_banner = nullptr;

    // Conservés pendant la reconstruction de la liste.
    CueId m_keepCurrent;
    std::vector<CueId> m_keepSelection;
    std::unordered_set<CueId> m_collapsed;

    QAction* m_new = nullptr;
    QAction* m_open = nullptr;
    QAction* m_save = nullptr;
    std::vector<QAction*> m_createActions;
    QAction* m_enterShow = nullptr;
    QAction* m_leaveShow = nullptr;
    QAction* m_setPassword = nullptr;
    QAction* m_undo = nullptr;
    QAction* m_redo = nullptr;
    QAction* m_delete = nullptr;
    QAction* m_toggleEnabled = nullptr;
    QAction* m_indent = nullptr;
    QAction* m_outdent = nullptr;
    QAction* m_go = nullptr;
    QAction* m_stop = nullptr;
    QAction* m_stopAll = nullptr;
    QAction* m_panic = nullptr;
    QAction* m_previous = nullptr;
    QAction* m_next = nullptr;
    ControlPanel* m_controlPanel = nullptr;
    QString m_lastError;
    std::vector<std::pair<QKeySequence, QAction*>> m_globalShortcuts;
};

// Vrai si le widget est un champ de saisie : la barre d'espace, Échap, Suppr… y gardent leur
// rôle d'édition et ne déclenchent pas les raccourcis d'exploitation (GO, Tout arrêter…).
bool isTextInput(const QWidget* widget);

} // namespace cueba::ui
