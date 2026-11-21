#include "model/Validation.h"

#include "model/Project.h"

#include <algorithm>
#include <unordered_map>

namespace cueba {

std::vector<ValidationIssue> validateCue(const Project& project, const Cue& cue)
{
    std::vector<ValidationIssue> out;
    const ICueType* type = project.types().find(cue.type());
    if (!type) {
        out.push_back({cue.id(), IssueKind::UnknownType, IssueSeverity::Error,
                       QStringLiteral("La cue « %1 » est d'un type inconnu (« %2 ») : elle est conservée mais ne "
                                      "peut pas être exécutée.")
                           .arg(cueLabel(cue), cue.type())});
        return out;
    }
    if (!type->isContainer() && !cue.children().empty())
        out.push_back({cue.id(), IssueKind::NotAContainer, IssueSeverity::Error,
                       QStringLiteral("La cue « %1 » contient des cues alors que son type ne le permet pas.")
                           .arg(cueLabel(cue))});
    if (type->usesTargets()) {
        if (cue.targets.empty())
            out.push_back({cue.id(), IssueKind::MissingTarget, IssueSeverity::Warning,
                           QStringLiteral("La cue « %1 » n'a pas de cible.").arg(cueLabel(cue))});
        for (const CueId& target : cue.targets) {
            if (!project.findCue(target))
                out.push_back({cue.id(), IssueKind::InvalidTarget, IssueSeverity::Error,
                               QStringLiteral("La cue « %1 » cible une cue qui n'existe pas (%2).")
                                   .arg(cueLabel(cue), target.toString())});
        }
    }
    type->validate(cue, project, out);
    return out;
}

namespace {

std::unordered_map<CueId, std::vector<CueId>> triggerGraph(const Project& project)
{
    std::unordered_map<CueId, std::vector<CueId>> edges;
    auto addSiblingEdges = [&](const std::vector<CueId>& siblings) {
        for (size_t i = 0; i + 1 < siblings.size(); ++i) {
            const Cue* cue = project.findCue(siblings[i]);
            if (cue && cue->continueMode != ContinueMode::DoNotContinue)
                edges[cue->id()].push_back(siblings[i + 1]);
        }
    };
    for (const CueList& list : project.cueLists())
        addSiblingEdges(list.children);
    project.forEachCue([&](const Cue& cue, int) {
        auto& out = edges[cue.id()];
        const ICueType* type = project.types().find(cue.type());
        if (!type)
            return;
        if (type->isContainer()) {
            out.insert(out.end(), cue.children().begin(), cue.children().end());
            addSiblingEdges(cue.children());
        }
        if (type->triggersTargets())
            for (const CueId& t : cue.targets)
                if (project.findCue(t))
                    out.push_back(t);
    });
    return edges;
}

} // namespace

std::vector<std::vector<CueId>> findTriggerCycles(const Project& project)
{
    const auto edges = triggerGraph(project);

    // Tarjan itératif (pas de récursion : les chaînes peuvent être longues).
    std::unordered_map<CueId, int> index, low;
    std::unordered_map<CueId, bool> onStack;
    std::vector<CueId> stack;
    std::vector<std::vector<CueId>> cycles;
    int counter = 0;

    struct Frame { CueId node; size_t next; };
    for (const auto& [start, unused] : edges) {
        if (index.count(start))
            continue;
        std::vector<Frame> call{{start, 0}};
        index[start] = low[start] = counter++;
        stack.push_back(start);
        onStack[start] = true;
        while (!call.empty()) {
            Frame& f = call.back();
            const auto it = edges.find(f.node);
            const std::vector<CueId>* succ = it == edges.end() ? nullptr : &it->second;
            if (succ && f.next < succ->size()) {
                const CueId w = (*succ)[f.next++];
                if (!index.count(w)) {
                    index[w] = low[w] = counter++;
                    stack.push_back(w);
                    onStack[w] = true;
                    call.push_back({w, 0});
                } else if (onStack[w]) {
                    low[f.node] = std::min(low[f.node], index[w]);
                }
                continue;
            }
            const CueId v = f.node;
            call.pop_back();
            if (!call.empty())
                low[call.back().node] = std::min(low[call.back().node], low[v]);
            if (low[v] == index[v]) {
                std::vector<CueId> component;
                CueId w;
                do {
                    w = stack.back();
                    stack.pop_back();
                    onStack[w] = false;
                    component.push_back(w);
                } while (w != v);
                const bool selfLoop = succ && std::find(succ->begin(), succ->end(), v) != succ->end();
                if (component.size() > 1 || selfLoop) {
                    std::reverse(component.begin(), component.end());
                    cycles.push_back(std::move(component));
                }
            }
        }
    }
    return cycles;
}

std::vector<ValidationIssue> validateProject(const Project& project)
{
    std::vector<ValidationIssue> out;
    project.forEachCue([&](const Cue& cue, int) {
        auto issues = validateCue(project, cue);
        out.insert(out.end(), issues.begin(), issues.end());
    });
    for (const auto& cycle : findTriggerCycles(project)) {
        QStringList names;
        for (const CueId& id : cycle)
            names << cueLabel(*project.findCue(id));
        const QString path = names.join(QStringLiteral(" → "));
        for (const CueId& id : cycle)
            out.push_back({id, IssueKind::TriggerCycle, IssueSeverity::Warning,
                           QStringLiteral("La cue « %1 » fait partie d'une boucle de déclenchement : %2.")
                               .arg(cueLabel(*project.findCue(id)), path)});
    }
    return out;
}

bool hasErrors(const std::vector<ValidationIssue>& issues)
{
    return std::any_of(issues.begin(), issues.end(),
                       [](const ValidationIssue& i) { return i.severity == IssueSeverity::Error; });
}

} // namespace cueba
