#include "commands/CueCommands.h"

#include <QFileInfo>

#include <unordered_set>

namespace cueba {

// ---- Création ----

CreateCueCommand::CreateCueCommand(Cue cue, ContainerRef parent, int index)
    : m_cue(std::move(cue)), m_parent(parent), m_index(index)
{
}

QString CreateCueCommand::text() const { return QStringLiteral("Créer la cue « %1 »").arg(cueLabel(m_cue)); }

Result<void> CreateCueCommand::apply(ModelMutator& m)
{
    if (auto r = m.insertCue(m_cue, m_parent, m_index); !r)
        return r;
    if (m_index < 0) // mémorise la position effective pour un rétablissement identique
        m_index = m.project().locationOf(m_cue.id())->index;
    return {};
}

Result<void> CreateCueCommand::revert(ModelMutator& m)
{
    auto r = m.removeSubtree(m_cue.id());
    if (!r)
        return r.error();
    return {};
}

// ---- Suppression ----

DeleteCuesCommand::DeleteCuesCommand(std::vector<CueId> ids, ReferencePolicy policy)
    : m_ids(std::move(ids)), m_policy(policy)
{
}

QString DeleteCuesCommand::text() const
{
    return m_ids.size() == 1 ? QStringLiteral("Supprimer la cue")
                             : QStringLiteral("Supprimer %1 cues").arg(m_ids.size());
}

Result<void> DeleteCuesCommand::apply(ModelMutator& m)
{
    const Project& p = m.project();
    // Ne garder que les racines : supprimer un groupe supprime déjà ses descendants.
    std::vector<CueId> roots;
    for (const CueId& id : m_ids) {
        if (!p.findCue(id))
            return Error{ErrorCode::NotFound, QStringLiteral("Cue à supprimer introuvable.")};
        bool covered = false;
        for (const CueId& other : m_ids)
            if (other != id && p.isAncestorOrSelf(other, id))
                covered = true;
        if (!covered && std::find(roots.begin(), roots.end(), id) == roots.end())
            roots.push_back(id);
    }

    std::unordered_set<CueId> removedIds;
    for (const CueId& root : roots) {
        removedIds.insert(root);
        p.forEachCue([&](const Cue& c, int) {
            if (c.id() != root && p.isAncestorOrSelf(root, c.id()))
                removedIds.insert(c.id());
        });
    }

    std::vector<std::pair<Cue, Cue>> cleaned;
    if (m_policy == ReferencePolicy::Clear) {
        p.forEachCue([&](const Cue& c, int) {
            if (removedIds.count(c.id()))
                return;
            Cue after = c;
            std::erase_if(after.targets, [&](const CueId& t) { return removedIds.count(t) > 0; });
            if (after.targets != c.targets)
                cleaned.emplace_back(c, std::move(after));
        });
    }

    std::vector<RemovedSubtree> removed;
    auto rollback = [&]() {
        for (auto it = removed.rbegin(); it != removed.rend(); ++it)
            (void)m.restoreSubtree(*it);
    };
    for (const CueId& root : roots) {
        auto r = m.removeSubtree(root);
        if (!r) {
            rollback();
            return r.error();
        }
        removed.push_back(std::move(r).value());
    }
    for (size_t i = 0; i < cleaned.size(); ++i) {
        if (auto r = m.replaceCue(cleaned[i].second); !r) {
            for (size_t j = 0; j < i; ++j)
                (void)m.replaceCue(cleaned[j].first);
            rollback();
            return r;
        }
    }
    m_removed = std::move(removed);
    m_cleanedTargets = std::move(cleaned);
    return {};
}

Result<void> DeleteCuesCommand::revert(ModelMutator& m)
{
    for (auto it = m_removed.rbegin(); it != m_removed.rend(); ++it)
        if (auto r = m.restoreSubtree(*it); !r)
            return r;
    for (const auto& [before, after] : m_cleanedTargets)
        if (auto r = m.replaceCue(before); !r)
            return r;
    m_removed.clear();
    m_cleanedTargets.clear();
    return {};
}

// ---- Déplacement ----

MoveCueCommand::MoveCueCommand(CueId id, ContainerRef parent, int index) : m_id(id), m_parent(parent), m_index(index) {}

QString MoveCueCommand::text() const { return QStringLiteral("Déplacer la cue"); }

Result<void> MoveCueCommand::apply(ModelMutator& m)
{
    const auto from = m.project().locationOf(m_id);
    if (!from)
        return Error{ErrorCode::NotFound, QStringLiteral("Cue à déplacer introuvable.")};
    if (auto r = m.moveCue(m_id, m_parent, m_index); !r)
        return r;
    m_from = from;
    return {};
}

Result<void> MoveCueCommand::revert(ModelMutator& m)
{
    if (!m_from)
        return Error{ErrorCode::InvalidState, QStringLiteral("Déplacement jamais appliqué.")};
    return m.moveCue(m_id, m_from->parent, m_from->index);
}

// ---- Édition ----

EditCueCommand::EditCueCommand(Cue before, Cue after, QString text, QString mergeKey)
    : m_before(std::move(before)), m_after(std::move(after)), m_text(std::move(text)), m_mergeKey(std::move(mergeKey))
{
}

Result<void> EditCueCommand::apply(ModelMutator& m) { return m.replaceCue(m_after); }
Result<void> EditCueCommand::revert(ModelMutator& m) { return m.replaceCue(m_before); }

bool EditCueCommand::mergeWith(const ICommand& next)
{
    const auto* o = dynamic_cast<const EditCueCommand*>(&next);
    if (!o || m_mergeKey.isEmpty() || o->m_mergeKey != m_mergeKey || o->m_after.id() != m_after.id())
        return false;
    m_after = o->m_after;
    return true;
}

RenameProjectCommand::RenameProjectCommand(QString before, QString after)
    : m_before(std::move(before)), m_after(std::move(after))
{
}

Result<void> RenameProjectCommand::apply(ModelMutator& m)
{
    m.setProjectName(m_after);
    return {};
}

Result<void> RenameProjectCommand::revert(ModelMutator& m)
{
    m.setProjectName(m_before);
    return {};
}

// ---- Fabriques ----

namespace edit {

CommandResult cue(const Project& p, CueId id, const QString& text, const std::function<Result<void>(Cue&)>& modify,
                  const QString& mergeKey)
{
    const Cue* current = p.findCue(id);
    if (!current)
        return Error{ErrorCode::NotFound, QStringLiteral("Cue introuvable.")};
    Cue after = *current;
    if (auto r = modify(after); !r)
        return r.error();
    return std::unique_ptr<ICommand>(std::make_unique<EditCueCommand>(*current, std::move(after), text, mergeKey));
}

namespace {
Error negativeDuration() { return Error{ErrorCode::InvalidArgument, QStringLiteral("Une durée ne peut pas être négative.")}; }

template <typename P>
Result<P*> paramsOf(Cue& c, const QString& expected)
{
    P* params = c.paramsAs<P>();
    if (!params)
        return Error{ErrorCode::InvalidArgument,
                     QStringLiteral("Cette propriété n'existe que pour les cues de type « %1 ».").arg(expected)};
    return params;
}
} // namespace

CommandResult number(const Project& p, CueId id, const QString& text)
{
    auto parsed = CueNumber::parse(text);
    if (!parsed)
        return parsed.error();
    return cue(p, id, QStringLiteral("Modifier le numéro"), [&](Cue& c) -> Result<void> {
        c.number = parsed.value();
        return {};
    });
}

CommandResult name(const Project& p, CueId id, const QString& value)
{
    return cue(p, id, QStringLiteral("Renommer la cue"), [&](Cue& c) -> Result<void> { c.name = value; return {}; },
               QStringLiteral("name"));
}

CommandResult notes(const Project& p, CueId id, const QString& value)
{
    return cue(p, id, QStringLiteral("Modifier les notes"), [&](Cue& c) -> Result<void> { c.notes = value; return {}; },
               QStringLiteral("notes"));
}

CommandResult description(const Project& p, CueId id, const QString& value)
{
    return cue(p, id, QStringLiteral("Modifier la description"),
               [&](Cue& c) -> Result<void> { c.description = value; return {}; }, QStringLiteral("description"));
}

CommandResult color(const Project& p, CueId id, CueColor value)
{
    return cue(p, id, QStringLiteral("Modifier la couleur"), [&](Cue& c) -> Result<void> { c.color = value; return {}; });
}

CommandResult enabled(const Project& p, CueId id, bool value)
{
    return cue(p, id, value ? QStringLiteral("Activer la cue") : QStringLiteral("Désactiver la cue"),
               [&](Cue& c) -> Result<void> { c.enabled = value; return {}; });
}

CommandResult preWait(const Project& p, CueId id, Duration d)
{
    if (d < Duration(0))
        return negativeDuration();
    return cue(p, id, QStringLiteral("Modifier la pré-attente"), [&](Cue& c) -> Result<void> { c.preWait = d; return {}; });
}

CommandResult postWait(const Project& p, CueId id, Duration d)
{
    if (d < Duration(0))
        return negativeDuration();
    return cue(p, id, QStringLiteral("Modifier la post-attente"), [&](Cue& c) -> Result<void> { c.postWait = d; return {}; });
}

CommandResult continueMode(const Project& p, CueId id, ContinueMode mode)
{
    return cue(p, id, QStringLiteral("Modifier l'enchaînement"),
               [&](Cue& c) -> Result<void> { c.continueMode = mode; return {}; });
}

CommandResult targets(const Project& p, CueId id, std::vector<CueId> value)
{
    for (const CueId& t : value)
        if (!p.findCue(t))
            return Error{ErrorCode::InvalidArgument, QStringLiteral("La cible désignée n'existe pas.")};
    return cue(p, id, QStringLiteral("Modifier les cibles"), [&](Cue& c) -> Result<void> {
        const ICueType* type = p.types().find(c.type());
        if (!type || !type->usesTargets())
            return Error{ErrorCode::InvalidArgument, QStringLiteral("Ce type de cue n'utilise pas de cible.")};
        c.targets = value;
        return {};
    });
}

CommandResult waitDuration(const Project& p, CueId id, Duration d)
{
    if (d < Duration(0))
        return negativeDuration();
    return cue(p, id, QStringLiteral("Modifier la durée d'attente"), [&](Cue& c) -> Result<void> {
        auto params = paramsOf<WaitParams>(c, QStringLiteral("Attente"));
        if (!params)
            return params.error();
        params.value()->duration = d;
        return {};
    });
}

CommandResult audio(const Project& p, CueId id, const QString& text, const std::function<void(AudioParams&)>& modify)
{
    return cue(p, id, text, [&](Cue& c) -> Result<void> {
        auto params = paramsOf<AudioParams>(c, QStringLiteral("Audio"));
        if (!params)
            return params.error();
        modify(*params.value());
        return {};
    });
}

QString nameFromMediaFile(const QString& path)
{
    return path.isEmpty() ? QString() : QFileInfo(path).completeBaseName();
}

CommandResult audioFile(const Project& p, CueId id, const QString& path)
{
    return cue(p, id, QStringLiteral("Choisir le fichier audio"), [&](Cue& c) -> Result<void> {
        auto params = paramsOf<AudioParams>(c, QStringLiteral("Audio"));
        if (!params)
            return params.error();
        if (c.name.isEmpty() || c.name == nameFromMediaFile(mediaPath(c)))
            c.name = nameFromMediaFile(path);
        if (path.isEmpty())
            c.media.reset();
        else
            c.media = MediaRef{path, std::nullopt, std::nullopt};
        return {};
    });
}

namespace {
Error invertedRegion()
{
    return Error{ErrorCode::InvalidArgument, QStringLiteral("La fin de la zone doit être après son début : rien n'a été modifié.")};
}
} // namespace

CommandResult audioRegionStart(const Project& p, CueId id, Duration start)
{
    if (start < Duration(0))
        return negativeDuration();
    return cue(p, id, QStringLiteral("Modifier le début de la zone"), [&](Cue& c) -> Result<void> {
        auto params = paramsOf<AudioParams>(c, QStringLiteral("Audio"));
        if (!params)
            return params.error();
        if (params.value()->out && *params.value()->out <= start)
            return invertedRegion();
        params.value()->in = start;
        return {};
    });
}

CommandResult audioRegionEnd(const Project& p, CueId id, std::optional<Duration> end)
{
    if (end && *end < Duration(0))
        return negativeDuration();
    return cue(p, id, QStringLiteral("Modifier la fin de la zone"), [&](Cue& c) -> Result<void> {
        auto params = paramsOf<AudioParams>(c, QStringLiteral("Audio"));
        if (!params)
            return params.error();
        if (end && *end <= params.value()->in)
            return invertedRegion();
        params.value()->out = end;
        return {};
    });
}

CommandResult groupMode(const Project& p, CueId id, GroupMode mode)
{
    return cue(p, id, QStringLiteral("Modifier le mode du groupe"), [&](Cue& c) -> Result<void> {
        auto params = paramsOf<GroupParams>(c, QStringLiteral("Groupe"));
        if (!params)
            return params.error();
        params.value()->mode = mode;
        return {};
    });
}

CommandResult groupLoop(const Project& p, CueId id, LoopConfig loop)
{
    if (loop.count < 0)
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Nombre de boucles invalide (0 = infini).")};
    return cue(p, id, QStringLiteral("Modifier les boucles du groupe"), [&](Cue& c) -> Result<void> {
        auto params = paramsOf<GroupParams>(c, QStringLiteral("Groupe"));
        if (!params)
            return params.error();
        params.value()->loop = loop;
        return {};
    });
}

} // namespace edit

} // namespace cueba
