#include "scheduler/Scheduler.h"

#include <QtTest>

#include <vector>

using namespace cueba;
using namespace std::chrono_literals;

namespace {
ClockTime at(Duration d) { return ClockTime(d); }
} // namespace

class TstScheduler : public QObject {
    Q_OBJECT
private slots:
    void ordersByTimeThenInsertion()
    {
        Scheduler s;
        std::vector<int> order;
        s.schedule(at(20ms), [&] { order.push_back(3); });
        s.schedule(at(10ms), [&] { order.push_back(1); });
        s.schedule(at(10ms), [&] { order.push_back(2); });
        s.schedule(at(30ms), [&] { order.push_back(4); });
        while (auto t = s.popDue(at(25ms)))
            t->task();
        QCOMPARE(order, (std::vector<int>{1, 2, 3}));
        QCOMPARE(s.nextDue(), std::optional<ClockTime>(at(30ms)));
        QCOMPARE(s.pending(), size_t(1));
    }

    void reportsScheduledTimeNotPopTime()
    {
        Scheduler s;
        s.schedule(at(10ms), [] {});
        const auto t = s.popDue(at(500ms));
        QVERIFY(t);
        QCOMPARE(t->at, at(10ms));
    }

    void cancel()
    {
        Scheduler s;
        bool ran = false;
        const auto id = s.schedule(at(1ms), [&] { ran = true; });
        QVERIFY(s.cancel(id));
        QVERIFY(!s.cancel(id));
        QVERIFY(!s.popDue(at(1s)));
        QVERIFY(!ran);
        QVERIFY(!s.nextDue());
    }

    void tasksAddedWhileRunningAreSeen()
    {
        Scheduler s;
        std::vector<int> order;
        s.schedule(at(0ms), [&] {
            order.push_back(1);
            s.schedule(at(0ms), [&] { order.push_back(2); });
        });
        while (auto t = s.popDue(at(0ms)))
            t->task();
        QCOMPARE(order, (std::vector<int>{1, 2}));
    }
};

QTEST_GUILESS_MAIN(TstScheduler)
#include "tst_scheduler.moc"
