#pragma once

#include "support/ModelHelpers.h"

namespace cueba::test {

// Projet réaliste de « count » cues (arrondi au multiple de 10 inférieur) pour les mesures : des
// groupes de 9 cues (Mémo, Attente, Démarrer) avec nom et notes, sur une liste.
inline Project makeLargeProject(std::shared_ptr<const CueTypeRegistry> types, int count = 5000)
{
    ProjectBuilder b(ProjectId::generate(), QStringLiteral("Grand projet"), types);
    const CueListId list = CueListId::generate();
    if (!b.addCueList(list, QStringLiteral("Liste principale")).ok())
        qFatal("liste");
    const QString notes = QStringLiteral("Top lumière au noir, attendre le comédien côté jardin avant de lancer.");
    for (int g = 0; g < count / 10; ++g) {
        const QString base = QString::number(g + 1);
        const CueId group = addCue(b, makeCue(*types, cuetype::Group, base, QStringLiteral("Scène %1").arg(base)),
                                   ContainerRef::list(list));
        CueId previous;
        for (int i = 0; i < 9; ++i) {
            const CueTypeId type = i % 3 == 0 ? cuetype::Memo : i % 3 == 1 ? cuetype::Wait : cuetype::Start;
            Cue c = makeCue(*types, type, QStringLiteral("%1.%2").arg(base).arg(i + 1),
                            QStringLiteral("Cue %1.%2 — réglage").arg(base).arg(i + 1));
            c.notes = notes;
            if (type == cuetype::Start)
                c.targets = {previous};
            previous = addCue(b, std::move(c), ContainerRef::group(group));
        }
    }
    return std::move(b).build();
}

} // namespace cueba::test
