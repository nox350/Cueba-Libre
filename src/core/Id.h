#pragma once

#include <QHash>
#include <QString>
#include <QStringView>
#include <QUuid>

#include <cstddef>
#include <functional>

namespace cueba {

// Identifiant interne fort basé sur un UUID v4. Le paramètre Tag empêche de confondre
// un identifiant de cue avec un identifiant de liste ou de projet.
template <typename Tag>
class Id {
public:
    Id() = default; // identifiant nul

    static Id generate() { return Id(QUuid::createUuid()); }

    // Renvoie un identifiant nul si le texte n'est pas un UUID valide.
    static Id fromString(QStringView text) { return Id(QUuid::fromString(text)); }

    bool isNull() const { return m_uuid.isNull(); }
    QString toString() const { return m_uuid.toString(QUuid::WithoutBraces); }
    const QUuid& uuid() const { return m_uuid; }

    friend bool operator==(const Id&, const Id&) = default;
    friend bool operator<(const Id& a, const Id& b) { return a.m_uuid < b.m_uuid; }
    friend size_t qHash(const Id& id, size_t seed = 0) { return qHash(id.m_uuid, seed); }

private:
    explicit Id(const QUuid& uuid) : m_uuid(uuid) {}
    QUuid m_uuid;
};

struct CueIdTag {};
struct CueListIdTag {};
struct ProjectIdTag {};
struct AudioOutputDefIdTag {};

using CueId = Id<CueIdTag>;
using CueListId = Id<CueListIdTag>;
using ProjectId = Id<ProjectIdTag>;
using AudioOutputDefId = Id<AudioOutputDefIdTag>; // sortie audio logique du projet (phase 3, étape 6c)

} // namespace cueba

template <typename Tag>
struct std::hash<cueba::Id<Tag>> {
    size_t operator()(const cueba::Id<Tag>& id) const noexcept { return qHash(id); }
};
