#include "commands/OutputCommands.h"

#include "commands/CueCommands.h"
#include "model/Fragment.h"

#include <QStringList>

#include <algorithm>
#include <map>

namespace cueba {

namespace {

Error invalid(const QString& message) { return Error{ErrorCode::InvalidArgument, message}; }

// Cues dont la matrice va au-delà de « channels » canaux de la sortie « id ».
QStringList cuesRoutingBeyond(const Project& p, AudioOutputDefId id, int channels)
{
    QStringList labels;
    p.forEachCue([&](const Cue& c, int) {
        const auto* a = c.paramsAs<AudioParams>();
        if (a && a->output == id && !audioRoutingProblem(a->routing, channels).isEmpty())
            labels << cueLabel(c);
    });
    return labels;
}

} // namespace

std::vector<CueId> cuesUsingAudioOutput(const Project& p, AudioOutputDefId id)
{
    std::vector<CueId> ids;
    p.forEachCue([&](const Cue& c, int) {
        const auto used = audioOutputsUsedBy(c, p.types());
        if (std::find(used.begin(), used.end(), id) != used.end())
            ids.push_back(c.id());
    });
    return ids;
}

// ---- Ajout ----

AddAudioOutputCommand::AddAudioOutputCommand(AudioOutputDef output, int index) : m_output(std::move(output)), m_index(index) {}

Result<void> AddAudioOutputCommand::apply(ModelMutator& m)
{
    if (auto r = m.insertAudioOutput(m_output, m_index); !r)
        return r;
    if (m_index < 0)
        m_index = static_cast<int>(m.project().audioOutputs().size()) - 1;
    return {};
}

Result<void> AddAudioOutputCommand::revert(ModelMutator& m)
{
    if (auto r = m.removeAudioOutput(m_output.id); !r)
        return r.error();
    return {};
}

// ---- Nom et canaux ----

EditAudioOutputCommand::EditAudioOutputCommand(AudioOutputDef before, AudioOutputDef after, QString text)
    : m_before(std::move(before)), m_after(std::move(after)), m_text(std::move(text))
{
}

Result<void> EditAudioOutputCommand::apply(ModelMutator& m)
{
    if (m_after.channels < m_before.channels)
        if (const QStringList cues = cuesRoutingBeyond(m.project(), m_after.id, m_after.channels); !cues.isEmpty())
            return invalid(QStringLiteral("« %1 » ne peut pas passer à %2 canal(aux) : la matrice de ces cues utilise un canal "
                                          "au-delà : %3. Modifiez d'abord leur routage.")
                               .arg(m_before.name)
                               .arg(m_after.channels)
                               .arg(cues.join(QStringLiteral(", "))));
    return m.replaceAudioOutput(m_after);
}

Result<void> EditAudioOutputCommand::revert(ModelMutator& m) { return m.replaceAudioOutput(m_before); }

// ---- Suppression ----

RemoveAudioOutputCommand::RemoveAudioOutputCommand(AudioOutputDefId id, std::optional<AudioOutputDefId> replacement)
    : m_id(id), m_replacement(replacement)
{
}

Result<void> RemoveAudioOutputCommand::apply(ModelMutator& m)
{
    const Project& p = m.project();
    const AudioOutputDef* output = p.findAudioOutput(m_id);
    if (!output)
        return Error{ErrorCode::NotFound, QStringLiteral("Sortie audio introuvable.")};
    m_text = QStringLiteral("Supprimer la sortie audio « %1 »").arg(output->name);
    const std::vector<CueId> users = cuesUsingAudioOutput(p, m_id);
    const AudioOutputDef* replacement = m_replacement ? p.findAudioOutput(*m_replacement) : nullptr;
    if (!users.empty()) {
        if (!m_replacement)
            return invalid(QStringLiteral("La sortie « %1 » est utilisée par %2 cue(s) : choisissez la sortie vers laquelle les "
                                          "diriger.")
                               .arg(output->name)
                               .arg(users.size()));
        if (!replacement || *m_replacement == m_id)
            return invalid(QStringLiteral("Sortie de remplacement introuvable ou identique à celle supprimée."));
        if (const QStringList cues = cuesRoutingBeyond(p, m_id, replacement->channels); !cues.isEmpty())
            return invalid(QStringLiteral("« %1 » n'a que %2 canal(aux) : la matrice de ces cues va au-delà : %3. Modifiez "
                                          "d'abord leur routage.")
                               .arg(replacement->name)
                               .arg(replacement->channels)
                               .arg(cues.join(QStringLiteral(", "))));
    }
    // Tout est vérifié : les cues d'abord, puis la sortie.
    const std::map<AudioOutputDefId, AudioOutputDefId> map{{m_id, m_replacement.value_or(AudioOutputDefId{})}};
    m_retargeted.clear();
    for (const CueId& id : users) {
        const Cue& before = *p.findCue(id);
        Cue after = before;
        p.types().find(after.type())->remapAudioOutputs(after.params(), map);
        m_retargeted.emplace_back(before, after);
    }
    for (size_t k = 0; k < m_retargeted.size(); ++k)
        if (auto r = m.replaceCue(m_retargeted[k].second); !r) {
            for (size_t j = 0; j < k; ++j)
                (void)m.replaceCue(m_retargeted[j].first);
            return r;
        }
    m_removed = *output; // copie avant le retrait
    auto index = m.removeAudioOutput(m_id);
    if (!index) {
        for (const auto& [before, after] : m_retargeted)
            (void)m.replaceCue(before);
        return index.error();
    }
    m_index = index.value();
    return {};
}

Result<void> RemoveAudioOutputCommand::revert(ModelMutator& m)
{
    if (!m_removed)
        return Error{ErrorCode::InvalidState, QStringLiteral("Rien à rétablir.")};
    if (auto r = m.insertAudioOutput(*m_removed, m_index); !r)
        return r;
    for (const auto& [before, after] : m_retargeted)
        if (auto r = m.replaceCue(before); !r)
            return r;
    return {};
}

// ---- Fabriques ----

namespace edit {

CommandResult addAudioOutput(const Project& p, const QString& name, int channels)
{
    const AudioOutputDef def{AudioOutputDefId::generate(), name.trimmed(), channels};
    if (def.name.isEmpty())
        return invalid(QStringLiteral("Une sortie audio doit avoir un nom."));
    if (const AudioOutputDef* same = p.findAudioOutputByName(def.name))
        return Error{ErrorCode::AlreadyExists, QStringLiteral("Une sortie audio s'appelle déjà « %1 ».").arg(same->name)};
    if (channels < 1 || channels > kMaxAudioChannels)
        return invalid(QStringLiteral("Une sortie audio a de 1 à %1 canaux.").arg(kMaxAudioChannels));
    return std::unique_ptr<ICommand>(std::make_unique<AddAudioOutputCommand>(def));
}

CommandResult renameAudioOutput(const Project& p, AudioOutputDefId id, const QString& name)
{
    const AudioOutputDef* current = p.findAudioOutput(id);
    if (!current)
        return Error{ErrorCode::NotFound, QStringLiteral("Sortie audio introuvable.")};
    AudioOutputDef after = *current;
    after.name = name.trimmed();
    if (after.name.isEmpty())
        return invalid(QStringLiteral("Une sortie audio doit avoir un nom."));
    if (const AudioOutputDef* same = p.findAudioOutputByName(after.name); same && same->id != id)
        return Error{ErrorCode::AlreadyExists, QStringLiteral("Une sortie audio s'appelle déjà « %1 ».").arg(same->name)};
    if (after == *current)
        return invalid(QStringLiteral("Le nom n'a pas changé."));
    return std::unique_ptr<ICommand>(std::make_unique<EditAudioOutputCommand>(
        *current, after, QStringLiteral("Renommer la sortie audio « %1 »").arg(current->name)));
}

CommandResult audioOutputChannels(const Project& p, AudioOutputDefId id, int channels)
{
    const AudioOutputDef* current = p.findAudioOutput(id);
    if (!current)
        return Error{ErrorCode::NotFound, QStringLiteral("Sortie audio introuvable.")};
    if (channels < 1 || channels > kMaxAudioChannels)
        return invalid(QStringLiteral("Une sortie audio a de 1 à %1 canaux.").arg(kMaxAudioChannels));
    if (channels == current->channels)
        return invalid(QStringLiteral("Le nombre de canaux n'a pas changé."));
    AudioOutputDef after = *current;
    after.channels = channels;
    return std::unique_ptr<ICommand>(std::make_unique<EditAudioOutputCommand>(
        *current, after, QStringLiteral("Canaux de la sortie audio « %1 »").arg(current->name)));
}

CommandResult removeAudioOutput(const Project& p, AudioOutputDefId id, std::optional<AudioOutputDefId> replacement)
{
    if (!p.findAudioOutput(id))
        return Error{ErrorCode::NotFound, QStringLiteral("Sortie audio introuvable.")};
    return std::unique_ptr<ICommand>(std::make_unique<RemoveAudioOutputCommand>(id, replacement));
}

CommandResult audioOutput(const Project& p, CueId id, AudioOutputDefId output)
{
    const AudioOutputDef* def = p.findAudioOutput(output);
    if (!def)
        return Error{ErrorCode::NotFound, QStringLiteral("Cette sortie audio n'existe pas dans le projet.")};
    return cue(p, id, QStringLiteral("Choisir la sortie audio"), [&](Cue& c) -> Result<void> {
        auto* params = c.paramsAs<AudioParams>();
        if (!params)
            return invalid(QStringLiteral("La cue « %1 » n'est pas une cue Audio.").arg(cueLabel(c)));
        if (const QString problem = audioRoutingProblem(params->routing, def->channels); !problem.isEmpty())
            return invalid(QStringLiteral("La matrice de la cue ne tient pas dans « %1 » (%2 canal(aux)) : %3")
                               .arg(def->name)
                               .arg(def->channels)
                               .arg(problem));
        params->output = output;
        return {};
    });
}

CommandResult audioRouting(const Project& p, CueId id, std::vector<AudioRoute> routing)
{
    return cue(p, id, QStringLiteral("Modifier le routage"), [&](Cue& c) -> Result<void> {
        auto* params = c.paramsAs<AudioParams>();
        if (!params)
            return invalid(QStringLiteral("La cue « %1 » n'est pas une cue Audio.").arg(cueLabel(c)));
        const AudioOutputDef* def = p.findAudioOutput(params->output);
        if (!def)
            return invalid(QStringLiteral("Choisissez d'abord une sortie audio pour la cue « %1 ».").arg(cueLabel(c)));
        if (const QString problem = audioRoutingProblem(routing, def->channels); !problem.isEmpty())
            return invalid(QStringLiteral("Routage refusé : %1").arg(problem));
        params->routing = std::move(routing);
        return {};
    });
}

} // namespace edit

} // namespace cueba
