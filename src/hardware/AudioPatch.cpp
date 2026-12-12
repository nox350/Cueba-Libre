#include "hardware/AudioPatch.h"

#include <algorithm>

namespace cueba {

namespace {

const AudioDeviceInfo* findDevice(const std::vector<AudioDeviceInfo>& devices, const QString& id)
{
    for (const AudioDeviceInfo& d : devices)
        if (d.persistentId == id)
            return &d;
    return nullptr;
}

std::optional<AudioPatchPoint> legacyPoint(const Preferences& prefs, const AudioOutputDef& output)
{
    for (const auto& [name, device] : prefs.legacyAudioOutputs)
        if (!device.isEmpty() && name.trimmed().compare(output.name, Qt::CaseInsensitive) == 0)
            return AudioPatchPoint{device, 1, output.name};
    return std::nullopt;
}

} // namespace

QString OutputPatchStatus::describe() const
{
    const QString device = deviceName.isEmpty() && point ? point->device : deviceName;
    const QString channelsText = point ? (channels == 1 ? QStringLiteral("canal %1").arg(point->firstChannel)
                                                        : QStringLiteral("canaux %1 à %2").arg(point->firstChannel).arg(point->firstChannel + channels - 1))
                                       : QString();
    switch (state) {
    case OutputPatchState::Patched:
        return QStringLiteral("« %1 » → %2, %3").arg(outputName, device, channelsText);
    case OutputPatchState::DeviceAbsent:
        return QStringLiteral("« %1 » → %2 : périphérique absent (ses cues échouent ; il sera rouvert à son retour)")
            .arg(outputName, device);
    case OutputPatchState::NotEnoughChannels:
        return QStringLiteral("« %1 » → %2 : le périphérique n'a pas les %3 : sortie inutilisable")
            .arg(outputName, device, channelsText);
    case OutputPatchState::Unpatched:
        return QStringLiteral("« %1 » : non reliée sur cette machine").arg(outputName);
    }
    return {};
}

QStringList PatchResolution::unusableNames() const
{
    QStringList names;
    for (const OutputPatchStatus& s : outputs)
        if (s.state == OutputPatchState::Unpatched || s.state == OutputPatchState::NotEnoughChannels)
            names << s.outputName;
    return names;
}

PatchResolution resolveAudioPatch(const Project& project, const Preferences& prefs, bool legacyAllowed,
                                  const std::vector<AudioDeviceInfo>& devices)
{
    PatchResolution r;
    const auto own = prefs.audioPatch.find(project.id().toString());
    for (const AudioOutputDef& output : project.audioOutputs()) {
        OutputPatchStatus s;
        s.output = output.id;
        s.outputName = output.name;
        s.channels = output.channels;
        if (own != prefs.audioPatch.end())
            if (const auto it = own->second.outputs.find(output.id.toString()); it != own->second.outputs.end())
                s.point = it->second;
        if (!s.point && legacyAllowed) {
            s.point = legacyPoint(prefs, output);
            s.fromLegacy = s.point.has_value();
        }
        if (!s.point) {
            s.state = OutputPatchState::Unpatched;
        } else {
            const AudioDeviceInfo* device = findDevice(devices, s.point->device);
            s.deviceName = device && !device->name.isEmpty() ? device->name : s.point->deviceName; // absent : dernier nom connu
            if (!device || !device->connected)
                s.state = OutputPatchState::DeviceAbsent; // transmise : le moteur la rouvrira à son retour
            else if (s.point->firstChannel < 1 || s.point->firstChannel - 1 + output.channels > device->maxOutputChannels)
                s.state = OutputPatchState::NotEnoughChannels;
            else
                s.state = OutputPatchState::Patched;
            if (s.state != OutputPatchState::NotEnoughChannels && s.point->firstChannel >= 1)
                r.engine.push_back({AudioOutputId{output.id.toString()}, s.point->device, s.point->firstChannel - 1, output.channels, s.deviceName});
        }
        r.outputs.push_back(std::move(s));
    }
    return r;
}

std::vector<PatchProposal> audioPatchProposals(const Project& project, const Preferences& prefs,
                                               const std::vector<AudioDeviceInfo>& devices)
{
    std::vector<PatchProposal> proposals;
    const QString self = project.id().toString();
    const auto own = prefs.audioPatch.find(self);
    for (const AudioOutputDef& output : project.audioOutputs()) {
        if (own != prefs.audioPatch.end())
            if (const auto it = own->second.outputs.find(output.id.toString()); it != own->second.outputs.end()) {
                // Reliée : une proposition seulement si son périphérique est absent (K31).
                const AudioPatchPoint& was = it->second;
                const AudioDeviceInfo* current = findDevice(devices, was.device);
                if (devices.empty() || (current && current->connected))
                    continue;
                const auto fits = [&](const AudioDeviceInfo& d) {
                    return d.connected && d.persistentId != was.device && was.firstChannel >= 1
                           && was.firstChannel - 1 + output.channels <= d.maxOutputChannels;
                };
                const auto make = [&](const AudioDeviceInfo& d, PatchProposal::Reason reason, QString warning) {
                    AudioPatchPoint point{d.persistentId, was.firstChannel, output.name, d.name.isEmpty() ? d.persistentId : d.name, d.card};
                    proposals.push_back({output.id, output.name, point, QString(), reason, std::move(warning)});
                };
                const auto sameCard = std::find_if(devices.begin(), devices.end(), [&](const AudioDeviceInfo& d) {
                    return fits(d) && !was.card.isEmpty() && d.card == was.card;
                });
                if (sameCard != devices.end()) {
                    make(*sameCard, PatchProposal::Reason::SameCard, {});
                    continue;
                }
                const auto sameName = std::find_if(devices.begin(), devices.end(), [&](const AudioDeviceInfo& d) {
                    return fits(d) && !was.deviceName.isEmpty() && d.name == was.deviceName;
                });
                if (sameName != devices.end())
                    make(*sameName, PatchProposal::Reason::SameName,
                         QStringLiteral("Autre carte que celle d'origine : vérifiez que c'est le bon appareil avant de relier."));
                continue; // déjà reliée
            }
        for (const auto& [projectId, patch] : prefs.audioPatch) {
            if (projectId == self)
                continue;
            const auto match = std::find_if(patch.outputs.begin(), patch.outputs.end(), [&](const auto& entry) {
                return entry.second.outputName.compare(output.name, Qt::CaseInsensitive) == 0;
            });
            if (match != patch.outputs.end()) {
                AudioPatchPoint point = match->second;
                point.outputName = output.name;
                proposals.push_back({output.id, output.name, point, patch.projectName});
                break; // une proposition par sortie (le premier projet trouvé)
            }
        }
    }
    return proposals;
}

Preferences withLegacyPatchCommitted(const Preferences& prefs, const Project& project)
{
    Preferences next = prefs;
    ProjectAudioPatch& patch = next.audioPatch[project.id().toString()];
    for (const AudioOutputDef& output : project.audioOutputs())
        if (!patch.outputs.count(output.id.toString()))
            if (auto point = legacyPoint(prefs, output))
                patch.outputs.emplace(output.id.toString(), *point);
    if (patch.outputs.empty())
        next.audioPatch.erase(project.id().toString());
    else if (patch.projectName.isEmpty())
        patch.projectName = project.name();
    return next;
}

Preferences withDeviceInfoRemembered(const Preferences& prefs, const std::vector<AudioDeviceInfo>& devices)
{
    Preferences next = prefs;
    for (auto& [projectId, patch] : next.audioPatch)
        for (auto& [outputId, point] : patch.outputs)
            if (const AudioDeviceInfo* d = findDevice(devices, point.device); d && d->connected) {
                if (!d->name.isEmpty())
                    point.deviceName = d->name;
                if (!d->card.isEmpty())
                    point.card = d->card;
            }
    return next;
}

QString PatchProposal::label() const
{
    switch (reason) {
    case Reason::OtherProject: return QStringLiteral("Relier comme dans « %1 »").arg(fromProject);
    case Reason::SameCard: return QStringLiteral("Relier à « %1 » (même carte)").arg(point.deviceName);
    case Reason::SameName: return QStringLiteral("Relier à « %1 » (même nom, autre carte : à vérifier)").arg(point.deviceName);
    }
    return {};
}

Preferences withPatchLabel(const Preferences& prefs, const Project& project, const QString& projectLabel)
{
    Preferences next = prefs;
    if (auto it = next.audioPatch.find(project.id().toString()); it != next.audioPatch.end())
        it->second.projectName = projectLabel.isEmpty() ? project.name() : projectLabel;
    return next;
}

Result<Preferences> AudioPatchManager::withPoint(const Preferences& prefs, const Project& project, AudioOutputDefId output,
                                                 std::optional<AudioPatchPoint> point, const QString& projectLabel) const
{
    if (m_locked && m_locked())
        return Error{ErrorCode::LockedInShowMode,
                     QStringLiteral("Le patch audio ne se modifie pas en Mode Spectacle. Passez en Mode Édition pour le modifier.")};
    const AudioOutputDef* def = project.findAudioOutput(output);
    if (!def)
        return Error{ErrorCode::NotFound, QStringLiteral("Cette sortie audio n'existe pas dans le projet.")};
    Preferences next = prefs;
    const QString key = project.id().toString();
    if (!point) {
        if (auto it = next.audioPatch.find(key); it != next.audioPatch.end()) {
            it->second.outputs.erase(output.toString());
            if (it->second.outputs.empty())
                next.audioPatch.erase(it);
        }
        return next;
    }
    if (point->device.isEmpty())
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Choisissez un périphérique.")};
    if (point->firstChannel < 1)
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Le premier canal commence à 1.")};
    point->outputName = def->name;
    ProjectAudioPatch& patch = next.audioPatch[key];
    patch.projectName = projectLabel.isEmpty() ? project.name() : projectLabel;
    patch.outputs[output.toString()] = *point;
    return next;
}

Result<Preferences> AudioPatchManager::withProposals(const Preferences& prefs, const Project& project,
                                                     const std::vector<PatchProposal>& accepted, const QString& projectLabel) const
{
    Preferences next = prefs;
    for (const PatchProposal& p : accepted) {
        auto r = withPoint(next, project, p.output, p.point, projectLabel);
        if (!r)
            return r.error();
        next = std::move(r).value();
    }
    return next;
}

} // namespace cueba
