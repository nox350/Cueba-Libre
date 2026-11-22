#pragma once

#include "commands/CommandDispatcher.h"
#include "commands/CueCommands.h"
#include "engine/EngineHost.h"

#include <QMainWindow>

#include <memory>
#include <unordered_set>

class QAction;
class QKeyEvent;
class QTreeView;

namespace cueba::ui {

class CueTreeModel;

// Fenêtre principale minimale de la phase 1 : liste des cues, création, modification directe,
// suppression, GO, STOP, fichiers. L'inspecteur, le glisser-déposer et l'interface des modes
// viennent en phase 2. Toute modification passe par le dispatcher ; l'exécution par l'hôte du
// moteur (thread dédié).
class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    // Opérations sans boîte de dialogue (utilisées par les menus après confirmation, et par les tests).
    void newProject();
    Result<void> openFile(const QString& path);
    Result<void> saveToFile(const QString& path);
    Result<void> createCue(const CueTypeId& type);
    Result<void> deleteCues(const std::vector<CueId>& ids, ReferencePolicy policy);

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

    // Conservés pendant la reconstruction de la liste.
    CueId m_keepCurrent;
    std::vector<CueId> m_keepSelection;
    std::unordered_set<CueId> m_collapsed;

    QAction* m_save = nullptr;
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
    std::vector<std::pair<QKeySequence, QAction*>> m_globalShortcuts;
};

// Vrai si le widget est un champ de saisie : la barre d'espace, Échap, Suppr… y gardent leur
// rôle d'édition et ne déclenchent pas les raccourcis d'exploitation (GO, Tout arrêter…).
bool isTextInput(const QWidget* widget);

} // namespace cueba::ui
