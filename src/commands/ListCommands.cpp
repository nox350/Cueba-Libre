#include "commands/ListCommands.h"

#include "model/BuiltinCueTypes.h"

#include "commands/CueCommands.h"

#include <QCollator>
#include <QFileInfo>

#include <algorithm>
#include <map>
#include <unordered_map>
#include <unordered_set>

namespace cueba {

namespace {

constexpr qint64 kMaxAutoNumber = 999999999;

// Numéros entiers libres, au-delà du plus grand numéro entier déjà utilisé.
class NumberAllocator {
public:
    explicit NumberAllocator(const Project& p)
    {
        p.forEachCue([&](const Cue& c, int) { reserve(c.number); });
    }
    bool isFree(const CueNumber& n) const { return n.isEmpty() || !m_taken.count(n.uniquenessKey()); }
    void reserve(const CueNumber& n)
    {
        if (n.isEmpty())
            return;
        m_taken.insert(n.uniquenessKey());
        bool ok = false;
        const qint64 v = n.text().toLongLong(&ok);
        if (ok && v < kMaxAutoNumber)
            m_highest = std::max(m_highest, v);
    }
    CueNumber next(int increment = 1)
    {
        for (qint64 v = m_highest + std::max(1, increment); v <= kMaxAutoNumber; ++v) {
            auto n = CueNumber::parse(QString::number(v));
            if (n.ok() && isFree(n.value())) {
                reserve(n.value());
                return n.value();
            }
        }
        return {}; // plus aucun numéro automatique : la cue reste sans numéro
    }

private:
    std::unordered_set<QString> m_taken;
    qint64 m_highest = 0;
};

// Ordre d'affichage (préordre) des cues données, sans filtrer les descendants.
std::vector<CueId> displayOrder(const Project& p, const std::vector<CueId>& ids)
{
    const std::unordered_set<CueId> wanted(ids.begin(), ids.end());
    std::vector<CueId> out;
    p.forEachCue([&](const Cue& c, int) {
        if (wanted.count(c.id()))
            out.push_back(c.id());
    });
    return out;
}

bool inParallelGroup(const Project& p, const ContainerRef& container)
{
    if (container.isList())
        return false;
    const Cue* g = p.findCue(container.groupId());
    const auto* params = g ? g->paramsAs<GroupParams>() : nullptr;
    return params && params->mode == GroupMode::Parallel;
}

Error nothingToDo() { return Error{ErrorCode::InvalidArgument, QStringLiteral("Aucune cue sélectionnée.")}; }

} // namespace

CueNumber nextFreeNumber(const Project& project, int increment) { return NumberAllocator(project).next(increment); }

// ---- Composite ----

CompositeCommand::CompositeCommand(QString text, std::vector<std::unique_ptr<ICommand>> commands)
    : m_text(std::move(text)), m_commands(std::move(commands))
{
}

Result<void> CompositeCommand::apply(ModelMutator& m)
{
    for (size_t i = 0; i < m_commands.size(); ++i) {
        if (auto r = m_commands[i]->apply(m); !r) {
            for (size_t j = i; j-- > 0;)
                (void)m_commands[j]->revert(m);
            return r;
        }
    }
    return {};
}

Result<void> CompositeCommand::revert(ModelMutator& m)
{
    for (size_t i = m_commands.size(); i-- > 0;)
        if (auto r = m_commands[i]->revert(m); !r)
            return r;
    return {};
}

// ---- Déplacement de plusieurs cues ----

MoveCuesCommand::MoveCuesCommand(std::vector<CueId> ids, ContainerRef parent, CueId before)
    : m_ids(std::move(ids)), m_parent(parent), m_before(before)
{
}

QString MoveCuesCommand::text() const
{
    return m_ids.size() == 1 ? QStringLiteral("Déplacer la cue") : QStringLiteral("Déplacer %1 cues").arg(m_ids.size());
}

Result<void> MoveCuesCommand::apply(ModelMutator& m)
{
    m_from.clear();
    auto rollback = [&] {
        for (size_t k = m_from.size(); k-- > 0;)
            (void)m.moveCue(m_ids[k], m_from[k].parent, m_from[k].index);
        m_from.clear();
    };
    CueId previous;
    for (const CueId& id : m_ids) {
        const Project& p = m.project();
        const auto from = p.locationOf(id);
        if (!from) {
            rollback();
            return Error{ErrorCode::NotFound, QStringLiteral("Cue à déplacer introuvable.")};
        }
        // Position « après retrait » : une cue du même conteneur placée avant le repère décale
        // celui-ci d'un cran quand elle est retirée.
        int index = -1;
        const CueId anchor = previous.isNull() ? m_before : previous;
        if (!anchor.isNull()) {
            const auto a = p.locationOf(anchor);
            if (!a || !(a->parent == m_parent)) {
                rollback();
                return Error{ErrorCode::InvalidArgument, QStringLiteral("Position de dépôt invalide.")};
            }
            index = a->index + (previous.isNull() ? 0 : 1);
            if (from->parent == m_parent && from->index < a->index)
                --index;
        }
        if (auto r = m.moveCue(id, m_parent, index); !r) {
            rollback();
            return r;
        }
        m_from.push_back(*from);
        previous = id;
    }
    return {};
}

Result<void> MoveCuesCommand::revert(ModelMutator& m)
{
    for (size_t k = m_from.size(); k-- > 0;)
        if (auto r = m.moveCue(m_ids[k], m_from[k].parent, m_from[k].index); !r)
            return r;
    m_from.clear();
    return {};
}

// ---- Insertion d'un fragment ----

InsertFragmentCommand::InsertFragmentCommand(QString text, CueFragment fragment, ContainerRef parent, int index)
    : m_text(std::move(text)), m_fragment(std::move(fragment)), m_parent(parent), m_index(index)
{
}

Result<void> InsertFragmentCommand::apply(ModelMutator& m)
{
    std::unordered_map<CueId, CueId> parentOf;
    for (const CueFragmentNode& node : m_fragment.nodes)
        for (const CueId& child : node.children)
            parentOf.emplace(child, node.cue.id());

    // Sorties audio : même identifiant, sinon même nom, sinon ajoutée.
    std::map<AudioOutputDefId, AudioOutputDefId> remap;
    m_addedOutputs.clear();
    auto removeAdded = [&] {
        for (auto it = m_addedOutputs.rbegin(); it != m_addedOutputs.rend(); ++it)
            (void)m.removeAudioOutput(*it);
        m_addedOutputs.clear();
    };
    for (const AudioOutputDef& def : m_fragment.audioOutputs) {
        if (m.project().findAudioOutput(def.id))
            continue;
        if (const AudioOutputDef* same = m.project().findAudioOutputByName(def.name)) {
            remap.emplace(def.id, same->id);
            continue;
        }
        if (auto r = m.insertAudioOutput(def, -1); !r) {
            removeAdded();
            return r;
        }
        m_addedOutputs.push_back(def.id);
    }

    std::vector<CueId> inserted;
    auto rollback = [&] {
        for (auto it = inserted.rbegin(); it != inserted.rend(); ++it)
            (void)m.removeSubtree(*it);
        removeAdded();
    };
    int rootIndex = 0;
    for (const CueFragmentNode& node : m_fragment.nodes) { // préordre : parent avant enfants
        Cue cue = node.cue;
        if (!remap.empty())
            if (const ICueType* type = m.project().types().find(cue.type()))
                type->remapAudioOutputs(cue.params(), remap);
        Result<void> r;
        if (const auto it = parentOf.find(node.cue.id()); it != parentOf.end()) {
            r = m.insertCue(std::move(cue), ContainerRef::group(it->second), -1);
        } else {
            r = m.insertCue(std::move(cue), m_parent, m_index < 0 ? -1 : m_index + rootIndex++);
            if (r)
                inserted.push_back(node.cue.id());
        }
        if (!r) {
            rollback();
            return r;
        }
    }
    return {};
}

Result<void> InsertFragmentCommand::revert(ModelMutator& m)
{
    for (auto it = m_fragment.roots.rbegin(); it != m_fragment.roots.rend(); ++it)
        if (auto r = m.removeSubtree(*it); !r)
            return r.error();
    for (auto it = m_addedOutputs.rbegin(); it != m_addedOutputs.rend(); ++it)
        if (auto r = m.removeAudioOutput(*it); !r)
            return r.error();
    m_addedOutputs.clear();
    return {};
}

// ---- Renumérotation ----

RenumberCuesCommand::RenumberCuesCommand(std::vector<CueId> ids, qint64 start, qint64 increment)
    : m_ids(std::move(ids)), m_start(start), m_increment(increment)
{
}

QString RenumberCuesCommand::text() const
{
    return m_ids.size() == 1 ? QStringLiteral("Renuméroter la cue") : QStringLiteral("Renuméroter %1 cues").arg(m_ids.size());
}

Result<void> RenumberCuesCommand::apply(ModelMutator& m)
{
    const Project& p = m.project();
    if (m_start < 0 || m_increment < 1
        || m_start + static_cast<qint64>(m_ids.size() - 1) * m_increment > kMaxAutoNumber)
        return Error{ErrorCode::InvalidArgument,
                     QStringLiteral("Renumérotation impossible : départ positif, pas d'au moins 1, numéros jusqu'à %1.")
                         .arg(kMaxAutoNumber)};
    const std::unordered_set<CueId> selected(m_ids.begin(), m_ids.end());
    std::vector<Cue> before, target;
    for (size_t k = 0; k < m_ids.size(); ++k) {
        const Cue* cue = p.findCue(m_ids[k]);
        if (!cue)
            return Error{ErrorCode::NotFound, QStringLiteral("Cue à renuméroter introuvable.")};
        before.push_back(*cue);
        Cue t = *cue;
        t.number = CueNumber::parse(QString::number(m_start + static_cast<qint64>(k) * m_increment)).value();
        if (const Cue* other = p.findByNumber(t.number); other && !selected.count(other->id()))
            return Error{ErrorCode::AlreadyExists,
                         QStringLiteral("Renumérotation impossible : le numéro « %1 » est déjà utilisé par la cue « %2 », "
                                        "hors de la sélection.")
                             .arg(t.number.text(), cueLabel(*other))};
        target.push_back(std::move(t));
    }
    m_before = std::move(before);
    if (auto r = assign(m, target); !r) {
        (void)assign(m, m_before);
        return r;
    }
    return {};
}

Result<void> RenumberCuesCommand::revert(ModelMutator& m) { return assign(m, m_before); }

Result<void> RenumberCuesCommand::assign(ModelMutator& m, const std::vector<Cue>& target)
{
    for (const Cue& t : target) { // 1re passe : numéros vides (jamais en conflit)
        Cue blank = t;
        blank.number = {};
        if (auto r = m.replaceCue(blank); !r)
            return r;
    }
    for (const Cue& t : target)
        if (auto r = m.replaceCue(t); !r)
            return r;
    return {};
}

// ---- Fabriques ----

namespace edit {

namespace {

ListEditResult pasteAs(const Project& p, const CueFragment& fragment, const ContainerRef& parent, int index,
                       const QString& verb)
{
    if (fragment.roots.empty())
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Rien à coller.")};
    if (!p.childrenOf(parent) || !p.canContainChildren(parent))
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Impossible de placer des cues à cet endroit.")};

    std::unordered_map<CueId, CueId> remap;
    for (const CueFragmentNode& node : fragment.nodes)
        remap.emplace(node.cue.id(), CueId::generate());

    ListEdit out;
    NumberAllocator numbers(p);
    CueFragment fresh;
    fresh.audioOutputs = fragment.audioOutputs; // rapprochées au collage (InsertFragmentCommand)
    for (const CueFragmentNode& node : fragment.nodes) {
        Cue cue = node.cue.withId(remap.at(node.cue.id()));
        if (!numbers.isFree(cue.number)) {
            const QString old = cue.number.text();
            cue.number = numbers.next();
            out.notes << QStringLiteral("Le numéro « %1 » est déjà pris : la copie reçoit %2.")
                             .arg(old, cue.number.isEmpty() ? QStringLiteral("un numéro vide")
                                                            : QStringLiteral("« %1 »").arg(cue.number.text()));
        }
        numbers.reserve(cue.number);
        std::vector<CueId> targets;
        for (const CueId& t : cue.targets) {
            if (const auto it = remap.find(t); it != remap.end())
                targets.push_back(it->second);
            else if (p.findCue(t))
                targets.push_back(t);
            else
                out.notes << QStringLiteral("La cue « %1 » perd une cible absente de ce projet.").arg(cueLabel(cue));
        }
        cue.targets = std::move(targets);
        std::vector<CueId> children;
        for (const CueId& c : node.children)
            children.push_back(remap.at(c));
        fresh.nodes.push_back({std::move(cue), std::move(children)});
    }
    for (const CueId& root : fragment.roots) {
        fresh.roots.push_back(remap.at(root));
        out.select.push_back(remap.at(root));
    }
    const QString text = fresh.roots.size() == 1 ? QStringLiteral("%1 la cue").arg(verb)
                                                 : QStringLiteral("%1 %2 cues").arg(verb).arg(fresh.roots.size());
    out.command = std::make_unique<InsertFragmentCommand>(text, std::move(fresh), parent, index);
    return out;
}

} // namespace

ListEditResult paste(const Project& p, const CueFragment& fragment, const ContainerRef& parent, int index)
{
    return pasteAs(p, fragment, parent, index, QStringLiteral("Coller"));
}

ListEditResult duplicate(const Project& p, const std::vector<CueId>& ids)
{
    const std::vector<CueId> roots = displayOrderRoots(p, ids);
    if (roots.empty())
        return nothingToDo();
    const auto last = p.locationOf(roots.back());
    return pasteAs(p, extractFragment(p, roots), last->parent, last->index + 1, QStringLiteral("Dupliquer"));
}

ListEditResult group(const Project& p, const std::vector<CueId>& ids)
{
    const std::vector<CueId> roots = displayOrderRoots(p, ids);
    if (roots.empty())
        return nothingToDo();
    auto created = p.types().createCue(cuetype::Group, p);
    if (!created)
        return created.error();
    Cue group = std::move(created).value();
    group.number = nextFreeNumber(p);
    const CueId groupId = group.id();
    const auto first = p.locationOf(roots.front());
    std::vector<std::unique_ptr<ICommand>> steps;
    steps.push_back(std::make_unique<CreateCueCommand>(std::move(group), first->parent, first->index));
    steps.push_back(std::make_unique<MoveCuesCommand>(roots, ContainerRef::group(groupId)));
    ListEdit out;
    out.command = std::make_unique<CompositeCommand>(
        roots.size() == 1 ? QStringLiteral("Regrouper la cue") : QStringLiteral("Regrouper %1 cues").arg(roots.size()),
        std::move(steps));
    out.select = {groupId};
    return out;
}

ListEditResult ungroup(const Project& p, CueId groupId, ReferencePolicy policy)
{
    const Cue* g = p.findCue(groupId);
    if (!g)
        return Error{ErrorCode::NotFound, QStringLiteral("Groupe introuvable.")};
    const ICueType* type = p.types().find(g->type());
    if (!type || !type->isContainer())
        return Error{ErrorCode::InvalidArgument, QStringLiteral("La cue « %1 » n'est pas un groupe.").arg(cueLabel(*g))};
    const auto loc = p.locationOf(groupId);
    const auto& siblings = *p.childrenOf(loc->parent);
    const CueId before = static_cast<size_t>(loc->index) + 1 < siblings.size() ? siblings[loc->index + 1] : CueId();
    std::vector<std::unique_ptr<ICommand>> steps;
    if (!g->children().empty())
        steps.push_back(std::make_unique<MoveCuesCommand>(g->children(), loc->parent, before));
    steps.push_back(std::make_unique<DeleteCuesCommand>(std::vector<CueId>{groupId}, policy));
    ListEdit out;
    out.command = std::make_unique<CompositeCommand>(QStringLiteral("Dissocier le groupe « %1 »").arg(cueLabel(*g)),
                                                     std::move(steps));
    out.select = g->children();
    return out;
}

ListEditResult move(const Project& p, const std::vector<CueId>& ids, const ContainerRef& parent, CueId before)
{
    const std::vector<CueId> roots = displayOrderRoots(p, ids);
    if (roots.empty())
        return nothingToDo();
    const auto* children = p.childrenOf(parent);
    if (!children || !p.canContainChildren(parent))
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Impossible de placer des cues à cet endroit.")};
    for (const CueId& root : roots)
        if (!parent.isList() && p.isAncestorOrSelf(root, parent.groupId()))
            return Error{ErrorCode::CycleDetected,
                         QStringLiteral("Impossible de déplacer un groupe dans lui-même ou dans l'un de ses descendants.")};
    // Le repère ne doit pas faire partie des cues déplacées : on prend la suivante qui reste.
    const std::unordered_set<CueId> moving(roots.begin(), roots.end());
    if (!before.isNull()) {
        auto it = std::find(children->begin(), children->end(), before);
        if (it == children->end())
            return Error{ErrorCode::InvalidArgument, QStringLiteral("Position de dépôt invalide.")};
        while (it != children->end() && moving.count(*it))
            ++it;
        before = it == children->end() ? CueId() : *it;
    }
    ListEdit out;
    const bool toParallel = inParallelGroup(p, parent);
    for (const CueId& root : roots) {
        const Cue& cue = *p.findCue(root);
        if (cue.continueMode == ContinueMode::DoNotContinue || inParallelGroup(p, p.locationOf(root)->parent) == toParallel)
            continue;
        const QString mode = cue.continueMode == ContinueMode::AutoContinue ? QStringLiteral("Auto-Continue")
                                                                            : QStringLiteral("Auto-Follow");
        out.notes << (toParallel ? QStringLiteral("Cue « %1 » : son enchaînement %2 est ignoré quand le groupe "
                                                  "parallèle lance ses cues.")
                                 : QStringLiteral("Cue « %1 » : son enchaînement %2 s'applique de nouveau hors du "
                                                  "groupe parallèle."))
                         .arg(cueLabel(cue), mode);
    }
    out.command = std::make_unique<MoveCuesCommand>(roots, parent, before);
    out.select = roots;
    return out;
}

namespace {

// Racines de la sélection, toutes dans le même conteneur (renvoyé dans « parent »).
Result<std::vector<CueId>> siblingRoots(const Project& p, const std::vector<CueId>& ids, ContainerRef& parent)
{
    std::vector<CueId> roots = displayOrderRoots(p, ids);
    if (roots.empty())
        return nothingToDo();
    parent = p.locationOf(roots.front())->parent;
    for (const CueId& root : roots)
        if (!(p.locationOf(root)->parent == parent))
            return Error{ErrorCode::InvalidArgument,
                         QStringLiteral("Les cues sélectionnées doivent être dans le même groupe ou la même liste.")};
    return roots;
}

ListEditResult shift(const Project& p, const std::vector<CueId>& ids, bool up, const edit::CueVisibility& visible)
{
    ContainerRef parent = ContainerRef::list({});
    auto rootsResult = siblingRoots(p, ids, parent);
    if (!rootsResult.ok())
        return rootsResult.error();
    const std::vector<CueId> roots = std::move(rootsResult).value();
    const std::unordered_set<CueId> moving(roots.begin(), roots.end());
    std::vector<CueId> order = *p.childrenOf(parent); // simulation des déplacements successifs
    std::vector<CueId> shown;                          // sœurs prises en compte (visibles ou déplacées)
    for (const CueId& c : order)
        if (moving.count(c) || !visible || visible(c))
            shown.push_back(c);

    // Suites contiguës (dans « shown ») et leur voisine, qui ne bouge pas.
    struct Run {
        std::vector<CueId> cues;
        CueId neighbour;
    };
    std::vector<Run> runs;
    for (size_t i = 0; i < shown.size();) {
        if (!moving.count(shown[i])) {
            ++i;
            continue;
        }
        Run run;
        const size_t start = i;
        while (i < shown.size() && moving.count(shown[i]))
            run.cues.push_back(shown[i++]);
        if (up && start > 0)
            run.neighbour = shown[start - 1];
        else if (!up && i < shown.size())
            run.neighbour = shown[i];
        if (!run.neighbour.isNull())
            runs.push_back(std::move(run));
    }
    if (runs.empty())
        return Error{ErrorCode::InvalidArgument, up ? QStringLiteral("Déjà en haut du conteneur.")
                                                    : QStringLiteral("Déjà en bas du conteneur.")};
    // Monter : de haut en bas, chaque suite juste avant sa voisine. Descendre : de bas en haut,
    // chaque suite juste après sa voisine (devant la cue qui la suit à ce moment-là).
    if (!up)
        std::reverse(runs.begin(), runs.end());
    std::vector<std::unique_ptr<ICommand>> steps;
    for (const Run& run : runs) {
        CueId before = run.neighbour;
        if (!up) {
            const auto it = std::find(order.begin(), order.end(), run.neighbour) + 1;
            before = it == order.end() ? CueId() : *it;
        }
        steps.push_back(std::make_unique<MoveCuesCommand>(run.cues, parent, before));
        const std::unordered_set<CueId> inRun(run.cues.begin(), run.cues.end());
        std::erase_if(order, [&](const CueId& c) { return inRun.count(c) > 0; });
        const auto at = before.isNull() ? order.end() : std::find(order.begin(), order.end(), before);
        order.insert(at, run.cues.begin(), run.cues.end());
    }
    ListEdit out;
    out.command = std::make_unique<CompositeCommand>(up ? QStringLiteral("Monter") : QStringLiteral("Descendre"),
                                                     std::move(steps));
    out.select = roots;
    return out;
}

} // namespace

ListEditResult moveUp(const Project& p, const std::vector<CueId>& ids, const CueVisibility& visible)
{
    return shift(p, ids, true, visible);
}

ListEditResult moveDown(const Project& p, const std::vector<CueId>& ids, const CueVisibility& visible)
{
    return shift(p, ids, false, visible);
}

ListEditResult intoPreviousGroup(const Project& p, const std::vector<CueId>& ids, const CueVisibility& visible)
{
    ContainerRef parent = ContainerRef::list({});
    auto roots = siblingRoots(p, ids, parent);
    if (!roots.ok())
        return roots.error();
    const std::vector<CueId>& children = *p.childrenOf(parent);
    const std::unordered_set<CueId> moving(roots.value().begin(), roots.value().end());
    CueId previous;
    for (auto it = std::find(children.begin(), children.end(), roots.value().front()); it != children.begin();) {
        --it;
        if (!moving.count(*it) && (!visible || visible(*it))) {
            previous = *it;
            break;
        }
    }
    if (previous.isNull() || !p.canContainChildren(ContainerRef::group(previous)))
        return Error{ErrorCode::InvalidArgument, QStringLiteral("La cue qui précède n'est pas un groupe.")};
    return move(p, roots.value(), ContainerRef::group(previous), {});
}

ListEditResult outOfGroup(const Project& p, const std::vector<CueId>& ids)
{
    ContainerRef parent = ContainerRef::list({});
    auto roots = siblingRoots(p, ids, parent);
    if (!roots.ok())
        return roots.error();
    if (parent.isList())
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Ces cues ne sont pas dans un groupe.")};
    const Location groupLoc = *p.locationOf(parent.groupId());
    const std::vector<CueId>& siblings = *p.childrenOf(groupLoc.parent);
    const size_t next = static_cast<size_t>(groupLoc.index) + 1;
    return move(p, roots.value(), groupLoc.parent, next < siblings.size() ? siblings[next] : CueId());
}

ListEditResult createFromFiles(const Project& p, std::vector<DroppedFile> files, FileDropLayout layout,
                               const ContainerRef& parent, CueId before)
{
    if (files.empty())
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Aucun fichier déposé.")};
    const auto* children = p.childrenOf(parent);
    if (!children || !p.canContainChildren(parent))
        return Error{ErrorCode::InvalidArgument,
                     QStringLiteral("L'emplacement du dépôt n'existe plus (groupe supprimé ou déplacé) : rien n'a été créé.")};
    // Tri naturel par nom de fichier, puis par chemin (deux fichiers de même nom).
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::stable_sort(files.begin(), files.end(), [&](const DroppedFile& a, const DroppedFile& b) {
        const int byName = collator.compare(QFileInfo(a.path).fileName(), QFileInfo(b.path).fileName());
        return byName != 0 ? byName < 0 : a.path < b.path;
    });
    int index = -1;
    if (!before.isNull()) {
        const auto it = std::find(children->begin(), children->end(), before);
        if (it == children->end())
            return Error{ErrorCode::InvalidArgument, QStringLiteral("Position de dépôt invalide.")};
        index = static_cast<int>(it - children->begin());
    }
    QStringList refused;
    std::vector<const ICueType*> types;
    for (const DroppedFile& file : files) {
        const ICueType* type = p.types().typeForMedia(file.kind);
        if (!type)
            refused << QFileInfo(file.path).fileName();
        types.push_back(type);
    }
    if (!refused.isEmpty())
        return Error{ErrorCode::InvalidArgument,
                     QStringLiteral("Aucun type de cue ne lit ce genre de fichier : %1 ; rien n'a été créé.")
                         .arg(refused.join(QStringLiteral(", ")))};

    NumberAllocator numbers(p);
    CueFragment fragment;
    std::vector<CueId> created;
    for (size_t i = 0; i < files.size(); ++i) {
        auto cue = p.types().createCue(types[i]->id(), p);
        if (!cue)
            return cue.error();
        Cue c = std::move(cue).value();
        if (auto r = types[i]->assignMediaFile(c, files[i].path); !r)
            return r.error();
        c.name = edit::nameFromMediaFile(files[i].path);
        c.number = numbers.next();
        created.push_back(c.id());
        fragment.nodes.push_back({std::move(c), {}});
    }
    ListEdit out;
    if (layout == FileDropLayout::Independent) {
        fragment.roots = created;
        out.select = created;
    } else {
        auto group = p.types().createCue(cuetype::Group, p);
        if (!group)
            return group.error();
        Cue g = std::move(group).value();
        g.paramsAs<GroupParams>()->mode =
            layout == FileDropLayout::ParallelGroup ? GroupMode::Parallel : GroupMode::Sequential;
        g.number = numbers.next();
        fragment.roots = {g.id()};
        out.select = {g.id()};
        fragment.nodes.insert(fragment.nodes.begin(), {std::move(g), created}); // préordre
    }
    out.command = std::make_unique<InsertFragmentCommand>(
        files.size() == 1 ? QStringLiteral("Déposer un fichier") : QStringLiteral("Déposer %1 fichiers").arg(files.size()),
        std::move(fragment), parent, index);
    return out;
}

ListEditResult renumber(const Project& p, const std::vector<CueId>& ids, qint64 start, qint64 increment)
{
    std::vector<CueId> ordered = displayOrder(p, ids);
    if (ordered.empty())
        return nothingToDo();
    if (start < 0 || increment < 1 || start > kMaxAutoNumber || increment > kMaxAutoNumber
        || start + static_cast<qint64>(ordered.size() - 1) * increment > kMaxAutoNumber)
        return Error{ErrorCode::InvalidArgument,
                     QStringLiteral("Renumérotation impossible : départ positif, pas d'au moins 1, numéros jusqu'à %1.")
                         .arg(kMaxAutoNumber)};
    ListEdit out;
    out.select = ordered;
    out.command = std::make_unique<RenumberCuesCommand>(std::move(ordered), start, increment);
    return out;
}

namespace {
ListEditResult editMany(const Project& p, const std::vector<CueId>& ids, const QString& text,
                        const std::function<CommandResult(CueId)>& make, const std::function<bool(const Cue&)>& unchanged)
{
    std::vector<std::unique_ptr<ICommand>> steps;
    std::vector<CueId> ordered = displayOrder(p, ids);
    for (const CueId& id : ordered) {
        if (unchanged(*p.findCue(id)))
            continue;
        auto c = make(id);
        if (!c)
            return c.error();
        steps.push_back(std::move(c).value());
    }
    if (steps.empty())
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Aucune modification à faire.")};
    ListEdit out;
    out.command = std::make_unique<CompositeCommand>(text, std::move(steps));
    out.select = std::move(ordered);
    return out;
}
} // namespace

ListEditResult relinkMedia(const Project& p, const std::map<CueId, QString>& paths)
{
    std::vector<CueId> ids;
    for (const auto& [id, path] : paths) {
        if (!p.findCue(id))
            return Error{ErrorCode::NotFound, QStringLiteral("Une cue à relier n'existe plus : rien n'a été relié.")};
        ids.push_back(id);
    }
    const QString text = paths.size() == 1 ? QStringLiteral("Relier un fichier") : QStringLiteral("Relier %1 fichiers").arg(paths.size());
    return editMany(
        p, ids, text,
        [&](CueId id) {
            return edit::cue(p, id, text, [&](Cue& c) -> Result<void> {
                c.media = MediaRef{paths.at(id), std::nullopt, std::nullopt};
                return {};
            });
        },
        [&](const Cue& c) { return mediaPath(c) == paths.at(c.id()); });
}

ListEditResult colorMany(const Project& p, const std::vector<CueId>& ids, CueColor color)
{
    return editMany(
        p, ids, QStringLiteral("Changer la couleur"), [&](CueId id) { return edit::color(p, id, color); },
        [&](const Cue& c) { return c.color == color; });
}

ListEditResult enabledMany(const Project& p, const std::vector<CueId>& ids, bool on)
{
    return editMany(
        p, ids, on ? QStringLiteral("Activer les cues") : QStringLiteral("Désactiver les cues"),
        [&](CueId id) { return edit::enabled(p, id, on); }, [&](const Cue& c) { return c.enabled == on; });
}

} // namespace edit

} // namespace cueba
