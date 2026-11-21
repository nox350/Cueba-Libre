// Programme d'aide pour tst_project (critère C5) : réécrit sans fin un gros projet dans le
// fichier donné, en alternant deux versions. Le test le tue à un instant aléatoire.
#include "model/BuiltinCueTypes.h"
#include "model/ModelMutator.h"
#include "project/ProjectFormat.h"

#include <QCoreApplication>

#include <cstdio>

using namespace cueba;

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    if (argc < 2)
        return 2;
    const QString path = QString::fromLocal8Bit(argv[1]);
    auto types = createBuiltinCueTypeRegistry();

    auto make = [&](const QString& label) {
        ProjectBuilder b(ProjectId::generate(), label, types);
        const CueListId list = CueListId::generate();
        (void)b.addCueList(list, QStringLiteral("L"));
        for (int i = 0; i < 4000; ++i) {
            Cue cue = types->createCue(cuetype::Memo).value();
            cue.name = QStringLiteral("%1 — cue %2 avec un nom assez long pour grossir le fichier").arg(label).arg(i);
            cue.notes = QString(200, QLatin1Char('x'));
            (void)b.addCue(std::move(cue), ContainerRef::list(list));
        }
        return serializeProject(std::move(b).build(), {});
    };
    const QByteArray versions[2] = {make(QStringLiteral("A")), make(QStringLiteral("B"))};

    std::fputs("ready\n", stdout);
    std::fflush(stdout);
    for (unsigned i = 0;; ++i) {
        if (!writeFileAtomically(path, versions[i % 2]).ok())
            return 1;
    }
}
