#include "model/CueType.h"

namespace cueba {

Result<void> CueTypeRegistry::add(std::unique_ptr<ICueType> type)
{
    if (!type || type->id().isEmpty())
        return Error{ErrorCode::InvalidArgument, QStringLiteral("Type de cue sans identifiant.")};
    if (find(type->id()))
        return Error{ErrorCode::AlreadyExists,
                     QStringLiteral("Le type de cue « %1 » est déjà enregistré.").arg(type->id())};
    m_types.push_back(std::move(type));
    return {};
}

const ICueType* CueTypeRegistry::find(const CueTypeId& id) const
{
    for (const auto& t : m_types)
        if (t->id() == id)
            return t.get();
    return nullptr;
}

std::vector<const ICueType*> CueTypeRegistry::types() const
{
    std::vector<const ICueType*> out;
    for (const auto& t : m_types)
        out.push_back(t.get());
    return out;
}

const ICueType* CueTypeRegistry::typeForFile(const QString& path) const
{
    for (const auto& t : m_types)
        if (t->acceptsMediaFile(path))
            return t.get();
    return nullptr;
}

Result<Cue> CueTypeRegistry::createCue(const CueTypeId& id) const
{
    const ICueType* type = find(id);
    if (!type)
        return Error{ErrorCode::NotFound, QStringLiteral("Type de cue inconnu : « %1 ».").arg(id)};
    return Cue(CueId::generate(), id, type->createParams());
}

} // namespace cueba
