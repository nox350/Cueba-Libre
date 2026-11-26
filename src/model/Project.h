#pragma once

#include "core/Id.h"
#include "model/AudioOutput.h"
#include "model/Cue.h"
#include "model/CueType.h"

#include <QString>

#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace cueba {

struct CueList {
    CueListId id;
    QString name;
    std::vector<CueId> children; // ordre d'affichage et d'exécution
    friend bool operator==(const CueList&, const CueList&) = default;
};

// Conteneur d'une cue : la racine d'une liste, ou un groupe.
class ContainerRef {
public:
    static ContainerRef list(CueListId id) { return ContainerRef(id, {}); }
    static ContainerRef group(CueId id) { return ContainerRef({}, id); }
    bool isList() const { return m_group.isNull(); }
    CueListId listId() const { return m_list; }
    CueId groupId() const { return m_group; }
    friend bool operator==(const ContainerRef&, const ContainerRef&) = default;

private:
    ContainerRef(CueListId l, CueId g) : m_list(l), m_group(g) {}
    CueListId m_list;
    CueId m_group;
};

struct Location {
    ContainerRef parent;
    int index;
    friend bool operator==(const Location&, const Location&) = default;
};

// Projet de spectacle. L'API publique est entièrement en lecture : toute modification passe
// par ModelMutator, que seuls CommandDispatcher et ProjectBuilder peuvent construire.
class Project {
public:
    Project(const Project&) = default;
    Project(Project&&) noexcept = default;
    Project& operator=(const Project&) = delete;
    Project& operator=(Project&&) = delete;

    ProjectId id() const { return m_id; }
    const QString& name() const { return m_name; }
    const CueTypeRegistry& types() const { return *m_types; }
    const std::shared_ptr<const CueTypeRegistry>& typesPtr() const { return m_types; }

    const std::vector<CueList>& cueLists() const { return m_lists; }
    const CueList* findList(CueListId id) const;
    const Cue* findCue(CueId id) const;
    const Cue* findByNumber(const CueNumber& number) const; // selon la clé d'unicité
    size_t cueCount() const { return m_cues.size(); }

    // Enfants d'un conteneur, ou nullptr si le conteneur n'existe pas ou n'en est pas un.
    const std::vector<CueId>* childrenOf(const ContainerRef& container) const;
    std::optional<Location> locationOf(CueId id) const;
    CueListId listOf(CueId id) const;
    // Vrai si « ancestor » est « cue » ou l'un de ses ancêtres.
    bool isAncestorOrSelf(CueId ancestor, CueId cue) const;
    // Vrai si le conteneur accepte des enfants (liste, groupe, ou type inconnu).
    bool canContainChildren(const ContainerRef& container) const;

    // Sorties audio logiques, dans l'ordre d'affichage. La première est celle des cues neuves.
    const std::vector<AudioOutputDef>& audioOutputs() const { return m_audioOutputs; }
    const AudioOutputDef* findAudioOutput(AudioOutputDefId id) const;
    const AudioOutputDef* findAudioOutputByName(const QString& name) const; // majuscules et minuscules confondues

    // Parcours en profondeur (préordre) de toutes les listes, dans l'ordre d'affichage.
    void forEachCue(const std::function<void(const Cue&, int depth)>& fn) const;

    friend bool operator==(const Project& a, const Project& b);

private:
    friend class ModelMutator;
    friend class ProjectBuilder;
    Project(ProjectId id, QString name, std::shared_ptr<const CueTypeRegistry> types);

    ProjectId m_id;
    QString m_name;
    std::shared_ptr<const CueTypeRegistry> m_types;
    std::vector<CueList> m_lists;
    std::vector<AudioOutputDef> m_audioOutputs;
    std::unordered_map<CueId, Cue> m_cues;
    std::unordered_map<CueId, ContainerRef> m_parent;
    std::unordered_map<QString, CueId> m_numberIndex; // clé d'unicité → cue
};

} // namespace cueba
