#include "commands/CommandDispatcher.h"

#include "log/Log.h"
#include "model/ModelMutator.h"

namespace cueba {

CommandDispatcher::CommandDispatcher(Project project, QObject* parent)
    : QObject(parent), m_project(std::make_unique<Project>(std::move(project)))
{
}

CommandDispatcher::~CommandDispatcher() = default;

std::shared_ptr<const Project> CommandDispatcher::snapshot() const
{
    if (!m_snapshot)
        m_snapshot = std::make_shared<const Project>(*m_project);
    return m_snapshot;
}

void CommandDispatcher::setMode(AppMode mode)
{
    if (mode == m_mode)
        return;
    m_mode = mode;
    emit modeChanged(mode);
}

Result<void> CommandDispatcher::checkEditable(const QString& action) const
{
    if (m_mode == AppMode::Show) {
        Error error{ErrorCode::LockedInShowMode,
                    QStringLiteral("%1 impossible en Mode Spectacle : le spectacle est verrouillé. "
                                   "Passez en Mode Édition pour le modifier.")
                        .arg(action)};
        qCWarning(lcCommands).noquote() << "Refusé :" << error.message;
        return error;
    }
    return {};
}

void CommandDispatcher::changed()
{
    m_snapshot.reset();
    emit projectChanged();
    emit undoStackChanged();
    emit modifiedChanged();
}

Result<void> CommandDispatcher::execute(std::unique_ptr<ICommand> command)
{
    if (!command)
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Commande nulle.")};
    if (auto r = checkEditable(QStringLiteral("Modification")); !r)
        return r;

    ModelMutator mutator(*m_project);
    if (auto r = command->apply(mutator); !r)
        return r;

    m_stack.erase(m_stack.begin() + static_cast<std::ptrdiff_t>(m_index), m_stack.end());
    if (m_savedIndex && *m_savedIndex > m_index)
        m_savedIndex.reset(); // l'état enregistré n'est plus atteignable

    // Trace de chaque modification (intitulé de la commande) : permet de relire après coup ce
    // que contenait le projet (P3-1 : valeur de « Lectures » impossible à retrouver).
    qCInfo(lcCommands).noquote() << "Modification :" << command->text();
    if (m_index > 0 && m_stack.back()->mergeWith(*command)) {
        if (m_savedIndex == m_index)
            m_savedIndex.reset();
    } else {
        m_stack.push_back(std::move(command));
        ++m_index;
        while (m_stack.size() > m_limit) {
            m_stack.erase(m_stack.begin());
            --m_index;
            if (m_savedIndex)
                m_savedIndex = *m_savedIndex == 0 ? std::nullopt : std::optional<size_t>(*m_savedIndex - 1);
        }
    }
    changed();
    return {};
}

Result<void> CommandDispatcher::undo()
{
    if (auto r = checkEditable(QStringLiteral("Annulation")); !r)
        return r;
    if (!canUndo())
        return Error{ErrorCode::InvalidState, QStringLiteral("Rien à annuler.")};
    ModelMutator mutator(*m_project);
    if (auto r = m_stack[m_index - 1]->revert(mutator); !r)
        return r;
    qCInfo(lcCommands).noquote() << "Annulé :" << m_stack[m_index - 1]->text();
    --m_index;
    changed();
    return {};
}

Result<void> CommandDispatcher::redo()
{
    if (auto r = checkEditable(QStringLiteral("Rétablissement")); !r)
        return r;
    if (!canRedo())
        return Error{ErrorCode::InvalidState, QStringLiteral("Rien à rétablir.")};
    ModelMutator mutator(*m_project);
    if (auto r = m_stack[m_index]->apply(mutator); !r)
        return r;
    qCInfo(lcCommands).noquote() << "Rétabli :" << m_stack[m_index]->text();
    ++m_index;
    changed();
    return {};
}

QString CommandDispatcher::undoText() const { return canUndo() ? m_stack[m_index - 1]->text() : QString(); }
QString CommandDispatcher::redoText() const { return canRedo() ? m_stack[m_index]->text() : QString(); }

Result<void> CommandDispatcher::replaceProject(Project project)
{
    if (auto r = checkEditable(QStringLiteral("Changement de projet")); !r)
        return r;
    m_project = std::make_unique<Project>(std::move(project));
    m_stack.clear();
    m_index = 0;
    m_savedIndex = 0;
    changed();
    return {};
}

void CommandDispatcher::setUndoLimit(size_t limit)
{
    m_limit = std::max<size_t>(limit, 1);
    bool trimmed = false;
    while (m_stack.size() > m_limit && m_index > 0) {
        m_stack.erase(m_stack.begin());
        --m_index;
        if (m_savedIndex)
            m_savedIndex = *m_savedIndex == 0 ? std::nullopt : std::optional<size_t>(*m_savedIndex - 1);
        trimmed = true;
    }
    if (trimmed)
        emit undoStackChanged();
}

} // namespace cueba
