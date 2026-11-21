#pragma once

#include "model/BuiltinCueTypes.h"
#include "model/ModelMutator.h"

#include <QtTest>

namespace cueba::test {

inline Cue makeCue(const CueTypeRegistry& types, const CueTypeId& type, const QString& number = {},
                   const QString& name = {})
{
    auto r = types.createCue(type);
    if (!r.ok())
        qFatal("makeCue : %s", qPrintable(r.error().message));
    Cue cue = std::move(r).value();
    auto n = CueNumber::parse(number);
    if (!n.ok())
        qFatal("makeCue : %s", qPrintable(n.error().message));
    cue.number = n.value();
    cue.name = name;
    return cue;
}

// Ajoute une cue via le builder et échoue le test (abort) si l'ajout est refusé.
inline CueId addCue(ProjectBuilder& b, Cue cue, const ContainerRef& parent)
{
    const CueId id = cue.id();
    auto r = b.addCue(std::move(cue), parent);
    if (!r.ok())
        qFatal("addCue : %s", qPrintable(r.error().message));
    return id;
}

inline ContainerRef firstList(const Project& p) { return ContainerRef::list(p.cueLists().front().id); }

} // namespace cueba::test
