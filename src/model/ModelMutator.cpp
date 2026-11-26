#include "model/ModelMutator.h"

#include <algorithm>
#include <unordered_set>

namespace cueba {

namespace {
Error notFound(CueId id)
{
    return Error{ErrorCode::NotFound, QStringLiteral("Cue introuvable (%1).").arg(id.toString())};
}
} // namespace

std::vector<CueId>* ModelMutator::mutableChildren(const ContainerRef& c)
{
    if (c.isList()) {
        for (CueList& l : m_project.m_lists)
            if (l.id == c.listId())
                return &l.children;
        return nullptr;
    }
    if (!m_project.canContainChildren(c))
        return nullptr;
    return &m_project.m_cues.at(c.groupId()).m_children;
}

Result<void> ModelMutator::checkNumberFree(const CueNumber& number, CueId self) const
{
    if (number.isEmpty())
        return {};
    const Cue* other = m_project.findByNumber(number);
    if (other && other->id() != self)
        return Error{ErrorCode::AlreadyExists,
                     QStringLiteral("Le numéro « %1 » est déjà utilisé par la cue « %2 ».")
                         .arg(number.text(), cueLabel(*other))};
    return {};
}

Result<void> ModelMutator::checkInsertTarget(const ContainerRef& parent, int index, int& resolved) const
{
    const auto* children = m_project.childrenOf(parent);
    if (!children)
        return Error{ErrorCode::InvalidArgument,
                     QStringLiteral("Destination invalide : ce n'est ni une liste ni un groupe existant.")};
    const int size = static_cast<int>(children->size());
    resolved = index < 0 ? size : index;
    if (resolved > size)
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Position d'insertion hors limites.")};
    return {};
}

Result<void> ModelMutator::insertCue(Cue cue, const ContainerRef& parent, int index)
{
    if (cue.id().isNull())
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Identifiant de cue nul.")};
    if (m_project.findCue(cue.id()))
        return Error{ErrorCode::AlreadyExists, QStringLiteral("Une cue avec cet identifiant existe déjà.")};
    if (!cue.children().empty())
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Une cue insérée ne peut pas avoir d'enfants.")};
    int pos = 0;
    if (auto r = checkInsertTarget(parent, index, pos); !r)
        return r;
    if (auto r = checkNumberFree(cue.number, cue.id()); !r)
        return r;

    const CueId id = cue.id();
    if (!cue.number.isEmpty())
        m_project.m_numberIndex.emplace(cue.number.uniquenessKey(), id);
    m_project.m_cues.emplace(id, std::move(cue));
    m_project.m_parent.emplace(id, parent);
    auto* children = mutableChildren(parent);
    children->insert(children->begin() + pos, id);
    return {};
}

Result<RemovedSubtree> ModelMutator::removeSubtree(CueId id)
{
    const auto location = m_project.locationOf(id);
    if (!location)
        return notFound(id);

    RemovedSubtree removed{*location, {}};
    std::vector<CueId> stack{id};
    while (!stack.empty()) {
        const CueId current = stack.back();
        stack.pop_back();
        const Cue& cue = m_project.m_cues.at(current);
        removed.cues.push_back(cue);
        for (auto it = cue.children().rbegin(); it != cue.children().rend(); ++it)
            stack.push_back(*it);
    }

    auto* children = mutableChildren(location->parent);
    children->erase(children->begin() + location->index);
    for (const Cue& cue : removed.cues) {
        if (!cue.number.isEmpty())
            m_project.m_numberIndex.erase(cue.number.uniquenessKey());
        m_project.m_parent.erase(cue.id());
        m_project.m_cues.erase(cue.id());
    }
    return removed;
}

Result<void> ModelMutator::restoreSubtree(const RemovedSubtree& subtree)
{
    if (subtree.cues.empty())
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Sous-arbre vide.")};
    int pos = 0;
    if (auto r = checkInsertTarget(subtree.location.parent, subtree.location.index, pos); !r)
        return r;
    std::unordered_set<QString> keys;
    for (const Cue& cue : subtree.cues) {
        if (m_project.findCue(cue.id()))
            return Error{ErrorCode::AlreadyExists, QStringLiteral("Une cue avec cet identifiant existe déjà.")};
        if (auto r = checkNumberFree(cue.number, cue.id()); !r)
            return r;
        if (!cue.number.isEmpty() && !keys.insert(cue.number.uniquenessKey()).second)
            return Error{ErrorCode::AlreadyExists,
                         QStringLiteral("Le numéro « %1 » apparaît deux fois.").arg(cue.number.text())};
    }

    for (const Cue& cue : subtree.cues) {
        if (!cue.number.isEmpty())
            m_project.m_numberIndex.emplace(cue.number.uniquenessKey(), cue.id());
        for (const CueId& child : cue.children())
            m_project.m_parent.insert_or_assign(child, ContainerRef::group(cue.id()));
        m_project.m_cues.emplace(cue.id(), cue);
    }
    const CueId root = subtree.cues.front().id();
    m_project.m_parent.insert_or_assign(root, subtree.location.parent);
    auto* children = mutableChildren(subtree.location.parent);
    children->insert(children->begin() + pos, root);
    return {};
}

Result<void> ModelMutator::moveCue(CueId id, const ContainerRef& parent, int index)
{
    const auto from = m_project.locationOf(id);
    if (!from)
        return notFound(id);
    if (!parent.isList() && m_project.isAncestorOrSelf(id, parent.groupId()))
        return Error{ErrorCode::CycleDetected,
                     QStringLiteral("Impossible de placer une cue dans elle-même ou dans l'un de ses descendants.")};
    if (!m_project.childrenOf(parent))
        return Error{ErrorCode::InvalidArgument,
                     QStringLiteral("Destination invalide : ce n'est ni une liste ni un groupe existant.")};

    auto* oldChildren = mutableChildren(from->parent);
    auto* newChildren = mutableChildren(parent);
    const int newSize = static_cast<int>(newChildren->size()) - (oldChildren == newChildren ? 1 : 0);
    const int pos = index < 0 ? newSize : index;
    if (pos > newSize)
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Position d'insertion hors limites.")};

    oldChildren->erase(oldChildren->begin() + from->index);
    newChildren->insert(newChildren->begin() + pos, id);
    m_project.m_parent.insert_or_assign(id, parent);
    return {};
}

Result<void> ModelMutator::replaceCue(const Cue& updated)
{
    auto it = m_project.m_cues.find(updated.id());
    if (it == m_project.m_cues.end())
        return notFound(updated.id());
    Cue& current = it->second;
    if (current.type() != updated.type())
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Le type d'une cue ne peut pas être modifié.")};
    if (auto r = checkNumberFree(updated.number, updated.id()); !r)
        return r;

    if (!current.number.isEmpty())
        m_project.m_numberIndex.erase(current.number.uniquenessKey());
    std::vector<CueId> children = std::move(current.m_children);
    current = updated;
    current.m_children = std::move(children);
    if (!current.number.isEmpty())
        m_project.m_numberIndex.emplace(current.number.uniquenessKey(), current.id());
    return {};
}

void ModelMutator::setProjectName(const QString& name) { m_project.m_name = name; }

namespace {
Result<void> checkAudioOutput(const Project& p, const AudioOutputDef& o, bool replacing)
{
    if (o.id.isNull())
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Sortie audio sans identifiant.")};
    if (o.name.trimmed().isEmpty())
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Une sortie audio doit avoir un nom.")};
    if (o.name != o.name.trimmed())
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Le nom d'une sortie audio ne commence ni ne finit par un espace.")};
    if (o.channels < 1 || o.channels > kMaxAudioChannels)
        return Error{ErrorCode::InvalidArgument,
                     QStringLiteral("Une sortie audio a de 1 à %1 canaux (« %2 » : %3).").arg(kMaxAudioChannels).arg(o.name).arg(o.channels)};
    if (!replacing && p.findAudioOutput(o.id))
        return Error{ErrorCode::AlreadyExists, QStringLiteral("Identifiant de sortie audio déjà utilisé.")};
    if (replacing && !p.findAudioOutput(o.id))
        return Error{ErrorCode::NotFound, QStringLiteral("Sortie audio introuvable.")};
    if (const AudioOutputDef* same = p.findAudioOutputByName(o.name); same && same->id != o.id)
        return Error{ErrorCode::AlreadyExists, QStringLiteral("Une sortie audio s'appelle déjà « %1 ».").arg(same->name)};
    return {};
}
} // namespace

Result<void> ModelMutator::insertAudioOutput(const AudioOutputDef& output, int index)
{
    if (auto r = checkAudioOutput(m_project, output, false); !r)
        return r;
    auto& outputs = m_project.m_audioOutputs;
    if (index > static_cast<int>(outputs.size()))
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Position d'insertion hors limites.")};
    outputs.insert(index < 0 ? outputs.end() : outputs.begin() + index, output);
    return {};
}

Result<void> ModelMutator::replaceAudioOutput(const AudioOutputDef& output)
{
    if (auto r = checkAudioOutput(m_project, output, true); !r)
        return r;
    for (AudioOutputDef& o : m_project.m_audioOutputs)
        if (o.id == output.id)
            o = output;
    return {};
}

Result<int> ModelMutator::removeAudioOutput(AudioOutputDefId id)
{
    auto& outputs = m_project.m_audioOutputs;
    const auto it = std::find_if(outputs.begin(), outputs.end(), [&](const AudioOutputDef& o) { return o.id == id; });
    if (it == outputs.end())
        return Error{ErrorCode::NotFound, QStringLiteral("Sortie audio introuvable.")};
    const int index = static_cast<int>(it - outputs.begin());
    outputs.erase(it);
    return index;
}

Result<void> ModelMutator::addCueList(CueListId id, const QString& name)
{
    if (id.isNull() || m_project.findList(id))
        return Error{ErrorCode::AlreadyExists, QStringLiteral("Identifiant de liste nul ou déjà utilisé.")};
    m_project.m_lists.push_back(CueList{id, name, {}});
    return {};
}

Result<void> ModelMutator::renameCueList(CueListId id, const QString& name)
{
    for (CueList& l : m_project.m_lists) {
        if (l.id == id) {
            l.name = name;
            return {};
        }
    }
    return Error{ErrorCode::NotFound, QStringLiteral("Liste de cues introuvable.")};
}

ProjectBuilder::ProjectBuilder(ProjectId id, QString name, std::shared_ptr<const CueTypeRegistry> types)
    : m_project(id, std::move(name), std::move(types))
{
}

Result<void> ProjectBuilder::addCueList(CueListId id, const QString& name)
{
    return ModelMutator(m_project).addCueList(id, name);
}

Result<void> ProjectBuilder::addCue(Cue cue, const ContainerRef& parent)
{
    return ModelMutator(m_project).insertCue(std::move(cue), parent, -1);
}

Result<void> ProjectBuilder::addAudioOutput(const AudioOutputDef& output)
{
    return ModelMutator(m_project).insertAudioOutput(output, -1);
}

Project ProjectBuilder::createEmpty(const QString& name, std::shared_ptr<const CueTypeRegistry> types)
{
    ProjectBuilder b(ProjectId::generate(), name, std::move(types));
    if (auto r = b.addCueList(CueListId::generate(), QStringLiteral("Liste principale")); !r)
        qFatal("createEmpty : %s", qPrintable(r.error().message));
    if (auto r = b.addAudioOutput({AudioOutputDefId::generate(), kDefaultAudioOutputName, 2}); !r)
        qFatal("createEmpty : %s", qPrintable(r.error().message));
    return std::move(b).build();
}

} // namespace cueba
