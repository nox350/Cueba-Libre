#include "settings/Preferences.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QtTest>

using namespace cueba;

namespace {
QByteArray readAll(const QString& path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
void writeRaw(const QString& path, const QByteArray& data)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size())
        qFatal("écriture de test impossible");
}
} // namespace

class TstSettings : public QObject {
    Q_OBJECT
private slots:
    void roundTrip()
    {
        // L1 : aller-retour complet.
        QTemporaryDir dir;
        PreferencesStore store(dir.filePath(QStringLiteral("sous-dossier/preferences.json")));
        QVERIFY(store.load() == Preferences{});
        QVERIFY(store.canSave());
        Preferences p;
        p.shortcuts = {{QStringLiteral("go"), QStringLiteral("Return")}, {QStringLiteral("panic"), QStringLiteral("F11")}};
        p.legacyAudioOutputs = {{QStringLiteral("Principale"), QStringLiteral("alsa_output.usb-Razer_Razer_BlackShark_V2_X_USB_000000000001-00.analog-stereo")}};
        p.audioPatch[QStringLiteral("6f1c2a8e-3b0d-4c4e-9a51-0d7f6c2e8b11")] =
            ProjectAudioPatch{QStringLiteral("Le Songe"),
                              {{QStringLiteral("a7e0c1d2-0000-4000-8000-000000000001"),
                                AudioPatchPoint{QStringLiteral("alsa_output.pci-0000_00_1f.3.analog-surround-71"), 3, QStringLiteral("Retours"),
                                                QStringLiteral("Carte mère Surround 7.1"), QStringLiteral("alsa_card.pci-0000_00_1f.3")}},
                               {QStringLiteral("a7e0c1d2-0000-4000-8000-000000000002"), // écrit avant K31 : sans nom lisible
                                AudioPatchPoint{QStringLiteral("alsa_output.hdmi"), 1, QStringLiteral("Écran")}}}};
        p.windowGeometry = QByteArray("\x01\x02géo", 6);
        p.windowState = QByteArray(300, '\xAB');
        p.confirmDelete = false;
        p.lockSeekBarInShowMode = true; // étape 6b
        p.numberIncrement = 10;
        p.showModePassword = makePasswordHash(QStringLiteral("régie"));
        p.panicFadeMs = 2500; // 0.3.1
        p.lastProjectFolder = QStringLiteral("/home/régie/Spectacles"); // 0.3.1
        p.lastMediaFolder = QStringLiteral("/home/régie/Sons d'été");
        p.recentProjects = {QStringLiteral("/home/régie/Spectacles/Le Songe.cueba"), QStringLiteral("/tmp/essai.cueba")};
        p.latencyCorrectionsUs = {{QStringLiteral("alsa_output.usb-Focusrite"), -1250}, {QStringLiteral("hdmi"), 4000}}; // 0.3.1
        QVERIFY(store.save(p).ok());
        PreferencesStore again(store.path());
        QVERIFY(again.load() == p);
        QVERIFY(!again.problem());
    }

    void recentProjectsStayBoundedAndUnique()
    {
        Preferences p;
        for (int i = 0; i < kMaxRecentProjects + 3; ++i)
            noteRecentProject(p, QStringLiteral("/s/%1.cueba").arg(i));
        QCOMPARE(p.recentProjects.size(), kMaxRecentProjects);
        QCOMPARE(p.recentProjects.front(), QStringLiteral("/s/%1.cueba").arg(kMaxRecentProjects + 2));
        noteRecentProject(p, QStringLiteral("/s/5.cueba")); // déjà présent : remonte, sans doublon
        QCOMPARE(p.recentProjects.front(), QStringLiteral("/s/5.cueba"));
        QCOMPARE(p.recentProjects.count(QStringLiteral("/s/5.cueba")), 1);
        QCOMPARE(p.recentProjects.size(), kMaxRecentProjects);
        QCOMPARE(p.lastProjectFolder, QFileInfo(QStringLiteral("/s/5.cueba")).absolutePath()); // « C:/s » sous Windows
    }

    void futureVersionAndCorruptionAreNeverOverwritten()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("preferences.json"));
        QJsonObject future{{"format", "cueba-libre-preferences"}, {"formatVersion", kPreferencesFormatVersion + 1}, {"confirmDelete", false}};
        const QByteArray futureBytes = QJsonDocument(future).toJson();
        const QList<std::pair<QByteArray, ErrorCode>> cases = {
            {futureBytes, ErrorCode::UnsupportedVersion},
            {QByteArray("{ tronqué"), ErrorCode::ParseError},
            {QByteArray(R"({"format":"cueba-libre-preferences","formatVersion":1,"numberIncrement":0})"), ErrorCode::ParseError},
            {QByteArray(R"({"format":"cueba-libre-preferences","formatVersion":1,"shortcuts":{"go":3}})"), ErrorCode::ParseError},
            {QByteArray(R"({"format":"autre","formatVersion":1})"), ErrorCode::ParseError},
            {QByteArray(R"({"format":"cueba-libre-preferences","formatVersion":2,"recentProjects":"a"})"), ErrorCode::ParseError},
            {QByteArray(R"({"format":"cueba-libre-preferences","formatVersion":2,"panicFadeMs":10001})"), ErrorCode::ParseError},
            {QByteArray(R"({"format":"cueba-libre-preferences","formatVersion":2,"latencyCorrections":[1]})"), ErrorCode::ParseError},
            {QByteArray(R"({"format":"cueba-libre-preferences","formatVersion":2,"latencyCorrections":{"a":1000001}})"), ErrorCode::ParseError},
            {QByteArray(R"({"format":"cueba-libre-preferences","formatVersion":2,"latencyCorrections":{"a":"1"}})"), ErrorCode::ParseError},
            {QByteArray(R"({"format":"cueba-libre-preferences","formatVersion":2,"recentProjects":[3]})"), ErrorCode::ParseError},
            {QByteArray(R"({"format":"cueba-libre-preferences","formatVersion":2,"lastFolders":{"media":1}})"), ErrorCode::ParseError},
            {QByteArray(R"({"format":"cueba-libre-preferences","formatVersion":2,"audioPatch":{"p":{"outputs":{"o":{"device":"x","firstChannel":0}}}}})"), ErrorCode::ParseError},
            {QByteArray(R"({"format":"cueba-libre-preferences","formatVersion":2,"audioPatch":{"p":{"outputs":{"o":{"device":"","firstChannel":1}}}}})"), ErrorCode::ParseError},
            {QByteArray(R"({"format":"cueba-libre-preferences","formatVersion":2,"audioPatch":{"p":[]}})"), ErrorCode::ParseError},
        };
        for (const auto& [bytes, code] : cases) {
            writeRaw(path, bytes);
            PreferencesStore store(path);
            QVERIFY(store.load() == Preferences{}); // valeurs par défaut
            QVERIFY(store.problem());
            QCOMPARE(store.problem()->code, code);
            QVERIFY(!store.problem()->message.isEmpty());
            QVERIFY(!store.canSave());
            QVERIFY(!store.save(Preferences{}).ok());
            QCOMPARE(readAll(path), bytes); // jamais écrasé
        }
    }

    void format1IsKeptAndBackedUpBeforeTheFirstFormat2Write()
    {
        // 6c : les préférences au format 1 (ancien réglage « Principale » → périphérique) sont lues
        // telles quelles ; l'ancien réglage est gardé ; avant la première écriture au format 2, une
        // copie « .v1.bak » est faite, jamais écrasée ensuite.
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("preferences.json"));
        const QByteArray v1 = R"({"format":"cueba-libre-preferences","formatVersion":1,"confirmDelete":false,)"
                              R"("audioOutputs":{"Principale":"alsa_output.usb-Razer.analog-stereo"}})";
        writeRaw(path, v1);
        PreferencesStore store(path);
        Preferences p = store.load();
        QVERIFY(!store.problem());
        QCOMPARE(p.legacyAudioOutputs.at(QStringLiteral("Principale")), QStringLiteral("alsa_output.usb-Razer.analog-stereo"));
        QVERIFY(p.audioPatch.empty());
        QCOMPARE(store.backupPath(), path + QStringLiteral(".v1.bak"));
        QVERIFY(!QFileInfo::exists(store.backupPath()));

        p.numberIncrement = 5;
        QVERIFY(store.save(p).ok());
        QFile backup(path + QStringLiteral(".v1.bak"));
        QVERIFY(backup.open(QIODevice::ReadOnly));
        QCOMPARE(backup.readAll(), v1);
        backup.close();
        PreferencesStore reread(path);
        const Preferences again = reread.load();
        QVERIFY(again == p); // ancien réglage conservé au format 2
        QVERIFY(reread.backupPath().isEmpty()); // déjà au format courant : plus de copie
        QFile written(path);
        QVERIFY(written.open(QIODevice::ReadOnly));
        QCOMPARE(QJsonDocument::fromJson(written.readAll()).object().value(u"formatVersion").toInt(), kPreferencesFormatVersion);
        written.close();

        // Un autre fichier au format 1 au même endroit : la copie existante n'est pas écrasée.
        writeRaw(path, QByteArray(R"({"format":"cueba-libre-preferences","formatVersion":1})"));
        PreferencesStore other(path);
        (void)other.load();
        QVERIFY(other.save(Preferences{}).ok());
        QVERIFY(backup.open(QIODevice::ReadOnly));
        QCOMPARE(backup.readAll(), v1);
    }

    void passwordIsSaltedAndVerified()
    {
        // H4 : vérifié, jamais stocké en clair, sel différent à chaque création.
        const PasswordHash a = makePasswordHash(QStringLiteral("Spectacle 2026"));
        const PasswordHash b = makePasswordHash(QStringLiteral("Spectacle 2026"));
        QVERIFY(a.salt != b.salt);
        QVERIFY(a.hash != b.hash);
        QCOMPARE(a.hash.size(), 32);
        QVERIFY(verifyPassword(QStringLiteral("Spectacle 2026"), a));
        QVERIFY(!verifyPassword(QStringLiteral("spectacle 2026"), a));
        QVERIFY(!verifyPassword(QString(), a));
        Preferences p;
        p.showModePassword = a;
        QVERIFY(!serializePreferences(p).contains("Spectacle"));
    }

    void manualPasswordRemovalProcedure()
    {
        // Procédure de secours S1 (TESTING.md) : supprimer à la main le bloc « showModePassword »
        // du fichier écrit par l'application. Le fichier reste lisible, sans problème signalé,
        // le mot de passe a disparu et les autres préférences sont conservées.
        QTemporaryDir dir;
        PreferencesStore store(dir.filePath(QStringLiteral("preferences.json")));
        Preferences p;
        p.shortcuts = {{QStringLiteral("go"), QStringLiteral("Return")}};
        p.windowState = QByteArray(64, '\x2A');
        p.confirmDelete = false;
        p.numberIncrement = 5;
        const Preferences expected = p; // attendu après la procédure : tout, sauf le mot de passe
        p.showModePassword = makePasswordHash(QStringLiteral("oublié"));
        QVERIFY(store.save(p).ok());

        // Comme dans un éditeur de texte : de la ligne « "showModePassword": { » à la ligne
        // « }, » qui la referme, incluses. Rien d'autre n'est touché.
        const QList<QByteArray> lines = readAll(store.path()).split('\n');
        QByteArray edited;
        int removed = 0;
        bool inBlock = false;
        for (const QByteArray& line : lines) {
            if (!inBlock && line.trimmed().startsWith("\"showModePassword\": {")) {
                inBlock = true;
            }
            if (inBlock) {
                ++removed;
                if (line.trimmed() == "},")
                    inBlock = false;
                continue;
            }
            edited += line + '\n';
        }
        QCOMPARE(removed, 4); // ouverture, salt, hash, fermeture : bloc décrit dans la procédure
        QVERIFY(!inBlock);
        writeRaw(store.path(), edited);

        PreferencesStore after(store.path());
        const Preferences loaded = after.load();
        QVERIFY2(!after.problem(), qPrintable(after.problem() ? after.problem()->message : QString()));
        QVERIFY(after.canSave());
        QVERIFY(!loaded.showModePassword);
        QVERIFY(loaded == expected);
    }

    void manualEditMistakeIsSafe()
    {
        // Erreur de manipulation pendant la procédure (virgule oubliée) : l'application démarre
        // avec les valeurs par défaut (donc sans mot de passe), signale le problème et n'écrase
        // pas le fichier, que l'on peut corriger ensuite.
        QTemporaryDir dir;
        PreferencesStore store(dir.filePath(QStringLiteral("preferences.json")));
        Preferences p;
        p.showModePassword = makePasswordHash(QStringLiteral("oublié"));
        QVERIFY(store.save(p).ok());
        QByteArray broken = readAll(store.path());
        broken.replace("\"numberIncrement\": 1,", "\"numberIncrement\": 1");
        writeRaw(store.path(), broken);
        PreferencesStore after(store.path());
        QVERIFY(!after.load().showModePassword);
        QVERIFY(after.problem());
        QVERIFY(!after.canSave());
        QVERIFY(!after.save(Preferences{}).ok());
        QCOMPARE(readAll(store.path()), broken);
    }

    void defaultPathIsInConfigLocation()
    {
        QVERIFY(PreferencesStore::defaultPath().endsWith(QStringLiteral("/cueba-libre/preferences.json")));
    }
};

QTEST_GUILESS_MAIN(TstSettings)
#include "tst_settings.moc"
