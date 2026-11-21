#pragma once

#include "commands/Command.h"
#include "model/Project.h"

#include <QObject>

#include <memory>
#include <optional>
#include <vector>

namespace cueba {

enum class AppMode { Edit, Show, Rehearsal };

// Point d'entrée unique de toute modification du projet. Applique le verrou du Mode
// Spectacle dans la logique : en mode Show, toute commande, annulation, rétablissement ou
// remplacement du projet est refusé, quelle que soit l'origine de la demande.
class CommandDispatcher : public QObject {
    Q_OBJECT
public:
    explicit CommandDispatcher(Project project, QObject* parent = nullptr);
    ~CommandDispatcher() override;

    const Project& project() const { return *m_project; }
    // Copie immuable partagée du projet courant (pour le moteur). Recréée après chaque modification.
    std::shared_ptr<const Project> snapshot() const;

    AppMode mode() const { return m_mode; }
    // Ne touche jamais aux médias en cours : le moteur n'est pas concerné par le changement de mode.
    void setMode(AppMode mode);

    Result<void> execute(std::unique_ptr<ICommand> command);
    Result<void> undo();
    Result<void> redo();
    bool canUndo() const { return m_index > 0; }
    bool canRedo() const { return m_index < m_stack.size(); }
    QString undoText() const;
    QString redoText() const;

    // Nouveau projet / ouverture : vide la pile d'annulation. Refusé en Spectacle.
    Result<void> replaceProject(Project project);

    void setUndoLimit(size_t limit);
    size_t undoLimit() const { return m_limit; }

    bool isModified() const { return m_savedIndex != m_index; }
    void markSaved() { m_savedIndex = m_index; emit modifiedChanged(); }

signals:
    void projectChanged();
    void undoStackChanged();
    void modeChanged(cueba::AppMode mode);
    void modifiedChanged();

private:
    Result<void> checkEditable(const QString& action) const;
    void changed();

    std::unique_ptr<Project> m_project;
    mutable std::shared_ptr<const Project> m_snapshot;
    AppMode m_mode = AppMode::Edit;
    std::vector<std::unique_ptr<ICommand>> m_stack;
    size_t m_index = 0; // nombre de commandes appliquées
    std::optional<size_t> m_savedIndex = 0;
    size_t m_limit = 1000;
};

} // namespace cueba
