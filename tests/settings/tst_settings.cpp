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
        p.windowGeometry = QByteArray("\x01\x02géo", 6);
        p.windowState = QByteArray(300, '\xAB');
        p.confirmDelete = false;
        p.numberIncrement = 10;
        p.showModePassword = makePasswordHash(QStringLiteral("régie"));
        QVERIFY(store.save(p).ok());
        PreferencesStore again(store.path());
        QVERIFY(again.load() == p);
        QVERIFY(!again.problem());
    }

    void futureVersionAndCorruptionAreNeverOverwritten()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath(QStringLiteral("preferences.json"));
        QJsonObject future{{"format", "cueba-libre-preferences"}, {"formatVersion", 2}, {"confirmDelete", false}};
        const QByteArray futureBytes = QJsonDocument(future).toJson();
        const QList<std::pair<QByteArray, ErrorCode>> cases = {
            {futureBytes, ErrorCode::UnsupportedVersion},
            {QByteArray("{ tronqué"), ErrorCode::ParseError},
            {QByteArray(R"({"format":"cueba-libre-preferences","formatVersion":1,"numberIncrement":0})"), ErrorCode::ParseError},
            {QByteArray(R"({"format":"cueba-libre-preferences","formatVersion":1,"shortcuts":{"go":3}})"), ErrorCode::ParseError},
            {QByteArray(R"({"format":"autre","formatVersion":1})"), ErrorCode::ParseError},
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

    void defaultPathIsInConfigLocation()
    {
        QVERIFY(PreferencesStore::defaultPath().endsWith(QStringLiteral("/cueba-libre/preferences.json")));
    }
};

QTEST_GUILESS_MAIN(TstSettings)
#include "tst_settings.moc"
