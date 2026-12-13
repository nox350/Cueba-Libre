#include "model/Continuation.h"

#include "model/BuiltinCueTypes.h"

namespace cueba {

std::optional<CueId> previousStarter(const Project& project, CueId cue)
{
    const auto location = project.locationOf(cue);
    if (!location)
        return std::nullopt;
    const std::vector<CueId>* siblings = project.childrenOf(location->parent);
    if (!siblings)
        return std::nullopt;
    for (int i = location->index - 1; i >= 0; --i) {
        const Cue* c = project.findCue((*siblings)[static_cast<size_t>(i)]);
        if (c && c->enabled)
            return c->id();
    }
    return std::nullopt;
}

std::optional<AutoStart> autoStartOf(const Project& project, CueId cue)
{
    const Cue* c = project.findCue(cue);
    if (!c || !c->enabled)
        return std::nullopt;
    const auto location = project.locationOf(cue);
    const auto from = previousStarter(project, cue);
    if (!location || !from)
        return std::nullopt;
    const Cue* previous = project.findCue(*from);
    const GroupParams* group = nullptr;
    if (!location->parent.isList())
        if (const Cue* g = project.findCue(location->parent.groupId()))
            group = g->paramsAs<GroupParams>();
    if (group && group->mode == GroupMode::Parallel)
        return std::nullopt; // le groupe lance toutes ses cues ensemble
    if (previous->continueMode != ContinueMode::DoNotContinue)
        return AutoStart{*from, previous->continueMode, false};
    if (group) // groupe séquentiel : la suivante part à la fin de la précédente
        return AutoStart{*from, ContinueMode::AutoFollow, true};
    return std::nullopt;
}

} // namespace cueba
