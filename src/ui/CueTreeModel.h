#pragma once

#include "commands/CommandDispatcher.h"
#include "engine/EngineHost.h"
#include "LevelMeter.h"
#include "media_api/IMediaProbe.h"
#include "model/BuiltinCueTypes.h"
#include "model/Validation.h"

#include <QAbstractItemModel>
#include <QStyledItemDelegate>

#include <map>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace cueba::ui {

// Liste des cues en arbre (listes, puis groupes imbriqués), construite sur la copie immuable du
// projet. Les modifications faites dans la liste passent par le dispatcher (commandes,
// annulables) ; l'état d'exécution vient de l'hôte du moteur.
class CueTreeModel : public QAbstractItemModel {
    Q_OBJECT
public:
    enum Column { Number, Name, Start, Type, PreWait, Action, Length, Loops, PostWait, State, Meter, ColumnCount };
    // Rôles de la colonne État pendant la lecture (étape 6a) : progression (double 0 … 1, absent
    // si inconnue), temps (« 01:23.4 / −00:45.1 · passage 2/∞ »), cible du transport (bool).
    enum Role { ProgressRole = Qt::UserRole + 1, TimesRole, TargetRole, MeterLevelRole, MeterHoldRole, MeterClipRole };

    explicit CueTreeModel(CommandDispatcher& dispatcher, QObject* parent = nullptr);

    const Project& project() const { return *m_project; }
    CueId cueAt(const QModelIndex& index) const;
    CueListId listAt(const QModelIndex& index) const; // liste de la ligne (ou de la cue)
    QModelIndex indexOf(CueId cue, int column = 0) const;
    void setEngineStatus(const EngineStatus& status);
    // Durées réelles (sondage en arrière-plan). probing : un service de sondage existe (sinon les
    // durées non connues sont « inconnue » et non « sondage… »).
    void setProbing(bool probing);
    void setMediaInfo(const MediaFileInfo& info);
    // Sorties audio inutilisables sur cette machine (6c.4) : libellé court de la colonne État
    // (« Sortie non reliée »…) et détail de l'infobulle, par sortie logique. Vide : toutes reliées.
    struct OutputProblem {
        QString label;
        QString detail;
    };
    void setOutputProblems(std::map<AudioOutputDefId, OutputProblem> problems);
    std::optional<MediaFileInfo> mediaInfo(const QString& path) const;
    // Instantanés de lecture des cues en cours (relevés environ 30 fois par seconde).
    void setPlayback(std::unordered_map<CueId, PlaybackSnapshot> playback);
    void setTarget(CueId cue); // cible du transport, mise en évidence
    // Vumètres des cues (colonne Niveau) : cues en cours, et cues dont le témoin d'écrêtage reste allumé.
    void setCueMeters(std::unordered_map<CueId, MeterReading> meters);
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

    // Glisser-déposer. Le modèle ne modifie rien lui-même : un dépôt accepté est traduit en
    // conteneur + repère (« before » : la cue devant laquelle déposer, nulle pour la fin) et
    // transmis par dropRequested, que la fenêtre exécute par une commande. removeRows n'est
    // volontairement pas implémenté : la suppression que Qt tente après un déplacement est sans effet.
    Qt::DropActions supportedDragActions() const override { return Qt::MoveAction | Qt::CopyAction; }
    Qt::DropActions supportedDropActions() const override { return Qt::MoveAction | Qt::CopyAction; }
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QModelIndexList& indexes) const override;
    bool canDropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column,
                         const QModelIndex& parent) const override;
    bool dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column,
                      const QModelIndex& parent) override;

    // Fragment de cues (format du presse-papiers), sans en-tête de glisser.
    QMimeData* createCueMimeData(const std::vector<CueId>& cues) const;
    // Dossier du projet : chemins de médias relatifs dans les fragments (vide : projet non enregistré).
    void setProjectDir(const QString& dir) { m_projectDir = dir; }
    // Vrai si le paquet a été glissé depuis ce modèle (même fenêtre) ; racines glissées.
    bool isOwnDrag(const QMimeData* data) const;
    std::vector<CueId> draggedCues(const QMimeData* data) const;

signals:
    void editFailed(const QString& message);
    // Dépôt accepté, à exécuter. Le résultat est rendu par « accepted » (connexion directe).
    void dropRequested(const QMimeData* data, Qt::DropAction action, const ContainerRef& parent, CueId before,
                       bool* accepted);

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
    QString mediaProblem(const Cue& cue) const; // « Fichier introuvable »… ; vide : aucun problème connu
    const OutputProblem* outputProblem(const Cue& cue) const; // sortie inutilisable sur cette machine
    void refreshCell(CueId cue, int column, const QList<int>& roles);
    Result<std::unique_ptr<ICommand>> editCommand(const Cue& cue, int column, const QVariant& value) const;

    std::optional<ContainerRef> dropTarget(const QMimeData* data, const QModelIndex& parent, int row, CueId* before) const;

    CommandDispatcher& m_dispatcher;
    QString m_projectDir;
    QByteArray m_dragToken; // identifie les paquets glissés depuis cette fenêtre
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
    bool m_probing = false;
    std::unordered_map<QString, MediaFileInfo> m_media;
    std::map<AudioOutputDefId, OutputProblem> m_outputProblems;
    std::unordered_map<CueId, PlaybackSnapshot> m_playback;
    CueId m_target;
    std::unordered_map<CueId, MeterReading> m_meters;
};

// Éditeur à liste déroulante pour le mode des groupes ; éditeur texte ailleurs.
class CueItemDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
    void setEditorData(QWidget* editor, const QModelIndex& index) const override;
    void setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const override;
    // Colonne État : temps et barre de progression ; cible du transport : repère à gauche.
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override;
};

// Libellés des modes de groupe.
QString groupModeText(GroupMode mode);

} // namespace cueba::ui
