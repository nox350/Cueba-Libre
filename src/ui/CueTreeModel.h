#pragma once

#include "commands/CommandDispatcher.h"
#include "engine/EngineHost.h"
#include "model/BuiltinCueTypes.h"
#include "model/Validation.h"

#include <QAbstractItemModel>
#include <QStyledItemDelegate>

#include <memory>
#include <unordered_map>
#include <vector>

namespace cueba::ui {

// Liste des cues en arbre (listes, puis groupes imbriqués), construite sur la copie immuable du
// projet. Les modifications faites dans la liste passent par le dispatcher (commandes,
// annulables) ; l'état d'exécution vient de l'hôte du moteur.
class CueTreeModel : public QAbstractItemModel {
    Q_OBJECT
public:
    enum Column { Number, Name, Type, PreWait, Action, Loops, PostWait, State, ColumnCount };

    explicit CueTreeModel(CommandDispatcher& dispatcher, QObject* parent = nullptr);

    const Project& project() const { return *m_project; }
    CueId cueAt(const QModelIndex& index) const;
    CueListId listAt(const QModelIndex& index) const; // liste de la ligne (ou de la cue)
    QModelIndex indexOf(CueId cue, int column = 0) const;
    void setEngineStatus(const EngineStatus& status);
    // Dernière issue de chaque cue (terminée, arrêtée, échec), tenue d'après les événements du
    // moteur et effacée au déclenchement suivant. clearOutcomes : nouveau projet.
    void noteEvent(const EngineEvent& event);
    void clearOutcomes();

    QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
    QModelIndex parent(const QModelIndex& child) const override;
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;

signals:
    void editFailed(const QString& message);

private:
    struct Node {
        const CueList* list = nullptr;
        const Cue* cue = nullptr;
        Node* parent = nullptr;
        int row = 0;
        std::vector<Node*> children;
    };

    void rebuild();
    Node* nodeAt(const QModelIndex& index) const;
    QString actionText(const Cue& cue) const;
    QString stateText(const Cue& cue) const;
    void refreshCell(CueId cue, int column, const QList<int>& roles);
    Result<std::unique_ptr<ICommand>> editCommand(const Cue& cue, int column, const QVariant& value) const;

    CommandDispatcher& m_dispatcher;
    std::shared_ptr<const Project> m_project;
    std::vector<std::unique_ptr<Node>> m_nodes;
    Node m_root;
    std::unordered_map<CueId, Node*> m_byCue;
    std::unordered_map<CueId, std::vector<ValidationIssue>> m_issues;
    EngineStatus m_status;
    struct Outcome {
        EngineEvent::Type type;
        QString message;
    };
    std::unordered_map<CueId, Outcome> m_outcomes;
};

// Éditeur à liste déroulante pour le mode des groupes ; éditeur texte ailleurs.
class CueItemDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    void setEditorData(QWidget* editor, const QModelIndex& index) const override;
    void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override;
};

// Libellés des modes de groupe.
QString groupModeText(GroupMode mode);

} // namespace cueba::ui
