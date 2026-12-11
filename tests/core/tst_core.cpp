#include "core/Clock.h"
#include "core/Id.h"
#include "core/NaturalCompare.h"
#include "core/Result.h"
#include "support/ManualClock.h"

#include <QtTest>

#include <memory>
#include <unordered_set>

using namespace cueba;
using namespace std::chrono_literals;

class TstCore : public QObject {
    Q_OBJECT
private slots:
    void naturalCompareSortsNumbersAsNumbers()
    {
        // Indépendant de la langue du système (lancé aussi avec LC_ALL=C, comme sur GitHub Actions).
        QStringList names{QStringLiteral("10 Final.wav"), QStringLiteral("Forêt d'été 2.flac"),
                          QStringLiteral("2 Ouverture.mp3"), QStringLiteral("piste 9"), QStringLiteral("Piste 10"),
                          QStringLiteral("piste 010b"), QStringLiteral("piste")};
        std::sort(names.begin(), names.end(), [](const QString& a, const QString& b) { return naturalCompare(a, b) < 0; });
        QCOMPARE(names, (QStringList{QStringLiteral("2 Ouverture.mp3"), QStringLiteral("10 Final.wav"),
                                     QStringLiteral("Forêt d'été 2.flac"), QStringLiteral("piste"), QStringLiteral("piste 9"),
                                     QStringLiteral("Piste 10"), QStringLiteral("piste 010b")}));
        // Zéros de tête : même nombre, départagé à la fin ; casse seule : ordre stable, jamais 0.
        QVERIFY(naturalCompare(QStringLiteral("a1b"), QStringLiteral("a01c")) < 0);
        QVERIFY(naturalCompare(QStringLiteral("a01"), QStringLiteral("a1")) != 0);
        QVERIFY(naturalCompare(QStringLiteral("abc"), QStringLiteral("ABC")) != 0);
        QCOMPARE(naturalCompare(QStringLiteral("x"), QStringLiteral("x")), 0);
        QVERIFY(naturalCompare(QStringLiteral("a 99999999999999999999"), QStringLiteral("a 100000000000000000000")) < 0);
    }

    void generatedIdsAreUnique()
    {
        std::unordered_set<CueId> ids;
        for (int i = 0; i < 10000; ++i)
            ids.insert(CueId::generate());
        QCOMPARE(ids.size(), size_t(10000));
    }

    void generatedIdIsVersion4()
    {
        const CueId id = CueId::generate();
        QVERIFY(!id.isNull());
        QCOMPARE(id.uuid().version(), QUuid::Random);
    }

    void idStringRoundTrip()
    {
        const CueId id = CueId::generate();
        QCOMPARE(CueId::fromString(id.toString()), id);
        QVERIFY(!id.toString().startsWith(QLatin1Char('{')));
    }

    void invalidIdStringGivesNull()
    {
        QVERIFY(CueId::fromString(u"pas-un-uuid").isNull());
        QVERIFY(CueId().isNull());
    }

    void resultHoldsValueOrError()
    {
        Result<int> good = 42;
        QVERIFY(good.ok());
        QCOMPARE(good.value(), 42);

        Result<int> bad = Error{ErrorCode::NotFound, QStringLiteral("Introuvable")};
        QVERIFY(!bad.ok());
        QCOMPARE(bad.error().code, ErrorCode::NotFound);
        QCOMPARE(bad.error().message, QStringLiteral("Introuvable"));
    }

    void resultMoveOnlyValue()
    {
        Result<std::unique_ptr<int>> r = std::make_unique<int>(7);
        std::unique_ptr<int> p = std::move(r).value();
        QCOMPARE(*p, 7);
    }

    void resultVoid()
    {
        Result<void> good;
        QVERIFY(good.ok());
        Result<void> bad = Error{ErrorCode::IoError, QStringLiteral("Disque plein")};
        QVERIFY(!bad);
        QCOMPARE(bad.error().code, ErrorCode::IoError);
    }

    void steadyClockIsMonotonic()
    {
        SteadyClock clock;
        ClockTime previous = clock.now();
        for (int i = 0; i < 10000; ++i) {
            const ClockTime t = clock.now();
            QVERIFY(t >= previous);
            previous = t;
        }
    }

    void manualClockAdvances()
    {
        test::ManualClock clock;
        QCOMPARE(clock.now().time_since_epoch(), Duration(0));
        clock.advance(1500ms);
        QCOMPARE(clock.now().time_since_epoch(), Duration(1'500'000));
    }
};

QTEST_GUILESS_MAIN(TstCore)
#include "tst_core.moc"
