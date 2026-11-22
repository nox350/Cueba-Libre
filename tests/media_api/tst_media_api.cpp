#include "media_api/IDisplayManager.h"

#include <QtTest>

#include <type_traits>

using namespace cueba;

// Les interfaces restent abstraites : aucune implémentation n'existe en phase 1.
static_assert(std::is_abstract_v<IPlaybackInstance>);
static_assert(std::is_abstract_v<IPlaybackRegistry>);
static_assert(std::is_abstract_v<IAudioEngine>);
static_assert(std::is_abstract_v<IVideoEngine>);
static_assert(std::is_abstract_v<IDisplayManager>);
static_assert(std::has_virtual_destructor_v<IPlaybackInstance> && std::has_virtual_destructor_v<IAudioEngine>
              && std::has_virtual_destructor_v<IVideoEngine> && std::has_virtual_destructor_v<IDisplayManager>);
static_assert(!std::is_copy_constructible_v<Subscription> && std::is_nothrow_move_constructible_v<Subscription>);

class TstMediaApi : public QObject {
    Q_OBJECT
private slots:
    void snapshotDefaultsHaveNoInventedDuration()
    {
        const PlaybackSnapshot s;
        QVERIFY(!s.duration.has_value()); // pas de durée tant que le média n'est pas sondé
        QCOMPARE(s.state, PlaybackState::Unloaded);
        QVERIFY(!AudioDeviceInfo{}.connected);
        QVERIFY(!AudioDeviceDiagnostics{}.reportedLatency.has_value());
    }

    void subscriptionUnsubscribesOnce()
    {
        int calls = 0;
        {
            Subscription a([&] { ++calls; });
            QVERIFY(a.active());
            Subscription b(std::move(a));
            QVERIFY(!a.active());
            QCOMPARE(calls, 0);
            Subscription c;
            c = std::move(b);
            QCOMPARE(calls, 0);
            c.reset();
            QCOMPARE(calls, 1);
            c.reset();
        }
        QCOMPARE(calls, 1);

        int first = 0, second = 0;
        Subscription s([&] { ++first; });
        s = Subscription([&] { ++second; }); // l'ancien abonnement est levé
        QCOMPARE(first, 1);
        QCOMPARE(second, 0);
    }
};

QTEST_GUILESS_MAIN(TstMediaApi)
#include "tst_media_api.moc"
