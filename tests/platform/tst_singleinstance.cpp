#include "platform/SingleInstance.h"

#include <QLocalServer>
#include <QSignalSpy>
#include <QUuid>
#include <QtTest>

using namespace cueba;

// Copie unique : deux objets dans le même processus jouent les deux copies (vrai canal local du
// système : socket sous Linux et macOS, tube nommé sous Windows). Chaque essai a sa propre clé.
class TstSingleInstance : public QObject {
    Q_OBJECT

    static QString freshKey() { return QStringLiteral("cueba-essai-%1").arg(QUuid::createUuid().toString(QUuid::Id128)); }

    // La « deuxième copie » attend la réponse en bloquant : elle tourne dans un autre fil pour
    // que la première (ce fil-ci) puisse répondre.
    static SingleInstance::Role startInThread(const QString& key, const QString& file, int timeoutMs = 5000)
    {
        SingleInstance::Role role = SingleInstance::Role::Primary;
        QThread* thread = QThread::create([&] {
            SingleInstance second(key);
            role = second.start(file, timeoutMs);
        });
        thread->start();
        while (!thread->wait(10))
            QCoreApplication::processEvents();
        delete thread;
        return role;
    }

private slots:
    void firstCopyIsPrimary()
    {
        SingleInstance first(freshKey());
        QCOMPARE(first.start({}), SingleInstance::Role::Primary);
    }

    void fileIsDeliveredToTheOpenCopy()
    {
        const QString key = freshKey();
        SingleInstance first(key);
        QCOMPARE(first.start({}), SingleInstance::Role::Primary);
        QSignalSpy spy(&first, &SingleInstance::fileRequested);
        const QString file = QStringLiteral("/dossier é/Le Songe.cueba"); // accents : UTF-8
        QCOMPARE(startInThread(key, file), SingleInstance::Role::Delivered);
        QTRY_COMPARE(spy.count(), 1);
        QCOMPARE(spy.at(0).at(0).toString(), file);
        // Sans fichier : simple mise au premier plan, chemin vide.
        QCOMPARE(startInThread(key, {}), SingleInstance::Role::Delivered);
        QTRY_COMPARE(spy.count(), 2);
        QCOMPARE(spy.at(1).at(0).toString(), QString());
    }

    void closedCopyLeavesThePlaceFree()
    {
        const QString key = freshKey();
        {
            SingleInstance first(key);
            QCOMPARE(first.start({}), SingleInstance::Role::Primary);
        }
        SingleInstance next(key);
        QCOMPARE(next.start({}), SingleInstance::Role::Primary);
    }

    void silentCopyIsNotReplaced()
    {
        // Une copie qui accepte la connexion mais ne répond jamais (bloquée) : la nouvelle ne
        // démarre pas à sa place.
        const QString key = freshKey();
        QLocalServer frozen;
        frozen.setSocketOptions(QLocalServer::UserAccessOption);
        QVERIFY(frozen.listen(key));
        QCOMPARE(startInThread(key, QStringLiteral("/x.cueba"), 500), SingleInstance::Role::NotResponding);
    }

#ifndef Q_OS_WIN
    void staleSocketIsRemoved()
    {
        // Reste d'une copie arrêtée brutalement : le fichier du socket existe, personne n'écoute.
        const QString key = QDir(QDir::tempPath()).filePath(freshKey());
        QFile stale(key);
        QVERIFY(stale.open(QIODevice::WriteOnly));
        stale.close();
        SingleInstance next(key);
        QCOMPARE(next.start({}, 500), SingleInstance::Role::Primary);
        QVERIFY(QFile::exists(key)); // socket recréé par la nouvelle copie
    }
#endif

    void defaultKeyIsPerUser()
    {
        QVERIFY(SingleInstance::defaultKey().contains(QStringLiteral("cueba-libre-")));
    }
};

QTEST_GUILESS_MAIN(TstSingleInstance)
#include "tst_singleinstance.moc"
