#include "PlaybackText.h"

#include <QtTest>

using namespace cueba;
using namespace cueba::ui;
using namespace std::chrono_literals;

// Règles des temps affichés (étape 6a) : format, durée d'une cue, écoulé / restant / passage.
class TstPlaybackText : public QObject {
    Q_OBJECT

    static MediaFileInfo ready(Duration d)
    {
        MediaFileInfo i;
        i.path = QStringLiteral("/m/a.wav");
        i.status = MediaFileInfo::Status::Ready;
        i.duration = MediaTime(d.count());
        return i;
    }
    static PlaybackSnapshot at(Duration position, int loop)
    {
        PlaybackSnapshot s;
        s.state = PlaybackState::Running;
        s.position = MediaTime(position.count());
        s.loopIndex = loop;
        return s;
    }

private slots:
    void clockFormat()
    {
        QCOMPARE(formatClock(0us), QStringLiteral("00:00.0"));
        QCOMPARE(formatClock(83'499'999us), QStringLiteral("01:23.4")); // dixième arrondi vers le bas
        QCOMPARE(formatClock(599'900'000us), QStringLiteral("09:59.9"));
        QCOMPARE(formatClock(3599'950'000us), QStringLiteral("59:59.9"));
        QCOMPARE(formatClock(3600s), QStringLiteral("1:00:00.0"));
        QCOMPARE(formatClock(3949'689'229us), QStringLiteral("1:05:49.6"));
    }

    void durationColumn()
    {
        AudioParams p;
        QString file = QStringLiteral("/m/a.wav");
        QCOMPARE(audioDurationText(file, p, std::nullopt, true), QStringLiteral("sondage…"));
        QCOMPARE(audioDurationText(file, p, std::nullopt, false), QStringLiteral("inconnue"));
        MediaFileInfo missing;
        missing.status = MediaFileInfo::Status::Missing;
        QCOMPARE(audioDurationText(file, p, missing, true), QStringLiteral("fichier introuvable"));
        MediaFileInfo bad;
        bad.status = MediaFileInfo::Status::Unreadable;
        QCOMPARE(audioDurationText(file, p, bad, true), QStringLiteral("illisible"));
        QCOMPARE(audioDurationText(file, p, ready(90s), true), QStringLiteral("01:30.0"));
        // Zone [10 s, 40 s[ : 30 s par passe ; fin au-delà du fichier : bornée par sa durée.
        p.in = 10s;
        p.out = 40s;
        QCOMPARE(audioDurationText(file, p, ready(90s), true), QStringLiteral("00:30.0"));
        p.out = 200s;
        QCOMPARE(audioDurationText(file, p, ready(90s), true), QStringLiteral("01:20.0"));
        p.out.reset();
        p.in = 0us;
        p.loop.count = 3;
        QCOMPARE(audioDurationText(file, p, ready(90s), true), QStringLiteral("3 × 01:30.0"));
        p.loop.count = 0;
        QCOMPARE(audioDurationText(file, p, ready(90s), true), QStringLiteral("∞ (passe de 01:30.0)"));
        file.clear();
        QCOMPARE(audioDurationText(file, p, ready(90s), true), QString());
    }

    void elapsedRemainingAndPass()
    {
        AudioParams p;
        p.loop.count = 1;
        auto t = playbackTimes(p, 90s, at(30s, 0));
        QCOMPARE(t.text(), QStringLiteral("00:30.0 / −01:00.0"));
        QCOMPARE(t.fraction, 1.0 / 3.0);
        // n lectures : temps total de toutes les passes.
        p.loop.count = 3;
        t = playbackTimes(p, 90s, at(30s, 1));
        QCOMPARE(t.text(), QStringLiteral("02:00.0 / −02:30.0 · passage 2/3"));
        QCOMPARE(t.total, std::optional<Duration>(270s));
        // Infini : la passe en cours.
        p.loop.count = 0;
        t = playbackTimes(p, 90s, at(30s, 6));
        QCOMPARE(t.text(), QStringLiteral("00:30.0 / −01:00.0 · passage 7/∞"));
        QVERIFY(!t.total);
        // Durée pas encore connue : rien d'inventé.
        p.loop.count = 1;
        t = playbackTimes(p, std::nullopt, at(30s, 0));
        QCOMPARE(t.text(), QStringLiteral("00:30.0 / −?"));
        QVERIFY(t.fraction < 0);
    }
};

QTEST_GUILESS_MAIN(TstPlaybackText)
#include "tst_playbacktext.moc"
