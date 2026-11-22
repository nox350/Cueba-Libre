#include "model/Fragment.h"

#include <unordered_set>

namespace cueba {

std::vector<CueId> displayOrderRoots(const Project& project, const std::vector<CueId>& ids)
{
    const std::unordered_set<CueId> wanted(ids.begin(), ids.end());
    std::vector<CueId> roots;
    // Préordre avec profondeur : une cue est couverte si un ancêtre retenu la précède.
    int coveredBelow = -1; // profondeur de l'ancêtre retenu en cours, -1 si aucun
    project.forEachCue([&](const Cue& cue, int depth) {
        if (coveredBelow >= 0 && depth > coveredBelow)
            return;
        coveredBelow = -1;
        if (wanted.count(cue.id())) {
            roots.push_back(cue.id());
            coveredBelow = depth;
        }
    });
    return roots;
}

CueFragment extractFragment(const Project& project, const std::vector<CueId>& ids)
{
    CueFragment fragment;
    fragment.roots = displayOrderRoots(project, ids);
    for (const CueId& root : fragment.roots) {
        // Préordre itératif du sous-arbre.
        std::vector<CueId> stack{root};
        while (!stack.empty()) {
            const Cue* cue = project.findCue(stack.back());
            stack.pop_back();
            fragment.nodes.push_back({cue->withId(cue->id()), cue->children()});
            for (auto it = cue->children().rbegin(); it != cue->children().rend(); ++it)
                stack.push_back(*it);
        }
    }
    return fragment;
}

} // namespace cueba
