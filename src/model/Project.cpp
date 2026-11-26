#include "model/Project.h"

#include <algorithm>

namespace cueba {

Project::Project(ProjectId id, QString name, std::shared_ptr<const CueTypeRegistry> types)
    : m_id(id), m_name(std::move(name)), m_types(std::move(types))
{
    if (!m_types)
        qFatal("Project : registre de types nul");
}

const CueList* Project::findList(CueListId id) const
{
    const auto it = std::find_if(m_lists.begin(), m_lists.end(), [&](const CueList& l) { return l.id == id; });
    return it == m_lists.end() ? nullptr : &*it;
}

const Cue* Project::findCue(CueId id) const
{
    const auto it = m_cues.find(id);
    return it == m_cues.end() ? nullptr : &it->second;
}

const Cue* Project::findByNumber(const CueNumber& number) const
{
    if (number.isEmpty())
        return nullptr;
    const auto it = m_numberIndex.find(number.uniquenessKey());
    return it == m_numberIndex.end() ? nullptr : findCue(it->second);
}

const std::vector<CueId>* Project::childrenOf(const ContainerRef& c) const
{
    if (c.isList()) {
        const CueList* l = findList(c.listId());
        return l ? &l->children : nullptr;
    }
    if (!canContainChildren(c))
        return nullptr;
    return &findCue(c.groupId())->children();
}

bool Project::canContainChildren(const ContainerRef& c) const
{
    if (c.isList())
        return findList(c.listId()) != nullptr;
    const Cue* cue = findCue(c.groupId());
    if (!cue)
        return false;
    const ICueType* type = m_types->find(cue->type());
    return !type || type->isContainer();
}

std::optional<Location> Project::locationOf(CueId id) const
{
    const auto it = m_parent.find(id);
    if (it == m_parent.end())
        return std::nullopt;
    const auto* children = childrenOf(it->second);
    const auto pos = std::find(children->begin(), children->end(), id);
    return Location{it->second, static_cast<int>(pos - children->begin())};
}

CueListId Project::listOf(CueId id) const
{
    auto it = m_parent.find(id);
    while (it != m_parent.end()) {
        if (it->second.isList())
            return it->second.listId();
        it = m_parent.find(it->second.groupId());
    }
    return {};
}

bool Project::isAncestorOrSelf(CueId ancestor, CueId cue) const
{
    CueId current = cue;
    while (!current.isNull()) {
        if (current == ancestor)
            return true;
        const auto it = m_parent.find(current);
        if (it == m_parent.end() || it->second.isList())
            return false;
        current = it->second.groupId();
    }
    return false;
}

void Project::forEachCue(const std::function<void(const Cue&, int)>& fn) const
{
    const std::function<void(const std::vector<CueId>&, int)> walk = [&](const std::vector<CueId>& ids, int depth) {
        for (const CueId& id : ids) {
            const Cue& cue = m_cues.at(id);
            fn(cue, depth);
            walk(cue.children(), depth + 1);
        }
    };
    for (const CueList& list : m_lists)
        walk(list.children, 0);
}

const AudioOutputDef* Project::findAudioOutput(AudioOutputDefId id) const
{
    const auto it = std::find_if(m_audioOutputs.begin(), m_audioOutputs.end(), [&](const AudioOutputDef& o) { return o.id == id; });
    return it == m_audioOutputs.end() ? nullptr : &*it;
}

const AudioOutputDef* Project::findAudioOutputByName(const QString& name) const
{
    const QString key = name.trimmed();
    const auto it = std::find_if(m_audioOutputs.begin(), m_audioOutputs.end(), [&](const AudioOutputDef& o) {
        return o.name.compare(key, Qt::CaseInsensitive) == 0;
    });
    return it == m_audioOutputs.end() ? nullptr : &*it;
}

bool operator==(const Project& a, const Project& b)
{
    return a.m_id == b.m_id && a.m_name == b.m_name && a.m_lists == b.m_lists && a.m_cues == b.m_cues &&
           a.m_audioOutputs == b.m_audioOutputs;
}

} // namespace cueba
