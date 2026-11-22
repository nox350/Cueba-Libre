#include "project/ProjectFormat.h"
#include "support/ModelHelpers.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QtTest>

#include <random>

using namespace cueba;
using namespace cueba::test;
using namespace std::chrono_literals;

namespace {

QByteArray readAll(const QString& path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

void writeRaw(const QString& path, const QByteArray& data)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size())
        qFatal("écriture de test impossible");
}

QJsonObject cueObject(const QByteArray& projectJson, const QString& id)
{
    for (const QJsonValue& v : QJsonDocument::fromJson(projectJson).object().value(u"cues").toArray())
        if (v.toObject().value(u"id").toString() == id)
            return v.toObject();
    return {};
}

// Projet de référence : un minimum valide écrit à la main, modifiable par les tests.
QJsonObject minimalProject()
{
    const QString list = CueListId::generate().toString();
    const QString cue = CueId::generate().toString();
    return QJsonObject{
        {"format", "cueba-libre-project"},
        {"formatVersion", 1},
        {"projectId", ProjectId::generate().toString()},
        {"name", "Minimal"},
        {"cueLists", QJsonArray{QJsonObject{{"id", list}, {"name", "L"}, {"children", QJsonArray{cue}}}}},
        {"cues", QJsonArray{QJsonObject{{"id", cue}, {"type", "memo"}, {"number", "1"}}}},
    };
}

QByteArray withFirstCue(QJsonObject root, const std::function<void(QJsonObject&)>& edit)
{
    QJsonArray cues = root.value(u"cues").toArray();
    QJsonObject cue = cues[0].toObject();
    edit(cue);
    cues[0] = cue;
    root.insert(QStringLiteral("cues"), cues);
    return QJsonDocument(root).toJson();
}

} // namespace

class TstProject : public QObject {
    Q_OBJECT
    std::shared_ptr<CueTypeRegistry> types = createBuiltinCueTypeRegistry();

    Project richProject(const QString& mediaPath)
    {
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("Le Songe — création"), types);
        const CueListId main = CueListId::generate();
        const CueListId second = CueListId::generate();
        if (!b.addCueList(main, QStringLiteral("Liste principale")).ok() || !b.addCueList(second, QStringLiteral("Bis")).ok())
            qFatal("listes");
        Cue group = makeCue(*types, cuetype::Group, "1", "Ouverture");
        group.paramsAs<GroupParams>()->mode = GroupMode::Parallel;
        group.paramsAs<GroupParams>()->loop.count = 3;
        group.color = CueColor::Purple;
        const CueId g = addCue(b, std::move(group), ContainerRef::list(main));
        Cue wait = makeCue(*types, cuetype::Wait, "1.1a", "Pause « longue »");
        wait.paramsAs<WaitParams>()->duration = 2500ms;
        wait.preWait = 125ms;
        wait.postWait = 3s;
        wait.notes = QStringLiteral("Attendre le noir salle\nligne 2");
        wait.description = QStringLiteral("Description accentuée : éàç");
        wait.continueMode = ContinueMode::AutoContinue;
        const CueId w = addCue(b, std::move(wait), ContainerRef::group(g));
        Cue memo = makeCue(*types, cuetype::Memo, "A.3", "");
        memo.enabled = false;
        memo.media = MediaRef{mediaPath, 52428800, QDateTime(QDate(2026, 11, 2), QTime(10, 0, 0, 125), QTimeZone::UTC)};
        addCue(b, std::move(memo), ContainerRef::group(g));
        Cue stop = makeCue(*types, cuetype::Stop, "2", "Coupe");
        stop.targets = {w, CueId::generate()}; // une cible valide, une cible cassée (conservée)
        addCue(b, std::move(stop), ContainerRef::list(main));
        Cue start = makeCue(*types, cuetype::Start, "10", "Relance");
        start.targets = {g};
        start.continueMode = ContinueMode::AutoFollow;
        addCue(b, std::move(start), ContainerRef::list(second));
        addCue(b, makeCue(*types, cuetype::Group, "11"), ContainerRef::list(second)); // groupe vide
        // Cue Audio (phase 3) : tous ses paramètres.
        Cue audio = makeCue(*types, cuetype::Audio, "12", "Forêt");
        auto* ap = audio.paramsAs<AudioParams>();
        ap->file = mediaPath;
        ap->in = Duration(250000);
        ap->out = Duration(1750000);
        ap->levelDb = -6.5;
        ap->balance = -0.25;
        ap->loop.count = 3;
        ap->fadeIn = Duration(100000);
        ap->fadeOut = Duration(2000000);
        ap->fadeShape = AudioFadeShape::SCurve;
        ap->output = QStringLiteral("Retours");
        addCue(b, std::move(audio), ContainerRef::list(second));
        return std::move(b).build();
    }

private slots:
    void roundTripPreservesEverything()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("spectacle.cueba"));
        const Project original = richProject(dir.filePath(QStringLiteral("media/foret.wav")));
        QVERIFY(saveProjectFile(original, path).ok());
        auto loaded = loadProjectFile(path, types);
        QVERIFY2(loaded.ok(), loaded.ok() ? "" : qPrintable(loaded.error().message));
        QVERIFY(loaded.value() == original);
        // Réécriture identique octet pour octet.
        QCOMPARE(serializeProject(loaded.value(), dir.path()), readAll(path));
    }

    void unicodeNamesRoundTrip()
    {
        // Les noms, notes et descriptions acceptent tout l'Unicode (UTF-8 dans le fichier) :
        // accents précomposés et combinants, ligatures, écritures non latines, hors BMP.
        const QStringList names = {
            QStringLiteral("Entrée de Ève — « scène 2 »"),
            QStringLiteral("Cœur, Œdipe, ÿ, ß"),
            QString::fromUtf8("e\xCC\x81t\xC3\xA9"), // « é » combinant puis précomposé
            QStringLiteral("Ласточка · 燕 · عصفور"),
            QString::fromUtf8("Feu \xF0\x9F\x94\xA5"), // U+1F525, hors BMP
        };
        ProjectBuilder b(ProjectId::generate(), QStringLiteral("Été à Noël"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("Liste « été »")).ok());
        int n = 1;
        for (const QString& name : names) {
            Cue c = makeCue(*types, cuetype::Memo, QString::number(n++), name);
            c.notes = name;
            addCue(b, std::move(c), ContainerRef::list(list));
        }
        const Project original = std::move(b).build();

        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("unicode.cueba"));
        QVERIFY(saveProjectFile(original, path).ok());
        const QByteArray raw = readAll(path);
        for (const QString& name : names)
            QVERIFY2(raw.contains(name.toUtf8()), qPrintable(name)); // UTF-8 littéral, pas d'échappement
        auto loaded = loadProjectFile(path, types);
        QVERIFY(loaded.ok());
        QVERIFY(loaded.value() == original);
        n = 1;
        for (const QString& name : names) {
            const Cue* c = loaded.value().findByNumber(CueNumber::parse(QString::number(n++)).value());
            QVERIFY(c);
            QCOMPARE(c->name, name); // aucune normalisation silencieuse
        }
    }

    void futureVersionRefused()
    {
        QJsonObject root = minimalProject();
        root.insert(QStringLiteral("formatVersion"), 2);
        auto r = deserializeProject(QJsonDocument(root).toJson(), types, {});
        QVERIFY(!r.ok());
        QCOMPARE(r.error().code, ErrorCode::UnsupportedVersion);
        QVERIFY(r.error().message.contains(QStringLiteral("version plus récente")));
    }

    void minimalProjectLoads()
    {
        auto r = deserializeProject(QJsonDocument(minimalProject()).toJson(), types, {});
        QVERIFY2(r.ok(), r.ok() ? "" : qPrintable(r.error().message));
        QCOMPARE(r.value().cueCount(), size_t(1));
    }

    void unknownTypePreservedIdentically()
    {
        const QString list = CueListId::generate().toString();
        const QString laser = CueId::generate().toString();
        const QString child = CueId::generate().toString();
        const QJsonObject laserCue{
            {"id", laser}, {"type", "future.laser"}, {"number", "5"}, {"name", "Laser"},
            {"color", "green"}, {"description", ""}, {"notes", ""}, {"enabled", true},
            {"preWait", 0}, {"postWait", 0}, {"continueMode", "none"}, {"targets", QJsonArray{}},
            {"children", QJsonArray{child}},
            {"params", QJsonObject{{"beam", 3}, {"pattern", "étoile"}}},
            {"futureField", QJsonObject{{"x", 1}}},
        };
        const QJsonObject root{
            {"format", "cueba-libre-project"}, {"formatVersion", 1},
            {"projectId", ProjectId::generate().toString()}, {"name", "P"},
            {"cueLists", QJsonArray{QJsonObject{{"id", list}, {"name", "L"}, {"children", QJsonArray{laser}}}}},
            {"cues", QJsonArray{laserCue, QJsonObject{{"id", child}, {"type", "memo"}, {"number", "5.1"}}}},
        };
        auto loaded = deserializeProject(QJsonDocument(root).toJson(), types, {});
        QVERIFY2(loaded.ok(), loaded.ok() ? "" : qPrintable(loaded.error().message));
        const Cue* cue = loaded.value().findCue(CueId::fromString(laser));
        QVERIFY(cue && cue->paramsAs<UnknownParams>());
        QCOMPARE(cue->children().size(), size_t(1));
        QCOMPARE(cueObject(serializeProject(loaded.value(), {}), laser), laserCue);
    }

    void corruptedFilesRefusedWithoutTouchingThem()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("p.cueba"));
        const QByteArray good = serializeProject(richProject(QStringLiteral("/m/a.wav")), {});
        const qsizetype n = good.size();
        for (qsizetype cut : {qsizetype(0), qsizetype(1), qsizetype(10), n / 3, n / 2, n - 2}) {
            const QByteArray truncated = good.left(cut);
            writeRaw(path, truncated);
            auto r = loadProjectFile(path, types);
            QVERIFY2(!r.ok(), qPrintable(QString::number(cut)));
            QCOMPARE(r.error().code, ErrorCode::ParseError);
            QVERIFY(!r.error().message.isEmpty());
            QCOMPARE(readAll(path), truncated); // la lecture ne modifie jamais le fichier
        }
        writeRaw(path, QByteArray("\x00\xff garbage", 10));
        QVERIFY(!loadProjectFile(path, types).ok());
        QCOMPARE(loadProjectFile(dir.filePath(QStringLiteral("absent.cueba")), types).error().code, ErrorCode::IoError);
    }

    void structuralErrors_data()
    {
        QTest::addColumn<QByteArray>("json");
        QTest::addColumn<QString>("expected");
        const QJsonObject base = minimalProject();

        QJsonObject notProject = base;
        notProject.insert(QStringLiteral("format"), QStringLiteral("autre"));
        QTest::newRow("format") << QJsonDocument(notProject).toJson() << "pas un projet";
        QTest::newRow("tableau") << QByteArray("[]") << "pas un projet";
        QJsonObject noVersion = base;
        noVersion.remove(QStringLiteral("formatVersion"));
        QTest::newRow("sans version") << QJsonDocument(noVersion).toJson() << "Version";
        QJsonObject noId = base;
        noId.remove(QStringLiteral("projectId"));
        QTest::newRow("sans projectId") << QJsonDocument(noId).toJson() << "Identifiant de projet";

        QJsonObject orphan = base;
        QJsonArray cues = orphan.value(u"cues").toArray();
        cues.append(QJsonObject{{"id", CueId::generate().toString()}, {"type", "memo"}});
        orphan.insert(QStringLiteral("cues"), cues);
        QTest::newRow("orpheline") << QJsonDocument(orphan).toJson() << "aucune liste";

        QJsonObject duplicate = base;
        QJsonArray dupCues = duplicate.value(u"cues").toArray();
        dupCues.append(dupCues[0]);
        duplicate.insert(QStringLiteral("cues"), dupCues);
        QTest::newRow("id en double") << QJsonDocument(duplicate).toJson() << "double";

        QJsonObject missing = base;
        QJsonArray lists = missing.value(u"cueLists").toArray();
        QJsonObject l = lists[0].toObject();
        QJsonArray ch = l.value(u"children").toArray();
        ch.append(CueId::generate().toString());
        l.insert(QStringLiteral("children"), ch);
        lists[0] = l;
        missing.insert(QStringLiteral("cueLists"), lists);
        QTest::newRow("cue absente") << QJsonDocument(missing).toJson() << "absente";

        QJsonObject twice = base;
        QJsonArray lists2 = twice.value(u"cueLists").toArray();
        QJsonObject l2 = lists2[0].toObject();
        QJsonArray ch2 = l2.value(u"children").toArray();
        ch2.append(ch2[0]);
        l2.insert(QStringLiteral("children"), ch2);
        lists2[0] = l2;
        twice.insert(QStringLiteral("cueLists"), lists2);
        QTest::newRow("deux endroits") << QJsonDocument(twice).toJson() << "deux endroits";

        QTest::newRow("numéro") << withFirstCue(base, [](QJsonObject& c) { c["number"] = "1..2"; }) << "invalide";
        QTest::newRow("pré-attente") << withFirstCue(base, [](QJsonObject& c) { c["preWait"] = -5; }) << "preWait";
        QTest::newRow("pré-attente décimale") << withFirstCue(base, [](QJsonObject& c) { c["preWait"] = 1.5; }) << "preWait";
        QTest::newRow("couleur") << withFirstCue(base, [](QJsonObject& c) { c["color"] = "fuchsia"; }) << "couleur";
        QTest::newRow("enabled") << withFirstCue(base, [](QJsonObject& c) { c["enabled"] = "oui"; }) << "enabled";
        QTest::newRow("cible") << withFirstCue(base, [](QJsonObject& c) { c["targets"] = QJsonArray{"xyz"}; }) << "Identifiant invalide";
        QTest::newRow("type absent") << withFirstCue(base, [](QJsonObject& c) { c.remove("type"); }) << "type absent";
        QTest::newRow("enfant de mémo") << withFirstCue(base, [](QJsonObject& c) { c["children"] = QJsonArray{CueId::generate().toString()}; }) << "absente";
        QTest::newRow("paramètres attente") << withFirstCue(base, [](QJsonObject& c) {
            c["type"] = "wait";
            c["params"] = QJsonObject{{"duration", -1}};
        }) << "duration";
        QTest::newRow("mode de groupe") << withFirstCue(base, [](QJsonObject& c) {
            c["type"] = "group";
            c["params"] = QJsonObject{{"mode", "timeline"}};
        }) << "non pris en charge";
    }
    void structuralErrors()
    {
        QFETCH(QByteArray, json);
        QFETCH(QString, expected);
        auto r = deserializeProject(json, types, {});
        QVERIFY(!r.ok());
        QVERIFY2(r.error().message.contains(expected, Qt::CaseInsensitive), qPrintable(r.error().message));
    }

    void atomicSaveSurvivesKill()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("p.cueba"));
        std::mt19937 rng(7);
        int killedWhileRunning = 0;
        for (int round = 0; round < 20; ++round) {
            QProcess helper;
            helper.start(QStringLiteral(ATOMIC_SAVE_HELPER), {path});
            QVERIFY(helper.waitForStarted());
            QVERIFY(helper.waitForReadyRead(10000)); // « ready » : les versions sont prêtes
            QTest::qWait(std::uniform_int_distribution<int>(1, 60)(rng));
            if (helper.state() == QProcess::Running)
                ++killedWhileRunning;
            helper.kill();
            QVERIFY(helper.waitForFinished());
            if (!QFile::exists(path))
                continue; // tué avant le premier enregistrement : aucun fichier partiel non plus
            auto r = loadProjectFile(path, types);
            QVERIFY2(r.ok(), r.ok() ? "" : qPrintable(r.error().message));
            QCOMPARE(r.value().cueCount(), size_t(4000));
            const QString name = r.value().name();
            QVERIFY(name == u"A" || name == u"B");
        }
        QCOMPARE(killedWhileRunning, 20);
        QVERIFY(QFile::exists(path));
    }

    void relativeMediaPaths()
    {
        QTemporaryDir root;
        QVERIFY(QDir(root.path()).mkpath(QStringLiteral("show/media")));
        const QString showDir = root.filePath(QStringLiteral("show"));
        const QString path = showDir + QStringLiteral("/p.cueba");
        const QString outside = root.filePath(QStringLiteral("ailleurs/son.wav"));

        ProjectBuilder b(ProjectId::generate(), QStringLiteral("P"), types);
        const CueListId list = CueListId::generate();
        QVERIFY(b.addCueList(list, QStringLiteral("L")).ok());
        Cue inside = makeCue(*types, cuetype::Memo, "1");
        inside.media = MediaRef{showDir + QStringLiteral("/media/foret.wav"), {}, {}};
        const CueId insideId = addCue(b, std::move(inside), ContainerRef::list(list));
        Cue out = makeCue(*types, cuetype::Memo, "2");
        out.media = MediaRef{outside, {}, {}};
        const CueId outId = addCue(b, std::move(out), ContainerRef::list(list));
        QVERIFY(saveProjectFile(std::move(b).build(), path).ok());

        const QByteArray json = readAll(path);
        const QJsonObject insideMedia = cueObject(json, insideId.toString()).value(u"media").toObject();
        QCOMPARE(insideMedia.value(u"path").toString(), QStringLiteral("media/foret.wav"));
        QVERIFY(!insideMedia.contains(u"absolute"));
        const QJsonObject outMedia = cueObject(json, outId.toString()).value(u"media").toObject();
        QCOMPARE(outMedia.value(u"path").toString(), outside);
        QVERIFY(outMedia.value(u"absolute").toBool());

        // Déplacement du dossier complet : le chemin relatif suit, l'absolu reste.
        const QString movedDir = root.filePath(QStringLiteral("deplace"));
        QVERIFY(QDir().rename(showDir, movedDir));
        auto loaded = loadProjectFile(movedDir + QStringLiteral("/p.cueba"), types);
        QVERIFY(loaded.ok());
        QCOMPARE(loaded.value().findCue(insideId)->media->path, movedDir + QStringLiteral("/media/foret.wav"));
        QCOMPARE(loaded.value().findCue(outId)->media->path, outside);
    }

    void saveIntoMissingDirectoryFails()
    {
        QTemporaryDir dir;
        auto r = saveProjectFile(ProjectBuilder::createEmpty(QStringLiteral("P"), types),
                                 dir.filePath(QStringLiteral("inexistant/p.cueba")));
        QVERIFY(!r.ok());
        QCOMPARE(r.error().code, ErrorCode::IoError);
        QVERIFY(r.error().message.startsWith(QStringLiteral("Impossible")));
    }
};

QTEST_GUILESS_MAIN(TstProject)
#include "tst_project.moc"
