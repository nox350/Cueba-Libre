// Regrouper pour l'export (phase 3, étape 7b.1) : plan, copie vérifiée, rapport, contrôles du
// disque de destination, annulation et erreurs sans reste, aucun chemin de la machine écrit.

#include "project/ProjectBundle.h"
#include "project/ProjectFormat.h"
#include "support/ModelHelpers.h"

#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

#include <random>
#include <thread>

#ifdef __linux__
#include <sys/resource.h>
#include <unistd.h>
#endif

using namespace cueba;
using namespace cueba::test;

namespace {

void writeBytes(const QString& path, qint64 size, unsigned seed)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly))
        qFatal("écriture de test impossible : %s", qPrintable(path));
    std::mt19937 gen(seed);
    QByteArray block(64 * 1024, Qt::Uninitialized);
    for (qint64 left = size; left > 0;) {
        for (char& c : block)
            c = static_cast<char>(gen());
        const qint64 n = std::min<qint64>(left, block.size());
        f.write(block.constData(), n);
        left -= n;
    }
}

QByteArray readAll(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// Tous les fichiers d'un dossier, en chemins relatifs triés.
QStringList listTree(const QString& root)
{
    QStringList out;
    QDirIterator it(root, QDir::Files | QDir::Hidden | QDir::System, QDirIterator::Subdirectories);
    while (it.hasNext())
        out << QDir(root).relativeFilePath(it.next());
    out.sort();
    return out;
}

QStringList entriesOf(const QString& dir)
{
    return QDir(dir).entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System, QDir::Name);
}

} // namespace

class TstProjectBundle : public QObject {
    Q_OBJECT
    std::shared_ptr<CueTypeRegistry> types = createBuiltinCueTypeRegistry();

    struct Built {
        std::optional<Project> project;
        std::vector<CueId> ids;
    };

    // Une cue Audio par chemin, dans l'ordre (le même chemin peut revenir).
    Built audioProject(const QStringList& paths, const QString& name = QStringLiteral("Le Songe"))
    {
        ProjectBuilder b(ProjectId::generate(), name, types);
        const CueListId list = CueListId::generate();
        if (!b.addCueList(list, QStringLiteral("L")).ok())
            qFatal("liste");
        Built out;
        int n = 1;
        for (const QString& p : paths) {
            Cue c = makeCue(*types, cuetype::Audio, QString::number(n), QStringLiteral("Cue %1").arg(n));
            ++n;
            c.media = MediaRef{p, std::nullopt, std::nullopt};
            out.ids.push_back(addCue(b, std::move(c), ContainerRef::list(list)));
        }
        out.project.emplace(std::move(b).build());
        return out;
    }

private slots:
    void fileSystemRules()
    {
        const auto fat = FileSystemRules::forType(QStringLiteral("vfat"));
        QCOMPARE(fat.label, QStringLiteral("FAT32"));
        QVERIFY(fat.windowsNames);
        QCOMPARE(fat.maxFileSize, std::optional<qint64>((qint64(4) << 30) - 1));
        const auto exfat = FileSystemRules::forType(QStringLiteral("exfat"));
        QCOMPARE(exfat.label, QStringLiteral("exFAT"));
        QVERIFY(exfat.windowsNames && !exfat.maxFileSize);
        QVERIFY(FileSystemRules::forType(QStringLiteral("fuseblk")).windowsNames);
        const auto ext4 = FileSystemRules::forType(QStringLiteral("ext4"));
        QVERIFY(!ext4.windowsNames && !ext4.maxFileSize && ext4.label.isEmpty());
        QCOMPARE(formatDataSize(1536), QStringLiteral("1,5 ko"));
        QCOMPARE(formatDataSize(qint64(5) << 30), QStringLiteral("5,0 Go"));
    }

    void planSortsByKindAndRenamesHomonyms()
    {
        // Rangement par genre reconnu par le contenu ; dossiers créés seulement quand utiles ; un
        // fichier utilisé par deux cues copié une fois ; homonymes de deux dossiers, et noms qui ne
        // diffèrent que par la casse : « (2) », « (3) » ; noms accentués gardés.
        QTemporaryDir root;
        const QString a = root.filePath(QStringLiteral("Bibliothèque/pluie.wav"));
        const QString b = root.filePath(QStringLiteral("Autre dossier/pluie.wav"));
        const QString c = root.filePath(QStringLiteral("Troisième/PLUIE.wav"));
        const QString film = root.filePath(QStringLiteral("films/entrée.mp4"));
        const QString accent = root.filePath(QStringLiteral("Forêt d'été 01.flac"));
        for (const QString& p : {a, b, c, film, accent})
            writeBytes(p, 1000, 1);
        auto built = audioProject({a, b, a, c, film, accent});
        const std::map<QString, MediaKind> kinds{{a, MediaKind::Audio}, {b, MediaKind::Audio}, {c, MediaKind::Audio},
                                                 {film, MediaKind::Video}, {accent, MediaKind::Audio}};
        const QString dest = root.filePath(QStringLiteral("Export/Le Songe"));
        QVERIFY(QDir().mkpath(root.filePath(QStringLiteral("Export"))));
        const BundlePlan plan = planBundle(*built.project, kinds, {dest, FileSystemRules::forType(QStringLiteral("ext4")), std::nullopt});
        QVERIFY2(plan.blocking.isEmpty(), qPrintable(plan.blocking.join(u'\n')));
        QCOMPARE(plan.projectFile, QStringLiteral("Le Songe.cueba"));
        QCOMPARE(plan.files.size(), size_t(5)); // « a » une seule fois
        QCOMPARE(plan.targets.at(a), QStringLiteral("medias/Sons/pluie.wav"));
        QCOMPARE(plan.targets.at(b), QStringLiteral("medias/Sons/pluie (2).wav"));
        QCOMPARE(plan.targets.at(c), QStringLiteral("medias/Sons/PLUIE (3).wav"));
        QCOMPARE(plan.targets.at(film), QStringLiteral("medias/Vidéos/entrée.mp4"));
        QCOMPARE(plan.targets.at(accent), QStringLiteral("medias/Sons/Forêt d'été 01.flac"));
        QCOMPARE(plan.renamedCount(), 2);
        QCOMPARE(plan.totalBytes, qint64(5000));
        QVERIFY(plan.missing.empty());
    }

    void bundleCopiesVerifiesAndReopensElsewhere()
    {
        // Copie complète, sans perte ; contenu exact du paquet (rien d'autre) ; tous les chemins
        // relatifs ; introuvable signalé et pointant dans le paquet ; projet en mémoire inchangé ;
        // le paquet déplacé ailleurs s'ouvre et retrouve ses médias.
        QTemporaryDir root;
        const QString son = root.filePath(QStringLiteral("sons/Ouverture 1.wav"));
        const QString image = root.filePath(QStringLiteral("images/décor.png"));
        const QString absent = root.filePath(QStringLiteral("sons/orage.wav"));
        writeBytes(son, 3 * 1024 * 1024 + 17, 2); // plusieurs blocs de copie
        writeBytes(image, 4000, 3);
        auto built = audioProject({son, image, absent, absent});
        const QByteArray before = serializeProject(*built.project, {});
        const QString dest = root.filePath(QStringLiteral("Le Songe"));
        const BundlePlan plan = planBundle(*built.project, {{son, MediaKind::Audio}, {image, MediaKind::Image}},
                                           {dest, FileSystemRules::forType(QStringLiteral("ext4")), qint64(1) << 40});
        QVERIFY(plan.blocking.isEmpty());
        QCOMPARE(plan.missing.size(), size_t(1));
        QCOMPARE(plan.missing[0].target, QStringLiteral("medias/Sons/orage.wav")); // genre lu par le type de cue
        QCOMPARE(plan.missing[0].cues, (QStringList{QStringLiteral("3 Cue 3"), QStringLiteral("4 Cue 4")}));

        BundleControl control;
        std::vector<BundleProgress> steps;
        auto r = runBundle(plan, bundleProjectJson(*built.project, plan), control,
                           [&](const BundleProgress& p) { steps.push_back(p); });
        QVERIFY2(r.ok(), r.ok() ? "" : qPrintable(r.error().message));
        QVERIFY(!r.value().cancelled);
        QCOMPARE(r.value().projectPath, dest + QStringLiteral("/Le Songe.cueba"));
        QVERIFY(!steps.empty());
        QCOMPARE(steps.back().done, steps.back().total);
        QCOMPARE(steps.back().total, 2 * plan.totalBytes);

        QCOMPARE(listTree(dest), (QStringList{QStringLiteral("Le Songe.cueba"), QStringLiteral("Rapport de regroupement.txt"),
                                              QStringLiteral("medias/Images/décor.png"), QStringLiteral("medias/Sons/Ouverture 1.wav")}));
        QCOMPARE(readAll(dest + QStringLiteral("/medias/Sons/Ouverture 1.wav")), readAll(son));
        QCOMPARE(readAll(dest + QStringLiteral("/medias/Images/décor.png")), readAll(image));
        QCOMPARE(serializeProject(*built.project, {}), before); // projet en mémoire inchangé
        // Aucun reste du dossier de travail.
        QCOMPARE(entriesOf(root.path()), (QStringList{QStringLiteral("Le Songe"), QStringLiteral("images"), QStringLiteral("sons")}));

        // Chemins tous relatifs dans le fichier.
        const QJsonArray cues = QJsonDocument::fromJson(readAll(r.value().projectPath)).object().value(u"cues").toArray();
        QStringList paths;
        for (const QJsonValue& v : cues) {
            QVERIFY(!v.toObject().value(u"media").toObject().contains(u"absolute"));
            paths << v.toObject().value(u"media").toObject().value(u"path").toString();
        }
        QCOMPARE(paths, (QStringList{QStringLiteral("medias/Sons/Ouverture 1.wav"), QStringLiteral("medias/Images/décor.png"),
                                     QStringLiteral("medias/Sons/orage.wav"), QStringLiteral("medias/Sons/orage.wav")}));

        // Paquet déplacé : les médias suivent.
        const QString moved = root.filePath(QStringLiteral("Tournée/Le Songe"));
        QVERIFY(QDir().mkpath(root.filePath(QStringLiteral("Tournée"))));
        QVERIFY(QDir().rename(dest, moved));
        auto loaded = loadProjectFile(moved + QStringLiteral("/Le Songe.cueba"), types);
        QVERIFY(loaded.ok());
        QCOMPARE(mediaPath(*loaded.value().findCue(built.ids[0])), moved + QStringLiteral("/medias/Sons/Ouverture 1.wav"));
        QVERIFY(QFileInfo::exists(mediaPath(*loaded.value().findCue(built.ids[0]))));
        QCOMPARE(mediaPath(*loaded.value().findCue(built.ids[2])), moved + QStringLiteral("/medias/Sons/orage.wav"));
        QCOMPARE(loaded.value().cueCount(), built.project->cueCount());
    }

    void reportAndBundleHoldNoPathOfThisMachine()
    {
        // Rien de ce qui est écrit dans le paquet ne contient un chemin de la machine (dossier
        // personnel, dossier des sources, dossier parent de la destination).
        QTemporaryDir root;
        const QString a = root.filePath(QStringLiteral("perso/Musique/pluie.wav"));
        const QString b = root.filePath(QStringLiteral("perso/Archives/pluie.wav"));
        const QString gone = root.filePath(QStringLiteral("perso/Disparu/vent.wav"));
        writeBytes(a, 500, 4);
        writeBytes(b, 600, 5);
        auto built = audioProject({a, b, gone});
        const QString dest = root.filePath(QStringLiteral("clé/Le Songe"));
        QVERIFY(QDir().mkpath(root.filePath(QStringLiteral("clé"))));
        const BundlePlan plan = planBundle(*built.project, {}, {dest, {}, std::nullopt});
        BundleControl control;
        auto r = runBundle(plan, bundleProjectJson(*built.project, plan), control);
        QVERIFY(r.ok() && !r.value().cancelled);

        const QString report = QString::fromUtf8(readAll(dest + QStringLiteral("/Rapport de regroupement.txt")));
        QCOMPARE(report, r.value().report);
        QVERIFY(report.contains(QStringLiteral("« pluie.wav » → medias/Sons/pluie (2).wav")));
        QVERIFY(report.contains(QStringLiteral("« vent.wav » (cue 3 Cue 3) : attendu en medias/Sons/vent.wav")));
        QVERIFY(report.contains(QStringLiteral("medias/Sons/pluie.wav")));
        QVERIFY(report.contains(QStringLiteral("Fichiers copiés et vérifiés")));

        for (const QString& file : listTree(dest)) {
            if (!file.endsWith(u".cueba") && !file.endsWith(u".txt"))
                continue;
            const QString text = QString::fromUtf8(readAll(dest + QLatin1Char('/') + file));
            for (const QString& forbidden : {root.path(), QDir::homePath(), QDir::tempPath(), QStringLiteral("perso/")})
                QVERIFY2(!text.contains(forbidden), qPrintable(file + QStringLiteral(" contient ") + forbidden));
        }
    }

    void fatAndExfatAreCheckedBeforeCopying()
    {
        // FAT32 : un fichier de plus de 4 Go bloque, avec un message clair, avant toute copie ;
        // caractères interdits remplacés ; noms réservés ; casse. exFAT : pas de limite de taille.
#ifdef Q_OS_WIN
        QSKIP("Les sources de ce test (« con.wav », « Acte 1: l'orage?.wav ») ne peuvent pas exister sous "
              "Windows : la situation (sources Linux ou macOS vers une clé FAT ou exFAT) y est impossible.");
#endif
        QTemporaryDir root;
        const QString big = root.filePath(QStringLiteral("long.wav"));
        {
            QFile f(big);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QVERIFY(f.resize((qint64(4) << 30) + 1)); // fichier creux : instantané
        }
        const QString odd = root.filePath(QStringLiteral("Acte 1: l'orage?.wav"));
        const QString reserved = root.filePath(QStringLiteral("con.wav"));
        const QString lower = root.filePath(QStringLiteral("x/nuit.wav"));
        const QString upper = root.filePath(QStringLiteral("y/Nuit.wav"));
        for (const QString& p : {odd, reserved, lower, upper})
            writeBytes(p, 100, 6);
        auto built = audioProject({big, odd, reserved, lower, upper});
        const QString dest = root.filePath(QStringLiteral("Le Songe"));

        const BundlePlan fat = planBundle(*built.project, {}, {dest, FileSystemRules::forType(QStringLiteral("vfat")), std::nullopt});
        QCOMPARE(fat.blocking.size(), qsizetype(1));
        QVERIFY(fat.blocking[0].contains(QStringLiteral("« long.wav » fait 4,0 Go : trop gros pour un disque en FAT32")));
        QCOMPARE(fat.targets.at(odd), QStringLiteral("medias/Sons/Acte 1_ l'orage_.wav"));
        QCOMPARE(fat.targets.at(reserved), QStringLiteral("medias/Sons/con_.wav"));
        QCOMPARE(fat.targets.at(upper), QStringLiteral("medias/Sons/Nuit (2).wav"));
        BundleControl control;
        auto refused = runBundle(fat, bundleProjectJson(*built.project, fat), control);
        QVERIFY(!refused.ok());
        QVERIFY(!QFileInfo::exists(dest));
        QCOMPARE(entriesOf(root.path()).size(), qsizetype(5)); // rien de créé

        const BundlePlan exfat = planBundle(*built.project, {}, {dest, FileSystemRules::forType(QStringLiteral("exfat")), std::nullopt});
        QVERIFY(exfat.blocking.isEmpty());
        QCOMPARE(exfat.targets.at(odd), QStringLiteral("medias/Sons/Acte 1_ l'orage_.wav"));
        const auto it = std::find_if(exfat.files.begin(), exfat.files.end(), [&](const BundleFile& f) { return f.source == odd; });
        QCOMPARE(it->renameReason, QStringLiteral("caractères refusés par exFAT"));

        // ext4 : les noms sont gardés.
        const BundlePlan ext4 = planBundle(*built.project, {}, {dest, FileSystemRules::forType(QStringLiteral("ext4")), std::nullopt});
        QCOMPARE(ext4.targets.at(odd), QStringLiteral("medias/Sons/Acte 1: l'orage?.wav"));
        QCOMPARE(ext4.targets.at(reserved), QStringLiteral("medias/Sons/con.wav"));

        // Nom du paquet lui-même refusé par FAT.
        const BundlePlan badName = planBundle(*built.project, {}, {root.filePath(QStringLiteral("Acte 1?")),
                                                                   FileSystemRules::forType(QStringLiteral("exfat")), std::nullopt});
        QVERIFY(badName.blocking.join(u' ').contains(QStringLiteral("n'est pas accepté par le système de fichiers exFAT")));
    }

    void destinationAndSpaceChecks()
    {
        QTemporaryDir root;
        const QString son = root.filePath(QStringLiteral("son.wav"));
        writeBytes(son, 10000, 7);
        auto built = audioProject({son});
        // Dossier non vide : refusé.
        const QString full = root.filePath(QStringLiteral("plein"));
        writeBytes(full + QStringLiteral("/déjà là.txt"), 10, 8);
        QVERIFY(planBundle(*built.project, {}, {full, {}, std::nullopt}).blocking.join(u' ').contains(QStringLiteral("n'est pas vide")));
        // Espace insuffisant : refusé avant la copie.
        const QString dest = root.filePath(QStringLiteral("Le Songe"));
        const auto small = planBundle(*built.project, {}, {dest, {}, qint64(1000)});
        QVERIFY(small.blocking.join(u' ').contains(QStringLiteral("Espace libre insuffisant")));
        // Dossier vide existant : accepté, et devient le paquet.
        QVERIFY(QDir().mkpath(dest));
        const auto plan = planBundle(*built.project, {}, {dest, {}, qint64(1) << 30});
        QVERIFY(plan.blocking.isEmpty());
        BundleControl control;
        auto r = runBundle(plan, bundleProjectJson(*built.project, plan), control);
        QVERIFY(r.ok());
        QVERIFY(QFileInfo::exists(dest + QStringLiteral("/medias/Sons/son.wav")));
        // Parent inexistant.
        QVERIFY(!planBundle(*built.project, {}, {root.filePath(QStringLiteral("nulle/part/X")), {}, std::nullopt}).blocking.isEmpty());
    }

    void workFolderSitsNextToTheDestinationAndCancelLeavesNothing()
    {
        QTemporaryDir root;
        const QString a = root.filePath(QStringLiteral("src/a.wav"));
        const QString b = root.filePath(QStringLiteral("src/b.wav"));
        writeBytes(a, 6 * 1024 * 1024, 9);
        writeBytes(b, 6 * 1024 * 1024, 10);
        auto built = audioProject({a, b});
        const QString parent = root.filePath(QStringLiteral("dest"));
        QVERIFY(QDir().mkpath(parent));
        const QString dest = parent + QStringLiteral("/Le Songe");
        const auto plan = planBundle(*built.project, {}, {dest, {}, std::nullopt});
        BundleControl control;
        control.progressIntervalMs = 0;
        QStringList seen;
        auto r = runBundle(plan, bundleProjectJson(*built.project, plan), control, [&](const BundleProgress& p) {
            seen = entriesOf(parent);
            if (p.done > 7 * 1024 * 1024)
                control.cancel = true; // pendant le second fichier
        });
        // Le dossier de travail est à côté de la destination (même disque), et la destination
        // n'existe pas encore pendant la copie.
        QCOMPARE(seen.size(), qsizetype(1));
        QVERIFY2(seen[0].startsWith(QStringLiteral("Le Songe.regroupement-inacheve-")), qPrintable(seen[0]));
        QVERIFY(r.ok());
        QVERIFY(r.value().cancelled);
        QVERIFY(entriesOf(parent).isEmpty()); // rien ne reste
        // Annulé dans une destination vide existante : elle reste là, vide.
        QVERIFY(QDir().mkpath(dest));
        BundleControl now;
        now.cancel = true;
        auto c = runBundle(plan, bundleProjectJson(*built.project, plan), now);
        QVERIFY(c.ok() && c.value().cancelled);
        QCOMPARE(entriesOf(parent), QStringList{QStringLiteral("Le Songe")});
        QVERIFY(entriesOf(dest).isEmpty());
    }

    void errorsLeaveNothing()
    {
        // Source illisible, puis source modifiée entre le plan et la copie : erreur claire, aucun reste.
        QTemporaryDir root;
        const QString a = root.filePath(QStringLiteral("src/a.wav"));
        const QString b = root.filePath(QStringLiteral("src/b.wav"));
        writeBytes(a, 2 * 1024 * 1024, 11);
        writeBytes(b, 1000, 12);
        auto built = audioProject({a, b});
        const QString parent = root.filePath(QStringLiteral("dest"));
        QVERIFY(QDir().mkpath(parent));
        const auto plan = planBundle(*built.project, {}, {parent + QStringLiteral("/Le Songe"), {}, std::nullopt});

        BundleControl control;
#ifndef Q_OS_WIN
        // Windows n'a pas de droit de lecture à retirer (seulement « lecture seule ») : cette
        // partie n'y est pas réalisable ; la source modifiée, ci-dessous, l'est partout.
        QVERIFY(QFile::setPermissions(b, QFileDevice::WriteOwner));
        auto r = runBundle(plan, bundleProjectJson(*built.project, plan), control);
        QVERIFY(!r.ok());
        QVERIFY2(r.error().message.contains(QStringLiteral("Lecture de « b.wav » impossible")), qPrintable(r.error().message));
        QVERIFY(entriesOf(parent).isEmpty());
        QVERIFY(QFile::setPermissions(b, QFileDevice::ReadOwner | QFileDevice::WriteOwner));
#endif

        writeBytes(b, 2000, 12); // a changé depuis le plan
        auto changed = runBundle(plan, bundleProjectJson(*built.project, plan), control);
        QVERIFY(!changed.ok());
        QVERIFY(changed.error().message.contains(QStringLiteral("« b.wav » a changé pendant le regroupement")));
        QVERIFY(entriesOf(parent).isEmpty());
    }

    void lowPriorityWhenCuesPlay()
    {
#ifdef __linux__
        QTemporaryDir root;
        const QString a = root.filePath(QStringLiteral("a.wav"));
        writeBytes(a, 4 * 1024 * 1024, 13);
        auto built = audioProject({a});
        const auto plan = planBundle(*built.project, {}, {root.filePath(QStringLiteral("Le Songe")), {}, std::nullopt});
        BundleControl control;
        control.lowPriority = true;
        control.progressIntervalMs = 0;
        int nice = 0;
        bool ok = false;
        const QByteArray json = bundleProjectJson(*built.project, plan);
        std::thread worker([&] { // fil à part : la priorité du fil de test ne change pas
            ok = runBundle(plan, json, control, [&](const BundleProgress&) {
                     nice = getpriority(PRIO_PROCESS, static_cast<id_t>(gettid()));
                 }).ok();
        });
        worker.join();
        QVERIFY(ok);
        QVERIFY2(nice >= 10, qPrintable(QString::number(nice)));
#else
        QSKIP("Priorité basse : Linux seulement.");
#endif
    }
};

QTEST_GUILESS_MAIN(TstProjectBundle)
#include "tst_projectbundle.moc"
